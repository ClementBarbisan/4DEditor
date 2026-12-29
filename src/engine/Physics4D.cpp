#include "Physics4D.h"
#include "Convex4D.h"
#include "Mesh4D.h"
#include <functional>

namespace {
constexpr float kStep = 1.0f / 120.0f;

struct Body {
    GameObject* go; Collider* col; Rigidbody* rb;
    int shape = Collider::Hyperbox;            // Convex falls back to Hypersphere when the mesh is not convex
    Vec4 pos; Mat4 rot; Vec4 half; float radius = 0, bound = 0;   // pos is the centre of mass
    ConvexInstance convex; const ConvexSet* set = nullptr; Vec4 com;           // com: centre of mass relative to the object, in its axes
    float invMass = 0; Bivec invInertia;       // per plane, in the body frame
    Vec4 vel; Bivec ang; Vec4 push, moved; Bivec turned;   // moved, turned: the part of the speed that comes from a script, which has already changed the position
    float wholeFrom = 0, wholeTo = 0;          // see GameObject::whole
    float inner = 0; Vec4 core;                // a ball of this radius around core is inside the shape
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
    Vec4 VelocityAt(const Vec4& r) const { return vel + Spin(ang, r); }
};

struct Contact { Vec4 p; float depth; };
struct Manifold { Vec4 n; std::vector<Contact> c; };   // n points from a to b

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
    int best = 0; float gap = 1e30f;           // centre inside the box: leave through the nearest cell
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
    if (m.c.empty()) {                          // crossing faces with no edge inside: use the overlap centre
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

// The terrain supports position and scale; rotation is ignored.
bool TerrainContact(const Body& t, const Body& b, Manifold& m) {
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

// One convex part of an object that has several, as a body of its own.
Body PartOf(const Body& b, const ConvexSet::Part& q) {
    Body p = b; const Vec4 s = b.convex.scale; p.set = nullptr; p.shape = Collider::Convex; p.convex.shape = &q.shape; p.convex.radius = b.convex.radius + q.round * (s.x + s.y + s.z + s.w) / 4;
    p.pos = b.convex.origin + b.rot * (q.centre * s); p.bound = q.reach * std::max({ s.x, s.y, s.z, s.w }) + b.convex.radius; return p;
}

bool Collide(Body*& a, Body*& b, Manifold& m) {
    // Order the pair so that each combination needs one routine.
    auto rank = [](Body* x) { return x->shape == Collider::Terrain ? 0 : x->shape == Collider::Hyperbox ? 1 : x->shape == Collider::Convex ? 2 : 3; };
    if (rank(a) > rank(b)) std::swap(a, b);
    int ra = rank(a), rb = rank(b);
    if (ra == 0) return rb != 0 && TerrainContact(*a, *b, m);
    Vec4 d = b->pos - a->pos; float r = a->bound + b->bound;
    if (Dot(d, d) > r * r) return false;
    if (ra == 2 || rb == 2) {
        std::vector<ConvexContact> c; float depth;
        if (!CollideConvex(a->convex, b->convex, m.n, depth, c)) return false;
        for (auto& k : c) m.c.push_back({ k.p, k.depth });
        Reduce(m);
        return true;
    }
    if (ra == 1) return rb == 1 ? BoxBox(*a, *b, m) : BoxSphere(*a, *b, m);
    return SphereSphere(*a, *b, m);
}

// All the ways in which two objects touch: one for convex objects, one for each touching pair of parts otherwise.
bool Collide(Body*& a, Body*& b, std::vector<Manifold>& all) {
    auto rank = [](Body* x) { return x->shape == Collider::Terrain ? 0 : x->shape == Collider::Hyperbox ? 1 : x->shape == Collider::Convex ? 2 : 3; };
    if (rank(a) > rank(b)) std::swap(a, b);
    if (!a->set && !b->set) { Manifold m; if (!Collide(a, b, m)) return false; all.push_back(std::move(m)); return true; }
    if (Dot(b->pos - a->pos, b->pos - a->pos) > (a->bound + b->bound) * (a->bound + b->bound)) return false;
    auto parts = [](const Body& x, const Body& other) {
        std::vector<Body> r; if (!x.set) { r.push_back(x); return r; }
        for (auto& q : x.set->parts) { Body p = PartOf(x, q); Vec4 d = p.pos - other.pos; const float reach = p.bound + other.bound; if (Dot(d, d) <= reach * reach) r.push_back(p); } return r;
    };
    auto pa = parts(*a, *b), pb = parts(*b, *a);
    for (auto& x : pa) for (auto& y : pb) {
        if (x.shape != Collider::Terrain && Dot(y.pos - x.pos, y.pos - x.pos) > (x.bound + y.bound) * (x.bound + y.bound)) continue;
        Body *p = &x, *q = &y; Manifold m; if (Collide(p, q, m)) all.push_back(std::move(m));
    }
    return !all.empty();
}

// Objects that are seen whole are moved along W within their range to meet the other one. If the larger one is seen whole, the smaller one
// meets its middle, as the eye does. A small one on a larger floor moves only as far as needed to be above it.
float HalfW(const Body& b) {
    if (b.shape == Collider::Hypersphere) return b.radius; if (b.shape == Collider::Terrain) return std::fabs(b.half.w) / 2; if (b.shape == Collider::Hyperbox) return Extent(b, Axis(3)); if (b.set) return b.bound;
    return (ConvexSupport(b.convex, Axis(3)).w - ConvexSupport(b.convex, -Axis(3)).w) / 2;
}
bool Reaches(const Body& a, const Body& b) { return a.wholeFrom != 0 || a.wholeTo != 0 || b.wholeFrom != 0 || b.wholeTo != 0; }
float Meet(const Body& a, const Body& b) {
    const float ha = HalfW(a), hb = HalfW(b); auto whole = [](const Body& x) { return x.wholeFrom != 0 || x.wholeTo != 0; };
    const float room = whole(ha > hb - 1e-4f ? a : b) || (std::fabs(ha - hb) < 1e-4f) ? 0 : std::fabs(ha - hb);
    return std::clamp(std::clamp(a.pos.w, b.pos.w - room, b.pos.w + room) - a.pos.w, a.wholeFrom - b.wholeTo, a.wholeTo - b.wholeFrom);
}
Body Shifted(Body b, float w) { b.pos.w += w; b.convex.origin.w += w; b.core.w += w; return b; }

std::vector<Body> Gather(const Scene& scene, const std::function<bool(GameObject&)>& wanted = nullptr) {
    std::vector<Body> bodies;
    scene.ForEach([&](GameObject& o) {
        if (wanted && !wanted(o)) return;
        auto* col = o.Get<Collider>();
        if (!col || !col->enabled || !o.ActiveInHierarchy()) return;
        auto* rb = o.Get<Rigidbody>();
        if (rb && !rb->enabled) rb = nullptr;
        Body b{ &o, col, rb };
        Affine4 w = o.World();
        b.pos = w.t; b.rot = o.WorldRotation();
        Vec4 s; for (int i = 0; i < 4; i++) s[i] = Length(w.m.Col(i));
        b.shape = col->shape;
        const ConvexShape* cs = nullptr; const ConvexSet* set = nullptr;
        if (b.shape == Collider::Convex) {
            auto* mr = o.Get<MeshRenderer>(); cs = mr ? GetConvexShape(mr->mesh) : nullptr;
            if (!cs) set = mr ? GetConvexSet(mr->mesh) : nullptr; if (!cs && !set) b.shape = Collider::Hypersphere;
        }
        if (b.shape == Collider::Terrain) { b.half = s; b.bound = 1e9f; rb = nullptr; b.rb = nullptr; }
        else if (set) {
            for (int i = 0; i < 4; i++) s[i] = std::max(0.001f, std::fabs(col->size[i] * s[i]));
            b.set = set; b.convex.origin = w.t; b.convex.rot = b.rot; b.convex.scale = s; b.com = set->centroid * s; b.pos = w.t + b.rot * b.com;
            b.bound = set->bound * std::max({ s.x, s.y, s.z, s.w }) + Length(b.com); auto& q = set->parts[0]; b.inner = 0.5f * q.inner * std::min({ s.x, s.y, s.z, s.w }); b.core = w.t + b.rot * (q.centre * s);
        }
        else if (cs) {
            for (int i = 0; i < 4; i++) s[i] = std::max(0.001f, std::fabs(col->size[i] * s[i]));
            b.convex.shape = cs; b.convex.origin = w.t; b.convex.rot = b.rot; b.convex.scale = s;
            b.com = cs->centroid * s; b.pos = w.t + b.rot * b.com;
            b.bound = cs->bound * std::max({ s.x, s.y, s.z, s.w }) + Length(b.com); const Vec4 e = GetMesh(o.Get<MeshRenderer>()->mesh)->halfExtent * s; b.inner = 0.2f * std::min({ e.x, e.y, e.z, e.w });
        }
        else if (b.shape == Collider::Hypersphere) b.radius = b.bound = col->radius * std::max({ s.x, s.y, s.z, s.w });
        else { for (int i = 0; i < 4; i++) b.half[i] = std::max(0.001f, std::fabs(col->size[i] * s[i]) / 2); b.bound = Length(b.half); }
        if (b.shape == Collider::Hypersphere) b.inner = b.radius * 0.5f; else if (b.shape == Collider::Hyperbox) b.inner = 0.5f * std::min({ b.half.x, b.half.y, b.half.z, b.half.w });
        if (!set) b.core = b.pos;
        if (b.shape == Collider::Hypersphere) { b.convex.shape = PointShape(); b.convex.origin = b.pos; b.convex.radius = b.radius; }
        else if (b.shape == Collider::Hyperbox) { b.convex.shape = GetConvexShape("Tesseract"); b.convex.origin = b.pos; b.convex.rot = b.rot; b.convex.scale = b.half * 2; }
        if (auto* w4 = o.WholeSource()) { b.wholeFrom = w4->wholeFrom; b.wholeTo = std::max(w4->wholeFrom, w4->wholeTo); }
        if (rb) {
            b.vel = rb->velocity; b.ang = rb->angular;
            if (!rb->Held()) {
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
    return bodies;
}

bool RayBody(const Body& b, const Vec4& from, const Vec4& dir, float maxDistance, float radius, RayHit& hit);

// How much of the way in this step a body can go before its core meets something. Slower ones cannot skip anything.
// Objects of several parts have a core in each, so that all of them stay on their side of a wall.
float FreeWay(const Body& b, const std::vector<Body>& all, float h) {
    float free = 1; std::vector<std::pair<Vec4, float>> cores; const Vec4& s = b.convex.scale;
    if (b.set) for (auto& q : b.set->parts) cores.push_back({ b.convex.origin + b.convex.rot * (q.centre * s), 0.5f * q.inner * std::min({ s.x, s.y, s.z, s.w }) }); else cores.push_back({ b.core, b.inner });
    float least = 1e9f; for (auto& c : cores) least = std::min(least, c.second);
    for (auto& real : all) {
        if (&real == &b || real.col->isTrigger) continue; Body near4; if (Reaches(real, b)) near4 = Shifted(real, Meet(real, b)); const Body& o = Reaches(real, b) ? near4 : real; const Vec4 way = (b.vel - o.vel + o.moved) * h; const float l = Length(way); if (l <= least || (o.shape != Collider::Terrain && Length(o.pos - b.pos) > b.bound + o.bound + l)) continue;
        for (auto& [at, inner] : cores) { if (l <= inner) continue;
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
}

void Physics4D::Step(Scene& scene, float h) {
    std::vector<Body> bodies = Gather(scene);
    bodyCount = (int)bodies.size();
    for (auto& b : bodies) if (b.rb) b.rb->grounded = false;
    for (auto& b : bodies) if (!b.Dynamic()) if (auto f = places.find(b.go->id); f != places.end()) { b.moved = f->second.vel; b.turned = f->second.ang; b.vel += b.moved; b.ang = b.ang + b.turned; }
    for (auto& b : bodies) if (b.Dynamic()) {
        b.vel += scene.env.gravity * (b.rb->gravityScale * h);
        b.vel *= 1 / (1 + h * b.rb->linearDamping);
        b.ang = b.ang * (1 / (1 + h * b.rb->angularDamping));
        b.slowW = std::min(b.vel.w, 0.0f); b.fastW = std::max(b.vel.w, 0.0f);
    }

    std::vector<Constraint> cons;
    std::vector<std::pair<Body*, Body*>> hits;
    for (size_t i = 0; i < bodies.size(); i++) for (size_t j = i + 1; j < bodies.size(); j++) {
        Body *a = &bodies[i], *b = &bodies[j];
        bool triggerPair = a->col->isTrigger || b->col->isTrigger;
        if (!a->Dynamic() && !b->Dynamic() && !(triggerPair && (a->rb || b->rb))) continue;
        std::vector<Manifold> all; Body moved; const Body *at = a, *bt = b;      // at, bt: where they are for each other
        if (Reaches(*a, *b)) {
            moved = Shifted(*a, Meet(*a, *b)); Body *p = &moved, *q = b; if (!Collide(p, q, all)) continue;
            if (p != &moved) { std::swap(a, b); at = a; bt = &moved; } else at = &moved;
        }
        else { if (!Collide(a, b, all)) continue; at = a; bt = b; }
        hits.push_back({ a, b });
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
            k.normal = MakeRow(*at, *bt, c.p, m.n, sa, sb);
            float approach = -RelativeSpeed(*a, *b, k.normal);
            float bounce = std::max(a->col->bounciness, b->col->bounciness);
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
    contactCount = (int)cons.size();
    for (int it = 0; it < 12; it++) for (auto& c : cons) {
        for (auto& t : c.tangent) { float f = c.friction * c.normal.impulse; Solve(*c.a, *c.b, t, -f, f); }
        Solve(*c.a, *c.b, c.normal, 0, 1e30f);
    }

    std::vector<float> way(bodies.size(), 1.0f); for (size_t i = 0; i < bodies.size(); i++) if (bodies[i].Dynamic() && !bodies[i].col->isTrigger) way[i] = FreeWay(bodies[i], bodies, h);
    for (auto& b : bodies) if (b.rb) {
        Mat4 rot = b.rot; b.vel -= b.moved; b.ang = b.ang + b.turned * -1.0f;
        if (!b.rb->freezeRotation && Dot(b.ang, b.ang) > 1e-10f) {
            Mat4 w = ToMatrix(b.ang * h), w2 = w * w, r;   // second order exponential of the angular step
            for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) r[i][j] += w[i][j] + 0.5f * w2[i][j];
            rot = Orthonormalize(r * b.rot);
            b.go->SetWorldRotation(rot);
        }
        b.go->SetWorldPosition(b.pos + b.vel * (h * way[&b - bodies.data()]) + b.push - rot * b.com);
        if (b.Dynamic()) { b.rb->velocity = b.vel; b.rb->angular = b.ang; }
    }

    std::set<std::pair<uint64_t, uint64_t>> now;
    for (auto& [a, b] : hits) {
        auto key = std::minmax(a->go->id, b->go->id);
        now.insert(key);
        if (touching.count(key)) continue;
        for (auto [self, other] : { std::pair(a, b), std::pair(b, a) })
            for (size_t i = 0; i < self->go->components.size(); i++) {
                auto* c = self->go->components[i].get();
                if (c->enabled && !self->go->destroyed && !other->go->destroyed) c->OnCollision(scene, *other->go);
            }
    }
    for (auto& key : touching) if (!now.count(key)) {
        GameObject *a = scene.Find(key.first), *b = scene.Find(key.second);
        if (!a || !b) continue;
        for (auto [self, other] : { std::pair(a, b), std::pair(b, a) })
            for (size_t i = 0; i < self->components.size(); i++) if (self->components[i]->enabled && !self->destroyed && !other->destroyed) self->components[i]->OnCollisionExit(scene, *other);
    }
    touching = std::move(now);
}

void Physics4D::Follow(Scene& scene, float dt) {
    for (auto& [id, p] : places) {
        p.vel = {}; p.ang = {}; auto* o = scene.Find(id); if (!o || dt < 1e-4f) continue;
        p.vel = (o->World().t - p.pos) / dt; if (Length(p.vel) > 60) { p.vel = {}; continue; }      // put somewhere else rather than moved
        Mat4 r = o->WorldRotation() * Transpose(p.rot); p.ang = FromMatrix(r) * (1 / dt); for (float& x : p.ang.b) if (std::fabs(x) < 1e-3f) x = 0;
    }
}
void Physics4D::Remember(Scene& scene) {
    for (auto& [id, p] : places) p.seen = false;
    scene.ForEach([&](GameObject& o) { auto* c = o.Get<Collider>(); if (!c || !c->enabled || !o.ActiveInHierarchy()) return; auto* rb = o.Get<Rigidbody>(); if (rb && rb->enabled && !rb->Held()) return; places[o.id] = { o.World().t, o.WorldRotation() }; });
    for (auto i = places.begin(); i != places.end();) i = i->second.seen ? std::next(i) : places.erase(i);
}
void Physics4D::Update(Scene& scene, float dt) {
    if (scene.hold) { accumulator = 0; places.clear(); scene.FlushDestroyed(); return; }
    accumulator = std::min(accumulator + dt, 0.1f);   // drop time instead of spiralling when frames are slow
    Follow(scene, dt); while (accumulator >= kStep) { Step(scene, kStep); accumulator -= kStep; } Remember(scene);
    scene.FlushDestroyed();
}

// ---------------------------------------------------------------- queries

namespace {
std::function<bool(GameObject&)> Wanted(const QueryFilter& f) {
    return [&f](GameObject& o) {
        for (auto* i : f.ignore) if (&o == i || o.IsDescendantOf(i)) return false;
        auto* c = o.Get<Collider>(); return c && (f.triggers || !c->isTrigger);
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
    float slope = TerrainSlope() * std::fabs(s.y) / std::max(1e-3f, std::min({ std::fabs(s.x), std::fabs(s.z), std::fabs(s.w) })), d = t0, g = 0, before = t0; bool above = false;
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
    if (b.set) {                                // the nearest part, unless the start is inside one
        bool any = false; const Body start = Ball(from, std::max(radius, 1e-4f));
        for (auto& q : b.set->parts) { Body p = PartOf(b, q); if (Length(p.pos - from) < p.bound + start.radius && Hit(start, p)) return false; RayHit h = hit; if (RayBody(p, from, dir, any ? hit.distance : maxDistance, radius, h)) { hit = h; any = true; } }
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
constexpr float kTouch = 0.01f;
Body Grown(Body b) {
    b.bound += kTouch; b.convex.radius += kTouch;
    if (b.shape == Collider::Hypersphere) b.radius += kTouch; else if (b.shape == Collider::Hyperbox) b.half += Vec4(1, 1, 1, 1) * kTouch;
    return b;
}
bool Near(const Body& a, Body b) {
    if (a.shape == Collider::Terrain || b.shape == Collider::Terrain) {      // terrain only looks at points: sink the other one a little
        Body x = a.shape == Collider::Terrain ? b : a, t = a.shape == Collider::Terrain ? a : b; x.pos.y -= kTouch; x.convex.origin.y -= kTouch; return Hit(t, x);
    }
    return Hit(Grown(a), b);
}
}

std::vector<RayHit> RaycastAll(const Scene& scene, const Vec4& from, const Vec4& dir, float maxDistance, float radius, const QueryFilter& filter) {
    std::vector<RayHit> r; float l = Length(dir); if (!(l > 0)) return r;
    for (auto& b : Gather(scene, Wanted(filter))) { RayHit h; h.object = b.go; if (RayBody(Reaches(b, b) ? Shifted(b, Meet(b, Ball(from, std::max(radius, 1e-4f)))) : b, from, dir / l, maxDistance, radius, h)) r.push_back(h); }
    std::sort(r.begin(), r.end(), [](auto& a, auto& b) { return a.distance < b.distance; }); return r;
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
    for (auto& a : all) if (a.go == &o) { for (auto& b : all) if (b.go != &o && Near(a, b)) r.push_back(b.go); break; }
    return r;
}
bool AreTouching(const Scene& scene, const GameObject& a, const GameObject& b) {
    if (&a == &b) return false;
    auto two = Gather(scene, [&](GameObject& o) { return &o == &a || &o == &b; }); return two.size() == 2 && Near(two[0], two[1]);
}
