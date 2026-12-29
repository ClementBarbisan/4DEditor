#include "Model.h"
#include "Animation.h"
#include "Assets.h"
#include "Convex4D.h"
#include "Hull.h"
#include "Humanoid.h"
#include "Log.h"
#include "Components.h"
#include "Scene.h"
#include <cstring>
#include <map>
#include <unordered_map>

namespace {
using Run = std::vector<Station>;                                   // smooth from start to end

std::vector<Run> Runs(const Model& m, int steps) {
    const float T = std::max(m.thickness, 0.001f) / 2, turn = m.twist * kDeg; std::vector<Run> r;
    auto twist = [&](Station s) { s.a = turn * s.w / (2 * T); s.da = turn * s.dw / (2 * T); return s; };
    const int extra = std::max(1, (int)std::ceil(std::fabs(m.twist) / (steps > 5 ? 15.0f : 40.0f)));
    if (m.shape == Model::Rounded) { Run a; const int n = (std::max(steps, extra) + 1) / 2 * 2; for (int i = 0; i <= n; i++) { const float t = (float(i) / n - 0.5f) * kPi; a.push_back(twist({ T * std::sin(t), i == 0 || i == n ? 0 : std::cos(t), 0, T * std::cos(t), -std::sin(t), 0 })); } r.push_back(a); }
    else if (m.shape == Model::Tapered) for (int h = 0; h < 2; h++) { Run a; const int n = std::max(1, (extra + 1) / 2); for (int i = 0; i <= n; i++) { const float t = (h ? 0.0f : -1.0f) + float(i) / n; a.push_back(twist({ T * t, h ? 1 - t : 1 + t, 0, T, h ? -1.0f : 1.0f, 0 })); } r.push_back(a); }
    else { Run a; for (int i = 0; i <= extra; i++) a.push_back(twist({ T * (2.0f * i / extra - 1), 1, 0, T, 0, 0 })); r.push_back(a); }
    return r;
}
Vec4 Turned(const Vec4& p, float a) { const float c = std::cos(a), s = std::sin(a); return { p.x * c + p.z * s, p.y, p.z * c - p.x * s, p.w }; }
Vec4 At(const Station& s, const Vec4& p) { Vec4 q = Turned(p, s.a) * s.s; q.w = s.w; return q; }
Vec4 NormalAt(const Station& s, const Vec4& p, const Vec4& n) {
    const Vec4 m = Turned(n, s.a), q = Turned(p, s.a), speed = q * s.ds + Vec4(q.z, 0, -q.x, 0) * (s.s * s.da); Vec4 r = m * s.dw; r.w = -Dot(m, speed);
    return Dot(r, r) < 1e-12f ? m : Normalize(r);
}
Vec4 Cross3(const Vec4& a, const Vec4& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0 }; }

struct Mass { double v = 0, first[4] = {}, second[4] = {}; };
// A convex part of the 3D shape, taken along W: the hull of a few cross-sections.
bool Extrude(const std::vector<Vec4>& hull, const std::vector<Run>& runs, ConvexPiece& out, Mass& mass) {
    std::vector<std::array<double, 4>> p; std::vector<Vec4> v;
    for (auto& r : runs) for (auto& s : r) for (size_t i = 0; i < (s.s <= 0 ? 1 : hull.size()); i++) { const Vec4 q = At(s, hull[i]); bool twice = false; for (auto& o : v) twice |= Dot(o - q, o - q) < 1e-10f; if (twice) continue; v.push_back(q); p.push_back({ q.x, q.y, q.z, q.w }); }
    ConvexHull<4> h; if (!h.Make(p)) return false; std::vector<int> cell(h.facets.size(), -1), place(v.size(), -1);
    double size = 0; for (auto& q : p) for (double x : q) size = std::max(size, 2 * std::fabs(x));
    for (size_t i = 0; i < h.facets.size(); i++) {
        auto& f = h.facets[i]; if (const auto a = ConvexHull<4>::Normal(p, f.v); ConvexHull<4>::Dot(a, a) < 1e-11 * std::pow(size, 6)) continue; const Vec4 n((float)f.n[0], (float)f.n[1], (float)f.n[2], (float)f.n[3]);
        for (size_t k = 0; k < out.planes.size() && cell[i] < 0; k++) if (Dot(out.planes[k].first, n) > 0.99995f && std::fabs(out.planes[k].second - (float)f.d) < 2e-3f) cell[i] = (int)k;
        if (cell[i] < 0) { float d = -1e30f; for (auto& q : v) d = std::max(d, Dot(n, q)); cell[i] = (int)out.planes.size(); out.planes.push_back({ n, d }); }
        for (int k : f.v) if (place[k] < 0) { place[k] = (int)out.verts.size(); out.verts.push_back(v[k]); }
    }
    for (auto& f : h.facets) {
        const auto n = ConvexHull<4>::Normal(p, f.v); const double part = f.d * std::sqrt(ConvexHull<4>::Dot(n, n)) / 24; mass.v += part;      // the simplex between the facet and the origin
        for (int i = 0; i < 4; i++) { double sum = 0, squares = 0; for (int k : f.v) { sum += p[k][i]; squares += p[k][i] * p[k][i]; } mass.first[i] += part * sum / 5; mass.second[i] += part * (squares + sum * sum) / 30; }
    }
    std::map<std::pair<int, int>, std::vector<int>> meet;           // an edge lies between at least three flat cells
    for (size_t i = 0; i < h.facets.size(); i++) for (int a : h.facets[i].v) for (int b : h.facets[i].v) if (a < b && cell[i] >= 0) { auto& m = meet[{ a, b }]; if (std::find(m.begin(), m.end(), cell[i]) == m.end()) m.push_back(cell[i]); }
    for (auto& m : meet) if (m.second.size() >= 3) out.edges.push_back({ place[m.first.first], place[m.first.second] });
    return true;
}
}

Vec4 Model::GridPoint(int i, int j, int k) const {
    const int at[] = { i, j, k }; Vec4 p; for (int a = 0; a < 3; a++) p[a] = low[a] - (high[a] - low[a]) * 0.02f - 0.002f + ((high[a] - low[a]) * 1.04f + 0.004f) * at[a] / (grid - 1); return p;
}
void Model::Measure() { low = high = points.empty() ? Vec4() : points[0]; for (auto& p : points) for (int a = 0; a < 3; a++) { low[a] = std::min(low[a], p[a]); high[a] = std::max(high[a], p[a]); } }
Mesh4D Model::Build(int only, ModelRig* rig) const {
    if (rig && !Moves()) rig = nullptr;
    Mesh4D m; const size_t count = triangles.size() / 3; auto tri = [&](size_t t, int k) -> const Vec4& { return points[triangles[t * 3 + k]]; };
    std::vector<Vec4> flat(count); for (size_t t = 0; t < count; t++) flat[t] = Cross3(tri(t, 1) - tri(t, 0), tri(t, 2) - tri(t, 0));      // length: twice the area
    std::vector<std::vector<uint32_t>> at(points.size()); for (size_t i = 0; i < triangles.size(); i++) at[triangles[i]].push_back((uint32_t)(i / 3));
    // Corners share a vertex when they have the same place, normal and uv. Edges sharper than 40 degrees stay sharp.
    struct Corner { uint32_t point; Vec4 n, uv; }; std::vector<Corner> corners; std::vector<uint32_t> index(triangles.size()); std::vector<std::vector<uint32_t>> known(points.size());
    for (size_t i = 0; i < triangles.size(); i++) {
        const uint32_t p = triangles[i]; const Vec4 own = flat[i / 3]; Vec4 n = own; const float l = Length(own);
        for (uint32_t t : at[p]) if (t != i / 3 && Dot(flat[t], own) > 0.766f * l * Length(flat[t])) n += flat[t]; n = Dot(n, n) > 1e-24f ? n / Length(n) : Vec4(0, 1, 0, 0);
        const Vec4 uv = uvs.size() == triangles.size() ? Vec4(uvs[i].x, uvs[i].y, 0, 1) : Vec4(); int found = -1;
        for (uint32_t c : known[p]) if (Dot(corners[c].n, n) > 0.9999f && Dot(corners[c].uv - uv, corners[c].uv - uv) < 1e-12f) { found = (int)c; break; }
        if (found < 0) { found = (int)corners.size(); corners.push_back({ p, n, uv }); known[p].push_back(found); } index[i] = found;
    }
    const auto runs = Runs(*this, count > 1500 ? 6 : 8);
    // For models that move: the corner and station that each vertex and outline came from.
    std::map<const Station*, uint32_t> stationOf; auto follow = [&](std::vector<ModelRig::From>& to, const Station& s, uint32_t corner) { auto f = stationOf.emplace(&s, (uint32_t)rig->stations.size()); if (f.second) rig->stations.push_back(s); to.push_back({ f.first->second, corner }); };
    if (rig) { *rig = {}; rig->thickness = thickness; rig->surface = (uint32_t)corners.size(); for (auto& c : corners) rig->corners.push_back({ points[c.point], c.n, weights[c.point] }); }
    for (auto& r : runs) {
        const uint32_t base = (uint32_t)m.verts.size(), n = (uint32_t)corners.size();
        for (auto& s : r) for (auto& c : corners) { Vertex4 v; v.p = At(s, points[c.point]); v.n = NormalAt(s, points[c.point], c.n); v.t = c.uv; m.verts.push_back(v); if (rig) follow(rig->verts, s, uint32_t(&c - corners.data())); }
        for (size_t k = 0; k + 1 < r.size(); k++) for (size_t t = 0; t < count; t++) {
            if ((only >= 0 && looks[t] != only) || Dot(flat[t], flat[t]) < 1e-20f) continue;
            uint32_t c[3] = { index[t * 3], index[t * 3 + 1], index[t * 3 + 2] }; std::sort(c, c + 3, [&](uint32_t a, uint32_t b) { return corners[a].point < corners[b].point; });      // neighbours then divide their common side alike
            uint32_t a[3], b[3]; for (int i = 0; i < 3; i++) { a[i] = base + (uint32_t)k * n + c[i]; b[i] = a[i] + n; } const bool from = r[k].s <= 0, to = r[k + 1].s <= 0;
            if (!from) m.tets.insert(m.tets.end(), { a[0], a[1], a[2], b[2] }); if (!from && !to) m.tets.insert(m.tets.end(), { a[0], a[1], b[1], b[2] }); if (!to) m.tets.insert(m.tets.end(), { a[0], b[0], b[1], b[2] });
        }
    }
    // Straight models end in a solid 3D shape. It is filled from the grid, cut where the distance to the surface changes its sign.
    if (shape == Straight && grid > 1 && depth.size() == size_t(grid) * grid * grid && only <= 0) for (int end = 0; end < 2; end++) {
        const Station& s = end ? runs[0].back() : runs[0].front(); const Vec4 n(0, 0, 0, end ? 1.0f : -1.0f); std::unordered_map<uint64_t, uint32_t> made; auto id = [&](int i, int j, int k) { return uint32_t(i + grid * (j + grid * k)); };
        auto place = [&](uint32_t g) { return GridPoint(g % grid, g / grid % grid, g / grid / grid); };
        auto nearest = [&](const Vec4& p) { size_t best = 0; float d = 1e30f; for (size_t i = 0; i < points.size(); i++) if (const Vec4 q = points[i] - p; Dot(q, q) < d) { d = Dot(q, q); best = i; } return weights[best]; };
        auto vertex = [&](uint32_t a, uint32_t b) { if (a > b) std::swap(a, b); auto& v = made[uint64_t(a) << 32 | b]; if (!v) { Vec4 p = place(a); if (a != b) p = Lerp(p, place(b), std::clamp(depth[a] / (depth[a] - depth[b]), 0.0f, 1.0f)); Vertex4 x; x.p = At(s, p); x.n = n; m.verts.push_back(x); v = (uint32_t)m.verts.size(); if (rig) { follow(rig->verts, s, (uint32_t)rig->corners.size()); rig->corners.push_back({ p, n, nearest(p) }); } } return v - 1; };
        static const int perm[6][2] = { {1,2},{1,4},{2,1},{2,4},{4,1},{4,2} };
        for (int k = 0; k + 1 < grid; k++) for (int j = 0; j + 1 < grid; j++) for (int i = 0; i + 1 < grid; i++) for (auto& q : perm) {
            uint32_t c[4]; const int bits[4] = { 0, q[0], q[0] | q[1], 7 }; for (int x = 0; x < 4; x++) c[x] = id(i + (bits[x] & 1), j + (bits[x] >> 1 & 1), k + (bits[x] >> 2)); uint32_t in[4], out[4]; int a = 0, b = 0; for (uint32_t x : c) if (depth[x] < 0) in[a++] = x; else out[b++] = x;
            auto tet = [&](uint32_t x, uint32_t y, uint32_t z, uint32_t w) { m.tets.insert(m.tets.end(), { x, y, z, w }); }; auto prism = [&](const uint32_t (&x)[3], const uint32_t (&y)[3]) { tet(x[0], x[1], x[2], y[2]); tet(x[0], x[1], y[1], y[2]); tet(x[0], y[0], y[1], y[2]); };
            if (a == 4) tet(vertex(c[0], c[0]), vertex(c[1], c[1]), vertex(c[2], c[2]), vertex(c[3], c[3]));
            else if (a == 1) tet(vertex(in[0], in[0]), vertex(in[0], out[0]), vertex(in[0], out[1]), vertex(in[0], out[2]));
            else if (a == 3) prism({ vertex(in[0], in[0]), vertex(in[1], in[1]), vertex(in[2], in[2]) }, { vertex(in[0], out[0]), vertex(in[1], out[0]), vertex(in[2], out[0]) });
            else if (a == 2) prism({ vertex(in[0], in[0]), vertex(in[0], out[0]), vertex(in[0], out[1]) }, { vertex(in[1], in[1]), vertex(in[1], out[0]), vertex(in[1], out[1]) });
        }
    }
    // Outlines: the sharp edges at a few places along W, joined by some lines through them.
    std::map<std::pair<uint32_t, uint32_t>, std::vector<uint32_t>> sides; for (size_t i = 0; i < triangles.size(); i++) { uint32_t a = triangles[i], b = triangles[i - i % 3 + (i + 1) % 3]; if (a != b) sides[{ std::min(a, b), std::max(a, b) }].push_back((uint32_t)(i / 3)); }
    std::vector<std::pair<uint32_t, uint32_t>> sharp; bool closed = count > 0;
    for (auto& s : sides) { closed &= s.second.size() % 2 == 0; if (only >= 0 && looks[s.second[0]] != only) continue; if (s.second.size() != 2 || Dot(flat[s.second[0]], flat[s.second[1]]) < 0.85f * Length(flat[s.second[0]]) * Length(flat[s.second[1]])) sharp.push_back(s.first); }
    struct Line { Vec4 a, b; Skeleton::Weight wa, wb; }; auto weight = [&](uint32_t p) { return rig ? weights[p] : Skeleton::Weight(); }; std::vector<Line> lines3; const size_t skip = sharp.size() / 600 + 1; for (size_t i = 0; i < sharp.size(); i += skip) lines3.push_back({ points[sharp[i].first], points[sharp[i].second], weight(sharp[i].first), weight(sharp[i].second) });
    if (sharp.size() < 12) for (size_t t = 0; t < count; t++) for (int axis = 0; axis < 3; axis++) {       // smooth models: where three planes through the middle cut them
        if (only >= 0 && looks[t] != only) continue; Vec4 q[2]; Skeleton::Weight w[2]; int n = 0; for (int k = 0; k < 3; k++) { const Vec4 &a = tri(t, k), &b = tri(t, (k + 1) % 3); const float d = a[axis] - 1e-4f, e = b[axis] - 1e-4f; if ((d < 0) != (e < 0) && n < 2) { w[n] = Skeleton::Merge(weight(triangles[t * 3 + k]), weight(triangles[t * 3 + (k + 1) % 3]), d / (d - e)); q[n++] = Lerp(a, b, d / (d - e)); } } if (n == 2) lines3.push_back({ q[0], q[1], w[0], w[1] });
    }
    std::vector<const Station*> rings; for (float want : { -0.7f, 0.0f, 0.7f }) { const Station* best = nullptr; for (auto& r : runs) for (auto& s : r) if (s.s > 0.3f && (!best || std::fabs(s.w - want * thickness / 2) < std::fabs(best->w - want * thickness / 2))) best = &s; if (best && (rings.empty() || rings.back()->w < best->w - 1e-5f)) rings.push_back(best); }
    auto draw = [&](const Station& s, const Vec4& p, uint32_t corner) { m.edges.push_back(At(s, p)); if (rig) follow(rig->edges, s, corner); };
    const uint32_t first = rig ? (uint32_t)rig->corners.size() : 0; if (rig) for (auto& l : lines3) { rig->corners.push_back({ l.a, {}, l.wa }); rig->corners.push_back({ l.b, {}, l.wb }); }
    for (auto* s : rings) for (size_t i = 0; i < lines3.size(); i++) { draw(*s, lines3[i].a, first + (uint32_t)i * 2); draw(*s, lines3[i].b, first + (uint32_t)i * 2 + 1); }
    const size_t lines = std::max<size_t>(1, sharp.size() / 12); for (size_t i = 0; i < sharp.size(); i += lines) { const uint32_t p = sharp[i].first, corner = rig ? (uint32_t)rig->corners.size() : 0; if (rig) rig->corners.push_back({ points[p], {}, weights[p] }); for (auto& r : runs) for (size_t k = 0; k + 1 < r.size(); k++) { draw(r[k], points[p], corner); draw(r[k + 1], points[p], corner); } }
    // For collisions. A part that contains the middle of the model stays convex along W. Others move towards the middle as they shrink, so each stretch gets its own.
    Mass mass; const auto few = Runs(*this, 4);
    for (auto& h : hulls) {
        std::vector<std::array<double, 3>> p; for (auto& v : h) p.push_back({ v.x, v.y, v.z }); ConvexHull<3> flat3; if (!flat3.Make(p)) continue; bool whole = twist == 0; for (auto& f : flat3.facets) whole &= f.d > -1e-4 || shape == Straight;
        std::vector<std::vector<Run>> stretches; if (whole) stretches.push_back(few); else for (auto& r : few) for (size_t k = 0; k + 1 < r.size(); k++) stretches.push_back({ { r[k], r[k + 1] } });
        for (auto& s : stretches) { ConvexPiece c; if (Extrude(h, s, c, mass)) m.pieces.push_back(std::move(c)); }
    }
    if (mass.v > 1e-12) { m.hasMass = true; for (int i = 0; i < 4; i++) { m.centroid[i] = (float)(mass.first[i] / mass.v); if (std::fabs(m.centroid[i]) < 1e-4f) m.centroid[i] = 0; m.moment[i] = std::max((float)(mass.second[i] / mass.v) - m.centroid[i] * m.centroid[i], 1e-6f); } }
    // Vertices that no tetrahedron uses would only cost memory, and make the bounds too large.
    std::vector<uint32_t> to(m.verts.size(), ~0u); std::vector<Vertex4> used; std::vector<ModelRig::From> from; for (uint32_t& i : m.tets) { if (to[i] == ~0u) { to[i] = (uint32_t)used.size(); used.push_back(m.verts[i]); if (rig) from.push_back(rig->verts[i]); } i = to[i]; } m.verts = std::move(used); if (rig) rig->verts = std::move(from);
    m.closed = closed; for (auto& v : m.verts) { m.radius = std::max(m.radius, Length(v.p)); for (int i = 0; i < 4; i++) m.halfExtent[i] = std::max(m.halfExtent[i], std::fabs(v.p[i])); }
    return m;
}

void ModelRig::Apply(const std::vector<std::vector<Affine4>>& joints, Mesh4D& out) const {
    static uint64_t versions = 0; out.version = ++versions; const size_t n = corners.size(); const bool one = joints.size() < stations.size();
    std::vector<Vec4> p(one ? n : n * stations.size()), normal(p.size()), centre(one ? 1 : stations.size());
    for (size_t k = 0; k < centre.size(); k++) {
        // Bones move the 3D points. The ends along W shrink towards the middle of the model, wherever that went.
        Affine4 mixed; Mat4 turn; const Skeleton::Weight* before = nullptr; Vec4 sum;
        for (size_t i = 0; i < n; i++) {
            auto& c = corners[i]; if (!before || memcmp(before, &c.weight, sizeof c.weight)) {
                before = &c.weight; mixed = Skeleton::Mix(joints[k], c.weight); const Vec4 a = mixed.m.Col(0), b = mixed.m.Col(1), d = mixed.m.Col(2);     // normals: right also where bones stretch
                turn.SetCol(0, Cross3(b, d)); turn.SetCol(1, Cross3(d, a)); turn.SetCol(2, Cross3(a, b)); turn.SetCol(3, { 0, 0, 0, 1 });
            }
            p[k * n + i] = mixed.Point(c.p); normal[k * n + i] = c.n.w != 0 ? c.n : Normalize(turn * c.n); if (i < surface) sum += p[k * n + i] - c.p;
        }
        centre[k] = sum / (float)std::max(surface, 1u);
    }
    auto place = [&](const From& f, const Vec4*& q) { const size_t k = one ? 0 : f.station; q = &p[k * n + f.corner]; return centre[k]; };
    out.radius = 0; out.halfExtent = {};
    for (size_t i = 0; i < verts.size(); i++) {
        const Vec4* q; const Vec4 c = place(verts[i], q); auto& s = stations[verts[i].station]; auto& v = out.verts[i]; const Vec4 at = *q - c, d = normal[q - p.data()];
        v.p = At(s, at); v.n = d.w != 0 ? d : NormalAt(s, at, d); v.p.x += c.x; v.p.y += c.y; v.p.z += c.z; out.radius = std::max(out.radius, Dot(v.p, v.p)); for (int k = 0; k < 4; k++) out.halfExtent[k] = std::max(out.halfExtent[k], std::fabs(v.p[k]));
    }
    out.radius = std::sqrt(out.radius);
    for (size_t i = 0; i < edges.size(); i++) { const Vec4* q; const Vec4 c = place(edges[i], q); Vec4 v = At(stations[edges[i].station], *q - c); v.x += c.x; v.y += c.y; v.z += c.z; out.edges[i] = v; }
}

static const char* const kShapes[] = { "Rounded", "Tapered", "Straight" };
Json Model::Save() const {
    auto list = [](size_t n, auto value) { Json j = Json::MakeArray(); for (size_t i = 0; i < n; i++) j.arr.push_back(Json(std::round(value(i) * 1e5) / 1e5)); return j; };
    auto places = [&](const std::vector<Vec4>& v) { return list(v.size() * 3, [&](size_t i) { return (double)v[i / 3][i % 3]; }); };
    Json j = Json::MakeObject(); j.Set("format", "4DSpace model"); j.Set("version", 1.0); j.Set("source", source); j.Set("shape", kShapes[shape]); j.Set("thickness", (double)thickness); j.Set("twist", (double)twist);
    Json mats = Json::MakeArray(); for (auto& l : materials) { Json k = Json::MakeObject(); k.Set("name", l.name); k.Set("texture", l.texture); k.Set("color", list(4, [&](size_t i) { return (double)l.color[(int)i]; })); k.Set("emissive", list(4, [&](size_t i) { return (double)l.emissive[(int)i]; })); k.Set("roughness", (double)l.roughness); k.Set("blend", (double)l.blend); mats.arr.push_back(k); }
    j.Set("materials", mats); j.Set("points", places(points)); j.Set("triangles", list(triangles.size(), [&](size_t i) { return (double)triangles[i]; })); j.Set("looks", list(looks.size(), [&](size_t i) { return (double)looks[i]; }));
    j.Set("uvs", list(uvs.size() * 2, [&](size_t i) { return (double)uvs[i / 2][i % 2]; })); Json h = Json::MakeArray(); for (auto& p : hulls) h.arr.push_back(places(p)); j.Set("hulls", h); j.Set("grid", (double)grid); j.Set("depth", list(depth.size(), [&](size_t i) { return (double)depth[i]; }));
    if (Moves()) { j.Set("skeleton", skeleton.Save()); j.Set("weightJoints", list(weights.size() * 4, [&](size_t i) { return (double)weights[i / 4].joint[i % 4]; })); j.Set("weights", list(weights.size() * 4, [&](size_t i) { return (double)weights[i / 4].part[i % 4]; })); }
    return j;
}
bool Model::Load(const Json& j, std::string& error) {
    auto fail = [&](const char* why) { error = why; return false; }; auto text = [&](const Json& o, const char* n) { auto* f = o.Find(n); return f ? f->StringOr("") : std::string(); }; auto number = [&](const Json& o, const char* n, float d) { auto* f = o.Find(n); return f ? (float)f->FloatOr(d) : d; };
    auto numbers = [&](const Json& o, const char* n) { std::vector<float> r; if (auto* f = o.Find(n)) for (auto& x : f->arr) r.push_back((float)x.FloatOr(0)); return r; };
    auto places = [](const std::vector<float>& v) { std::vector<Vec4> r(v.size() / 3); for (size_t i = 0; i < r.size(); i++) r[i] = { v[i * 3], v[i * 3 + 1], v[i * 3 + 2], 0 }; return r; };
    if (text(j, "format") != "4DSpace model") return fail("this is not a 4D model"); source = text(j, "source"); for (int i = 0; i < 3; i++) if (text(j, "shape") == kShapes[i]) shape = i; thickness = std::clamp(number(j, "thickness", 0.6f), 0.001f, 100.0f); twist = std::clamp(number(j, "twist", 0), -1440.0f, 1440.0f);
    points = places(numbers(j, "points")); if (auto* t = j.Find("triangles")) for (auto& x : t->arr) { const double i = x.type == Json::Number ? x.num : -1; if (!(i >= 0 && i < (double)points.size())) return fail("a triangle has a corner that does not exist"); triangles.push_back((uint32_t)i); } if (triangles.empty() || triangles.size() % 3) return fail("it has no triangles");
    auto uv = numbers(j, "uvs"); if (uv.size() == triangles.size() * 2) for (size_t i = 0; i < uv.size(); i += 2) uvs.push_back({ uv[i], uv[i + 1], 0, 0 });
    if (auto* m = j.Find("materials")) for (auto& k : m->arr) { Look l; l.name = text(k, "name"); l.texture = text(k, "texture"); auto c = numbers(k, "color"), e = numbers(k, "emissive"); for (int i = 0; i < 4; i++) { if (c.size() == 4) l.color[i] = c[i]; if (e.size() == 4) l.emissive[i] = e[i]; } l.roughness = number(k, "roughness", 0.6f); l.blend = std::clamp((int)number(k, "blend", 0), 0, 3); materials.push_back(l); }
    if (materials.empty()) materials.emplace_back(); for (float x : numbers(j, "looks")) looks.push_back(std::clamp((int)x, 0, (int)materials.size() - 1)); looks.resize(triangles.size() / 3);
    if (auto* h = j.Find("hulls")) for (auto& p : h->arr) { std::vector<float> v; for (auto& x : p.arr) v.push_back((float)x.FloatOr(0)); hulls.push_back(places(v)); }
    grid = std::clamp((int)number(j, "grid", 0), 0, 64); depth = numbers(j, "depth"); Measure();
    if (auto* s = j.Find("skeleton")) {
        if (!skeleton.Load(*s, error)) return false; const auto a = numbers(j, "weightJoints"), b = numbers(j, "weights"); if (a.size() != points.size() * 4 || b.size() != a.size()) return fail("the weights of its bones are damaged");
        for (size_t i = 0; i < points.size(); i++) { Skeleton::Weight w; float sum = 0; for (int k = 0; k < 4; k++) if (const float x = b[i * 4 + k], n = a[i * 4 + k]; x > 0) { if (!(n >= 0 && n < (float)skeleton.joints.size())) return fail("a point follows a bone that does not exist"); w.joint[k] = (int)n; w.part[k] = x; sum += x; } if (sum > 0) for (float& x : w.part) x /= sum; weights.push_back(w); }
    }
    return true;
}

// ---------------------------------------------------------------- the models of the project

namespace {
std::map<std::string, std::unique_ptr<Model>> models; std::map<std::string, const Mesh4D*> meshes; std::map<std::string, std::unique_ptr<ModelRig>> rigs; std::vector<std::unique_ptr<Mesh4D>> built;     // meshes stay: the graphics card's copies are found by their address
std::string root;
void CheckRoot() { if (root != Assets::Root()) { root = Assets::Root(); Models::Forget(); } }
std::string Plain(const std::string& n) { return n.substr(0, n.find('#')); }
}
std::vector<std::string> Models::List() { return Assets::List("models", { ".model4d" }, false); }
std::string Models::PathOf(const std::string& n) { return Assets::Root() + "/models/" + n + ".model4d"; }
const Model* Models::Find(const std::string& full) {
    CheckRoot(); const std::string name = Plain(full); auto i = models.find(name); if (i != models.end()) return i->second.get();
    auto& m = models[name]; std::string text, error; Json j; if (!Assets::SafeName(name) || !ReadTextFile(PathOf(name), text)) return nullptr;
    m = std::make_unique<Model>(); if (!Json::Parse(text, j, error) || !m->Load(j, error)) { LOG_ERROR("The model '%s' could not be read: %s", name.c_str(), error.c_str()); m.reset(); } return m.get();
}
const Mesh4D* Models::Mesh(const std::string& name) {
    CheckRoot(); auto i = meshes.find(name); if (i != meshes.end()) return i->second; const Mesh4D*& r = meshes[name] = nullptr; const Model* m = Find(name); if (!m) return nullptr;
    const size_t hash = name.find('#'); const int part = hash == std::string::npos ? -1 : atoi(name.c_str() + hash + 1) - 1; if (hash != std::string::npos && (part < 0 || part >= (int)m->materials.size())) return nullptr;
    auto rig = m->Moves() ? std::make_unique<ModelRig>() : nullptr; auto made = std::make_unique<Mesh4D>(m->Build(part, rig.get())); if (made->tets.empty()) return nullptr; if (rig) rigs[name] = std::move(rig); built.push_back(std::move(made)); built.back()->name = name; return r = built.back().get();
}
const ModelRig* Models::Rig(const std::string& name) { if (!Mesh(name)) return nullptr; auto i = rigs.find(name); return i == rigs.end() ? nullptr : i->second.get(); }
void Models::Forget() { for (auto& m : meshes) ForgetConvex(m.first); Human::Forget(); models.clear(); meshes.clear(); rigs.clear(); }
bool Models::Write(const std::string& name, const Model& m, std::string& error) { if (!Assets::SafeName(name) || name.find('#') != std::string::npos) { error = "'" + name + "' cannot be used as a name"; return false; } if (!WriteTextFile(PathOf(name), m.Save().Dump())) { error = "could not write " + PathOf(name); return false; } Forget(); return true; }
void Models::Dress(Surface& s, const Model::Look& l) { s.color = l.color; s.texture = l.texture; s.textureSize = 1; s.roughness = l.roughness; s.emissive = l.emissive; s.emission = l.emissive.x + l.emissive.y + l.emissive.z > 0 ? 1.0f : 0.0f; s.blend = l.blend; s.opacity = l.blend ? l.color.w : 1; }
GameObject* Models::Place(Scene& scene, const std::string& name, GameObject* parent, bool solid) {
    const Model* m = Find(name); if (!m) return nullptr; const std::string plain = Plain(name); GameObject* o = nullptr;
    for (int i = 0; i < (int)m->materials.size(); i++) {
        if (std::find(m->looks.begin(), m->looks.end(), i) == m->looks.end()) continue; GameObject* g = scene.Create(o ? m->materials[i].name : plain.substr(plain.rfind('/') + 1), o ? o : parent); auto* r = g->Add<MeshRenderer>(); r->mesh = m->materials.size() > 1 ? plain + "#" + std::to_string(i + 1) : plain; Dress(*r, m->materials[i]);
        if (!o) { o = g; if (solid) o->Add<Collider>()->shape = Collider::For(r->mesh); }      // every part knows the collision shape of the whole model
    }
    if (o && m->Moves()) { auto* a = o->Add<Animator>(); a->modelClip = !m->skeleton.clips.empty() ? m->skeleton.clips[0].name : ""; if (a->modelClip.empty() && Human::Is(m->skeleton)) o->Add<Humanoid>(); }
    return o;
}
