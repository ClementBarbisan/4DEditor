#include "Model.h"
#include "Animation.h"
#include "Assets.h"
#include "Convex4D.h"
#include "Hull.h"
#include "Cutting.h"
#include "Humanoid.h"
#include "Log.h"
#include "Components.h"
#include "Scene.h"
#include <cstring>
#include <functional>
#include <map>
#include <unordered_map>

namespace {
using Run = std::vector<Station>;                                   // smooth from start to end

std::vector<Run> Runs(const Model& m, int steps) {
    const float T = std::max(m.thickness, 0.001f) / 2, turn = m.twist * kDeg; std::vector<Run> r;
    auto twist = [&](Station s) { s.a = turn * s.w / (2 * T); s.da = turn * s.dw / (2 * T); return s; };
    const int extra = std::max(1, (int)std::ceil(std::fabs(m.twist) / (steps > 5 ? 15.0f : 40.0f)));
    if (m.shape == Model::Rounded || m.shape == Model::Body) { Run a; const int n = (std::max(steps, extra) + 1) / 2 * 2; for (int i = 0; i <= n; i++) { const float t = (float(i) / n - 0.5f) * kPi; a.push_back(twist({ T * std::sin(t), i == 0 || i == n ? 0 : std::cos(t), 0, T * std::cos(t), -std::sin(t), 0 })); } r.push_back(a); }
    else if (m.shape == Model::Tapered) for (int h = 0; h < 2; h++) { Run a; const int n = std::max(1, (extra + 1) / 2); for (int i = 0; i <= n; i++) { const float t = (h ? 0.0f : -1.0f) + float(i) / n; a.push_back(twist({ T * t, h ? 1 - t : 1 + t, 0, T, h ? -1.0f : 1.0f, 0 })); } r.push_back(a); }
    else { Run a; for (int i = 0; i <= extra; i++) a.push_back(twist({ T * (2.0f * i / extra - 1), 1, 0, T, 0, 0 })); r.push_back(a); }
    return r;
}
Vec4 Turned(const Vec4& p, float a) { const float c = std::cos(a), s = std::sin(a); return { p.x * c + p.z * s, p.y, p.z * c - p.x * s, p.w }; }
// core: where the point goes as its surroundings shrink. reach: how much of the way along W they go.
Vec4 At(const Station& s, const Vec4& p, const Vec4& core = {}, float reach = 1) { Vec4 q = Turned(core + (p - core) * s.s, s.a); q.w = s.w * reach; return q; }
Vec4 NormalAt(const Station& s, const Vec4& p, const Vec4& n, const Vec4& core = {}, float reach = 1) {
    const Vec4 m = Turned(n, s.a), q = Turned(core + (p - core) * s.s, s.a), speed = Turned(p - core, s.a) * s.ds + Vec4(q.z, 0, -q.x, 0) * s.da; Vec4 r = m * (s.dw * reach); r.w = -Dot(m, speed);
    return Dot(r, r) < 1e-12f ? m : Normalize(r);
}
Vec4 Cross3(const Vec4& a, const Vec4& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0 }; }

struct Mass { double v = 0, first[4] = {}, second[4] = {}; };
// Many numbers as short text (base64). A piece has a hundred thousand of them.
struct Packed {
    std::vector<unsigned char> bytes; size_t at = 0; bool bad = false;
    void Part(float x) { const unsigned v = (unsigned)std::lround(std::clamp(x, 0.0f, 1.0f) * 65535); bytes.push_back(v & 255); bytes.push_back((unsigned char)(v >> 8)); }
    void Number(int64_t v) { uint64_t u = ((uint64_t)v << 1) ^ (uint64_t)(v >> 63); for (; u > 127; u >>= 7) bytes.push_back((unsigned char)(u | 128)); bytes.push_back((unsigned char)u); }
    int Byte() { if (at < bytes.size()) return bytes[at++]; bad = true; return 0; } float Part() { const int a = Byte(); return (a | Byte() << 8) / 65535.0f; }
    int64_t Number() { uint64_t u = 0; for (int s = 0; s < 64; s += 7) { const int b = Byte(); u |= (uint64_t)(b & 127) << s; if (b < 128) break; } return (int64_t)(u >> 1) ^ -(int64_t)(u & 1); }
    static const char* Letters() { return "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"; }
    std::string Text() const { std::string t; t.reserve(bytes.size() * 4 / 3 + 4); for (size_t i = 0; i < bytes.size(); i += 3) { const size_t n = std::min<size_t>(bytes.size() - i, 3); unsigned v = 0; for (size_t k = 0; k < 3; k++) v = v << 8 | (k < n ? bytes[i + k] : 0); for (size_t k = 0; k <= n; k++) t += Letters()[v >> (18 - 6 * k) & 63]; } return t; }
    bool Read(const std::string& t) { int value[256]; for (int& v : value) v = -1; for (int i = 0; i < 64; i++) value[(unsigned char)Letters()[i]] = i; unsigned v = 0; int bits = 0; bytes.reserve(t.size() * 3 / 4); for (unsigned char c : t) { if (value[c] < 0) return false; v = v << 6 | (unsigned)value[c]; bits += 6; if (bits >= 8) { bits -= 8; bytes.push_back(v >> bits & 255); } } return true; }
};
// The convex hull of points in 4D.
bool Wrap(const std::vector<Vec4>& v, ConvexPiece& out, Mass& mass) {
    std::vector<std::array<double, 4>> p; for (auto& q : v) p.push_back({ q.x, q.y, q.z, q.w });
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
// A convex part of the 3D shape, taken along W: the hull of a few cross-sections.
bool Extrude(const std::vector<Vec4>& hull, const std::vector<Run>& runs, ConvexPiece& out, Mass& mass, const std::vector<Vec4>& cores, const std::vector<float>& reaches) {      // cores, reaches: per corner for a Body, else empty
    std::vector<Vec4> v;
    for (auto& r : runs) for (auto& s : r) for (size_t i = 0; i < (s.s <= 0 && cores.empty() ? 1 : hull.size()); i++) { const Vec4 q = cores.empty() ? At(s, hull[i]) : At(s, hull[i], cores[i], reaches[i]); bool twice = false; for (auto& o : v) twice |= Dot(o - q, o - q) < 1e-10f; if (twice) continue; v.push_back(q); }
    return Wrap(v, out, mass);
}
}

bool WrapConvex(const std::vector<Vec4>& points, ConvexPiece& out, float* volume, Vec4* centroid, Vec4* moment) {
    Mass m; if (!Wrap(points, out, m) || !(m.v > 1e-12)) return false; if (volume) *volume = (float)m.v; Vec4 c; for (int i = 0; i < 4; i++) c[i] = (float)(m.first[i] / m.v); if (centroid) *centroid = c;
    if (moment) for (int i = 0; i < 4; i++) (*moment)[i] = std::max((float)(m.second[i] / m.v) - c[i] * c[i], 1e-6f); return true;
}

Vec4 Model::GridPoint(int i, int j, int k) const {
    const int at[] = { i, j, k }; Vec4 p; for (int a = 0; a < 3; a++) p[a] = low[a] - (high[a] - low[a]) * 0.02f - 0.002f + ((high[a] - low[a]) * 1.04f + 0.004f) * at[a] / (grid - 1); return p;
}
void Model::Measure() { low = high = points.empty() ? Vec4() : points[0]; for (auto& p : points) for (int a = 0; a < 3; a++) { low[a] = std::min(low[a], p[a]); high[a] = std::max(high[a], p[a]); } }
// The middle of the limb below each point. Rays into the body measure how thick it is there: the straight one is right for walls and
// sharp corners, the slanted ones keep the end of a limb from looking all the way through it.
void Model::FindCores() {
    const size_t count = triangles.size() / 3, n = points.size(); std::vector<Vec4> flat(count), normal(n); std::vector<std::vector<uint32_t>> at(n);
    for (size_t t = 0; t < count; t++) { const Vec4 &a = points[triangles[t * 3]], c = Cross3(points[triangles[t * 3 + 1]] - a, points[triangles[t * 3 + 2]] - a); flat[t] = Dot(c, c) > 1e-24f ? Normalize(c) : Vec4(); for (int k = 0; k < 3; k++) { const Vec4 &p = points[triangles[t * 3 + k]], u = points[triangles[t * 3 + (k + 1) % 3]] - p, v = points[triangles[t * 3 + (k + 2) % 3]] - p; const float l = Length(u) * Length(v); if (l > 1e-20f) normal[triangles[t * 3 + k]] += flat[t] * std::acos(std::clamp(Dot(u, v) / l, -1.0f, 1.0f)); at[triangles[t * 3 + k]].push_back((uint32_t)t); } }
    // Boxes in boxes, so that a ray only meets the triangles near it.
    struct Box { Vec4 low, high; uint32_t from, to; int next = -1; }; std::vector<Box> tree; std::vector<uint32_t> order(count); for (size_t i = 0; i < count; i++) order[i] = (uint32_t)i;
    std::function<int(uint32_t, uint32_t)> grow = [&](uint32_t from, uint32_t to) {
        const int me = (int)tree.size(); Box b; b.low = { 1e9f, 1e9f, 1e9f, 0 }; b.high = { -1e9f, -1e9f, -1e9f, 0 }; b.from = from; b.to = to; for (uint32_t i = from; i < to; i++) for (int k = 0; k < 3; k++) for (int a = 0; a < 3; a++) { const float x = points[triangles[order[i] * 3 + k]][a]; b.low[a] = std::min(b.low[a], x); b.high[a] = std::max(b.high[a], x); }
        tree.push_back(b); if (to - from <= 4) return me; int axis = 0; for (int a = 1; a < 3; a++) if (b.high[a] - b.low[a] > b.high[axis] - b.low[axis]) axis = a;
        auto place = [&](uint32_t t) { return points[triangles[t * 3]][axis] + points[triangles[t * 3 + 1]][axis] + points[triangles[t * 3 + 2]][axis]; }; const uint32_t mid = (from + to) / 2; std::nth_element(order.begin() + from, order.begin() + mid, order.begin() + to, [&](uint32_t x, uint32_t y) { return place(x) < place(y); });
        grow(from, mid); const int second = grow(mid, to); tree[me].next = second; return me;
    }; if (count) grow(0, (uint32_t)count);
    auto way = [&](const Vec4& o, const Vec4& d) {           // to where the ray leaves the body
        float best = 1e9f; std::vector<int> open{ 0 }; while (!open.empty()) {
            const Box& b = tree[open.back()]; const int me = open.back(); open.pop_back(); float in = 0, out = best; for (int a = 0; a < 3; a++) { const float v = std::fabs(d[a]) < 1e-9f ? 1e-9f : d[a], x = (b.low[a] - 1e-5f - o[a]) / v, y = (b.high[a] + 1e-5f - o[a]) / v; in = std::max(in, std::min(x, y)); out = std::min(out, std::max(x, y)); } if (in > out) continue;
            if (b.next >= 0) { open.push_back(b.next); open.push_back(me + 1); continue; }
            for (uint32_t i = b.from; i < b.to; i++) { const uint32_t t = order[i]; const float down = Dot(flat[t], d); if (down < 1e-4f) continue; const Vec4 *q[3]; for (int k = 0; k < 3; k++) q[k] = &points[triangles[t * 3 + k]]; const float l = Dot(flat[t], *q[0] - o) / down; if (l < 1e-4f || l >= best) continue; const Vec4 x = o + d * l; bool inside = true; for (int k = 0; k < 3; k++) inside &= Dot(Cross3(*q[(k + 1) % 3] - *q[k], x - *q[k]), flat[t]) >= -1e-9f; if (inside) best = l; }
        } return best; };
    std::vector<float> r(n, -1.0f); for (size_t i = 0; i < n; i++) {
        if (Dot(normal[i], normal[i]) < 1e-24f || at[i].empty()) continue; const Vec4 down = -(normal[i] = Normalize(normal[i])), u = Normalize(Cross3(down, std::fabs(down.x) < 0.7f ? Axis(0) : Axis(1))), v = Cross3(down, u); float best = 1e9f;
        for (int k = 0; k < 13; k++) { const float a = (k ? k < 5 ? 20 : 40 : 0) * kDeg, b = k * (k < 5 ? 90 : 45) * kDeg; const Vec4 d = down * std::cos(a) + (u * std::cos(b) + v * std::sin(b)) * std::sin(a); bool in = true; if (k) for (uint32_t t : at[i]) in &= Dot(d, flat[t]) < -0.05f; if (in) best = std::min(best, way(points[i], d) / (2 * std::cos(a))); }
        if (best < 1e8f) r[i] = best;
    }
    std::vector<float> known; for (float x : r) if (x >= 0) known.push_back(x); float usual = 0.02f; if (!known.empty()) { std::nth_element(known.begin(), known.begin() + known.size() / 2, known.end()); usual = known[known.size() / 2]; } for (float& x : r) if (x < 0) x = usual;       // open surfaces have no inside
    for (int round = 0; round < 2; round++) { auto old = r; std::vector<float> sum(n), parts(n); for (size_t i = 0; i < triangles.size(); i++) { const uint32_t a = triangles[i], b = triangles[i - i % 3 + (i + 1) % 3]; sum[a] += old[b]; sum[b] += old[a]; parts[a]++; parts[b]++; } for (size_t i = 0; i < n; i++) if (parts[i] > 0) r[i] = (old[i] + sum[i] / parts[i]) / 2; }
    cores.resize(n); for (size_t i = 0; i < n; i++) cores[i] = points[i] - normal[i] * (Dot(normal[i], normal[i]) > 0.5f ? r[i] : 0.0f);
}
// Cuts long edges in halves, for a Body that does not move: a large flat wall needs places in between that can end at different W.
void Model::Divide() {
    if (shape != Body || !skeleton.joints.empty() || !weights.empty()) return; const float longest = 0.25f; const size_t most = triangles.size() * 4 + 3000; bool any = false;
    for (int round = 0; round < 4 && triangles.size() < most; round++) {
        auto far = [&](uint32_t a, uint32_t b) { const Vec4 d = points[a] - points[b]; return Dot(d, d) > longest * longest; }; std::map<std::pair<uint32_t, uint32_t>, uint32_t> halves; const bool mapped = uvs.size() == triangles.size();
        auto half = [&](uint32_t a, uint32_t b) { auto [i, fresh] = halves.try_emplace({ std::min(a, b), std::max(a, b) }, (uint32_t)points.size()); if (fresh) points.push_back((points[a] + points[b]) * 0.5f); return i->second; };
        std::vector<uint32_t> to; std::vector<Vec4> uv; std::vector<int> look; struct C { uint32_t p; Vec4 t; }; for (size_t t = 0; t + 2 < triangles.size(); t += 3) {
            C c[3], m[3]; bool cut[3]; int n = 0; for (int k = 0; k < 3; k++) c[k] = { triangles[t + k], mapped ? uvs[t + k] : Vec4() };
            for (int k = 0; k < 3; k++) { const C &a = c[k], &b = c[(k + 1) % 3]; if ((cut[k] = far(a.p, b.p))) { m[k] = { half(a.p, b.p), (a.t + b.t) * 0.5f }; n++; } }
            auto put = [&](const C& a, const C& b, const C& d) { for (auto* x : { &a, &b, &d }) { to.push_back(x->p); if (mapped) uv.push_back(x->t); } if (t / 3 < looks.size()) look.push_back(looks[t / 3]); };
            if (!n) put(c[0], c[1], c[2]); else if (n == 3) { put(c[0], m[0], m[2]); put(m[0], c[1], m[1]); put(m[2], m[1], c[2]); put(m[0], m[1], m[2]); }
            else if (n == 1) { int k = cut[0] ? 0 : cut[1] ? 1 : 2; put(c[k], m[k], c[(k + 2) % 3]); put(m[k], c[(k + 1) % 3], c[(k + 2) % 3]); }
            else { int k = !cut[0] ? 0 : !cut[1] ? 1 : 2; const C &a = c[k], &b = c[(k + 1) % 3], &d = c[(k + 2) % 3], &bd = m[(k + 1) % 3], &da = m[(k + 2) % 3]; put(a, b, bd); put(a, bd, da); put(da, bd, d); }
        }
        if (halves.empty()) break; any = true; triangles = std::move(to); if (mapped) uvs = std::move(uv); looks = std::move(look);
    }
    if (any) cores.clear();
}
// Limbs that are thinner in 3D are thinner along W as well, but not in proportion: hands would be gone at once. What does not move ends
// sooner the further it is from its upright middle: a wall gets narrower along W until it is gone, and stays as high.
std::vector<float> Model::Reaches() const {
    std::vector<float> r(cores.size()); for (size_t i = 0; i < r.size(); i++) r[i] = Length(points[i] - cores[i]); if (r.empty()) return r; auto sorted = r; auto thick = sorted.begin() + sorted.size() * 9 / 10; std::nth_element(sorted.begin(), thick, sorted.end()); const float most = std::max(*thick, 1e-6f); for (float& x : r) x = std::clamp(std::sqrt(x / most), 0.5f, 1.0f); if (!skeleton.joints.empty()) return r;
    std::vector<float> off(r.size()); float least = 1e9f; for (size_t i = 0; i < r.size(); i++) { const float x = points[i].x - (low.x + high.x) / 2, z = points[i].z - (low.z + high.z) / 2; least = std::min(least, off[i] = std::sqrt(x * x + z * z)); }
    for (size_t i = 0; i < r.size(); i++) r[i] = std::max(0.5f + r[i] / 2, 0.8f) * (1 - 0.8f * std::min((off[i] - least) * 2, 1.0f)); return r;
}
std::vector<std::vector<Station>> Model::Stations() const { return Runs(*this, steps > 0 ? steps : triangles.size() / 3 > 1500 ? 6 : 8); }
Vec4 Model::Lift(const Station& s, const Vec4& p, const Vec4& core, float reach) { return ::At(s, p, core, reach); }
// Convex pieces around points at some places along W, and the same on the other side of the middle. Places are taken together as long as that adds
// little empty space. loose: how much
constexpr int kLevels = 12; constexpr float kEnds[] = { 0.0f, 0.1f, 0.2f, 0.3f, 0.4f, 0.495f, 0.505f, 0.6f, 0.7f, 0.8f, 0.9f, 0.999f };
void JoinAlongW(const std::array<std::vector<Vec4>, kLevels>& at, float T, float loose, std::vector<ConvexPiece>& to4) {
    auto wrap = [&](int from, int to, bool both, ConvexPiece& out) { std::vector<Vec4> v; for (int side = both ? 0 : 1; side < 2; side++) for (int k = from; k <= to; k++) if ((side || kEnds[k] > 0) && (to - from < 4 || k == from || k == to || k == to - 2 || k == (from + to) / 2)) for (Vec4 x : at[k]) { if (!side) x.w = -x.w; v.push_back(x); } float much = 0; out = {}; return v.size() > 4 && WrapConvex(v, out, &much) ? much : 0.0f; };
    auto mirror = [](ConvexPiece c) { for (auto& v : c.verts) v.w = -v.w; for (auto& q : c.planes) q.first.w = -q.first.w; return c; };
    // How much there is between two places: exact when one is a smaller copy of the other, else a little less.
    double size[kLevels], between[kLevels] = {}; for (int k = 0; k < kLevels; k++) { std::vector<std::array<double, 3>> p; for (auto& v : at[k]) p.push_back({ v.x, v.y, v.z }); ConvexHull<3> h; size[k] = p.size() > 3 && h.Make(p) ? std::cbrt(std::fabs(h.Volume(p))) : 0; }
    for (int k = 0; k + 1 < kLevels; k++) { const double x = size[k], y = size[k + 1]; between[k] = T * (kEnds[k + 1] - kEnds[k]) * (x * x * x + x * x * y + x * y * y + y * y * y) / 4; }
    int last = 0; for (int from = 0; from + 1 < kLevels; from = last) {
        last = from; while (last + 1 < kLevels && !at[last].empty() && !at[last + 1].empty()) last++; if (last == from) { last++; continue; }
        const bool both = from == 0; ConvexPiece c; for (;; last = from + (last - from) / 2) { double sum = 0; for (int k = from; k < last; k++) sum += between[k] * (both ? 2 : 1); const float all = wrap(from, last, both, c); if (last == from + 1 || all <= sum * loose) break; }
        if (c.verts.empty()) continue; if (!both) to4.push_back(mirror(c)); to4.push_back(std::move(c));
    }
}
// The same for a small convex part of the inside.
void Model::Along(const std::vector<Corner>& part, std::vector<ConvexPiece>& out) const {
    std::array<std::vector<Vec4>, kLevels> at; const float T = thickness / 2; for (int k = 0; k < kLevels; k++) {
        auto put = [&](const Vec4& p, const Vec4& core, float reach) { const float x = std::min(kEnds[k] / reach, 1.0f); Vec4 v = core + (p - core) * std::sqrt(1 - x * x); v.w = T * kEnds[k]; for (auto& o : at[k]) if (Dot(o - v, o - v) < 4e-6f) return; at[k].push_back(v); };
        for (size_t i = 0; i < part.size(); i++) { if (part[i].reach >= kEnds[k]) put(part[i].p, part[i].core, part[i].reach); for (size_t j = i + 1; j < part.size(); j++) if ((part[i].reach < kEnds[k]) != (part[j].reach < kEnds[k])) { const float t = (kEnds[k] - part[i].reach) / (part[j].reach - part[i].reach); put(Lerp(part[i].p, part[j].p, t), Lerp(part[i].core, part[j].core, t), kEnds[k]); } }
    } JoinAlongW(at, T, 2.0f, out);
}
// Colliders for bodies. Their limbs and walls end at different places along W, and one hull around all of that would go on where nothing
// is seen any more. So the surface is cut at many W, and each hull holds what is seen of its part there. Where that stays convex it is one piece.
static std::vector<ConvexPiece> AlongW(const Model& m, const std::vector<std::vector<Station>>& runs, const std::vector<float>& reaches) {
    const float T = m.thickness / 2; static constexpr int kWays = 42; const auto& run = runs[0]; const size_t n = m.points.size(), count = m.triangles.size() / 3;
    std::vector<Vec4> ways; for (int i = 0; i < 27; i++) if (i != 13) ways.push_back(Normalize(Vec4((float)(i % 3 - 1), (float)(i / 3 % 3 - 1), (float)(i / 9 - 1), 0))); for (int i = 0; (int)ways.size() < kWays; i++) { const float y = 1 - 2 * (i + 0.5f) / (kWays - 26), a = i * 2.39996f, s = std::sqrt(1 - y * y); ways.push_back({ s * std::cos(a), y, s * std::sin(a), 0 }); }
    struct Part { std::vector<std::pair<Vec4, float>> planes; Vec4 low{ 1e9f, 1e9f, 1e9f, 0 }, high{ -1e9f, -1e9f, -1e9f, 0 }; }; std::vector<Part> parts;
    for (auto& h : m.hulls) { std::vector<std::array<double, 3>> p; for (auto& v : h) p.push_back({ v.x, v.y, v.z }); ConvexHull<3> hull; if (!hull.Make(p)) continue; Part q; for (auto& f : hull.facets) q.planes.push_back({ Vec4((float)f.n[0], (float)f.n[1], (float)f.n[2], 0), (float)f.d + 0.015f }); for (auto& v : h) for (int a = 0; a < 3; a++) { q.low[a] = std::min(q.low[a], v[a] - 0.015f); q.high[a] = std::max(q.high[a], v[a] + 0.015f); } parts.push_back(std::move(q)); }
    struct Far { std::array<float, kWays> d; std::array<Vec4, kWays> at; bool any = false; Far() { d.fill(-1e30f); } void Add(const Vec4& p, const std::vector<Vec4>& ways) { any = true; for (int k = 0; k < kWays; k++) if (const float x = p.x * ways[k].x + p.y * ways[k].y + p.z * ways[k].z; x > d[k] + 1e-6f) { d[k] = x; at[k] = p; } } };
    struct Flat { Vec4 v[4]; int n; }; using Slices = std::array<std::vector<Flat>, kLevels>; std::vector<Slices> cuts(parts.size());       // of the surface within each part
    std::vector<Vec4> lifted(n * run.size()); for (size_t k = 0; k < run.size(); k++) for (size_t i = 0; i < n; i++) lifted[k * n + i] = At(run[k], m.points[i], m.cores[i], reaches[i]);
    Cutting::Shared(kLevels, [&](size_t level) {
        const float w = T * kEnds[level] + 1e-6f; std::vector<Vec4> poly, next;
        for (size_t k = 0; k + 1 < run.size(); k++) for (size_t t = 0; t < count; t++) {
            uint32_t c[3] = { m.triangles[t * 3], m.triangles[t * 3 + 1], m.triangles[t * 3 + 2] }; const Vec4 *a = &lifted[k * n], *b = &lifted[(k + 1) * n]; if (std::min({ a[c[0]].w, a[c[1]].w, a[c[2]].w, b[c[0]].w, b[c[1]].w, b[c[2]].w }) > w || std::max({ a[c[0]].w, a[c[1]].w, a[c[2]].w, b[c[0]].w, b[c[1]].w, b[c[2]].w }) < w) continue; std::sort(c, c + 3);
            const Vec4* tets[3][4] = { { &a[c[0]], &a[c[1]], &a[c[2]], &b[c[2]] }, { &a[c[0]], &a[c[1]], &b[c[1]], &b[c[2]] }, { &a[c[0]], &b[c[0]], &b[c[1]], &b[c[2]] } };
            for (auto& q : tets) {
                const Vec4 *lo[4], *hi[4]; int l = 0, h = 0; for (auto* v : q) (v->w < w ? lo[l++] : hi[h++]) = v; if (!l || !h) continue; auto cut = [&](const Vec4* x, const Vec4* y) { return Lerp(*x, *y, (w - x->w) / (y->w - x->w)); };
                Vec4 flat[4]; int size = 0; if (l == 2) { flat[size++] = cut(lo[0], hi[0]); flat[size++] = cut(lo[0], hi[1]); flat[size++] = cut(lo[1], hi[1]); flat[size++] = cut(lo[1], hi[0]); } else for (int i = 0; i < 3; i++) flat[size++] = l == 1 ? cut(lo[0], hi[i]) : cut(lo[i], hi[0]);
                Vec4 low = flat[0], high = low; for (int i = 1; i < size; i++) for (int x = 0; x < 3; x++) { low[x] = std::min(low[x], flat[i][x]); high[x] = std::max(high[x], flat[i][x]); }
                for (size_t p = 0; p < parts.size(); p++) { const Part& part = parts[p]; bool away = false; for (int x = 0; x < 3; x++) away |= low[x] > part.high[x] || high[x] < part.low[x]; if (away) continue;
                    poly.assign(flat, flat + size); for (auto& s : part.planes) { bool out = false; for (auto& v : poly) out |= Dot(s.first, v) > s.second; if (!out) continue; next.clear(); for (size_t i = 0; i < poly.size(); i++) { const Vec4 &x = poly[i], &y = poly[(i + 1) % poly.size()]; const float d = Dot(s.first, x) - s.second, e = Dot(s.first, y) - s.second; if (d <= 0) next.push_back(x); if ((d < 0 && e > 0) || (d > 0 && e < 0)) next.push_back(Lerp(x, y, d / (d - e))); } poly.swap(next); if (poly.empty()) break; }
                    if (poly.size() < 3) continue; for (size_t i = 0; i < poly.size();) { Flat f; f.n = 0; f.v[f.n++] = poly[0]; for (i = std::max<size_t>(i, 1); i < poly.size() && f.n < 4; i++) f.v[f.n++] = poly[i]; while (f.n < 4) { f.v[f.n] = f.v[f.n - 1]; f.n++; } cuts[p][level].push_back(f); } }
            }
        }
    });
    auto volume = [](const Far& f) { if (!f.any) return 0.0; std::vector<std::array<double, 3>> p; for (auto& v : f.at) { bool twice = false; for (auto& q : p) twice |= std::fabs(q[0] - v.x) + std::fabs(q[1] - v.y) + std::fabs(q[2] - v.z) < 1e-4; if (!twice) p.push_back({ v.x, v.y, v.z }); } ConvexHull<3> h; return p.size() > 3 && h.Make(p) ? std::fabs(h.Volume(p)) : 0.0; };
    std::vector<std::vector<ConvexPiece>> made(parts.size()); Cutting::Shared(parts.size(), [&](size_t p) { std::function<void(const Slices&, int)> fit = [&](const Slices& cut, int depth) {
        // Doorways, rooms and what is left near the ends: it is divided where that leaves much less empty space.
        if (depth < 4 && !m.Moves()) {
            static const int look[] = { 0, 4, 7, 9 }; Vec4 low{ 1e9f, 1e9f, 1e9f, 0 }, high = low * -1; double own = 0, best = 0; int axis = 0; float place = 0; for (int k : look) { Far f; for (auto& x : cut[k]) for (int i = 0; i < x.n; i++) { f.Add(x.v[i], ways); for (int a = 0; a < 3; a++) { low[a] = std::min(low[a], x.v[i][a]); high[a] = std::max(high[a], x.v[i][a]); } } own += volume(f); } best = own * 0.85;
            if (own > 1e-5) for (int a = 0; a < 3; a++) if (high[a] - low[a] > 0.06f) for (int q = 1; q < 4; q++) {
                const float at = low[a] + (high[a] - low[a]) * q / 4; double sum = 0; for (int k : look) { Far l, h; for (auto& x : cut[k]) for (int i = 0; i < x.n; i++) { const Vec4 &u = x.v[i], &v = x.v[(i + 1) % x.n]; (u[a] < at ? l : h).Add(u, ways); if ((u[a] < at) != (v[a] < at)) { const Vec4 mid = Lerp(u, v, (at - u[a]) / (v[a] - u[a])); l.Add(mid, ways); h.Add(mid, ways); } } sum += volume(l) + volume(h); if (sum >= best) break; } if (sum < best) { best = sum; axis = a; place = at; } }
            if (own > 1e-5 && best < own * 0.85) { Slices half[2]; for (int k = 0; k < kLevels; k++) for (auto& x : cut[k]) for (int side = 0; side < 2; side++) { Vec4 v[8]; int n = 0; for (int i = 0; i < x.n; i++) { const Vec4 &u = x.v[i], &w = x.v[(i + 1) % x.n]; const float d = side ? place - u[axis] : u[axis] - place, e = side ? place - w[axis] : w[axis] - place; if (d <= 0) v[n++] = u; if ((d < 0 && e > 0) || (d > 0 && e < 0)) v[n++] = Lerp(u, w, d / (d - e)); } if (n < 3) continue; for (int i = 1; i + 1 < n; i += 2) half[side][k].push_back({ { v[0], v[i], v[i + 1], v[std::min(i + 2, n - 1)] }, 4 }); } fit(half[0], depth + 1); fit(half[1], depth + 1); return; }
        }
        std::array<Far, kLevels> far; for (int k = 0; k < kLevels; k++) for (auto& x : cut[k]) for (int i = 0; i < x.n; i++) far[k].Add(x.v[i], ways);
        std::array<std::vector<Vec4>, kLevels> at; for (int k = 0; k < kLevels; k++) if (far[k].any) for (Vec4 v : far[k].at) { v.w = T * kEnds[k]; bool twice = false; for (auto& o : at[k]) twice |= Dot(o - v, o - v) < 4e-6f; if (!twice) at[k].push_back(v); }
        JoinAlongW(at, T, 1.2f, made[p]);
    }; fit(cuts[p], 0); });
    std::vector<ConvexPiece> r; for (auto& m2 : made) for (auto& c : m2) r.push_back(std::move(c)); return r;
}
Mesh4D Model::Build(int only, ModelRig* rig) const {
    if (!solid.empty()) {       // a piece
        Mesh4D m; std::vector<uint32_t> to(solid.size(), ~0u); for (size_t t = 0; t + 3 < solidTets.size(); t += 4) if (only < 0 || looks[t / 4] == only) for (int k = 0; k < 4; k++) { const uint32_t i = solidTets[t + k]; if (to[i] == ~0u) { to[i] = (uint32_t)m.verts.size(); m.verts.push_back(solid[i]); m.verts.back().p -= pivot; } m.tets.push_back(to[i]); }
        std::vector<Vec4> corners; for (auto& c : shell) corners.push_back(c - pivot); Mass mass; ConvexPiece c; if (Wrap(corners, c, mass)) { for (auto& e : c.edges) { m.edges.push_back(c.verts[e.first]); m.edges.push_back(c.verts[e.second]); } m.pieces.push_back(std::move(c)); }
        if (mass.v > 1e-12) { m.hasMass = true; for (int i = 0; i < 4; i++) { m.centroid[i] = (float)(mass.first[i] / mass.v); m.moment[i] = std::max((float)(mass.second[i] / mass.v) - m.centroid[i] * m.centroid[i], 1e-6f); } }
        for (auto& v : m.verts) { m.radius = std::max(m.radius, Length(v.p)); for (int i = 0; i < 4; i++) m.halfExtent[i] = std::max(m.halfExtent[i], std::fabs(v.p[i])); } return m;
    }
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
    const bool body = shape == Body && cores.size() == points.size(); const auto reaches = body ? Reaches() : std::vector<float>(); auto core = [&](uint32_t p) { return body ? cores[p] : Vec4(); }; auto reach = [&](uint32_t p) { return body ? reaches[p] : 1.0f; };
    const auto runs = Stations();
    // For models that move: the corner and station that each vertex and outline came from.
    std::map<const Station*, uint32_t> stationOf; auto follow = [&](std::vector<ModelRig::From>& to, const Station& s, uint32_t corner) { auto f = stationOf.emplace(&s, (uint32_t)rig->stations.size()); if (f.second) rig->stations.push_back(s); to.push_back({ f.first->second, corner }); };
    if (rig) { rig->stations.clear(); rig->corners.clear(); rig->verts.clear(); rig->edges.clear(); rig->thickness = thickness; rig->body = body; rig->surface = (uint32_t)corners.size(); for (auto& c : corners) rig->corners.push_back({ points[c.point], c.n, weights[c.point], core(c.point), reach(c.point) }); }
    for (auto& r : runs) {
        const uint32_t base = (uint32_t)m.verts.size(), n = (uint32_t)corners.size();
        for (auto& s : r) for (auto& c : corners) { Vertex4 v; v.p = At(s, points[c.point], core(c.point), reach(c.point)); v.n = NormalAt(s, points[c.point], c.n, core(c.point), reach(c.point)); v.t = c.uv; m.verts.push_back(v); if (rig) follow(rig->verts, s, uint32_t(&c - corners.data())); }
        for (size_t k = 0; k + 1 < r.size(); k++) for (size_t t = 0; t < count; t++) {
            if ((only >= 0 && looks[t] != only) || Dot(flat[t], flat[t]) < 1e-20f) continue;
            uint32_t c[3] = { index[t * 3], index[t * 3 + 1], index[t * 3 + 2] }; std::sort(c, c + 3, [&](uint32_t a, uint32_t b) { return corners[a].point < corners[b].point; });      // neighbours then divide their common side alike
            uint32_t a[3], b[3]; for (int i = 0; i < 3; i++) { a[i] = base + (uint32_t)k * n + c[i]; b[i] = a[i] + n; } const bool from = r[k].s <= 0 && !body, to = r[k + 1].s <= 0 && !body;      // a body does not end in one point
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
    struct Line { Vec4 a, b; Skeleton::Weight wa, wb; Vec4 ca, cb; float ra = 1, rb = 1; }; auto weight = [&](uint32_t p) { return rig ? weights[p] : Skeleton::Weight(); }; std::vector<Line> lines3; const size_t skip = sharp.size() / 600 + 1; for (size_t i = 0; i < sharp.size(); i += skip) lines3.push_back({ points[sharp[i].first], points[sharp[i].second], weight(sharp[i].first), weight(sharp[i].second), core(sharp[i].first), core(sharp[i].second), reach(sharp[i].first), reach(sharp[i].second) });
    if (sharp.size() < 12) for (size_t t = 0; t < count; t++) for (int axis = 0; axis < 3; axis++) {       // smooth models: where three planes through the middle cut them
        if (only >= 0 && looks[t] != only) continue; Vec4 q[2], in[2]; float far[2] = { 1, 1 }; Skeleton::Weight w[2]; int n = 0; for (int k = 0; k < 3; k++) { const Vec4 &a = tri(t, k), &b = tri(t, (k + 1) % 3); const float d = a[axis] - 1e-4f, e = b[axis] - 1e-4f; if ((d < 0) != (e < 0) && n < 2) { w[n] = Skeleton::Merge(weight(triangles[t * 3 + k]), weight(triangles[t * 3 + (k + 1) % 3]), d / (d - e)); const uint32_t i = triangles[t * 3 + k], j = triangles[t * 3 + (k + 1) % 3]; in[n] = Lerp(core(i), core(j), d / (d - e)); far[n] = reach(i) + (reach(j) - reach(i)) * d / (d - e); q[n++] = Lerp(a, b, d / (d - e)); } } if (n == 2) lines3.push_back({ q[0], q[1], w[0], w[1], in[0], in[1], far[0], far[1] });
    }
    std::vector<const Station*> rings; for (float want : { -0.7f, 0.0f, 0.7f }) { const Station* best = nullptr; for (auto& r : runs) for (auto& s : r) if (s.s > 0.3f && (!best || std::fabs(s.w - want * thickness / 2) < std::fabs(best->w - want * thickness / 2))) best = &s; if (best && (rings.empty() || rings.back()->w < best->w - 1e-5f)) rings.push_back(best); }
    auto draw = [&](const Station& s, const Vec4& p, uint32_t corner, const Vec4& in, float far) { m.edges.push_back(At(s, p, in, far)); if (rig) follow(rig->edges, s, corner); };
    const uint32_t first = rig ? (uint32_t)rig->corners.size() : 0; if (rig) for (auto& l : lines3) { rig->corners.push_back({ l.a, {}, l.wa, l.ca, l.ra }); rig->corners.push_back({ l.b, {}, l.wb, l.cb, l.rb }); }
    for (auto* s : rings) for (size_t i = 0; i < lines3.size(); i++) { draw(*s, lines3[i].a, first + (uint32_t)i * 2, lines3[i].ca, lines3[i].ra); draw(*s, lines3[i].b, first + (uint32_t)i * 2 + 1, lines3[i].cb, lines3[i].rb); }
    const size_t lines = std::max<size_t>(1, sharp.size() / 12); for (size_t i = 0; i < sharp.size(); i += lines) { const uint32_t p = sharp[i].first, corner = rig ? (uint32_t)rig->corners.size() : 0; if (rig) rig->corners.push_back({ points[p], {}, weights[p], core(p), reach(p) }); for (auto& r : runs) for (size_t k = 0; k + 1 < r.size(); k++) { draw(r[k], points[p], corner, core(p), reach(p)); draw(r[k + 1], points[p], corner, core(p), reach(p)); } }
    // For collisions. A part that contains the middle of the model stays convex along W. Others move towards the middle as they shrink, so each stretch gets its own.
    Mass mass; const auto few = Runs(*this, 4);
    for (auto& h : hulls) {
        std::vector<std::array<double, 3>> p; for (auto& v : h) p.push_back({ v.x, v.y, v.z }); ConvexHull<3> flat3; if (!flat3.Make(p)) continue; bool whole = twist == 0; for (auto& f : flat3.facets) whole &= f.d > -1e-4 || shape == Straight || body;
        std::vector<Vec4> middle; std::vector<float> far; if (body) { for (auto& v : h) { size_t best = 0; float d = 1e30f; for (size_t i = 0; i < points.size(); i++) if (const Vec4 q = points[i] - v; Dot(q, q) < d) { d = Dot(q, q); best = i; } middle.push_back(v + cores[best] - points[best]); far.push_back(reaches[best]); } }
        std::vector<std::vector<Run>> stretches; if (whole) stretches.push_back(few); else for (auto& r : few) for (size_t k = 0; k + 1 < r.size(); k++) stretches.push_back({ { r[k], r[k + 1] } });
        for (auto& s : stretches) { ConvexPiece c; if (Extrude(h, s, c, mass, middle, far)) m.pieces.push_back(std::move(c)); }
    }
    if (body && twist == 0 && runs.size() == 1) if (auto exact = AlongW(*this, runs, reaches); !exact.empty()) m.pieces = std::move(exact);
    if (mass.v > 1e-12) { m.hasMass = true; for (int i = 0; i < 4; i++) { m.centroid[i] = (float)(mass.first[i] / mass.v); if (std::fabs(m.centroid[i]) < 1e-4f) m.centroid[i] = 0; m.moment[i] = std::max((float)(mass.second[i] / mass.v) - m.centroid[i] * m.centroid[i], 1e-6f); } }
    // Vertices that no tetrahedron uses would only cost memory, and make the bounds too large.
    std::vector<uint32_t> to(m.verts.size(), ~0u); std::vector<Vertex4> used; std::vector<ModelRig::From> from; for (uint32_t& i : m.tets) { if (to[i] == ~0u) { to[i] = (uint32_t)used.size(); used.push_back(m.verts[i]); if (rig) from.push_back(rig->verts[i]); } i = to[i]; } m.verts = std::move(used); if (rig) rig->verts = std::move(from);
    m.closed = closed; for (auto& v : m.verts) { m.radius = std::max(m.radius, Length(v.p)); for (int i = 0; i < 4; i++) m.halfExtent[i] = std::max(m.halfExtent[i], std::fabs(v.p[i])); }
    return m;
}

static uint64_t bendVersions = 0;
void ModelBend::Now(Mesh4D& m) const { const uint64_t version = m.version; const float radius = m.radius; const Vec4 half = m.halfExtent; rig->Apply(joints, m); m.version = version; m.radius = radius; m.halfExtent = half; }
bool ModelRig::Later(std::vector<std::vector<Affine4>>& joints, Mesh4D& out) const {
    auto self = weak_from_this().lock(); if (!self || !out.rest || joints.empty() || joints[0].empty()) return false; const size_t count = joints[0].size();
    if (!extent || extent->low.size() != count + 1) {
        auto e = std::make_shared<Extent>(); e->low.assign(count + 1, Vec4(1, 1, 1, 1) * 1e30f); e->high.assign(count + 1, Vec4(1, 1, 1, 1) * -1e30f); e->sum.resize(count + 1); for (auto& s : stations) e->turned |= s.a != 0 || s.da != 0;       // the last one: what never moves
        for (size_t i = 0; i < corners.size(); i++) {
            auto& c = corners[i]; bool any = false; auto add = [&](size_t j, float part) {
                any = true; for (int k = 0; k < 3; k++) { e->low[j][k] = std::min({ e->low[j][k], c.p[k], body ? c.core[k] : c.p[k] }); e->high[j][k] = std::max({ e->high[j][k], c.p[k], body ? c.core[k] : c.p[k] }); } if (i < surface) e->sum[j] += Vec4(c.p.x, c.p.y, c.p.z, 1) * part; };
            if (c.weight.part[0] >= 0.9999f) add(c.weight.joint[0], 1); else for (int k = 0; k < 4; k++) if (c.weight.part[k] > 0) add(c.weight.joint[k], c.weight.part[k]); if (!any) add(count, 1); if (i < surface) e->all += c.p;
        }
        for (auto& v : verts) e->ana = std::max(e->ana, std::fabs(stations[v.station].w * corners[v.corner].reach)); extent = e;
    }
    if (extent->turned) return false; auto b = std::make_shared<ModelBend>(); b->rig = self; const bool one = joints.size() < stations.size(); const size_t lists = one ? 1 : stations.size(); Vec4 low = Vec4(1, 1, 1, 1) * 1e30f, high = low * -1.0f;
    for (size_t k = 0; k < lists; k++) {
        Vec4 sum; for (size_t j = 0; j <= count; j++) {
            const Affine4 m = j < count ? joints[k][j] : Affine4(); const Vec4& s = extent->sum[j]; for (int i = 0; i < 3; i++) sum[i] += m.m[i][0] * s.x + m.m[i][1] * s.y + m.m[i][2] * s.z + m.t[i] * s.w; if (extent->low[j].x > extent->high[j].x) continue;
            const Vec4 mid = (extent->low[j] + extent->high[j]) * 0.5f, half = (extent->high[j] - extent->low[j]) * 0.5f;
            for (int i = 0; i < 3; i++) { const float at = m.m[i][0] * mid.x + m.m[i][1] * mid.y + m.m[i][2] * mid.z + m.t[i], far = std::fabs(m.m[i][0]) * half.x + std::fabs(m.m[i][1]) * half.y + std::fabs(m.m[i][2]) * half.z; low[i] = std::min(low[i], at - far); high[i] = std::max(high[i], at + far); }
        }
        Vec4 c = (sum - extent->all) / (float)std::max(surface, 1u); c.w = 0; b->centers.push_back(c); for (int i = 0; i < 3; i++) { low[i] = std::min(low[i], c[i]); high[i] = std::max(high[i], c[i]); }        // shrinks towards this, or towards the cores
    }
    Vec4 half; for (int i = 0; i < 3; i++) half[i] = std::max(std::fabs(low[i]), std::fabs(high[i])); half.w = extent->ana; out.halfExtent = half; out.radius = Length(half); out.version = ++bendVersions; b->joints = joints; out.bend = b; return true;
}

void ModelRig::Apply(const std::vector<std::vector<Affine4>>& joints, Mesh4D& out) const {
    out.bend = nullptr; out.version = ++bendVersions; const size_t n = corners.size(); const bool one = joints.size() < stations.size();
    std::vector<Vec4> p(one ? n : n * stations.size()), normal(p.size()), center(one ? 1 : stations.size()), core(body ? p.size() : 0);
    for (size_t k = 0; k < center.size(); k++) {
        // Bones move the 3D points. The ends along W shrink towards the middle of the model, wherever that went.
        Affine4 mixed; Mat4 turn; const Skeleton::Weight* before = nullptr; Vec4 sum;
        for (size_t i = 0; i < n; i++) {
            auto& c = corners[i]; if (!before || memcmp(before, &c.weight, sizeof c.weight)) {
                before = &c.weight; mixed = Skeleton::Mix(joints[k], c.weight); const Vec4 a = mixed.m.Col(0), b = mixed.m.Col(1), d = mixed.m.Col(2);     // normals: right also where bones stretch
                turn.SetCol(0, Cross3(b, d)); turn.SetCol(1, Cross3(d, a)); turn.SetCol(2, Cross3(a, b)); turn.SetCol(3, { 0, 0, 0, 1 });
            }
            p[k * n + i] = mixed.Point(c.p); if (body) core[k * n + i] = mixed.Point(c.core); normal[k * n + i] = c.n.w != 0 ? c.n : Normalize(turn * c.n); if (i < surface) sum += p[k * n + i] - c.p;
        }
        center[k] = sum / (float)std::max(surface, 1u);
    }
    auto place = [&](const From& f, const Vec4*& q) { const size_t k = one ? 0 : f.station; q = &p[k * n + f.corner]; return center[k]; };
    auto inner = [&](const Vec4* q, const Vec4& c) { return body ? core[q - p.data()] - c : Vec4(); };
    out.radius = 0; out.halfExtent = {};
    for (size_t i = 0; i < verts.size(); i++) {
        const Vec4* q; const Vec4 c = place(verts[i], q); auto& s = stations[verts[i].station]; auto& v = out.verts[i]; const Vec4 at = *q - c, d = normal[q - p.data()];
        const Vec4 in = inner(q, c); const float far = corners[verts[i].corner].reach; v.p = At(s, at, in, far); v.n = d.w != 0 ? d : NormalAt(s, at, d, in, far); v.p.x += c.x; v.p.y += c.y; v.p.z += c.z; out.radius = std::max(out.radius, Dot(v.p, v.p)); for (int k = 0; k < 4; k++) out.halfExtent[k] = std::max(out.halfExtent[k], std::fabs(v.p[k]));
    }
    out.radius = std::sqrt(out.radius);
    for (size_t i = 0; i < edges.size(); i++) { const Vec4* q; const Vec4 c = place(edges[i], q); Vec4 v = At(stations[edges[i].station], *q - c, inner(q, c), corners[edges[i].corner].reach); v.x += c.x; v.y += c.y; v.z += c.z; out.edges[i] = v; }
}

static const char* const kShapes[] = { "Rounded", "Tapered", "Straight", "Body" };
Json Model::Save() const {
    auto list = [](size_t n, auto value) { Json j = Json::MakeArray(); for (size_t i = 0; i < n; i++) j.arr.push_back(Json(std::round(value(i) * 1e5) / 1e5)); return j; };
    auto places = [&](const std::vector<Vec4>& v) { return list(v.size() * 3, [&](size_t i) { return (double)v[i / 3][i % 3]; }); };
    Json j = Json::MakeObject(); j.Set("format", "4DSpace model"); j.Set("version", 1.0); j.Set("source", source); j.Set("shape", kShapes[shape]); j.Set("thickness", (double)thickness); j.Set("twist", (double)twist);
    Json mats = Json::MakeArray(); for (auto& l : materials) { Json k = Json::MakeObject(); k.Set("name", l.name); k.Set("texture", l.texture); k.Set("color", list(4, [&](size_t i) { return (double)l.color[(int)i]; })); k.Set("emissive", list(4, [&](size_t i) { return (double)l.emissive[(int)i]; })); k.Set("roughness", (double)l.roughness); k.Set("blend", (double)l.blend); mats.arr.push_back(k); }
    j.Set("materials", mats);
    if (!solid.empty()) {
        auto four = [](const std::vector<Vec4>& v) { Json k = Json::MakeArray(); for (auto& q : v) for (int a = 0; a < 4; a++) k.arr.push_back(Json(std::round((double)q[a] * 1e5) / 1e5)); return k; };
        Vec4 lo = solid[0].p, hi = lo; bool mapped = false; for (auto& v : solid) { mapped |= v.t.w > 0; for (int a = 0; a < 4; a++) { lo[a] = std::min(lo[a], v.p[a]); hi[a] = std::max(hi[a], v.p[a]); } }
        Packed p; for (auto& v : solid) { for (int a = 0; a < 4; a++) p.Part(hi[a] > lo[a] ? (v.p[a] - lo[a]) / (hi[a] - lo[a]) : 0); for (int a = 0; a < 4; a++) p.bytes.push_back((unsigned char)(int)std::lround(std::clamp(v.n[a], -1.0f, 1.0f) * 127 + 127)); if (mapped) for (int a : { 0, 1, 3 }) p.Number(std::llround((double)std::clamp(v.t[a], -1e6f, 1e6f) * 4096)); }
        int64_t last = 0; for (uint32_t i : solidTets) { p.Number((int64_t)i - last); last = i; } for (int l : looks) p.Number(l);
        j.Set("solid", (double)solid.size()); j.Set("tetrahedra", (double)(solidTets.size() / 4)); j.Set("mapped", mapped); j.Set("box", four({ lo, hi })); j.Set("data", p.Text()); j.Set("shell", four(shell)); j.Set("pivot", four({ pivot })); if (bone >= 0) j.Set("bone", (double)bone); return j;
    }
    j.Set("points", places(points)); j.Set("triangles", list(triangles.size(), [&](size_t i) { return (double)triangles[i]; })); j.Set("looks", list(looks.size(), [&](size_t i) { return (double)looks[i]; }));
    j.Set("uvs", list(uvs.size() * 2, [&](size_t i) { return (double)uvs[i / 2][i % 2]; })); Json h = Json::MakeArray(); for (auto& p : hulls) h.arr.push_back(places(p)); j.Set("hulls", h); j.Set("grid", (double)grid); j.Set("depth", list(depth.size(), [&](size_t i) { return (double)depth[i]; }));
    if (shape == Body && cores.size() == points.size()) j.Set("cores", places(cores));
    if (Moves()) { j.Set("skeleton", skeleton.Save()); j.Set("weightJoints", list(weights.size() * 4, [&](size_t i) { return (double)weights[i / 4].joint[i % 4]; })); j.Set("weights", list(weights.size() * 4, [&](size_t i) { return (double)weights[i / 4].part[i % 4]; })); }
    return j;
}
bool Model::Load(const Json& j, std::string& error) {
    auto fail = [&](const char* why) { error = why; return false; }; auto text = [&](const Json& o, const char* n) { auto* f = o.Find(n); return f ? f->StringOr("") : std::string(); }; auto number = [&](const Json& o, const char* n, float d) { auto* f = o.Find(n); return f ? (float)f->FloatOr(d) : d; };
    auto numbers = [&](const Json& o, const char* n) { std::vector<float> r; if (auto* f = o.Find(n)) for (auto& x : f->arr) r.push_back((float)x.FloatOr(0)); return r; };
    auto places = [](const std::vector<float>& v) { std::vector<Vec4> r(v.size() / 3); for (size_t i = 0; i < r.size(); i++) r[i] = { v[i * 3], v[i * 3 + 1], v[i * 3 + 2], 0 }; return r; };
    if (text(j, "format") != "4DSpace model") return fail("this is not a 4D model"); source = text(j, "source"); for (int i = 0; i < 4; i++) if (text(j, "shape") == kShapes[i]) shape = i; thickness = std::clamp(number(j, "thickness", 0.6f), 0.001f, 100.0f); twist = std::clamp(number(j, "twist", 0), -1440.0f, 1440.0f);
    if (auto* m = j.Find("materials")) for (auto& k : m->arr) { Look l; l.name = text(k, "name"); l.texture = text(k, "texture"); auto c = numbers(k, "color"), e = numbers(k, "emissive"); for (int i = 0; i < 4; i++) { if (c.size() == 4) l.color[i] = c[i]; if (e.size() == 4) l.emissive[i] = e[i]; } l.roughness = number(k, "roughness", 0.6f); l.blend = std::clamp((int)number(k, "blend", 0), 0, 3); materials.push_back(l); }
    auto readLooks = [&](size_t n) { if (materials.empty()) materials.emplace_back(); for (float x : numbers(j, "looks")) looks.push_back(std::clamp((int)x, 0, (int)materials.size() - 1)); looks.resize(n); };
    if (j.Find("solid")) {
        auto four = [&](const char* n) { const auto v = numbers(j, n); std::vector<Vec4> q(v.size() / 4); for (size_t i = 0; i < q.size(); i++) q[i] = { v[i * 4], v[i * 4 + 1], v[i * 4 + 2], v[i * 4 + 3] }; return q; };
        const double count = number(j, "solid", 0), tets = number(j, "tetrahedra", 0); const auto box = four("box"); const auto* data = j.Find("data"); if (!(count >= 1 && tets >= 1) || !data || data->type != Json::String || box.size() != 2) return fail("its surface is damaged");
        Packed p; if (!p.Read(data->str) || count * 12 + tets * 5 > (double)p.bytes.size()) return fail("its surface is damaged"); const bool mapped = j.Find("mapped") && j.Find("mapped")->BoolOr(false);
        for (size_t i = 0; i < (size_t)count; i++) { Vertex4 v; for (int a = 0; a < 4; a++) v.p[a] = box[0][a] + (box[1][a] - box[0][a]) * p.Part(); for (int a = 0; a < 4; a++) v.n[a] = (p.Byte() - 127) / 127.0f; v.n = Dot(v.n, v.n) > 1e-6f ? Normalize(v.n) : Axis(1); if (mapped) for (int a : { 0, 1, 3 }) v.t[a] = (float)((double)p.Number() / 4096); solid.push_back(v); }
        int64_t last = 0; for (size_t i = 0; i < (size_t)tets * 4; i++) { last += p.Number(); if (last < 0 || last >= (int64_t)solid.size()) return fail("a tetrahedron has a corner that does not exist"); solidTets.push_back((uint32_t)last); } if (materials.empty()) materials.emplace_back(); for (size_t i = 0; i < (size_t)tets; i++) looks.push_back((int)std::clamp<int64_t>(p.Number(), 0, (int64_t)materials.size() - 1)); if (p.bad) return fail("its surface is damaged");
        shell = four("shell"); if (const auto q = four("pivot"); q.size() == 1) pivot = q[0]; bone = (int)std::clamp(number(j, "bone", -1), -1.0f, 1e6f); return true;
    }
    points = places(numbers(j, "points")); if (auto* t = j.Find("triangles")) for (auto& x : t->arr) { const double i = x.type == Json::Number ? x.num : -1; if (!(i >= 0 && i < (double)points.size())) return fail("a triangle has a corner that does not exist"); triangles.push_back((uint32_t)i); } if (triangles.empty() || triangles.size() % 3) return fail("it has no triangles");
    auto uv = numbers(j, "uvs"); if (uv.size() == triangles.size() * 2) for (size_t i = 0; i < uv.size(); i += 2) uvs.push_back({ uv[i], uv[i + 1], 0, 0 });
    readLooks(triangles.size() / 3);
    if (auto* h = j.Find("hulls")) for (auto& p : h->arr) { std::vector<float> v; for (auto& x : p.arr) v.push_back((float)x.FloatOr(0)); hulls.push_back(places(v)); }
    grid = std::clamp((int)number(j, "grid", 0), 0, 64); depth = numbers(j, "depth"); Measure(); if (shape == Body) { cores = places(numbers(j, "cores")); if (!j.Find("skeleton")) Divide(); if (cores.size() != points.size()) FindCores(); }
    if (auto* s = j.Find("skeleton")) {
        if (!skeleton.Load(*s, error)) return false; const auto a = numbers(j, "weightJoints"), b = numbers(j, "weights"); if (a.size() != points.size() * 4 || b.size() != a.size()) return fail("the weights of its bones are damaged");
        for (size_t i = 0; i < points.size(); i++) { Skeleton::Weight w; float sum = 0; for (int k = 0; k < 4; k++) if (const float x = b[i * 4 + k], n = a[i * 4 + k]; x > 0) { if (!(n >= 0 && n < (float)skeleton.joints.size())) return fail("a point follows a bone that does not exist"); w.joint[k] = (int)n; w.part[k] = x; sum += x; } if (sum > 0) for (float& x : w.part) x /= sum; weights.push_back(w); }
    }
    return true;
}

// ---------------------------------------------------------------- the models of the project

namespace {
std::map<std::string, std::unique_ptr<Model>> models; std::map<std::string, const Mesh4D*> meshes; std::map<std::string, std::shared_ptr<ModelRig>> rigs; std::vector<std::unique_ptr<Mesh4D>> built;     // meshes stay: the graphics card's copies are found by their address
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
    auto rig = m->Moves() ? std::make_shared<ModelRig>() : nullptr; auto made = std::make_unique<Mesh4D>(m->Build(part, rig.get())); if (made->tets.empty()) return nullptr; if (rig) rigs[name] = std::move(rig); built.push_back(std::move(made)); built.back()->name = name; return r = built.back().get();
}
const ModelRig* Models::Rig(const std::string& name) { if (!Mesh(name)) return nullptr; auto i = rigs.find(name); return i == rigs.end() ? nullptr : i->second.get(); }
void Models::Forget() { for (auto& m : meshes) ForgetConvex(m.first); Human::Forget(); models.clear(); meshes.clear(); rigs.clear(); }
bool Models::Write(const std::string& name, const Model& given, std::string& error) { Model m = given; m.Divide(); if (m.shape == Model::Body && m.cores.size() != m.points.size()) m.FindCores(); if (!Assets::SafeName(name) || name.find('#') != std::string::npos) { error = "'" + name + "' cannot be used as a name"; return false; } if (!WriteTextFile(PathOf(name), m.Save().Dump())) { error = "could not write " + PathOf(name); return false; } Forget(); return true; }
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
