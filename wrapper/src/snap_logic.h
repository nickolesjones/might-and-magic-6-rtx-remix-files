// Cursor snapping between on-screen targets (game coordinates, 640x480). No Windows
// dependencies: shared by companion.cpp and the tests.
#pragma once
#include <math.h>

struct SnapRect { int x, y, w, h; };

inline bool SnapInside(const SnapRect& r, float px, float py) {
    return px >= r.x && py >= r.y && px < r.x + r.w && py < r.y + r.h;
}

// Next target in a direction (0 up, 1 down, 2 left, 3 right) from (cx, cy): the closest one inside
// a ~60 degree cone, preferring targets straight ahead. -1 if none.
inline int SnapPick(const SnapRect* t, int n, float cx, float cy, int dir) {
    static const float ux[4] = {0, 0, -1, 1}, uy[4] = {-1, 1, 0, 0};
    int best = -1; float bestScore = 1e30f;
    for (int i = 0; i < n; i++) {
        if (SnapInside(t[i], cx, cy)) continue;                 // the one we're on
        float tx = t[i].x + t[i].w * 0.5f, ty = t[i].y + t[i].h * 0.5f;
        float vx = tx - cx, vy = ty - cy;
        float along = vx * ux[dir] + vy * uy[dir];
        float perp = fabsf(vx * -uy[dir] + vy * ux[dir]);
        if (along < 3) continue;
        if (perp > along * 1.75f + 10) continue;
        float score = along + perp * 2.2f;
        if (score < bestScore) { bestScore = score; best = i; }
    }
    return best;
}

// Magnet: -2 if already on a target, else the nearest target whose edge is within radius, or -1.
inline int SnapNearest(const SnapRect* t, int n, float cx, float cy, float radius) {
    int best = -1; float bestD = radius * radius;
    for (int i = 0; i < n; i++) {
        if (SnapInside(t[i], cx, cy)) return -2;
        float nx = cx < t[i].x ? t[i].x : cx > t[i].x + t[i].w ? t[i].x + t[i].w : cx;
        float ny = cy < t[i].y ? t[i].y : cy > t[i].y + t[i].h ? t[i].y + t[i].h : cy;
        float dx = nx - cx, dy = ny - cy;
        float d = dx * dx + dy * dy;
        if (d <= bestD) { bestD = d; best = i; }
    }
    return best;
}
