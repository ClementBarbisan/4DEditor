#include "Carving.h"
#include "Assets.h"
#include "Components.h"
#include "Convex4D.h"
#include "Cutting.h"
#include "Log.h"
#include "Model.h"
#include "Net.h"
#include "Script.h"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cmath>
#include <cstring>
#include <deque>
#include <mutex>
#include <random>
#include <thread>

REGISTER_COMPONENT(Carvable, "Physics");
using namespace Cutting;
namespace {
const char* const kMessage = "4d/carve";
std::string Base(const std::string& mesh) { return mesh.substr(0, mesh.find('#')); }

// One thread does all the cutting, one job after another. A browser has no threads, so there it happens at once.
struct Crew {
    std::mutex lock; std::condition_variable wake; std::deque<std::function<void()>> jobs; std::thread thread; bool quit = false;
    void Add(std::function<void()> job) {
#ifdef __EMSCRIPTEN__
        job();
#else
        std::lock_guard<std::mutex> l(lock); jobs.push_back(std::move(job)); if (!thread.joinable()) thread = std::thread([this] { Run(); }); wake.notify_one();
#endif
    }
    void Run() { for (;;) { std::function<void()> job; { std::unique_lock<std::mutex> l(lock); wake.wait(l, [&] { return quit || !jobs.empty(); }); if (quit) return; job = std::move(jobs.front()); jobs.pop_front(); } job(); } }
    ~Crew() { { std::lock_guard<std::mutex> l(lock); quit = true; } wake.notify_one(); if (thread.joinable()) thread.join(); }
};
Crew& TheCrew() { static Crew c; return c; }

// What all objects with the same model share: how its inside is divided.
struct Solid { Model model; Mesh4D shape; std::vector<Tet> tets; std::vector<std::vector<std::vector<Vec4>>> places; std::vector<Cell5> cells; };     // places: of the points, for each run and station along W
std::shared_ptr<Solid> SolidOf(const std::string& name) {
    static std::map<std::string, std::shared_ptr<Solid>> all; const Model* m = Models::Find(name); uint64_t key = 1469598103934665603ull; auto mix = [&](float f) { uint32_t u; memcpy(&u, &f, 4); key = (key ^ u) * 1099511628211ull; };
    if (m) { mix(m->thickness); mix(m->twist); mix((float)m->shape); for (auto& p : m->points) for (int i = 0; i < 3; i++) mix(p[i]); for (uint32_t t : m->triangles) mix((float)t); for (auto& p : m->solid) for (int i = 0; i < 4; i++) mix(p.p[i]); }
    auto& e = all[(m ? Assets::Root() + "/" : "") + name + " " + std::to_string(key)]; if (e) return e; if (all.size() > 24) { all.clear(); return SolidOf(name); }
    auto s = e = std::make_shared<Solid>(); if (!m) { if (const Mesh4D* shape = GetMesh(name)) s->shape = *shape; } else { s->model.points = m->points; s->model.triangles = m->triangles; s->model.cores = m->cores; s->model.shape = m->shape; s->model.thickness = m->thickness; s->model.twist = m->twist; if (!m->solid.empty()) s->shape = *GetMesh(name); }
    TheCrew().Add([s] {
        if (s->shape.tets.empty()) {
            const Filling f = Fill(s->model); s->tets = f.tets;
            for (auto& run : s->model.Stations()) { s->places.emplace_back(); for (auto& at : run) { auto& p = (s->places.back().emplace_back()); p.reserve(f.points.size()); for (auto& c : f.points) p.push_back(Model::Lift(at, c.p, c.core, c.reach)); } }
        } else { Vec4 middle; for (auto& v : s->shape.verts) middle += v.p * (1.0f / s->shape.verts.size()); for (size_t t = 0; t + 3 < s->shape.tets.size(); t += 4) { Cell5 c; c.p[0] = middle; for (int k = 0; k < 4; k++) c.p[k + 1] = s->shape.verts[s->shape.tets[t + k]].p; s->cells.push_back(c); } }       // convex: everything can be seen from the middle
    });
    return s;
}

struct Skin { std::vector<Vertex4> verts; std::vector<Tet> tets; std::vector<Vec4> edges; bool changed = false; };       // what one renderer shows
struct Hole { Vec4 at, reach; std::vector<HalfSpace> planes; };       // reach: half of the box around it
struct Shard { std::vector<std::shared_ptr<Mesh4D>> meshes; std::shared_ptr<ConvexSet> set; Vec4 pivot; float volume = 0; };     // a mesh for each look, some empty
struct Done { std::vector<std::shared_ptr<Mesh4D>> meshes; std::shared_ptr<ConvexSet> set; std::vector<Shard> shards; Vec4 at, way; bool hit = false, later = false; };      // later: what follows a moment after the hole can be seen
struct Order { Vec4 at, way, scale; float radius; uint32_t seed; int shards; };
// Some of the points, as far from each other as can be. Debris collides as a shape with few corners: nobody sees the difference, and it takes a fraction of the time.
std::vector<Vec4> Few(const std::vector<Vec4>& points, size_t most, const Vec4& scale) {
    if (points.size() <= most) return points; Vec4 middle; for (auto& p : points) middle += p * (1.0f / points.size()); std::vector<float> far; size_t next = 0; for (auto& p : points) { far.push_back(Length((p - middle) * scale)); if (far.back() > far[next]) next = far.size() - 1; }
    std::vector<Vec4> r; for (auto& x : far) x = 1e9f; while (r.size() < most) { const Vec4 at = points[next]; r.push_back(at); next = 0; for (size_t i = 0; i < points.size(); i++) { far[i] = std::min(far[i], Length((points[i] - at) * scale)); if (far[i] > far[next]) next = i; } } return r;
}
uint64_t NextVersion() { static std::atomic<uint64_t> v{ 1ull << 48 }; return ++v; }

// The planes of a rough ball with 24 sides: eight like those of a tesseract and sixteen that cut its corners. The same number gives the same hole everywhere.
std::vector<HalfSpace> Rough(const Order& o, const Vec4& at, Mat4& turn) {
    std::mt19937 random(o.seed * 2654435761u + 77u); auto any = [&] { return (random() >> 8) / 16777216.0f; };
    for (;;) { for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) turn[r][c] = any() * 2 - 1; bool good = true; Vec4 v[4]; for (int c = 0; c < 4; c++) { v[c] = turn.Col(c); for (int k = 0; k < c; k++) v[c] -= v[k] * Dot(v[c], v[k]); const float l = Length(v[c]); good &= l > 0.2f; v[c] = v[c] / std::max(l, 1e-6f); } if (!good) continue; for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) turn[r][c] = v[c][r]; break; }
    std::vector<HalfSpace> planes; for (int i = 0; i < 24; i++) { const int b = i - 8; planes.push_back({ turn * (i < 8 ? Axis(i / 2) * (i % 2 ? 1.0f : -1.0f) : Vec4(b & 1 ? 0.5f : -0.5f, b & 2 ? 0.5f : -0.5f, b & 4 ? 0.5f : -0.5f, b & 8 ? 0.5f : -0.5f)), (double)o.radius * (0.86f + 0.16f * any()) }); }
    for (auto& p : planes) { const double d = Dot(p.n, at * o.scale) + p.d; p.n = p.n * o.scale; const float l = Length(p.n); p.n = p.n / l; p.d = d / l; } return planes;      // measured in the world, but the object may be stretched
}
// Where a line first meets the surface, from a little before its start.
bool Meets(const std::vector<Skin>& skins, const Vec4& from, const Vec4& way, float start, float& best) {
    bool any = false; for (auto& s : skins) for (auto& t : s.tets) {
        const Vec4 &a = s.verts[t[0]].p, e[3] = { s.verts[t[1]].p - a, s.verts[t[2]].p - a, s.verts[t[3]].p - a }; Bit b; b.c[0].p = {}; for (int k = 0; k < 3; k++) b.c[k + 1].p = e[k]; const Vec4 n = Across(b);
        const float down = Dot(n, way); if (std::fabs(down) < 1e-12f) continue; const float l = Dot(n, a - from) / down; if (l < start || (any && l >= best)) continue; const Vec4 q = from + way * l - a; int skip = 0; for (int i = 1; i < 4; i++) if (std::fabs(n[i]) > std::fabs(n[skip])) skip = i;
        int ax[3], m = 0; for (int i = 0; i < 4; i++) if (i != skip) ax[m++] = i; auto det = [&](const Vec4& x, const Vec4& y, const Vec4& z) { return (double)x[ax[0]] * (y[ax[1]] * z[ax[2]] - y[ax[2]] * z[ax[1]]) - (double)x[ax[1]] * (y[ax[0]] * z[ax[2]] - y[ax[2]] * z[ax[0]]) + (double)x[ax[2]] * (y[ax[0]] * z[ax[1]] - y[ax[1]] * z[ax[0]]); };
        const double all = det(e[0], e[1], e[2]); if (std::fabs(all) < 1e-15) continue; const double u = det(q, e[1], e[2]) / all, v = det(e[0], q, e[2]) / all, w = det(e[0], e[1], q) / all; if (u < -1e-5 || v < -1e-5 || w < -1e-5 || u + v + w > 1 + 1e-5) continue; best = l; any = true;
    }
    return any;
}
// The part of a convex piece below all planes.
bool Trim(const ConvexPiece& piece, const std::vector<HalfSpace>& planes, ConvexPiece& out) {
    ConvexPiece now = piece; for (auto& p : planes) {
        std::vector<double> side; bool over = false, under = false; for (auto& v : now.verts) { side.push_back(Side(v, p.n, p.d)); (side.back() > 1e-5 ? over : under) = true; } if (!over) continue; if (!under) return false;
        std::vector<Vec4> c; for (size_t i = 0; i < side.size(); i++) if (side[i] <= 1e-5) c.push_back(now.verts[i]); for (auto& e : now.edges) if ((side[e.first] > 1e-5) != (side[e.second] > 1e-5)) c.push_back(Lerp(now.verts[e.first], now.verts[e.second], (float)(side[e.first] / (side[e.first] - side[e.second]))));
        ConvexPiece next; float volume; if (!WrapConvex(c, next, &volume) || volume < 1e-7f) return false; now = std::move(next); }
    out = std::move(now); return true;
}
}

struct Carvable::Work {
    std::shared_ptr<Solid> solid; std::vector<uint64_t> shown; uint64_t cut = 0; Mesh4D root;      // shown: the objects with the renderers; cut: the one with the broken surfaces, which is the last skin
    std::vector<Skin> skins; std::vector<std::pair<float, Vec4>> sizes; std::vector<std::string> names; std::vector<ConvexPiece> hulls; std::vector<Hole> holes;             // only the crew looks at these
    std::mutex lock; std::condition_variable ready; std::vector<Done> done; std::atomic<int> waiting{ 0 };

    void Do(const Order& o) {
        Done d; d.at = o.at; Make(o, d); std::lock_guard<std::mutex> l(lock); done.push_back(std::move(d)); waiting--; ready.notify_all();
    }
    std::shared_ptr<Mesh4D> MeshOf(const Skin& s, size_t look) const {
        auto m = std::make_shared<Mesh4D>(); m->verts = s.verts; m->tets.reserve(s.tets.size() * 4); for (auto& t : s.tets) m->tets.insert(m->tets.end(), t.begin(), t.end()); m->edges = s.edges; m->name = look < names.size() ? names[look] : "Inside";
        m->radius = look < sizes.size() ? sizes[look].first : root.radius; m->halfExtent = look < sizes.size() ? sizes[look].second : root.halfExtent; m->version = NextVersion(); return m;
    }
    void Make(const Order& o, Done& d) {
        Vec4 at = o.at; const float per = Length(o.way * o.scale); const Vec4 way = per > 0 ? o.way / per : Vec4();       // one step: one unit in the world
        if (per > 0) { float l; if (!Meets(skins, o.at, way, -o.radius, l)) return; at = o.at + way * (l + o.radius * 0.3f); d.at = o.at + way * l; }
        Hole h; Mat4 turn; h.at = at; h.planes = Rough(o, at, turn); for (int i = 0; i < 4; i++) h.reach[i] = o.radius * 1.45f / std::max(std::fabs(o.scale[i]), 1e-4f);
        auto away = [&](const Vec4* p, int n, int step = 1) { for (int i = 0; i < 4; i++) { bool low = true, high = true; for (int k = 0; k < n; k++) { const float x = p[k * step][i] - h.at[i]; low &= x < -h.reach[i]; high &= x > h.reach[i]; } if (low || high) return true; } return false; };
        auto beyond = [&](const Vec4* p, int n) { for (auto& q : h.planes) { bool out = true; for (int k = 0; k < n && out; k++) out = Side(p[k], q.n, q.d) >= 0; if (out) return true; } return false; };

        // The surface: what is inside of the hole goes, and what its edge runs through is cut.
        const int cutLook = (int)skins.size() - 1; std::vector<Bit> gone; std::vector<Bit> added;
        for (int k = 0; k <= cutLook; k++) {
            auto& s = skins[k]; size_t n = 0; const size_t before = s.tets.size(); added.clear();
            const size_t step = 8192; std::vector<char> near2(before); Shared((before + step - 1) / step, [&](size_t b) { for (size_t t = b * step; t < std::min(before, (b + 1) * step); t++) { const Tet& v = s.tets[t]; const Vec4 p[4] = { s.verts[v[0]].p, s.verts[v[1]].p, s.verts[v[2]].p, s.verts[v[3]].p }; near2[t] = !away(p, 4) && !beyond(p, 4); } });
            for (size_t t = 0; t < before; t++) {
                const Tet v = s.tets[t]; if (!near2[t]) { s.tets[n++] = v; continue; } Bit b{ { s.verts[v[0]], s.verts[v[1]], s.verts[v[2]], s.verts[v[3]] }, k };
                std::vector<Solid3> left; Solid3 in = Whole(b); if (!Within(in, h.planes)) { s.tets[n++] = v; continue; } Without(Whole(b), h.planes, left); for (auto& x : left) Divide(x, k, added); gone.push_back(b);
            }
            if (n == before) continue; s.tets.resize(n); s.changed = true; Put(s, added);
            std::vector<Vec4> edges; for (size_t e = 0; e + 1 < s.edges.size(); e += 2) { const Vec4 m = (s.edges[e] + s.edges[e + 1]) * 0.5f; if (!beyond(&m, 1)) continue; edges.push_back(s.edges[e]); edges.push_back(s.edges[e + 1]); } s.edges = std::move(edges);
        }
        // The inside near the hole, and the holes that were there before.
        std::vector<Prism4> blocks; for (auto& run : solid->places) for (size_t k = 0; k + 1 < run.size(); k++) for (auto& t : solid->tets) { Prism4 c; for (int i = 0; i < 4; i++) { c.p[i] = run[k][t[i]]; c.p[i + 4] = run[k + 1][t[i]]; } if (!away(c.p, 8) && !beyond(c.p, 8)) blocks.push_back(c); }
        std::vector<Cell5> cells; for (auto& c : solid->cells) if (!away(c.p, 5) && !beyond(c.p, 5)) cells.push_back(c);
        std::vector<const Hole*> old; for (auto& x : holes) { bool near2 = true; for (int i = 0; i < 4; i++) near2 &= std::fabs(x.at[i] - h.at[i]) < x.reach[i] + h.reach[i]; if (near2) old.push_back(&x); }
        if (gone.empty() && blocks.empty() && cells.empty()) return;
        // New surface on the planes of a convex body from number `from` on, as far as it goes through something solid.
        auto lids = [&](const std::vector<HalfSpace>& planes, size_t from, std::vector<Bit>& to) {       // from > 0: one of several that do this at the same time
            const size_t step = 32, count = blocks.size() + cells.size(); std::vector<std::vector<Bit>> parts((count + step - 1) / step);
            auto part = [&](size_t n) {
                std::vector<Solid3> list, next; for (size_t i = n * step; i < std::min(count, (n + 1) * step); i++) for (size_t w = from; w < planes.size(); w++) {
                    list.clear(); if (i < blocks.size()) Section(blocks[i], planes[w], list); else Section(cells[i - blocks.size()], planes[w], list); if (list.empty()) continue;
                    list.erase(std::remove_if(list.begin(), list.end(), [&](Solid3& x) { return !Within(x, planes, w); }), list.end()); for (auto* x : old) { next.clear(); for (auto& y : list) { Solid3 in = y; if (Within(in, x->planes)) Without(y, x->planes, next); else next.push_back(y); } std::swap(list, next); }
                    for (auto& x : list) Divide(x, cutLook, parts[n]);
                } }; if (from) for (size_t n = 0; n < parts.size(); n++) part(n); else Shared(parts.size(), part);
            for (auto& p : parts) for (auto& b : p) if (Length(Across(b)) > 1e-10f) to.push_back(b);
        };
        added.clear(); lids(h.planes, 0, added); if (gone.empty() && added.empty()) return; d.hit = true; const std::vector<Bit> rim = added; for (auto& b : added) for (auto& c : b.c) c.n = -c.n; if (!added.empty()) { Put(skins[cutLook], added); skins[cutLook].changed = true; }
        for (int k = 0; k <= cutLook; k++) { auto& s = skins[k]; if (s.changed) { Tidy(s); d.meshes.push_back(MeshOf(s, k)); s.changed = false; } else d.meshes.push_back(nullptr); }

        { Done now; now.at = d.at; now.way = o.way; now.hit = true; now.meshes = std::move(d.meshes); d.meshes.clear(); d.later = true; std::lock_guard<std::mutex> l(lock); done.push_back(std::move(now)); }       // it can be seen already

        // Collisions: each convex part that the hole touches is divided around it. A simpler hole with eight sides does for that.
        std::vector<HalfSpace> box; for (int i = 0; i < 8; i++) { const Vec4 n = turn * (Axis(i / 2) * (i % 2 ? 1.0f : -1.0f)) * o.scale; const float l = Length(n); box.push_back({ n / l, Dot(n / l, at) + o.radius * 0.95 / l }); }
        std::vector<std::vector<ConvexPiece>> parts(hulls.size()); std::vector<char> changed(hulls.size()); std::vector<Shard> shards(o.shards);
        auto divide = [&](size_t n) {
            const ConvexPiece& p = hulls[n]; if (p.round > 0 || away(p.verts.data(), (int)p.verts.size()) || beyond(p.verts.data(), (int)p.verts.size())) return; ConvexPiece rest = p; std::vector<ConvexPiece> made;
            for (auto& q : box) { ConvexPiece part, in; if (Trim(rest, { { -q.n, -q.d } }, part)) made.push_back(std::move(part)); if (!Trim(rest, { q }, in)) return; rest = std::move(in); } parts[n] = std::move(made); changed[n] = true;
        };
        // What was there flies out, in a few pieces.
        std::mt19937 random(o.seed + 5); auto any = [&] { return (random() >> 8) / 16777216.0f * 2 - 1; }; std::vector<Vec4> seeds; for (int i = 0; i < o.shards; i++) { Vec4 v; for (int k = 0; k < 4; k++) v[k] = any() * (k == 3 ? 0.6f : 1.0f); seeds.push_back(at * o.scale + v * (o.radius * 0.7f)); }
        auto shatter = [&](size_t i) {
            std::vector<HalfSpace> planes = h.planes, apart; for (int k = 0; k < o.shards; k++) if (k != (int)i) { const Vec4 n = (seeds[k] - seeds[i]), m = (seeds[k] + seeds[i]) * 0.5f; const double x = Dot(n, m); const Vec4 q = n * o.scale; const float l = Length(q); if (l > 1e-6f) apart.push_back({ q / l, x / l }); } planes.insert(planes.end(), apart.begin(), apart.end());
            std::vector<Bit> bits; for (auto& b : gone) { Solid3 x = Whole(b); if (Within(x, planes)) Divide(x, b.look, bits); } for (auto& b : rim) { Solid3 x = Whole(b); if (Within(x, apart)) Divide(x, b.look, bits); } lids(planes, h.planes.size(), bits); bits.erase(std::remove_if(bits.begin(), bits.end(), [](const Bit& b) { return Length(Across(b)) < 1e-10f; }), bits.end()); if (bits.size() < 5) return;
            Shard s; s.volume = (float)std::fabs(Volume(bits)) * std::fabs(o.scale.x * o.scale.y * o.scale.z * o.scale.w); if (s.volume < 0.02f * std::pow(o.radius, 4.0f)) return;
            Vec4 lo = bits[0].c[0].p, hi = lo; for (auto& b : bits) for (auto& c : b.c) for (int a = 0; a < 4; a++) { lo[a] = std::min(lo[a], c.p[a]); hi[a] = std::max(hi[a], c.p[a]); } s.pivot = (lo + hi) * 0.5f;
            Mesh4D body; std::vector<Vec4> shell = Few(Shell(bits), 12, o.scale); for (auto& v : shell) v = (v - s.pivot) * 0.9f; ConvexPiece c; if (!WrapConvex(shell, c, nullptr, &body.centroid, &body.moment)) return; body.hasMass = true; body.pieces.push_back(c); std::vector<Skin> skin(skins.size()); for (int k = 0; k <= cutLook; k++) { std::vector<Bit> own; for (auto& b : bits) if (b.look == k) { own.push_back(b); for (auto& x : own.back().c) x.p -= s.pivot; } Put(skin[k], own); }
            for (auto& e : c.edges) { skin[cutLook].edges.push_back(c.verts[e.first]); skin[cutLook].edges.push_back(c.verts[e.second]); } const Vec4 half = (hi - lo) * 0.5f; body.radius = Length(half); s.set = std::make_shared<ConvexSet>(MakeConvexSet(body));
            for (int k = 0; k <= cutLook; k++) { if (skin[k].tets.empty()) { s.meshes.push_back(nullptr); continue; } auto m = MeshOf(skin[k], k); m->radius = body.radius; m->halfExtent = half; m->hasMass = true; m->centroid = body.centroid; m->moment = body.moment; s.meshes.push_back(m); } shards[i] = std::move(s);
        };
        Shared(shards.size() + hulls.size(), [&](size_t n) { if (n < shards.size()) shatter(n); else divide(n - shards.size()); });
        for (auto& s : shards) if (s.set) d.shards.push_back(std::move(s)); std::vector<ConvexPiece> hull; bool moved = false; for (size_t n = 0; n < hulls.size(); n++) if (changed[n]) { moved = true; for (auto& x : parts[n]) hull.push_back(std::move(x)); } else hull.push_back(std::move(hulls[n]));
        hulls = std::move(hull); if (moved) { Mesh4D m = root; m.pieces = hulls; d.set = std::make_shared<ConvexSet>(MakeConvexSet(m)); }
        d.way = o.way; holes.push_back(std::move(h));
    }
    static void Put(Skin& s, const std::vector<Bit>& bits) {          // corners at the same place that look the same become one
        std::map<std::array<int, 12>, uint32_t> known; for (auto& b : bits) { Tet t; for (int k = 0; k < 4; k++) { const Vertex4& c = b.c[k]; const Vec4 n = Dot(c.n, c.n) > 1e-12f ? Normalize(c.n) : Axis(1); std::array<int, 12> key{}; for (int a = 0; a < 4; a++) { key[a] = (int)std::lround(c.p[a] * 1e5f); key[4 + a] = (int)std::lround(n[a] * 200); key[8 + a] = (int)std::lround(std::clamp(c.t[a], -1e4f, 1e4f) * 1e4f); } auto f = known.emplace(key, (uint32_t)s.verts.size()); if (f.second) s.verts.push_back({ c.p, n, c.t }); t[k] = f.first->second; } s.tets.push_back(t); }
    }
    static void Tidy(Skin& s) { std::vector<uint32_t> to(s.verts.size(), ~0u); uint32_t n = 0; for (auto& t : s.tets) for (uint32_t i : t) to[i] = 0; for (size_t i = 0; i < to.size(); i++) if (!to[i]) { s.verts[n] = s.verts[i]; to[i] = n++; } s.verts.resize(n); for (auto& t : s.tets) for (uint32_t& i : t) i = to[i]; }
};

Carvable::Carvable() = default; Carvable::~Carvable() = default;
void Carvable::Reflect(Visitor& v) {
    v.Float("Hole Size", size, 0.02f, 0.05f, 100); v.Float("Break Speed", breakSpeed, 0.1f, 0, 1000); v.Int("Debris", debris, 0, 12); v.Float("Force", force, 0.1f, 0, 1000); v.Float("Debris Seconds", debrisSeconds, 0.1f, 0, 3600); v.Color("Inside", inside); v.Int("Most Holes", most, 1, 1000);
}
std::string Carvable::Problem(const GameObject& o) {
    auto* r = o.Get<MeshRenderer>(); if (!r) return "It needs a MeshRenderer with a 3D model or a convex shape."; const Model* m = Models::Find(r->mesh);
    if (m) return m->Moves() ? "Figures that move cannot have holes. Use a Destructible." : ""; return GetMesh(r->mesh) && GetConvexShape(r->mesh) ? "" : "Holes need a 3D model or a convex shape such as the Tesseract.";
}
bool Carvable::Prepare() {
    if (work) return true; if (const std::string p = Problem(*owner); !p.empty()) { if (!told) LOG_WARN("'%s' cannot have holes. %s", owner->name.c_str(), p.c_str()); told = true; return false; }
    auto w = std::make_shared<Work>(); auto* first = owner->Get<MeshRenderer>(); const std::string name = Base(first->mesh); w->solid = SolidOf(name); w->root = *GetMesh(first->mesh);
    auto add = [&](GameObject& o) { auto* r = o.Get<MeshRenderer>(); const Mesh4D* m = r ? GetMesh(r->mesh) : nullptr; if (!m || Base(r->mesh) != name) return; Skin s; s.verts = m->verts; s.edges = m->edges; for (size_t t = 0; t + 3 < m->tets.size(); t += 4) s.tets.push_back({ m->tets[t], m->tets[t + 1], m->tets[t + 2], m->tets[t + 3] }); w->skins.push_back(std::move(s)); w->sizes.push_back({ m->radius, m->halfExtent }); w->names.push_back(m->name); w->shown.push_back(o.id); };
    add(*owner); for (auto& c : owner->children) add(*c); w->skins.emplace_back(); for (auto& x : w->sizes) { w->root.radius = std::max(w->root.radius, x.first); for (int i = 0; i < 4; i++) w->root.halfExtent[i] = std::max(w->root.halfExtent[i], x.second[i]); }
    w->hulls = w->root.pieces; if (w->hulls.empty()) { std::vector<Bit> bits; for (auto& s : w->skins) for (auto& t : s.tets) bits.push_back({ { s.verts[t[0]], s.verts[t[1]], s.verts[t[2]], s.verts[t[3]] }, 0 }); ConvexPiece p; if (WrapConvex(Shell(bits), p)) w->hulls.push_back(std::move(p)); } w->root.verts.clear(); w->root.tets.clear(); w->root.edges.clear(); work = w; return true;
}
void Carvable::Start(Scene& s) {
    Prepare(); Net::On(s, kMessage, this, [this, &s](int, const Json& a) { Receive(s, a, false); });
}
// What was hit before this machine joined. The host keeps the list.
void Carvable::CatchUp(Scene& s) {
    const uint64_t id = s.net ? s.net->NetIdOf(*owner) : 0; if (!id) return; caughtUp = true; const std::string list = "4d/carved/" + std::to_string(id); auto all = [this, &s](const Json& v) { for (auto& a : v.arr) Receive(s, a, true); };
    if (s.net->IsHost()) { if (!Net::Get(s, list).arr.empty()) Net::Set(s, list, Json::MakeArray()); } else { all(Net::Get(s, list)); Net::OnChange(s, list, this, all); }
}
void Carvable::Carve(Scene& s, const Vec4& at, const Vec4& direction, float width) {
    const Affine4 in = Inverse(owner->World()); const Vec4 p = in.Point(at), d = Dot(direction, direction) > 1e-12f ? in.m * Normalize(direction) : Vec4(); const float w = width > 0 ? width : size; const uint32_t seed = (uint32_t)Net::Me(s) << 24 | (++made & 0xFFFFFF);
    if (s.net && s.net->state == NetSession::Running) if (const uint64_t id = s.net->NetIdOf(*owner)) { Json a = Json::MakeArray(); a.arr.push_back(Json(std::to_string(id))); for (const Vec4& v : { p, d }) for (int i = 0; i < 4; i++) a.arr.push_back(Json((double)v[i])); a.arr.push_back(Json((double)w)); a.arr.push_back(Json((double)seed)); Net::Send(s, kMessage, a); return; }
    Add(s, p, d, w, seed, false);
}
void Carvable::Receive(Scene& s, const Json& a, bool quiet) {
    if (!s.net || a.arr.size() < 11 || a.arr[0].StringOr("") != std::to_string(s.net->NetIdOf(*owner))) return; Vec4 v[2]; for (int i = 0; i < 8; i++) { const float x = (float)a.arr[i + 1].FloatOr(0); if (!std::isfinite(x)) return; v[i / 4][i % 4] = x; }
    const uint32_t seed = (uint32_t)a.arr[10].num; if (known.count(seed) || holes >= most) return; Add(s, v[0], v[1], (float)a.arr[9].FloatOr(1), seed, quiet);
    if (s.net->IsHost()) { const std::string list = "4d/carved/" + a.arr[0].str; Json all = Net::Get(s, list); if (all.type != Json::Array) all = Json::MakeArray(); all.arr.push_back(a); Net::Set(s, list, all); }        // for those who join later
}
void Carvable::Add(Scene& s, const Vec4& at, const Vec4& direction, float width, uint32_t seed, bool quiet) {
    if (holes >= most || !(width > 0) || !Prepare() || !known.insert(seed).second) return; holes++; auto w = work; w->waiting++; const Order o{ at, direction, owner->WorldScale(), std::min(width, 1000.0f) / 2, seed, quiet ? 0 : std::clamp(debris, 0, 12) }; TheCrew().Add([w, o] { w->Do(o); }); (void)s;
}
void Carvable::Update(Scene& s, float) { if (!caughtUp) CatchUp(s); if (work) Show(s); }
void Carvable::Finish(Scene& s) { if (!work) return; { std::unique_lock<std::mutex> l(work->lock); work->ready.wait(l, [&] { return work->waiting <= 0; }); } Show(s); }
void Carvable::OnCollision(Scene& s, GameObject& other) {
    if (breakSpeed <= 0 || s.impact.speed < breakSpeed || !Net::IsMine(s, other)) return; auto* b = other.Get<Rigidbody>(); if (b && b->canRest) return;       // rubble does no further harm
    for (auto* o : { &other, owner }) if (auto* c = o->Get<Collider>(); c && c->isTrigger) return; Carve(s, s.impact.point, s.impact.direction);
}
void Carvable::Show(Scene& s) {
    std::vector<Done> all; { std::lock_guard<std::mutex> l(work->lock); all.swap(work->done); }
    for (auto& d : all) {
        if (!d.hit) { holes--; continue; } auto* first = owner->Get<MeshRenderer>(); if (!first) return; std::vector<MeshRenderer*> looks; for (uint64_t id : work->shown) { auto* o = s.Find(id); looks.push_back(o ? o->Get<MeshRenderer>() : nullptr); }
        auto broken = [&](MeshRenderer& r) { r.mesh.clear(); r.color = inside; r.roughness = 0.9f; r.castShadow = first->castShadow; r.outline = false; r.stencil = first->stencil; r.stencilValue = first->stencilValue; r.renderOrder = first->renderOrder; };
        d.meshes.resize(work->shown.size() + 1); if (d.meshes.back() && !s.Find(work->cut)) { auto* o = s.Create("Inside", owner); broken(*o->Add<MeshRenderer>()); work->cut = o->id; looks = {}; for (uint64_t id : work->shown) { auto* x = s.Find(id); looks.push_back(x ? x->Get<MeshRenderer>() : nullptr); } } auto* cut = s.Find(work->cut); looks.push_back(cut ? cut->Get<MeshRenderer>() : nullptr);
        for (size_t i = 0; i < looks.size(); i++) if (looks[i] && d.meshes[i]) looks[i]->carved = d.meshes[i]; if (d.set) first->carvedSet = d.set;
        const Affine4 world = owner->World(); const Mat4 turn = owner->WorldRotation(); const Vec4 scale = owner->WorldScale(), place = world.Point(d.at), way = Dot(d.way, d.way) > 0 ? Normalize(world.m * d.way) : Vec4(); auto* shell = owner->Get<Collider>(); auto* body = owner->Get<Rigidbody>(); int n = 0;
        if (d.set) s.ForEach([&](GameObject& o) { if (auto* b = o.Get<Rigidbody>(); b && b->canRest && Length(o.WorldPosition() - place) < size * 3 + Length(o.WorldScale())) b->still = 0; });       // what lay on it may fall now
        const std::string name = owner->name + " Debris";
        for (auto& x : d.shards) {
            n++; GameObject* top = nullptr; for (size_t i = 0; i < x.meshes.size(); i++) if (x.meshes[i]) {
                auto* g = s.Create(name, top); auto* r = g->Add<MeshRenderer>(); if (i + 1 == x.meshes.size() || !looks[i]) broken(*r); else { static_cast<Drawable&>(*r) = static_cast<const Drawable&>(*looks[i]); r->mesh.clear(); r->castShadow = looks[i]->castShadow; r->outline = false; if (x.meshes[i]->verts[0].t.w == 0 && (!r->Look().texture.empty() || !r->Look().normalMap.empty())) { r->MakeUnique(); for (int k = 0; k < 4; k++) r->textureOffset[k] -= x.pivot[k] * (r->mapping == Surface::FitObject ? 1 : scale[k]) * r->textureSize; } }
                r->carved = x.meshes[i]; if (!top) { top = g; r->carvedSet = x.set; } }
            if (!top) continue; top->SetWorldScale(scale); top->SetWorldRotation(turn); top->SetWorldPosition(world.Point(x.pivot)); auto* c = top->Add<Collider>(); c->shape = Collider::Convex; if (shell) { c->friction = shell->friction; c->bounciness = shell->bounciness; c->layer = shell->layer; c->passes = shell->passes; }
            auto* b = top->Add<Rigidbody>(); b->mass = std::clamp(10 * std::pow(x.volume, 0.75f), 0.05f, 100.0f); b->canRest = true; const Vec4 out = top->WorldPosition() - place; const Vec4 aside = out - way * Dot(out, way); const float far = Length(aside), luck = 0.8f + 0.4f * std::fabs(std::sin(n * 7.7f));
            Vec4 v = way * (-force * luck) + (far > 1e-4f ? aside / far : Axis(1)) * (force * luck * (Dot(way, way) > 0 ? 0.3f : 1.0f)); if (force > 0.5f) { b->leaves = owner->id; b->leaving = std::min(1.2f * size / force, 0.8f); }      // back to where the hit came from, and out of the hole if (body) v += body->velocity; b->startVelocity = b->velocity = v;
            for (int i = 0; i < 3; i++) b->startSpin.a[i == 0 ? XY : i == 1 ? XZ : YZ] = force * 30 * std::sin(n * 12.9898f + i * 78.233f); if (debrisSeconds > 0) s.After(debrisSeconds * (0.8f + 0.4f * std::fabs(std::sin(n * 4.1f))), nullptr, [&s, id = top->id] { if (auto* o = s.Find(id)) s.Destroy(*o); });
        }
        if (!d.later) continue; Json a = Json::MakeArray(), v = Json::MakeObject(), p = Json::MakeArray(); for (int i = 0; i < 4; i++) p.arr.push_back(Json(place[i])); v.Set("v", p); a.arr.push_back(v); s.Fire(*owner, "carve", a);
    }
}
