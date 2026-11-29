// 6.60: Statistics overlay ([Display] Statistics: 0 off, 1 FPS, 2 full). Frames are counted where MM6 DX9 hands a
// picture to the screen; the text is drawn with GDI into a small picture twice a second and laid over the frame as a
// screen-space quad (the interface layer - RTX Remix shows it over its path-traced world). CPU, RAM, VRAM and the
// graphics card's load are read on a thread of their own once a second (Windows' performance counters can take a while).
#include "common.h"
#include <d3d9.h>
#include <psapi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <string>
#include <vector>
#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <stdarg.h>

// ---------------------------------------------------------------- frame times
static LARGE_INTEGER qf;
static double StNow() { LARGE_INTEGER t; if (!qf.QuadPart) QueryPerformanceFrequency(&qf); QueryPerformanceCounter(&t); return (double)t.QuadPart * 1000.0 / (double)qf.QuadPart; }
static double lastFrameMs = 0, startMs = 0;
static std::vector<float> ft;               // frame times of the last 10 s (ring)
static std::vector<double> ftAt;
static size_t ftHead = 0;
static unsigned long long frames = 0;
static double sumSession = 0;               // ms of all frames since the first one (pauses over 1 s left out)
static volatile double partMs[4];           // MM6 DX9's own work this frame: world, sky check, pick pass, frame upload
static double partAvg[4];

void Stats_Frame() {
    double now = StNow();
    if (!startMs) startMs = now;
    if (lastFrameMs) {
        double dt = now - lastFrameMs;
        if (dt < 1000) {
            frames++; sumSession += dt;
            if (ft.size() < 4096) { ft.push_back((float)dt); ftAt.push_back(now); }
            else { ft[ftHead] = (float)dt; ftAt[ftHead] = now; ftHead = (ftHead + 1) % ft.size(); }
        }
    }
    lastFrameMs = now;
    for (int i = 0; i < 4; i++) { partAvg[i] = partAvg[i] * 0.95 + partMs[i] * 0.05; partMs[i] = 0; }
}
void Stats_Time(int part, double ms) { if (part >= 0 && part < 4) partMs[part] += ms; }
double Stats_Now() { return StNow(); }

// ---------------------------------------------------------------- system figures (own thread)
struct Sys { double cpuGame = -1, cpuAll = -1; double ramGame = 0, ramUsed = 0, ramTotal = 0; double vramUsed = -1, vramTotal = 0; double gpu = -1; };
static Sys sys; static CRITICAL_SECTION sysCs; static bool sysThread = false;
typedef LONG (WINAPI *POQ)(LPCWSTR, DWORD_PTR, PDH_HQUERY*);
typedef LONG (WINAPI *PAC)(PDH_HQUERY, LPCWSTR, DWORD_PTR, PDH_HCOUNTER*);
typedef LONG (WINAPI *PCD)(PDH_HQUERY);
typedef LONG (WINAPI *PGA)(PDH_HCOUNTER, DWORD, LPDWORD, LPDWORD, PPDH_FMT_COUNTERVALUE_ITEM_W);
static double VramTotal() {
    // the biggest graphics card's memory, as the driver reports it (64-bit even in this 32-bit game)
    double best = 0; HKEY k;
    const char* cls = "SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}";
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, cls, 0, KEY_READ | KEY_WOW64_64KEY, &k) != ERROR_SUCCESS) return 0;
    for (DWORD i = 0; i < 32; i++) {
        char sub[16]; DWORD n = sizeof sub;
        if (RegEnumKeyExA(k, i, sub, &n, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
        unsigned long long q = 0; DWORD sz = sizeof q, ty = 0; HKEY s2;
        if (RegOpenKeyExA(k, sub, 0, KEY_READ | KEY_WOW64_64KEY, &s2) == ERROR_SUCCESS) {
            if (RegQueryValueExA(s2, "HardwareInformation.qwMemorySize", NULL, &ty, (BYTE*)&q, &sz) == ERROR_SUCCESS && sz == 8) best = std::max(best, (double)q);
            else { DWORD d = 0; sz = 4; if (RegQueryValueExA(s2, "HardwareInformation.MemorySize", NULL, &ty, (BYTE*)&d, &sz) == ERROR_SUCCESS) best = std::max(best, (double)d); }
            RegCloseKey(s2);
        }
    }
    RegCloseKey(k);
    return best;
}
// sum of a wildcard counter, per graphics card (instance names start with "luid_..._phys_N"), the biggest card's
static double CardSum(PGA ga, PDH_HCOUNTER c) {
    DWORD bytes = 0, n = 0;
    if (ga(c, PDH_FMT_DOUBLE, &bytes, &n, NULL) != (LONG)PDH_MORE_DATA || !bytes) return -1;
    std::vector<BYTE> buf(bytes);
    PPDH_FMT_COUNTERVALUE_ITEM_W it = (PPDH_FMT_COUNTERVALUE_ITEM_W)buf.data();
    if (ga(c, PDH_FMT_DOUBLE, &bytes, &n, it) != ERROR_SUCCESS) return -1;
    std::vector<std::pair<std::wstring, double>> cards;
    for (DWORD i = 0; i < n; i++) {
        if (it[i].FmtValue.CStatus != ERROR_SUCCESS && it[i].FmtValue.CStatus != PDH_CSTATUS_NEW_DATA) continue;
        std::wstring nm = it[i].szName ? it[i].szName : L"";
        size_t p = nm.find(L"luid_"); std::wstring key;
        if (p != std::wstring::npos) { size_t e = nm.find(L"_phys", p); key = nm.substr(p, e == std::wstring::npos ? 30 : e - p); }
        bool found = false;
        for (auto& cd : cards) if (cd.first == key) { cd.second += it[i].FmtValue.doubleValue; found = true; break; }
        if (!found) cards.push_back({key, it[i].FmtValue.doubleValue});
    }
    double best = -1; for (auto& cd : cards) best = std::max(best, cd.second);
    return best;
}
static DWORD WINAPI SysThread(LPVOID) {
    HMODULE pdh = LoadLibraryA("pdh.dll");
    POQ oq = pdh ? (POQ)GetProcAddress(pdh, "PdhOpenQueryW") : nullptr;
    PAC ac = pdh ? (PAC)GetProcAddress(pdh, "PdhAddEnglishCounterW") : nullptr;
    PCD cd = pdh ? (PCD)GetProcAddress(pdh, "PdhCollectQueryData") : nullptr;
    PGA ga = pdh ? (PGA)GetProcAddress(pdh, "PdhGetFormattedCounterArrayW") : nullptr;
    PDH_HQUERY q = NULL; PDH_HCOUNTER cMem = NULL, cGpu = NULL;
    if (oq && ac && cd && ga && oq(NULL, 0, &q) == ERROR_SUCCESS) {
        if (ac(q, L"\\GPU Adapter Memory(*)\\Dedicated Usage", 0, &cMem) != ERROR_SUCCESS) cMem = NULL;
        if (ac(q, L"\\GPU Engine(*engtype_3D)\\Utilization Percentage", 0, &cGpu) != ERROR_SUCCESS) cGpu = NULL;
        cd(q);
    }
    double vt = VramTotal();
    FILETIME pc0, pe0, pk0, pu0, si0, sk0, su0; GetProcessTimes(GetCurrentProcess(), &pc0, &pe0, &pk0, &pu0); GetSystemTimes(&si0, &sk0, &su0);
    auto U = [](const FILETIME& f) { return (double)(((unsigned long long)f.dwHighDateTime << 32) | f.dwLowDateTime); };
    SYSTEM_INFO si; GetSystemInfo(&si); int ncpu = std::max(1, (int)si.dwNumberOfProcessors);
    double t0 = StNow();
    for (;;) {
        Sleep(1000);
        if (!g_cfg.showStats) { Sleep(500); continue; }
        Sys s;
        FILETIME pc, pe, pk, pu, sI, sK, sU;
        GetProcessTimes(GetCurrentProcess(), &pc, &pe, &pk, &pu); GetSystemTimes(&sI, &sK, &sU);
        double t1 = StNow(), wall = (t1 - t0) * 10000.0;          // in 100 ns
        double proc = (U(pk) - U(pk0)) + (U(pu) - U(pu0));
        double sysIdle = U(sI) - U(si0), sysBusy = (U(sK) - U(sk0)) + (U(sU) - U(su0));   // (kernel includes idle)
        if (wall > 0) s.cpuGame = std::min(100.0, proc * 100.0 / (wall * ncpu));
        if (sysBusy > 0) s.cpuAll = std::max(0.0, std::min(100.0, (sysBusy - sysIdle) * 100.0 / sysBusy));
        pk0 = pk; pu0 = pu; si0 = sI; sk0 = sK; su0 = sU; t0 = t1;
        PROCESS_MEMORY_COUNTERS pm = {sizeof pm};
        if (GetProcessMemoryInfo(GetCurrentProcess(), &pm, sizeof pm)) s.ramGame = (double)pm.WorkingSetSize;
        MEMORYSTATUSEX ms = {sizeof ms};
        if (GlobalMemoryStatusEx(&ms)) { s.ramTotal = (double)ms.ullTotalPhys; s.ramUsed = (double)(ms.ullTotalPhys - ms.ullAvailPhys); }
        if (q && cd(q) == ERROR_SUCCESS) {
            if (cMem) s.vramUsed = CardSum(ga, cMem);
            if (cGpu) { double g = CardSum(ga, cGpu); s.gpu = g < 0 ? -1 : std::min(100.0, g); }
        }
        s.vramTotal = vt;
        EnterCriticalSection(&sysCs); sys = s; LeaveCriticalSection(&sysCs);
    }
    return 0;
}

// ---------------------------------------------------------------- the text
static std::vector<std::string> lines;
static std::vector<COLORREF> lineCol;
static double nextText = 0;
static void Add(const std::string& s, COLORREF c = RGB(235, 235, 235)) { lines.push_back(s); lineCol.push_back(c); }
static std::string F(const char* fmt, ...) { char b[256]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a); return b; }
static void MakeText() {
    lines.clear(); lineCol.clear();
    double now = StNow();
    // FPS: last 0.5 s, last 10 s, the session; the slowest 1 % of the last 10 s
    double s05 = 0, s10 = 0; int n05 = 0, n10 = 0; std::vector<float> win;
    for (size_t i = 0; i < ft.size(); i++) {
        double age = now - ftAt[i];
        if (age <= 10000) { s10 += ft[i]; n10++; win.push_back(ft[i]); }
        if (age <= 500) { s05 += ft[i]; n05++; }
    }
    double fpsNow = n05 && s05 > 0 ? n05 * 1000.0 / s05 : 0, fps10 = n10 && s10 > 0 ? n10 * 1000.0 / s10 : 0;
    double fpsAll = frames && sumSession > 0 ? frames * 1000.0 / sumSession : 0, low1 = 0;
    if (!win.empty()) {
        std::sort(win.begin(), win.end(), std::greater<float>());
        size_t k = std::max<size_t>(1, win.size() / 100); double t = 0; for (size_t i = 0; i < k; i++) t += win[i];
        low1 = t > 0 ? k * 1000.0 / t : 0;
    }
    if (now - lastFrameMs > 1500) fpsNow = 0;
    COLORREF fc = fpsNow >= 55 ? RGB(120, 230, 120) : fpsNow >= 30 ? RGB(240, 210, 90) : RGB(250, 110, 100);
    if (g_cfg.showStats == 1) { Add(F("%.0f FPS   avg %.0f", fpsNow, fps10), fc); return; }
    Add(F("FPS %.0f   (%.1f ms)", fpsNow, fpsNow > 0 ? 1000.0 / fpsNow : 0.0), fc);
    Add(F("avg 10 s %.0f   since start %.0f   1%% low %.0f", fps10, fpsAll, low1));
    Sys s; EnterCriticalSection(&sysCs); s = sys; LeaveCriticalSection(&sysCs);
    const double GB = 1024.0 * 1024 * 1024;
    Add(s.cpuGame >= 0 ? F("CPU  game %.0f%%   PC %.0f%%", s.cpuGame, s.cpuAll) : std::string("CPU  ..."));
    if (s.ramTotal > 0) Add(F("RAM  game %.2f GB (of 4)   PC %.1f / %.1f GB", s.ramGame / GB, s.ramUsed / GB, s.ramTotal / GB));
    if (s.vramUsed >= 0) Add(s.vramTotal > 0 ? F("VRAM %.1f / %.1f GB", s.vramUsed / GB, s.vramTotal / GB) : F("VRAM %.1f GB used", s.vramUsed / GB));
    else Add("VRAM -  (needs Windows 10 1709 or newer)", RGB(170, 170, 170));
    if (s.gpu >= 0) Add(F("GPU  %.0f%% busy", s.gpu));
    Add(F("MM6 DX9 per frame: world %.1f  sky %.1f  pick %.1f  frame %.1f ms", partAvg[0], partAvg[1], partAvg[2], partAvg[3]), RGB(170, 200, 240));
    Add(g_cfg.dx9Output == 2 ? (std::string("RTX speed: ") + (g_cfg.rtxPerf == 0 ? "RTX Remix's own" : g_cfg.rtxPerf == 1 ? "balanced" : g_cfg.rtxPerf == 2 ? "fast" : "fastest")) : std::string("Normal mode (Direct3D 9)"), RGB(170, 170, 170));
}

// ---------------------------------------------------------------- the picture
static std::vector<uint32_t> px; static int pxW = 0, pxH = 0; static unsigned pxVer = 0;
static void Render() {
    HDC dc = CreateCompatibleDC(NULL);
    int fh = 15;
    HFONT f = CreateFontA(-fh, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, ANSI_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, "Segoe UI");
    HGDIOBJ of = SelectObject(dc, f);
    int w = 40, lh = fh + 3;
    for (auto& l : lines) { SIZE sz; GetTextExtentPoint32A(dc, l.c_str(), (int)l.size(), &sz); w = std::max(w, (int)sz.cx); }
    w += 16; int h = (int)lines.size() * lh + 10;
    BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    void* bits = nullptr; HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (bm && bits) {
        HGDIOBJ ob = SelectObject(dc, bm);
        memset(bits, 0, (size_t)w * h * 4);
        SetBkMode(dc, TRANSPARENT);
        for (size_t i = 0; i < lines.size(); i++) { SetTextColor(dc, lineCol[i]); TextOutA(dc, 8, 5 + (int)i * lh, lines[i].c_str(), (int)lines[i].size()); }
        GdiFlush();
        px.resize((size_t)w * h);
        const uint32_t* s = (const uint32_t*)bits;
        for (int i = 0; i < w * h; i++) {
            uint32_t c = s[i] & 0xFFFFFF; int m = std::max((int)(c >> 16) & 255, std::max((int)(c >> 8) & 255, (int)c & 255));
            // panel: dark, see-through; text: its colour, solid where it is drawn
            int a = std::max(150, m);
            if (m) { int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255; r = r * 255 / m; g = g * 255 / m; b = b * 255 / m;   // un-darken antialiased edges
                     int k = m; r = (r * k + 10 * (255 - k)) / 255; g = (g * k + 12 * (255 - k)) / 255; b = (b * k + 18 * (255 - k)) / 255;
                     px[i] = (uint32_t)a << 24 | r << 16 | g << 8 | b; }
            else px[i] = (uint32_t)a << 24 | 10 << 16 | 12 << 8 | 18;
        }
        pxW = w; pxH = h; pxVer++;
        SelectObject(dc, ob); DeleteObject(bm);
    }
    SelectObject(dc, of); DeleteObject(f); DeleteDC(dc);
}

// one texture per device it was drawn on (RTX Remix's device, our own)
struct Slot { IDirect3DDevice9* d = nullptr; IDirect3DTexture9* t = nullptr; int w = 0, h = 0; unsigned ver = 0; };
static Slot slots[2];
void Stats_Forget(IDirect3DDevice9* d, bool release) {
    for (auto& s : slots) if (s.d == d) { if (release && s.t) s.t->Release(); s = Slot(); }
}
int Stats_Held(IDirect3DDevice9* d) { for (auto& s : slots) if (s.d == d && s.t) return 1; return 0; }

// draws the statistics over the frame (inside a scene, screen space); bbW / bbH: the back buffer
void Stats_Draw(IDirect3DDevice9* d, int bbW, int bbH) {
    if (!g_cfg.showStats || !d || bbW <= 0 || bbH <= 0) return;
    if (!sysThread) { sysThread = true; InitializeCriticalSection(&sysCs); CreateThread(NULL, 0, SysThread, NULL, 0, NULL); }
    double now = StNow();
    if (now >= nextText || px.empty()) { nextText = now + 500; MakeText(); Render(); }
    if (px.empty()) return;
    Slot* s = nullptr;
    for (auto& k : slots) if (k.d == d) s = &k;
    if (!s) { for (auto& k : slots) if (!k.d) { s = &k; break; } }
    if (!s) { s = &slots[1]; *s = Slot(); }          // (an old device's texture: forgotten, never released into it)
    s->d = d;
    if (!s->t || s->w < pxW || s->h < pxH) {
        if (s->t) { s->t->Release(); s->t = nullptr; }
        int tw = std::max(512, pxW), th = std::max(256, pxH);
        if (FAILED(d->CreateTexture(tw, th, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &s->t, NULL))) { s->t = nullptr; return; }
        s->w = tw; s->h = th; s->ver = 0;
    }
    if (s->ver != pxVer) {
        D3DLOCKED_RECT lr;
        if (SUCCEEDED(s->t->LockRect(0, &lr, NULL, 0))) {
            for (int y = 0; y < s->h; y++) {
                uint32_t* o = (uint32_t*)((uint8_t*)lr.pBits + (size_t)y * lr.Pitch);
                if (y < pxH) { memcpy(o, &px[(size_t)y * pxW], (size_t)pxW * 4); memset(o + pxW, 0, (size_t)(s->w - pxW) * 4); }
                else memset(o, 0, (size_t)s->w * 4);
            }
            s->t->UnlockRect(0); s->ver = pxVer;
        }
    }
    float k = std::max(1.0f, bbH / 1080.0f);           // bigger on big screens
    float x0 = 10 * k - 0.5f, y0 = 10 * k - 0.5f, x1 = x0 + pxW * k, y1 = y0 + pxH * k;
    float u1 = (float)pxW / s->w, v1 = (float)pxH / s->h;
    struct V { float x, y, z, rhw, u, v; } q[4] = {{x0, y0, 0, 1, 0, 0}, {x1, y0, 0, 1, u1, 0}, {x0, y1, 0, 1, 0, v1}, {x1, y1, 0, 1, u1, v1}};
    d->SetVertexShader(NULL); d->SetPixelShader(NULL);
    d->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1); d->SetTexture(0, s->t);
    d->SetRenderState(D3DRS_ZENABLE, FALSE); d->SetRenderState(D3DRS_LIGHTING, FALSE); d->SetRenderState(D3DRS_FOGENABLE, FALSE);
    d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    D3DTEXTUREFILTERTYPE fl = k > 1.01f ? D3DTEXF_LINEAR : D3DTEXF_POINT;
    d->SetSamplerState(0, D3DSAMP_MINFILTER, fl); d->SetSamplerState(0, D3DSAMP_MAGFILTER, fl); d->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof(V));
}
