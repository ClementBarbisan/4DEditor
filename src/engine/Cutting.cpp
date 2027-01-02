#include "Cutting.h"
#include "Hull.h"
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <random>
#include <set>
#include <thread>
#include <unordered_map>

using namespace Cutting;
namespace {
Vec4 Cross3(const Vec4& a, const Vec4& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0 }; }

// ---------------------------------------------------------------- the inside of a 3D model, as tetrahedra
using P3 = std::array<double, 3>; using P4 = std::array<double, 4>;

// The Delaunay tetrahedra of points: the lower side of their hull on a paraboloid.
std::vector<Tet> Delaunay(const std::vector<Corner3>& points) {
    std::vector<P4> p; unsigned seed = 4321; auto shake = [&] { seed = seed * 1664525u + 1013904223u; return ((seed >> 8 & 0xFFFF) / 65535.0 - 0.5) * 2e-6; }; for (auto& q : points) { P4 x{ q.p.x + shake(), q.p.y + shake(), q.p.z + shake(), 0 }; x[3] = x[0] * x[0] + x[1] * x[1] + x[2] * x[2]; p.push_back(x); }
    const uint32_t n = (uint32_t)p.size(); for (const P3& f : { P3{ -30, -30, -30 }, P3{ 90, -30, -30 }, P3{ -30, 90, -30 }, P3{ -30, -30, 90 } }) p.push_back({ f[0], f[1], f[2], f[0] * f[0] + f[1] * f[1] + f[2] * f[2] });      // a large one around everything
    struct Cell { Tet v; int next[4]; P4 n; double d; bool gone = false; }; std::vector<Cell> cells; std::vector<int> unused;      // next: the neighbours, each opposite to a corner; -1: outside
    auto add = [&](Tet v) {
        P4 e[3]; for (int i = 0; i < 3; i++) for (int k = 0; k < 4; k++) e[i][k] = p[v[i + 1]][k] - p[v[0]][k]; auto det = [&](int a, int b, int c) { return e[0][a] * (e[1][b] * e[2][c] - e[1][c] * e[2][b]) - e[0][b] * (e[1][a] * e[2][c] - e[1][c] * e[2][a]) + e[0][c] * (e[1][a] * e[2][b] - e[1][b] * e[2][a]); };
        P4 m{ det(1, 2, 3), -det(0, 2, 3), det(0, 1, 3), -det(0, 1, 2) }; if (m[3] > 0) for (double& x : m) x = -x; double d = 0; for (int k = 0; k < 4; k++) d += m[k] * p[v[0]][k]; Cell c{ v, { -1, -1, -1, -1 }, m, d };
        if (unused.empty()) { cells.push_back(c); return (int)cells.size() - 1; } const int at = unused.back(); unused.pop_back(); cells[at] = c; return at; };
    auto sees = [&](const Cell& k, const P4& q) { return k.n[0] * q[0] + k.n[1] * q[1] + k.n[2] * q[2] + k.n[3] * q[3] > k.d; };
    // On which side of the face opposite to corner s: the same as that corner?
    auto past = [&](const Cell& k, int s, const P4& q) { const P4* f[3]; int m = 0; for (int x = 0; x < 4; x++) if (x != s) f[m++] = &p[k.v[x]]; const P4 &o = *f[0], &c = p[k.v[s]]; double u[3], v[3]; for (int i = 0; i < 3; i++) { u[i] = (*f[1])[i] - o[i]; v[i] = (*f[2])[i] - o[i]; } const double n[3] = { u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] }; double x = 0, y = 0; for (int i = 0; i < 3; i++) { x += n[i] * (q[i] - o[i]); y += n[i] * (c[i] - o[i]); } return x * y < 0; };
    // Neighbours follow each other, so that the way from one point to the next is short.
    std::vector<std::pair<uint64_t, uint32_t>> order; { P4 lo = p[0], hi = lo; for (uint32_t i = 0; i < n; i++) for (int k = 0; k < 3; k++) { lo[k] = std::min(lo[k], p[i][k]); hi[k] = std::max(hi[k], p[i][k]); } for (uint32_t i = 0; i < n; i++) { uint64_t key = 0; for (int k = 0; k < 3; k++) { const uint32_t x = (uint32_t)((p[i][k] - lo[k]) / std::max(hi[k] - lo[k], 1e-9) * 1023); for (int b = 0; b < 10; b++) key |= uint64_t(x >> b & 1) << (b * 3 + k); } order.push_back({ key, i }); } std::sort(order.begin(), order.end()); }
    int at = add({ n, n + 1, n + 2, n + 3 }); std::unordered_map<uint64_t, std::pair<int, int>> ridge; std::vector<int> open, hole; struct Side3 { std::array<uint32_t, 3> f; int out; int from; }; std::vector<Side3> rim;
    for (auto& [key, i] : order) {
        (void)key; const P4 q = p[i]; bool found = false; for (int steps = 0; steps < 2000 && !found; steps++) { found = true; for (int s = 0; s < 4; s++) if (const int k = (s + steps) % 4; cells[at].next[k] >= 0 && past(cells[at], k, q)) { at = cells[at].next[k]; found = false; break; } }
        if (!found || !sees(cells[at], q)) for (size_t c = 0; c < cells.size(); c++) if (!cells[c].gone && sees(cells[c], q)) { at = (int)c; break; }       // lost the way
        open.assign(1, at); hole.clear(); rim.clear(); cells[at].gone = true;
        while (!open.empty()) { const int c = open.back(); open.pop_back(); hole.push_back(c); for (int s = 0; s < 4; s++) { const int o = cells[c].next[s]; if (o >= 0 && cells[o].gone) continue; if (o >= 0 && sees(cells[o], q)) { cells[o].gone = true; open.push_back(o); } else { Side3 r; int m = 0; for (int x = 0; x < 4; x++) if (x != s) r.f[m++] = cells[c].v[x]; r.out = o; r.from = c; rim.push_back(r); } } }
        ridge.clear(); std::vector<int> made; for (auto& r : rim) {
            const int c = add({ r.f[0], r.f[1], r.f[2], i }); at = c; cells[c].next[3] = r.out; if (r.out >= 0) for (int s = 0; s < 4; s++) if (cells[r.out].next[s] == r.from) { bool same = true; for (int x = 0; x < 4; x++) if (x != s) same &= cells[r.out].v[x] == r.f[0] || cells[r.out].v[x] == r.f[1] || cells[r.out].v[x] == r.f[2]; if (same) cells[r.out].next[s] = c; }
            for (int s = 0; s < 3; s++) { const uint32_t a = std::min(r.f[(s + 1) % 3], r.f[(s + 2) % 3]), b = std::max(r.f[(s + 1) % 3], r.f[(s + 2) % 3]); auto f = ridge.emplace(uint64_t(a) << 32 | b, std::make_pair(c, s)); if (!f.second) { cells[c].next[s] = f.first->second.first; cells[f.first->second.first].next[f.first->second.second] = c; } }
        }
        unused.insert(unused.end(), hole.begin(), hole.end());      // only now: the sides of the new ones looked at them
    }
    cells.erase(std::remove_if(cells.begin(), cells.end(), [](const Cell& c) { return c.gone; }), cells.end());
    std::vector<Tet> r; for (auto& c : cells) if (c.v[0] < n && c.v[1] < n && c.v[2] < n && c.v[3] < n) r.push_back(c.v); return r;
}
// How often the surface goes around a point, times 4 pi. What is far away counts as one flat piece, so that a large model takes no longer than a small one.
struct Winding {
    struct Node { Vec4 middle, area; float reach = 0; uint32_t from, to; int second = -1; }; std::vector<Node> nodes; std::vector<std::array<Vec4, 3>> faces;
    Winding(const std::vector<Corner3>& corners, const std::vector<uint32_t>& tris) { for (size_t i = 0; i + 2 < tris.size(); i += 3) faces.push_back({ corners[tris[i]].p, corners[tris[i + 1]].p, corners[tris[i + 2]].p }); if (!faces.empty()) Grow(0, (uint32_t)faces.size()); }
    static Vec4 Middle(const std::array<Vec4, 3>& f) { return (f[0] + f[1] + f[2]) * (1 / 3.0f); }
    int Grow(uint32_t from, uint32_t to) {
        const int me = (int)nodes.size(); nodes.emplace_back(); Node n; n.from = from; n.to = to; double all = 0, sum[3] = {}; Vec4 lo = faces[from][0], hi = lo;
        for (uint32_t i = from; i < to; i++) { auto& f = faces[i]; const Vec4 a = Cross3(f[1] - f[0], f[2] - f[0]) * 0.5f, m = Middle(f); const double l = Length(a) + 1e-12; n.area += a; all += l; for (int k = 0; k < 3; k++) { sum[k] += m[k] * l; for (auto& v : f) { lo[k] = std::min(lo[k], v[k]); hi[k] = std::max(hi[k], v[k]); } } }
        for (int k = 0; k < 3; k++) n.middle[k] = (float)(sum[k] / all); for (uint32_t i = from; i < to; i++) for (auto& v : faces[i]) n.reach = std::max(n.reach, Length(v - n.middle));
        if (to - from > 4) { int axis = 0; for (int k = 1; k < 3; k++) if (hi[k] - lo[k] > hi[axis] - lo[axis]) axis = k; const uint32_t mid = (from + to) / 2; std::nth_element(faces.begin() + from, faces.begin() + mid, faces.begin() + to, [&](auto& x, auto& y) { return Middle(x)[axis] < Middle(y)[axis]; }); Grow(from, mid); n.second = Grow(mid, to); }
        nodes[me] = n; return me;
    }
    double Around(const Vec4& c) const {
        double turns = 0; int open[64], count = 0; if (!nodes.empty()) open[count++] = 0;
        while (count) {
            const int me = open[--count]; const Node& n = nodes[me]; const Vec4 way = n.middle - c; const double l = Length(way); if (l > 3 * n.reach) { turns += Dot(n.area, way) / (l * l * l); continue; } if (n.second >= 0) { open[count++] = n.second; open[count++] = me + 1; continue; }
            for (uint32_t i = n.from; i < n.to; i++) { const Vec4 x = faces[i][0] - c, y = faces[i][1] - c, z = faces[i][2] - c; const float lx = Length(x), ly = Length(y), lz = Length(z); turns += 2 * std::atan2(Dot(x, Cross3(y, z)), lx * ly * lz + Dot(x, y) * lz + Dot(y, z) * lx + Dot(z, x) * ly); }
        }
        return turns;
    }
};
}
#ifndef __EMSCRIPTEN__
namespace {
// Helpers that wait for work, as starting threads each time would take longer than most of the work does.
struct Helpers {
    struct Job { const std::function<void(size_t)>* work; size_t count; bool now; std::atomic<size_t> next{ 0 }, done{ 0 }; };
    std::mutex lock; std::condition_variable call, ready; std::deque<std::shared_ptr<Job>> jobs; int crew = 0; std::atomic<int> urgent{ 0 };
    // Helpers leave work that can wait when a picture is waiting for other work.
    void Work(Job& j, bool own) { size_t n = 0; for (size_t i; (own || j.now || !urgent) && (i = j.next++) < j.count; n++) (*j.work)(i); if (n && (j.done += n) == j.count) { std::lock_guard<std::mutex> l(lock); ready.notify_all(); } }
    void Wait() { for (;;) { std::shared_ptr<Job> j; { std::unique_lock<std::mutex> l(lock); call.wait(l, [&] { while (!jobs.empty() && jobs.front()->next >= jobs.front()->count) jobs.pop_front(); return !jobs.empty(); }); j = jobs.front(); } Work(*j, false); } }
    void Do(size_t count, const std::function<void(size_t)>& work, bool now) {
        auto j = std::make_shared<Job>(); j->work = &work; j->count = count; j->now = now; if (now) urgent++;
        { std::lock_guard<std::mutex> l(lock); for (const int want = (int)std::min(std::thread::hardware_concurrency(), 8u) - 1; crew < want; crew++) std::thread([this] { Wait(); }).detach(); if (now) jobs.push_front(j); else jobs.push_back(j); }
        call.notify_all(); Work(*j, true); if (now) urgent--; std::unique_lock<std::mutex> l(lock); ready.wait(l, [&] { return j->done == j->count; });        // whoever asks helps too, so it goes on even when all others are busy
    }
};
}
#endif
void Cutting::Shared(size_t count, const std::function<void(size_t)>& work, bool now) {
#ifdef __EMSCRIPTEN__
    for (size_t i = 0; i < count; i++) work(i);
#else
    if (count < 2) { if (count) work(0); return; } static Helpers* helpers = new Helpers; helpers->Do(count, work, now);       // never deleted: they wait until the program ends
#endif
}

// Tetrahedra that fill the model. Its long edges are divided until each of them is also an edge of these.
Filling Cutting::Fill(const std::vector<Corner3>& corners, const std::vector<uint32_t>& tris) {
    Filling f; f.points = corners; f.surface = tris; std::set<std::pair<uint32_t, uint32_t>> edges; for (size_t i = 0; i < tris.size(); i++) { const uint32_t a = tris[i], b = tris[i - i % 3 + (i + 1) % 3]; if (a != b) edges.insert(std::minmax(a, b)); } std::vector<Tet> all;
    for (int round = 0;; round++) {
        all = Delaunay(f.points); if (round == 4 || f.points.size() > 12000) break; std::set<std::pair<uint32_t, uint32_t>> there; for (auto& t : all) for (int i = 0; i < 4; i++) for (int k = i + 1; k < 4; k++) there.insert(std::minmax(t[i], t[k]));
        std::vector<std::pair<uint32_t, uint32_t>> lost; for (auto& e : edges) if (!there.count(e) && Length(f.points[e.first].p - f.points[e.second].p) > 0.01f) lost.push_back(e); if (lost.empty()) break;
        for (auto& e : lost) { const auto &a = f.points[e.first], &b = f.points[e.second]; const uint32_t n = (uint32_t)f.points.size(); const Corner3 m{ (a.p + b.p) * 0.5f, (a.core + b.core) * 0.5f, (a.reach + b.reach) * 0.5f }; f.points.push_back(m); edges.erase(e); edges.insert(std::minmax(e.first, n)); edges.insert(std::minmax(e.second, n)); }
    }
    const Winding winding(corners, tris); std::vector<char> in(all.size()); Shared((all.size() + 63) / 64, [&](size_t block) {
        for (size_t t = block * 64; t < std::min(all.size(), block * 64 + 64); t++) {
            Vec4 c; for (uint32_t i : all[t]) c += f.points[i].p * 0.25f; const Vec4 a = f.points[all[t][0]].p; if (std::fabs(Dot(f.points[all[t][1]].p - a, Cross3(f.points[all[t][2]].p - a, f.points[all[t][3]].p - a))) < 1e-9f) continue;
            const double turns = winding.Around(c); in[t] = std::fabs(turns) > 2 * kPi;
        } });
    for (size_t t = 0; t < all.size(); t++) if (in[t]) { auto v = all[t]; std::sort(v.begin(), v.end()); f.tets.push_back(v); } return f;
}

Filling Cutting::Fill(const Model& whole) {
    const bool body = whole.shape == Model::Body && whole.cores.size() == whole.points.size(); const auto reach = body ? whole.Reaches() : std::vector<float>();
    std::vector<Corner3> corners; std::vector<uint32_t> tris, to(whole.points.size()); std::map<std::array<int, 3>, uint32_t> known;
    for (size_t i = 0; i < to.size(); i++) { const Vec4& p = whole.points[i]; auto f = known.emplace(std::array<int, 3>{ (int)std::lround(p.x * 1e5f), (int)std::lround(p.y * 1e5f), (int)std::lround(p.z * 1e5f) }, (uint32_t)corners.size()); if (f.second) corners.push_back({ p, body ? whole.cores[i] : Vec4(), body ? reach[i] : 1 }); to[i] = f.first->second; }
    for (uint32_t i : whole.triangles) tris.push_back(to[i]); return Fill(corners, tris);
}

// ---------------------------------------------------------------- convex parts
namespace {
constexpr int kWays = 42;
const std::array<Vec4, kWays>& Ways() {        // along the axes and between them first, since many models have straight walls
    static const auto r = [] { std::array<Vec4, kWays> d; int n = 0; for (int i = 0; i < 27; i++) if (i != 13) d[n++] = Normalize(Vec4((float)(i % 3 - 1), (float)(i / 3 % 3 - 1), (float)(i / 9 - 1), 0)); for (int i = 0; n < kWays; i++) { const float y = 1 - 2 * (i + 0.5f) / (kWays - 26), a = i * 2.39996f, s = std::sqrt(1 - y * y); d[n++] = { s * std::cos(a), y, s * std::sin(a), 0 }; } return d; }(); return r;
}
struct Farthest {          // what lies farthest in each of these directions
    std::array<float, kWays> far; std::array<Vec4, kWays> at; std::array<uint32_t, kWays> id; bool any = false; Farthest() { far.fill(-1e30f); id.fill(0); }
    void Add(const Vec4& p, uint32_t i = 0) { any = true; auto& w = Ways(); for (int k = 0; k < kWays; k++) { const float d = p.x * w[k].x + p.y * w[k].y + p.z * w[k].z; if (d > far[k] + 1e-6f) { far[k] = d; at[k] = p; id[k] = i; } } }
    double Volume() const { if (!any) return 0; std::vector<std::array<double, 3>> p; for (auto& v : at) { bool twice = false; for (auto& q : p) twice |= std::fabs(q[0] - v.x) + std::fabs(q[1] - v.y) + std::fabs(q[2] - v.z) < 1e-6; if (!twice) p.push_back({ v.x, v.y, v.z }); } ConvexHull<3> h; return p.size() > 3 && h.Make(p) ? std::fabs(h.Volume(p)) : 0; }
};
}
std::vector<std::vector<Corner3>> Cutting::Parts(const Filling& whole, size_t most, double least) {
    struct Node { std::vector<Tet> tets; double full = 0, hull = 0, gain = 0; int axis = 0; float place = 0; bool done = false; double Empty() const { return done ? 0 : hull - full; } };
    std::vector<Corner3> pts = whole.points; std::vector<std::vector<Corner3>> r; if (whole.tets.empty()) return r;
    auto volume = [&](const Tet& t) { const Vec4& a = pts[t[0]].p; return std::fabs((double)Dot(pts[t[1]].p - a, Cross3(pts[t[2]].p - a, pts[t[3]].p - a))) / 6; };
    auto look = [&](Node& n) {
        std::vector<uint32_t> own; { std::vector<char> seen(pts.size()); for (auto& t : n.tets) { n.full += volume(t); for (uint32_t i : t) if (!seen[i]) { seen[i] = 1; own.push_back(i); } } } Farthest f; for (uint32_t i : own) f.Add(pts[i].p, i); n.hull = f.Volume(); if (own.empty() || n.hull <= 0) { n.done = true; return; }
        struct Try { int axis; float place; double left = 0; }; std::vector<Try> tries; int longest = 0; float wide[3], low[3];
        for (int a = 0; a < 3; a++) {
            std::vector<float> v; for (uint32_t i : own) v.push_back(pts[i].p[a]); std::sort(v.begin(), v.end()); low[a] = v.front(); wide[a] = v.back() - v.front(); if (wide[a] > wide[longest]) longest = a; if (wide[a] < 0.02f) continue; for (int k = 1; k < 8; k++) tries.push_back({ a, low[a] + wide[a] * k / 8 });
            std::vector<std::pair<int, float>> walls; for (size_t i = 0; i < v.size();) { size_t e = i; while (e < v.size() && v[e] - v[i] < 1e-3f) e++; if (v[i] > v.front() + 0.004f && v[i] < v.back() - 0.004f) walls.push_back({ (int)(e - i), v[(i + e) / 2] }); i = e; } std::sort(walls.begin(), walls.end(), [](auto& x, auto& y) { return x.first != y.first ? x.first > y.first : x.second < y.second; }); for (size_t i = 0; i < walls.size() && i < 6; i++) tries.push_back({ a, walls[i].second });      // where many corners are: walls and floors
        }
        if (tries.empty()) { n.done = true; return; }
        Shared(tries.size(), [&](size_t k) { auto& t = tries[k]; Farthest a, b; for (uint32_t i : own) { const float d = pts[i].p[t.axis] - t.place; if (d <= 1e-6f) a.Add(pts[i].p); if (d >= -1e-6f) b.Add(pts[i].p); }
            for (auto& q : n.tets) for (int i = 0; i < 4; i++) for (int j = i + 1; j < 4; j++) { const float d = pts[q[i]].p[t.axis] - t.place, e = pts[q[j]].p[t.axis] - t.place; if ((d < -1e-6f && e > 1e-6f) || (d > 1e-6f && e < -1e-6f)) { const Vec4 p = Lerp(pts[q[i]].p, pts[q[j]].p, d / (d - e)); a.Add(p); b.Add(p); } } t.left = a.Volume() + b.Volume(); });
        size_t best = 0; for (size_t i = 1; i < tries.size(); i++) if (tries[i].left < tries[best].left) best = i; n.gain = n.hull - tries[best].left; n.axis = tries[best].axis; n.place = tries[best].place; if (n.gain < (n.hull - n.full) * 0.1) { n.axis = longest; n.place = low[longest] + wide[longest] / 2; }       // no cut helps yet, as with rings: go on in the middle
    };
    std::vector<Node> nodes(1); nodes[0].tets = whole.tets; look(nodes[0]); const double all = nodes[0].hull;
    while (nodes.size() < most) {
        size_t w = 0; for (size_t i = 1; i < nodes.size(); i++) if (nodes[i].Empty() > nodes[w].Empty()) w = i; if (nodes[w].Empty() < all * least) break;
        const Node n = std::move(nodes[w]); Node a, b; std::map<std::pair<uint32_t, uint32_t>, uint32_t> made; auto side = [&](uint32_t i) { const float d = pts[i].p[n.axis] - n.place; return std::fabs(d) <= 1e-6f ? 0 : d < 0 ? -1 : 1; };
        auto between = [&](uint32_t i, uint32_t j) { if (i > j) std::swap(i, j); auto f = made.emplace(std::make_pair(i, j), 0u); if (f.second) { const Corner3 x = pts[i], y = pts[j]; const float d = x.p[n.axis] - n.place, e = y.p[n.axis] - n.place, t = d / (d - e); f.first->second = (uint32_t)pts.size(); pts.push_back({ Lerp(x.p, y.p, t), Lerp(x.core, y.core, t), x.reach + (y.reach - x.reach) * t }); } return f.first->second; };
        auto put = [&](Node& to, const Tet& t) { if (volume(t) > 1e-13) to.tets.push_back(t); }; auto prism = [&](Node& to, const std::array<uint32_t, 3>& x, const std::array<uint32_t, 3>& y) { put(to, { x[0], x[1], x[2], y[2] }); put(to, { x[0], x[1], y[1], y[2] }); put(to, { x[0], y[0], y[1], y[2] }); };
        for (auto& t : n.tets) {
            std::vector<uint32_t> lo, mid, hi; for (uint32_t i : t) (side(i) < 0 ? lo : side(i) > 0 ? hi : mid).push_back(i); if (hi.empty()) { a.tets.push_back(t); continue; } if (lo.empty()) { b.tets.push_back(t); continue; }
            auto tip = [&](Node& one, Node& rest, uint32_t p, const std::vector<uint32_t>& q) { const std::array<uint32_t, 3> cut{ between(p, q[0]), between(p, q[1]), between(p, q[2]) }; put(one, { p, cut[0], cut[1], cut[2] }); prism(rest, cut, { q[0], q[1], q[2] }); };
            auto edge = [&](Node& one, Node& rest, uint32_t p, const std::vector<uint32_t>& q, uint32_t m) { const uint32_t x = between(p, q[0]), y = between(p, q[1]); put(one, { p, x, y, m }); put(rest, { x, y, q[1], m }); put(rest, { x, q[0], q[1], m }); };
            if (mid.size() == 2) { const uint32_t x = between(lo[0], hi[0]); put(a, { lo[0], x, mid[0], mid[1] }); put(b, { hi[0], x, mid[0], mid[1] }); } else if (mid.size() == 1) { if (lo.size() == 1) edge(a, b, lo[0], hi, mid[0]); else edge(b, a, hi[0], lo, mid[0]); }
            else if (lo.size() == 1) tip(a, b, lo[0], hi); else if (hi.size() == 1) tip(b, a, hi[0], lo); else { const uint32_t p = between(lo[0], hi[0]), q = between(lo[0], hi[1]), s = between(lo[1], hi[0]), u = between(lo[1], hi[1]); prism(a, { lo[0], p, q }, { lo[1], s, u }); prism(b, { hi[0], p, s }, { hi[1], q, u }); }
        }
        if (a.tets.empty() || b.tets.empty()) { nodes[w] = n; nodes[w].done = true; continue; } look(a); look(b); nodes[w] = std::move(a); nodes.push_back(std::move(b));
    }
    std::vector<Farthest> shapes; for (auto& n : nodes) { Farthest f; for (auto& t : n.tets) for (uint32_t i : t) f.Add(pts[i].p, i); std::vector<Corner3> c; for (int k = 0; k < kWays; k++) { bool twice = false; for (auto& q : c) twice |= Dot(q.p - f.at[k], q.p - f.at[k]) < 1e-8f; if (!twice && f.any) c.push_back(pts[f.id[k]]); } if (c.size() > 3) r.push_back(std::move(c)); shapes.push_back(f); }
    // Walls that are a single sheet have no inside. What lies outside of all parts becomes a thin plate; neighbours in the same plane share one.
    struct Plate { std::vector<uint32_t> v; Vec4 n; float area; }; const size_t count = whole.surface.size() / 3; std::vector<char> bare(count); auto normal = [&](const std::vector<uint32_t>& v) { Vec4 n; for (size_t i = 1; i + 1 < v.size(); i++) n += Cross3(pts[v[i]].p - pts[v[0]].p, pts[v[i + 1]].p - pts[v[0]].p); return n * 0.5f; };
    Shared((count + 63) / 64, [&](size_t block) { auto& w = Ways(); for (size_t i = block * 64; i < std::min(count, block * 64 + 64); i++) { const Vec4 &a = pts[whole.surface[i * 3]].p, &b = pts[whole.surface[i * 3 + 1]].p, &c = pts[whole.surface[i * 3 + 2]].p;
        for (auto& k : { Vec4(0.34f, 0.33f, 0.33f, 0), Vec4(0.8f, 0.1f, 0.1f, 0), Vec4(0.1f, 0.8f, 0.1f, 0), Vec4(0.1f, 0.1f, 0.8f, 0) }) { const Vec4 q = a * k.x + b * k.y + c * k.z; bool in = false; for (size_t s = 0; s < shapes.size() && !in; s++) { in = shapes[s].any; for (int d = 0; d < kWays && in; d++) in = Dot(q, w[d]) <= shapes[s].far[d] + 0.002f; } if (!in) { bare[i] = 1; break; } } } });
    std::map<std::array<int, 4>, std::vector<Plate>> planes; for (size_t i = 0; i < count; i++) if (bare[i]) { Plate t; t.v = { whole.surface[i * 3], whole.surface[i * 3 + 1], whole.surface[i * 3 + 2] }; const Vec4 n = normal(t.v); t.area = Length(n); if (t.area < 1e-7f) continue; t.n = n / t.area; Vec4 u = t.n; if (u.x + u.y * 0.37f + u.z * 0.11f < 0) u = -u; planes[{ (int)std::lround(u.x * 50), (int)std::lround(u.y * 50), (int)std::lround(u.z * 50), (int)std::lround(Dot(u, pts[t.v[0]].p) * 500) }].push_back(std::move(t)); }
    auto round = [&](std::vector<uint32_t> v, const Vec4& n) {          // the convex outline of corners in a plane
        Vec4 x = Cross3(n, std::fabs(n.x) < 0.7f ? Axis(0) : Axis(1)); x = x / Length(x); const Vec4 y = Cross3(n, x); auto flat = [&](uint32_t i) { return std::make_pair(Dot(pts[i].p, x), Dot(pts[i].p, y)); }; std::sort(v.begin(), v.end(), [&](uint32_t a, uint32_t b) { return std::make_pair(flat(a), a) < std::make_pair(flat(b), b); }); v.erase(std::unique(v.begin(), v.end()), v.end());
        std::vector<uint32_t> h(v.size() * 2 + 1); int k = 0; auto left = [&](uint32_t a, uint32_t b, uint32_t c) { const auto p = flat(a), q = flat(b), r = flat(c); return (q.first - p.first) * (r.second - p.second) - (q.second - p.second) * (r.first - p.first) > 1e-9f; };
        for (size_t i = 0; i < v.size(); i++) { while (k > 1 && !left(h[k - 2], h[k - 1], v[i])) k--; h[k++] = v[i]; } for (int i = (int)v.size() - 2, t = k + 1; i >= 0; i--) { while (k >= t && !left(h[k - 2], h[k - 1], v[i])) k--; h[k++] = v[i]; } h.resize(std::max(k - 1, 0)); return h;
    };
    std::vector<std::vector<Plate>*> groups; for (auto& g : planes) groups.push_back(&g.second);
    Shared(groups.size(), [&](size_t g) { auto& p = *groups[g]; if (p.size() > 1500) return; for (bool more = true; more;) { more = false; for (size_t i = 0; i < p.size(); i++) for (size_t j = i + 1; j < p.size(); j++) {
        int both = 0; for (uint32_t a : p[i].v) for (uint32_t b : p[j].v) both += a == b; if (both < 2) continue; auto v = p[i].v; v.insert(v.end(), p[j].v.begin(), p[j].v.end()); v = round(std::move(v), p[i].n); if (v.size() < 3 || v.size() > 12) continue; const float area = Length(normal(v)); if (area > (p[i].area + p[j].area) * 1.02f) continue;
        p[i].v = std::move(v); p[i].area = area; p[j] = std::move(p.back()); p.pop_back(); j = i; more = true; } } });
    std::vector<Plate*> plates; for (auto* g : groups) for (auto& p : *g) plates.push_back(&p); std::stable_sort(plates.begin(), plates.end(), [](auto* a, auto* b) { return a->area > b->area; }); if (plates.size() > most / 2) plates.resize(most / 2);
    for (auto* p : plates) { std::vector<Corner3> c; for (uint32_t i : p->v) for (float side : { -0.0015f, 0.0015f }) { Corner3 x = pts[i]; x.p += p->n * side; c.push_back(x); } r.push_back(std::move(c)); } return r;
}

// ---------------------------------------------------------------- cutting in 4D
namespace {
Vertex4 Between(const Vertex4& a, const Vertex4& b, float t) { return { Lerp(a.p, b.p, t), Lerp(a.n, b.n, t), Lerp(a.t, b.t, t) }; }
const std::vector<std::vector<int>> kTetFaces = { { 0, 1, 2 }, { 0, 3, 1 }, { 1, 3, 2 }, { 0, 2, 3 } }, kPrismFaces = { { 0, 1, 2 }, { 3, 5, 4 }, { 0, 3, 4, 1 }, { 1, 4, 5, 2 }, { 2, 5, 3, 0 } };
// The way around a face, from its sides in any order. Empty if they do not close.
std::vector<int> Loop(const std::vector<std::pair<int, int>>& sides) {
    std::vector<int> r; std::vector<char> used(sides.size()); if (sides.size() < 3) return r; r.push_back(sides[0].first); int at = sides[0].second; used[0] = 1;
    while (at != r[0]) { r.push_back(at); bool found = false; for (size_t i = 0; i < sides.size() && !found; i++) if (!used[i] && (sides[i].first == at || sides[i].second == at)) { at = sides[i].first == at ? sides[i].second : sides[i].first; used[i] = 1; found = true; } if (!found) return {}; } return r;
}
}
Vec4 Cutting::Across(const Bit& t) { const Vec4 a = t.c[1].p - t.c[0].p, b = t.c[2].p - t.c[0].p, c = t.c[3].p - t.c[0].p; auto det = [&](int i, int j, int k) { return a[i] * (b[j] * c[k] - b[k] * c[j]) - a[j] * (b[i] * c[k] - b[k] * c[i]) + a[k] * (b[i] * c[j] - b[j] * c[i]); }; return { det(1, 2, 3), -det(0, 2, 3), det(0, 1, 3), -det(0, 1, 2) }; }
bool Cutting::Cut(Solid3& s, const HalfSpace& p) {            // keeps what is below; false if nothing is
    std::vector<double> side; bool in = false, out = false; for (auto& v : s.v) { side.push_back(Side(v.p, p.n, p.d)); (side.back() <= 0 ? in : out) = true; } if (!out) return true; if (!in) return false;
    Solid3 r; std::vector<int> to(s.v.size(), -1); std::map<std::pair<int, int>, int> cuts; std::vector<std::pair<int, int>> edge;
    auto keep = [&](int i) { if (to[i] < 0) { to[i] = (int)r.v.size(); r.v.push_back(s.v[i]); } return to[i]; }; auto cross = [&](int a, int b) { if (side[a] > 0) std::swap(a, b); auto f = cuts.emplace(std::make_pair(a, b), (int)r.v.size()); if (f.second) r.v.push_back(Between(s.v[a], s.v[b], (float)(side[a] / (side[a] - side[b])))); return f.first->second; };
    for (auto& f : s.faces) { std::vector<int> g; int leaves = -1, enters = -1; for (size_t i = 0; i < f.size(); i++) { const int a = f[i], b = f[(i + 1) % f.size()]; if (side[a] <= 0) g.push_back(keep(a)); if ((side[a] <= 0) != (side[b] <= 0)) { const int c = cross(a, b); g.push_back(c); (side[a] <= 0 ? leaves : enters) = c; } } if (leaves >= 0 && enters >= 0 && leaves != enters) edge.push_back({ enters, leaves }); if (g.size() > 2) r.faces.push_back(std::move(g)); }
    auto lid = Loop(edge); if (lid.size() > 2) r.faces.push_back(std::move(lid)); s = std::move(r); return true;
}
void Cutting::Divide(const Solid3& s, int look, std::vector<Bit>& to) {
    if (s.v.size() == 4 && s.faces.size() == 4) { to.push_back({ { s.v[0], s.v[1], s.v[2], s.v[3] }, look }); return; }
    std::vector<int> used(s.v.size()); for (auto& f : s.faces) for (int i : f) used[i]++; const int top = int(std::max_element(used.begin(), used.end()) - used.begin());
    for (auto& f : s.faces) if (std::find(f.begin(), f.end(), top) == f.end()) for (size_t i = 1; i + 1 < f.size(); i++) { const Bit b{ { s.v[top], s.v[f[0]], s.v[f[i]], s.v[f[i + 1]] }, look }; if (Length(Across(b)) > 1e-10f) to.push_back(b); }
}
bool Cutting::Within(Solid3& s, const std::vector<HalfSpace>& planes, size_t skip) {
    for (size_t i = 0; i < planes.size(); i++) if (i != skip) { bool out = true; for (size_t k = 0; k < s.v.size() && out; k++) out = Side(s.v[k].p, planes[i].n, planes[i].d) > 0; if (out) return false; }      // quickly, before anything is cut
    for (size_t i = 0; i < planes.size(); i++) if (i != skip && !Cut(s, planes[i])) return false; return true; }
Solid3 Cutting::Whole(const Bit& t) { Solid3 s; s.v.assign(t.c, t.c + 4); s.faces = kTetFaces; return s; }
void Cutting::Without(const Solid3& s, const std::vector<HalfSpace>& planes, std::vector<Solid3>& to) {
    for (auto& p : planes) { bool out = true; for (auto& v : s.v) out &= Side(v.p, p.n, p.d) >= 0; if (out) { to.push_back(s); return; } }
    Solid3 rest = s; std::vector<Solid3> parts;
    for (auto& p : planes) { bool over = false; for (auto& v : rest.v) over |= Side(v.p, p.n, p.d) > 0; if (!over) continue; Solid3 above = rest; if (Cut(above, { -p.n, -p.d })) parts.push_back(std::move(above)); if (!Cut(rest, p)) { to.push_back(s); return; } }       // past it after all
    for (auto& p : parts) to.push_back(std::move(p));
}
void Cutting::Section(const Cell5& c, const HalfSpace& plane, std::vector<Solid3>& to) {
    const Vec4 n = plane.n; double side[5]; int in[5], out[5], a = 0, b = 0; for (int k = 0; k < 5; k++) { side[k] = Side(c.p[k], n, plane.d); if (side[k] <= 0) in[a++] = k; else out[b++] = k; } if (!a || !b) return;
    Solid3 s; auto cut = [&](int x, int y) { Vertex4 v; v.p = Lerp(c.p[x], c.p[y], (float)(side[x] / (side[x] - side[y]))); v.n = n; s.v.push_back(v); };
    if (a == 1 || b == 1) { for (int i = 0; i < a; i++) for (int k = 0; k < b; k++) cut(in[i], out[k]); s.faces = kTetFaces; }
    else { if (a == 2) for (int i = 0; i < 2; i++) for (int k = 0; k < 3; k++) cut(in[i], out[k]); else for (int k = 0; k < 2; k++) for (int i = 0; i < 3; i++) cut(in[i], out[k]); s.faces = kPrismFaces; }
    to.push_back(std::move(s));
}
void Cutting::Section(const Prism4& c, const HalfSpace& plane, std::vector<Solid3>& to) {
    const Vec4 n = plane.n; double side[8]; int below = 0; for (int k = 0; k < 8; k++) below += (side[k] = Side(c.p[k], n, plane.d)) <= 0; if (!below || below == 8) return;
    Solid3 s; int at[8][8]; for (auto& x : at) for (int& y : x) y = -1; auto cut = [&](int x, int y) { if (side[x] > 0) std::swap(x, y); if (at[x][y] < 0) { at[x][y] = (int)s.v.size(); Vertex4 v; v.p = Lerp(c.p[x], c.p[y], (float)(side[x] / (side[x] - side[y]))); v.n = n; s.v.push_back(v); } return at[x][y]; };
    bool odd = false; auto face = [&](std::initializer_list<int> f, std::vector<std::pair<int, int>>& sides) { int got[4], count = 0; const int* q = f.begin(); for (size_t i = 0; i < f.size(); i++) if ((side[q[i]] <= 0) != (side[q[(i + 1) % f.size()]] <= 0)) got[count++] = cut(q[i], q[(i + 1) % f.size()]); if (count == 2) sides.push_back({ got[0], got[1] }); else if (count) odd = true; };
    for (int x = 0; x < 6 && !odd; x++) { std::vector<std::pair<int, int>> sides; int t[3], m = 0; if (x < 4) for (int k = 0; k < 4; k++) if (k != x) t[m++] = k;
        if (x < 4) { face({ t[0], t[1], t[2] }, sides); face({ t[0] + 4, t[1] + 4, t[2] + 4 }, sides); for (int k = 0; k < 3; k++) { const int a = t[k], b = t[(k + 1) % 3]; face({ a, b, b + 4, a + 4 }, sides); } } else { const int o = (x - 4) * 4; face({ o, o + 1, o + 2 }, sides); face({ o, o + 1, o + 3 }, sides); face({ o, o + 2, o + 3 }, sides); face({ o + 1, o + 2, o + 3 }, sides); }
        if (sides.empty()) continue; auto l = Loop(sides); if (l.size() > 2) s.faces.push_back(std::move(l)); else odd = true; }
    if (odd) { const Vec4 *a = c.p, *b = c.p + 4; for (const Cell5& x : { Cell5{ { a[0], a[1], a[2], a[3], b[3] } }, Cell5{ { a[0], a[1], a[2], b[2], b[3] } }, Cell5{ { a[0], a[1], b[1], b[2], b[3] } }, Cell5{ { a[0], b[0], b[1], b[2], b[3] } } }) Section(x, plane, to); return; }
    to.push_back(std::move(s));
}
double Cutting::Volume(const std::vector<Bit>& s) { double v = 0; for (auto& t : s) { const Vec4 n = Across(t); const double part = (double)Dot(n, t.c[0].p) / 24; v += Dot(n, t.c[0].n + t.c[1].n + t.c[2].n + t.c[3].n) < 0 ? -part : part; } return v; }
// The corners of a convex hull with few of them.
std::vector<Vec4> Cutting::Shell(const std::vector<Bit>& s) {
    std::vector<Vec4> p; std::set<std::array<int, 4>> known; for (auto& t : s) for (auto& c : t.c) if (known.insert({ (int)std::lround(c.p.x * 2e3f), (int)std::lround(c.p.y * 2e3f), (int)std::lround(c.p.z * 2e3f), (int)std::lround(c.p.w * 2e3f) }).second) p.push_back(c.p);
    auto far = [](const std::vector<Vec4>& all) { std::vector<Vec4> r; std::set<size_t> pick; std::mt19937 random(5); std::normal_distribution<float> g; for (int i = 0; i < 56; i++) { const Vec4 d = i < 8 ? Axis(i / 2) * (i % 2 ? 1.0f : -1.0f) : Normalize({ g(random), g(random), g(random), g(random) }); size_t b = 0; float most = -1e30f; for (size_t k = 0; k < all.size(); k++) if (const float x = Dot(all[k], d); x > most + 1e-6f) { most = x; b = k; } if (pick.insert(b).second) r.push_back(all[b]); } return r; };
    auto r = far(p); std::vector<P4> q; for (auto& v : r) q.push_back({ v.x, v.y, v.z, v.w }); ConvexHull<4> test; if (!test.Make(q)) { std::vector<Vec4> thick; for (auto& v : r) for (int a = 0; a < 4; a++) for (float x : { -0.004f, 0.004f }) { Vec4 y = v; y[a] += x; thick.push_back(y); } r = far(thick); } return r;
}
