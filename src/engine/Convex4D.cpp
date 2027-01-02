#include "Convex4D.h"
#include "Mesh4D.h"
#include <array>
#include <functional>
#include <map>
#include <memory>

namespace {
// The solver runs in double precision: penetrations are millimetres while floors are tens of metres wide.
struct D4 {
    double x[4] = {};
    double& operator[](int i) { return x[i]; }
    double operator[](int i) const { return x[i]; }
};
D4 operator+(const D4& a, const D4& b) { D4 r; for (int i = 0; i < 4; i++) r[i] = a[i] + b[i]; return r; }
D4 operator-(const D4& a, const D4& b) { D4 r; for (int i = 0; i < 4; i++) r[i] = a[i] - b[i]; return r; }
D4 operator*(const D4& a, double s) { D4 r; for (int i = 0; i < 4; i++) r[i] = a[i] * s; return r; }
double dot(const D4& a, const D4& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]; }
double len(const D4& a) { return std::sqrt(dot(a, a)); }
D4 toD(const Vec4& v) { D4 r; for (int i = 0; i < 4; i++) r[i] = v[i]; return r; }
Vec4 toF(const D4& v) { return { (float)v[0], (float)v[1], (float)v[2], (float)v[3] }; }
D4 cross(const D4& a, const D4& b, const D4& c) {
    auto det = [&](int i, int j, int k) { return a[i] * (b[j] * c[k] - b[k] * c[j]) - a[j] * (b[i] * c[k] - b[k] * c[i]) + a[k] * (b[i] * c[j] - b[j] * c[i]); };
    D4 r; r[0] = det(1, 2, 3); r[1] = -det(0, 2, 3); r[2] = det(0, 1, 3); r[3] = -det(0, 1, 2); return r;
}

// A shape in the solver's frame: world point = rot * (scale * local) + origin.
struct Hull {
    const ConvexShape* s; D4 col[4]; D4 scale, origin; double radius;
    Hull(const ConvexInstance& c, const D4& ref) : s(c.shape), radius(c.radius) {
        for (int i = 0; i < 4; i++) { col[i] = toD(c.rot.Col(i)); scale[i] = std::max((double)std::fabs(c.scale[i]), 1e-6); }
        origin = toD(c.origin) - ref;
    }
    D4 World(const D4& l) const { D4 r = origin; for (int i = 0; i < 4; i++) r = r + col[i] * (l[i] * scale[i]); return r; }
    D4 LocalDir(const D4& d) const { D4 r; for (int i = 0; i < 4; i++) r[i] = dot(d, col[i]) * scale[i]; return r; }   // for supports
    D4 Local(const D4& p) const { D4 q = p - origin, r; for (int i = 0; i < 4; i++) r[i] = dot(q, col[i]) / scale[i]; return r; }

    D4 LocalSupport(const D4& d) const {
        const double h = 0.5; D4 r;
        auto round = [&](std::initializer_list<int> ax) {
            double l = 0; for (int i : ax) l += d[i] * d[i];
            l = std::sqrt(l); if (l > 1e-12) for (int i : ax) r[i] = d[i] / l * h;
        };
        auto flat = [&](int i) { r[i] = d[i] > 0 ? h : -h; };
        switch (s->kind) {
        case ConvexShape::Polytope: {
            Vec4 f = toF(d * (1 / std::max(len(d), 1e-30))); int best = 0; float bd = -1e30f;
            for (int i = 0; i < (int)s->verts.size(); i++) { float q = Dot(s->verts[i], f); if (q > bd) { bd = q; best = i; } }
            return toD(s->verts[best]);
        }
        case ConvexShape::Ball: round({ 0, 1, 2, 3 }); break;
        case ConvexShape::Spherinder: round({ 0, 2, 3 }); flat(1); break;
        case ConvexShape::Cubinder: round({ 0, 2 }); flat(1); flat(3); break;
        case ConvexShape::Duocylinder: round({ 0, 2 }); round({ 1, 3 }); break;
        case ConvexShape::Hypercone: {
            double side = std::sqrt(d[0] * d[0] + d[2] * d[2] + d[3] * d[3]);
            if (d[1] * h > -d[1] * h + side * h) { r[1] = h; break; }
            round({ 0, 2, 3 }); r[1] = -h; break;
        }
        }
        return r;
    }
    // Corners and flat cells where they are now, worked out once for a pair.
    struct Flat { D4 n; double d; }; mutable std::vector<D4> corners; mutable std::vector<Flat> flats;
    const std::vector<D4>& Corners() const { if (corners.empty()) { corners.reserve(s->verts.size()); for (auto& v : s->verts) corners.push_back(World(toD(v))); } return corners; }
    std::vector<Flat>& Flats() const {
        if (flats.empty()) { flats.reserve(s->planes.size()); for (auto& p : s->planes) { D4 n; for (int i = 0; i < 4; i++) n = n + col[i] * (p.n[i] / scale[i]); const double l = 1 / len(n); n = n * l; flats.push_back({ n, p.d * l + dot(n, origin) }); } }
        return flats;
    }
    D4 Core(const D4& d) const { return World(LocalSupport(LocalDir(d))); }       // support without the rounding radius
    double Height(const D4& n) const { return dot(Core(n), n); }

    // Clips the segment a + t*d, t in [t0, t1], against the shape grown by a small margin.
    bool Clip(const D4& wa, const D4& wd, double& t0, double& t1, double m = 0.002) const {
        if (s->kind == ConvexShape::Polytope) {
            auto& f = Flats();
            for (size_t i = 0; i < f.size(); i++) {
                const double c = dot(f[i].n, wa) - f[i].d - m, v = dot(f[i].n, wd); bool in = true;
                if (std::fabs(v) < 1e-12) in = c <= 0; else { const double t = -c / v; if (v > 0) t1 = std::min(t1, t); else t0 = std::max(t0, t); in = t0 <= t1; }
                if (!in) { if (i) std::swap(f[i], f[i / 2]); return false; }         // it will probably cut off the next one too: ask it earlier
            }
            return true;
        }
        D4 a = Local(wa), d = Local(wa + wd) - a;
        auto half = [&](double c, double v) {                                       // c + v*t <= 0
            if (std::fabs(v) < 1e-12) return c <= 0;
            double t = -c / v; if (v > 0) t1 = std::min(t1, t); else t0 = std::max(t0, t);
            return t0 <= t1;
        };
        auto slab = [&](int i) { double h = 0.5 + m / scale[i]; return half(a[i] - h, d[i]) && half(-a[i] - h, -d[i]); };
        auto ball = [&](std::initializer_list<int> ax) {
            double A = 0, B = 0, C = 0, r = 1e30;
            for (int i : ax) { A += d[i] * d[i]; B += a[i] * d[i]; C += a[i] * a[i]; r = std::min(r, scale[i]); }
            r = 0.5 + m / r; C -= r * r;
            if (A < 1e-18) return C <= 0;
            double q = B * B - A * C; if (q < 0) return false;
            q = std::sqrt(q); t0 = std::max(t0, (-B - q) / A); t1 = std::min(t1, (-B + q) / A);
            return t0 <= t1;
        };
        switch (s->kind) {
        case ConvexShape::Polytope: break;
        case ConvexShape::Ball: return ball({ 0, 1, 2, 3 });
        case ConvexShape::Spherinder: return slab(1) && ball({ 0, 2, 3 });
        case ConvexShape::Cubinder: return slab(1) && slab(3) && ball({ 0, 2 });
        case ConvexShape::Duocylinder: return ball({ 0, 2 }) && ball({ 1, 3 });
        case ConvexShape::Hypercone: {
            // Inside: |xzw| <= g(t), g linear in t and not negative. The set of such t is an interval.
            if (!slab(1)) return false;
            double g0 = (0.5 - a[1]) * 0.5 + m / std::min({ scale[0], scale[2], scale[3] }), g1 = -d[1] * 0.5;
            if (!half(-g0, -g1)) return false;
            double A = -g1 * g1, B = -g0 * g1, C = -g0 * g0;
            for (int i : { 0, 2, 3 }) { A += d[i] * d[i]; B += a[i] * d[i]; C += a[i] * a[i]; }
            if (std::fabs(A) < 1e-14) return half(C, 2 * B);
            double q = B * B - A * C;
            if (A > 0) { if (q < 0) return false; q = std::sqrt(q); t0 = std::max(t0, (-B - q) / A); t1 = std::min(t1, (-B + q) / A); }
            else if (q > 0) {                                                        // steeper than the cone: outside between the roots
                q = std::sqrt(q); double lo = (-B + q) / A, hi = (-B - q) / A;
                if (t0 > lo) t0 = std::max(t0, hi); else if (t1 < hi) t1 = std::min(t1, lo);
                else if (g0 + g1 * lo < 1e-9) t0 = hi; else t1 = lo;
            }
            return t0 <= t1;
        }
        }
        return false;
    }

    // Outward normal, in world space, of the part of the surface nearest to a point on it.
    D4 Normal(const D4& world) const {
        D4 p = Local(world), best; double bd = 1e300;
        auto take = [&](const D4& gradient, double value) {      // value: local distance along the gradient, zero on the surface
            D4 g; for (int i = 0; i < 4; i++) g[i] = gradient[i] / scale[i];
            double l = len(g), d = std::fabs(value) / std::max(l, 1e-12); if (l > 1e-12 && d < bd) { bd = d; best = g * (1 / l); }
        };
        auto round = [&](std::initializer_list<int> ax) { double l = 0; for (int i : ax) l += p[i] * p[i]; l = std::sqrt(l); if (l < 1e-9) return; D4 g; for (int i : ax) g[i] = p[i] / l; take(g, l - 0.5); };
        for (auto& q : s->planes) take(toD(q.n), dot(toD(q.n), p) - q.d);
        switch (s->kind) {
        case ConvexShape::Polytope: break;
        case ConvexShape::Ball: round({ 0, 1, 2, 3 }); break;
        case ConvexShape::Spherinder: round({ 0, 2, 3 }); break;
        case ConvexShape::Cubinder: round({ 0, 2 }); break;
        case ConvexShape::Duocylinder: round({ 0, 2 }); round({ 1, 3 }); break;
        case ConvexShape::Hypercone: {
            double l = std::sqrt(p[0] * p[0] + p[2] * p[2] + p[3] * p[3]); D4 g; g[1] = 0.5;
            if (l > 1e-9) for (int i : { 0, 2, 3 }) g[i] = p[i] / l;
            take(g, l - (0.5 - p[1]) * 0.5); break;
        }
        }
        D4 r; for (int i = 0; i < 4; i++) r = r + col[i] * best[i]; return r;
    }
};

struct Point { D4 a, b, w; };                                   // w = a - b, a corner of the Minkowski difference
Point Support(const Hull& A, const Hull& B, const D4& d) { Point p; p.a = A.Core(d); p.b = B.Core(d * -1); p.w = p.a - p.b; return p; }

// Weights of the point closest to the origin on the flat through the given points. False if they are degenerate.
bool AffineWeights(const Point* const* p, int k, double* w) {
    double m[4][5]; int n = k - 1; D4 e[4]; double size = 0;
    for (int i = 0; i < n; i++) { e[i] = p[i + 1]->w - p[0]->w; size = std::max(size, dot(e[i], e[i])); }
    for (int i = 0; i < n; i++) { for (int j = 0; j < n; j++) m[i][j] = dot(e[i], e[j]); m[i][n] = -dot(e[i], p[0]->w); }
    for (int c = 0; c < n; c++) {
        int q = c; for (int r = c + 1; r < n; r++) if (std::fabs(m[r][c]) > std::fabs(m[q][c])) q = r;
        if (std::fabs(m[q][c]) <= 1e-13 * size) return false;
        for (int j = 0; j <= n; j++) std::swap(m[c][j], m[q][j]);
        for (int r = 0; r < n; r++) if (r != c) { double f = m[r][c] / m[c][c]; for (int j = c; j <= n; j++) m[r][j] -= f * m[c][j]; }
    }
    w[0] = 1;
    for (int i = 0; i < n; i++) { w[i + 1] = m[i][n] / m[i][i]; w[0] -= w[i + 1]; }
    return true;
}

// Reduces the simplex to the part nearest the origin (every subset is tried) and returns that nearest point.
D4 Nearest(std::vector<Point>& s, double* weights) {
    double best = 1e300; int keep = 1; double bw[5] = { 1 }; D4 bv = s[0].w; int n = (int)s.size();
    for (int mask = 1; mask < 1 << n; mask++) {
        const Point* p[5]; int k = 0; double w[5];
        for (int i = 0; i < n; i++) if (mask >> i & 1) p[k++] = &s[i];
        if (!AffineWeights(p, k, w)) continue;
        bool inside = true; D4 v;
        for (int i = 0; i < k; i++) { inside &= w[i] >= 0; v = v + p[i]->w * w[i]; }
        double l = dot(v, v);
        if (inside && l < best) { best = l; keep = mask; bv = v; std::copy(w, w + k, bw); }
    }
    std::vector<Point> r; for (int i = 0; i < n; i++) if (keep >> i & 1) r.push_back(s[i]);
    s = std::move(r); std::copy(bw, bw + 5, weights);
    return bv;
}

struct Result { D4 n; double depth; D4 witness; };

struct Facet { int v[4]; D4 n; double d; };

// Expanding polytope: grows a hull inside the Minkowski difference until its nearest facet is the true surface.
// `limit`: a depth already known to be achievable; the search stops once it cannot be beaten clearly.
// `done` reports whether it finished, as opposed to running into a degenerate hull.
bool ExpandFrom(const Hull& A, const Hull& B, std::vector<Point> pts, double limit, Result& out, bool& done) {
    done = false;
    for (int guard = 0; pts.size() < 5 && guard < 5; guard++) {  // complete the simplex with points off its span
        std::vector<D4> basis; bool grown = false;
        for (size_t i = 1; i < pts.size(); i++) { D4 e = pts[i].w - pts[0].w; for (auto& b : basis) e = e - b * dot(e, b); double l = len(e); if (l > 1e-9) basis.push_back(e * (1 / l)); }
        for (int ax = 0; ax < 4 && !grown; ax++) {
            D4 d; d[ax] = 1; for (auto& b : basis) d = d - b * dot(d, b);
            double l = len(d); if (l < 0.3) continue;
            d = d * (1 / l);
            for (double sign : { 1.0, -1.0 }) {
                Point p = Support(A, B, d * sign); D4 e = p.w - pts[0].w; for (auto& b : basis) e = e - b * dot(e, b);
                if (len(e) > 1e-6) { pts.push_back(p); grown = true; break; }
            }
        }
        if (!grown) return false;
    }
    if (pts.size() < 5) return false;
    D4 center; for (auto& p : pts) center = center + p.w * 0.2;
    std::vector<Facet> facets;
    auto add = [&](int a, int b, int c, int d) {
        Facet f{ { a, b, c, d } }; f.n = cross(pts[b].w - pts[a].w, pts[c].w - pts[a].w, pts[d].w - pts[a].w);
        double l = len(f.n); if (l < 1e-20) return false;
        f.n = f.n * (1 / l); f.d = dot(f.n, pts[a].w);
        if (dot(f.n, center) > f.d) { f.n = f.n * -1; f.d = -f.d; }
        facets.push_back(f); return true;
    };
    for (int s = 0; s < 5; s++) { int v[4], k = 0; for (int i = 0; i < 5; i++) if (i != s) v[k++] = i; if (!add(v[0], v[1], v[2], v[3])) return false; }

    bool found = false; out.depth = 1e300;
    auto witness = [&](const Facet& f) {
        const Point* p[4]; double w[4]; for (int i = 0; i < 4; i++) p[i] = &pts[f.v[i]];
        if (!AffineWeights(p, 4, w)) for (double& q : w) q = 0.25;
        double sum = 0; for (double& q : w) { q = std::max(q, 0.0); sum += q; }
        D4 r; for (int i = 0; i < 4; i++) r = r + (p[i]->a + p[i]->b) * (0.5 * w[i] / sum);
        return r;
    };
    std::vector<std::array<int, 3>> ridges;
    for (int it = 0; it < 96; it++) {
        int near = 0; for (int i = 1; i < (int)facets.size(); i++) if (facets[i].d < facets[near].d) near = i;
        Facet f = facets[near];
        if (f.d > limit * 0.95 - 1e-4) { done = true; return found; }             // the known answer is at least as good
        Point p = Support(A, B, f.n); double h = dot(p.w, f.n);
        if (h < out.depth) { out.depth = h; out.n = f.n; out.witness = witness(f); found = true; }
        if (h - f.d < 1e-6 + 1e-6 * std::fabs(h)) { done = true; return true; }
        ridges.clear(); double eps = 1e-9 * (1 + len(p.w)); std::vector<Facet> keep;
        for (auto& g : facets) {
            if (dot(g.n, p.w) - g.d <= eps) { keep.push_back(g); continue; }
            for (int s = 0; s < 4; s++) { std::array<int, 3> r; int k = 0; for (int i = 0; i < 4; i++) if (i != s) r[k++] = g.v[i]; if (r[0] > r[1]) std::swap(r[0], r[1]); if (r[1] > r[2]) std::swap(r[1], r[2]); if (r[0] > r[1]) std::swap(r[0], r[1]); ridges.push_back(r); }
        }
        if (keep.size() == facets.size()) return found;
        facets = std::move(keep); pts.push_back(p); int id = (int)pts.size() - 1;
        std::sort(ridges.begin(), ridges.end());       // those that only one of the removed facets had are the rim of the hole
        for (size_t i = 0, k; i < ridges.size(); i = k) { for (k = i + 1; k < ridges.size() && ridges[k] == ridges[i]; k++) {} if (k == i + 1 && !add(ridges[i][0], ridges[i][1], ridges[i][2], id)) return found; }
        if (facets.empty()) return found;
    }
    return found;
}
bool Expand(const Hull& A, const Hull& B, const std::vector<Point>& start, double limit, Result& out) {
    bool done, found = ExpandFrom(A, B, start, limit, out, done);
    for (int attempt = 0; !done && attempt < 4; attempt++) {     // start over from a well-shaped simplex
        std::vector<Point> pts; const double c = -0.25 * (std::sqrt(5.0) + 1) / 1.0;
        for (int i = 0; i < 5; i++) {
            D4 d; for (int k = 0; k < 4; k++) d[k] = i == 4 ? 1 : (k == i ? 1 + 4 * c : 0) - c * 0.4 + 0.13 * attempt * (k - 1.5);
            if (attempt & 1) d = d * -1;
            Point p = Support(A, B, d); bool dup = false; for (auto& q : pts) dup |= len(q.w - p.w) < 1e-6;
            if (!dup) pts.push_back(p);
        }
        Result r; bool ok = ExpandFrom(A, B, pts, limit, r, done);
        if (ok && (!found || r.depth < out.depth)) { out = r; found = true; }
    }
    return found;
}

// Tangent directions for probing a feature: the 6 axes and 8 corners of a cube in the space orthogonal to n.
void Probes(const D4& n, D4 out[14]) {
    D4 t[3]; int k = 0;
    int skip = 0; for (int i = 1; i < 4; i++) if (std::fabs(n[i]) > std::fabs(n[skip])) skip = i;
    for (int i = 0; i < 4; i++) if (i != skip) {
        D4 v; v[i] = 1; v = v - n * dot(v, n); for (int j = 0; j < k; j++) v = v - t[j] * dot(v, t[j]);
        t[k++] = v * (1 / len(v));
    }
    for (int i = 0; i < 3; i++) { out[2 * i] = t[i]; out[2 * i + 1] = t[i] * -1; }
    for (int c = 0; c < 8; c++) out[6 + c] = (t[0] * (c & 1 ? 1 : -1) + t[1] * (c & 2 ? 1 : -1) + t[2] * (c & 4 ? 1 : -1)) * (1 / std::sqrt(3.0));
}
void AddUnique(std::vector<D4>& v, const D4& p) { for (auto& q : v) if (dot(p - q, p - q) < 1e-7) return; v.push_back(p); }
std::vector<D4> Feature(const Hull& h, const D4& n, double spread) {
    std::vector<D4> r; D4 t[14]; Probes(n, t);
    AddUnique(r, h.Core(n)); for (auto& d : t) AddUnique(r, h.Core(n + d * spread));
    return r;
}

// Parts of the contact feature of `from` (its side facing n) that lie inside `in`.
void ClipFeature(const Hull& from, const Hull& in, const D4& n, std::vector<D4>& out) {
    double top = from.Height(n);
    auto segment = [&](const D4& a, const D4& b) {
        double t0 = 0, t1 = 1;
        if (!in.Clip(a, b - a, t0, t1)) return;
        AddUnique(out, a + (b - a) * t0); AddUnique(out, a + (b - a) * t1);
    };
    if (from.s->kind == ConvexShape::Polytope) {
        const auto& w = from.Corners(); std::vector<char> near(w.size());
        for (size_t i = 0; i < w.size(); i++) { near[i] = top - dot(w[i], n) < 0.03; }
        for (auto& e : from.s->edges) if (near[e.first] || near[e.second]) segment(w[e.first], w[e.second]);
        if (from.s->edges.empty()) segment(w[0], w[0]);
    } else {
        std::vector<D4> f = Feature(from, n, 0.02);
        if (f.size() == 1) segment(f[0], f[0]);
        for (size_t i = 0; i < f.size(); i++) for (size_t j = i + 1; j < f.size(); j++) segment(f[i], f[j]);
    }
}

// Mass properties: sum over the 4-simplices that join each boundary tetrahedron to the origin, counted negative where the surface faces it.
void Mass(const Mesh4D& m, Vec4& centroid, Vec4& moment) {
    if (m.hasMass) { centroid = m.centroid; moment = m.moment; return; }
    double vol = 0; D4 first, second;
    for (size_t t = 0; t < m.tets.size(); t += 4) {
        D4 v[4], sum; Vec4 nn;
        for (int k = 0; k < 4; k++) { auto& q = m.verts[m.tets[t + k]]; v[k] = toD(q.p); sum = sum + v[k]; nn += q.n; }
        D4 c = cross(v[1] - v[0], v[2] - v[0], v[3] - v[0]);
        double V = dot(c, v[0]) * (dot(c, toD(nn)) < 0 ? -1 : 1) / 24;
        vol += V; first = first + sum * (V / 5);
        for (int i = 0; i < 4; i++) { double q = sum[i] * sum[i]; for (auto& p : v) q += p[i] * p[i]; second[i] += V * q / 30; }
    }
    if (!(vol > 1e-9)) { centroid = {}; for (int i = 0; i < 4; i++) moment[i] = m.halfExtent[i] * m.halfExtent[i] / 3; return; }   // open or inside out: like a box
    for (int i = 0; i < 4; i++) {
        centroid[i] = (float)(first[i] / vol); if (std::fabs(centroid[i]) < 1e-5f) centroid[i] = 0;
        moment[i] = std::max((float)(second[i] / vol) - centroid[i] * centroid[i], 1e-6f);
    }
}
ConvexShape FromPiece(const ConvexPiece& p) {
    ConvexShape s; s.verts = p.verts; s.edges = p.edges; for (auto& q : p.planes) s.planes.push_back({ q.first, q.second });
    for (auto& v : p.verts) s.bound = std::max(s.bound, Length(v) + p.round); return s;
}

std::unique_ptr<ConvexShape> Make(const std::string& name) {
    static const std::map<std::string, ConvexShape::Kind> kinds = {
        { "Tesseract", ConvexShape::Polytope }, { "Duoprism 3x6", ConvexShape::Polytope }, { "5-Cell", ConvexShape::Polytope }, { "16-Cell", ConvexShape::Polytope },
        { "24-Cell", ConvexShape::Polytope }, { "120-Cell", ConvexShape::Polytope }, { "600-Cell", ConvexShape::Polytope }, { "Hypersphere", ConvexShape::Ball },
        { "Spherinder", ConvexShape::Spherinder }, { "Cubinder", ConvexShape::Cubinder }, { "Duocylinder", ConvexShape::Duocylinder }, { "Hypercone", ConvexShape::Hypercone } };
    auto k = kinds.find(name); const Mesh4D* m = GetMesh(name);
    if (m && m->pieces.size() == 1 && m->pieces[0].round <= 0) { auto s = std::make_unique<ConvexShape>(FromPiece(m->pieces[0])); Mass(*m, s->centroid, s->moment); return s; }
    if (k == kinds.end() || !m) return nullptr;
    auto s = std::make_unique<ConvexShape>(); s->kind = k->second; s->bound = m->radius;
    auto plane = [&](const Vec4& n, float d) { for (auto& p : s->planes) if (Dot(p.n, n) > 0.99999f && std::fabs(p.d - d) < 1e-4f) return; s->planes.push_back({ n, d }); };
    if (s->kind == ConvexShape::Polytope) {
        auto vertex = [&](const Vec4& p) {
            for (int i = 0; i < (int)s->verts.size(); i++) if (Length(s->verts[i] - p) < 1e-4f) return i;
            s->verts.push_back(p); return (int)s->verts.size() - 1;
        };
        for (size_t i = 0; i < m->edges.size(); i += 2) { int a = vertex(m->edges[i]), b = vertex(m->edges[i + 1]); s->edges.push_back({ a, b }); }
        for (size_t i = 0; i < m->tets.size(); i += 4) { auto& v = m->verts[m->tets[i]]; plane(v.n, Dot(v.n, v.p)); }
    } else {
        if (s->kind == ConvexShape::Spherinder || s->kind == ConvexShape::Cubinder) { plane(Axis(1), 0.5f); plane(-Axis(1), 0.5f); }
        if (s->kind == ConvexShape::Cubinder) { plane(Axis(3), 0.5f); plane(-Axis(3), 0.5f); }
        if (s->kind == ConvexShape::Hypercone) plane(-Axis(1), 0.5f);
    }
    Mass(*m, s->centroid, s->moment);
    return s;
}
}

static std::map<std::string, std::unique_ptr<ConvexShape>> cache;
static std::map<std::string, std::unique_ptr<ConvexSet>> sets;
void ForgetConvex(const std::string& mesh) { cache.erase(mesh); sets.erase(mesh); }
void ConvexSet::Group() {
    boxes.clear(); order.clear(); if (parts.empty()) return; auto around = [&](int first, int count) { Box b; b.first = first; b.count = count; b.low = Vec4(1, 1, 1, 1) * 1e9f; b.high = b.low * -1; for (int i = first; i < first + count; i++) for (int a = 0; a < 4; a++) { b.low[a] = std::min(b.low[a], parts[order[i]].low[a]); b.high[a] = std::max(b.high[a], parts[order[i]].high[a]); } return b; };
    for (size_t i = 0; i < parts.size(); i++) order.push_back((int)i); { const Box all = around(0, (int)order.size()); low = all.low; high = all.high; } if (parts.size() <= 8) { order.clear(); return; }
    std::function<void(int, int)> add = [&](int first, int count) {
        const size_t at = boxes.size(); boxes.push_back(around(first, count)); if (count <= 4) return; int axis = 0; const Vec4 d = boxes[at].high - boxes[at].low; for (int a = 1; a < 4; a++) if (d[a] > d[axis]) axis = a;
        const int half = count / 2; std::nth_element(order.begin() + first, order.begin() + first + half, order.begin() + first + count, [&](int x, int y) { const float p = parts[x].low[axis] + parts[x].high[axis], q = parts[y].low[axis] + parts[y].high[axis]; return p != q ? p < q : x < y; });
        add(first, half); boxes[at].count = 0; boxes[at].other = (int)boxes.size(); add(first + half, count - half);
    }; add(0, (int)order.size());
}
ConvexSet MakeConvexSet(const Mesh4D& m) {
    ConvexSet set; set.bound = m.radius; Mass(m, set.centroid, set.moment);
    for (auto& p : m.pieces) {
        ConvexSet::Part q; q.shape = FromPiece(p); q.round = p.round; q.low = Vec4(1, 1, 1, 1) * 1e9f; q.high = -q.low; for (auto& v : p.verts) for (int i = 0; i < 4; i++) { q.low[i] = std::min(q.low[i], v[i] - p.round); q.high[i] = std::max(q.high[i], v[i] + p.round); } for (auto& v : p.verts) q.center += v * (1.0f / p.verts.size()); for (auto& v : p.verts) q.reach = std::max(q.reach, Length(v - q.center) + p.round);
        q.inner = p.round; if (p.round <= 0) { q.inner = q.reach; for (auto& f : p.planes) q.inner = std::min(q.inner, f.second - Dot(f.first, q.center)); }
        set.bound = std::max(set.bound, q.shape.bound); set.parts.push_back(std::move(q));
    }
    set.Group(); return set;
}
const ConvexSet* GetConvexSet(const std::string& mesh) {
    auto it = sets.find(mesh); if (it != sets.end()) return it->second.get();
    std::unique_ptr<ConvexSet> set; const Mesh4D* m = GetMesh(mesh);
    if (m && !m->pieces.empty() && !GetConvexShape(mesh)) set = std::make_unique<ConvexSet>(MakeConvexSet(*m));
    return sets.emplace(mesh, std::move(set)).first->second.get();
}
const ConvexShape* GetConvexShape(const std::string& mesh) {
    auto it = cache.find(mesh);
    if (it == cache.end()) it = cache.emplace(mesh, Make(mesh)).first;
    return it->second.get();
}
const ConvexShape* PointShape() {
    static const ConvexShape p = [] { ConvexShape s; s.verts = { Vec4() }; return s; }();
    return &p;
}

Vec4 ConvexSupport(const ConvexInstance& s, const Vec4& dir) { return toF(Hull(s, D4()).Core(toD(dir))) + Normalize(dir) * s.radius; }
void ConvexFeature(const ConvexInstance& s, const Vec4& dir, float spread, std::vector<Vec4>& out) {
    D4 n = toD(Normalize(dir)); for (auto& p : Feature(Hull(s, D4()), n * (1 / len(n)), spread)) out.push_back(toF(p));
}

bool RaycastConvex(const ConvexInstance& s, const Vec4& from, const Vec4& dir, float& enter, float& leave, Vec4& normal) {
    D4 ref = toD(from); Hull h(s, ref); double t0 = -1e30, t1 = 1e30;
    if (!h.Clip(D4(), toD(dir), t0, t1, 0) || t0 < -1e29) return false;
    enter = (float)t0; leave = (float)t1; normal = toF(h.Normal(toD(dir) * t0)); return true;
}

bool CollideConvex(const ConvexInstance& ia, const ConvexInstance& ib, Vec4& normal, float& depth, std::vector<ConvexContact>& contacts, bool nearest) {
    D4 ref = toD(ib.origin); Hull A(ia, ref), B(ib, ref);
    const double radii = A.radius + B.radius;

    // GJK: walk towards the point of the Minkowski difference nearest the origin.
    D4 d = B.origin - A.origin; if (len(d) < 1e-9) d[1] = 1;
    std::vector<Point> simplex{ Support(A, B, d) }; double w[5]; D4 v = simplex[0].w; w[0] = 1; bool overlap = false;
    for (int it = 0; it < 64; it++) {
        double vv = dot(v, v), size = 0; for (auto& p : simplex) size = std::max(size, dot(p.w, p.w));
        if (vv <= 1e-14 * std::max(size, 1e-6)) { overlap = true; break; }
        Point p = Support(A, B, v * -1); double vw = dot(v, p.w);
        if (!nearest && vw > 0 && vw > radii * std::sqrt(vv)) { normal = toF(v * (-1 / std::sqrt(vv))); return false; }   // a separating hyperplane
        if (vv - vw <= 1e-9 * vv + 1e-14) break;
        bool repeat = false; for (auto& q : simplex) repeat |= dot(q.w - p.w, q.w - p.w) < 1e-22;
        if (repeat) break;
        simplex.push_back(p); D4 nv = Nearest(simplex, w);
        if (dot(nv, nv) >= vv) { v = nv; break; }
        v = nv;
    }
    // Without rounding, only the separating hyperplane above proves a gap. Anything else is contact.
    if (radii <= 0) overlap = true;
    Result best; best.depth = 1e300; bool witness = false;
    double dist = overlap ? 0 : len(v);
    if (!overlap && dist > 0) {                                    // the walk may have ended early: believe in a gap only as far as a hyperplane proves it
        const double gap = dot(v, Support(A, B, v * -1).w) / dist; if (gap <= 0) overlap = true; else if (dist >= radii) dist = gap;
    }
    if (!overlap) {
        if (dist >= radii) { normal = toF(v * (-1 / len(v))); return false; }
        best.n = v * (-1 / len(v)); best.depth = radii - dist;       // only the rounding overlaps
        D4 pa, pb; for (size_t i = 0; i < simplex.size(); i++) { pa = pa + simplex[i].a * w[i]; pb = pb + simplex[i].b * w[i]; }
        best.witness = (pa + best.n * A.radius + pb - best.n * B.radius) * 0.5; witness = true;
    } else {
        // Flat cells first: exact, steady normals for anything resting on a face. Then look for something better.
        auto cells = [&](const Hull& S, const Hull& O, double sign) {
            const bool corners = O.s->kind == ConvexShape::Polytope; size_t last = 0;
            for (auto& p : S.Flats()) {
                const D4 n = p.n; double f = -1e300;
                if (corners) {                                     // one corner that is deep enough rules the cell out, and often it is the same as before
                    const auto& c = O.Corners(); f = p.d - dot(c[last], n); for (size_t i = 0; i < c.size() && f < best.depth; i++) if (const double q = p.d - dot(c[i], n); q > f) { f = q; last = i; }
                } else f = p.d + O.Height(n * -1);
                if (f < best.depth) { best.depth = f; best.n = n * sign; }
            }
        };
        cells(A, B, 1); cells(B, A, -1);
        if (best.depth < -radii) { normal = toF(best.n); return false; }
        Result e;
        if (Expand(A, B, simplex, best.depth, e) && e.depth < best.depth * 0.95 - 1e-4) { best = e; witness = true; }
        if (best.depth > 1e299) return false;
        best.depth += radii;
        if (witness) best.witness = best.witness + best.n * ((A.radius - B.radius) * 0.5);
    }
    // Contact points: whatever the touching features share.
    contacts.clear();
    auto shared = [&] {
        std::vector<D4> pa, pb; ClipFeature(A, B, best.n, pa); ClipFeature(B, A, best.n * -1, pb);
        double top = A.Height(best.n), bottom = -B.Height(best.n * -1);
        auto keep = [&](const D4& p, double q) { if (q > best.depth - 0.03) contacts.push_back({ toF(p + ref), (float)std::max(std::min(q, best.depth), 0.0) }); };
        for (auto& p : pa) keep(p, dot(p, best.n) - bottom);
        for (auto& p : pb) keep(p, top - dot(p, best.n));
    };
    if (radii <= 0) {
        shared();
        // A flat cell won a near tie but touches nothing there: use the exact answer instead.
        Result e;
        if (contacts.empty() && !witness && Expand(A, B, simplex, 1e300, e)) { best = e; witness = true; shared(); }
    }
    normal = toF(best.n); depth = (float)std::max(best.depth, 0.0);
    if (contacts.empty()) {
        D4 p = witness ? best.witness : B.radius > 0 ? B.Core(best.n * -1) - best.n * B.radius : A.radius > 0 ? A.Core(best.n) + best.n * A.radius : (A.Core(best.n) + B.Core(best.n * -1)) * 0.5;
        contacts.push_back({ toF(p + ref), depth });
    }
    return true;
}
