#include "ModelBreak.h"
#include "ModelImport.h"
#include "../engine/Assets.h"
#include "../engine/Components.h"
#include "../engine/Hull.h"
#include "../engine/Prefabs.h"
#include "../engine/Scene.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <functional>
#include <map>
#include <random>
#include <set>
#include <thread>
#include <unordered_map>

namespace fs = std::filesystem;
namespace {
Vec4 Cross3(const Vec4& a, const Vec4& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0 }; }

// ---------------------------------------------------------------- the inside of a 3D model, as tetrahedra
using P3 = std::array<double, 3>; using P4 = std::array<double, 4>; using Tet = std::array<uint32_t, 4>;
struct Corner3 { Vec4 p, core; float reach = 1; };

// The Delaunay tetrahedra of points: the lower side of their hull on a paraboloid.
std::vector<Tet> Delaunay(const std::vector<Corner3>& points) {
    std::vector<P4> p; unsigned seed = 4321; auto shake = [&] { seed = seed * 1664525u + 1013904223u; return ((seed >> 8 & 0xFFFF) / 65535.0 - 0.5) * 2e-6; }; for (auto& q : points) { P4 x{ q.p.x + shake(), q.p.y + shake(), q.p.z + shake(), 0 }; x[3] = x[0] * x[0] + x[1] * x[1] + x[2] * x[2]; p.push_back(x); }
    const uint32_t n = (uint32_t)p.size(); for (const P3& f : { P3{ -30, -30, -30 }, P3{ 90, -30, -30 }, P3{ -30, 90, -30 }, P3{ -30, -30, 90 } }) p.push_back({ f[0], f[1], f[2], f[0] * f[0] + f[1] * f[1] + f[2] * f[2] });      // a large one around everything
    struct Cell { Tet v; P4 n; double d; }; std::vector<Cell> cells;
    auto add = [&](Tet v) {
        P4 e[3]; for (int i = 0; i < 3; i++) for (int k = 0; k < 4; k++) e[i][k] = p[v[i + 1]][k] - p[v[0]][k]; auto det = [&](int a, int b, int c) { return e[0][a] * (e[1][b] * e[2][c] - e[1][c] * e[2][b]) - e[0][b] * (e[1][a] * e[2][c] - e[1][c] * e[2][a]) + e[0][c] * (e[1][a] * e[2][b] - e[1][b] * e[2][a]); };
        P4 m{ det(1, 2, 3), -det(0, 2, 3), det(0, 1, 3), -det(0, 1, 2) }; if (m[3] > 0) for (double& x : m) x = -x; double d = 0; for (int k = 0; k < 4; k++) d += m[k] * p[v[0]][k]; cells.push_back({ v, m, d }); };
    add({ n, n + 1, n + 2, n + 3 }); std::unordered_map<uint64_t, std::pair<std::array<uint32_t, 3>, int>> rim;
    for (uint32_t i = 0; i < n; i++) {
        rim.clear(); const P4 q = p[i]; for (size_t c = 0; c < cells.size();) {
            const Cell& k = cells[c]; if (k.n[0] * q[0] + k.n[1] * q[1] + k.n[2] * q[2] + k.n[3] * q[3] <= k.d) { c++; continue; }
            for (int s = 0; s < 4; s++) { std::array<uint32_t, 3> f; int m = 0; for (int x = 0; x < 4; x++) if (x != s) f[m++] = k.v[x]; std::sort(f.begin(), f.end()); auto& r = rim[(uint64_t(f[0]) << 42) | (uint64_t(f[1]) << 21) | f[2]]; r.first = f; r.second++; } cells[c] = cells.back(); cells.pop_back();
        }
        for (auto& r : rim) if (r.second.second == 1) add({ r.second.first[0], r.second.first[1], r.second.first[2], i });
    }
    std::vector<Tet> r; for (auto& c : cells) if (c.v[0] < n && c.v[1] < n && c.v[2] < n && c.v[3] < n) r.push_back(c.v); return r;
}
void Shared(size_t count, const std::function<void(size_t)>& work) { std::atomic<size_t> next{ 0 }; auto run = [&] { for (size_t i; (i = next++) < count;) work(i); }; std::vector<std::thread> crew; for (unsigned i = 1; i < std::min(std::thread::hardware_concurrency(), 8u); i++) crew.emplace_back(run); run(); for (auto& t : crew) t.join(); }

// Tetrahedra that fill the model. Its long edges are divided until each of them is also an edge of these.
struct Filling { std::vector<Corner3> points; std::vector<Tet> tets; };
Filling Fill(const std::vector<Corner3>& corners, const std::vector<uint32_t>& tris) {
    Filling f; f.points = corners; std::set<std::pair<uint32_t, uint32_t>> edges; for (size_t i = 0; i < tris.size(); i++) { const uint32_t a = tris[i], b = tris[i - i % 3 + (i + 1) % 3]; if (a != b) edges.insert(std::minmax(a, b)); } std::vector<Tet> all;
    for (int round = 0;; round++) {
        all = Delaunay(f.points); if (round == 4 || f.points.size() > 12000) break; std::set<std::pair<uint32_t, uint32_t>> there; for (auto& t : all) for (int i = 0; i < 4; i++) for (int k = i + 1; k < 4; k++) there.insert(std::minmax(t[i], t[k]));
        std::vector<std::pair<uint32_t, uint32_t>> lost; for (auto& e : edges) if (!there.count(e) && Length(f.points[e.first].p - f.points[e.second].p) > 0.01f) lost.push_back(e); if (lost.empty()) break;
        for (auto& e : lost) { const auto &a = f.points[e.first], &b = f.points[e.second]; const uint32_t n = (uint32_t)f.points.size(); const Corner3 m{ (a.p + b.p) * 0.5f, (a.core + b.core) * 0.5f, (a.reach + b.reach) * 0.5f }; f.points.push_back(m); edges.erase(e); edges.insert(std::minmax(e.first, n)); edges.insert(std::minmax(e.second, n)); }
    }
    std::vector<char> in(all.size()); Shared((all.size() + 63) / 64, [&](size_t block) {
        for (size_t t = block * 64; t < std::min(all.size(), block * 64 + 64); t++) {
            Vec4 c; for (uint32_t i : all[t]) c += f.points[i].p * 0.25f; const Vec4 a = f.points[all[t][0]].p; if (std::fabs(Dot(f.points[all[t][1]].p - a, Cross3(f.points[all[t][2]].p - a, f.points[all[t][3]].p - a))) < 1e-9f) continue;
            double turns = 0; for (size_t i = 0; i < tris.size(); i += 3) { const Vec4 x = corners[tris[i]].p - c, y = corners[tris[i + 1]].p - c, z = corners[tris[i + 2]].p - c; const float lx = Length(x), ly = Length(y), lz = Length(z); turns += std::atan2(Dot(x, Cross3(y, z)), lx * ly * lz + Dot(x, y) * lz + Dot(y, z) * lx + Dot(z, x) * ly); } in[t] = std::fabs(turns) > kPi;
        } });
    for (size_t t = 0; t < all.size(); t++) if (in[t]) { auto v = all[t]; std::sort(v.begin(), v.end()); f.tets.push_back(v); } return f;
}

// ---------------------------------------------------------------- cutting in 4D
struct Bit { Vertex4 c[4]; int look; };             // a tetrahedron of the surface
struct Cell5 { Vec4 p[5]; };                        // a small part of the inside: a simplex of 4D
Vertex4 Between(const Vertex4& a, const Vertex4& b, float t) { return { Lerp(a.p, b.p, t), Lerp(a.n, b.n, t), Lerp(a.t, b.t, t) }; }
double Side(const Vec4& p, const Vec4& n, double d) { return (double)p.x * n.x + (double)p.y * n.y + (double)p.z * n.z + (double)p.w * n.w - d; }
Vec4 Across(const Bit& t) { const Vec4 a = t.c[1].p - t.c[0].p, b = t.c[2].p - t.c[0].p, c = t.c[3].p - t.c[0].p; auto det = [&](int i, int j, int k) { return a[i] * (b[j] * c[k] - b[k] * c[j]) - a[j] * (b[i] * c[k] - b[k] * c[i]) + a[k] * (b[i] * c[j] - b[j] * c[i]); }; return { det(1, 2, 3), -det(0, 2, 3), det(0, 1, 3), -det(0, 1, 2) }; }      // length: six times its size
// A flat convex part of the surface. It stays whole while planes cut it and becomes tetrahedra only at the end, so there are few of them.
struct Solid3 { std::vector<Vertex4> v; std::vector<std::vector<int>> faces; };
const std::vector<std::vector<int>> kTetFaces = { { 0, 1, 2 }, { 0, 3, 1 }, { 1, 3, 2 }, { 0, 2, 3 } }, kPrismFaces = { { 0, 1, 2 }, { 3, 5, 4 }, { 0, 3, 4, 1 }, { 1, 4, 5, 2 }, { 2, 5, 3, 0 } };
struct HalfSpace { Vec4 n; double d; };
// The way around a face, from its sides in any order. Empty if they do not close.
std::vector<int> Loop(const std::vector<std::pair<int, int>>& sides) {
    std::vector<int> r; std::vector<char> used(sides.size()); if (sides.size() < 3) return r; r.push_back(sides[0].first); int at = sides[0].second; used[0] = 1;
    while (at != r[0]) { r.push_back(at); bool found = false; for (size_t i = 0; i < sides.size() && !found; i++) if (!used[i] && (sides[i].first == at || sides[i].second == at)) { at = sides[i].first == at ? sides[i].second : sides[i].first; used[i] = 1; found = true; } if (!found) return {}; } return r;
}
bool Cut(Solid3& s, const HalfSpace& p) {            // keeps what is below; false if nothing is
    std::vector<double> side; bool in = false, out = false; for (auto& v : s.v) { side.push_back(Side(v.p, p.n, p.d)); (side.back() <= 0 ? in : out) = true; } if (!out) return true; if (!in) return false;
    Solid3 r; std::vector<int> to(s.v.size(), -1); std::map<std::pair<int, int>, int> cuts; std::vector<std::pair<int, int>> edge;
    auto keep = [&](int i) { if (to[i] < 0) { to[i] = (int)r.v.size(); r.v.push_back(s.v[i]); } return to[i]; }; auto cross = [&](int a, int b) { if (side[a] > 0) std::swap(a, b); auto f = cuts.emplace(std::make_pair(a, b), (int)r.v.size()); if (f.second) r.v.push_back(Between(s.v[a], s.v[b], (float)(side[a] / (side[a] - side[b])))); return f.first->second; };
    for (auto& f : s.faces) { std::vector<int> g; int leaves = -1, enters = -1; for (size_t i = 0; i < f.size(); i++) { const int a = f[i], b = f[(i + 1) % f.size()]; if (side[a] <= 0) g.push_back(keep(a)); if ((side[a] <= 0) != (side[b] <= 0)) { const int c = cross(a, b); g.push_back(c); (side[a] <= 0 ? leaves : enters) = c; } } if (leaves >= 0 && enters >= 0 && leaves != enters) edge.push_back({ enters, leaves }); if (g.size() > 2) r.faces.push_back(std::move(g)); }
    auto lid = Loop(edge); if (lid.size() > 2) r.faces.push_back(std::move(lid)); s = std::move(r); return true;
}
void Divide(const Solid3& s, int look, std::vector<Bit>& to) {
    if (s.v.size() == 4 && s.faces.size() == 4) { to.push_back({ { s.v[0], s.v[1], s.v[2], s.v[3] }, look }); return; }
    std::vector<int> used(s.v.size()); for (auto& f : s.faces) for (int i : f) used[i]++; const int top = int(std::max_element(used.begin(), used.end()) - used.begin());
    for (auto& f : s.faces) if (std::find(f.begin(), f.end(), top) == f.end()) for (size_t i = 1; i + 1 < f.size(); i++) { const Bit b{ { s.v[top], s.v[f[0]], s.v[f[i]], s.v[f[i + 1]] }, look }; if (Length(Across(b)) > 1e-10f) to.push_back(b); }
}
bool Within(Solid3& s, const std::vector<HalfSpace>& planes, size_t skip) { for (size_t i = 0; i < planes.size(); i++) if (i != skip && !Cut(s, planes[i])) return false; return true; }
// Where the plane goes through a small part of the inside there is new surface. The three directions u span the plane.
void LidOf(const Cell5& c, const std::vector<HalfSpace>& planes, size_t which, const Vec4 (&u)[3], bool mapped, int look, std::vector<Bit>& to) {
    const Vec4 n = planes[which].n; double side[5]; int in[5], out[5], a = 0, b = 0; for (int k = 0; k < 5; k++) { side[k] = Side(c.p[k], n, planes[which].d); if (side[k] <= 0) in[a++] = k; else out[b++] = k; } if (!a || !b) return;
    Solid3 s; auto cut = [&](int x, int y) { Vertex4 v; v.p = Lerp(c.p[x], c.p[y], (float)(side[x] / (side[x] - side[y]))); v.n = n; if (mapped) v.t = { Dot(v.p, u[0]), Dot(v.p, u[1]), 0, 1 }; s.v.push_back(v); };
    if (a == 1 || b == 1) { for (int i = 0; i < a; i++) for (int k = 0; k < b; k++) cut(in[i], out[k]); s.faces = kTetFaces; }
    else { if (a == 2) for (int i = 0; i < 2; i++) for (int k = 0; k < 3; k++) cut(in[i], out[k]); else for (int k = 0; k < 2; k++) for (int i = 0; i < 3; i++) cut(in[i], out[k]); s.faces = kPrismFaces; }
    if (Within(s, planes, which)) Divide(s, look, to);
}
// The same for a tetrahedron taken along W, which is one part with six sides and not four simplices: that gives far fewer tetrahedra.
struct Prism4 { Vec4 p[8]; };                       // the first four corners at one place along W, then the same four further on
void Lid(const Prism4& c, const std::vector<HalfSpace>& planes, size_t which, const Vec4 (&u)[3], bool mapped, int look, std::vector<Bit>& to) {
    const Vec4 n = planes[which].n; double side[8]; int below = 0; for (int k = 0; k < 8; k++) below += (side[k] = Side(c.p[k], n, planes[which].d)) <= 0; if (!below || below == 8) return;
    Solid3 s; int at[8][8]; for (auto& x : at) for (int& y : x) y = -1; auto cut = [&](int x, int y) { if (side[x] > 0) std::swap(x, y); if (at[x][y] < 0) { at[x][y] = (int)s.v.size(); Vertex4 v; v.p = Lerp(c.p[x], c.p[y], (float)(side[x] / (side[x] - side[y]))); v.n = n; if (mapped) v.t = { Dot(v.p, u[0]), Dot(v.p, u[1]), 0, 1 }; s.v.push_back(v); } return at[x][y]; };
    bool odd = false; auto face = [&](std::initializer_list<int> f, std::vector<std::pair<int, int>>& sides) { int got[4], count = 0; const int* q = f.begin(); for (size_t i = 0; i < f.size(); i++) if ((side[q[i]] <= 0) != (side[q[(i + 1) % f.size()]] <= 0)) got[count++] = cut(q[i], q[(i + 1) % f.size()]); if (count == 2) sides.push_back({ got[0], got[1] }); else if (count) odd = true; };
    for (int x = 0; x < 6 && !odd; x++) { std::vector<std::pair<int, int>> sides; int t[3], m = 0; if (x < 4) for (int k = 0; k < 4; k++) if (k != x) t[m++] = k;
        if (x < 4) { face({ t[0], t[1], t[2] }, sides); face({ t[0] + 4, t[1] + 4, t[2] + 4 }, sides); for (int k = 0; k < 3; k++) { const int a = t[k], b = t[(k + 1) % 3]; face({ a, b, b + 4, a + 4 }, sides); } } else { const int o = (x - 4) * 4; face({ o, o + 1, o + 2 }, sides); face({ o, o + 1, o + 3 }, sides); face({ o, o + 2, o + 3 }, sides); face({ o + 1, o + 2, o + 3 }, sides); }
        if (sides.empty()) continue; auto l = Loop(sides); if (l.size() > 2) s.faces.push_back(std::move(l)); else odd = true; }
    if (odd) { const Vec4 *a = c.p, *b = c.p + 4; for (const Cell5& x : { Cell5{ { a[0], a[1], a[2], a[3], b[3] } }, Cell5{ { a[0], a[1], a[2], b[2], b[3] } }, Cell5{ { a[0], a[1], b[1], b[2], b[3] } }, Cell5{ { a[0], b[0], b[1], b[2], b[3] } } }) LidOf(x, planes, which, u, mapped, look, to); return; }
    if (Within(s, planes, which)) Divide(s, look, to);
}
double Volume(const std::vector<Bit>& s) { double v = 0; for (auto& t : s) { const Vec4 n = Across(t); const double part = (double)Dot(n, t.c[0].p) / 24; v += Dot(n, t.c[0].n + t.c[1].n + t.c[2].n + t.c[3].n) < 0 ? -part : part; } return v; }

struct Box4 { Vec4 lo{ 1e9f, 1e9f, 1e9f, 1e9f }, hi{ -1e9f, -1e9f, -1e9f, -1e9f }; void Add(const Vec4& p) { for (int a = 0; a < 4; a++) { lo[a] = std::min(lo[a], p[a]); hi[a] = std::max(hi[a], p[a]); } } Vec4 Middle() const { return (lo + hi) * 0.5f; } };
Box4 Around(const std::vector<Bit>& s) { Box4 b; for (auto& t : s) for (auto& c : t.c) b.Add(c.p); return b; }
// What hangs together, as separate parts. Shells that overlap, such as the boards of a crate, count as together.
std::vector<std::vector<Bit>> Apart(const std::vector<Bit>& s) {
    std::vector<uint32_t> up; auto top = [&](uint32_t i) { while (up[i] != i) i = up[i] = up[up[i]]; return i; }; std::map<std::array<int, 4>, uint32_t> known; std::vector<uint32_t> first(s.size());
    for (size_t t = 0; t < s.size(); t++) for (int k = 0; k < 4; k++) { const Vec4& p = s[t].c[k].p; auto f = known.emplace(std::array<int, 4>{ (int)std::lround(p.x * 5e3f), (int)std::lround(p.y * 5e3f), (int)std::lround(p.z * 5e3f), (int)std::lround(p.w * 5e3f) }, (uint32_t)up.size()); if (f.second) up.push_back(f.first->second); if (!k) first[t] = f.first->second; else up[top(f.first->second)] = top(first[t]); }
    std::map<uint32_t, Box4> boxes; for (size_t t = 0; t < s.size(); t++) for (auto& c : s[t].c) boxes[top(first[t])].Add(c.p);
    for (bool more = true; more && boxes.size() > 1;) { more = false; for (auto a = boxes.begin(); a != boxes.end(); ++a) for (auto b = std::next(a); b != boxes.end();) { bool touch = true; for (int k = 0; k < 4; k++) touch &= a->second.lo[k] < b->second.hi[k] + 1e-3f && b->second.lo[k] < a->second.hi[k] + 1e-3f; if (!touch) { ++b; continue; } up[top(b->first)] = top(a->first); a->second.Add(b->second.lo); a->second.Add(b->second.hi); b = boxes.erase(b); more = true; } }
    if (boxes.size() < 2) return { s }; std::map<uint32_t, std::vector<Bit>> r; for (size_t t = 0; t < s.size(); t++) r[top(first[t])].push_back(s[t]); std::vector<std::vector<Bit>> all; for (auto& p : r) all.push_back(std::move(p.second)); return all;
}
// The corners of a convex hull with few of them.
std::vector<Vec4> Shell(const std::vector<Bit>& s) {
    std::vector<Vec4> p; std::set<std::array<int, 4>> known; for (auto& t : s) for (auto& c : t.c) if (known.insert({ (int)std::lround(c.p.x * 2e3f), (int)std::lround(c.p.y * 2e3f), (int)std::lround(c.p.z * 2e3f), (int)std::lround(c.p.w * 2e3f) }).second) p.push_back(c.p);
    auto far = [](const std::vector<Vec4>& all) { std::vector<Vec4> r; std::set<size_t> pick; std::mt19937 random(5); std::normal_distribution<float> g; for (int i = 0; i < 56; i++) { const Vec4 d = i < 8 ? Axis(i / 2) * (i % 2 ? 1.0f : -1.0f) : Normalize({ g(random), g(random), g(random), g(random) }); size_t b = 0; float most = -1e30f; for (size_t k = 0; k < all.size(); k++) if (const float x = Dot(all[k], d); x > most + 1e-6f) { most = x; b = k; } if (pick.insert(b).second) r.push_back(all[b]); } return r; };
    auto r = far(p); std::vector<P4> q; for (auto& v : r) q.push_back({ v.x, v.y, v.z, v.w }); ConvexHull<4> test; if (!test.Make(q)) { std::vector<Vec4> thick; for (auto& v : r) for (int a = 0; a < 4; a++) for (float x : { -0.004f, 0.004f }) { Vec4 y = v; y[a] += x; thick.push_back(y); } r = far(thick); } return r;
}
}
double SolidVolume(const Model& m) { std::vector<Bit> s; for (size_t t = 0; t + 3 < m.solidTets.size(); t += 4) s.push_back({ { m.solid[m.solidTets[t]], m.solid[m.solidTets[t + 1]], m.solid[m.solidTets[t + 2]], m.solid[m.solidTets[t + 3]] }, 0 }); return Volume(s); }

std::vector<Model> BreakModel(const Model& original, const BreakOptions& o, std::vector<float>& volumes) {
    volumes.clear(); if (original.triangles.empty()) return {}; Model whole = original; if (const size_t n = whole.triangles.size() / 3; n > 400) whole.steps = n > 3000 ? 2 : 4; const bool body = whole.shape == Model::Body && whole.cores.size() == whole.points.size(), mapped = !whole.uvs.empty(); const auto reach = body ? whole.Reaches() : std::vector<float>(); const int inside = (int)whole.materials.size(), want = std::clamp(o.pieces, 2, 200);
    // The inside. Points at the same place become one, so that it is found also where a model has seams.
    std::vector<Corner3> corners; std::vector<uint32_t> tris; { std::map<std::array<int, 3>, uint32_t> known; std::vector<uint32_t> to(whole.points.size()); for (size_t i = 0; i < to.size(); i++) { const Vec4& p = whole.points[i]; auto f = known.emplace(std::array<int, 3>{ (int)std::lround(p.x * 1e5f), (int)std::lround(p.y * 1e5f), (int)std::lround(p.z * 1e5f) }, (uint32_t)corners.size()); if (f.second) corners.push_back({ p, body ? whole.cores[i] : Vec4(), body ? reach[i] : 1 }); to[i] = f.first->second; } for (uint32_t i : whole.triangles) tris.push_back(to[i]); }
    const Filling fill = Fill(corners, tris); const auto runs = whole.Stations(); std::vector<Cell5> cells; std::vector<Prism4> blocks; std::vector<Bit> surface;
    for (auto& run : runs) for (size_t k = 0; k + 1 < run.size(); k++) for (auto& t : fill.tets) {
        Vec4 a[4], b[4]; for (int i = 0; i < 4; i++) { const auto& c = fill.points[t[i]]; a[i] = Model::Lift(run[k], c.p, c.core, c.reach); b[i] = Model::Lift(run[k + 1], c.p, c.core, c.reach); }
        blocks.push_back({ { a[0], a[1], a[2], a[3], b[0], b[1], b[2], b[3] } }); cells.push_back({ { a[0], a[1], a[2], a[3], b[3] } }); cells.push_back({ { a[0], a[1], a[2], b[2], b[3] } }); cells.push_back({ { a[0], a[1], b[1], b[2], b[3] } }); cells.push_back({ { a[0], b[0], b[1], b[2], b[3] } });
    }
    { Model bare = whole; bare.skeleton = {}; bare.weights.clear(); bare.hulls.clear(); bare.grid = 0; bare.depth.clear(); for (int l = 0; l < inside; l++) { const Mesh4D m = bare.Build(l); for (size_t t = 0; t < m.tets.size(); t += 4) surface.push_back({ { m.verts[m.tets[t]], m.verts[m.tets[t + 1]], m.verts[m.tets[t + 2]], m.verts[m.tets[t + 3]] }, l }); } }
    if (whole.shape == Model::Straight) for (int end = 0; end < 2; end++) for (auto& t : fill.tets) { Bit x; x.look = 0; for (int i = 0; i < 4; i++) { x.c[i].p = Model::Lift(end ? runs[0].back() : runs[0].front(), fill.points[t[i]].p, {}, 1); x.c[i].n = Axis(3) * (end ? 1.0f : -1.0f); } surface.push_back(x); }

    // Around which places the pieces form: anywhere in the four dimensions, and far from each other.
    std::mt19937 random((unsigned)o.pattern * 7919u + 17u); auto any = [&] { return (random() >> 8) / 16777216.0f; }; Vec4 stretch; for (int a = 0; a < 4; a++) stretch[a] = std::max(std::fabs(o.scale[a]), 1e-3f); if (whole.Moves()) stretch.w *= 0.4f;     // a figure breaks rather between its bones
    std::vector<double> sum; double total = 0; for (auto& c : cells) { Vec4 e[4]; for (int i = 0; i < 4; i++) e[i] = c.p[i + 1] - c.p[0]; Bit b; b.c[0].p = {}; for (int i = 0; i < 3; i++) b.c[i + 1].p = e[i]; total += std::fabs(Dot(Across(b), e[3])); sum.push_back(total); }
    std::vector<double> skin; double area = 0; for (auto& b : surface) { area += Length(Across(b)); skin.push_back(area); } if (skin.empty() || !(area > 0)) return {}; std::vector<Vec4> seeds;
    while ((int)seeds.size() < want) {
        Vec4 best; float most = -1; for (int c = 0; c < 6; c++) {
            float w[5], all = 0; for (float& x : w) all += x = -std::log(1 - any() * 0.9999f); Vec4 p; if (c % 2 && total > 0) { const size_t i = std::min((size_t)(std::lower_bound(sum.begin(), sum.end(), any() * total) - sum.begin()), sum.size() - 1); for (int k = 0; k < 5; k++) p += cells[i].p[k] * (w[k] / all); } else { const size_t i = std::min((size_t)(std::lower_bound(skin.begin(), skin.end(), any() * area) - skin.begin()), skin.size() - 1); for (int k = 0; k < 4; k++) p += surface[i].c[k].p * (w[k] / (all - w[4])); }
            float d = 1e9f; for (auto& s : seeds) d = std::min(d, Length((p - s) * stretch)); if (d > most) { most = d; best = p; }
        }
        seeds.push_back(best);
    }
    std::vector<std::vector<std::vector<Bit>>> made(seeds.size()); Shared(seeds.size(), [&](size_t i) {
        std::vector<HalfSpace> planes; std::vector<size_t> order; for (size_t k = 0; k < seeds.size(); k++) if (k != i) order.push_back(k); std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return Length((seeds[a] - seeds[i]) * stretch) < Length((seeds[b] - seeds[i]) * stretch); });
        for (size_t k : order) { const Vec4 way = (seeds[k] - seeds[i]) * stretch * stretch; if (Dot(way, way) < 1e-14f) continue; const Vec4 n = Normalize(way), m = (seeds[i] + seeds[k]) * 0.5f; planes.push_back({ n, Side(m, n, 0) }); }
        std::vector<Bit> piece; std::vector<Prism4> near2 = blocks;
        for (auto& b : surface) { bool all = true, none = false; for (auto& p : planes) { int out = 0; for (auto& c : b.c) out += Side(c.p, p.n, p.d) > 0; all &= !out; if (none = out == 4; none) break; } if (none) continue; if (all) { piece.push_back(b); continue; } Solid3 x; x.v.assign(b.c, b.c + 4); x.faces = kTetFaces; if (Within(x, planes, ~size_t(0))) Divide(x, b.look, piece); }
        for (auto& p : planes) near2.erase(std::remove_if(near2.begin(), near2.end(), [&](const Prism4& c) { for (auto& q : c.p) if (Side(q, p.n, p.d) <= 0) return false; return true; }), near2.end());
        for (size_t w = 0; w < planes.size(); w++) {
            const HalfSpace& p = planes[w]; Vec4 u[3]; int found = 0; for (int a = 0; a < 4 && found < 3; a++) { Vec4 v = Axis(a) - p.n * p.n[a]; for (int k = 0; k < found; k++) v -= u[k] * Dot(v, u[k]); if (Dot(v, v) > 0.02f) u[found++] = Normalize(v); }
            for (auto& c : near2) Lid(c, planes, w, u, mapped, inside, piece);
        }
        piece.erase(std::remove_if(piece.begin(), piece.end(), [](const Bit& b) { return Length(Across(b)) < 1e-10f; }), piece.end()); if (!piece.empty()) made[i] = Apart(piece); });
    std::vector<std::vector<Bit>> parts; std::vector<double> size; double full = 0; for (auto& m : made) for (auto& p : m) { size.push_back(std::fabs(Volume(p))); full += size.back(); parts.push_back(std::move(p)); }
    // Crumbs go with their neighbour, and there are not many more pieces than asked for.
    while (parts.size() > 1) {
        const size_t s = std::min_element(size.begin(), size.end()) - size.begin(); if (size[s] > full * 0.04 / want && parts.size() <= (size_t)want * 3 / 2) break; if (full <= 0 && parts.size() <= (size_t)want) break;
        const Vec4 m = Around(parts[s]).Middle(); size_t near2 = s ? 0 : 1; float least = 1e30f; for (size_t i = 0; i < parts.size(); i++) if (i != s) if (const float d = Length((Around(parts[i]).Middle() - m) * stretch); d < least) { least = d; near2 = i; } parts[near2].insert(parts[near2].end(), parts[s].begin(), parts[s].end()); size[near2] += size[s]; parts.erase(parts.begin() + s); size.erase(size.begin() + s);
    }

    std::vector<Model> r; Model::Look in; in.name = "Inside"; in.color = o.inside; in.roughness = 0.9f;
    for (size_t i = 0; i < parts.size(); i++) {
        Model m; m.source = whole.source; m.shape = whole.shape; m.thickness = whole.thickness; m.twist = whole.twist; m.materials = whole.materials; m.materials.push_back(in); const Box4 box = Around(parts[i]); m.pivot = box.Middle(); m.shell = Shell(parts[i]);
        std::map<std::array<int, 12>, uint32_t> known; for (auto& t : parts[i]) { for (auto& c : t.c) { const Vec4 n = Dot(c.n, c.n) > 1e-12f ? Normalize(c.n) : Axis(1); std::array<int, 12> key{}; for (int a = 0; a < 4; a++) { key[a] = (int)std::lround(c.p[a] * 1e5f); key[4 + a] = (int)std::lround(n[a] * 200); key[8 + a] = (int)std::lround(std::clamp(c.t[a], -1e4f, 1e4f) * 1e4f); } auto f = known.emplace(key, (uint32_t)m.solid.size()); if (f.second) m.solid.push_back({ c.p, n, c.t }); m.solidTets.push_back(f.first->second); } m.looks.push_back(t.look); }
        if (whole.Moves()) {        // the bone that moves most of it
            std::map<int, float> share; auto count = [&](size_t p) { for (int k = 0; k < 4; k++) if (whole.weights[p].part[k] > 0) share[whole.skeleton.joints[whole.weights[p].joint[k]].bone] += whole.weights[p].part[k]; }; size_t best = 0; for (size_t p = 0; p < whole.points.size(); p++) { const Vec4 q = whole.points[p]; bool here = true; for (int a = 0; a < 3; a++) here &= q[a] > box.lo[a] - 1e-4f && q[a] < box.hi[a] + 1e-4f; if (here) count(p); if (Length(q - m.pivot) < Length(whole.points[best] - m.pivot)) best = p; }
            if (share.empty()) count(best); float most = 0; for (auto& s : share) if (s.second > most) { most = s.second; m.bone = s.first; }
        }
        volumes.push_back((float)size[i]); r.push_back(std::move(m));
    }
    return r;
}

Model BoxModel() {
    Model m; m.source = "Tesseract"; m.shape = Model::Straight; m.thickness = 1; m.materials.emplace_back(); for (int i = 0; i < 8; i++) m.points.push_back({ i & 1 ? 0.5f : -0.5f, i & 2 ? 0.5f : -0.5f, i & 4 ? 0.5f : -0.5f, 0 });
    for (auto& q : { std::array<uint32_t, 4>{ 0, 4, 6, 2 }, { 1, 3, 7, 5 }, { 0, 1, 5, 4 }, { 2, 6, 7, 3 }, { 0, 2, 3, 1 }, { 4, 5, 7, 6 } }) m.triangles.insert(m.triangles.end(), { q[0], q[1], q[2], q[0], q[2], q[3] }); m.looks.assign(12, 0); MakeModelGrid(m, 12); return m;
}
bool CanBreak(const std::string& mesh) { return mesh == "Tesseract" || Models::Find(mesh); }

bool BakePieces(const std::string& mesh, const BreakOptions& o, std::string& prefab, std::string& notes, std::string& error) {
    const std::string name = mesh.substr(0, mesh.find('#')); const Model* found = name == "Tesseract" ? nullptr : Models::Find(name); if (!found && name != "Tesseract") { error = "there is no 3D model '" + name + "'"; return false; } const Model whole = found ? *found : BoxModel();
    std::vector<float> volumes; const auto parts = BreakModel(whole, o, volumes); if (parts.size() < 2) { error = "it is empty, or already a piece"; return false; }
    // Boxes are used in many sizes, and each looks best with pieces of its own.
    const std::string base = prefab.empty() ? name + " Pieces" : prefab, folder = Assets::Root() + "/models/" + base; std::error_code ec; fs::create_directories(fs::u8path(folder), ec);
    for (size_t i = parts.size() + 1; fs::exists(fs::u8path(folder + "/Piece " + std::to_string(i) + ".model4d"), ec); i++) fs::remove(fs::u8path(folder + "/Piece " + std::to_string(i) + ".model4d"), ec);
    for (size_t i = 0; i < parts.size(); i++) if (!Models::Write(base + "/Piece " + std::to_string(i + 1), parts[i], error)) return false;
    double full = 0; for (float v : volumes) full += v; Scene s; auto* top = s.Create(base.substr(base.rfind('/') + 1)); int parts4 = 0;
    for (size_t i = 0; i < parts.size(); i++) {
        const std::string piece = base + "/Piece " + std::to_string(i + 1); auto* g = Models::Place(s, piece, top, true); if (!g) continue; g->transform.position = parts[i].pivot; if (auto* c = g->Get<Collider>()) c->shape = Collider::For(g->Get<MeshRenderer>()->mesh);
        g->Add<Rigidbody>()->mass = std::max((float)(full > 0 ? o.weight * volumes[i] / full : o.weight / parts.size()), 0.01f); if (auto* m = GetMesh(g->Get<MeshRenderer>()->mesh)) parts4 += (int)m->pieces.size();
    }
    if ((int)top->children.size() < 2) { error = "its pieces have no volume"; return false; } Json j = Scene::SaveObject(*top); if (!Prefabs::Write(base, j, error)) return false; prefab = base;
    notes = std::to_string(top->children.size()) + " pieces with " + std::to_string(parts4) + " collision parts"; return true;
}
