// 9.02: MM6 DX9's own building rebuild - every outdoor building's roofs made real, from MM6's own geometry (no data
// files, no outside art): MM6's roofs are single paper-thin faces ending flush with the walls. Each sloped roof face
// gets
//   - an overhang: its eaves carried out past the walls (along the slope, the same shingles running on),
//   - thickness: an underside of timber boards (the roof seen from below the eaves) and fascia boards round its edges,
//   - a ridge cap where two roof faces meet at the top (a rounded run of ridge tiles), gables trimmed by the fascia.
// Faces left out by the 3D-object rebuild are left alone. [Display] RemodelRoofs = 0: MM6's roofs as they were;
// RoofOverhang = 40 (units past the wall), RoofThickness = 10.
#pragma once
#include "wlod.h"
#include <map>
#include <set>
#include <vector>
#include <cmath>
#include <functional>

namespace wl {
struct RemodelOpts { float overhang = 40, thick = 10; int woodTex = -1, ridgeTex = -1; };
static inline void RemodelRoofs(Geo& g, const uint8_t* facets, int nf, const uint8_t* verts, int nv, const TexSize& size,
                                const std::function<int(int facet, const uint8_t* f)>& texOf, const RemodelOpts& o, int* nRoofs = nullptr) {
    struct P3 { float x, y, z; };
    auto V = [&](int vi) { const uint8_t* q = verts + (size_t)vi * 12; return P3{(float)Get<int32_t>(q), (float)Get<int32_t>(q + 4), (float)Get<int32_t>(q + 8)}; };
    auto isRoof = [&](const uint8_t* f) {
        float nz = Get<int32_t>(f + 8) / 65536.0f; int n = f[0x12E];
        return nz > 0.2f && nz < 0.97f && n >= 3 && n <= 20 && !(Get<uint32_t>(f + 0x1C) & (FB_INVISIBLE | FB_PORTAL));
    };
    // which edges two roof faces share (ridges, hips, valleys): no fascia there; ridges get a cap
    // (edges by position: MM6's models often repeat a corner under another number - the temple's curved roof strips)
    auto PK = [&](int vi) { P3 q = V(vi); return ((int64_t)std::lround(q.x / 2) & 0x1FFFFF) << 42 | ((int64_t)std::lround(q.y / 2) & 0x1FFFFF) << 21 | ((int64_t)std::lround(q.z / 2) & 0x1FFFFF); };
    auto EK = [&](int a, int b) { int64_t x = PK(a), y = PK(b); return x < y ? std::make_pair(x, y) : std::make_pair(y, x); };
    std::map<std::pair<int64_t, int64_t>, int> edgeUse;
    std::map<std::pair<int64_t, int64_t>, std::vector<std::pair<float, float>>> edgeDirs;   // (the downhill ways of the faces at an edge)
    std::vector<int> roofs;
    for (int i = 0; i < nf; i++) {
        const uint8_t* f = facets + (size_t)i * 0x134; if (!isRoof(f) || texOf(i, f) < 0) continue;
        roofs.push_back(i); int n = f[0x12E];
        for (int k = 0; k < n; k++) { int a = Get<int16_t>(f + 0x20 + 2 * k), b = Get<int16_t>(f + 0x20 + 2 * ((k + 1) % n)); if (a < 0 || b < 0 || a >= nv || b >= nv) continue; edgeUse[EK(a, b)]++;
            float hx = Get<int32_t>(f) / 65536.0f, hy = Get<int32_t>(f + 4) / 65536.0f, hl = sqrtf(hx * hx + hy * hy); if (hl > 1e-3f) edgeDirs[EK(a, b)].push_back({hx / hl, hy / hl}); }
    }
    if (nRoofs) *nRoofs += (int)roofs.size();
    // an edge is an eave only where the roof ends: just past it (outwards and a little down) no other roof face of the
    //  model lies (stepped roofs of overlapping strips - the temple front)
    auto roofBeyond = [&](int self, float x, float y, float z) {
        for (int j : roofs) {
            if (j == self) continue;
            const uint8_t* f = facets + (size_t)j * 0x134; int n = f[0x12E];
            float nx = Get<int32_t>(f) / 65536.0f, ny = Get<int32_t>(f + 4) / 65536.0f, nz = Get<int32_t>(f + 8) / 65536.0f, d = Get<int32_t>(f + 12) / 65536.0f;
            float pz = -(nx * x + ny * y + d) / nz; if (pz > z + 8 || pz < z - 48) continue;
            bool in = false;
            for (int k = 0, m = n - 1; k < n; m = k++) {
                int a = Get<int16_t>(f + 0x20 + 2 * k), b = Get<int16_t>(f + 0x20 + 2 * m); if (a < 0 || b < 0 || a >= nv || b >= nv) { in = false; break; }
                P3 A = V(a), B = V(b);
                if ((A.y > y) != (B.y > y) && x < (B.x - A.x) * (y - A.y) / (B.y - A.y) + A.x) in = !in;
            }
            if (in) return true;
        }
        return false;
    };
    std::map<std::pair<int64_t, int64_t>, bool> eaveOk;
    for (int i : roofs) {
        const uint8_t* f = facets + (size_t)i * 0x134; int n = f[0x12E];
        float nx = Get<int32_t>(f) / 65536.0f, ny = Get<int32_t>(f + 4) / 65536.0f, h = sqrtf(nx * nx + ny * ny); if (h < 1e-3f) continue;
        for (int k = 0; k < n; k++) {
            int a = Get<int16_t>(f + 0x20 + 2 * k), b = Get<int16_t>(f + 0x20 + 2 * ((k + 1) % n)); if (a < 0 || b < 0 || a >= nv || b >= nv) continue;
            P3 A = V(a), B = V(b); float mx = (A.x + B.x) / 2 + nx / h * 12, my = (A.y + B.y) / 2 + ny / h * 12, mz = (A.z + B.z) / 2 - 6;
            eaveOk[EK(a, b)] = !roofBeyond(i, mx, my, mz);
        }
    }
    // the way each eave corner is carried out: shared by the faces meeting there (hip corners, the strips of a round
    //  roof) - the average of their downhill directions, so the overhangs meet without gaps
    std::map<int64_t, std::pair<float, float>> outDir;
    for (int i : roofs) {
        const uint8_t* f = facets + (size_t)i * 0x134; int n = f[0x12E];
        float nx = Get<int32_t>(f) / 65536.0f, ny = Get<int32_t>(f + 4) / 65536.0f, h = sqrtf(nx * nx + ny * ny); if (h < 1e-3f) continue;
        float zmin = 1e30f; for (int k = 0; k < n; k++) { int vi = Get<int16_t>(f + 0x20 + 2 * k); if (vi >= 0 && vi < nv) zmin = std::min(zmin, V(vi).z); }
        for (int k = 0; k < n; k++) {
            int a = Get<int16_t>(f + 0x20 + 2 * k), b = Get<int16_t>(f + 0x20 + 2 * ((k + 1) % n)); if (a < 0 || b < 0 || a >= nv || b >= nv) continue;
            if (fabsf(V(a).z - zmin) > 2 || fabsf(V(b).z - zmin) > 2 || edgeUse[EK(a, b)] >= 2 || !eaveOk[EK(a, b)]) continue;
            for (int vi : {a, b}) { auto& d = outDir[PK(vi)]; d.first += nx / h; d.second += ny / h; }
        }
    }
    std::set<std::pair<int64_t, int64_t>> capped;
    auto plain = [&](int tex, P3 a, P3 b, P3 c, P3 d, float nx, float ny, float nz, float sc) {   // a quad, planar texture
        if (tex < 0) return;
        float ex[3] = {b.x - a.x, b.y - a.y, b.z - a.z}; float l = sqrtf(ex[0] * ex[0] + ex[1] * ex[1] + ex[2] * ex[2]); if (l < 1e-3f) return;
        for (float& e : ex) e /= l;
        float ey[3] = {ny * ex[2] - nz * ex[1], nz * ex[0] - nx * ex[2], nx * ex[1] - ny * ex[0]};
        auto mk = [&](P3 p) { float s = (p.x - a.x) * ex[0] + (p.y - a.y) * ex[1] + (p.z - a.z) * ex[2], t = (p.x - a.x) * ey[0] + (p.y - a.y) * ey[1] + (p.z - a.z) * ey[2];
            Vtx v(p.x, p.y, p.z, s / sc, t / sc); v.nx = nx; v.ny = ny; v.nz = nz; return v; };
        Vtx q[4] = {mk(a), mk(b), mk(c), mk(d)}; float nrm[3] = {nx, ny, nz}; g.Poly(tex, q, 4, nrm);
    };
    for (int i : roofs) {
        const uint8_t* f = facets + (size_t)i * 0x134;
        int n = f[0x12E], tex = texOf(i, f), tw, th; uint32_t bits = Get<uint32_t>(f + 0x1C);
        if (tex < 0 || !size(tex, tw, th) || tw <= 0 || th <= 0) continue;
        int bu = Get<int16_t>(f + 0x112), bv = Get<int16_t>(f + 0x114);
        Vtx p[20]; int id[20]; bool ok = true;
        for (int k = 0; k < n; k++) {
            id[k] = Get<int16_t>(f + 0x20 + 2 * k); if (id[k] < 0 || id[k] >= nv) { ok = false; break; }
            P3 q = V(id[k]);
            float u = (float)(Get<int16_t>(f + 0x48 + 2 * k) + bu) / tw, v = (float)(Get<int16_t>(f + 0x70 + 2 * k) + bv) / th;
            if (bits & FB_FLIPU) u = -u;
            if (bits & FB_FLIPV) v = -v;
            p[k] = Vtx(q.x, q.y, q.z, u, v);
        }
        if (!ok) continue;
        float N[3] = {Get<int32_t>(f) / 65536.0f, Get<int32_t>(f + 4) / 65536.0f, Get<int32_t>(f + 8) / 65536.0f};
        FixStreakUV(p, n, N, tw, th, bits);
        // the roof's texture as a plane: u, v = A s + B t + C over a basis in the face (so the overhang continues it)
        float e1[3], e2[3]; { float up[3] = {0, 0, 1}; e1[0] = up[1] * N[2] - up[2] * N[1]; e1[1] = up[2] * N[0] - up[0] * N[2]; e1[2] = 0;
            float l = sqrtf(e1[0] * e1[0] + e1[1] * e1[1]); if (l < 1e-4f) continue; e1[0] /= l; e1[1] /= l;
            e2[0] = N[1] * e1[2] - N[2] * e1[1]; e2[1] = N[2] * e1[0] - N[0] * e1[2]; e2[2] = N[0] * e1[1] - N[1] * e1[0]; }
        double ss = 0, st = 0, tt = 0, s1 = 0, t1 = 0, cnt = 0, su = 0, tu = 0, uu = 0, sv = 0, tv = 0, vv = 0;
        for (int k = 0; k < n; k++) { double s = p[k].x * e1[0] + p[k].y * e1[1] + p[k].z * e1[2], t = p[k].x * e2[0] + p[k].y * e2[1] + p[k].z * e2[2];
            ss += s * s; st += s * t; tt += t * t; s1 += s; t1 += t; cnt++; su += s * p[k].u; tu += t * p[k].u; uu += p[k].u; sv += s * p[k].v; tv += t * p[k].v; vv += p[k].v; }
        double M[3][3] = {{ss, st, s1}, {st, tt, t1}, {s1, t1, cnt}};
        double det = M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1]) - M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0]) + M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0]);
        if (fabs(det) < 1e-6) continue;
        auto solve = [&](double r0, double r1, double r2, double out[3]) {
            double R[3] = {r0, r1, r2};
            for (int c = 0; c < 3; c++) { double T[3][3]; for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) T[a][b] = b == c ? R[a] : M[a][b];
                out[c] = (T[0][0] * (T[1][1] * T[2][2] - T[1][2] * T[2][1]) - T[0][1] * (T[1][0] * T[2][2] - T[1][2] * T[2][0]) + T[0][2] * (T[1][0] * T[2][1] - T[1][1] * T[2][0])) / det; }
        };
        double cu[3], cv[3]; solve(su, tu, uu, cu); solve(sv, tv, vv, cv);
        auto roofV = [&](P3 q) { double s = q.x * e1[0] + q.y * e1[1] + q.z * e1[2], t = q.x * e2[0] + q.y * e2[1] + q.z * e2[2];
            Vtx v(q.x, q.y, q.z, (float)(cu[0] * s + cu[1] * t + cu[2]), (float)(cv[0] * s + cv[1] * t + cv[2])); v.nx = N[0]; v.ny = N[1]; v.nz = N[2]; return v; };
        // the eaves: edges along the face's lowest height, carried out along the slope
        float zmin = 1e30f, zmax = -1e30f; for (int k = 0; k < n; k++) { zmin = std::min(zmin, p[k].z); zmax = std::max(zmax, p[k].z); }
        float h = sqrtf(N[0] * N[0] + N[1] * N[1]); if (h < 1e-3f) continue;
        P3 E = {N[0] / h * o.overhang, N[1] / h * o.overhang, -o.overhang * h / N[2]};
        P3 ext[20]; bool eave[20] = {};
        for (int k = 0; k < n; k++) {
            int k1 = (k + 1) % n; auto ek = EK(id[k], id[k1]);
            if (fabsf(p[k].z - zmin) < 2 && fabsf(p[k1].z - zmin) < 2 && edgeUse[ek] < 2 && eaveOk[ek]) { eave[k] = true; }
        }
        bool moved[20] = {};
        for (int k = 0; k < n; k++) { if (eave[k]) { moved[k] = true; moved[(k + 1) % n] = true; } }
        float dx0 = N[0] / h, dy0 = N[1] / h;
        for (int k = 0; k < n; k++) {
            if (!moved[k]) { ext[k] = P3{p[k].x, p[k].y, p[k].z}; continue; }
            float ax = dx0, ay = dy0; auto it = outDir.find(PK(id[k]));
            if (it != outDir.end()) { float l = sqrtf(it->second.first * it->second.first + it->second.second * it->second.second); if (l > 1e-3f) { ax = it->second.first / l; ay = it->second.second / l; } }
            float dt = std::max(0.5f, ax * dx0 + ay * dy0), L = o.overhang / dt;
            ext[k] = P3{p[k].x + ax * L, p[k].y + ay * L, p[k].z + E.z};
        }
        for (int k = 0; k < n; k++) if (eave[k]) {                   // the overhang strip, the same shingles
            int k1 = (k + 1) % n; Vtx q[4] = {roofV({p[k].x, p[k].y, p[k].z}), roofV(ext[k]), roofV(ext[k1]), roofV({p[k1].x, p[k1].y, p[k1].z})};
            g.Poly(tex, q, 4, N);
        }
        // the underside: the whole roof (with its overhang) a board's thickness lower, timber, facing down
        P3 und[20]; for (int k = 0; k < n; k++) und[k] = {ext[k].x - N[0] * o.thick, ext[k].y - N[1] * o.thick, ext[k].z - N[2] * o.thick};
        if (o.woodTex >= 0 && n >= 3) {
            Vtx q[20]; float dn[3] = {-N[0], -N[1], -N[2]};
            for (int k = 0; k < n; k++) { const P3& a = und[n - 1 - k]; double s = a.x * e1[0] + a.y * e1[1] + a.z * e1[2], t = a.x * e2[0] + a.y * e2[1] + a.z * e2[2];
                q[k] = Vtx(a.x, a.y, a.z, (float)(s / 128.0), (float)(t / 128.0)); q[k].nx = dn[0]; q[k].ny = dn[1]; q[k].nz = dn[2]; }
            g.Poly(o.woodTex, q, n, dn);
        }
        // fascia boards on the open edges (not where another roof face joins)
        for (int k = 0; k < n; k++) {
            int k1 = (k + 1) % n; auto ek = EK(id[k], id[k1]);
            if (edgeUse[ek] >= 2) continue;
            P3 A = ext[k], B = ext[k1], A2 = und[k], B2 = und[k1];
            float dx = B.x - A.x, dy = B.y - A.y, dz = B.z - A.z;
            float on[3] = {dy * N[2] - dz * N[1], dz * N[0] - dx * N[2], dx * N[1] - dy * N[0]}; float l = sqrtf(on[0] * on[0] + on[1] * on[1] + on[2] * on[2]); if (l < 1e-3f) continue;
            for (float& c : on) c /= l;
            // (outward: away from the face's middle)
            float mx = 0, my = 0; for (int j = 0; j < n; j++) { mx += ext[j].x; my += ext[j].y; } mx /= n; my /= n;
            if (on[0] * (A.x - mx) + on[1] * (A.y - my) < 0) { for (float& c : on) c = -c; std::swap(A, B); std::swap(A2, B2); }
            plain(o.woodTex, A, B, B2, A2, on[0], on[1], on[2], 64.0f);
        }
        // ridge caps: a top edge two roof faces share, horizontal
        for (int k = 0; k < n; k++) {
            int k1 = (k + 1) % n; auto ek = EK(id[k], id[k1]);
            if (edgeUse[ek] < 2 || fabsf(p[k].z - zmax) > 2 || fabsf(p[k1].z - zmax) > 2 || capped.count(ek)) continue;
            { auto& ds = edgeDirs[ek]; bool opp = false; for (size_t x = 0; x < ds.size(); x++) for (size_t y = x + 1; y < ds.size(); y++) if (ds[x].first * ds[y].first + ds[x].second * ds[y].second < -0.3f) opp = true; if (!opp) continue; }   // (a real ridge: the faces slope away from each other)
            capped.insert(ek);
            P3 A = {p[k].x, p[k].y, p[k].z}, B = {p[k1].x, p[k1].y, p[k1].z};
            float dx = B.x - A.x, dy = B.y - A.y, l = sqrtf(dx * dx + dy * dy); if (l < 8) continue;
            float sx = -dy / l, sy = dx / l, w = 9, ht = 7; int rt = o.ridgeTex >= 0 ? o.ridgeTex : tex;
            for (int sd = -1; sd <= 1; sd += 2) {
                P3 a0 = {A.x + sx * w * sd, A.y + sy * w * sd, A.z - 2}, b0 = {B.x + sx * w * sd, B.y + sy * w * sd, B.z - 2}, a1 = {A.x, A.y, A.z + ht}, b1 = {B.x, B.y, B.z + ht};
                float nx = sx * sd * 0.7f, ny = sy * sd * 0.7f, nz = 0.7f;
                if (sd < 0) plain(rt, a0, b0, b1, a1, nx, ny, nz, 64.0f); else plain(rt, b0, a0, a1, b1, nx, ny, nz, 64.0f);
            }
        }
    }
}
}  // namespace wl
