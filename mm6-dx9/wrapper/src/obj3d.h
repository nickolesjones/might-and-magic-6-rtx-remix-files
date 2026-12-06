// 8.48: standing alone - the Graphics Enhancer's 3D objects drawn by MM6 DX9's own 3D world (RTX Remix / GPU world).
//
// The Enhancer (36_Ships3D) replaces billboard decorations with real 3D models on every map load: their geometry is
// in its data files (MM6GE_36_<Kind>3DData.lua: textures {NAME = {W, H}}, models {name, verts {x,y,z...}, facets {v,
// bmp, valign, uorg/uarc, umin, center, bu/bv, water, invisible, ...}}), their pictures in its texture archive. With
// the Enhancer off, MM6 DX9 reads the same data (MM6_DX9_Assets\Objects first, then Scripts\Modules) and draws the
// models itself at each decoration, in the decoration's place and turn, with each facet's texture laid as the
// Enhancer lays it (MM6's texture axes for the facet's normal, its offsets); the decoration's own picture is not drawn
// (it is still there for MM6: clicking it, walking into it, its light all stay MM6's own).
// Kinds (first part): ships ("shp", on the water, turned to the decoration's direction), barrels, kegs, the fountain
// statue of New Sorpigal ("statue", its water streams flowing). [Display] Objects3D = 0 turns it off.
#pragma once
#include <string>
#include <vector>
#include <map>
#include <cmath>
#include <cstdio>
#include <array>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <functional>
#include <set>

namespace obj3d {
// ---- a small reader for the data files' Lua tables (numbers, strings, true/false, nested tables)
struct Val {
    int type = 0;                       // 0 nil 1 number 2 string 3 bool 4 table
    double n = 0; std::string s; bool b = false;
    std::vector<Val> arr; std::map<std::string, Val> map;
    const Val* get(const char* k) const { auto it = map.find(k); return it == map.end() ? nullptr : &it->second; }
    double num(const char* k, double def = 0) const { const Val* v = get(k); return v && v->type == 1 ? v->n : def; }
    bool has(const char* k) const { const Val* v = get(k); return v && !(v->type == 3 && !v->b) && v->type != 0; }
    std::string str(const char* k) const { const Val* v = get(k); return v && v->type == 2 ? v->s : std::string(); }
};
struct Parser {
    const char* p; const char* e;
    void ws() {
        for (;;) {
            while (p < e && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
            if (p + 1 < e && p[0] == '-' && p[1] == '-') { while (p < e && *p != '\n') p++; continue; }
            break;
        }
    }
    bool ident(std::string& out) {
        const char* q = p; if (q < e && (isalpha((unsigned char)*q) || *q == '_')) { while (q < e && (isalnum((unsigned char)*q) || *q == '_')) q++; out.assign(p, q); p = q; return true; }
        return false;
    }
    bool value(Val& v) {
        ws(); if (p >= e) return false;
        if (*p == '{') {
            p++; v.type = 4;
            for (;;) {
                ws(); if (p >= e) return false;
                if (*p == '}') { p++; return true; }
                // key = value, [ "key" ] = value, or a value
                const char* save = p; std::string key;
                if (*p == '[') {
                    p++; ws(); Val k; if (!value(k)) return false; ws(); if (p < e && *p == ']') p++; ws();
                    if (p < e && *p == '=') { p++; Val x; if (!value(x)) return false; v.map[k.type == 2 ? k.s : std::to_string((long long)k.n)] = std::move(x); }
                } else if (ident(key)) {
                    ws();
                    if (p < e && *p == '=' && !(p + 1 < e && p[1] == '=')) { p++; Val x; if (!value(x)) return false; v.map[key] = std::move(x); }
                    else { p = save; Val x; if (!value(x)) return false; v.arr.push_back(std::move(x)); }
                } else { Val x; if (!value(x)) return false; v.arr.push_back(std::move(x)); }
                ws(); if (p < e && (*p == ',' || *p == ';')) p++;
            }
        }
        if (*p == '"' || *p == '\'') {
            char q = *p++; v.type = 2;
            while (p < e && *p != q) { if (*p == '\\' && p + 1 < e) p++; v.s += *p++; }
            if (p < e) p++;
            return true;
        }
        std::string id;
        if (ident(id)) {
            if (id == "true") { v.type = 3; v.b = true; } else if (id == "false") { v.type = 3; v.b = false; } else v.type = 0;
            return true;
        }
        char* end = nullptr; double d = strtod(p, &end);
        if (end && end > p) { v.type = 1; v.n = d; p = end; return true; }
        return false;
    }
};
inline bool ParseFile(const std::string& path, Val& out) {
    FILE* f = fopen(path.c_str(), "rb"); if (!f) return false;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    std::string t; if (n > 0 && n < (32 << 20)) { t.resize(n); if (fread(&t[0], 1, n, f) != (size_t)n) t.clear(); }
    fclose(f);
    size_t r = t.find("return"); if (r == std::string::npos) return false;
    Parser ps{t.c_str() + r + 6, t.c_str() + t.size()};
    return ps.value(out) && out.type == 4;
}

// ---- one facet / one placed model, ready to draw
struct Tri { float x, y, z, nx, ny, nz, u, v; };
struct Group { std::string bmp; float tw = 256, th = 256; bool flow = false; float flowSp = 0; std::vector<Tri> v; };

// MM6's texture axes for a facet normal (16.16), as the Enhancer (and MM6's map data) use them
inline void UvDirs(double NX, double NY, double NZ, double& ux, double& uy, double& uz, double& vx, double& vy, double& vz) {
    auto trunc = [](double x, double d) { return x < 0 ? x + fmod(-x, d) : x - fmod(x, d); };
    if (NZ == 0) { ux = -NY / 65536; uy = NX / 65536; uz = 0; vx = 0; vy = 0; vz = -1; return; }
    if (fabs(NZ) >= 0xE6CA) { ux = 1; uy = 0; uz = 0; vx = 0; vy = -1; vz = 0; return; }
    double q = 1.0 / sqrt(NX * NX + NY * NY);
    ux = trunc(-NY * q, 1.0 / 65536); uy = trunc(NX * q, 1.0 / 65536); uz = 0; vx = 0; vy = 0; vz = -1;
}
inline void Normal(const std::vector<std::array<double, 3>>& vs, double& nx, double& ny, double& nz) {
    nx = ny = nz = 0; size_t n = vs.size();
    for (size_t i = 0; i < n; i++) { const auto& a = vs[i]; const auto& b = vs[(i + 1) % n];
        nx += (a[1] - b[1]) * (a[2] + b[2]); ny += (a[2] - b[2]) * (a[0] + b[0]); nz += (a[0] - b[0]) * (a[1] + b[1]); }
    double l = sqrt(nx * nx + ny * ny + nz * nz); if (l == 0) { nx = 0; ny = 0; nz = 1; return; }
    nx /= l; ny /= l; nz /= l;
    if (fabs(nz) < 0.002) { double h = sqrt(nx * nx + ny * ny); nx /= h; ny /= h; nz = 0; }
    else if (fabs(nx) < 0.002 && fabs(ny) < 0.002) { nx = 0; ny = 0; nz = nz > 0 ? 1 : -1; }
}
// the models of a data table placed at (px, py, pz), turned by quarter (90 degree steps), into texture groups
// (8.50) a variant's own model list (lengths / heights / layouts), placeholder textures ("@roof" -> the original's)
// and facet groups to leave out (piles standing on land), as the Enhancer's buildModels takes them
struct Opts { const Val* models = nullptr; std::map<std::string, std::string> subst; std::set<int> skip; bool xf = false; double c = 1, s = 0; };   // xf: turned to (c, s) - a torch to its wall
inline void Build(const Val& data, double px, double py, double pz, int quarter, std::map<std::string, Group>& out,
                  const std::function<bool(const std::string&, double&, double&)>& sizeOf = nullptr, const Opts* opt = nullptr) {
    const Val* models = opt && opt->models ? opt->models : data.get("models"); const Val* texs = data.get("textures");
    if (!models || models->type != 4) return;
    static const int C[4] = {1, 0, -1, 0}, S[4] = {0, 1, 0, -1};
    double c = C[quarter & 3], s = S[quarter & 3];
    if (opt && opt->xf) { c = opt->c; s = opt->s; }
    const Val* rotated = data.get("rotated"); const Val* subst = data.get("subst");
    const Val* flow = data.get("flow"); const Val* flowB = flow ? flow->get("bmps") : nullptr; double flowSp = flow ? flow->num("speed", 60) : 0;
    for (const Val& md : models->arr) {
        const Val* lv = md.get("verts"); const Val* fl = md.get("facets");
        if (!lv || !fl) continue;
        std::vector<std::array<double, 3>> verts;
        for (size_t i = 0; i + 2 < lv->arr.size(); i += 3) {
            double x = lv->arr[i].n, y = lv->arr[i + 1].n, z = lv->arr[i + 2].n;
            verts.push_back({floor(px + c * x - s * y + 0.5), floor(py + s * x + c * y + 0.5), floor(pz + z + 0.5)});
        }
        for (const Val& fd : fl->arr) {
            const Val* vi = fd.get("v"); if (!vi || vi->arr.size() < 3) continue;
            if (fd.has("invisible")) continue;
            if (opt && !opt->skip.empty()) if (const Val* gr = fd.get("group")) if (gr->type == 1 && opt->skip.count((int)gr->n)) continue;
            std::vector<std::array<double, 3>> vs; bool bad = false;
            for (const Val& k : vi->arr) { int i = (int)k.n - 1; if (i < 0 || i >= (int)verts.size()) { bad = true; break; } vs.push_back(verts[i]); }
            if (bad) continue;
            std::string bmp = fd.str("bmp");
            if (subst) { std::string r = subst->str(bmp.c_str()); if (!r.empty()) bmp = r; }
            if (opt) { auto it = opt->subst.find(bmp); if (it != opt->subst.end()) bmp = it->second; }
            if ((quarter & 1) && rotated && !fd.has("norot")) { std::string r = rotated->str(bmp.c_str()); if (!r.empty()) bmp = r; }
            double nx, ny, nz; Normal(vs, nx, ny, nz);
            double NX = floor(nx * 65536 + 0.5), NY = floor(ny * 65536 + 0.5), NZ = floor(nz * 65536 + 0.5);
            double tw = 256, th = 256;
            bool known = false;
            if (texs) if (const Val* sz = texs->get(bmp.c_str())) if (sz->arr.size() >= 2) { tw = sz->arr[0].n; th = sz->arr[1].n; known = true; }
            if (!known && sizeOf) { double w2, h2; if (sizeOf(bmp, w2, h2)) { tw = w2; th = h2; } }   // (one of MM6's own textures)
            double ux, uy, uz, vx, vy, vz; UvDirs(NX, NY, NZ, ux, uy, uz, vx, vy, vz);
            std::vector<double> ul, vl; double umin = 1e30, umax = -1e30, vmin = 1e30, vmax = -1e30;
            for (auto& v : vs) { double u = ux * v[0] + uy * v[1] + uz * v[2], w = vx * v[0] + vy * v[1] + vz * v[2];
                ul.push_back(floor(u)); vl.push_back(floor(w)); umin = std::min(umin, u); umax = std::max(umax, u); vmin = std::min(vmin, w); vmax = std::max(vmax, w); }
            double bu = 0, bv = 0;
            if (fd.has("center")) { bu = -(umin + umax) / 2 + tw / 2; bv = -(vmin + vmax) / 2 + th / 2; }
            else {
                if (fd.has("umin")) bu = -umin;
                if (const Val* o = fd.get("uorg")) if (o->arr.size() >= 4) {
                    double u0 = ux * (px + c * o->arr[0].n - s * o->arr[1].n) + uy * (py + s * o->arr[0].n + c * o->arr[1].n);
                    double u1 = ux * (px + c * o->arr[2].n - s * o->arr[3].n) + uy * (py + s * o->arr[2].n + c * o->arr[3].n);
                    bu = (u1 >= u0 ? 1 : -1) * fd.num("uarc") - u0;
                }
                if (fd.get("valign")) bv = pz + fd.num("valign");
                if (fd.get("bu")) bu = fd.num("bu");
                if (fd.get("bv")) bv = fd.num("bv");
            }
            bu = floor(bu - floor((umin + bu) / tw) * tw + 0.5); bv = floor(bv - floor((vmin + bv) / th) * th + 0.5);
            Group& g = out[bmp]; g.bmp = bmp; g.tw = (float)tw; g.th = (float)th;
            if (flowB && flowB->get(bmp.c_str())) { g.flow = true; g.flowSp = (float)flowSp; }
            // a fan of triangles (the facets are flat and convex); both sides drawn by the caller (no culling)
            auto mk = [&](size_t k) { Tri t; t.x = (float)vs[k][0]; t.y = (float)vs[k][1]; t.z = (float)vs[k][2]; t.nx = (float)nx; t.ny = (float)ny; t.nz = (float)nz;
                t.u = (float)((ul[k] + bu) / tw); t.v = (float)((vl[k] + bv) / th); return t; };
            for (size_t k = 1; k + 1 < vs.size(); k++) { g.v.push_back(mk(0)); g.v.push_back(mk(k)); g.v.push_back(mk(k + 1)); }
        }
    }
}
}  // namespace obj3d
