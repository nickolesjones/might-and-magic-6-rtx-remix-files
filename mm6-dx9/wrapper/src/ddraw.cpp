#include <cstdint>
// Software emulation of DirectDraw v1. All surfaces live in system memory (DIB
// sections, so GetDC works); the primary surface is presented through Direct3D 9.
#include "common.h"
#include <algorithm>

DWORD g_modeW = 640, g_modeH = 480, g_modeBpp = 16;
bool g_gdiActive = false;
static bool g_contentDirty = true;   // true while MM6 presents through GDI instead of DirectDraw

struct DDPal : IDirectDrawPalette {
    LONG ref = 1;
    PALETTEENTRY e[256] = {};
    STDMETHOD(QueryInterface)(REFIID riid, void** p) {
        if (riid == IID_IUnknown || riid == IID_IDirectDrawPalette) { AddRef(); *p = this; return S_OK; }
        *p = 0; return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() { return InterlockedIncrement(&ref); }
    STDMETHOD_(ULONG, Release)() { LONG r = InterlockedDecrement(&ref); if (!r) delete this; return r; }
    STDMETHOD(GetCaps)(LPDWORD c) { if (c) *c = DDPCAPS_8BIT | DDPCAPS_ALLOW256; return DD_OK; }
    STDMETHOD(GetEntries)(DWORD, DWORD base, DWORD n, LPPALETTEENTRY out) {
        if (!out || base + n > 256) return DDERR_INVALIDPARAMS;
        memcpy(out, e + base, n * sizeof(PALETTEENTRY)); return DD_OK;
    }
    STDMETHOD(Initialize)(LPDIRECTDRAW, DWORD, LPPALETTEENTRY) { return DDERR_ALREADYINITIALIZED; }
    STDMETHOD(SetEntries)(DWORD, DWORD base, DWORD n, LPPALETTEENTRY in) {
        if (!in || base + n > 256) return DDERR_INVALIDPARAMS;
        memcpy(e + base, in, n * sizeof(PALETTEENTRY)); Present_MarkDirty(false); return DD_OK;
    }
};

struct DDClip : IDirectDrawClipper {
    LONG ref = 1; HWND hwnd = 0;
    STDMETHOD(QueryInterface)(REFIID riid, void** p) {
        if (riid == IID_IUnknown || riid == IID_IDirectDrawClipper) { AddRef(); *p = this; return S_OK; }
        *p = 0; return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() { return InterlockedIncrement(&ref); }
    STDMETHOD_(ULONG, Release)() { LONG r = InterlockedDecrement(&ref); if (!r) delete this; return r; }
    STDMETHOD(GetClipList)(LPRECT, LPRGNDATA d, LPDWORD sz) {
        DWORD need = sizeof(RGNDATAHEADER) + sizeof(RECT);
        if (!sz) return DDERR_INVALIDPARAMS;
        if (!d) { *sz = need; return DD_OK; }
        if (*sz < need) { *sz = need; return DDERR_REGIONTOOSMALL; }
        d->rdh.dwSize = sizeof(RGNDATAHEADER); d->rdh.iType = RDH_RECTANGLES; d->rdh.nCount = 1;
        d->rdh.nRgnSize = sizeof(RECT); RECT r = {0, 0, (LONG)g_modeW, (LONG)g_modeH};
        d->rdh.rcBound = r; memcpy(d->Buffer, &r, sizeof r); return DD_OK;
    }
    STDMETHOD(GetHWnd)(HWND* h) { if (h) *h = hwnd; return DD_OK; }
    STDMETHOD(Initialize)(LPDIRECTDRAW, DWORD) { return DDERR_ALREADYINITIALIZED; }
    STDMETHOD(IsClipListChanged)(WINBOOL* b) { if (b) *b = FALSE; return DD_OK; }
    STDMETHOD(SetClipList)(LPRGNDATA, DWORD) { return DD_OK; }
    STDMETHOD(SetHWnd)(DWORD, HWND h) { hwnd = h; return DD_OK; }
};

static void FillPixelFormat(DDPIXELFORMAT& pf, int bpp) {
    memset(&pf, 0, sizeof pf);
    pf.dwSize = sizeof(DDPIXELFORMAT);
    if (bpp == 8) { pf.dwFlags = DDPF_RGB | DDPF_PALETTEINDEXED8; pf.dwRGBBitCount = 8; return; }
    pf.dwFlags = DDPF_RGB; pf.dwRGBBitCount = bpp;
    if (bpp == 16) { pf.dwRBitMask = 0xF800; pf.dwGBitMask = 0x07E0; pf.dwBBitMask = 0x001F; }
    else { pf.dwRBitMask = 0xFF0000; pf.dwGBitMask = 0xFF00; pf.dwBBitMask = 0xFF; }
}

struct DDSurf : IDirectDrawSurface {
    LONG ref = 1;
    int w = 0, h = 0, bpp = 16, pitch = 0;
    uint8_t* bits = nullptr;
    HBITMAP dib = 0; HDC dc = 0; HGDIOBJ oldBmp = 0;
    DWORD caps = 0;
    bool isPrimaryChain = false;
    std::vector<DDSurf*> chain;   // only on the front buffer: [front, back1, ...]
    DDSurf* front = nullptr;      // for back buffers
    bool hasCk = false; DWORD ck = 0;
    DDPal* pal = nullptr; DDClip* clip = nullptr;

    bool Create(int W, int H, int BPP) {
        w = std::max(1, W); h = std::max(1, H); bpp = BPP;
        struct { BITMAPINFOHEADER hdr; DWORD extra[256]; } bi = {};
        bi.hdr.biSize = sizeof(BITMAPINFOHEADER); bi.hdr.biWidth = w; bi.hdr.biHeight = -h;
        bi.hdr.biPlanes = 1; bi.hdr.biBitCount = (WORD)bpp;
        if (bpp == 16) { bi.hdr.biCompression = BI_BITFIELDS; bi.extra[0] = 0xF800; bi.extra[1] = 0x07E0; bi.extra[2] = 0x1F; }
        else if (bpp == 32) { bi.hdr.biCompression = BI_BITFIELDS; bi.extra[0] = 0xFF0000; bi.extra[1] = 0xFF00; bi.extra[2] = 0xFF; }
        else { bi.hdr.biCompression = BI_RGB; bi.hdr.biClrUsed = 256; for (int i = 0; i < 256; i++) bi.extra[i] = i * 0x010101; }
        void* p = nullptr;
        dib = CreateDIBSection(NULL, (BITMAPINFO*)&bi, DIB_RGB_COLORS, &p, NULL, 0);
        if (!dib) return false;
        bits = (uint8_t*)p; pitch = ((w * bpp / 8) + 3) & ~3;
        memset(bits, 0, (size_t)pitch * h);
        return true;
    }
    bool OnScreen() const { return isPrimaryChain && front == nullptr; }
    void Touched() { if (OnScreen()) { g_gdiActive = false; Present_MarkDirty(false); } }
    int Bpp() const { return bpp / 8; }

    void FillDesc(DDSURFACEDESC* d) {
        DWORD sz = d->dwSize ? d->dwSize : sizeof(DDSURFACEDESC);
        memset(d, 0, std::min<DWORD>(sz, sizeof(DDSURFACEDESC)));
        d->dwSize = sz;
        d->dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PITCH | DDSD_PIXELFORMAT;
        d->dwWidth = w; d->dwHeight = h; d->lPitch = pitch;
        d->ddsCaps.dwCaps = caps;
        if (chain.size() > 1) { d->dwFlags |= DDSD_BACKBUFFERCOUNT; d->dwBackBufferCount = (DWORD)chain.size() - 1; }
        if (hasCk) { d->dwFlags |= DDSD_CKSRCBLT; d->ddckCKSrcBlt.dwColorSpaceLowValue = d->ddckCKSrcBlt.dwColorSpaceHighValue = ck; }
        FillPixelFormat(d->ddpfPixelFormat, bpp);
    }

    // --- pixel helpers for mismatched formats (rare path)
    uint32_t GetRGB(int x, int y) {
        uint8_t* p = bits + y * pitch + x * Bpp();
        if (bpp == 16) { uint16_t v = *(uint16_t*)p; return ((v >> 11) * 255 / 31) << 16 | (((v >> 5) & 63) * 255 / 63) << 8 | ((v & 31) * 255 / 31); }
        if (bpp == 32) return *(uint32_t*)p & 0xFFFFFF;
        static PALETTEENTRY zero = {};
        PALETTEENTRY& e = pal ? pal->e[*p] : zero;
        return e.peRed << 16 | e.peGreen << 8 | e.peBlue;
    }
    void PutRGB(int x, int y, uint32_t c) {
        uint8_t* p = bits + y * pitch + x * Bpp();
        if (bpp == 16) *(uint16_t*)p = (uint16_t)(((c >> 19) & 31) << 11 | ((c >> 10) & 63) << 5 | ((c >> 3) & 31));
        else if (bpp == 32) *(uint32_t*)p = c;
        else *p = (uint8_t)(c & 0xFF);
    }

    HRESULT DoBlt(RECT d, DDSurf* s, RECT sr, bool useKey, DWORD key) {
        int dw0 = d.right - d.left, dh0 = d.bottom - d.top;
        int sw = sr.right - sr.left, sh = sr.bottom - sr.top;
        if (dw0 <= 0 || dh0 <= 0 || sw <= 0 || sh <= 0) return DD_OK;
        // clip source rect to source surface
        if (sr.left < 0 || sr.top < 0 || sr.right > s->w || sr.bottom > s->h) {
            RECT c = sr; c.left = std::max<LONG>(c.left, 0); c.top = std::max<LONG>(c.top, 0);
            c.right = std::min<LONG>(c.right, s->w); c.bottom = std::min<LONG>(c.bottom, s->h);
            if (c.right <= c.left || c.bottom <= c.top) return DD_OK;
            if (sw == dw0 && sh == dh0) { d.left += c.left - sr.left; d.top += c.top - sr.top; d.right -= sr.right - c.right; d.bottom -= sr.bottom - c.bottom; }
            sr = c; sw = sr.right - sr.left; sh = sr.bottom - sr.top; dw0 = d.right - d.left; dh0 = d.bottom - d.top;
        }
        RECT cd = d;  // clip destination
        cd.left = std::max<LONG>(cd.left, 0); cd.top = std::max<LONG>(cd.top, 0);
        cd.right = std::min<LONG>(cd.right, w); cd.bottom = std::min<LONG>(cd.bottom, h);
        if (cd.right <= cd.left || cd.bottom <= cd.top) return DD_OK;

        std::vector<uint8_t> tmp;
        const uint8_t* sbits = s->bits; int spitch = s->pitch;
        if (s == this) { tmp.assign(bits, bits + (size_t)pitch * h); sbits = tmp.data(); }

        bool stretch = (sw != dw0 || sh != dh0);
        if (s->bpp == bpp) {
            int B = Bpp();
            for (int y = cd.top; y < cd.bottom; y++) {
                int sy = stretch ? sr.top + (int)((int64_t)(y - d.top) * sh / dh0) : sr.top + (y - d.top);
                const uint8_t* srow = sbits + (size_t)sy * spitch;
                uint8_t* drow = bits + (size_t)y * pitch;
                if (!stretch && !useKey) {
                    memcpy(drow + cd.left * B, srow + (sr.left + (cd.left - d.left)) * B, (cd.right - cd.left) * B);
                    continue;
                }
                for (int x = cd.left; x < cd.right; x++) {
                    int sx = stretch ? sr.left + (int)((int64_t)(x - d.left) * sw / dw0) : sr.left + (x - d.left);
                    if (B == 2) { uint16_t v = ((const uint16_t*)srow)[sx]; if (!useKey || v != (uint16_t)key) ((uint16_t*)drow)[x] = v; }
                    else if (B == 4) { uint32_t v = ((const uint32_t*)srow)[sx]; if (!useKey || (v & 0xFFFFFF) != (key & 0xFFFFFF)) ((uint32_t*)drow)[x] = v; }
                    else { uint8_t v = srow[sx]; if (!useKey || v != (uint8_t)key) drow[x] = v; }
                }
            }
        } else {
            for (int y = cd.top; y < cd.bottom; y++) {
                int sy = sr.top + (int)((int64_t)(y - d.top) * sh / dh0);
                for (int x = cd.left; x < cd.right; x++) {
                    int sx = sr.left + (int)((int64_t)(x - d.left) * sw / dw0);
                    if (useKey) {
                        uint8_t* p = s->bits + sy * s->pitch + sx * s->Bpp();
                        DWORD raw = s->bpp == 16 ? *(uint16_t*)p : s->bpp == 32 ? (*(uint32_t*)p & 0xFFFFFF) : *p;
                        if (raw == key) continue;
                    }
                    PutRGB(x, y, s->GetRGB(sx, sy));
                }
            }
        }
        Touched();
        return DD_OK;
    }

    void Fill(RECT d, DWORD color) {
        d.left = std::max<LONG>(d.left, 0); d.top = std::max<LONG>(d.top, 0);
        d.right = std::min<LONG>(d.right, w); d.bottom = std::min<LONG>(d.bottom, h);
        for (int y = d.top; y < d.bottom; y++) {
            uint8_t* row = bits + (size_t)y * pitch;
            for (int x = d.left; x < d.right; x++) {
                if (bpp == 16) ((uint16_t*)row)[x] = (uint16_t)color;
                else if (bpp == 32) ((uint32_t*)row)[x] = color;
                else row[x] = (uint8_t)color;
            }
        }
        Touched();
    }

    // ---------------- IUnknown
    STDMETHOD(QueryInterface)(REFIID riid, void** p) {
        if (riid == IID_IUnknown || riid == IID_IDirectDrawSurface) { AddRef(); *p = this; return S_OK; }
        *p = 0; return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() { return InterlockedIncrement(&ref); }
    STDMETHOD_(ULONG, Release)();
    // ---------------- IDirectDrawSurface
    STDMETHOD(AddAttachedSurface)(LPDIRECTDRAWSURFACE) { return DD_OK; }
    STDMETHOD(AddOverlayDirtyRect)(LPRECT) { return DDERR_UNSUPPORTED; }
    STDMETHOD(Blt)(LPRECT dr, LPDIRECTDRAWSURFACE src, LPRECT srcr, DWORD flags, LPDDBLTFX fx) {
        RECT d = dr ? *dr : RECT{0, 0, w, h};
        if (flags & DDBLT_COLORFILL) { if (fx) Fill(d, fx->dwFillColor); return DD_OK; }
        if (flags & DDBLT_DEPTHFILL) return DD_OK;
        if (!src) {
            if ((flags & DDBLT_ROP) && fx && fx->dwROP == BLACKNESS) { Fill(d, 0); return DD_OK; }
            return DD_OK;
        }
        DDSurf* s = (DDSurf*)src;
        RECT sr = srcr ? *srcr : RECT{0, 0, s->w, s->h};
        bool useKey = false; DWORD key = 0;
        if ((flags & DDBLT_KEYSRCOVERRIDE) && fx) { useKey = true; key = fx->ddckSrcColorkey.dwColorSpaceLowValue; }
        else if ((flags & DDBLT_KEYSRC) && s->hasCk) { useKey = true; key = s->ck; }
        return DoBlt(d, s, sr, useKey, key);
    }
    STDMETHOD(BltBatch)(LPDDBLTBATCH, DWORD, DWORD) { return DDERR_UNSUPPORTED; }
    STDMETHOD(BltFast)(DWORD x, DWORD y, LPDIRECTDRAWSURFACE src, LPRECT srcr, DWORD trans) {
        if (!src) return DDERR_INVALIDPARAMS;
        DDSurf* s = (DDSurf*)src;
        RECT sr = srcr ? *srcr : RECT{0, 0, s->w, s->h};
        RECT d = {(LONG)x, (LONG)y, (LONG)x + (sr.right - sr.left), (LONG)y + (sr.bottom - sr.top)};
        bool useKey = (trans & DDBLTFAST_SRCCOLORKEY) && s->hasCk;
        return DoBlt(d, s, sr, useKey, s->ck);
    }
    STDMETHOD(DeleteAttachedSurface)(DWORD, LPDIRECTDRAWSURFACE) { return DD_OK; }
    STDMETHOD(EnumAttachedSurfaces)(LPVOID ctx, LPDDENUMSURFACESCALLBACK cb) {
        if (!cb) return DDERR_INVALIDPARAMS;
        DDSurf* next = nullptr;
        const std::vector<DDSurf*>& ch = front ? front->chain : chain;
        for (size_t i = 0; i < ch.size(); i++) if (ch[i] == this && i + 1 < ch.size()) next = ch[i + 1];
        if (next) { DDSURFACEDESC d = {}; d.dwSize = sizeof d; next->FillDesc(&d); next->AddRef(); cb(next, &d, ctx); }
        return DD_OK;
    }
    STDMETHOD(EnumOverlayZOrders)(DWORD, LPVOID, LPDDENUMSURFACESCALLBACK) { return DDERR_UNSUPPORTED; }
    STDMETHOD(Flip)(LPDIRECTDRAWSURFACE, DWORD) {
        if (chain.size() < 2) return DDERR_NOTFLIPPABLE;
        // rotate memory so the front shows what was in back buffer 1
        uint8_t* b0 = chain[0]->bits; HBITMAP h0 = chain[0]->dib;
        for (size_t i = 0; i + 1 < chain.size(); i++) { chain[i]->bits = chain[i + 1]->bits; chain[i]->dib = chain[i + 1]->dib; }
        chain.back()->bits = b0; chain.back()->dib = h0;
        Present_MarkDirty(true);
        return DD_OK;
    }
    STDMETHOD(GetAttachedSurface)(LPDDSCAPS c, LPDIRECTDRAWSURFACE* out) {
        if (!out) return DDERR_INVALIDPARAMS;
        const std::vector<DDSurf*>& ch = front ? front->chain : chain;
        for (size_t i = 0; i < ch.size(); i++)
            if (ch[i] == this && i + 1 < ch.size()) { ch[i + 1]->AddRef(); *out = ch[i + 1]; return DD_OK; }
        (void)c; *out = 0; return DDERR_NOTFOUND;
    }
    STDMETHOD(GetBltStatus)(DWORD) { return DD_OK; }
    STDMETHOD(GetCaps)(LPDDSCAPS c) { if (!c) return DDERR_INVALIDPARAMS; c->dwCaps = caps; return DD_OK; }
    STDMETHOD(GetClipper)(LPDIRECTDRAWCLIPPER* c) {
        if (!c) return DDERR_INVALIDPARAMS; if (!clip) return DDERR_NOCLIPPERATTACHED;
        clip->AddRef(); *c = clip; return DD_OK;
    }
    STDMETHOD(GetColorKey)(DWORD, LPDDCOLORKEY k) {
        if (!hasCk) return DDERR_NOCOLORKEY;
        if (k) k->dwColorSpaceLowValue = k->dwColorSpaceHighValue = ck; return DD_OK;
    }
    STDMETHOD(GetDC)(HDC* out) {
        if (!out) return DDERR_INVALIDPARAMS;
        if (!dc) {
            dc = CreateCompatibleDC(NULL);
            oldBmp = SelectObject(dc, dib);
            if (bpp == 8 && pal) {
                RGBQUAD q[256];
                for (int i = 0; i < 256; i++) { q[i].rgbRed = pal->e[i].peRed; q[i].rgbGreen = pal->e[i].peGreen; q[i].rgbBlue = pal->e[i].peBlue; q[i].rgbReserved = 0; }
                SetDIBColorTable(dc, 0, 256, q);
            }
        }
        *out = dc; return DD_OK;
    }
    STDMETHOD(GetFlipStatus)(DWORD) { return DD_OK; }
    STDMETHOD(GetOverlayPosition)(LPLONG, LPLONG) { return DDERR_NOTAOVERLAYSURFACE; }
    STDMETHOD(GetPalette)(LPDIRECTDRAWPALETTE* p) {
        if (!p) return DDERR_INVALIDPARAMS; if (!pal) return DDERR_NOPALETTEATTACHED;
        pal->AddRef(); *p = pal; return DD_OK;
    }
    STDMETHOD(GetPixelFormat)(LPDDPIXELFORMAT pf) { if (!pf) return DDERR_INVALIDPARAMS; FillPixelFormat(*pf, bpp); return DD_OK; }
    STDMETHOD(GetSurfaceDesc)(LPDDSURFACEDESC d) { if (!d) return DDERR_INVALIDPARAMS; FillDesc(d); return DD_OK; }
    STDMETHOD(Initialize)(LPDIRECTDRAW, LPDDSURFACEDESC) { return DDERR_ALREADYINITIALIZED; }
    STDMETHOD(IsLost)() { return DD_OK; }
    STDMETHOD(Lock)(LPRECT r, LPDDSURFACEDESC d, DWORD, HANDLE) {
        if (!d) return DDERR_INVALIDPARAMS;
        FillDesc(d);
        d->dwFlags |= DDSD_LPSURFACE;
        uint8_t* p = bits;
        if (r) p += (size_t)r->top * pitch + r->left * Bpp();
        d->lpSurface = p;
        return DD_OK;
    }
    STDMETHOD(ReleaseDC)(HDC h) {
        if (dc && h == dc) { GdiFlush(); SelectObject(dc, oldBmp); DeleteDC(dc); dc = 0; }
        Touched(); return DD_OK;
    }
    STDMETHOD(Restore)() { return DD_OK; }
    STDMETHOD(SetClipper)(LPDIRECTDRAWCLIPPER c) {
        if (c) c->AddRef(); if (clip) clip->Release(); clip = (DDClip*)c; return DD_OK;
    }
    STDMETHOD(SetColorKey)(DWORD flags, LPDDCOLORKEY k) {
        if (flags & DDCKEY_SRCBLT) { if (k) { hasCk = true; ck = k->dwColorSpaceLowValue; } else hasCk = false; }
        return DD_OK;
    }
    STDMETHOD(SetOverlayPosition)(LONG, LONG) { return DDERR_NOTAOVERLAYSURFACE; }
    STDMETHOD(SetPalette)(LPDIRECTDRAWPALETTE p) {
        if (p) p->AddRef(); if (pal) pal->Release(); pal = (DDPal*)p;
        if (isPrimaryChain) for (DDSurf* s : (front ? front->chain : chain)) if (s != this) { if (s->pal) s->pal->Release(); s->pal = pal; if (pal) pal->AddRef(); }
        Present_MarkDirty(false); return DD_OK;
    }
    STDMETHOD(Unlock)(LPVOID) { Touched(); return DD_OK; }
    STDMETHOD(UpdateOverlay)(LPRECT, LPDIRECTDRAWSURFACE, LPRECT, DWORD, LPDDOVERLAYFX) { return DDERR_UNSUPPORTED; }
    STDMETHOD(UpdateOverlayDisplay)(DWORD) { return DDERR_UNSUPPORTED; }
    STDMETHOD(UpdateOverlayZOrder)(DWORD, LPDIRECTDRAWSURFACE) { return DDERR_UNSUPPORTED; }
};

static DDSurf* g_primary = nullptr;
DDSurf* DD_Primary() { return g_primary; }

ULONG DDSurf::Release() {
    LONG r = InterlockedDecrement(&ref);
    if (r == 0) {
        if (this == g_primary) g_primary = nullptr;
        for (size_t i = 1; i < chain.size(); i++) { chain[i]->front = nullptr; chain[i]->isPrimaryChain = false; chain[i]->Release(); }
        chain.clear();
        if (dc) { SelectObject(dc, oldBmp); DeleteDC(dc); }
        if (dib) DeleteObject(dib);
        if (pal) pal->Release();
        if (clip) clip->Release();
        delete this;
    }
    return r;
}

// -------------------------------------------------------------- presenting
static bool  g_dirty = false;
static DWORD g_lastPresent = 0;

DWORD NowMs() {
    static LARGE_INTEGER f = {};
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    LARGE_INTEGER c; QueryPerformanceCounter(&c);
    return (DWORD)(c.QuadPart * 1000 / f.QuadPart);
}
#define GetTickCount NowMs

// Frames that come through GDI (MM6's SetDIBitsToDevice path) are captured here.
static std::vector<uint32_t> g_gdiFrame;
static int g_gdiW = 0, g_gdiH = 0;

void Gdi_CaptureFrame(int dx, int dy, int w, int h, int sx, int sy, const void* bits, const BITMAPINFO* bmi) {
    const BITMAPINFOHEADER& bh = bmi->bmiHeader;
    int bw = bh.biWidth, bhh = bh.biHeight < 0 ? -bh.biHeight : bh.biHeight;
    bool bottomUp = bh.biHeight > 0;
    int bpp = bh.biBitCount;
    int pitch = ((bw * bpp + 31) / 32) * 4;
    if (g_gdiW != (int)g_modeW || g_gdiH != (int)g_modeH) { g_gdiW = g_modeW; g_gdiH = g_modeH; g_gdiFrame.assign((size_t)g_gdiW * g_gdiH, 0xFF000000u); }
    DWORD rm = 0x7C00, gm = 0x03E0, bm = 0x001F;    // BI_RGB 16-bit is 5-5-5
    if (bh.biCompression == BI_BITFIELDS) { const DWORD* m = (const DWORD*)bmi->bmiColors; rm = m[0]; gm = m[1]; bm = m[2]; }
    for (int y = 0; y < h; y++) {
        int ty = dy + y, srow = sy + y;
        if (ty < 0 || ty >= g_gdiH || srow < 0 || srow >= bhh) continue;
        const uint8_t* row = (const uint8_t*)bits + (size_t)(bottomUp ? bhh - 1 - srow : srow) * pitch;
        uint32_t* out = &g_gdiFrame[(size_t)ty * g_gdiW];
        for (int x = 0; x < w; x++) {
            int tx = dx + x, scol = sx + x;
            if (tx < 0 || tx >= g_gdiW || scol < 0 || scol >= bw) continue;
            uint32_t c;
            if (bpp == 16) {
                uint16_t v = ((const uint16_t*)row)[scol];
                if (gm == 0x07E0) c = (((v >> 11) & 31) * 255 / 31) << 16 | (((v >> 5) & 63) * 255 / 63) << 8 | ((v & 31) * 255 / 31);
                else c = (((v >> 10) & 31) * 255 / 31) << 16 | (((v >> 5) & 31) * 255 / 31) << 8 | ((v & 31) * 255 / 31);
                (void)rm; (void)bm;
            } else if (bpp == 24) { const uint8_t* p = row + scol * 3; c = p[2] << 16 | p[1] << 8 | p[0]; }
            else if (bpp == 32) c = ((const uint32_t*)row)[scol] & 0xFFFFFF;
            else if (bpp == 8) { const RGBQUAD& q = bmi->bmiColors[row[scol]]; c = q.rgbRed << 16 | q.rgbGreen << 8 | q.rgbBlue; }
            else continue;
            out[tx] = 0xFF000000u | c;
        }
    }
    g_gdiActive = true;
    Present_MarkDirty(true);
}

static void DoPresent() {
    DDSurf* p = g_primary;
    PresentSource src = {};
    if (p && !g_gdiActive) { src.bits = p->bits; src.w = p->w; src.h = p->h; src.pitch = p->pitch; src.bpp = p->bpp; src.pal = p->pal ? p->pal->e : nullptr; }
    else if (g_gdiActive && !g_gdiFrame.empty()) { src.bits = (const uint8_t*)g_gdiFrame.data(); src.w = g_gdiW; src.h = g_gdiH; src.pitch = g_gdiW * 4; src.bpp = 32; }
    else { src.w = g_modeW; src.h = g_modeH; }
    src.changed = g_contentDirty;
    if (R_Present(src)) g_contentDirty = false;
    g_dirty = false;
    g_lastPresent = GetTickCount();
}

// Drawing to the primary only marks it dirty; the frame is shown at the next
// game-loop iteration (PeekMessage), after MM6 has also drawn its mouse cursor.
// The 50 ms fallback keeps loading screens visible while the game is busy.
// 9.62: in the game view exactly one picture per MM6 frame. The two recordings showed it: with MM6 DX9 the screen came
//  at 30 a second but the world moved only on every third picture (a step, two still pictures, a step...) - MM6
//  draws its view, its HUD and its parts onto the screen one after another, and each drawing that came 50 ms after the
//  last picture showed a new one at once; with RTX Remix each picture takes ~33 ms, so one MM6 frame became three
//  pictures and MM6 itself ran at ~10 frames a second. GrayFace's run showed every picture moved. Now in the game view
//  a picture is shown only once MM6 has started a new frame (its frame timer 0x4D5180 moved on), at the end of its
//  loop - every picture shows the world a frame further, and MM6 runs as fast as the pictures go.
//  [Display] OnePicturePerFrame = 0: the old way.
bool WideMenu_LoadingUp();
static bool GameViewNow() {
    static int on = -1; if (on < 0) on = GetPrivateProfileIntA("Display", "OnePicturePerFrame", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0;
    if (!on || IsBadReadPtr((void*)0x5F811C, 4) || IsBadReadPtr((void*)0x4BCDD8, 4) || IsBadReadPtr((void*)0x6107D4, 4)) return false;
    int where = *(volatile int32_t*)0x6107D4;
    if (*(volatile int32_t*)0x5F811C != -1 || *(volatile int32_t*)0x4BCDD8 != 0 || (where != 1 && where != 2) || Menu_IsOpen()) return false;
    if (WideMenu_LoadingUp()) return false;
    return true;
}
static bool NewGameFrame() {
    static int32_t lastT = INT32_MIN; static DWORD lastAt = 0;
    int32_t t = IsBadReadPtr((void*)0x4D518C, 4) ? 0 : *(volatile int32_t*)0x4D518C;   // (MM6's frame timer: its last tick)
    DWORD now = GetTickCount();
    if (t == lastT && now - lastAt < 250) return false;           // (still the same MM6 frame - at least 4 pictures a second, whatever happens)
    lastT = t; lastAt = now; return true;
}
void Present_MarkDirty(bool force) {
    g_dirty = true; g_contentDirty = true;
    if (!force && GameViewNow()) return;                              // (9.62: shown at the end of MM6's loop, Frame_Tick)
    if (force || GetTickCount() - g_lastPresent >= 50) DoPresent();
}

void Frame_Tick() {
    static DWORD lastPad = 0;
    DWORD now = GetTickCount();
    if (now - lastPad >= 4) { lastPad = now; Pad_Poll(); }
    Win_Watchdog();
    Win_KeepGameActive();
    { void Cursor_Tick(); Cursor_Tick(); }   // (9.77: the scaled cursor is a Windows cursor - no picture needed when it moves)
    if (false && g_cfg.softCursor && g_hwnd) {     // the drawn cursor needs a new frame when it moves or changes
        static POINT lastPt; static LONG lastCur;
        POINT p; Real_GetCursorPos(&p);
        LONG c = GetClassLongA(g_hwnd, GCL_HCURSOR) ^ (g_gameCursorCount >= 0);
        if (p.x != lastPt.x || p.y != lastPt.y || c != lastCur) { lastPt = p; lastCur = c; g_dirty = true; }
    }
    if (g_dirty) { if (!GameViewNow() || NewGameFrame()) DoPresent(); }
    else if (Menu_IsOpen() && now - g_lastPresent >= 15) DoPresent();
}

// -------------------------------------------------------------- IDirectDraw
struct DDraw : IDirectDraw {
    LONG ref = 1;
    STDMETHOD(QueryInterface)(REFIID riid, void** p) {
        if (riid == IID_IUnknown || riid == IID_IDirectDraw) { AddRef(); *p = this; return S_OK; }
        Log("IDirectDraw::QueryInterface for unsupported interface");
        *p = 0; return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() { return InterlockedIncrement(&ref); }
    STDMETHOD_(ULONG, Release)() { LONG r = InterlockedDecrement(&ref); if (!r) delete this; return r; }
    STDMETHOD(Compact)() { return DD_OK; }
    STDMETHOD(CreateClipper)(DWORD, LPDIRECTDRAWCLIPPER* out, IUnknown*) {
        if (!out) return DDERR_INVALIDPARAMS; *out = new DDClip(); return DD_OK;
    }
    STDMETHOD(CreatePalette)(DWORD, LPPALETTEENTRY e, LPDIRECTDRAWPALETTE* out, IUnknown*) {
        if (!out) return DDERR_INVALIDPARAMS;
        DDPal* p = new DDPal(); if (e) memcpy(p->e, e, sizeof p->e); *out = p; return DD_OK;
    }
    STDMETHOD(CreateSurface)(LPDDSURFACEDESC d, LPDIRECTDRAWSURFACE* out, IUnknown*) {
        if (!d || !out) return DDERR_INVALIDPARAMS;
        DWORD caps = (d->dwFlags & DDSD_CAPS) ? d->ddsCaps.dwCaps : 0;
        int bpp = g_modeBpp;
        if (d->dwFlags & DDSD_PIXELFORMAT) {
            if (d->ddpfPixelFormat.dwFlags & DDPF_PALETTEINDEXED8) bpp = 8;
            else if (d->ddpfPixelFormat.dwRGBBitCount) bpp = d->ddpfPixelFormat.dwRGBBitCount;
        }
        if (bpp != 8 && bpp != 16 && bpp != 32) bpp = 16;
        Log("CreateSurface flags=%08x caps=%08x %dx%d bpp=%d", d->dwFlags, caps, d->dwWidth, d->dwHeight, bpp);
        if (caps & DDSCAPS_PRIMARYSURFACE) {
            DDSurf* f = new DDSurf();
            if (!f->Create(g_modeW, g_modeH, g_modeBpp)) { delete f; return DDERR_OUTOFMEMORY; }
            f->caps = caps | DDSCAPS_VISIBLE | DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM;
            if (caps & DDSCAPS_FLIP) f->caps |= DDSCAPS_FRONTBUFFER;
            f->isPrimaryChain = true; f->chain.push_back(f);
            int n = (d->dwFlags & DDSD_BACKBUFFERCOUNT) ? (int)d->dwBackBufferCount : 0;
            for (int i = 0; i < n && i < 3; i++) {
                DDSurf* b = new DDSurf();
                if (!b->Create(g_modeW, g_modeH, g_modeBpp)) { delete b; break; }
                b->caps = (caps & ~(DDSCAPS_PRIMARYSURFACE | DDSCAPS_VISIBLE | DDSCAPS_FRONTBUFFER)) | DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM | (i == 0 ? DDSCAPS_BACKBUFFER : 0);
                b->isPrimaryChain = true; b->front = f;
                f->chain.push_back(b);
            }
            g_primary = f;
            *out = f; return DD_OK;
        }
        if (!(d->dwFlags & DDSD_WIDTH) || !(d->dwFlags & DDSD_HEIGHT)) return DDERR_INVALIDPARAMS;
        DDSurf* s = new DDSurf();
        if (!s->Create(d->dwWidth, d->dwHeight, bpp)) { delete s; return DDERR_OUTOFMEMORY; }
        s->caps = caps ? caps : DDSCAPS_OFFSCREENPLAIN;
        if (!(s->caps & (DDSCAPS_SYSTEMMEMORY | DDSCAPS_VIDEOMEMORY))) s->caps |= DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM;
        if (d->dwFlags & DDSD_CKSRCBLT) { s->hasCk = true; s->ck = d->ddckCKSrcBlt.dwColorSpaceLowValue; }
        *out = s; return DD_OK;
    }
    STDMETHOD(DuplicateSurface)(LPDIRECTDRAWSURFACE, LPDIRECTDRAWSURFACE*) { return DDERR_UNSUPPORTED; }
    STDMETHOD(EnumDisplayModes)(DWORD, LPDDSURFACEDESC, LPVOID ctx, LPDDENUMMODESCALLBACK cb) {
        if (!cb) return DDERR_INVALIDPARAMS;
        static const int modes[][2] = {{320, 200}, {320, 240}, {640, 400}, {640, 480}, {800, 600}, {1024, 768}};
        static const int bpps[] = {8, 16, 32};
        for (int b : bpps) for (auto& m : modes) {
            DDSURFACEDESC d = {}; d.dwSize = sizeof d;
            d.dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PITCH | DDSD_PIXELFORMAT | DDSD_REFRESHRATE;
            d.dwWidth = m[0]; d.dwHeight = m[1]; d.lPitch = m[0] * b / 8; d.dwRefreshRate = 60;
            FillPixelFormat(d.ddpfPixelFormat, b);
            if (cb(&d, ctx) == DDENUMRET_CANCEL) return DD_OK;
        }
        return DD_OK;
    }
    STDMETHOD(EnumSurfaces)(DWORD, LPDDSURFACEDESC, LPVOID, LPDDENUMSURFACESCALLBACK) { return DD_OK; }
    STDMETHOD(FlipToGDISurface)() { return DD_OK; }
    STDMETHOD(GetCaps)(LPDDCAPS drv, LPDDCAPS hel) {
        DDCAPS c; memset(&c, 0, sizeof c);
        c.dwCaps = DDCAPS_BLT | DDCAPS_BLTCOLORFILL | DDCAPS_BLTSTRETCH | DDCAPS_COLORKEY | DDCAPS_CANBLTSYSMEM | DDCAPS_PALETTE | DDCAPS_BLTDEPTHFILL;
        c.dwCaps2 = DDCAPS2_WIDESURFACES | DDCAPS2_NOPAGELOCKREQUIRED;
        c.dwCKeyCaps = DDCKEYCAPS_SRCBLT;
        c.dwFXCaps = DDFXCAPS_BLTSTRETCHX | DDFXCAPS_BLTSTRETCHY | DDFXCAPS_BLTSHRINKX | DDFXCAPS_BLTSHRINKY;
        c.dwPalCaps = DDPCAPS_8BIT | DDPCAPS_PRIMARYSURFACE;
        c.dwVidMemTotal = c.dwVidMemFree = 256u << 20;
        c.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_BACKBUFFER | DDSCAPS_FLIP | DDSCAPS_FRONTBUFFER | DDSCAPS_OFFSCREENPLAIN |
                           DDSCAPS_VIDEOMEMORY | DDSCAPS_SYSTEMMEMORY | DDSCAPS_PALETTE | DDSCAPS_COMPLEX | DDSCAPS_LOCALVIDMEM;
        for (LPDDCAPS t : {drv, hel}) {
            if (!t) continue;
            DWORD sz = t->dwSize ? t->dwSize : sizeof(DDCAPS);
            c.dwSize = sz;
            memcpy(t, &c, std::min<DWORD>(sz, sizeof c));
        }
        return DD_OK;
    }
    STDMETHOD(GetDisplayMode)(LPDDSURFACEDESC d) {
        if (!d) return DDERR_INVALIDPARAMS;
        memset(d, 0, sizeof *d); d->dwSize = sizeof *d;
        d->dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PITCH | DDSD_PIXELFORMAT | DDSD_REFRESHRATE;
        d->dwWidth = g_modeW; d->dwHeight = g_modeH; d->lPitch = g_modeW * g_modeBpp / 8; d->dwRefreshRate = 60;
        FillPixelFormat(d->ddpfPixelFormat, g_modeBpp); return DD_OK;
    }
    STDMETHOD(GetFourCCCodes)(LPDWORD n, LPDWORD) { if (n) *n = 0; return DD_OK; }
    STDMETHOD(GetGDISurface)(LPDIRECTDRAWSURFACE* out) {
        if (!out) return DDERR_INVALIDPARAMS; if (!g_primary) return DDERR_NOTFOUND;
        g_primary->AddRef(); *out = g_primary; return DD_OK;
    }
    STDMETHOD(GetMonitorFrequency)(LPDWORD f) { if (f) *f = 60; return DD_OK; }
    STDMETHOD(GetScanLine)(LPDWORD l) { if (l) *l = 0; return DD_OK; }
    STDMETHOD(GetVerticalBlankStatus)(WINBOOL* b) { if (b) *b = TRUE; return DD_OK; }
    STDMETHOD(Initialize)(GUID*) { return DDERR_ALREADYINITIALIZED; }
    STDMETHOD(RestoreDisplayMode)() { return DD_OK; }
    STDMETHOD(SetCooperativeLevel)(HWND h, DWORD flags) {
        Log("SetCooperativeLevel hwnd=%p flags=%08x", h, flags);
        if (h) Win_Attach(h);
        return DD_OK;
    }
    STDMETHOD(SetDisplayMode)(DWORD w, DWORD h, DWORD bpp) {
        Log("SetDisplayMode %dx%dx%d", w, h, bpp);
        if (!w || !h) return DDERR_INVALIDMODE;
        g_modeW = w; g_modeH = h; g_modeBpp = (bpp == 8 || bpp == 32) ? bpp : 16;
        if (g_hwnd) Win_ApplyMode();
        return DD_OK;
    }
    STDMETHOD(WaitForVerticalBlank)(DWORD, HANDLE) { return DD_OK; }
};

// -------------------------------------------------------------- exports
#define FORWARD(name, sig, args) \
    typedef HRESULT(WINAPI * name##_t) sig; \
    if (name##_t f = (name##_t)RealDDraw(#name)) return f args; \
    return DDERR_UNSUPPORTED;

extern "C" HRESULT WINAPI DirectDrawCreate(GUID* g, LPDIRECTDRAW* out, IUnknown* u) {
    if (g_companion) { FORWARD(DirectDrawCreate, (GUID*, LPDIRECTDRAW*, IUnknown*), (g, out, u)) }
    Log("DirectDrawCreate");
    if (!out) return DDERR_INVALIDPARAMS;
    *out = new DDraw();
    return DD_OK;
}
extern "C" HRESULT WINAPI DirectDrawCreateClipper(DWORD fl, LPDIRECTDRAWCLIPPER* out, IUnknown* u) {
    if (g_companion) { FORWARD(DirectDrawCreateClipper, (DWORD, LPDIRECTDRAWCLIPPER*, IUnknown*), (fl, out, u)) }
    if (!out) return DDERR_INVALIDPARAMS; *out = new DDClip(); return DD_OK;
}
extern "C" HRESULT WINAPI DirectDrawEnumerateA(LPDDENUMCALLBACKA cb, LPVOID ctx) {
    if (g_companion) { FORWARD(DirectDrawEnumerateA, (LPDDENUMCALLBACKA, LPVOID), (cb, ctx)) }
    if (cb) cb(NULL, (LPSTR)"Primary Display Driver", (LPSTR)"display", ctx);
    return DD_OK;
}
extern "C" HRESULT WINAPI DirectDrawCreateEx(GUID* g, LPVOID* out, REFIID iid, IUnknown* u) {
    FORWARD(DirectDrawCreateEx, (GUID*, LPVOID*, REFIID, IUnknown*), (g, out, iid, u))
}
// The remaining exports of the system ddraw.dll are always passed through.
extern "C" HRESULT WINAPI DirectDrawEnumerateW(LPDDENUMCALLBACKW cb, LPVOID ctx) { FORWARD(DirectDrawEnumerateW, (LPDDENUMCALLBACKW, LPVOID), (cb, ctx)) }
extern "C" HRESULT WINAPI DirectDrawEnumerateExA(LPDDENUMCALLBACKEXA cb, LPVOID ctx, DWORD fl) { FORWARD(DirectDrawEnumerateExA, (LPDDENUMCALLBACKEXA, LPVOID, DWORD), (cb, ctx, fl)) }
extern "C" HRESULT WINAPI DirectDrawEnumerateExW(LPDDENUMCALLBACKEXW cb, LPVOID ctx, DWORD fl) { FORWARD(DirectDrawEnumerateExW, (LPDDENUMCALLBACKEXW, LPVOID, DWORD), (cb, ctx, fl)) }
extern "C" HRESULT WINAPI DllGetClassObject(REFCLSID c, REFIID i, LPVOID* o) { FORWARD(DllGetClassObject, (REFCLSID, REFIID, LPVOID*), (c, i, o)) }
extern "C" HRESULT WINAPI DllCanUnloadNow() { return S_FALSE; }
extern "C" void WINAPI AcquireDDThreadLock() { typedef void(WINAPI * f_t)(); if (f_t f = (f_t)RealDDraw("AcquireDDThreadLock")) f(); }
extern "C" void WINAPI ReleaseDDThreadLock() { typedef void(WINAPI * f_t)(); if (f_t f = (f_t)RealDDraw("ReleaseDDThreadLock")) f(); }
extern "C" HRESULT WINAPI SetAppCompatData(DWORD a, DWORD b) { FORWARD(SetAppCompatData, (DWORD, DWORD), (a, b)) }
