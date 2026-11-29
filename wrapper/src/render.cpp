// Direct3D 9 presenter: uploads the emulated primary surface, optionally upscales
// it, and draws it into the window or a true fullscreen display mode. The game
// cursor and the controls menu are composited on top.
#include "common.h"
#include <algorithm>

static IDirect3D9* d3d = nullptr;
static IDirect3DDevice9* dev = nullptr;
static IDirect3DTexture9* gameTex = nullptr;   // D3DPOOL_DEFAULT, dynamic
static IDirect3DTexture9* rtTex = nullptr;     // render target for "crisp" scaling
static IDirect3DTexture9* menuTex = nullptr;
static int texW = 0, texH = 0, texAllocW = 0, texAllocH = 0;
static int rtW = 0, rtH = 0;
static bool nonPow2 = false;
static D3DPRESENT_PARAMETERS pp;
static bool needReset = false, initFailed = false, lastWindowed = true;
static uint32_t lut565[65536];
static int curVsync = -1;
static std::vector<uint32_t> bufA, bufB, bufC;

void R_RequestReset() { needReset = true; }

static int NextPow2(int v) { int p = 1; while (p < v) p <<= 1; return p; }

static bool WantExclusive() { return g_cfg.fullscreen && g_cfg.resW > 0 && g_cfg.resH > 0; }

static void ClientSize(int& w, int& h) {
    RECT r; GetClientRect(g_hwnd, &r);
    w = r.right - r.left; h = r.bottom - r.top;
    if (w < 1) w = 1; if (h < 1) h = 1;
}

static void FillPP() {
    memset(&pp, 0, sizeof pp);
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferCount = 1;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.hDeviceWindow = g_hwnd;
    pp.PresentationInterval = g_cfg.vsync ? D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;
    if (WantExclusive()) {
        pp.Windowed = FALSE;
        pp.BackBufferWidth = g_cfg.resW; pp.BackBufferHeight = g_cfg.resH;
        pp.FullScreen_RefreshRateInHz = D3DPRESENT_RATE_DEFAULT;
    } else {
        int w, h; ClientSize(w, h);
        pp.Windowed = TRUE;
        pp.BackBufferWidth = w; pp.BackBufferHeight = h;
    }
    curVsync = g_cfg.vsync;
}

static bool EnsureD3D() {
    if (d3d) return true;
    // loaded only when needed (no import of d3d9.dll): in companion mode a d3d9.dll next to MM6.exe - RTX Remix's -
    // is then not pulled in at start unless "Graphics output" asks for it
    typedef IDirect3D9* (WINAPI *Create9)(UINT);
    HMODULE m = LoadLibraryA("d3d9.dll");
    Create9 f = m ? (Create9)GetProcAddress(m, "Direct3DCreate9") : nullptr;
    d3d = f ? f(D3D_SDK_VERSION) : nullptr;
    return d3d != nullptr;
}

// the Direct3D adapter that drives the display chosen in the menu
static UINT Adapter() {
    if (!d3d) return D3DADAPTER_DEFAULT;
    HMONITOR want = Disp_Target().h;
    for (UINT i = 0; i < d3d->GetAdapterCount(); i++) if (d3d->GetAdapterMonitor(i) == want) return i;
    return D3DADAPTER_DEFAULT;
}
void R_ListModes(std::vector<std::pair<int, int>>& out) {
    out.clear();
    if (!EnsureD3D()) return;
    UINT ad = Adapter();
    UINT n = d3d->GetAdapterModeCount(ad, D3DFMT_X8R8G8B8);
    for (UINT i = 0; i < n; i++) {
        D3DDISPLAYMODE m;
        if (FAILED(d3d->EnumAdapterModes(ad, D3DFMT_X8R8G8B8, i, &m))) continue;
        if (m.Width < 640 || m.Height < 480) continue;
        std::pair<int, int> p((int)m.Width, (int)m.Height);
        if (std::find(out.begin(), out.end(), p) == out.end()) out.push_back(p);
    }
    std::sort(out.begin(), out.end());
}

static void ReleaseDefaultPool() {
    if (gameTex) { gameTex->Release(); gameTex = nullptr; }
    if (rtTex) { rtTex->Release(); rtTex = nullptr; }
    texW = texH = texAllocW = texAllocH = rtW = rtH = 0;
}

static bool Init() {
    if (dev) return true;
    if (initFailed || !g_hwnd) return false;
    for (int i = 0; i < 65536; i++) {
        int r = (i >> 11) & 31, g = (i >> 5) & 63, b = i & 31;
        lut565[i] = 0xFF000000u | ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
    }
    if (!EnsureD3D()) { initFailed = true; MessageBoxA(g_hwnd, "Direct3D 9 is not available on this system.", "MM6 DX9", MB_ICONERROR); return false; }
    FillPP();
    DWORD flags = D3DCREATE_FPU_PRESERVE | D3DCREATE_MULTITHREADED;
    const UINT ad = Adapter();
    HRESULT hr = d3d->CreateDevice(ad, D3DDEVTYPE_HAL, g_hwnd, flags | D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev);
    if (FAILED(hr)) hr = d3d->CreateDevice(ad, D3DDEVTYPE_HAL, g_hwnd, flags | D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &dev);
    if (FAILED(hr) && !pp.Windowed) {   // requested mode refused: fall back to borderless
        Log("exclusive %dx%d refused (%08x), falling back to borderless", pp.BackBufferWidth, pp.BackBufferHeight, hr);
        g_cfg.resW = g_cfg.resH = 0; Win_ApplyGeometry(); FillPP();
        hr = d3d->CreateDevice(ad, D3DDEVTYPE_HAL, g_hwnd, flags | D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &dev);
    }
    if (FAILED(hr)) {
        Log("CreateDevice failed %08x", hr);
        initFailed = true;
        MessageBoxA(g_hwnd, "Could not create a Direct3D 9 device.", "MM6 DX9", MB_ICONERROR);
        return false;
    }
    D3DCAPS9 caps; dev->GetDeviceCaps(&caps);
    nonPow2 = !(caps.TextureCaps & D3DPTEXTURECAPS_POW2) || (caps.TextureCaps & D3DPTEXTURECAPS_NONPOW2CONDITIONAL);
    lastWindowed = pp.Windowed != FALSE;
    Log("D3D9 device %dx%d %s, max texture %lux%lu", pp.BackBufferWidth, pp.BackBufferHeight,
        pp.Windowed ? "windowed" : "fullscreen", caps.MaxTextureWidth, caps.MaxTextureHeight);
    return true;
}

// ---------------------------------------------------------------- image conversion & upscaling
static void ToRGB32(const PresentSource& s, uint32_t* out) {
    uint32_t pal[256];
    if (s.bpp == 8) for (int i = 0; i < 256; i++) {
        const PALETTEENTRY* e = s.pal ? &s.pal[i] : nullptr;
        pal[i] = e ? (0xFF000000u | e->peRed << 16 | e->peGreen << 8 | e->peBlue) : (0xFF000000u | i * 0x010101);
    }
    for (int y = 0; y < s.h; y++) {
        uint32_t* d = out + (size_t)y * s.w;
        const uint8_t* row = s.bits + (size_t)y * s.pitch;
        if (s.bpp == 16) { const uint16_t* p = (const uint16_t*)row; for (int x = 0; x < s.w; x++) d[x] = lut565[p[x]]; }
        else if (s.bpp == 32) { const uint32_t* p = (const uint32_t*)row; for (int x = 0; x < s.w; x++) d[x] = p[x] | 0xFF000000u; }
        else for (int x = 0; x < s.w; x++) d[x] = pal[row[x]];
    }
}

// Scale2x / EPX: doubles the image, rounding off stair-step edges on lines and text.
static void Scale2x(const uint32_t* src, int w, int h, uint32_t* dst) {
    int dw = w * 2;
    for (int y = 0; y < h; y++) {
        const uint32_t* r0 = src + (size_t)(y > 0 ? y - 1 : y) * w;
        const uint32_t* r1 = src + (size_t)y * w;
        const uint32_t* r2 = src + (size_t)(y < h - 1 ? y + 1 : y) * w;
        uint32_t* o0 = dst + (size_t)(y * 2) * dw;
        uint32_t* o1 = o0 + dw;
        for (int x = 0; x < w; x++) {
            int xl = x > 0 ? x - 1 : x, xr = x < w - 1 ? x + 1 : x;
            uint32_t B = r0[x], D = r1[xl], E = r1[x], F = r1[xr], H = r2[x];
            if (B != H && D != F) {
                o0[x * 2]     = D == B ? D : E;
                o0[x * 2 + 1] = B == F ? F : E;
                o1[x * 2]     = D == H ? D : E;
                o1[x * 2 + 1] = H == F ? F : E;
            } else {
                o0[x * 2] = o0[x * 2 + 1] = o1[x * 2] = o1[x * 2 + 1] = E;
            }
        }
    }
}

static bool EnsureGameTex(int w, int h) {
    if (gameTex && w == texW && h == texH) return true;
    if (gameTex) { gameTex->Release(); gameTex = nullptr; }
    int aw = nonPow2 ? w : NextPow2(w), ah = nonPow2 ? h : NextPow2(h);
    if (FAILED(dev->CreateTexture(aw, ah, 1, D3DUSAGE_DYNAMIC, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &gameTex, NULL))) {
        Log("game texture %dx%d failed", aw, ah);
        return false;
    }
    texW = w; texH = h; texAllocW = aw; texAllocH = ah;
    return true;
}

static int UpscaleFactor() {
    if (g_cfg.filter != 3) return 1;
    RECT gr = Win_GameRect();
    int dh = gr.bottom - gr.top;
    return dh >= (int)g_modeH * 3 ? 4 : 2;
}

static void Upload(const PresentSource& s) {
    if (!s.bits) return;
    size_t n = (size_t)s.w * s.h;
    if (bufA.size() < n) bufA.resize(n);
    ToRGB32(s, bufA.data());
    const uint32_t* img = bufA.data(); int w = s.w, h = s.h;
    int k = UpscaleFactor();
    if (k >= 2) {
        if (bufB.size() < n * 4) bufB.resize(n * 4);
        Scale2x(img, w, h, bufB.data()); img = bufB.data(); w *= 2; h *= 2;
        if (k >= 4) {
            if (bufC.size() < n * 16) bufC.resize(n * 16);
            Scale2x(img, w, h, bufC.data()); img = bufC.data(); w *= 2; h *= 2;
        }
    }
    static int failW = 0;                       // remember a size the card refused
    if (failW && w >= failW && w > s.w) { if (w > s.w * 2 && failW > s.w * 2) { img = bufB.data(); w = s.w * 2; h = s.h * 2; } else { img = bufA.data(); w = s.w; h = s.h; } }
    if (!EnsureGameTex(w, h)) {
        if (w == s.w) return;
        failW = w;
        Log("upscaled texture %dx%d not supported, using %dx%d", w, h, s.w, s.h);
        if (w > s.w * 2 && EnsureGameTex(s.w * 2, s.h * 2)) { img = bufB.data(); w = s.w * 2; h = s.h * 2; }
        else if (EnsureGameTex(s.w, s.h)) { img = bufA.data(); w = s.w; h = s.h; }
        else return;
    }
    D3DLOCKED_RECT lr;
    if (FAILED(gameTex->LockRect(0, &lr, NULL, D3DLOCK_DISCARD))) return;
    for (int y = 0; y < h; y++) memcpy((uint8_t*)lr.pBits + y * lr.Pitch, img + (size_t)y * w, w * 4);
    gameTex->UnlockRect(0);
}

static void UploadMenu(const uint32_t* px) {
    if (!menuTex) {
        if (FAILED(dev->CreateTexture(2048, 1024, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &menuTex, NULL))) return;
    }
    D3DLOCKED_RECT lr; RECT r = {0, 0, MENU_W, MENU_H};
    if (FAILED(menuTex->LockRect(0, &lr, &r, 0))) return;
    for (int y = 0; y < MENU_H; y++) memcpy((uint8_t*)lr.pBits + y * lr.Pitch, px + y * MENU_W, MENU_W * 4);
    menuTex->UnlockRect(0);
}

// ---------------------------------------------------------------- MM6's Windows cursor, drawn at game scale
static IDirect3DTexture9* curTex = nullptr;
static HCURSOR curFor = 0;
static int curW = 0, curH = 0, curHotX = 0, curHotY = 0;

static bool BuildCursor(HCURSOR hc) {
    if (hc == curFor && curTex) return true;
    if (curTex) { curTex->Release(); curTex = nullptr; }
    curFor = hc;
    ICONINFO ii = {};
    if (!hc || !GetIconInfo(hc, &ii)) return false;
    BITMAP bm = {}; GetObjectA(ii.hbmMask, sizeof bm, &bm);
    int w = bm.bmWidth, h = ii.hbmColor ? bm.bmHeight : bm.bmHeight / 2;
    curHotX = ii.xHotspot; curHotY = ii.yHotspot;
    if (ii.hbmMask) DeleteObject(ii.hbmMask);
    if (ii.hbmColor) DeleteObject(ii.hbmColor);
    if (w <= 0 || h <= 0 || w > 256 || h > 256) return false;
    // Draw the cursor on black and on white; the difference gives exact transparency.
    BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    uint32_t *pb = nullptr, *pw = nullptr;
    HBITMAP bb = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, (void**)&pb, NULL, 0);
    HBITMAP bw = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, (void**)&pw, NULL, 0);
    HDC dc = CreateCompatibleDC(NULL);
    bool ok = bb && bw && dc;
    if (ok) {
        memset(pb, 0x00, w * h * 4); memset(pw, 0xFF, w * h * 4);
        HGDIOBJ o = SelectObject(dc, bb); DrawIconEx(dc, 0, 0, hc, w, h, 0, NULL, DI_NORMAL);
        SelectObject(dc, bw); DrawIconEx(dc, 0, 0, hc, w, h, 0, NULL, DI_NORMAL);
        SelectObject(dc, o); GdiFlush();
        int tw = NextPow2(w), th = NextPow2(h);
        ok = SUCCEEDED(dev->CreateTexture(tw, th, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &curTex, NULL));
        D3DLOCKED_RECT lr;
        if (ok && SUCCEEDED(curTex->LockRect(0, &lr, NULL, 0))) {
            for (int y = 0; y < th; y++) memset((uint8_t*)lr.pBits + y * lr.Pitch, 0, tw * 4);
            for (int y = 0; y < h; y++) {
                uint32_t* d = (uint32_t*)((uint8_t*)lr.pBits + y * lr.Pitch);
                for (int x = 0; x < w; x++) {
                    uint32_t B = pb[y * w + x], W = pw[y * w + x];
                    int out[3], diff = 0;
                    for (int c = 0; c < 3; c++) diff += (int)((W >> (c * 8)) & 255) - (int)((B >> (c * 8)) & 255);
                    int a = 255 - diff / 3; if (a > 255) a = 255; if (a < 0) a = 0;
                    for (int c = 0; c < 3; c++) {
                        int v = (B >> (c * 8)) & 255;
                        if (diff / 3 < 0) v = 255 - v;          // inverted (XOR) pixel: show its opposite
                        else if (a > 0) v = std::min(255, v * 255 / a);
                        out[c] = v;
                    }
                    d[x] = a ? ((uint32_t)a << 24 | out[2] << 16 | out[1] << 8 | out[0]) : 0;
                }
            }
            curTex->UnlockRect(0);
        } else ok = false;
        curW = w; curH = h;
    }
    if (dc) DeleteDC(dc); if (bb) DeleteObject(bb); if (bw) DeleteObject(bw);
    if (!ok && curTex) { curTex->Release(); curTex = nullptr; }
    return ok;
}

struct Vtx { float x, y, z, rhw, u, v; };
static void Quad(const RECT& r, float u1, float v1) {
    float l = r.left - 0.5f, t = r.top - 0.5f, rr = r.right - 0.5f, b = r.bottom - 0.5f;
    Vtx v[4] = {{l, t, 0, 1, 0, 0}, {rr, t, 0, 1, u1, 0}, {l, b, 0, 1, 0, v1}, {rr, b, 0, 1, u1, v1}};
    dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, v, sizeof(Vtx));
}
static void Filter(bool linear) {
    D3DTEXTUREFILTERTYPE f = linear ? D3DTEXF_LINEAR : D3DTEXF_POINT;
    dev->SetSamplerState(0, D3DSAMP_MINFILTER, f);
    dev->SetSamplerState(0, D3DSAMP_MAGFILTER, f);
}
static void Blend(bool on) {
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE, on);
    if (on) { dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); dev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA); }
}

static void SetStates() {
    dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
    dev->SetRenderState(D3DRS_LIGHTING, FALSE);
    dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    dev->SetRenderState(D3DRS_ZENABLE, FALSE);
    dev->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    dev->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
}

// "Crisp": blow the image up by a whole number with hard pixels, then smooth only the
// last fractional step. Sharp like point sampling, without uneven pixel widths.
static void DrawCrisp(const RECT& gr) {
    int dw = gr.right - gr.left, dh = gr.bottom - gr.top;
    int k = std::max(1, std::min(dw / texW, dh / texH));
    if (k > 1 && (!rtTex || rtW != texW * k || rtH != texH * k)) {
        if (rtTex) { rtTex->Release(); rtTex = nullptr; }
        if (SUCCEEDED(dev->CreateTexture(texW * k, texH * k, 1, D3DUSAGE_RENDERTARGET, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &rtTex, NULL))) {
            rtW = texW * k; rtH = texH * k;
        }
    }
    IDirect3DSurface9 *back = nullptr, *rts = nullptr;
    if (k > 1 && rtTex && SUCCEEDED(rtTex->GetSurfaceLevel(0, &rts)) && SUCCEEDED(dev->GetRenderTarget(0, &back))) {
        dev->SetRenderTarget(0, rts);
        Filter(false);
        dev->SetTexture(0, gameTex);
        Quad(RECT{0, 0, rtW, rtH}, (float)texW / texAllocW, (float)texH / texAllocH);
        dev->SetRenderTarget(0, back);
        Filter(true);
        dev->SetTexture(0, rtTex);
        Quad(gr, 1.0f, 1.0f);
    } else {
        Filter(true);
        dev->SetTexture(0, gameTex);
        Quad(gr, (float)texW / texAllocW, (float)texH / texAllocH);
    }
    if (rts) rts->Release();
    if (back) back->Release();
}

bool R_Present(const PresentSource& s) {
    if (!Init()) return false;
    HRESULT tc = dev->TestCooperativeLevel();
    if (tc == D3DERR_DEVICELOST) return false;
    int cw, ch; ClientSize(cw, ch);
    bool sizeChanged = WantExclusive() ? ((int)pp.BackBufferWidth != g_cfg.resW || (int)pp.BackBufferHeight != g_cfg.resH || pp.Windowed)
                                       : (!pp.Windowed || (int)pp.BackBufferWidth != cw || (int)pp.BackBufferHeight != ch);
    if (tc == D3DERR_DEVICENOTRESET || needReset || curVsync != g_cfg.vsync || sizeChanged) {
        needReset = false;
        ReleaseDefaultPool();
        FillPP();
        HRESULT hr = dev->Reset(&pp);
        if (FAILED(hr)) {
            Log("Reset %dx%d %s failed %08x", pp.BackBufferWidth, pp.BackBufferHeight, pp.Windowed ? "windowed" : "fullscreen", hr);
            if (!pp.Windowed) { g_cfg.resW = g_cfg.resH = 0; Win_ApplyGeometry(); needReset = true; }
            return false;
        }
        bool nowWindowed = pp.Windowed != FALSE;
        if (nowWindowed != lastWindowed) { lastWindowed = nowWindowed; Win_ApplyGeometry(); ClientSize(cw, ch); }
        Log("Reset ok: %dx%d %s", pp.BackBufferWidth, pp.BackBufferHeight, nowWindowed ? "windowed" : "fullscreen");
        if (nowWindowed && ((int)pp.BackBufferWidth != cw || (int)pp.BackBufferHeight != ch)) { needReset = true; }
    }
    static int lastFilter = -1, lastK = -1;
    int k = UpscaleFactor();
    if (s.changed || !gameTex || lastFilter != g_cfg.filter || lastK != k) { Upload(s); lastFilter = g_cfg.filter; lastK = k; }
    bool menuDirty = false;
    const uint32_t* mp = Menu_IsOpen() ? Menu_Pixels(&menuDirty) : nullptr;
    if (mp && (menuDirty || !menuTex)) UploadMenu(mp);

    dev->Clear(0, NULL, D3DCLEAR_TARGET, 0xFF000000, 1.0f, 0);
    if (SUCCEEDED(dev->BeginScene())) {
        SetStates();
        RECT gr = Win_GameRect();
        if (gameTex) {
            Blend(false);
            if (g_cfg.filter == 2) DrawCrisp(gr);
            else {
                Filter(g_cfg.filter != 0);
                dev->SetTexture(0, gameTex);
                Quad(gr, (float)texW / texAllocW, (float)texH / texAllocH);
            }
        }
        if (!mp && g_cfg.softCursor && g_gameCursorCount >= 0) {
            HCURSOR hc = (HCURSOR)GetClassLongA(g_hwnd, GCL_HCURSOR);
            POINT p; Real_GetCursorPos(&p);
            if (hc && (WindowFromPoint(p) == g_hwnd || Win_AppActive()) && BuildCursor(hc)) {
                ScreenToClient(g_hwnd, &p);
                bool inside = p.x >= 0 && p.y >= 0 && p.x < cw && p.y < ch;
                if (inside || g_cfg.fullscreen) {
                    p.x = std::max(gr.left, std::min(p.x, gr.right - 1));
                    p.y = std::max(gr.top, std::min(p.y, gr.bottom - 1));
                    float sx = (float)(gr.right - gr.left) / (s.w ? s.w : g_modeW), sy = (float)(gr.bottom - gr.top) / (s.h ? s.h : g_modeH);
                    RECT cr = {(LONG)(p.x - curHotX * sx), (LONG)(p.y - curHotY * sy),
                               (LONG)(p.x + (curW - curHotX) * sx), (LONG)(p.y + (curH - curHotY) * sy)};
                    Filter(g_cfg.filter == 1 || g_cfg.filter == 3);
                    Blend(true);
                    dev->SetTexture(0, curTex);
                    Quad(cr, (float)curW / NextPow2(curW), (float)curH / NextPow2(curH));
                }
            }
        }
        if (mp && menuTex) {
            Filter(true);
            Blend(true);
            dev->SetTexture(0, menuTex);
            Quad(gr, (float)MENU_W / 2048, (float)MENU_H / 1024);
        }
        dev->SetTexture(0, NULL);
        D3DSURFACE_DESC sd; IDirect3DSurface9* sb = nullptr;
        if (g_cfg.showStats && SUCCEEDED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &sb))) { sb->GetDesc(&sd); sb->Release(); Stats_Draw(dev, (int)sd.Width, (int)sd.Height); dev->SetTexture(0, NULL); }   // (6.60)
        dev->EndScene();
    }
    Stats_Frame();
    HRESULT pr = dev->Present(NULL, NULL, NULL, NULL);
    if (pr == D3DERR_DEVICELOST) Log("device lost");
    return true;
}
