#include "Physics4D.h"
#include "Layers.h"
#include "Convex4D.h"
#include "Cutting.h"
#include "Destruction.h"
#include "Mesh4D.h"
#include "Log.h"
#include "Script.h"
#include <chrono>
#include "Terrain.h"
#include <deque>
#include <functional>
#include <mutex>

namespace {
constexpr float kStep = 1.0f / 120.0f;

struct Body {
    GameObject* go; Collider* col; Rigidbody* rb;
    bool hollow = false;                       // a Rigidbody whose Collider is missing or off: it moves and falls, but touches nothing
    int shape = Collider::Hyperbox;            // Convex falls back to Hypersphere when the mesh is not convex
    Vec4 pos; Mat4 rot; Vec4 half; float radius = 0, bound = 0;   // pos is the center of mass
    const TerrainShape* ground = nullptr;       // of a terrain made by hand
    ConvexInstance convex; const ConvexSet* set = nullptr; Vec4 com;           // com: center of mass relative to the object, in its axes
    float invMass = 0; Bivec invInertia;       // per plane, in the body frame
    Vec4 vel; Bivec ang; Vec4 push, moved; Bivec turned;   // moved, turned: the part of the speed that comes from a script, which has already changed the position
    float wholeFrom = 0, wholeTo = 0;          // see GameObject::whole
    float inner = 0; Vec4 core;                // a ball of this radius around core is inside the shape
    uint64_t layer = 1, passes = 0;            // one bit for each collision layer
    float slowW = 0, fastW = 0;                // for Rigidbody::keepsW: contacts leave its speed along W between these two
    bool Dynamic() const { return invMass > 0; }
    void Kick(const Vec4& d, float j, bool still) {                 // still: not along W
        Vec4 v = d * (j * invMass); if (still) v.w = 0; vel += v; if (rb->keepsW) vel.w = std::clamp(vel.w, slowW, fastW);
    }

    Bivec ApplyInvInertia(const Bivec& l) const {
        if (shape == Collider::Hypersphere) return l * invInertia.b[0];
        Bivec b = FromMatrix(Transpose(rot) * ToMatrix(l) * rot);
        for (int i = 0; i < 6; i++) b.b[i] *= invInertia.b[i];
        return FromMatrix(rot * ToMatrix(b) * Transpose(rot));
    }
    Vec4 VelocityAt(const Vec4& r) const { return vel + PointVelocity(ang, r); }
};

bool Endless(const Body& b) { return b.shape == Collider::Terrain || b.shape == Collider::Plane; }       // the ground: it only looks at points of the others, and never moves by itself
Vec4 UpOf(const Body& ground) { return ground.shape == Collider::Plane ? ground.rot.Col(1) : Axis(1); }

// Two things that let each other through.
bool Ignore(const Body& a, const Body& b) { for (auto [x, y] : { std::pair(&a, &b), std::pair(&b, &a) }) if (x->rb && x->rb->leaving > 0 && y->go && x->rb->leaves == y->go->id) return true; return ((a.passes & b.layer) | (b.passes & a.layer)) != 0; }

struct Contact { Vec4 p; float depth; };
struct Manifold { Vec4 n; std::vector<Contact> c; };   // n points from a to b

}
// What is known about pairs of convex shapes from the steps before. Most of them hardly move relative to each other from one step to the next: those that were
// apart by more than they have moved since are still apart, and rubble that lies nearly still touches where it did.
struct ContactMemory {
    struct Key { uint64_t a, b; int partA, partB; bool operator==(const Key& o) const { return a == o.a && b == o.b && partA == o.partA && partB == o.partB; } };
    struct Hash { size_t operator()(const Key& k) const { return (size_t)((k.a * 0x9E3779B97F4A7C15ull ^ k.b) * 0xC2B2AE3D27D4EB4Full + (uint64_t)k.partA * 0x165667B19E3779F9ull + (uint64_t)k.partB); } };
    struct Pair { int step = -1; bool touching = false; float gap = 0; const ConvexShape *sa = nullptr, *sb = nullptr; Vec4 scaleA, scaleB, at, axis; Mat4 turn; std::vector<Contact> c; };      // all in the axes of a: where b was, and the axis or normal
    std::unordered_map<Key, Pair, Hash> pairs; int step = 0; std::mutex lock; bool heavy = false; std::set<std::pair<uint64_t, uint64_t>> met;       // heavy: the last step had much to do; met: pairs that have been looked at closely before
    Pair& For(const Key& k) { std::lock_guard<std::mutex> hold(lock); return pairs[k]; }
    bool Knows(const Key& k, const ConvexShape* a, const ConvexShape* b) { std::lock_guard<std::mutex> hold(lock); auto f = pairs.find(k); return f != pairs.end() && f->second.step >= 0 && f->second.sa == a && f->second.sb == b; }
    void Next() { if (met.size() > 100000) met.clear(); if (++step % 120 == 0) for (auto i = pairs.begin(); i != pairs.end();) i = step - i->second.step > 60 ? pairs.erase(i) : std::next(i); }
};

namespace {
struct Row { Vec4 d; Bivec ja, jb, ia, ib; float invK = 0, impulse = 0, target = 0; bool stillA = false, stillB = false; };       // still: this body gives way in the other directions only
struct Constraint { Body* a; Body* b; Row normal, tangent[3]; float friction; };

bool SphereSphere(const Body& a, const Body& b, Manifold& m) {
    Vec4 d = b.pos - a.pos; float l = Length(d), pen = a.radius + b.radius - l;
    if (pen <= 0) return false;
    m.n = l > 1e-6f ? d / l : Axis(1);
    m.c = { { a.pos + m.n * (a.radius - pen / 2), pen } };
    return true;
}

bool BoxSphere(const Body& box, const Body& s, Manifold& m) {
    Vec4 l = Transpose(box.rot) * (s.pos - box.pos), q;
    for (int i = 0; i < 4; i++) q[i] = std::clamp(l[i], -box.half[i], box.half[i]);
    Vec4 d = l - q; float dist = Length(d);
    if (dist > s.radius) return false;
    if (dist > 1e-6f) { m.n = box.rot * (d / dist); m.c = { { box.pos + box.rot * q, s.radius - dist } }; return true; }
    int best = 0; float gap = 1e30f;           // center inside the box: leave through the nearest cell
    for (int i = 0; i < 4; i++) { float g = box.half[i] - std::fabs(l[i]); if (g < gap) { gap = g; best = i; } }
    m.n = box.rot * (Axis(best) * (l[best] < 0 ? -1.0f : 1.0f));
    m.c = { { s.pos, gap + s.radius } };
    return true;
}

// Keeps a well-spread subset of at most 12 contacts: farthest point selection.
void Reduce(Manifold& m) {
    if (m.c.size() <= 12) return;
    std::vector<Contact> keep;
    size_t first = 0;
    for (size_t i = 1; i < m.c.size(); i++) if (m.c[i].depth > m.c[first].depth) first = i;
    keep.push_back(m.c[first]);
    while (keep.size() < 12) {
        size_t far = 0; float fd = -1;
        for (size_t i = 0; i < m.c.size(); i++) {
            float nd = 1e30f;
            for (auto& k : keep) nd = std::min(nd, Dot(m.c[i].p - k.p, m.c[i].p - k.p));
            if (nd > fd) { fd = nd; far = i; }
        }
        keep.push_back(m.c[far]);
    }
    m.c = keep;
}

float Extent(const Body& b, const Vec4& n) { float e = 0; for (int i = 0; i < 4; i++) e += b.half[i] * std::fabs(Dot(b.rot.Col(i), n)); return e; }

// Adds the parts of `from`'s 32 edges that lie inside `in`.
void ClipEdges(const Body& from, const Body& in, std::vector<Vec4>& out) {
    Mat4 inv = Transpose(in.rot);
    for (int axis = 0; axis < 4; axis++) for (int k = 0; k < 16; k++) {
        if (k >> axis & 1) continue;
        Vec4 c; for (int i = 0; i < 4; i++) c[i] = (k >> i & 1) ? from.half[i] : -from.half[i];
        Vec4 a = inv * (from.pos + from.rot * c - in.pos), d = inv * from.rot.Col(axis) * (2 * from.half[axis]);
        float t0 = 0, t1 = 1; bool hit = true;
        for (int i = 0; i < 4 && hit; i++) {
            float h = in.half[i] + 0.002f;
            if (std::fabs(d[i]) < 1e-7f) { hit = std::fabs(a[i]) <= h; continue; }
            float u = (-h - a[i]) / d[i], v = (h - a[i]) / d[i];
            t0 = std::max(t0, std::min(u, v)); t1 = std::min(t1, std::max(u, v));
            hit = t0 <= t1;
        }
        if (!hit) continue;
        for (float t : { t0, t1 }) {
            Vec4 p = in.pos + in.rot * (a + d * t);
            bool dup = false;
            for (auto& q : out) dup |= Dot(p - q, p - q) < 1e-5f;
            if (!dup) out.push_back(p);
        }
    }
}

// Separating axis test. In 4D the candidate directions are the 4+4 cell normals plus every
// (edge of one box) x (2D face of the other): 24 + 24 more.
bool BoxBox(const Body& a, const Body& b, Manifold& m) {
    Vec4 d = b.pos - a.pos, best; float depth = 1e30f;
    auto test = [&](Vec4 n, float bias) {
        float l2 = Dot(n, n);
        if (l2 < 1e-5f) return true;
        n = n / std::sqrt(l2);
        float s = Dot(d, n);
        if (s < 0) { n = -n; s = -s; }
        float pen = Extent(a, n) + Extent(b, n) - s;
        if (pen <= 0) return false;
        if (pen * bias < depth) { depth = pen * bias; best = n; }   // prefer cell normals: steadier contacts
        return true;
    };
    for (int i = 0; i < 4; i++) if (!test(a.rot.Col(i), 1) || !test(b.rot.Col(i), 1.001f)) return false;
    for (int e = 0; e < 4; e++) for (auto& f : kPlaneAxes) {
        if (!test(Cross(a.rot.Col(e), b.rot.Col(f[0]), b.rot.Col(f[1])), 1.08f)) return false;
        if (!test(Cross(b.rot.Col(e), a.rot.Col(f[0]), a.rot.Col(f[1])), 1.08f)) return false;
    }
    m.n = best;
    float pen = Extent(a, best) + Extent(b, best) - Dot(d, best);
    float aTop = Dot(a.pos, best) + Extent(a, best), bBottom = Dot(b.pos, best) - Extent(b, best);
    std::vector<Vec4> pa, pb;
    ClipEdges(a, b, pa); ClipEdges(b, a, pb);
    for (auto& p : pa) { float q = Dot(p, best) - bBottom; if (q > pen - 0.05f) m.c.push_back({ p, std::min(q, pen) }); }
    for (auto& p : pb) { float q = aTop - Dot(p, best); if (q > pen - 0.05f) m.c.push_back({ p, std::min(q, pen) }); }
    if (m.c.empty()) {                          // crossing faces with no edge inside: use the overlap center
        Vec4 sa = a.pos, sb = b.pos;
        for (int i = 0; i < 4; i++) {
            float u = Dot(a.rot.Col(i), best), v = Dot(b.rot.Col(i), best);
            if (std::fabs(u) > 1e-3f) sa += a.rot.Col(i) * (u > 0 ? a.half[i] : -a.half[i]);
            if (std::fabs(v) > 1e-3f) sb -= b.rot.Col(i) * (v > 0 ? b.half[i] : -b.half[i]);
        }
        m.c.push_back({ (sa + sb) * 0.5f, pen });
    }
    Reduce(m);
    return true;
}

float HeightOf(const Body& t, float x, float z, float w) { return t.ground ? t.ground->At(x, z, w) : TerrainHeight(x, z, w); }
// The terrain supports position and scale; rotation is ignored.
bool TerrainContact(const Body& t, const Body& b, Manifold& m) {
    auto TerrainHeight = [&](float x, float z, float w) { return HeightOf(t, x, z, w); };
    const Vec4& s = t.half;                     // full scale, see Gather()
    auto sample = [&](const Vec4& p, float r) {
        Vec4 l = p - t.pos;
        float x = l.x / s.x, z = l.z / s.z, w = l.w / s.w, e = 1e-3f;
        if (std::fabs(x) > 0.5f || std::fabs(z) > 0.5f || std::fabs(w) > 0.5f) return;
        float h = TerrainHeight(x, z, w) * s.y;
        if (l.y - r > h + 2 * r || l.y < h - 3) return;
        Vec4 n = Normalize(Vec4(-(TerrainHeight(x + e, z, w) * s.y - h) / (e * s.x), 1,
                                -(TerrainHeight(x, z + e, w) * s.y - h) / (e * s.z),
                                -(TerrainHeight(x, z, w + e) * s.y - h) / (e * s.w)));
        float pen = r - (l.y - h) * n.y;
        if (pen <= 0) return;
        m.n = m.c.empty() ? n : Normalize(m.n * (float)m.c.size() + n);
        m.c.push_back({ p - n * r, pen });
    };
    if (b.shape == Collider::Hypersphere) sample(b.pos, b.radius);
    else if (b.shape == Collider::Convex) {
        std::vector<Vec4> pts;
        for (float spread : { 0.15f, 0.7f }) ConvexFeature(b.convex, -Axis(1), spread, pts);
        for (auto& p : pts) sample(p, b.convex.radius);
        Reduce(m);
    } else {                                   // corners, and the middles of edges, faces and cells: a hilltop may lie between corners
        for (int k = 0; k < 81; k++) if (k != 40) sample(b.pos + b.rot * Vec4((k % 3 - 1) * b.half.x, (k / 3 % 3 - 1) * b.half.y, (k / 9 % 3 - 1) * b.half.z, (k / 27 - 1) * b.half.w), 0);
        Reduce(m);
    }
    return !m.c.empty();
}

// Everything below the plane is solid, so nothing can be too fast for it.
bool PlaneContact(const Body& t, const Body& b, Manifold& m) {
    m.n = UpOf(t); const float high = Dot(b.pos - t.pos, m.n); if (high > b.bound) return false;
    auto touch = [&](const Vec4& p, float r) { const float pen = r - Dot(p - t.pos, m.n); if (pen > 0) m.c.push_back({ p - m.n * r, pen }); };
    if (b.shape == Collider::Hypersphere) touch(b.pos, b.radius);
    else if (b.shape == Collider::Convex) { std::vector<Vec4> pts; for (float spread : { 0.15f, 0.7f }) ConvexFeature(b.convex, -m.n, spread, pts); for (auto& p : pts) touch(p, b.convex.radius); }
    else for (int k = 0; k < 16; k++) touch(b.pos + b.rot * Vec4((k & 1 ? 1 : -1) * b.half.x, (k & 2 ? 1 : -1) * b.half.y, (k & 4 ? 1 : -1) * b.half.z, (k & 8 ? 1 : -1) * b.half.w), 0);
    Reduce(m); return !m.c.empty();
}

// One convex part of an object that has several, as a body of its own.
Body PartOf(const Body& b, const ConvexSet::Part& q) {
    Body p = b; const Vec4 s = b.convex.scale; p.set = nullptr; p.shape = Collider::Convex; p.convex.shape = &q.shape; p.convex.radius = b.convex.radius + q.round * (s.x + s.y + s.z + s.w) / 4;
    p.pos = b.convex.origin + b.rot * (q.center * s); p.bound = q.reach * std::max({ s.x, s.y, s.z, s.w }) + b.convex.radius; return p;
}

// The box around a body, along the axes of another one that has several parts.
struct Around { Vec4 middle, half; };
Around BoxOf(const Body& x, const Body& in) {
    const Mat4 turn = Transpose(in.rot) * x.rot; Vec4 low, high;
    if (x.shape == Collider::Hyperbox) { high = x.half; low = -high; } else if (x.set && !x.set->parts.empty()) { low = x.set->low; high = x.set->high; for (int i = 0; i < 4; i++) { low[i] *= x.convex.scale[i]; high[i] *= x.convex.scale[i]; } }
    else return { Transpose(in.rot) * (x.pos - in.convex.origin), Vec4(1, 1, 1, 1) * x.bound };       // its ball
    Around r; const Vec4 m = (low + high) * 0.5f, h = (high - low) * 0.5f; r.middle = Transpose(in.rot) * ((x.shape == Collider::Hyperbox ? x.pos : x.convex.origin) - in.convex.origin) + turn * m;
    for (int i = 0; i < 4; i++) { r.half[i] = x.convex.radius + 1e-3f; for (int k = 0; k < 4; k++) r.half[i] += std::fabs(turn[i][k]) * h[k]; } return r;
}
bool Meets(const Vec4& low, const Vec4& high, const Vec4& scale, const Around& o) { for (int i = 0; i < 4; i++) { const float a = low[i] * scale[i], b = high[i] * scale[i]; if (std::min(a, b) > o.middle[i] + o.half[i] || std::max(a, b) < o.middle[i] - o.half[i]) return false; } return true; }
bool Meets(const ConvexSet::Part& q, const Vec4& scale, const Around& o) { return Meets(q.low, q.high, scale, o); }

bool Remembered(const Body& a, const Body& b, Manifold& m, ContactMemory& memory, int partA, int partB);
bool Collide(Body*& a, Body*& b, Manifold& m, ContactMemory* memory = nullptr, int partA = 0, int partB = 0) {
    // Order the pair so that each combination needs one routine.
    auto rank = [](Body* x) { return Endless(*x) ? 0 : x->shape == Collider::Hyperbox ? 1 : x->shape == Collider::Convex ? 2 : 3; };
    if (rank(a) > rank(b)) { std::swap(a, b); std::swap(partA, partB); }
    int ra = rank(a), rb = rank(b);
    if (ra == 0) return rb != 0 && (a->shape == Collider::Plane ? PlaneContact(*a, *b, m) : TerrainContact(*a, *b, m));
    Vec4 d = b->pos - a->pos; float r = a->bound + b->bound;
    if (Dot(d, d) > r * r) return false;
    if (ra == 2 || rb == 2) {
        if (memory) return Remembered(*a, *b, m, *memory, partA, partB);
        std::vector<ConvexContact> c; float depth;
        if (!CollideConvex(a->convex, b->convex, m.n, depth, c)) return false;
        for (auto& k : c) m.c.push_back({ k.p, k.depth });
        Reduce(m);
        return true;
    }
    if (ra == 1) return rb == 1 ? BoxBox(*a, *b, m) : BoxSphere(*a, *b, m);
    return SphereSphere(*a, *b, m);
}

// The same as CollideConvex, with what is known from before.
bool Remembered(const Body& a, const Body& b, Manifold& m, ContactMemory& memory, int partA, int partB) {
    const auto &ca = a.convex, &cb = b.convex; auto& p = memory.For({ a.go->id, b.go->id, partA, partB }); const Mat4 in = Transpose(ca.rot), turn = in * cb.rot; const Vec4 at = in * (cb.origin - ca.origin);
    auto same = [](const Vec4& x, const Vec4& y) { return Length(x - y) <= 1e-5f * Length(y); };      // turning rounds them a little
    const bool known = p.step >= 0 && p.sa == ca.shape && p.sb == cb.shape && same(p.scaleA, ca.scale) && same(p.scaleB, cb.scale); p.step = memory.step;
    const float reach = cb.shape->bound * std::max({ std::fabs(cb.scale.x), std::fabs(cb.scale.y), std::fabs(cb.scale.z), std::fabs(cb.scale.w) }) + cb.radius;
    const bool rubble = (a.rb && a.rb->canRest) || (b.rb && b.rb->canRest);
    if (known) {
        float turned = 0; for (int i = 0; i < 4; i++) { const Vec4 d = turn.Col(i) - p.turn.Col(i); turned += Dot(d, d); } const float moved = Length(at - p.at) + reach * std::sqrt(turned);      // no point of b has moved further than that
        if (!p.touching && moved < p.gap - 1e-3f) return false;
        if (p.touching && rubble && moved < std::min(0.02f, 0.02f * std::min(a.bound, b.bound))) {
            const Mat4 back = Transpose(p.turn); float most = -1; m.n = ca.rot * p.axis; m.c.clear();
            for (auto& c : p.c) { const Vec4 d = at + turn * (back * (c.p - p.at)) - c.p; const float depth = c.depth - Dot(d, p.axis); most = std::max(most, depth); if (depth > -0.01f) m.c.push_back({ ca.origin + ca.rot * (c.p + d * 0.5f), std::max(depth, 0.0f) }); }
            if (most > 0) return true; m.c.clear();
        }
    }
    if (known && !p.touching) {                // often the same direction still separates them
        const Vec4 n = ca.rot * p.axis; const float gap = Dot(ConvexSupport(cb, -n) - ConvexSupport(ca, n), n); if (gap > 1e-3f) { p.gap = gap; p.at = at; p.turn = turn; return false; }
    }
    p.sa = ca.shape; p.sb = cb.shape; p.scaleA = ca.scale; p.scaleB = cb.scale; p.at = at; p.turn = turn; p.c.clear(); p.gap = 0;
    std::vector<ConvexContact> c; float depth; p.touching = CollideConvex(ca, cb, m.n, depth, c);
    if (!p.touching) { p.gap = Dot(ConvexSupport(cb, -m.n) - ConvexSupport(ca, m.n), m.n); p.axis = in * m.n; return false; }
    for (auto& k : c) m.c.push_back({ k.p, k.depth }); Reduce(m); p.axis = in * m.n; for (auto& k : m.c) p.c.push_back({ in * (k.p - ca.origin), k.depth }); return true;
}

// All the ways in which two objects touch: one for convex objects, one for each touching pair of parts otherwise.
bool Collide(Body*& a, Body*& b, std::vector<Manifold>& all, ContactMemory* memory = nullptr) {
    auto rank = [](Body* x) { return Endless(*x) ? 0 : x->shape == Collider::Hyperbox ? 1 : x->shape == Collider::Convex ? 2 : 3; };
    if (rank(a) > rank(b)) std::swap(a, b);
    if (!a->set && !b->set) { Manifold m; if (!Collide(a, b, m, memory)) return false; all.push_back(std::move(m)); return true; }
    if (Dot(b->pos - a->pos, b->pos - a->pos) > (a->bound + b->bound) * (a->bound + b->bound)) return false;
    // Most parts are far away. That is found out before anything is prepared, as there can be hundreds.
    auto parts = [](const Body& x, const Body& other) {
        std::vector<std::pair<Body, int>> r; if (!x.set) { r.push_back({ x, 0 }); return r; } const bool ground = Endless(other), plane = other.shape == Collider::Plane; const Vec4 up = UpOf(other), s = x.convex.scale; const float most = std::max({ s.x, s.y, s.z, s.w }); if (!ground) { const Around box = BoxOf(other, x); std::vector<int> close; x.set->Near([&](const Vec4& l, const Vec4& h) { return Meets(l, h, s, box); }, close); r.reserve(close.size()); for (int k : close) r.push_back({ PartOf(x, x.set->parts[k]), k + 1 }); return r; } int i = 0;
        for (auto& q : x.set->parts) { i++; if (plane && Dot(x.convex.origin + x.rot * (q.center * s) - other.pos, up) > q.reach * most + x.convex.radius) continue; r.push_back({ PartOf(x, q), i }); } return r;
    };
    auto pa = parts(*a, *b); if (pa.empty()) return false; auto pb = parts(*b, *a);
    const bool both = a->set && b->set && pa.size() > 1 && pb.size() > 1;
    struct Two { Body *x, *y; int i, j; bool touch; Manifold m; }; std::vector<Two> close; size_t fresh = 0;
    for (auto& [x, i] : pa) for (auto& [y, j] : pb) {
        if (!Endless(x) && Dot(y.pos - x.pos, y.pos - x.pos) > (x.bound + y.bound) * (x.bound + y.bound)) continue;
        if (both) { Body one = y; one.shape = Collider::Hypersphere; one.set = nullptr; if (!Meets(a->set->parts[i - 1], a->convex.scale, BoxOf(one, *a))) continue; }
        close.push_back({ &x, &y, i, j, false, {} }); if (memory && !memory->Knows({ x.go->id, y.go->id, i, j }, x.convex.shape, y.convex.shape)) fresh++;
    }
    // New neighbours take the most time. With many of them several processors do it; the result is the same.
    auto look = [&](size_t k) { auto& t = close[k]; Body *p = t.x, *q = t.y; t.touch = Collide(p, q, t.m, memory, t.i, t.j); }; if (fresh >= 12 || (memory && memory->heavy && close.size() >= 16)) Cutting::Shared(close.size(), look, true); else for (size_t k = 0; k < close.size(); k++) look(k);
    for (auto& t : close) if (t.touch) all.push_back(std::move(t.m));
    // A piece of rubble in a hole touches many parts at once. The deepest few hold it just as well.
    const auto rubble = [](const Body* x) { return x->rb && x->rb->canRest; }; if (const size_t most = 5; all.size() > most && (rubble(a) || rubble(b))) {
        auto deep = [](const Manifold& m) { float d = -1e9f; for (auto& c : m.c) d = std::max(d, c.depth); return d; }; std::partial_sort(all.begin(), all.begin() + most, all.end(), [&](const Manifold& x, const Manifold& y) { return deep(x) > deep(y); }); all.resize(most);
    }
    return !all.empty();
}

// Objects that are seen whole are moved along W within their range to meet the other one. If the larger one is seen whole, the smaller one
// meets its middle, as the eye does. A small one on a larger floor moves only as far as needed to be above it.
float HalfW(const Body& b) {
    if (b.shape == Collider::Hypersphere) return b.radius; if (b.shape == Collider::Terrain) return std::fabs(b.half.w) / 2; if (b.shape == Collider::Plane) return 1e9f; if (b.shape == Collider::Hyperbox) return Extent(b, Axis(3)); if (b.set) return b.bound;
    return (ConvexSupport(b.convex, Axis(3)).w - ConvexSupport(b.convex, -Axis(3)).w) / 2;
}
bool Reaches(const Body& a, const Body& b) { return a.wholeFrom != 0 || a.wholeTo != 0 || b.wholeFrom != 0 || b.wholeTo != 0; }
float Meet(const Body& a, const Body& b) {
    const float ha = HalfW(a), hb = HalfW(b); auto whole = [](const Body& x) { return x.wholeFrom != 0 || x.wholeTo != 0; };
    const float room = whole(ha > hb - 1e-4f ? a : b) || (std::fabs(ha - hb) < 1e-4f) ? 0 : std::fabs(ha - hb);
    return std::clamp(std::clamp(a.pos.w, b.pos.w - room, b.pos.w + room) - a.pos.w, a.wholeFrom - b.wholeTo, a.wholeTo - b.wholeFrom);
}
// A player touches what does not move, and other players, with the slice of it that is seen: not with what of its model lies further along W, where
// it would bump into things that are nowhere in sight. What flies or rolls meets all of it, since others may see that part.
bool Thin(const Body& x, const Body& o) { return x.Dynamic() && x.rb->keepsW && (!o.Dynamic() || o.rb->keepsW) && !x.col->isTrigger && (x.shape == Collider::Convex || x.shape == Collider::Hyperbox); }
constexpr float kThin = 0.05f;
Body Flat(Body b) {
    float far = 0; if (b.shape == Collider::Hyperbox) far = b.half.w; else { if (b.set) far = std::max(std::fabs(b.set->low.w), std::fabs(b.set->high.w)); else if (b.convex.shape) { if (b.convex.shape->verts.empty()) far = b.convex.shape->bound; else for (auto& v : b.convex.shape->verts) far = std::max(far, std::fabs(v.w)); } far *= std::fabs(b.convex.scale.w); }
    if (far > kThin) { const float f = kThin / far; b.half.w *= f; b.convex.scale.w *= f; b.inner = std::min(b.inner, kThin); } return b;
}
Body Shifted(Body b, float w) { b.pos.w += w; b.convex.origin.w += w; b.core.w += w; return b; }

// hollow: also the bodies without a Collider
std::vector<Body> Gather(const Scene& scene, const std::function<bool(GameObject&)>& wanted = nullptr, bool hollow = false) {
    std::vector<Body> bodies; std::vector<std::string> layers;
    auto bit = [&](const std::string& name) -> uint64_t {
        if (name.empty() || !_stricmp(name.c_str(), "Default")) return 1; for (size_t i = 0; i < layers.size(); i++) if (!_stricmp(layers[i].c_str(), name.c_str())) return 2ull << i;
        if (layers.size() == 63) { static bool told = false; if (!told) LOG_WARN("There are more than 64 collision layers. '%s' counts as Default.", name.c_str()); told = true; return 1; } layers.push_back(name); return 2ull << (layers.size() - 1);
    };
    scene.ForEach([&](GameObject& o) {
        if (wanted && !wanted(o)) return;
        auto* col = o.Get<Collider>();
        const bool solid = col && col->enabled; if ((!solid && !hollow) || !o.IsActiveInHierarchy() || Destructible::Holds(o)) return;
        auto* rb = o.Get<Rigidbody>();
        if (rb && !rb->enabled) rb = nullptr;
        if (!solid) {                          // a Collider that is off still tells how the weight is spread, so that nothing jumps when it is switched
            if (!rb || (rb->IsHeld() && Dot(rb->velocity, rb->velocity) + Dot(rb->angular, rb->angular) == 0)) return;
            static Collider ball; ball.shape = Collider::Hypersphere; if (!col || col->shape == Collider::Terrain || col->shape == Collider::Plane) col = &ball;
        }
        Body b{ &o, col, rb }; b.hollow = !solid; b.layer = bit(col->layer);
        for (size_t p = 0; p < col->passes.size();) { size_t e = std::min(col->passes.find(',', p), col->passes.size()), x = p, y = e; while (x < y && col->passes[x] == ' ') x++; while (y > x && col->passes[y - 1] == ' ') y--; if (y > x) b.passes |= bit(col->passes.substr(x, y - x)); p = e + 1; }
        Affine4 w = o.World();
        b.pos = w.t; b.rot = o.WorldRotation();
        Vec4 s; for (int i = 0; i < 4; i++) s[i] = Length(w.m.Col(i));
        b.shape = col->shape;
        const ConvexShape* cs = nullptr; const ConvexSet* set = nullptr; bool carved = false;
        if (auto* mr = o.Get<MeshRenderer>(); mr && mr->carvedSet && !Endless(b)) { if (mr->carvedSet->parts.empty()) return; carved = b.shape != Collider::Convex; b.shape = Collider::Convex; set = mr->carvedSet.get(); }      // with holes in it: exactly what is left
        else if (b.shape == Collider::Convex) {
            cs = mr ? GetConvexShape(mr->mesh) : nullptr;
            if (!cs) set = mr ? GetConvexSet(mr->mesh) : nullptr; if (!cs && !set) b.shape = Collider::Hypersphere;
        }
        const Vec4 aside = carved || b.shape == Collider::Terrain ? Vec4() : Transpose(b.rot) * (w.m * col->center), middle = w.t + b.rot * aside;       // holes that were cut into the mesh are where the mesh is
        if (b.shape == Collider::Terrain) { if (auto* mr = o.Get<MeshRenderer>(); mr && Terrains::Is(mr->mesh)) { b.ground = Terrains::Find(Terrains::NameOf(mr->mesh)); if (!b.ground) return; } b.half = s; b.bound = 1e9f; rb = nullptr; b.rb = nullptr; }
        else if (b.shape == Collider::Plane) { b.bound = 1e9f; rb = nullptr; b.rb = nullptr; }
        else if (set) {
            for (int i = 0; i < 4; i++) s[i] = std::max(0.001f, std::fabs((carved ? 1 : col->size[i]) * s[i]));
            b.set = set; b.convex.origin = middle; b.convex.rot = b.rot; b.convex.scale = s; b.com = set->centroid * s; b.pos = middle + b.rot * b.com;
            b.bound = set->bound * std::max({ s.x, s.y, s.z, s.w }) + Length(b.com); auto& q = set->parts[0]; b.inner = 0.5f * q.inner * std::min({ s.x, s.y, s.z, s.w }); b.core = middle + b.rot * (q.center * s);
        }
        else if (cs) {
            for (int i = 0; i < 4; i++) s[i] = std::max(0.001f, std::fabs(col->size[i] * s[i]));
            b.convex.shape = cs; b.convex.origin = middle; b.convex.rot = b.rot; b.convex.scale = s;
            b.com = cs->centroid * s; b.pos = middle + b.rot * b.com;
            b.bound = cs->bound * std::max({ s.x, s.y, s.z, s.w }) + Length(b.com); const Vec4 e = GetMesh(o.Get<MeshRenderer>()->mesh)->halfExtent * s; b.inner = 0.2f * std::min({ e.x, e.y, e.z, e.w });
        }
        else if (b.shape == Collider::Hypersphere) b.radius = b.bound = col->radius * std::max({ s.x, s.y, s.z, s.w });
        else { for (int i = 0; i < 4; i++) b.half[i] = std::max(0.001f, std::fabs(col->size[i] * s[i]) / 2); b.bound = Length(b.half); }
        if (b.shape != Collider::Terrain) { if (!set && !cs) b.pos = middle; b.com += aside; }
        if (b.shape == Collider::Hypersphere) b.inner = b.radius * 0.5f; else if (b.shape == Collider::Hyperbox) b.inner = 0.5f * std::min({ b.half.x, b.half.y, b.half.z, b.half.w });
        if (!set) b.core = b.pos;
        if (b.shape == Collider::Hypersphere) { b.convex.shape = PointShape(); b.convex.origin = b.pos; b.convex.radius = b.radius; }
        else if (b.shape == Collider::Hyperbox) { b.convex.shape = GetConvexShape("Tesseract"); b.convex.origin = b.pos; b.convex.rot = b.rot; b.convex.scale = b.half * 2; }
        if (auto* w4 = o.WholeSource()) { b.wholeFrom = w4->wholeFrom; b.wholeTo = std::max(w4->wholeFrom, w4->wholeTo); }
        if (rb) {
            b.vel = rb->velocity; b.ang = rb->angular;
            if (!rb->IsHeld()) {
                b.invMass = 1 / rb->mass;
                // Second moments S_i = integral of x_i^2; the inertia of plane ij is S_i + S_j.
                Vec4 S;
                for (int i = 0; i < 4; i++) S[i] = cs ? cs->moment[i] * s[i] * s[i] : set ? set->moment[i] * s[i] * s[i] : b.shape == Collider::Hypersphere ? b.radius * b.radius / 6 : b.half[i] * b.half[i] / 3;
                if (!rb->freezeRotation) for (int p = 0; p < 6; p++) b.invInertia.b[p] = b.invMass / (S[kPlaneAxes[p][0]] + S[kPlaneAxes[p][1]]);
                else b.ang = {};
            }
        }
        bodies.push_back(b);
    });
    if (auto& t = Layers::Current(); !t.apart.empty()) {       // the table of the project
        std::vector<std::pair<uint64_t, uint64_t>> apart; for (auto& p : t.apart) apart.push_back({ bit(p.first), bit(p.second) });
        for (auto& b : bodies) for (auto& p : apart) { if (b.layer == p.first) b.passes |= p.second; if (b.layer == p.second) b.passes |= p.first; }
    }
    return bodies;
}

bool RayBody(const Body& b, const Vec4& from, const Vec4& dir, float maxDistance, float radius, RayHit& hit);

// How much of the way in this step a body can go before its core meets something. Slower ones cannot skip anything.
// Objects of several parts have a core in each, so that all of them stay on their side of a wall.
float FreeWay(const Body& b, const std::vector<Body>& all, float h, const std::set<std::pair<uint64_t, uint64_t>>& joined) {
    float free = 1; std::vector<std::pair<Vec4, float>> cores; const Vec4& s = b.convex.scale;
    if (b.set) for (auto& q : b.set->parts) cores.push_back({ b.convex.origin + b.convex.rot * (q.center * s), 0.5f * q.inner * std::min({ s.x, s.y, s.z, s.w }) }); else cores.push_back({ b.core, b.inner });
    float least = 1e9f; for (auto& c : cores) least = std::min(least, c.second); if (b.rb && b.rb->keepsW) least = std::min(least, kThin);
    for (auto& real : all) {
        if (&real == &b || real.hollow || real.col->isTrigger || Ignore(real, b) || (!joined.empty() && joined.count(std::minmax(real.go->id, b.go->id)))) continue; Body near4; if (Reaches(real, b)) near4 = Shifted(real, Meet(real, b)); const Body& o = Reaches(real, b) ? near4 : real; const Vec4 way = (b.vel - o.vel + o.moved) * h; const float l = Length(way); if (l <= least || (!Endless(o) && Length(o.pos - b.pos) > b.bound + o.bound + l)) continue;
        const bool thin = Thin(b, real); for (auto& [full, size] : cores) {
        const Vec4 ana = b.rot.Col(3), at = thin ? full - ana * Dot(full - b.convex.origin, ana) : full; const float inner = thin ? std::min(size, kThin) : size; if (l <= inner) continue;
        Body core{}, wall = o; core.shape = Collider::Hypersphere; core.pos = at; core.radius = core.bound = inner * 1.02f; core.convex.shape = PointShape(); core.convex.origin = at; core.convex.radius = core.radius; std::vector<Manifold> ms; Body *p = &wall, *q = &core;
        if (Collide(p, q, ms)) { for (auto& m : ms) if (Dot(way, m.n) * (p == &wall ? 1.0f : -1.0f) < 0) free = 0; continue; }     // it touches already: not deeper, the contact pushes it back
        RayHit hit; if (RayBody(o, at, way / l, l * free, inner, hit)) free = std::min(free, std::max(hit.distance, 0.0f) / l); }
    }
    return free;
}

Row MakeRow(const Body& a, const Body& b, const Vec4& p, const Vec4& d, bool stillA, bool stillB) {
    Row r; r.d = d; r.stillA = stillA; r.stillB = stillB; const float flat = 1 - d.w * d.w;
    r.ja = Wedge(p - a.pos, d); r.jb = Wedge(p - b.pos, d);
    float k = a.invMass * (stillA ? flat : 1) + b.invMass * (stillB ? flat : 1);
    if (a.Dynamic()) { r.ia = a.ApplyInvInertia(r.ja); k += Dot(r.ja, r.ia); }
    if (b.Dynamic()) { r.ib = b.ApplyInvInertia(r.jb); k += Dot(r.jb, r.ib); }
    r.invK = k > 1e-7f ? 1 / k : 0;
    return r;
}
float RelativeSpeed(const Body& a, const Body& b, const Row& r) { return Dot(b.vel - a.vel, r.d) + Dot(b.ang, r.jb) - Dot(a.ang, r.ja); }
void Solve(Body& a, Body& b, Row& r, float lo, float hi) {
    float old = r.impulse;
    r.impulse = std::clamp(old + (r.target - RelativeSpeed(a, b, r)) * r.invK, lo, hi);
    float j = r.impulse - old;
    if (a.Dynamic()) { a.Kick(r.d, -j, r.stillA); a.ang = a.ang + r.ia * -j; }
    if (b.Dynamic()) { b.Kick(r.d, j, r.stillB); b.ang = b.ang + r.ib * j; }
}

// ---------------------------------------------------------------- joints

// a is what the object is held to, b the object itself. Rows without `d` are about turning only.
struct Hold { Body *a, *b; Row r; float lo = -1e30f, hi = 1e30f, soft = 0; float* warm = nullptr; Joint* joint = nullptr; bool turns = false; };
Bivec Turned(const Mat4& m, const Bivec& b) { return FromMatrix(m * ToMatrix(b) * Transpose(m)); }
Row Line(const Body& a, const Body& b, const Vec4& pa, const Vec4& pb, const Vec4& d) {
    Row r; r.d = d; r.ja = Wedge(pa - a.pos, d); r.jb = Wedge(pb - b.pos, d); float k = a.invMass + b.invMass;
    if (a.Dynamic()) { r.ia = a.ApplyInvInertia(r.ja); k += Dot(r.ja, r.ia); } if (b.Dynamic()) { r.ib = b.ApplyInvInertia(r.jb); k += Dot(r.jb, r.ib); } r.invK = k > 1e-7f ? 1 / k : 0; return r;
}
Row Turn(const Body& a, const Body& b, const Bivec& plane) {
    Row r; r.ja = r.jb = plane; float k = 0; if (a.Dynamic()) { r.ia = a.ApplyInvInertia(plane); k += Dot(plane, r.ia); } if (b.Dynamic()) { r.ib = b.ApplyInvInertia(plane); k += Dot(plane, r.ib); } r.invK = k > 1e-7f ? 1 / k : 0; return r;
}
void Push(Hold& h, float j) { Body &a = *h.a, &b = *h.b; if (a.Dynamic()) { a.Kick(h.r.d, -j, false); a.ang = a.ang + h.r.ia * -j; } if (b.Dynamic()) { b.Kick(h.r.d, j, false); b.ang = b.ang + h.r.ib * j; } }
void Solve(Hold& h) {
    const float old = h.r.impulse, k = h.soft > 0 && h.r.invK > 0 ? 1 / (1 / h.r.invK + h.soft) : h.r.invK;
    h.r.impulse = std::clamp(old + (h.r.target - RelativeSpeed(*h.a, *h.b, h.r) - h.soft * old) * k, h.lo, h.hi); Push(h, h.r.impulse - old);
}
constexpr float kPull = 0.2f;                  // how much of an error is taken back in one step

void Prepare(Scene& scene, Joint& j, std::vector<Body>& bodies, std::unordered_map<uint64_t, size_t>& where, std::deque<Body>& others, std::vector<Hold>& rows, float h) {
    GameObject& o = *j.owner; const bool line = j.kind == Joint::Rope || j.kind == Joint::Spring; char now[160]; snprintf(now, sizeof now, "%d %d %d %g %g %g %g ", j.kind, j.plane, j.axis, j.anchor.x, j.anchor.y, j.anchor.z, j.anchor.w);
    if (const std::string key = now + j.to; j.built != key) { j.built = key; j.ready = false; }          // a script changed it: it holds things as they are now
    GameObject* to = j.ready ? j.other ? scene.Find(j.other) : nullptr : j.to.empty() ? nullptr : scene.FindNear(o, j.to); if (to && (to->destroyed || !to->IsActiveInHierarchy())) to = nullptr;
    if (!to && (j.ready ? j.other != 0 : !j.to.empty())) { if (!j.ready && !j.broken) { LOG_WARN("The Joint of '%s' found no object named '%s'.", o.name.c_str(), j.to.c_str()); j.broken = true; } j.force = 0; j.ready = j.ready && j.other; return; }       // nothing left to hold on to
    auto body = [&](GameObject* g) -> Body* {
        if (g) if (auto i = where.find(g->id); i != where.end()) return &bodies[i->second];
        Body b{}; b.go = g; if (g) { b.pos = g->WorldPosition(); b.rot = g->WorldRotation(); } others.push_back(b); return &others.back();
    };
    Body *a = body(to), *b = body(&o); const Affine4 own = o.World(); const Vec4 pb = own.Point(j.anchor), ta = to ? to->WorldPosition() : Vec4(); const Mat4 ra = to ? to->WorldRotation() : Mat4(), rb = o.WorldRotation();
    if (!j.ready) { j.ready = true; j.broken = false; j.other = to ? to->id : 0; j.there = Transpose(ra) * (pb - ta); j.rest = Transpose(ra) * rb; j.at = 0; for (float& w : j.warm) w = 0; if (line) j.span = Length((to ? to->World().Point(j.anchorThere) : j.anchorThere) - pb); }
    const Vec4 pa = line ? to ? to->World().Point(j.anchorThere) : j.anchorThere : ta + ra * j.there; if (!a->Dynamic() && !b->Dynamic()) return;
    int slot = 0; auto add = [&](Row r, float target, float lo = -1e30f, float hi = 1e30f, bool keep = true) -> Hold& { Hold x; x.a = a; x.b = b; x.r = r; x.r.target = target; x.lo = lo; x.hi = hi; x.joint = &j; x.turns = Dot(r.d, r.d) < 0.5f; if (keep && slot < 10) x.warm = &j.warm[slot++]; rows.push_back(x); return rows.back(); };
    const Vec4 gap = pb - pa; const float back = kPull / h;
    if (line) {
        const float far = Length(gap), length = j.length > 0 ? j.length : j.span; const Vec4 d = far > 1e-5f ? gap / far : Axis(1); const Row r = Line(*a, *b, pa, pb, d); j.at = far;
        if (j.kind == Joint::Rope) add(r, far > length ? (length - far) * back : (length - far) / h, -1e30f, 0);        // it only pulls
        else { const float soft = h * (j.damping + h * j.stiffness); if (soft > 1e-12f) { auto& x = add(r, 0); x.soft = 1 / soft; x.r.target = (length - far) * h * j.stiffness * x.soft; } }
        return;
    }
    const Mat4 f = ra * j.rest;                // how this object would be turned if it had not moved in the free plane
    if (j.kind == Joint::Slider) {
        const Vec4 free = f.Col(j.axis); j.at = Dot(gap, free);
        for (int i = 0; i < 4; i++) if (i != j.axis) { const Vec4 d = f.Col(i); add(Line(*a, *b, pb, pb, d), -Dot(gap, d) * back); }
        const Row r = Line(*a, *b, pb, pb, free); if (j.motorForce > 0) add(r, j.motorSpeed, -j.motorForce * h, j.motorForce * h, false);
        if (j.min < j.max) { const float lo = j.min - j.at, hi = j.max - j.at; add(r, lo > 0 ? lo * back : lo / h, 0, 1e30f, false); add(r, hi < 0 ? hi * back : hi / h, -1e30f, 0, false); }
    }
    else for (int i = 0; i < 4; i++) add(Line(*a, *b, pa, pb, Axis(i)), -gap[i] * back);
    if (j.kind == Joint::Ball) return;
    Mat4 q = Transpose(f) * rb; float turn = 0; auto unit = [](int p) { Bivec b; b.b[p] = 1; return b; };
    if (j.kind == Joint::Hinge) { const int x = kPlaneAxes[j.plane][0], y = kPlaneAxes[j.plane][1]; turn = std::atan2(q[y][x] - q[x][y], q[x][x] + q[y][y]); q = q * RotatePlane(j.plane, -turn); j.at = turn / kDeg; }
    const Bivec off = FromMatrix(q); for (int p = 0; p < 6; p++) if (j.kind != Joint::Hinge || p != j.plane) add(Turn(*a, *b, Turned(f, unit(p))), -off.b[p] * back);
    if (j.kind != Joint::Hinge) return;
    const Row r = Turn(*a, *b, Turned(f, unit(j.plane))); if (j.motorForce > 0) add(r, j.motorSpeed * kDeg, -j.motorForce * h, j.motorForce * h, false);
    if (j.min < j.max) { const float lo = j.min * kDeg - turn, hi = j.max * kDeg - turn; add(r, lo > 0 ? lo * back : lo / h, 0, 1e30f, false); add(r, hi < 0 ? hi * back : hi / h, -1e30f, 0, false); }
}
}

// Rubble that lies still does not take part, except as something that others lie on or run into.
static void Rest(std::vector<Body>& bodies, const std::set<std::pair<uint64_t, uint64_t>>& touching, bool changed) {
    std::vector<Body*> resting, moving; auto quick = [](const Body& b) { return Dot(b.vel, b.vel) + Dot(b.ang, b.ang) * b.bound * b.bound > 0.04f; };
    for (auto& b : bodies) {
        const bool rests = b.rb && b.Dynamic() && b.rb->IsResting(); if (rests && !changed && Dot(b.vel, b.vel) < 1e-8f && Dot(b.ang, b.ang) < 1e-8f && Length(b.go->WorldPosition() - b.rb->restsAt) < 1e-5f) { resting.push_back(&b); continue; }
        if (rests) b.rb->still = 0; if (quick(b) && !b.hollow) moving.push_back(&b);
    }
    if (resting.empty()) return; std::set<uint64_t> there, loose; for (auto& b : bodies) if (!b.hollow) there.insert(b.go->id);
    for (auto& [x, y] : touching) { if (!there.count(x)) loose.insert(y); if (!there.count(y)) loose.insert(x); }      // what it lay on is gone
    for (auto* r : resting) { bool wake = loose.count(r->go->id) > 0; for (auto* m : moving) { if (wake) break; if (m->col->isTrigger || Ignore(*r, *m)) continue; const Vec4 d = m->pos - r->pos; const float reach = m->bound + r->bound + Length(m->vel) * 0.05f; wake = Dot(d, d) < reach * reach; } if (wake) r->rb->still = 0; }
    for (auto* r : resting) if (r->rb->IsResting()) { r->invMass = 0; r->invInertia = {}; r->vel = {}; r->ang = {}; }
}

void Physics4D::Step(Scene& scene, float h) {
    if (!memory) memory = std::make_shared<ContactMemory>(); memory->Next();
    std::vector<Body> bodies = Gather(scene, nullptr, true);
    bodyCount = (int)bodies.size();
    for (auto& b : bodies) if (b.rb) b.rb->grounded = false;
    for (auto& b : bodies) if (!b.Dynamic()) if (auto f = places.find(b.go->id); f != places.end()) { b.moved = f->second.vel + PointVelocity(f->second.ang, b.rot * b.com); b.turned = f->second.ang; b.vel += b.moved; b.ang = b.ang + b.turned; }
    { const Vec4 other = scene.env.gravity - lastGravity; lastGravity = scene.env.gravity; Rest(bodies, touching, Dot(other, other) > 1e-6f); }
    for (auto& b : bodies) if (b.Dynamic()) {
        b.vel += scene.env.gravity * (b.rb->gravityScale * h);
        b.vel *= 1 / (1 + h * b.rb->linearDamping);
        b.ang = b.ang * (1 / (1 + h * b.rb->angularDamping));
        b.slowW = std::min(b.vel.w, 0.0f); b.fastW = std::max(b.vel.w, 0.0f);
    }

    std::vector<Hold> holds; std::deque<Body> others; std::vector<Joint*> joints; std::set<std::pair<uint64_t, uint64_t>> joined;
    scene.ForEach([&](GameObject& o) { for (auto& c : o.components) if (auto* j = dynamic_cast<Joint*>(c.get())) { if (j->enabled && !j->removed && !o.destroyed && o.IsActiveInHierarchy()) joints.push_back(j); else j->ready = false; } });
    if (!joints.empty()) {
        std::unordered_map<uint64_t, size_t> where; for (size_t i = 0; i < bodies.size(); i++) where[bodies[i].go->id] = i;
        for (auto* j : joints) { Prepare(scene, *j, bodies, where, others, holds, h); if (j->ready && j->other && !j->collide) joined.insert(std::minmax(j->other, j->owner->id)); }
    }
    // When something breaks, a lot of new neighbours meet in one step. Those are found out on several processors; the result is the same.
    struct Early { size_t i, j; Body *a, *b; bool touch; std::vector<Manifold> all; }; std::vector<Early> early; size_t fresh = 0, next = 0;
    for (size_t i = 0; i < bodies.size(); i++) for (size_t j = i + 1; j < bodies.size(); j++) {
        Body &a = bodies[i], &b = bodies[j]; const float r = a.bound + b.bound; if ((!a.Dynamic() && !b.Dynamic()) || Endless(a) || Endless(b) || Dot(a.pos - b.pos, a.pos - b.pos) > r * r) continue;
        if (a.hollow || b.hollow || (a.shape != Collider::Convex && b.shape != Collider::Convex) || Ignore(a, b) || Reaches(a, b) || Thin(a, b) || Thin(b, a)) continue;
        if (memory->met.insert(std::minmax(a.go->id, b.go->id)).second) fresh++; early.push_back({ i, j, &a, &b, false, {} });
    }
    const bool many = fresh >= 12 || (memory->heavy && early.size() >= 12); using Clock = std::chrono::steady_clock; const auto begun = Clock::now(); if (many) Cutting::Shared(early.size(), [&](size_t k) { auto& e = early[k]; e.touch = Collide(e.a, e.b, e.all, memory.get()); }, true); else early.clear();
    std::vector<Constraint> cons;
    struct Hit { Body *a, *b; Scene::Impact how; }; std::vector<Hit> hits;
    for (size_t i = 0; i < bodies.size(); i++) for (size_t j = i + 1; j < bodies.size(); j++) {
        Body *a = &bodies[i], *b = &bodies[j];
        if (a->hollow || b->hollow || Ignore(*a, *b) || (!joined.empty() && joined.count(std::minmax(a->go->id, b->go->id)))) continue;
        bool triggerPair = a->col->isTrigger || b->col->isTrigger;
        if (!a->Dynamic() && !b->Dynamic() && !(triggerPair && (a->rb || b->rb))) continue;
        std::vector<Manifold> all; Body moved, slim; const Body *at = a, *bt = b;      // at, bt: where they are for each other
        while (next < early.size() && (early[next].i < i || (early[next].i == i && early[next].j < j))) next++;
        if (next < early.size() && early[next].i == i && early[next].j == j) { auto& e = early[next]; if (!e.touch) continue; a = e.a; b = e.b; at = a; bt = b; all = std::move(e.all); }
        else if (const bool ta = Thin(*a, *b), tb = !ta && Thin(*b, *a); ta || tb) {       // one of two players is enough: it meets what is seen of the other
            slim = Flat(ta ? *a : *b); Body *p = ta ? &slim : a, *q = tb ? &slim : b; if (Reaches(*p, *q)) { moved = Shifted(*p, Meet(*p, *q)); p = &moved; }
            const Body* one = p; if (!Collide(p, q, all, memory.get())) continue; if (p != one) std::swap(a, b); at = p; bt = q;
        }
        else if (Reaches(*a, *b)) {
            moved = Shifted(*a, Meet(*a, *b)); Body *p = &moved, *q = b; if (!Collide(p, q, all)) continue;
            if (p != &moved) { std::swap(a, b); at = a; bt = &moved; } else at = &moved;
        }
        else { if (!Collide(a, b, all, memory.get())) continue; at = a; bt = b; }
        hits.push_back({ a, b, {} });
        if (triggerPair) continue;
        Vec4 up = Normalize(-scene.env.gravity), apart;     // apart: how far this pair has been pushed already
        for (auto& m : all) {
        if (b->rb && Dot(m.n, up) > 0.6f) b->rb->grounded = true;
        if (a->rb && Dot(m.n, up) < -0.6f) a->rb->grounded = true;
        // A player that moves along W is stopped by what is in the way. Otherwise it gives way within its slice, unless something
        // that cannot be pushed comes from there.
        auto still = [&](Body& x, const Body& o, float side) {
            if (!x.Dynamic() || !x.rb->keepsW) return false; if (x.vel.w * m.n.w * side < -1e-4f) return false;
            if (o.Dynamic() || std::fabs(m.n.w) < 0.95f) return true; x.slowW = std::min(x.slowW, o.vel.w); x.fastW = std::max(x.fastW, o.vel.w); return false;
        };
        const bool sa = still(*a, *b, -1), sb = still(*b, *a, 1);
        // Three tangents complete the normal to a basis of 4D space.
        Vec4 t[3]; int nt = 0;
        for (int ax = 0; ax < 4 && nt < 3; ax++) {
            Vec4 v = Axis(ax) - m.n * m.n[ax];
            for (int k = 0; k < nt; k++) v -= t[k] * Dot(v, t[k]);
            if (Dot(v, v) > 0.05f) t[nt++] = Normalize(v);
        }
        if (nt == 2) t[nt++] = Cross(m.n, t[0], t[1]);
        float deepest = 0;
        for (auto& c : m.c) {
            Constraint k; k.a = a; k.b = b;
            k.friction = std::sqrt(a->col->friction * b->col->friction);
            if (std::fabs(Dot(m.n, up)) < 0.6f && ((a->Dynamic() && a->rb->keepsW) || (b->Dynamic() && b->rb->keepsW))) k.friction = 0;      // a player that walks against a wall does not stick to it and hang in the air
            k.normal = MakeRow(*at, *bt, c.p, m.n, sa, sb);
            float approach = -RelativeSpeed(*a, *b, k.normal);
            float bounce = std::max(a->col->bounciness, b->col->bounciness);
            if (auto& how = hits.back().how; approach > how.speed) how = { approach, c.p, m.n };
            if (approach > 1) k.normal.target = bounce * approach;
            for (int q = 0; q < 3; q++) k.tangent[q] = MakeRow(*at, *bt, c.p, t[q], a->Dynamic() && a->rb->keepsW && b->Dynamic(), b->Dynamic() && b->rb->keepsW && a->Dynamic());
            cons.push_back(k);
            deepest = std::max(deepest, c.depth);
        }
        // Resolve leftover overlap by moving bodies directly, so it never adds energy.
        float corr = std::min(0.2f * std::max(0.0f, deepest - 0.004f) - Dot(apart, m.n), 0.1f);
        auto stay = [&](Body& x, const Body& o) { return x.Dynamic() && x.rb->keepsW && (o.Dynamic() || std::fabs(m.n.w) < 0.95f); };
        const float flat = 1 - m.n.w * m.n.w; const bool ka = stay(*a, *b), kb = stay(*b, *a); corr /= a->invMass * (ka ? flat : 1) + b->invMass * (kb ? flat : 1) + 1e-9f;
        if (corr <= 0) continue;
        Vec4 da = m.n * -(corr * a->invMass), db = m.n * (corr * b->invMass); if (ka) da.w = 0; if (kb) db.w = 0; a->push += da; b->push += db; apart += db - da;
        }
    }
    { const double ms = std::chrono::duration<double, std::milli>(Clock::now() - begun).count(); memory->heavy = ms > (many ? 0.7 : 1.5); } contactCount = (int)cons.size();        // only decides who does the work
    for (auto& x : holds) if (x.warm) { x.r.impulse = x.joint->warmStep > 0 ? std::clamp(*x.warm * h / x.joint->warmStep, x.lo, x.hi) : 0; Push(x, x.r.impulse); }       // starts with what held it last time
    for (int it = 0; it < (holds.empty() ? 12 : 24); it++) { for (auto& x : holds) Solve(x); for (auto& c : cons) {
        for (auto& t : c.tangent) { float f = c.friction * c.normal.impulse; Solve(*c.a, *c.b, t, -f, f); }
        Solve(*c.a, *c.b, c.normal, 0, 1e30f);
    } }
    // Steep places on two sides can carry a player as well as a floor does: it stands if they hold its weight.
    if (const float g = Length(scene.env.gravity); g > 1e-3f) for (auto& b : bodies) if (b.Dynamic() && b.rb->keepsW && !b.rb->grounded && std::fabs(Dot(b.vel, scene.env.gravity)) < 0.3f * g) {
        float held = 0; for (auto& c : cons) if (c.a == &b || c.b == &b) held += c.normal.impulse * Dot(c.normal.d, scene.env.gravity) / g * (c.b == &b ? -1.0f : 1.0f); b.rb->grounded = held * b.invMass > 0.5f * g * b.rb->gravityScale * h && held > 0;
    }
    std::vector<uint64_t> snapped;
    for (size_t i = 0; i < holds.size();) {    // the rows of a joint follow each other
        Joint& j = *holds[i].joint; Vec4 pull; Bivec twist; for (; i < holds.size() && holds[i].joint == &j; i++) { auto& x = holds[i]; if (x.warm) *x.warm = x.r.impulse; if (x.turns) twist = twist + x.r.ja * x.r.impulse; else pull += x.r.d * x.r.impulse; }
        j.warmStep = h; j.force = std::max(Length(pull), std::sqrt(Dot(twist, twist))) / h; if (j.breakForce > 0 && j.force > j.breakForce) { j.owner->Remove(j); snapped.push_back(j.owner->id); }
    }

    std::vector<float> way(bodies.size(), 1.0f); auto path = [&](size_t i) { if (bodies[i].Dynamic() && !bodies[i].hollow && !bodies[i].col->isTrigger) way[i] = FreeWay(bodies[i], bodies, h, joined); }; if (many) Cutting::Shared(bodies.size(), path, true); else for (size_t i = 0; i < bodies.size(); i++) path(i);
    std::vector<char> touched(bodies.size()); for (auto& c : cons) { touched[c.a - bodies.data()] = 1; touched[c.b - bodies.data()] = 1; }
    for (auto& b : bodies) if (b.rb && !b.rb->IsResting()) {
        Mat4 rot = b.rot; b.vel -= b.moved; b.ang = b.ang + b.turned * -1.0f;
        if (!b.rb->freezeRotation && Dot(b.ang, b.ang) > 1e-10f) {
            Mat4 w = ToMatrix(b.ang * h), w2 = w * w, r;   // second order exponential of the angular step
            for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) r[i][j] += w[i][j] + 0.5f * w2[i][j];
            rot = Orthonormalize(r * b.rot);
            b.go->SetWorldRotation(rot);
        }
        Vec4 to = b.pos + b.vel * (h * way[&b - bodies.data()]) + b.push - rot * b.com;
        if (b.Dynamic()) { const float w = scene.env.KeepW(to.w); if (w != to.w) { b.vel.w = to.w > w ? std::min(b.vel.w, 0.0f) : std::max(b.vel.w, 0.0f); to.w = w; } }
        b.go->SetWorldPosition(to);
        if (b.Dynamic()) { b.rb->velocity = b.vel; b.rb->angular = b.ang; }
        if (b.Dynamic() && b.rb->canRest) {
            // What creeps along on others is slowed down, so that a pile settles. Nothing in the air is, as it has to fall.
            if (touched[&b - bodies.data()]) if (const float v = Dot(b.vel, b.vel) + Dot(b.ang, b.ang) * b.bound * b.bound; v < 0.25f) { const float keep = 1 - 6 * h * (1 - v / 0.25f); b.rb->velocity = b.vel * keep; b.rb->angular = b.ang * keep; }
            // Piles creep and twitch a little for a long time. What counts is that it does not get anywhere.
            const Vec4 at = b.go->WorldPosition(); float far = Length(at - b.rb->restsAt); for (int i = 0; i < 4; i++) far = std::max(far, Length(rot.Col(i) - b.rb->restsTurned.Col(i)) * b.bound);
            if (b.rb->leaving > 0) b.rb->leaving -= h; if (far > 0.03f) { b.rb->still = 0; b.rb->restsAt = at; b.rb->restsTurned = rot; } else b.rb->still += h; if (b.rb->IsResting()) { b.rb->velocity = {}; b.rb->angular = {}; b.rb->restsAt = at; }
        }
    }

    std::set<std::pair<uint64_t, uint64_t>> now;
    for (auto& [a, b, how] : hits) {
        auto key = std::minmax(a->go->id, b->go->id);
        now.insert(key);
        if (touching.count(key)) continue;
        const bool trigger = a->col->isTrigger || b->col->isTrigger; if (trigger) triggers.insert(key); else triggers.erase(key);
        for (auto [self, other] : { std::pair(a, b), std::pair(b, a) })
            for (size_t i = 0; i < self->go->components.size(); i++) {
                scene.impact = { how.speed, how.point, self == b ? how.direction : -how.direction };
                auto* c = self->go->components[i].get();
                if (c->enabled && !self->go->destroyed && !other->go->destroyed) { if (trigger) c->OnTrigger(scene, *other->go); else c->OnCollision(scene, *other->go); }
            }
    }
    for (auto& key : touching) if (!now.count(key)) {
        GameObject *a = scene.Find(key.first), *b = scene.Find(key.second); const bool trigger = triggers.count(key) > 0;       // what it was when it began
        if (!a || !b) { triggers.erase(key); continue; }
        auto moves = [](GameObject* o) { auto* r = o->Get<Rigidbody>(); return r && r->enabled && !r->IsHeld() && !r->IsResting(); }; auto rests = [](GameObject* o) { auto* r = o->Get<Rigidbody>(); return r && r->IsResting(); };
        if ((rests(a) || rests(b)) && !moves(a) && !moves(b) && a->IsActiveInHierarchy() && b->IsActiveInHierarchy()) { now.insert(key); continue; }      // nobody looked, and nothing has changed
        triggers.erase(key);
        for (auto [self, other] : { std::pair(a, b), std::pair(b, a) })
            for (size_t i = 0; i < self->components.size(); i++) if (self->components[i]->enabled && !self->destroyed && !other->destroyed) { if (trigger) self->components[i]->OnTriggerEnd(scene, *other); else self->components[i]->OnCollisionEnd(scene, *other); }
    }
    touching = std::move(now); scene.impact = {};
    for (uint64_t id : snapped) if (auto* o = scene.Find(id); o && !o->destroyed) Scripts::Send(scene, *o, "on_joint_break", Json::MakeArray());
}

void Physics4D::Follow(Scene& scene, float dt) {
    for (auto& [id, p] : places) {
        p.vel = {}; p.ang = {}; auto* o = scene.Find(id); if (!o || dt < 1e-4f) continue;
        p.vel = (o->WorldPosition() - p.pos) / dt; if (Length(p.vel) > 60) { p.vel = {}; continue; }      // put somewhere else rather than moved
        Mat4 r = o->WorldRotation() * Transpose(p.rot); p.ang = FromMatrix(r) * (1 / dt); for (float& x : p.ang.b) if (std::fabs(x) < 1e-3f) x = 0;
    }
}
void Physics4D::Remember(Scene& scene) {
    for (auto& [id, p] : places) p.seen = false;
    scene.ForEach([&](GameObject& o) { auto* c = o.Get<Collider>(); if (!c || !c->enabled || !o.IsActiveInHierarchy()) return; auto* rb = o.Get<Rigidbody>(); if (rb && rb->enabled && !rb->IsHeld()) return; places[o.id] = { o.WorldPosition(), o.WorldRotation() }; });
    for (auto i = places.begin(); i != places.end();) i = i->second.seen ? std::next(i) : places.erase(i);
}
void Physics4D::Update(Scene& scene, float dt) {
    scene.MakeCurrent();
    if (scene.hold) { accumulator = 0; places.clear(); scene.FlushDestroyed(); return; }
    if (scene.IsStopped()) { Remember(scene); scene.FlushDestroyed(); return; }
    const float own = scene.Scaled(dt), rate = dt > 0 ? own / dt : 1, slow = std::min(rate, 1.0f), fast = std::max(rate, 1.0f);      // slow motion takes as many steps as ever, but smaller ones, so that it stays smooth
    accumulator = std::min(accumulator + dt * fast, 0.1f * fast);   // drop time instead of spiralling when frames are slow
    Follow(scene, own); while (accumulator >= kStep) { Step(scene, kStep * slow); accumulator -= kStep; } Remember(scene);
    scene.FlushDestroyed();
}

// ---------------------------------------------------------------- queries

namespace {
std::function<bool(GameObject&)> Wanted(const QueryFilter& f) {
    return [&f](GameObject& o) {
        for (auto* i : f.ignore) if (&o == i || o.IsDescendantOf(i)) return false;
        auto* c = o.Get<Collider>(); return c && (f.triggers || !c->isTrigger) && (f.layers.empty() || Collider::Listed(f.layers, c->layer)) && (f.notLayers.empty() || !Collider::Listed(f.notLayers, c->layer)) && !(f.as && f.as->Passes(*c));
    };
}
Body Ball(const Vec4& p, float radius) {
    Body b{}; b.shape = Collider::Hypersphere; b.pos = p; b.radius = b.bound = radius;
    b.convex.shape = PointShape(); b.convex.origin = p; b.convex.radius = radius; return b;
}
bool Hit(Body a, Body b) { if (Reaches(a, b)) a = Shifted(a, Meet(a, b)); Body *pa = &a, *pb = &b; std::vector<Manifold> m; return Collide(pa, pb, m); }

// Steepest slope of the terrain formula, for steps that cannot jump through a hill.
float TerrainSlope() {
    static const float s = [] {
        float r = 0, e = 0.004f; const int n = 40;
        for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) for (int k = 0; k < n; k++) {
            float x = (i + 0.5f) / n - 0.5f, z = (j + 0.5f) / n - 0.5f, w = (k + 0.5f) / n - 0.5f, h = TerrainHeight(x, z, w);
            Vec4 g((TerrainHeight(x + e, z, w) - h) / e, 0, (TerrainHeight(x, z + e, w) - h) / e, (TerrainHeight(x, z, w + e) - h) / e); r = std::max(r, Length(g));
        }
        return r * 1.15f;
    }();
    return s;
}
bool RayTerrain(const Body& t, const Vec4& from, const Vec4& dir, float maxDistance, float radius, RayHit& hit) {
    auto TerrainHeight = [&](float x, float z, float w) { return HeightOf(t, x, z, w); };
    Vec4 s = t.half, a = from - t.pos; float t0 = 0, t1 = maxDistance, e = 1e-3f;
    for (int i : { 0, 2, 3 }) {                 // the part above the terrain's footprint
        float h = std::fabs(s[i]) / 2;
        if (std::fabs(dir[i]) < 1e-9f) { if (std::fabs(a[i]) > h) return false; continue; }
        float u = (-h - a[i]) / dir[i], v = (h - a[i]) / dir[i]; t0 = std::max(t0, std::min(u, v)); t1 = std::min(t1, std::max(u, v));
    }
    auto normal = [&](const Vec4& p) {
        float x = p.x / s.x, z = p.z / s.z, w = p.w / s.w, h = TerrainHeight(x, z, w);
        return Normalize(Vec4(-(TerrainHeight(x + e, z, w) - h) * s.y / (e * s.x), 1, -(TerrainHeight(x, z + e, w) - h) * s.y / (e * s.z), -(TerrainHeight(x, z, w + e) - h) * s.y / (e * s.w)));
    };
    auto gap = [&](float d) { Vec4 p = a + dir * d; float g = p.y - TerrainHeight(p.x / s.x, p.z / s.z, p.w / s.w) * s.y; return radius > 0 ? g * normal(p).y - radius : g; };
    float slope = (t.ground ? t.ground->slope : TerrainSlope()) * std::fabs(s.y) / std::max(1e-3f, std::min({ std::fabs(s.x), std::fabs(s.z), std::fabs(s.w) })), d = t0, g = 0, before = t0; bool above = false;
    for (int i = 0; i < 20000 && d <= t1; i++) {
        g = gap(d);
        if (g <= 0 && above) {
            float lo = before, hi = d; for (int k = 0; k < 24; k++) { float m = (lo + hi) / 2; (gap(m) > 0 ? lo : hi) = m; }
            hit.distance = lo; hit.normal = normal(a + dir * lo); hit.point = from + dir * lo - hit.normal * radius; return true;
        }
        above |= g > 0; before = d; if (d >= t1) break;
        d = std::min(t1, d + std::max(0.01f, std::fabs(g) / (1 + slope)));
    }
    return false;
}
bool RayBody(const Body& b, const Vec4& from, const Vec4& dir, float maxDistance, float radius, RayHit& hit) {
    if (b.shape == Collider::Terrain) return RayTerrain(b, from, dir, maxDistance, radius, hit);
    if (b.shape == Collider::Plane) {
        const Vec4 n = UpOf(b); const float high = Dot(from - b.pos, n) - radius, down = -Dot(dir, n); if (high < 0 || down < 1e-7f || high > maxDistance * down) return false;
        hit.distance = high / down; hit.normal = n; hit.point = from + dir * hit.distance - n * radius; return true;
    }
    if (b.set) {                                // the nearest part, unless the start is inside one
        bool any = false; const Body start = Ball(from, std::max(radius, 1e-4f));
        const Mat4 in = Transpose(b.convex.rot); const Vec4 at = in * (from - b.convex.origin), way = in * dir, s = b.convex.scale; const float wide = std::max(radius, 1e-4f) + b.convex.radius + 1e-3f; std::vector<int> close;
        b.set->Near([&](const Vec4& l, const Vec4& h) { float t0 = 0, t1 = maxDistance; for (int i = 0; i < 4; i++) { const float x = l[i] * s[i], y = h[i] * s[i], lo = std::min(x, y) - wide, hi = std::max(x, y) + wide; if (std::fabs(way[i]) < 1e-9f) { if (at[i] < lo || at[i] > hi) return false; continue; } float a = (lo - at[i]) / way[i], c = (hi - at[i]) / way[i]; if (a > c) std::swap(a, c); t0 = std::max(t0, a); t1 = std::min(t1, c); if (t0 > t1) return false; } return true; }, close);
        for (int k : close) { const auto& q = b.set->parts[k]; Body p = PartOf(b, q); if (Length(p.pos - from) < p.bound + start.radius && Hit(start, p)) return false; RayHit h = hit; if (RayBody(p, from, dir, any ? hit.distance : maxDistance, radius, h)) { hit = h; any = true; } }
        return any;
    }
    Vec4 c = b.pos - from; float along = Dot(c, dir), reach = b.bound + radius, away = Dot(c, c) - along * along;
    if (away > reach * reach || along < -reach || along > maxDistance + reach) return false;
    if (b.shape == Collider::Hypersphere) {
        float q = reach * reach - away; if (q < 0) return false;
        float t = along - std::sqrt(q); if (t < 0 || t > maxDistance) return false;
        hit.distance = t; hit.normal = Normalize(from + dir * t - b.pos); hit.point = b.pos + hit.normal * b.radius; return true;
    }
    if (radius <= 0 && !(b.shape == Collider::Convex && b.convex.shape->planes.empty() && b.convex.shape->kind == ConvexShape::Polytope)) {
        float t0, t1; if (!RaycastConvex(b.convex, from, dir, t0, t1, hit.normal) || t0 < 0 || t0 > maxDistance) return false;
        hit.distance = t0; hit.point = from + dir * t0; return true;
    }
    // Sweep a ball: jump to the plane across the shortest gap, again and again. That never passes through the shape.
    std::vector<ConvexContact> contacts; float t = 0, depth; Vec4 n, last;
    for (int i = 0; i < 100; i++) {
        Vec4 p = from + dir * t; Body ball = Ball(p, radius);
        if (CollideConvex(ball.convex, b.convex, n, depth, contacts, true)) { if (i == 0) return false; last = n; break; }
        float gap = -Dot(ConvexSupport(b.convex, -n) - p, -n) - radius, speed = Dot(dir, n); last = n;
        if (speed <= 1e-6f) return false;
        t += std::max(gap / speed, 1e-5f); if (t > maxDistance) return false;
        if (gap < 1e-5f) break;
    }
    hit.distance = t; hit.normal = -last; hit.point = from + dir * t + last * radius; return true;
}
std::vector<GameObject*> Overlaps(const Scene& scene, const Body& probe, const std::function<bool(GameObject&)>& wanted) {
    std::vector<GameObject*> r; for (auto& b : Gather(scene, wanted)) if (Hit(probe, b)) r.push_back(b.go); return r;
}
// Shots meet the surface itself once there are holes in an object. Its Collider is only roughly like that, and would stop them where there is nothing to be seen.
bool RayThing(const Body& b, const Body& there, const Vec4& from, const Vec4& dir, float maxDistance, float radius, RayHit& hit) {
    auto* own = radius <= 0 && b.go ? b.go->Get<MeshRenderer>() : nullptr; if (!own || !own->carvedSet) return RayBody(there, from, dir, maxDistance, radius, hit);
    bool exact = false, any = false; float nearest = maxDistance; const Vec4 start = from - (there.pos - b.pos); auto look = [&](GameObject& o) { auto* r = o.Get<MeshRenderer>(); if (!r || !r->carved || !r->carved->tree) return; exact = true; const Affine4 in = Inverse(o.World()); Vec4 n; if (MeetsMesh(*r->carved, in.Point(start), in.m * dir, nearest, n)) { any = true; n = Normalize(Transpose(in.m) * n); hit.normal = Dot(n, dir) > 0 ? -n : n; } };
    look(*b.go); for (auto& c : b.go->children) look(*c); if (!exact) return RayBody(there, from, dir, maxDistance, radius, hit); if (any) { hit.distance = nearest; hit.point = from + dir * nearest; } return any;
}
constexpr float kTouch = 0.01f;
Body Grown(Body b) {
    b.bound += kTouch; b.convex.radius += kTouch;
    if (b.shape == Collider::Hypersphere) b.radius += kTouch; else if (b.shape == Collider::Hyperbox) b.half += Vec4(1, 1, 1, 1) * kTouch;
    return b;
}
bool Near(const Body& a, Body b) {
    if (Endless(a) || Endless(b)) {      // it only looks at points: sink the other one a little
        Body x = Endless(a) ? b : a, t = Endless(a) ? a : b; const Vec4 in = UpOf(t) * kTouch; x.pos -= in; x.convex.origin -= in; return Hit(t, x);
    }
    return Hit(Grown(a), b);
}
}

std::vector<RayHit> RaycastAll(const Scene& scene, const Vec4& from, const Vec4& dir, float maxDistance, float radius, const QueryFilter& filter) {
    std::vector<RayHit> r; float l = Length(dir); if (!(l > 0)) return r;
    for (auto& b : Gather(scene, Wanted(filter))) { RayHit h; h.object = b.go; if (RayThing(b, Reaches(b, b) ? Shifted(b, Meet(b, Ball(from, std::max(radius, 1e-4f)))) : b, from, dir / l, maxDistance, radius, h)) r.push_back(h); }
    if (auto* space = EndlessSpace::Of(scene)) {            // on through the repetitions. The place of a hit is where the real object is hit
        const Vec4 d = dir / l, to = from + d * std::min(maxDistance, space->viewDistance); Vec4 low, high; for (int i = 0; i < 4; i++) { low[i] = std::min(from[i], to[i]) - space->size[i] * 0.1f - radius; high[i] = std::max(from[i], to[i]) + space->size[i] * 0.1f + radius; } low = space->Cell(low); high = space->Cell(high);
        std::vector<Body> all; for (float x = low.x; x <= high.x; x++) for (float y = low.y; y <= high.y; y++) for (float z = low.z; z <= high.z; z++) for (float w = low.w; w <= high.w; w++) {
            if (x == 0 && y == 0 && z == 0 && w == 0) continue; if (all.empty()) { all = Gather(scene, Wanted(filter)); if (all.empty()) return r; } const Vec4 start = from - space->Offset({ x, y, z, w });
            for (auto& b : all) {
                if (b.shape == Collider::Plane) continue; if ((b.shape == Collider::Terrain || b.shape == Collider::Hyperbox) && space->Larger(b.half * 2)) continue;
                const Body m = Reaches(b, b) ? Shifted(b, Meet(b, Ball(start, std::max(radius, 1e-4f)))) : b; const Vec4 away = m.pos - start; const float along = std::clamp(Dot(away, d), 0.0f, maxDistance); if (Length(away - d * along) > m.bound + radius) continue;
                RayHit h; h.object = b.go; if (RayThing(b, m, start, d, std::min(maxDistance, space->viewDistance), radius, h)) r.push_back(h);
            }
        }
    }
    std::sort(r.begin(), r.end(), [](auto& a, auto& b) { return a.distance < b.distance; }); return r;
}
bool RaycastTerrain(const GameObject& o, const Vec4& from, const Vec4& dir, float maxDistance, RayHit& hit) {
    auto* mr = o.Get<MeshRenderer>(); if (!mr) return false; Body b{ const_cast<GameObject*>(&o), nullptr, nullptr }; b.shape = Collider::Terrain; if (Terrains::Is(mr->mesh) && !(b.ground = Terrains::Find(Terrains::NameOf(mr->mesh)))) return false;
    const Affine4 w = o.World(); b.pos = w.t; for (int i = 0; i < 4; i++) b.half[i] = Length(w.m.Col(i)); if (!RayTerrain(b, from, dir, maxDistance, 0, hit)) return false; hit.object = b.go; return true;
}
bool Raycast(const Scene& scene, const Vec4& from, const Vec4& dir, float maxDistance, RayHit& hit, float radius, const QueryFilter& filter) {
    auto all = RaycastAll(scene, from, dir, maxDistance, radius, filter); if (all.empty()) return false;
    hit = all[0]; return true;
}
std::vector<GameObject*> OverlapSphere(const Scene& scene, const Vec4& c, float radius, const QueryFilter& filter) { return Overlaps(scene, Ball(c, radius), Wanted(filter)); }
std::vector<GameObject*> OverlapBox(const Scene& scene, const Vec4& c, const Vec4& size, const Mat4& rotation, const QueryFilter& filter) {
    Body b{}; b.shape = Collider::Hyperbox; b.pos = c; b.rot = rotation; for (int i = 0; i < 4; i++) b.half[i] = std::max(0.001f, std::fabs(size[i]) / 2); b.bound = Length(b.half);
    b.convex.shape = GetConvexShape("Tesseract"); b.convex.origin = c; b.convex.rot = rotation; b.convex.scale = b.half * 2;
    return Overlaps(scene, b, Wanted(filter));
}
std::vector<GameObject*> Touching(const Scene& scene, const GameObject& o) {
    std::vector<GameObject*> r; auto all = Gather(scene);
    for (auto& a : all) if (a.go == &o) { for (auto& b : all) if (b.go != &o && !Ignore(a, b) && Near(a, b)) r.push_back(b.go); break; }
    return r;
}
bool AreTouching(const Scene& scene, const GameObject& a, const GameObject& b) {
    if (&a == &b) return false;
    auto two = Gather(scene, [&](GameObject& o) { return &o == &a || &o == &b; }); return two.size() == 2 && !Ignore(two[0], two[1]) && Near(two[0], two[1]);
}

struct CollisionSpace::Data {
    std::vector<Body> all; std::vector<const Body*> near4;
    static bool Reached(const Body& b, const Vec4& p, float r) { const Vec4 d = b.pos - p; const float l = b.bound + r + std::max(std::fabs(b.wholeFrom), std::fabs(b.wholeTo)); return Endless(b) || Dot(d, d) < l * l; }
    bool Ray(const Vec4& from, const Vec4& dir, float l, float radius, RayHit& hit) const {
        bool any = false; for (auto* b : near4) if (Reached(*b, from + dir * (l / 2), l / 2 + radius)) { RayHit h; if (RayBody(Reaches(*b, *b) ? Shifted(*b, Meet(*b, Ball(from, std::max(radius, 1e-4f)))) : *b, from, dir, any ? hit.distance : l, radius, h)) { hit = h; hit.object = b->go; any = true; } } return any;
    }
};
CollisionSpace::CollisionSpace(const Scene& scene, const QueryFilter& filter, bool moving) : d(std::make_unique<Data>()) {
    d->all = Gather(scene, Wanted(filter)); if (!moving) d->all.erase(std::remove_if(d->all.begin(), d->all.end(), [](const Body& b) { return b.Dynamic() || (b.rb && b.rb->remote); }), d->all.end()); for (auto& b : d->all) d->near4.push_back(&b);
}
CollisionSpace::~CollisionSpace() = default;
void CollisionSpace::Around(const Vec4& p, float reach) { d->near4.clear(); for (auto& b : d->all) if (Data::Reached(b, p, reach)) d->near4.push_back(&b); }
bool CollisionSpace::Clear(const Vec4& p, float radius) const { const Body ball = Ball(p, radius); for (auto* b : d->near4) if (Data::Reached(*b, p, radius) && Hit(ball, *b)) return false; return true; }
bool CollisionSpace::Free(const Vec4& from, const Vec4& to, float radius) const {
    const Vec4 way = to - from; const float l = Length(way); if (l < 1e-6f) return true; const Vec4 dir = way / l, mid = from + way / 2; RayHit h;
    for (auto* b : d->near4) {
        if (!Data::Reached(*b, mid, l / 2 + radius)) continue;
        if (b->shape == Collider::Hyperbox && !Reaches(*b, *b)) {      // the usual case, without the general method: the distance to a box is known, so go that far and look again
            const Mat4 in = Transpose(b->rot); const Vec4 p = in * (from - b->pos), v = in * dir; auto gap = [&](float t) { float s = 0; for (int i = 0; i < 4; i++) { const float x = std::fabs(p[i] + v[i] * t) - b->half[i]; if (x > 0) s += x * x; } return std::sqrt(s) - radius; };
            if (gap(l / 2) > l / 2) continue; float t = 0; if (gap(0) < 0) continue; bool hit = false; for (int i = 0; i < 64 && t <= l; i++) { const float g = gap(t); if (g < 1e-4f) { hit = gap(t + 1e-3f) < g; if (hit) break; } t += std::max(g, 1e-3f); } if (hit) return false; continue;
        }
        if (RayBody(Reaches(*b, *b) ? Shifted(*b, Meet(*b, Ball(from, std::max(radius, 1e-4f)))) : *b, from, dir, l, radius, h)) return false;
    }
    return true;
}
bool CollisionSpace::Blocked(const Vec4& from, const Vec4& to, const GameObject* a, const GameObject* b, const Vec4* inside) const {
    const Vec4 way = to - from; const float l = Length(way); if (l < 1e-4f) return false; const Vec4 dir = way / l, mid = from + way / 2; const Body end = Ball(inside ? *inside : to, 1e-4f);
    for (auto* q : d->near4) {
        if (!Data::Reached(*q, mid, l / 2)) continue; if (q->go && ((a && (q->go == a || q->go->IsDescendantOf(a))) || (b && (q->go == b || q->go->IsDescendantOf(b))))) continue;
        RayHit h; if (RayBody(Reaches(*q, *q) ? Shifted(*q, Meet(*q, Ball(from, 1e-4f))) : *q, from, dir, l, 0, h) && !Hit(end, *q)) return true;
    }
    return false;
}
bool CollisionSpace::Below(const Vec4& from, const Vec4& down, float distance, RayHit& hit) const { return d->Ray(from, down, distance, 0, hit); }
