#include "Navigation.h"
#include "Physics4D.h"
#include "Script.h"
#include <algorithm>
#include <cmath>
#include <queue>
#include <unordered_map>

REGISTER_COMPONENT(Navigator, "Scripts");

namespace {
struct Walker {
    CollisionSpace space; const PathOptions& o; Vec4 up; int high = 1; bool fly;
    Walker(const Scene& s, const PathOptions& o, const QueryFilter& f) : space(s, f), o(o), fly(o.fly) {
        const Vec4 g = s.env.gravity; for (int i = 0; i < 4; i++) if (std::fabs(g[i]) > std::fabs(g[high])) high = i; if (Dot(g, g) < 1e-6f) fly = true; up = Axis(high) * (g[high] > 0 ? -1.0f : 1.0f);
    }
    bool Ground(const Vec4& p, float above, float below, Vec4& at) const { RayHit h; if (!space.Below(p + up * above, -up, above + below, h) || Dot(h.normal, up) < 0.6f) return false; at = h.point; return true; }
    bool Room(const Vec4& a, const Vec4& b) const {
        if (fly) return space.Free(a, b, o.radius); const float low = o.step + o.radius + 0.03f, top = std::max(low, o.height - o.radius);
        return space.Free(a + up * low, b + up * low, o.radius) && (top - low < 0.05f || space.Free(a + up * top, b + up * top, o.radius));
    }
    // Goes from p by `way`, which is level for those who walk. p becomes where that ends.
    bool Go(Vec4& p, const Vec4& way) const {
        if (fly) { if (!Room(p, p + way)) return false; p += way; return true; }
        const int n = std::max(1, (int)std::ceil(Length(way) / std::max(o.step, 0.15f) - 0.01f)); Vec4 at = p;
        for (int i = 0; i < n; i++) { Vec4 to; if (!Ground(at + way / (float)n, o.step + 0.05f, o.step + 0.05f, to) || !Room(at, to)) return false; at = to; } p = at; return true;
    }
    Vec4 Level(const Vec4& v) const { return fly ? v : v - up * Dot(v, up); }
    bool Straight(const Vec4& a, const Vec4& b) const { Vec4 p = a; const Vec4 w = Level(b - a); return (Length(w) < 1e-4f || Go(p, w)) && std::fabs(Dot(p - b, up)) < o.step + 0.1f; }
};
constexpr float kEager = 1.3f;                  // above 1 it heads for the goal more directly. Corners are cut afterwards, so ways hardly get longer
struct Cell { int c[4]; bool operator==(const Cell& o) const { return c[0] == o.c[0] && c[1] == o.c[1] && c[2] == o.c[2] && c[3] == o.c[3]; } };
struct CellHash { size_t operator()(const Cell& a) const { size_t h = 1469598103u; for (int x : a.c) h = (h ^ (size_t)(x + 4096)) * 1099511u + (h >> 13); return h; } };
}

Path FindPath(const Scene& scene, const Vec4& from, const Vec4& to, const PathOptions& given) {
    PathOptions o = given; o.radius = std::max(o.radius, 0.01f); o.cell = std::clamp(o.cell, 0.1f, 100.0f); o.step = std::max(o.step, 0.0f); o.height = std::max(o.height, 2 * o.radius); QueryFilter f; f.ignore = o.ignore; f.as = o.as; Walker w(scene, o, f); Path r; r.points = { from };
    for (int i = 0; i < 4; i++) if (!std::isfinite(from[i]) || !std::isfinite(to[i])) return r;
    Vec4 start = from, goal = to; bool there = true; if (!w.fly) { if (!w.Ground(from, 0.05f, 50, start)) return r; there = w.Ground(to, 0.05f, 50, goal); }
    if (!o.alongW) { there &= std::fabs(goal.w - start.w) < o.radius; goal.w = start.w; } const Vec4 lift = from - start, end = w.fly ? to : goal + lift;
    if (there && w.Straight(start, goal)) { r.points.push_back(end); r.complete = true; return r; }       // often enough

    std::vector<Vec4> ways; int dims[4], n = 0; for (int i = 0; i < 4; i++) if ((w.fly || i != w.high) && (o.alongW || i != 3)) dims[n++] = i;
    std::vector<Cell> turns; for (int i = 0; i < n; i++) for (int a : { -1, 1 }) { Cell c{}; c.c[dims[i]] = a; turns.push_back(c); for (int k = i + 1; k < n; k++) for (int b : { -1, 1 }) { Cell d = c; d.c[dims[k]] = b; turns.push_back(d); } }
    struct Node { Vec4 at; Cell cell; float cost; int from; bool done = false; }; std::vector<Node> nodes; std::unordered_map<Cell, int, CellHash> index; using Entry = std::pair<float, int>; std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
    const float tall = std::max(o.step, 0.2f); auto key = [&](Cell c, const Vec4& p) { if (!w.fly) c.c[w.high] = (int)std::lround(Dot(p - start, w.up) / tall); return c; };
    nodes.push_back({ start, key(Cell{}, start), 0, -1 }); index[nodes[0].cell] = 0; open.push({ Length(goal - start), 0 }); int best = 0, last = -1; float closest = Length(goal - start);
    while (!open.empty() && r.looked < o.most) {
        const int i = open.top().second; open.pop(); if (nodes[i].done) continue; nodes[i].done = true; r.looked++; const Node at = nodes[i]; const float left = Length(goal - at.at);
        if (left < closest) { closest = left; best = i; }
        w.space.Around(at.at + w.up * (w.fly ? 0 : o.height / 2), o.cell * 1.5f + (w.fly ? o.radius : o.height + o.step) + 0.2f);
        if (there && left < o.cell * 1.5f && w.Straight(at.at, goal)) { last = i; break; }
        for (auto& t : turns) {
            Cell c = at.cell; Vec4 way; for (int k = 0; k < 4; k++) { c.c[k] += t.c[k]; way[k] = t.c[k] * o.cell; } if (w.fly) if (auto it = index.find(c); it != index.end() && nodes[it->second].done) continue;
            Vec4 p = at.at; if (!w.Go(p, way)) continue; c = key(c, p); const float cost = at.cost + Length(p - at.at); auto [it, fresh] = index.try_emplace(c, (int)nodes.size());
            if (fresh) nodes.push_back({ p, c, cost, i }); else { Node& old = nodes[it->second]; if (old.done || old.cost <= cost + 1e-4f) continue; old.at = p; old.cost = cost; old.from = i; } open.push({ cost + kEager * Length(goal - p), it->second });
        }
    }
    r.complete = last >= 0; std::vector<Vec4> all; for (int i = r.complete ? last : best; i >= 0; i = nodes[i].from) all.push_back(nodes[i].at); std::reverse(all.begin(), all.end()); if (r.complete) all.push_back(goal);
    w.space.Around(start, 1e6f); r.points.clear();       // corners that can be cut go away
    for (size_t i = 0; i < all.size();) { r.points.push_back(all[i] + lift); size_t k = i + 1; while (k + 1 < all.size() && w.Straight(all[i], all[k + 1])) k++; i = k; }
    if (r.complete) r.points.back() = end; r.points.front() = from; return r;
}

void Navigator::Reflect(Visitor& v) {
    static const char* const ways[] = { "Walk", "Fly" }; v.ObjectRef("Target", target); v.Float("Speed", speed, 0.05f, 0, 1000); v.Float("Stop Distance", stop, 0.05f, 0, 1000); v.Float("Notice Distance", notice, 0.1f, 0, 10000);
    v.Enum("Movement", movement, ways, 2); v.Bool("Along W", alongW); v.Bool("Turn", turn); v.Float("Radius", radius, 0.01f, 0.01f, 100); v.Float("Height", height, 0.02f, 0.02f, 100); v.Float("Step Height", step, 0.01f, 0, 10); v.Float("Cell Size", cell, 0.02f, 0.1f, 20);
}
void Navigator::Start(Scene&) { wait = (owner->id % 7) * 0.05f; last = owner->WorldPosition(); }       // not all in the same frame
void Navigator::GoTo(const Vec4& p) { aim = Place; place = p; path = {}; next = 0; wait = 0; arrived = told = false; going = true; }
void Navigator::GoTo(GameObject& o) { aim = Object; object = o.id; path = {}; next = 0; wait = 0; arrived = told = false; going = true; }
void Navigator::Stop() { aim = Nowhere; path = {}; next = 0; going = false; }
bool Navigator::Aim(Scene& s) {
    if (aim == Place) { goal = place; return true; } if (aim == Nowhere) return false;
    GameObject* o = aim == Object ? s.Find(object) : target.empty() ? nullptr : s.FindNear(*owner, target); if (!o || o->destroyed || !o->IsActiveInHierarchy()) return false; if (aim == ByName) object = o->id;
    goal = o->WorldPosition(); return notice <= 0 || Length(goal - owner->WorldPosition()) <= (going ? notice * 1.2f : notice);
}
void Navigator::Move(Scene&, const Vec4& v, float dt, const Vec4& up) {
    auto* rb = owner->Get<Rigidbody>(); const Vec4 at = owner->WorldPosition(); const bool walk = movement == Walk && Dot(up, up) > 0;
    hop = std::max(hop - dt, 0.0f); if (rb && rb->enabled && !rb->kinematic) {
        if (!walk) { rb->velocity = v; return; }
        const Vec4 flat = v - up * Dot(v, up); float rise = Dot(rb->velocity, up); bool blocked = false; stuck += dt; if (stuck >= 0.2f) { const Vec4 went = at - last; blocked = Length(flat) > 1e-3f && Length(went - up * Dot(went, up)) < Length(flat) * stuck * 0.35f; last = at; stuck = 0; }      // over a while: what leans against something trembles
        if (blocked && rb->grounded && next < path.points.size()) { rise = std::sqrt(2 * 9.81f * (step + 0.15f)); hop = rise / 9.81f * 0.5f; }       // a step in the way: hop onto it, first up and then ahead, so that it does not rub off the speed
        rb->velocity = flat * (hop > 0 ? 0.0f : 1.0f) + up * rise;
    }
    else owner->SetWorldPosition(at + v * dt);
}
void Navigator::Update(Scene& s, float dt) {
    if (dt <= 0) return; auto* rb = owner->Get<Rigidbody>(); if (rb && rb->remote) return;
    const Vec4 g = s.env.gravity; const bool fly = movement == Fly || Dot(g, g) < 1e-6f; const Vec4 up = fly ? Vec4() : Normalize(-g), at = owner->WorldPosition(); auto flat = [&](const Vec4& v) { return v - up * Dot(v, up); };
    auto halt = [&] { if (moved) { Move(s, Vec4(), dt, up); moved = false; } stuck = 0; last = at; };
    if (!Aim(s)) { if (aim == Object) Stop(); going = false; path = {}; halt(); return; }
    const Vec4 off = goal - at; const float far = Length(flat(off)), away = fly ? 0 : std::fabs(Dot(off, up));
    if (far <= std::max(stop, 0.1f) * (arrived ? 1.25f : 1.0f) && away <= height + step) {
        going = false; path = {}; halt(); if (!arrived) { arrived = true; if (aim == Place) aim = Nowhere; Scripts::Send(s, *owner, "on_arrive", Json::MakeArray()); } return;
    }
    arrived = false; going = true; wait -= dt;
    if (path.points.empty() || (wait <= 0 && (Length(goal - sought) > cell * 0.5f || wait < -1.2f)) || (next >= path.points.size() && wait <= 0)) {
        PathOptions o; o.radius = radius; o.height = height; o.step = step; o.cell = cell; o.fly = fly; o.alongW = alongW; o.ignore = { owner }; if (aim != Place) if (auto* t = s.Find(object)) o.ignore.push_back(t); o.as = owner->Get<Collider>();
        path = FindPath(s, at, goal, o); next = 1; sought = goal; wait = path.complete ? 0.4f : 1.0f + (tries = std::min(tries + 1, 4)); if (path.complete) tries = 0;       // looking everywhere takes time, so not again and again
        if (!path.complete && !told) { told = true; Scripts::Send(s, *owner, "on_no_path", Json::MakeArray()); } if (path.complete) told = false;
    }
    Vec4 way; while (next < path.points.size() && Length(way = fly ? path.points[next] - at : flat(path.points[next] - at)) < std::max(0.12f, speed * dt)) next++;
    if (next >= path.points.size()) { halt(); return; }
    const Vec4 whole = path.points[next] - at; Vec4 v = Normalize(way) * speed; if (!fly && !(rb && rb->enabled && !rb->kinematic)) v += up * (Dot(whole, up) / std::max(Length(way), 0.05f) * speed);
    if (!moved) { last = at; stuck = 0; } Move(s, v, dt, up); moved = true;
    if (turn && way.x * way.x + way.z * way.z > 1e-3f) {
        const float want = std::atan2(-way.x, way.z); const Vec4 f = owner->Forward(); float off4 = want - std::atan2(-f.x, f.z); while (off4 > kPi) off4 -= 2 * kPi; while (off4 < -kPi) off4 += 2 * kPi;
        owner->SetWorldRotation(RotatePlane(XZ, want - off4 * std::exp(-10 * dt))); if (rb) rb->angular = {};
    }
}
