// 8.46: standing alone - the weather's sound without the Graphics Enhancer: rain that swells and fades with the rain,
// heavier rain in a storm, thunder after the lightning. MM6 DX9 brings no sound files of its own: it plays the ones
// put into its assets folder (MM6_DX9_Assets\Sounds next to MM6.exe), and the same names in Data\ (where the
// Graphics Enhancer keeps its own) when the assets folder has none:
//   rain.wav            the rain loop (any PCM WAV, it loops)
//   heavyrain.wav       the storm's rain loop (optional: rain.wav louder without it)
//   rain_indoor.wav     the rain heard from inside (optional; indoors while it rains outside: quieter)
//   thunder*.wav        any number of thunder claps (thunder1.wav, thunder2.wav, ...), one picked at random
// The levels come from the weather MM6 DX9 hands its 3D world (Gfx_Weather): cloud / rain / storm 0..1 and the
// lightning flash. Volumes follow MM6's own sound volume (Options). [Display] WeatherSound = 0 turns it off.
#include "common.h"
#include <mmsystem.h>
#include <vector>
#include <list>
#include <string>
#include <cmath>
#include <algorithm>

bool Gfx_Weather(float& cloud, float& rain, float& storm, int& mode, bool& roof, bool& flash);
bool Gfx_Shore(float& seaD, float& seaX, float& seaY, float& rivD, float& rivX, float& rivY);
bool Gfx_Wildlife(float& duckD, float& duckX, float& duckY, float& birdD, float& birdX, float& birdY, int& takeoffs);

namespace {
struct Wav { std::vector<uint8_t> data; WAVEFORMATEX fmt = {}; bool ok = false; };
bool LoadWav(const std::string& path, Wav& w) {
    HANDLE f = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD sz = GetFileSize(f, NULL), rd = 0; std::vector<uint8_t> b(sz);
    bool r = sz > 44 && ReadFile(f, b.data(), sz, &rd, NULL) && rd == sz; CloseHandle(f);
    if (!r || memcmp(b.data(), "RIFF", 4) || memcmp(b.data() + 8, "WAVE", 4)) return false;
    size_t p = 12; bool haveFmt = false;
    while (p + 8 <= b.size()) {
        uint32_t id, len; memcpy(&id, &b[p], 4); memcpy(&len, &b[p + 4], 4);
        size_t body = p + 8; if (body + len > b.size()) len = (uint32_t)(b.size() - body);
        if (!memcmp(&b[p], "fmt ", 4) && len >= 16) { memcpy(&w.fmt, &b[body], 16); w.fmt.cbSize = 0; haveFmt = true; }
        else if (!memcmp(&b[p], "data", 4)) { w.data.assign(b.begin() + body, b.begin() + body + len); }
        p = body + len + (len & 1);
    }
    w.ok = haveFmt && w.fmt.wFormatTag == WAVE_FORMAT_PCM && !w.data.empty();
    return w.ok;
}
std::string Find(const char* name) {
    { std::string o = OwnData("Sounds", name); if (!o.empty()) return o; }   // (8.99: MM6 DX9's own)
    std::string a = ExeDirPath() + "MM6_DX9_Assets\\Sounds\\" + name, b = ExeDirPath() + "Data\\" + name;
    if (GetFileAttributesA(a.c_str()) != INVALID_FILE_ATTRIBUTES) return a;
    if (GetFileAttributesA(b.c_str()) != INVALID_FILE_ATTRIBUTES) return b;
    b = GeData(name); if (GetFileAttributesA(b.c_str()) != INVALID_FILE_ATTRIBUTES) return b;   // (8.85)
    return "";
}
// ---- 8.55: one mixer. Each waveOut stream used to have its own volume set on it - but since Windows Vista a waveOut
//  volume is the whole program's (one audio session): the rain, the surf, the stream, the ducks and the birds each set
//  it many times a second, fighting each other and pulling MM6's own sounds up and down with them. Now every sound of
//  MM6 DX9 is mixed here into one stream (44.1 kHz stereo) whose volume is never touched: each voice has its own
//  left / right gain, eased to its target sample by sample (no clicks), any PCM WAV (8 / 16 bit, mono / stereo, any
//  rate) resampled as it plays.
namespace mix {
const int RATE = 44100, FR = 1764, NB = 4;                               // 40 ms buffers, four queued
struct V { const Wav* w = nullptr; double pos = 0, step = 1; float l = 0, r = 0, tl = 0, tr = 0; bool loop = false, done = false, fadeStop = false; int id = 0; size_t frames = 0; int ch = 2, bits = 16; };
CRITICAL_SECTION cs; bool init = false; std::vector<V> vs; int nextId = 1; HWAVEOUT h = 0; WAVEHDR hd[NB]; std::vector<int16_t> buf[NB]; HANDLE ev = 0;
inline float Smp(const V& v, size_t f, int c) {
    const uint8_t* d = v.w->data.data(); size_t i = f * v.ch + (v.ch > 1 ? c : 0);
    if (v.bits == 16) return ((const int16_t*)d)[i] * (1.0f / 32768); return (d[i] - 128) * (1.0f / 128);
}
void Fill(int k) {
    static std::vector<float> acc; acc.assign(FR * 2, 0.0f);
    EnterCriticalSection(&cs);
    for (V& v : vs) {
        if (v.done) continue;
        for (int n = 0; n < FR; n++) {
            if (v.pos >= v.frames) { if (v.loop && v.frames > 1) v.pos -= v.frames; else { v.done = true; break; } }
            size_t f0 = (size_t)v.pos, f1 = f0 + 1; if (f1 >= v.frames) f1 = v.loop ? 0 : f0; float t = (float)(v.pos - f0);
            float a = Smp(v, f0, 0) * (1 - t) + Smp(v, f1, 0) * t, b = Smp(v, f0, 1) * (1 - t) + Smp(v, f1, 1) * t;
            v.l += (v.tl - v.l) * 0.0015f; v.r += (v.tr - v.r) * 0.0015f;
            acc[n * 2] += a * v.l; acc[n * 2 + 1] += b * v.r;
            v.pos += v.step;
        }
        if (v.fadeStop && v.l < 0.0005f && v.r < 0.0005f) v.done = true;
    }
    vs.erase(std::remove_if(vs.begin(), vs.end(), [](const V& v) { return v.done; }), vs.end());
    LeaveCriticalSection(&cs);
    int16_t* o = buf[k].data();
    for (int n = 0; n < FR * 2; n++) { float x = acc[n]; x = x > 1 ? 1 : x < -1 ? -1 : x; o[n] = (int16_t)(x * 32767); }
}
DWORD WINAPI Run(LPVOID) {
    for (;;) {
        WaitForSingleObject(ev, 30);
        for (int k = 0; k < NB; k++) if (hd[k].dwFlags & WHDR_DONE) { Fill(k); waveOutWrite(h, &hd[k], sizeof hd[k]); }
    }
}
bool Start() {
    if (init) return h != 0;
    init = true; InitializeCriticalSection(&cs);
    WAVEFORMATEX f = {}; f.wFormatTag = WAVE_FORMAT_PCM; f.nChannels = 2; f.nSamplesPerSec = RATE; f.wBitsPerSample = 16; f.nBlockAlign = 4; f.nAvgBytesPerSec = RATE * 4;
    ev = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (waveOutOpen(&h, WAVE_MAPPER, &f, (DWORD_PTR)ev, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) { h = 0; Diag("Sound: the mixer's output could not be opened - no MM6 DX9 sounds"); return false; }
    for (int k = 0; k < NB; k++) { buf[k].assign(FR * 2, 0); hd[k] = WAVEHDR{}; hd[k].lpData = (LPSTR)buf[k].data(); hd[k].dwBufferLength = FR * 4; waveOutPrepareHeader(h, &hd[k], sizeof hd[k]); waveOutWrite(h, &hd[k], sizeof hd[k]); }
    HANDLE t = CreateThread(NULL, 0, Run, NULL, 0, NULL); if (t) { SetThreadPriority(t, THREAD_PRIORITY_ABOVE_NORMAL); CloseHandle(t); }
    Diag("Sound: one mixer for all of MM6 DX9's sounds (44.1 kHz stereo; the program's volume left alone)");
    return true;
}
int Play(const Wav& w, bool loop, float l, float r, bool rampIn) {
    if (!w.ok || !Start()) return 0;
    V v; v.w = &w; v.ch = std::max<int>(1, w.fmt.nChannels); v.bits = w.fmt.wBitsPerSample == 8 ? 8 : 16;
    v.frames = w.data.size() / std::max<int>(1, w.fmt.nBlockAlign); v.step = (double)w.fmt.nSamplesPerSec / RATE; v.loop = loop;
    v.tl = l; v.tr = r; v.l = rampIn ? 0 : l; v.r = rampIn ? 0 : r;
    if (v.frames < 2) return 0;
    EnterCriticalSection(&cs); v.id = nextId++; vs.push_back(v); LeaveCriticalSection(&cs);
    return v.id;
}
void Set(int id, float l, float r) { if (!id || !init) return; EnterCriticalSection(&cs); for (V& v : vs) if (v.id == id) { v.tl = l; v.tr = r; } LeaveCriticalSection(&cs); }
void Stop(int id, bool fade) { if (!id || !init) return; EnterCriticalSection(&cs); for (V& v : vs) if (v.id == id) { if (fade) { v.tl = v.tr = 0; v.fadeStop = true; } else v.done = true; } LeaveCriticalSection(&cs); }
bool Playing(int id) { if (!id || !init) return false; bool p = false; EnterCriticalSection(&cs); for (V& v : vs) if (v.id == id && !v.done) p = true; LeaveCriticalSection(&cs); return p; }
}
// one looping channel (a mixer voice with its own volume)
struct Loop {
    Wav w; int id = 0; float vol = -1; bool tried = false;
    void Load(const char* name) { if (tried) return; tried = true; std::string p = Find(name); if (!p.empty() && LoadWav(p, w)) Diag("Weather sound: %s", p.c_str()); }
    void Set(float v) {
        if (!w.ok) return;
        v = std::max(0.0f, std::min(1.0f, v));
        if (v < 0.005f) { if (id) { mix::Stop(id, true); id = 0; } vol = 0; return; }
        if (!id || !mix::Playing(id)) { id = mix::Play(w, true, v, v, true); vol = v; return; }
        if (fabsf(v - vol) > 0.005f) { mix::Set(id, v, v); vol = v; }
    }
};
Loop rain, heavy, inside;
std::vector<Wav> thunder; bool thunderTried = false;
DWORD clapAt = 0; bool lastFlash = false; float clapVol = 1;
void LoadThunder() {
    if (thunderTried) return; thunderTried = true;
    for (const char* dir : {EnhancerLookFirst() ? "MM6_DX9_Assets\\Sounds\\" : "MM6_DX9_Data\\Sounds\\", EnhancerLookFirst() ? "MM6_DX9_Data\\Sounds\\" : "MM6_DX9_Assets\\Sounds\\", "Data\\"}) {
        WIN32_FIND_DATAA fd; HANDLE f = FindFirstFileA((ExeDirPath() + dir + "thunder*.wav").c_str(), &fd);
        if (f == INVALID_HANDLE_VALUE) continue;
        do { Wav w; if (LoadWav(ExeDirPath() + dir + fd.cFileName, w)) thunder.push_back(std::move(w)); } while (FindNextFileA(f, &fd) && thunder.size() < 16);
        FindClose(f);
        if (!thunder.empty()) { Diag("Weather sound: %d thunder claps from %s", (int)thunder.size(), dir); break; }
    }
}
void Clap1(float v) {
    if (thunder.empty()) return;
    const Wav& w = thunder[(size_t)(GetTickCount() / 7) % thunder.size()];
    v = std::max(0.0f, std::min(1.0f, v)); mix::Play(w, false, v, v, false);
}
// ---- 8.52: the shore - the surf near the sea (beach.wav: played through, a pause of 3-8 s, again) and the stream near
//  flowing water (river.wav: copies overlapping 1.5 s, so it never breaks), louder the nearer, to the side it is on.
//  Files: MM6_DX9_Assets\Sounds\beach.wav / river.wav, else the Enhancer's (Data\MM6GraphicsEnhancer-Beach.wav / -River.wav).
struct Voice { int id = 0; DWORD start = 0, ms = 0; };
struct Ambient {
    Wav w; bool tried = false; std::list<Voice> v; float vol = 0, pan = 0; DWORD nextAt = 0, quietSince = 0;
    void Load(const char* a, const char* b) { if (tried) return; tried = true; std::string p = Find(a); if (p.empty()) p = Find(b);
        if (!p.empty() && LoadWav(p, w)) Diag("Shore sound: %s", p.c_str()); }
    DWORD Ms() const { return w.fmt.nAvgBytesPerSec ? (DWORD)((uint64_t)w.data.size() * 1000 / w.fmt.nAvgBytesPerSec) : 0; }
    void Gains(float& l, float& r) const { l = std::max(0.0f, std::min(1.0f, vol * std::min(1.0f, 1 - pan * 0.7f))); r = std::max(0.0f, std::min(1.0f, vol * std::min(1.0f, 1 + pan * 0.7f))); }
    bool Start() { float l, r; Gains(l, r); int id = mix::Play(w, false, l, r, false); if (!id) return false; Voice x; x.id = id; x.start = GetTickCount(); x.ms = Ms(); v.push_back(x); return true; }
    void Prune(bool all) { for (auto it = v.begin(); it != v.end();) { if (all || !mix::Playing(it->id)) { if (all) mix::Stop(it->id, true); it = v.erase(it); } else ++it; } }
    // target 0..1, the side (-1 left .. 1 right); overlap: the next copy that long before the end (0: one at a time, then a pause)
    void Tick(float target, float side, DWORD dt, DWORD overlap) {
        if (!w.ok) return;
        DWORD now = GetTickCount();
        vol += (target - vol) * std::min(1.0f, dt / (target > vol ? 900.0f : 1500.0f)); pan += (side - pan) * std::min(1.0f, dt / 400.0f);
        Prune(false);
        if (vol < 0.004f && target <= 0) { if (!quietSince) quietSince = now; if (now - quietSince > 1500) { Prune(true); vol = 0; } return; }
        quietSince = 0;
        if (overlap) { if (v.empty() || now - v.back().start > v.back().ms - std::min(v.back().ms, overlap)) Start(); }
        else if (v.empty() && (int)(now - nextAt) >= 0) { if (Start()) nextAt = now + Ms() + 3000 + (now * 2654435761u >> 8) % 5000; }
        float l, r; Gains(l, r); for (auto& x : v) mix::Set(x.id, l, r);
    }
};
Ambient beach, river, quack, chirp, chirp2, flutter;      // (8.54: the wildlife's)
float Near(float d, float nearD, float farD) { float k = (farD - d) / (farD - nearD); k = k < 0 ? 0 : k > 1 ? 1 : k; return k * sqrtf(k); }
int32_t I4(uint32_t a) { return IsBadReadPtr((void*)(uintptr_t)a, 4) ? INT32_MIN : *(volatile int32_t*)(uintptr_t)a; }
float Smooth(float a, float b, float x) { float t = (x - a) / (b - a); t = t < 0 ? 0 : t > 1 ? 1 : t; return t * t * (3 - 2 * t); }
}

// (the game's ticks stop on MM6's main menu and in loading: a watchdog quiets the loops when no tick came for 0.6 s)
static volatile LONG lastTick = 0; static CRITICAL_SECTION sndCs; static bool sndInit = false;
static DWORD WINAPI Watch(LPVOID) {
    for (;;) { Sleep(200);
        if (GetTickCount() - (DWORD)lastTick > 600) { EnterCriticalSection(&sndCs); rain.Set(0); heavy.Set(0); inside.Set(0); beach.Prune(true); beach.vol = 0; river.Prune(true); river.vol = 0; quack.Prune(true); quack.vol = 0; chirp.Prune(true); chirp.vol = 0; chirp2.Prune(true); chirp2.vol = 0; flutter.Prune(true); LeaveCriticalSection(&sndCs); } }
}
extern "C" int WINAPI MM6DX9_WxSoundTick() {
    if (!DxIni("WeatherSound", 1)) { if (sndInit) { EnterCriticalSection(&sndCs); rain.Set(0); heavy.Set(0); inside.Set(0); LeaveCriticalSection(&sndCs); } return 0; }
    if (!sndInit) { InitializeCriticalSection(&sndCs); sndInit = true; HANDLE t = CreateThread(NULL, 0, Watch, NULL, 0, NULL); if (t) CloseHandle(t); }
    InterlockedExchange(&lastTick, (LONG)GetTickCount());
    struct Lk { Lk() { EnterCriticalSection(&sndCs); } ~Lk() { LeaveCriticalSection(&sndCs); } } lk;
    rain.Load("rain.wav"); heavy.Load("heavyrain.wav"); inside.Load("rain_indoor.wav"); LoadThunder();
    float c = 0, r = 0, s = 0; int mode = 0; bool roof = false, flash = false;
    if (!Gfx_Weather(c, r, s, mode, roof, flash)) { c = r = s = 0; flash = false; }
    if (mode >= 5) { r = 0; s = 0; }                                    // (8.84: snow and sand storms - no rain heard)
    // heard in the game only (MM6's main menu silent); MM6's own sound volume (0..9)
    bool inGame = I4(0x5F811C) == -1;
    int sv = IsBadReadPtr((void*)0x6107E3, 1) ? 9 : *(volatile uint8_t*)0x6107E3;
    float master = inGame ? std::max(0, std::min(9, sv)) / 9.0f : 0.0f;
    bool indoor = I4(0x6107D4) == 1;
    float gain = Smooth(0, 0.3f, r) * (0.45f + 0.55f * r) * master;
    float heavyK = heavy.w.ok ? Smooth(0.3f, 0.8f, s) : 0;
    if (indoor && inside.w.ok) { rain.Set(0); heavy.Set(0); inside.Set(gain * 0.7f); }
    else {
        float in = indoor ? 0.35f : 1.0f;
        inside.Set(0);
        rain.Set(gain * in * (1 - heavyK) * (heavy.w.ok ? 1.0f : 1.0f + 0.4f * s));
        heavy.Set(gain * in * heavyK);
    }
    // thunder: a moment after each flash (sound is slower than light), louder in a strong storm
    DWORD now = GetTickCount();
    if (flash && !lastFlash && !clapAt && master > 0) { clapAt = now + 300 + (now * 37) % 2200; clapVol = (0.55f + 0.45f * s) * master * (indoor ? 0.5f : 1.0f); }
    lastFlash = flash;
    if (clapAt && (int)(now - clapAt) >= 0) { clapAt = 0; Clap1(clapVol); }
    // the shore (outdoors, in the game; [Display] ShoreSound = 0 off)
    if (!DxIni("ShoreSound", 1)) { beach.Tick(0, 0, 250, 0); river.Tick(0, 0, 250, 1500); }
    else {
        beach.Load("beach.wav", "MM6GraphicsEnhancer-Beach.wav"); river.Load("river.wav", "MM6GraphicsEnhancer-River.wav");
        static DWORD lastS = 0; DWORD dt = lastS ? std::min<DWORD>(250, now - lastS) : 0; lastS = now;
        float sd, sx = 0, sy = 0, rd, rx = 0, ry = 0; bool ok = !indoor && master > 0 && Gfx_Shore(sd, sx, sy, rd, rx, ry);
        int dir = I4(0x908CA4); float yaw = (dir == INT32_MIN ? 0 : dir & 2047) * 3.14159265f / 1024;
        auto side = [&](float x, float y) { return x * sinf(yaw) - y * cosf(yaw); };
        float rainHush = 1 - 0.5f * Smooth(0.3f, 1, r);                   // (the rain covers part of it)
        beach.Tick(ok ? 0.8f * Near(sd, 400, 3000) * master * rainHush : 0, ok ? side(sx, sy) : 0, dt, 0);
        river.Tick(ok ? 0.4f * Near(rd, 300, 2200) * master * rainHush : 0, ok ? side(rx, ry) : 0, dt, 1500);
    }
    // 8.54: the wildlife - ducks quacking near their group, sparrows chirping where they rest, a flutter when they fly off
    {
        quack.Load("ducks.wav", "MM6GraphicsEnhancer-Ducks.wav"); chirp.Load("birdchirp.wav", "MM6GraphicsEnhancer-BirdChirp2.wav"); flutter.Load("birdflutter.wav", "MM6GraphicsEnhancer-BirdFlutter.wav"); chirp2.Load("birdchirp2.wav", "MM6GraphicsEnhancer-BirdChirp3.wav");
        static DWORD lastW = 0; DWORD dtw = lastW ? std::min<DWORD>(250, now - lastW) : 0; lastW = now;
        float dd = 1e9f, dx = 0, dy = 0, bd = 1e9f, bx = 0, by = 0; int offs = 0;
        bool ok = !indoor && master > 0 && DxIni("Wildlife", 1) && Gfx_Wildlife(dd, dx, dy, bd, bx, by, offs);
        int dir = I4(0x908CA4); float yaw = (dir == INT32_MIN ? 0 : dir & 2047) * 3.14159265f / 1024;
        auto side = [&](float x, float y) { return x * sinf(yaw) - y * cosf(yaw); };
        quack.Tick(ok ? 0.5f * Near(dd, 250, 2200) * master : 0, ok ? side(dx, dy) : 0, dtw, 1200);
        // (8.63: the Enhancer's two chirp recordings in turn, a few seconds each)
        bool second = chirp2.w.ok && ((now / 7000) & 1);
        float cv = ok ? 0.45f * Near(bd, 200, 1800) * master : 0, cs = ok ? side(bx, by) : 0;
        chirp.Tick(second ? 0 : cv, cs, dtw, 1200); chirp2.Tick(second ? cv : 0, cs, dtw, 1200);
        flutter.Prune(false);
        if (ok && offs > 0 && flutter.w.ok && flutter.v.size() < 3) { flutter.vol = 0.6f * master; flutter.pan = 0; flutter.Start(); }
    }

    return 1;
}
