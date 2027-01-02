#include "Carving.h"
#include "Assets.h"
#include "Components.h"
#include "Convex4D.h"
#include "Cutting.h"
#include "Log.h"
#include "Model.h"
#include "Net.h"
#include "Physics4D.h"
#include "Script.h"
#include "Support.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <cstring>
#include <deque>
#include <mutex>
#include <random>
#include <thread>
#include <unordered_map>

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
Crew& TheFitters() { static Crew c; return c; }       // what may take a few seconds and is not waited for

#if defined(__EMSCRIPTEN__)
constexpr size_t kCloseParts = 0;          // a browser would stand still for that time
#elif defined(__ANDROID__)
constexpr size_t kCloseParts = 400;
#else
constexpr size_t kCloseParts = 900;
#endif
// What all objects with the same model share: how its inside is divided.
struct Solid { Model model; Mesh4D shape; std::vector<Tet> tets; std::vector<std::vector<std::vector<Vec4>>> places; std::vector<Cell5> cells; std::vector<ConvexPiece> close; std::shared_ptr<ConvexSet> set; std::atomic<bool> fitted{ false }; };     // places: of the points, for each run and station along W. close: colliders that follow the surface, set: the same, ready for use
// The colliders of a model are a few large hulls, which stand out from its walls and fill its rooms. A Carvable gets many small ones instead.
void Fit(Solid& s, const Filling& whole) {
    const bool straight = s.model.twist == 0 && (s.model.shape == Model::Body || s.model.shape == Model::Straight); const auto parts = Parts(whole, kCloseParts, 0.00002); std::vector<std::vector<ConvexPiece>> made(parts.size());
    const bool body = straight && s.model.shape == Model::Body && s.model.cores.size() == s.model.points.size();
    Shared(parts.size(), [&](size_t n) { if (body) { std::vector<Model::Corner> part; for (auto& c : parts[n]) part.push_back({ c.p, c.core, c.reach }); s.model.Along(part, made[n]); return; } std::vector<std::vector<Station>> stretches; for (auto& run : s.model.Stations()) { std::vector<Station> few; for (size_t k = 0; k < run.size(); k += 2) few.push_back(run[k]); if (run.size() % 2 == 0) few.push_back(run.back()); if (straight) stretches.push_back(few); else for (size_t k = 0; k + 1 < few.size(); k++) stretches.push_back({ few[k], few[k + 1] }); }
        for (auto& x : stretches) { std::vector<Vec4> v; for (auto& at : x) for (auto& c : parts[n]) { const Vec4 q = Model::Lift(at, c.p, c.core, c.reach); bool twice = false; for (auto& o : v) twice |= Dot(o - q, o - q) < 1e-8f; if (!twice) v.push_back(q); } ConvexPiece c; if (v.size() > 4 && WrapConvex(v, c)) made[n].push_back(std::move(c)); } });
    for (auto& m : made) for (auto& c : m) s.close.push_back(std::move(c)); if (s.close.empty()) return;
    Mesh4D all; all.pieces = s.close; s.set = std::make_shared<ConvexSet>(MakeConvexSet(all));
}
std::shared_ptr<Solid> SolidOf(const std::string& name) {
    static std::map<std::string, std::shared_ptr<Solid>> all; const Model* m = Models::Find(name); uint64_t key = 1469598103934665603ull; auto mix = [&](float f) { uint32_t u; memcpy(&u, &f, 4); key = (key ^ u) * 1099511628211ull; };
    if (m) { mix(m->thickness); mix(m->twist); mix((float)m->shape); for (auto& p : m->points) for (int i = 0; i < 3; i++) mix(p[i]); for (uint32_t t : m->triangles) mix((float)t); for (auto& p : m->solid) for (int i = 0; i < 4; i++) mix(p.p[i]); }
    auto& e = all[(m ? Assets::Root() + "/" : "") + name + " " + std::to_string(key)]; if (e) return e; if (all.size() > 24) { all.clear(); return SolidOf(name); }
    auto s = e = std::make_shared<Solid>(); if (!m) { if (const Mesh4D* shape = GetMesh(name)) s->shape = *shape; } else { s->model.points = m->points; s->model.triangles = m->triangles; s->model.cores = m->cores; s->model.skeleton.joints = m->skeleton.joints; s->model.shape = m->shape; s->model.low = m->low; s->model.high = m->high; s->model.thickness = m->thickness; s->model.twist = m->twist; if (!m->solid.empty()) s->shape = *GetMesh(name); }
    if (!m || !m->solid.empty() || !kCloseParts) s->fitted = true;
    TheCrew().Add([s] {
        if (s->shape.tets.empty()) {
            const Filling f = Fill(s->model); s->tets = f.tets;
            for (auto& run : s->model.Stations()) { s->places.emplace_back(); for (auto& at : run) { auto& p = (s->places.back().emplace_back()); p.reserve(f.points.size()); for (auto& c : f.points) p.push_back(Model::Lift(at, c.p, c.core, c.reach)); } }
            if (!s->fitted) TheFitters().Add([s, f] { Fit(*s, f); s->fitted = true; });
        } else { Vec4 middle; for (auto& v : s->shape.verts) middle += v.p * (1.0f / s->shape.verts.size()); for (size_t t = 0; t + 3 < s->shape.tets.size(); t += 4) { Cell5 c; c.p[0] = middle; for (int k = 0; k < 4; k++) c.p[k + 1] = s->shape.verts[s->shape.tets[t + k]].p; s->cells.push_back(c); } }       // convex: everything can be seen from the middle
    });
    return s;
}

struct Skin { std::vector<Vertex4> verts; std::vector<Tet> tets; std::vector<Vec4> edges; bool changed = false; };       // what one renderer shows
struct Hole { Vec4 at, reach; std::vector<HalfSpace> planes; };       // reach: half of the box around it
struct Shard { std::vector<std::shared_ptr<Mesh4D>> meshes; std::shared_ptr<ConvexSet> set; Vec4 pivot; float volume = 0; Mesh4D root; std::shared_ptr<void> work; };     // a mesh for each look, some empty. root: its size, mass and hull. work: what it needs to get holes itself
struct Done { std::vector<std::shared_ptr<Mesh4D>> meshes; std::shared_ptr<ConvexSet> set; std::vector<Shard> shards; Vec4 at, way; bool hit = false, later = false, ask = false, fall = false, fits = false; };      // ask: for what the object stands on. fall: parts that came off. later: what follows a moment after the hole can be seen
constexpr int kMostParts = 6;        // into how many parts something that falls breaks at most
// What a part that fell takes along from the whole: where there is something, and the holes.
struct Before { Support support; std::vector<Hole> holes; };
ConvexPiece Moved(ConvexPiece p, const Vec4& by) { for (auto& v : p.verts) v += by; for (auto& f : p.planes) f.second += Dot(f.first, by); return p; }
struct Order { Vec4 at, way, scale; float radius; uint32_t seed; int shards; bool quiet = false; float long4 = 1; };       // quiet: made before this machine was there. long4: how many times as long along W as it is wide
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
    for (auto& p : planes) { p.n.w /= o.long4; const double d = Dot(p.n, at * o.scale) + p.d; p.n = p.n * o.scale; const float l = Length(p.n); p.n = p.n / l; p.d = d / l; } return planes;      // measured in the world, but the object may be stretched
}
// Where a line first meets the surface, from a little before its start.
bool Meets(const std::vector<Skin>& skins, const Vec4& from, const Vec4& way, float start, float& best) {
    bool any = false; for (auto& s : skins) for (auto& t : s.tets) { float l; if (MeetsTet(s.verts[t[0]].p, s.verts[t[1]].p, s.verts[t[2]].p, s.verts[t[3]].p, from, way, start, l) && (!any || l < best)) { best = l; any = true; } }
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
    bool asked = false, early = false;      // for Fitted. early: it got the better colliders before the first hole
    std::shared_ptr<Solid> solid; std::vector<uint64_t> shown; uint64_t cut = 0; Mesh4D root;      // shown: the objects with the renderers; cut: the one with the broken surfaces, which is the last skin
    std::vector<Skin> skins; std::vector<std::pair<float, Vec4>> sizes; std::vector<std::string> names; std::vector<ConvexPiece> hulls; std::vector<Hole> holes;             // only the crew looks at these
    std::mutex lock; std::condition_variable ready; std::vector<Done> done; std::atomic<int> waiting{ 0 };
    // Of a part that fell. All the cutting is done where the part was in the whole; offset: from there to its own middle. bounds: where the next part begins. from: its surfaces, until the first hole
    Vec4 offset; std::vector<HalfSpace> bounds; std::shared_ptr<const Before> before; std::vector<std::shared_ptr<Mesh4D>> from; uint32_t part = 0;
    void Unpack() {
        if (!before) return; support = before->support; holes = before->holes; fell = true; before = nullptr;
        for (auto& m : from) { Skin s; if (m) { s.verts = m->verts; s.edges = m->edges; for (auto& v : s.verts) v.p += offset; for (auto& v : s.edges) v += offset; for (size_t t = 0; t + 3 < m->tets.size(); t += 4) s.tets.push_back({ m->tets[t], m->tets[t + 1], m->tets[t + 2], m->tets[t + 3] }); } skins.push_back(std::move(s)); } from.clear();
    }
    std::shared_ptr<ConvexSet> SetOf() const { Mesh4D m = root; m.pieces.clear(); for (auto& p : hulls) m.pieces.push_back(Moved(p, offset * -1)); return std::make_shared<ConvexSet>(MakeConvexSet(m)); }

    void Do(const Order& o) {
        Unpack(); Done d; d.at = o.at; Make(o, d); const bool hit = d.hit; { std::lock_guard<std::mutex> l(lock); done.push_back(std::move(d)); } Done f; if (hit) Drop(o, f); std::lock_guard<std::mutex> l(lock); if (f.fall) done.push_back(std::move(f)); waiting--; ready.notify_all();
    }
    std::shared_ptr<Mesh4D> MeshOf(const Skin& s, size_t look, const Vec4& by = {}, bool tree = true) const {
        auto m = std::make_shared<Mesh4D>(); m->verts = s.verts; m->tets.reserve(s.tets.size() * 4); for (auto& t : s.tets) m->tets.insert(m->tets.end(), t.begin(), t.end()); m->edges = s.edges; if (Dot(by, by) > 0) { for (auto& v : m->verts) v.p -= by; for (auto& v : m->edges) v -= by; } m->name = look < names.size() ? names[look] : "Inside";
        m->radius = look < sizes.size() ? sizes[look].first : root.radius; m->halfExtent = look < sizes.size() ? sizes[look].second : root.halfExtent; m->version = NextVersion(); if (PrepareMesh) m->loaded = PrepareMesh(*m); if (tree) m->tree = MakeTree(*m); return m;
    }
    // The inside near a convex body, and the holes that go through it.
    struct Region { std::vector<Prism4> blocks; std::vector<Cell5> cells; std::vector<const Hole*> old; }; Support support;
    // New surface on the planes of a convex body from number `from` on, as far as it goes through something solid.
    void Lids(const Region& r, const std::vector<HalfSpace>& planes, size_t from, std::vector<Bit>& to, bool alone) const {        // alone: one of several that do this at the same time
        const int cutLook = (int)skins.size() - 1; const auto& blocks = r.blocks; const auto& cells = r.cells; const size_t step = 32, count = blocks.size() + cells.size(); std::vector<std::vector<Bit>> parts((count + step - 1) / step);
        auto part = [&](size_t n) {
            std::vector<Solid3> list, next; for (size_t i = n * step; i < std::min(count, (n + 1) * step); i++) for (size_t w = from; w < planes.size(); w++) {
                list.clear(); if (i < blocks.size()) Section(blocks[i], planes[w], list); else Section(cells[i - blocks.size()], planes[w], list); if (list.empty()) continue;
                list.erase(std::remove_if(list.begin(), list.end(), [&](Solid3& x) { return !Within(x, planes, w) || (!bounds.empty() && !Within(x, bounds)); }), list.end()); for (auto* x : r.old) { next.clear(); for (auto& y : list) { Solid3 in = y; if (Within(in, x->planes)) Without(y, x->planes, next); else next.push_back(y); } std::swap(list, next); }
                for (auto& x : list) Divide(x, cutLook, parts[n]);
            } }; if (alone) for (size_t n = 0; n < parts.size(); n++) part(n); else Shared(parts.size(), part);
        for (auto& p : parts) for (auto& b : p) if (Length(Across(b)) > 1e-10f && !(fell && support.At((b.c[0].p + b.c[1].p + b.c[2].p + b.c[3].p) * 0.25f) == Support::Gone)) to.push_back(b);
    }
    int StateOf(const Bit& b) const { const Vec4 n = Across(b); const float l = Length(n * support.scale); Vec4 p = (b.c[0].p + b.c[1].p + b.c[2].p + b.c[3].p) * 0.25f; if (l > 1e-12f) p -= n * (support.unit * 0.3f / l); return support.At(p); }       // a little below the surface
    // Takes away what is inside of a hole. gone: the surface that was there; rim: the new walls, as the outside of what was there. False: nothing is there.
    bool Take(const Hole& h, std::vector<Bit>& gone, std::vector<Bit>& rim, Region& near4) {
        auto away = [&](const Vec4* p, int n) { for (int i = 0; i < 4; i++) { bool low = true, high = true; for (int k = 0; k < n; k++) { const float x = p[k][i] - h.at[i]; low &= x < -h.reach[i]; high &= x > h.reach[i]; } if (low || high) return true; } return false; };
        auto beyond = [&](const Vec4* p, int n) { for (auto& q : h.planes) { bool out = true; for (int k = 0; k < n && out; k++) out = Side(p[k], q.n, q.d) >= 0; if (out) return true; } return false; };
        const int cutLook = (int)skins.size() - 1; std::vector<Bit> added;
        // The surface: what is inside of the hole goes, and what its edge runs through is cut.
        for (int k = 0; k <= cutLook; k++) {
            auto& s = skins[k]; size_t n = 0; const size_t before = s.tets.size(); added.clear();
            const size_t step = 8192; std::vector<char> near2(before); Shared((before + step - 1) / step, [&](size_t b) { for (size_t t = b * step; t < std::min(before, (b + 1) * step); t++) { const Tet& v = s.tets[t]; const Vec4 p[4] = { s.verts[v[0]].p, s.verts[v[1]].p, s.verts[v[2]].p, s.verts[v[3]].p }; near2[t] = !away(p, 4) && !beyond(p, 4); } });
            std::vector<uint32_t> close; for (size_t t = 0; t < before; t++) if (near2[t]) close.push_back((uint32_t)t); const size_t few = 64, runs = (close.size() + few - 1) / few; std::vector<std::vector<Bit>> outer(runs), inner(runs);
            Shared(runs, [&](size_t r) { std::vector<Solid3> left; for (size_t i = r * few; i < std::min(close.size(), (r + 1) * few); i++) { const Tet& v = s.tets[close[i]]; const Bit b{ { s.verts[v[0]], s.verts[v[1]], s.verts[v[2]], s.verts[v[3]] }, k }; Solid3 in = Whole(b); if (!Within(in, h.planes)) { near2[close[i]] = false; continue; }
                left.clear(); Without(Whole(b), h.planes, left); for (auto& x : left) Divide(x, k, outer[r]); Divide(in, k, inner[r]); } });
            for (size_t t = 0; t < before; t++) if (!near2[t]) { const Tet v = s.tets[t]; s.tets[n++] = v; } for (auto& x : outer) added.insert(added.end(), x.begin(), x.end()); for (auto& x : inner) gone.insert(gone.end(), x.begin(), x.end());
            if (n == before) continue; s.tets.resize(n); s.changed = true; Put(s, added);
            std::vector<Vec4> edges; for (size_t e = 0; e + 1 < s.edges.size(); e += 2) { const Vec4 m = (s.edges[e] + s.edges[e + 1]) * 0.5f; if (!beyond(&m, 1)) continue; edges.push_back(s.edges[e]); edges.push_back(s.edges[e + 1]); } s.edges = std::move(edges);
        }
        // The inside near the hole, and the holes that were there before.
        auto& blocks = near4.blocks; for (auto& run : solid->places) for (size_t k = 0; k + 1 < run.size(); k++) for (auto& t : solid->tets) { Prism4 c; for (int i = 0; i < 4; i++) { c.p[i] = run[k][t[i]]; c.p[i + 4] = run[k + 1][t[i]]; } if (!away(c.p, 8) && !beyond(c.p, 8)) blocks.push_back(c); }
        auto& cells = near4.cells; for (auto& c : solid->cells) if (!away(c.p, 5) && !beyond(c.p, 5)) cells.push_back(c);
        auto& old = near4.old; for (auto& x : holes) { bool near2 = true; for (int i = 0; i < 4; i++) near2 &= std::fabs(x.at[i] - h.at[i]) < x.reach[i] + h.reach[i]; if (near2) old.push_back(&x); }
        if (gone.empty() && near4.blocks.empty() && near4.cells.empty()) return false;
        added.clear(); Lids(near4, h.planes, 0, added, false);
        if (gone.empty() && added.empty()) return false; rim = added; for (auto& b : added) for (auto& c : b.c) c.n = -c.n; if (!added.empty()) { Put(skins[cutLook], added); skins[cutLook].changed = true; } return true;
    }
    struct Cut { std::vector<HalfSpace> planes; Vec4 at, reach; float slack; }; std::vector<Cut> cuts; bool fitted = false;       // cuts: what the holes took from the colliders
    bool Refit() {             // the colliders that follow the surface, once they are ready
        if (fitted || part || fell || !solid->fitted) return false; fitted = true; if (solid->close.empty()) return false; std::vector<std::vector<ConvexPiece>> left(solid->close.size()); Shared(left.size(), [&](size_t n) { left[n].push_back(solid->close[n]); for (auto& c : cuts) { std::vector<ConvexPiece> next; for (auto& p : left[n]) if (Away(p, c.at, c.reach) || !Around(p, c.planes, 0, c.slack, next)) next.push_back(std::move(p)); left[n] = std::move(next); } });
        hulls.clear(); for (auto& l : left) for (auto& p : l) hulls.push_back(std::move(p)); return true;
    }
    void Fitted() { Done d; if (Refit()) { d.hit = d.fits = true; d.set = SetOf(); } std::lock_guard<std::mutex> l(lock); if (d.hit) done.push_back(std::move(d)); waiting--; ready.notify_all(); }
    static bool Away(const ConvexPiece& p, const Vec4& at, const Vec4& reach) { for (int i = 0; i < 4; i++) { bool low = true, high = true; for (auto& v : p.verts) { low &= v[i] < at[i] - reach[i]; high &= v[i] > at[i] + reach[i]; } if (low || high) return true; } return false; }
    // What is left of a part of the collider around a hole. False: the hole does not touch it. least: smaller bits are left out
    static bool Around(const ConvexPiece& p, const std::vector<HalfSpace>& box, float least, float slack, std::vector<ConvexPiece>& to) {
        for (auto& q : box) { bool out = true; for (auto& v : p.verts) out = out && Side(v, q.n, q.d) >= 0; if (out) return false; } ConvexPiece rest = p; std::vector<ConvexPiece> made;
        // The side that stands out furthest comes first. What is left of it beyond the others by less than slack counts as gone.
        for (size_t left = box.size(); left--;) {
            const HalfSpace* q = nullptr; double far = std::max((double)slack, 1e-5); for (auto& b : box) { double most = -1e30; for (auto& v : rest.verts) most = std::max(most, Side(v, b.n, b.d)); if (most > far) { far = most; q = &b; } } if (!q) break;
            ConvexPiece part, in; float much = 0; if (Trim(rest, { { -q->n, -q->d } }, part)) { ConvexPiece same; if (!(least > 0) || !WrapConvex(part.verts, same, &much) || much >= least) made.push_back(std::move(part)); } if (!Trim(rest, { *q }, in)) break; rest = std::move(in);
        } for (auto& m : made) to.push_back(std::move(m)); return true;
    }
    bool fell = false, first = false; float usual = 1; uint32_t fallen = 0;       // usual: half of Hole Size. fallen: how often something fell. What breaks off depends only on these, so that it is the same for all players
    // Something that comes off, made of its surface.
    bool Piece(const std::vector<Bit>& bits, const Vec4& scale, size_t corners, float fit, Shard& s, bool tree) const {
        const int cutLook = (int)skins.size() - 1;
        Vec4 lo = bits[0].c[0].p, hi = lo; for (auto& b : bits) for (auto& c : b.c) for (int a = 0; a < 4; a++) { lo[a] = std::min(lo[a], c.p[a]); hi[a] = std::max(hi[a], c.p[a]); } s.pivot = (lo + hi) * 0.5f;
        Mesh4D body; std::vector<Vec4> shell = Few(Shell(bits), corners, scale); for (auto& v : shell) v = (v - s.pivot) * fit; ConvexPiece c; if (!WrapConvex(shell, c, nullptr, &body.centroid, &body.moment)) return false; body.hasMass = true; body.pieces.push_back(c); std::vector<Skin> skin(skins.size()); for (int k = 0; k <= cutLook; k++) { std::vector<Bit> own; for (auto& b : bits) if (b.look == k) { own.push_back(b); for (auto& x : own.back().c) x.p -= s.pivot; } Put(skin[k], own); }
        for (auto& e : c.edges) { skin[cutLook].edges.push_back(c.verts[e.first]); skin[cutLook].edges.push_back(c.verts[e.second]); } const Vec4 half = (hi - lo) * 0.5f; body.radius = Length(half); body.halfExtent = half; s.root = body; s.set = std::make_shared<ConvexSet>(MakeConvexSet(body));
        for (int k = 0; k <= cutLook; k++) { if (skin[k].tets.empty()) { s.meshes.push_back(nullptr); continue; } auto m = MeshOf(skin[k], k, {}, tree); m->radius = body.radius; m->halfExtent = half; m->hasMass = true; m->centroid = body.centroid; m->moment = body.moment; s.meshes.push_back(m); } return true;
    }
    // The first look at the inside, when the first hole is made. What the object stands on is asked for where the scene may be read.
    void Measure(const Order& o) {
        std::vector<Prism4> blocks; for (auto& run : solid->places) for (size_t k = 0; k + 1 < run.size(); k++) for (auto& t : solid->tets) { Prism4 c; for (int i = 0; i < 4; i++) { c.p[i] = run[k][t[i]]; c.p[i + 4] = run[k + 1][t[i]]; } blocks.push_back(c); }
        usual = o.radius; support.Build(blocks, solid->cells, o.scale, o.radius * 2); Done d; d.ask = true; std::lock_guard<std::mutex> l(lock); done.push_back(std::move(d)); waiting--; ready.notify_all();
    }
    void Ground(const std::vector<char>& ground, const Order& o) { Done d; if (support.Start(ground)) Drop(o, d); std::lock_guard<std::mutex> l(lock); if (d.fall) done.push_back(std::move(d)); waiting--; ready.notify_all(); }

    // What is not held any more comes off, in a few large parts.
    void Drop(const Order& o, Done& d) {
        std::vector<std::pair<Vec4, Vec4>> boxes; if (!support.ready || !support.Judge(boxes)) return; d.fall = true; const int cutLook = (int)skins.size() - 1;
        for (auto& b : boxes) { Hole h; h.at = (b.first + b.second) * 0.5f; h.reach = (b.second - b.first) * 0.5f; for (int i = 0; i < 4; i++) { h.planes.push_back({ Axis(i), (double)b.second[i] }); h.planes.push_back({ -Axis(i), -(double)b.first[i] }); } std::vector<Bit> gone, rim; Region r; if (Take(h, gone, rim, r)) holes.push_back(std::move(h)); }
        // The surface that goes with it. Each connected part of the surface goes as a whole, unless the cells say that it does not hang together.
        std::vector<Bit> off; {
            std::unordered_map<uint64_t, int> places; std::vector<int> root; auto top = [&](int i) { while (root[i] != i) i = root[i] = root[root[i]]; return i; }; std::vector<std::vector<int>> of(skins.size()); std::vector<std::vector<char>> falls(skins.size());
            for (size_t k = 0; k < skins.size(); k++) { auto& s = skins[k]; for (auto& v : s.verts) { uint64_t key = 1469598103934665603ull; for (int a = 0; a < 4; a++) key = (key ^ (uint64_t)(int64_t)std::lround(v.p[a] * 2e4f)) * 1099511628211ull; auto f = places.emplace(key, (int)root.size()); if (f.second) root.push_back(f.first->second); of[k].push_back(f.first->second); } for (auto& t : s.tets) for (int c = 1; c < 4; c++) root[top(of[k][t[c]])] = top(of[k][t[0]]); }
            std::vector<double> all(root.size()), down(root.size());
            for (size_t k = 0; k < skins.size(); k++) { auto& s = skins[k]; falls[k].resize(s.tets.size()); const size_t step = 4096; Shared((s.tets.size() + step - 1) / step, [&](size_t n) { for (size_t t = n * step; t < std::min(s.tets.size(), (n + 1) * step); t++) { const Tet& v = s.tets[t]; falls[k][t] = StateOf({ { s.verts[v[0]], s.verts[v[1]], s.verts[v[2]], s.verts[v[3]] }, (int)k }) == Support::Falls; } });
                for (size_t t = 0; t < s.tets.size(); t++) { const Tet& v = s.tets[t]; const int r = top(of[k][v[0]]); const double l = Length(Across({ { s.verts[v[0]], s.verts[v[1]], s.verts[v[2]], s.verts[v[3]] }, 0 })); all[r] += l; if (falls[k][t]) down[r] += l; } }
            for (size_t k = 0; k < skins.size(); k++) { auto& s = skins[k]; size_t n = 0; for (size_t t = 0; t < s.tets.size(); t++) { const Tet v = s.tets[t]; const int r = top(of[k][v[0]]); const double part = all[r] > 0 ? down[r] / all[r] : 0; if (part > 0.9 || (part > 0.1 && falls[k][t])) off.push_back({ { s.verts[v[0]], s.verts[v[1]], s.verts[v[2]], s.verts[v[3]] }, (int)k }); else s.tets[n++] = v; }
                if (n != s.tets.size()) { s.tets.resize(n); s.changed = true; } std::vector<Vec4> edges; for (size_t e = 0; e + 1 < s.edges.size(); e += 2) if (support.At((s.edges[e] + s.edges[e + 1]) * 0.5f) != Support::Falls) { edges.push_back(s.edges[e]); edges.push_back(s.edges[e + 1]); } s.edges = std::move(edges); }
        }
        // Where it breaks: around places that are far from each other.
        std::vector<const Support::Cell*> in; double weight = 0; Vec4 lo(1e9f, 1e9f, 1e9f, 1e9f), hi = lo * -1, middle; for (auto& c : support.cells) if (c.state == Support::Falls && c.now > 0) { in.push_back(&c); weight += c.now; middle += c.middle * (float)c.now; for (int i = 0; i < 4; i++) { lo[i] = std::min(lo[i], c.middle[i]); hi[i] = std::max(hi[i], c.middle[i]); } }
        if (!in.empty()) d.at = middle / (float)weight; const float size = usual * 2; const uint32_t seed = ++fallen; const float worldWeight = (float)weight * std::pow(support.unit, 4.0f);
        if (!o.quiet && !in.empty() && worldWeight > 0.01f * std::pow(size, 4.0f)) {
            const Vec4 wide = (hi - lo) * support.scale + Vec4(1, 1, 1, 1) * support.unit; const int count = std::clamp((int)std::lround(wide.x * wide.y * wide.z / std::pow(std::min(3 * size, std::max({ wide.x, wide.y, wide.z }) * 0.55f), 3.0f) + 0.5f), 1, kMostParts); std::mt19937 random(seed + 11); std::vector<Vec4> seeds{ in[random() % in.size()]->middle * support.scale };
            while ((int)seeds.size() < count) { float best = -1; Vec4 p; for (auto* c : in) { const Vec4 q = c->middle * support.scale; float l = 1e9f; for (auto& s : seeds) l = std::min(l, Length(q - s)); l *= 0.7f + 0.3f * (random() >> 8) / 16777216.0f; if (l > best) { best = l; p = q; } } seeds.push_back(p); }
            for (int turn = 0; turn < 3; turn++) { std::vector<Vec4> sum(count); std::vector<double> m(count); for (auto* c : in) { const Vec4 q = c->middle * support.scale; int best = 0; for (int i = 1; i < count; i++) if (Length(q - seeds[i]) < Length(q - seeds[best])) best = i; sum[best] += q * (float)c->now; m[best] += c->now; } for (int i = 0; i < count; i++) if (m[i] > 0) seeds[i] = sum[i] / (float)m[i]; }
            Region r; if (count > 1) { auto inside = [&](const Vec4* p, int n) { Vec4 m; for (int i = 0; i < n; i++) { if (support.At(p[i]) == Support::Falls) return true; m += p[i] * (1.0f / n); } return support.At(m) == Support::Falls; }; for (auto& run : solid->places) for (size_t k = 0; k + 1 < run.size(); k++) for (auto& t : solid->tets) { Prism4 c; for (int i = 0; i < 4; i++) { c.p[i] = run[k][t[i]]; c.p[i + 4] = run[k + 1][t[i]]; } if (inside(c.p, 8)) r.blocks.push_back(c); } for (auto& c : solid->cells) r.cells.push_back(c); for (auto& h : holes) r.old.push_back(&h); }
            auto was = std::make_shared<Before>(); { Support& b = was->support; b.cells = support.cells; b.grid = support.grid; b.low = support.low; b.step = support.step; b.scale = support.scale; b.unit = support.unit; for (int i = 0; i < 4; i++) b.n[i] = support.n[i]; for (auto& c : b.cells) c.state = c.state == Support::Falls ? Support::Stands : c.state == Support::Crushed ? Support::Crushed : Support::Gone; was->holes = holes; }
            std::vector<Shard> parts(count); Shared(count, [&](size_t i) {
                std::vector<HalfSpace> apart; for (int k = 0; k < count; k++) if (k != (int)i) { const Vec4 n = seeds[k] - seeds[i], m = (seeds[k] + seeds[i]) * 0.5f; const double x = Dot(n, m); const Vec4 q = n * support.scale; const float l = Length(q); if (l > 1e-6f) apart.push_back({ q / l, x / l }); }
                std::vector<Bit> bits, lids; for (auto& b : off) { Solid3 x = Whole(b); if (Within(x, apart)) Divide(x, b.look, bits); } Lids(r, apart, 0, lids, true); for (auto& b : lids) if (support.At((b.c[0].p + b.c[1].p + b.c[2].p + b.c[3].p) * 0.25f) == Support::Falls) bits.push_back(b);
                bits.erase(std::remove_if(bits.begin(), bits.end(), [](const Bit& b) { return Length(Across(b)) < 1e-10f; }), bits.end()); if (bits.size() < 5) return; Shard s; for (auto* c : in) { const Vec4 q = c->middle * support.scale; bool mine = true; for (int k = 0; k < count && mine; k++) mine = k == (int)i || Length(q - seeds[i]) <= Length(q - seeds[k]); if (mine) s.volume += (float)c->now * std::pow(support.unit, 4.0f); }
                if (!Piece(bits, support.scale, 16, 0.95f, s, true)) return;
                auto w = std::make_shared<Work>(); w->solid = solid; w->offset = s.pivot; w->bounds = std::move(apart); w->before = was; w->from = s.meshes; w->names = names; w->root = s.root; for (auto& p : s.root.pieces) w->hulls.push_back(Moved(p, s.pivot)); w->root.pieces.clear(); w->sizes.assign(names.size(), { s.root.radius, s.root.halfExtent }); w->part = seed * 16 + (uint32_t)i; s.work = w; parts[i] = std::move(s); });
            for (auto& s : parts) if (s.set) d.shards.push_back(std::move(s));
        }
        // The colliders keep only what stands. They are larger than the model, so they are drawn around its inside again.
        std::vector<std::vector<ConvexPiece>> rest(hulls.size()); std::vector<char> changed(hulls.size());
        Shared(hulls.size(), [&](size_t n) {
            auto& p = hulls[n]; if (p.planes.empty()) return; Vec4 a = p.verts[0], b = a; for (auto& v : p.verts) for (int i = 0; i < 4; i++) { a[i] = std::min(a[i], v[i]); b[i] = std::max(b[i], v[i]); } std::vector<Vec4> stay, go;
            for (auto& g : support.grains) { bool inside = true; for (int i = 0; i < 4 && inside; i++) inside = g.p[i] >= a[i] && g.p[i] <= b[i]; for (size_t i = 0; i < p.planes.size() && inside; i++) inside = Dot(p.planes[i].first, g.p) <= p.planes[i].second; if (inside) (support.cells[g.cell].state == Support::Stands ? stay : go).push_back(g.p); }
            if (go.empty() && !stay.empty()) return; if (go.empty() && support.At((a + b) * 0.5f) == Support::Stands) return; changed[n] = true; if (stay.empty()) return;      // nothing of the model is left in it
            const std::function<void(std::vector<Vec4>, int)> wrap = [&](std::vector<Vec4> in2, int depth) {
                if (in2.size() < 6) return; ConvexPiece c; if (!WrapConvex(Few(in2, 20, support.scale), c)) return; size_t wrong = 0; for (auto& q : go) { bool inside = true; for (size_t i = 0; i < c.planes.size() && inside; i++) inside = Dot(c.planes[i].first, q) <= c.planes[i].second; wrong += inside; }
                if (wrong * 30 < in2.size() || depth == 4) { if (wrong * 2 < in2.size()) rest[n].push_back(std::move(c)); return; } Vec4 l = in2[0], h = l; for (auto& q : in2) for (int i = 0; i < 4; i++) { l[i] = std::min(l[i], q[i]); h[i] = std::max(h[i], q[i]); } int ax = 0; for (int i = 1; i < 4; i++) if ((h[i] - l[i]) * support.scale[i] > (h[ax] - l[ax]) * support.scale[ax]) ax = i;
                std::vector<Vec4> x, y; for (auto& q : in2) (q[ax] < (l[ax] + h[ax]) / 2 ? x : y).push_back(q); wrap(std::move(x), depth + 1); wrap(std::move(y), depth + 1); }; wrap(std::move(stay), 0); });
        std::vector<ConvexPiece> hull; for (size_t n = 0; n < hulls.size(); n++) if (changed[n]) for (auto& x : rest[n]) hull.push_back(std::move(x)); else hull.push_back(std::move(hulls[n])); hulls = std::move(hull); d.set = hulls.empty() ? std::make_shared<ConvexSet>() : SetOf();
        for (int k = 0; k <= cutLook; k++) { auto& s = skins[k]; if (s.changed) { Tidy(s); d.meshes.push_back(MeshOf(s, k, offset)); s.changed = false; } else d.meshes.push_back(nullptr); } support.Settle(); fell = true; d.hit = true;
    }
    void Make(Order o, Done& d) {
        o.at += offset; d.at = o.at;
        Vec4 at = o.at; const float per = Length(o.way * o.scale); const Vec4 way = per > 0 ? o.way / per : Vec4();       // one step: one unit in the world
        if (per > 0) { float l; if (!Meets(skins, o.at, way, -o.radius, l)) return; at = o.at + way * (l + o.radius * 0.3f); d.at = o.at + way * l; }
        Hole h; Mat4 turn; h.at = at; h.planes = Rough(o, at, turn); for (int i = 0; i < 4; i++) h.reach[i] = o.radius * 1.45f / std::max(std::fabs(o.scale[i]), 1e-4f); h.reach.w *= o.long4;
        auto away = [&](const Vec4* p, int n, int step = 1) { for (int i = 0; i < 4; i++) { bool low = true, high = true; for (int k = 0; k < n; k++) { const float x = p[k * step][i] - h.at[i]; low &= x < -h.reach[i]; high &= x > h.reach[i]; } if (low || high) return true; } return false; };
        auto beyond = [&](const Vec4* p, int n) { for (auto& q : h.planes) { bool out = true; for (int k = 0; k < n && out; k++) out = Side(p[k], q.n, q.d) >= 0; if (out) return true; } return false; };

        const int cutLook = (int)skins.size() - 1; std::vector<Bit> gone, rim; Region near4; if (!Take(h, gone, rim, near4)) return; d.hit = true; bool moved = false; if (!first) { first = true; for (auto& s : skins) s.changed = true; }
        if (Refit()) moved = true;       // from now on shots meet the surface itself, so all of it has to have a tree

        // Collisions: each convex part that the hole touches is divided around it. A simpler hole with eight sides does for that.
        std::vector<HalfSpace> box; for (int i = 0; i < 8; i++) { Vec4 n = turn * (Axis(i / 2) * (i % 2 ? 1.0f : -1.0f)) * o.scale; n.w /= o.long4; const float l = Length(n); box.push_back({ n / l, Dot(n / l, at) + o.radius * 0.95 / l }); }
        const bool fine = fitted && !solid->close.empty(); const float slack = 0.04f * std::min({ h.reach.x, h.reach.y, h.reach.z }); if (!part) cuts.push_back({ h.planes, h.at, h.reach, slack }); if (fine) box = h.planes; std::vector<std::vector<ConvexPiece>> parts(hulls.size()); std::vector<char> changed(hulls.size()); std::vector<Shard> shards(o.shards);
        auto divide = [&](size_t n) {
            if (part) {       // It moves, so it keeps one simple hull, around what is left. Shots meet its surface anyway
                std::vector<Bit> bits; for (auto& s : skins) for (auto& t : s.tets) bits.push_back({ { s.verts[t[0]], s.verts[t[1]], s.verts[t[2]], s.verts[t[3]] }, 0 }); changed[n] = true; if (bits.size() < 5) return;
                std::vector<Vec4> shell = Few(Shell(bits), 16, o.scale); Vec4 mid; for (auto& v : shell) mid += v / (float)shell.size(); for (auto& v : shell) v = mid + (v - mid) * 0.95f; ConvexPiece c; if (WrapConvex(shell, c)) parts[n].push_back(std::move(c)); return; }
            const float least = 0.002f * std::pow(o.radius * 2, 3.0f) * std::min(o.radius * 2 * o.long4, 2 * root.halfExtent.w * std::fabs(o.scale.w)) / std::max(std::fabs(o.scale.x * o.scale.y * o.scale.z * o.scale.w), 1e-9f);      // smaller bits of the collider are left out: there can be hundreds
            const ConvexPiece& p = hulls[n]; if (p.round > 0 || away(p.verts.data(), (int)p.verts.size()) || beyond(p.verts.data(), (int)p.verts.size())) return; if (!Around(p, box, fine ? least * 0.05f : least, fine ? slack : 0, parts[n])) return; changed[n] = true;
        };
        // What was there flies out, in a few pieces.
        std::mt19937 random(o.seed + 5); auto any = [&] { return (random() >> 8) / 16777216.0f * 2 - 1; }; std::vector<Vec4> seeds; for (int i = 0; i < o.shards; i++) { Vec4 v; for (int k = 0; k < 4; k++) v[k] = any() * (k == 3 ? 0.6f : 1.0f); seeds.push_back(at * o.scale + v * (o.radius * 0.7f)); }
        auto shatter = [&](size_t i) {
            std::vector<HalfSpace> planes = h.planes, apart; for (int k = 0; k < o.shards; k++) if (k != (int)i) { const Vec4 n = (seeds[k] - seeds[i]), m = (seeds[k] + seeds[i]) * 0.5f; const double x = Dot(n, m); const Vec4 q = n * o.scale; const float l = Length(q); if (l > 1e-6f) apart.push_back({ q / l, x / l }); } planes.insert(planes.end(), apart.begin(), apart.end());
            std::vector<Bit> bits; for (auto* from : { &gone, &rim }) for (auto& b : *from) { Solid3 x = Whole(b); if (Within(x, apart)) Divide(x, b.look, bits); } Lids(near4, planes, h.planes.size(), bits, true); bits.erase(std::remove_if(bits.begin(), bits.end(), [](const Bit& b) { return Length(Across(b)) < 1e-10f; }), bits.end()); if (bits.size() < 5) return;
            Shard s; s.volume = (float)std::fabs(Volume(bits)) * std::fabs(o.scale.x * o.scale.y * o.scale.z * o.scale.w); if (s.volume < 0.02f * std::pow(o.radius, 4.0f)) return;
            if (Piece(bits, o.scale, 12, 0.9f, s, false)) shards[i] = std::move(s);
        };
        // All of it is shown at once. If the hole were there first, a piece of the object would be missing until the debris comes.
        d.meshes.resize(skins.size()); auto show = [&](size_t k) { auto& s = skins[k]; if (s.changed) { Tidy(s); d.meshes[k] = MeshOf(s, k, offset); s.changed = false; } };
        Shared(shards.size() + skins.size() + hulls.size(), [&](size_t n) { if (n < shards.size()) shatter(n); else if ((n -= shards.size()) < skins.size()) show(n); else if (!part) divide(n - skins.size()); }); if (part) for (size_t n = 0; n < hulls.size(); n++) divide(n);
        for (auto& s : shards) if (s.set) d.shards.push_back(std::move(s)); std::vector<ConvexPiece> hull; for (size_t n = 0; n < hulls.size(); n++) if (changed[n]) { moved = true; for (auto& x : parts[n]) hull.push_back(std::move(x)); } else hull.push_back(std::move(hulls[n]));
        hulls = std::move(hull); if (moved) d.set = SetOf();
        d.way = o.way; d.later = true; support.Remove(h.at, h.reach, h.planes); holes.push_back(std::move(h));
    }
    static void Put(Skin& s, const std::vector<Bit>& bits) {          // corners at the same place that look the same become one
        struct Mix { size_t operator()(const std::array<int, 12>& a) const { uint64_t h = 1469598103934665603ull; for (int i : a) { h = (h ^ (uint32_t)i) * 1099511628211ull; h ^= h >> 29; } return (size_t)h; } }; std::unordered_map<std::array<int, 12>, uint32_t, Mix> known; known.reserve(bits.size() * 2); for (auto& b : bits) { Tet t; for (int k = 0; k < 4; k++) { const Vertex4& c = b.c[k]; const Vec4 n = Dot(c.n, c.n) > 1e-12f ? Normalize(c.n) : Axis(1); std::array<int, 12> key{}; for (int a = 0; a < 4; a++) { key[a] = (int)std::lround(c.p[a] * 1e5f); key[4 + a] = (int)std::lround(n[a] * 200); key[8 + a] = (int)std::lround(std::clamp(c.t[a], -1e4f, 1e4f) * 1e4f); } auto f = known.emplace(key, (uint32_t)s.verts.size()); if (f.second) s.verts.push_back({ c.p, n, c.t }); t[k] = f.first->second; } s.tets.push_back(t); }
    }
    static void Tidy(Skin& s) { std::vector<uint32_t> to(s.verts.size(), ~0u); uint32_t n = 0; for (auto& t : s.tets) for (uint32_t i : t) to[i] = 0; for (size_t i = 0; i < to.size(); i++) if (!to[i]) { s.verts[n] = s.verts[i]; to[i] = n++; } s.verts.resize(n); for (auto& t : s.tets) for (uint32_t& i : t) i = to[i]; }
};

Carvable::Carvable() = default; Carvable::~Carvable() = default;
void Carvable::Reflect(Visitor& v) {
    v.Float("Hole Size", size, 0.02f, 0.05f, 100); v.Float("W Depth", depthW, 0.05f, 0, 1000); v.Float("Break Speed", breakSpeed, 0.1f, 0, 1000); v.Int("Debris", debris, 0, 12); v.Float("Force", force, 0.1f, 0, 1000); v.Float("Debris Seconds", debrisSeconds, 0.1f, 0, 3600); v.Bool("Can Fall", falls); v.Float("Needs To Stand", needs, 0.005f, 0, 1); v.Float("Fallen Seconds", fallenSeconds, 0.1f, 0, 3600); v.Color("Inside", inside); v.Int("Most Holes", most, 1, 1000);
}
std::string Carvable::Problem(const GameObject& o) {
    auto* r = o.Get<MeshRenderer>(); if (!r) return "It needs a MeshRenderer with a 3D model or a convex shape."; if (r->carved) return ""; const Model* m = Models::Find(r->mesh);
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
    if (s.net && s.net->state == NetSession::Running) if (const uint64_t id = part ? whole : s.net->NetIdOf(*owner)) { Json a = Json::MakeArray(); a.arr.push_back(Json(std::to_string(id))); for (const Vec4& v : { p, d }) for (int i = 0; i < 4; i++) a.arr.push_back(Json((double)v[i])); a.arr.push_back(Json((double)w)); a.arr.push_back(Json((double)seed)); if (part) a.arr.push_back(Json((double)part)); Net::Send(s, kMessage, a); return; }
    Add(s, p, d, w, seed, false);
}
void Carvable::Receive(Scene& s, const Json& a, bool quiet) {
    if (!s.net || a.arr.size() < 11 || (part ? a.arr.size() != 12 || (uint32_t)a.arr[11].num != part || a.arr[0].StringOr("") != std::to_string(whole) : a.arr.size() != 11 || a.arr[0].StringOr("") != std::to_string(s.net->NetIdOf(*owner)))) return; Vec4 v[2]; for (int i = 0; i < 8; i++) { const float x = (float)a.arr[i + 1].FloatOr(0); if (!std::isfinite(x)) return; v[i / 4][i % 4] = x; }
    const uint32_t seed = (uint32_t)a.arr[10].num; if (known.count(seed) || holes >= most) return; Add(s, v[0], v[1], (float)a.arr[9].FloatOr(1), seed, quiet);
    if (s.net->IsHost() && !part) { const std::string list = "4d/carved/" + a.arr[0].str; Json all = Net::Get(s, list); if (all.type != Json::Array) all = Json::MakeArray(); all.arr.push_back(a); Net::Set(s, list, all); }        // for those who join later
}
void Carvable::Add(Scene& s, const Vec4& at, const Vec4& direction, float width, uint32_t seed, bool quiet) {
    if (holes >= most || !(width > 0) || !Prepare() || !known.insert(seed).second) return; holes++; auto w = work; Order o{ at, direction, owner->WorldScale(), std::min(width, 1000.0f) / 2, seed, quiet ? 0 : std::clamp(debris, 0, 12) };
    auto* body = owner->Get<Rigidbody>(); const bool stands = falls && Length(s.env.gravity) > 1e-3f && !(body && body->enabled && !body->IsHeld()); o.quiet = quiet; o.long4 = std::max((depthW > 0 ? depthW : 16 * w->root.halfExtent.w * std::fabs(o.scale.w)) / std::max(o.radius * 2, 1e-4f), 1.0f);
    if (stands && !asked) { asked = true; const Vec4 up = Transpose(owner->WorldRotation()) * -s.env.gravity; int a = 0; for (int i = 1; i < 4; i++) if (std::fabs(up[i]) > std::fabs(up[a])) a = i; w->support.foot = a; w->support.footLow = up[a] > 0; w->support.needs = needs; w->waiting++; Order m = o; m.radius = std::min(size, 1000.0f) / 2; TheCrew().Add([w, m] { w->Measure(m); }); } w->waiting++; TheCrew().Add([w, o] { w->Do(o); });
}
void Carvable::Update(Scene& s, float) { if (!caughtUp) CatchUp(s); if (work) { if (!holes && !part) Settle(); if (holes && !work->asked && work->solid->fitted) Fitted(); Show(s); FindGround(s, false); } }
// Before the first hole already, it collides where it is seen. Not when it moves: then a few large hulls do.
void Carvable::Settle() {
    if (work->early || !work->solid->fitted) return; work->early = true; if (!work->solid->set) return; auto* r = owner->Get<MeshRenderer>(); auto* c = owner->Get<Collider>(); auto* b = owner->Get<Rigidbody>();
    if (r && !r->carvedSet && c && c->shape == Collider::Convex && !(b && b->enabled && !b->IsHeld())) r->carvedSet = work->solid->set;
}
// The better colliders are ready, for holes that were made before.
void Carvable::Fitted() { work->asked = true; work->waiting++; TheCrew().Add([w = work] { w->Fitted(); }); }
void Carvable::Finish(Scene& s) { if (!work) return; { std::unique_lock<std::mutex> l(work->lock); work->ready.wait(l, [&] { return work->waiting <= 0; }); } while (!work->solid->fitted) std::this_thread::sleep_for(std::chrono::milliseconds(2)); if (!holes && !part) Settle(); if (holes && !work->asked) Fitted(); for (int i = 0; i < 4; i++) { { std::unique_lock<std::mutex> l(work->lock); work->ready.wait(l, [&] { return work->waiting <= 0; }); } Show(s); FindGround(s, true); if (work->waiting <= 0) break; } }
// Which parts of it touch something that does not move: 2, if that is below, else 1. There can be very many, so a picture gets only a little of the work.
void Carvable::FindGround(Scene& s, bool all) {
    const auto& u = work->support; if (!asking) return; QueryFilter f; f.ignore = { owner }; f.as = owner->Get<Collider>(); CollisionSpace space(s, f); const Affine4 w = owner->World(); Vec4 lo = u.low, hi; for (int i = 0; i < 4; i++) hi[i] = lo[i] + u.step[i] * u.n[i]; space.Around(w.Point((lo + hi) * 0.5f), Length((hi - lo) * u.scale) / 2);
    const Vec4 up = Normalize(-s.env.gravity); const auto begun = std::chrono::steady_clock::now(); while (ground.size() < u.cells.size()) { if (!all && ground.size() % 64 == 0 && std::chrono::steady_clock::now() - begun > std::chrono::microseconds(700)) return; const auto& c = u.cells[ground.size()]; const Vec4 at = w.Point(c.middle); RayHit below; const float near2 = u.unit * 0.75f;
        ground.push_back(!c.edge || space.Clear(at, near2) ? 0 : space.Below(at + up * near2, -up, near2 * 2, below) && below.distance > 1e-4f && Dot(below.normal, up) > 0.3f ? 2 : 1); }
    asking = false; const Order o{ {}, {}, owner->WorldScale(), size / 2, 1, 0 }; auto x = work; x->waiting++; TheCrew().Add([x, o, on = std::move(ground)] { x->Ground(on, o); }); ground = {};
}
void Carvable::OnCollision(Scene& s, GameObject& other) {
    if (breakSpeed <= 0 || s.impact.speed < breakSpeed || !Net::IsMine(s, other)) return; auto* b = other.Get<Rigidbody>(); auto* mine = owner->Get<Rigidbody>(); if ((b && b->canRest) || (!b && mine && mine->canRest)) return;       // rubble does no further harm, and does not break where it lands
    for (auto* o : { &other, owner }) if (auto* c = o->Get<Collider>(); c && c->isTrigger) return; Carve(s, s.impact.point, s.impact.direction);
}
void Carvable::Show(Scene& s) {
    std::vector<Done> all; { std::lock_guard<std::mutex> l(work->lock); all.swap(work->done); }
    for (auto& d : all) {
        if (d.ask) { asking = true; continue; } if (d.fits) { if (auto* r = owner->Get<MeshRenderer>()) { r->carvedSet = d.set; s.ForEach([&](GameObject& o) { if (auto* b = o.Get<Rigidbody>(); b && b->canRest && Length(o.WorldPosition() - owner->WorldPosition()) < work->root.radius * 2 * Length(owner->WorldScale())) b->still = 0; }); } continue; } if (!d.hit) { holes--; continue; } auto* first = owner->Get<MeshRenderer>(); if (!first) return; std::vector<MeshRenderer*> looks; for (uint64_t id : work->shown) { auto* o = s.Find(id); looks.push_back(o ? o->Get<MeshRenderer>() : nullptr); }
        auto broken = [&](MeshRenderer& r) { r.mesh.clear(); r.color = inside; r.roughness = 0.9f; r.castShadow = first->castShadow; r.outline = false; r.stencil = first->stencil; r.stencilValue = first->stencilValue; r.renderOrder = first->renderOrder; };
        d.meshes.resize(work->shown.size() + 1); if (d.meshes.back() && !s.Find(work->cut)) { auto* o = s.Create("Inside", owner); broken(*o->Add<MeshRenderer>()); work->cut = o->id; looks = {}; for (uint64_t id : work->shown) { auto* x = s.Find(id); looks.push_back(x ? x->Get<MeshRenderer>() : nullptr); } } auto* cut = s.Find(work->cut); looks.push_back(cut ? cut->Get<MeshRenderer>() : nullptr);
        for (size_t i = 0; i < looks.size(); i++) if (looks[i] && d.meshes[i]) looks[i]->carved = d.meshes[i]; if (d.set) first->carvedSet = d.set;
        const Affine4 world = owner->World(); const Mat4 turn = owner->WorldRotation(); const Vec4 scale = owner->WorldScale(), place = world.Point(d.at - work->offset), way = Dot(d.way, d.way) > 0 ? Normalize(world.m * d.way) : Vec4(); auto* shell = owner->Get<Collider>(); auto* body = owner->Get<Rigidbody>(); int n = 0;
        if (d.set) s.ForEach([&](GameObject& o) { if (auto* b = o.Get<Rigidbody>(); b && b->canRest && Length(o.WorldPosition() - place) < size * 3 + Length(o.WorldScale())) b->still = 0; });       // what lay on it may fall now
        const std::string name = owner->name + (d.fall ? " Part" : " Debris"); const float stay = d.fall ? fallenSeconds : debrisSeconds;
        for (auto& x : d.shards) {
            n++; auto inner = std::static_pointer_cast<Work>(x.work); std::vector<uint64_t> ids; GameObject* top = nullptr; for (size_t i = 0; i < x.meshes.size(); i++) { ids.push_back(0); if (!x.meshes[i]) continue;
                auto* g = s.Create(name, top); auto* r = g->Add<MeshRenderer>(); if (i + 1 == x.meshes.size() || !looks[i]) broken(*r); else { static_cast<Drawable&>(*r) = static_cast<const Drawable&>(*looks[i]); r->mesh.clear(); r->castShadow = looks[i]->castShadow; r->outline = false; if (x.meshes[i]->verts[0].t.w == 0 && (!r->Look().texture.empty() || !r->Look().normalMap.empty())) { r->MakeUnique(); for (int k = 0; k < 4; k++) r->textureOffset[k] -= (x.pivot[k] - work->offset[k]) * (r->mapping == Surface::FitObject ? 1 : scale[k]) * r->textureSize; } }
                r->carved = x.meshes[i]; ids.back() = g->id; if (!top) { top = g; r->carvedSet = x.set; } }
            if (!top) continue; top->SetWorldScale(scale); top->SetWorldRotation(turn); top->SetWorldPosition(world.Point(x.pivot - work->offset)); auto* c = top->Add<Collider>(); c->shape = Collider::Convex; if (shell) { c->friction = shell->friction; c->bounciness = shell->bounciness; c->layer = shell->layer; c->passes = shell->passes; }
            if (inner) {       // what fell can be shot at too
                auto* more = top->Add<Carvable>(); more->size = size; more->depthW = depthW; more->breakSpeed = breakSpeed; more->debris = debris; more->force = force; more->debrisSeconds = debrisSeconds; more->inside = inside; more->most = most; more->falls = false; more->part = inner->part; more->whole = s.net ? s.net->NetIdOf(*owner) : 0;
                inner->cut = ids.back(); ids.pop_back(); inner->shown = ids; more->work = inner; more->started = true; more->Start(s); }
            auto* b = top->Add<Rigidbody>(); b->mass = std::clamp(10 * std::pow(x.volume, 0.75f), 0.05f, d.fall ? 2000.0f : 100.0f); b->canRest = true; const Vec4 out = top->WorldPosition() - place; const Vec4 aside = out - way * Dot(out, way); const float far = Length(aside), luck = 0.8f + 0.4f * std::fabs(std::sin(n * 7.7f));
            Vec4 v = way * (-force * luck) + (far > 1e-4f ? aside / far : Axis(1)) * (force * luck * (Dot(way, way) > 0 ? 0.3f : 1.0f)); if (d.fall) { v = {}; b->leaves = owner->id; b->leaving = 1.5f; } else if (force > 0.5f) { b->leaves = owner->id; b->leaving = std::min(1.2f * size / force, 0.8f); }      // back to where the hit came from, and out of the hole if (body) v += body->velocity; b->startVelocity = b->velocity = v;
            for (int i = 0; i < 3; i++) b->startSpin.a[i == 0 ? XY : i == 1 ? XZ : YZ] = (d.fall ? 12 : force * 30) * std::sin(n * 12.9898f + i * 78.233f); if (stay > 0) s.After(stay * (0.8f + 0.4f * std::fabs(std::sin(n * 4.1f))), nullptr, [&s, id = top->id] { if (auto* o = s.Find(id)) s.Destroy(*o); });
        }
        if (!d.later && !d.fall) continue; Json a = Json::MakeArray(), v = Json::MakeObject(), p = Json::MakeArray(); for (int i = 0; i < 4; i++) p.arr.push_back(Json(place[i])); v.Set("v", p); a.arr.push_back(v); s.Fire(*owner, d.fall ? "collapse" : "carve", a);
    }
}
