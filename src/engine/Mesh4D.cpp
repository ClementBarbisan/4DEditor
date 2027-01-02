#include "Mesh4D.h"
#include "Model.h"
#include "Terrain.h"
#include <array>
#include <functional>
#include <memory>

namespace {
using Fn = std::function<Vertex4(float, float, float)>;

struct Builder {
    Mesh4D m;
    uint32_t Add(const Vec4& p, const Vec4& n) { m.verts.push_back({ p, n }); return (uint32_t)m.verts.size() - 1; }
    void Tet(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { m.tets.insert(m.tets.end(), { a, b, c, d }); }
    void FlatTet(const Vec4& a, const Vec4& b, const Vec4& c, const Vec4& d, const Vec4& n) { Tet(Add(a, n), Add(b, n), Add(c, n), Add(d, n)); }
    void Edge(const Vec4& a, const Vec4& b) { m.edges.push_back(a); m.edges.push_back(b); }

    // Maps a grid on the unit cube through f. Each grid cube becomes 6 tetrahedra (Kuhn subdivision),
    // which matches across neighbouring cubes and leaves no cracks.
    void Grid(int nu, int nv, int nw, const Fn& f) {
        uint32_t base = (uint32_t)m.verts.size();
        for (int k = 0; k <= nw; k++) for (int j = 0; j <= nv; j++) for (int i = 0; i <= nu; i++)
            m.verts.push_back(f((float)i / nu, (float)j / nv, (float)k / nw));
        auto id = [&](int i, int j, int k) { return base + i + (nu + 1) * (j + (nv + 1) * k); };
        static const int perm[6][2] = { {1,2},{1,4},{2,1},{2,4},{4,1},{4,2} };
        for (int k = 0; k < nw; k++) for (int j = 0; j < nv; j++) for (int i = 0; i < nu; i++) {
            auto c = [&](int b) { return id(i + (b & 1), j + (b >> 1 & 1), k + (b >> 2 & 1)); };
            for (auto& p : perm) Tet(c(0), c(p[0]), c(p[0] | p[1]), c(7));
        }
    }
    void Curve(int n, const std::function<Vec4(float)>& f) { for (int i = 0; i < n; i++) Edge(f((float)i / n), f((float)(i + 1) / n)); }

    Mesh4D Finish(const char* name) {
        m.name = name;
        for (auto& v : m.verts) {
            m.radius = std::max(m.radius, Length(v.p));
            for (int i = 0; i < 4; i++) m.halfExtent[i] = std::max(m.halfExtent[i], std::fabs(v.p[i]));
        }
        return std::move(m);
    }
};

Vec4 Sph(float u, float v) {  // unit 2-sphere in (x, z, w), returned with y = 0
    float t = u * kPi, p = v * 2 * kPi;
    return { std::sin(t) * std::cos(p), 0, std::cos(t), std::sin(t) * std::sin(p) };
}

Mesh4D Tesseract() {
    Builder b;
    for (int axis = 0; axis < 4; axis++) for (int s = -1; s <= 1; s += 2) {
        int o[3], n = 0;
        for (int i = 0; i < 4; i++) if (i != axis) o[n++] = i;
        b.Grid(1, 1, 1, [&](float u, float v, float w) {
            Vec4 p; p[axis] = s * 0.5f; p[o[0]] = u - 0.5f; p[o[1]] = v - 0.5f; p[o[2]] = w - 0.5f;
            return Vertex4{ p, Axis(axis) * (float)s };
        });
    }
    for (int i = 0; i < 16; i++) for (int a = 0; a < 4; a++) if (!(i >> a & 1)) {
        auto c = [](int k) { return Vec4((k & 1) - 0.5f, (k >> 1 & 1) - 0.5f, (k >> 2 & 1) - 0.5f, (k >> 3 & 1) - 0.5f); };
        b.Edge(c(i), c(i | 1 << a));
    }
    return b.Finish("Tesseract");
}

Mesh4D Hypersphere() {
    Builder b;
    const int N = 8;
    for (int axis = 0; axis < 4; axis++) for (int s = -1; s <= 1; s += 2) {
        int o[3], n = 0;
        for (int i = 0; i < 4; i++) if (i != axis) o[n++] = i;
        b.Grid(N, N, N, [&](float u, float v, float w) {
            auto warp = [](float t) { return std::tan((t - 0.5f) * kPi / 2); };  // evens out cell sizes
            Vec4 p; p[axis] = (float)s; p[o[0]] = warp(u); p[o[1]] = warp(v); p[o[2]] = warp(w);
            p = Normalize(p);
            return Vertex4{ p * 0.5f, p };
        });
    }
    for (int p = 0; p < 6; p++) b.Curve(48, [&](float t) {
        return (Axis(kPlaneAxes[p][0]) * std::cos(t * 2 * kPi) + Axis(kPlaneAxes[p][1]) * std::sin(t * 2 * kPi)) * 0.5f;
    });
    return b.Finish("Hypersphere");
}

// Flat-celled convex polytope from tetrahedra; outward normals are found from the origin.
void HullTet(Builder& b, const Vec4& p0, const Vec4& p1, const Vec4& p2, const Vec4& p3, Vec4 n = {}) {
    if (Dot(n, n) == 0) {
        n = Normalize(Cross(p1 - p0, p2 - p0, p3 - p0));
        if (Dot(n, p0) < 0) n = -n;
    }
    b.FlatTet(p0, p1, p2, p3, n);
}
std::vector<std::vector<bool>> Neighbours(Builder& b, const std::vector<Vec4>& v, float len) {
    std::vector<std::vector<bool>> adj(v.size(), std::vector<bool>(v.size()));
    for (size_t i = 0; i < v.size(); i++) for (size_t j = i + 1; j < v.size(); j++)
        if (std::fabs(Length(v[i] - v[j]) - len) < 1e-3f) { adj[i][j] = adj[j][i] = true; b.Edge(v[i], v[j]); }
    return adj;
}

Mesh4D Cell5() {
    float s = 0.6f / std::sqrt(3.2f), h = -1 / std::sqrt(5.0f);  // circumradius 0.6
    std::vector<Vec4> v = { {1,h,1,1},{1,h,-1,-1},{-1,h,1,-1},{-1,h,-1,1},{0,4 / std::sqrt(5.0f),0,0} };
    for (auto& p : v) p *= s;
    Builder b;
    for (int skip = 0; skip < 5; skip++) {
        Vec4 q[4]; int n = 0;
        for (int i = 0; i < 5; i++) if (i != skip) q[n++] = v[i];
        HullTet(b, q[0], q[1], q[2], q[3]);
    }
    for (int i = 0; i < 5; i++) for (int j = i + 1; j < 5; j++) b.Edge(v[i], v[j]);
    return b.Finish("5-Cell");
}

Mesh4D Cell16() {
    Builder b;
    for (int k = 0; k < 16; k++) {
        Vec4 q[4];
        for (int a = 0; a < 4; a++) q[a] = Axis(a) * ((k >> a & 1) ? 0.6f : -0.6f);
        HullTet(b, q[0], q[1], q[2], q[3]);
    }
    for (int p = 0; p < 6; p++) for (int k = 0; k < 4; k++)
        b.Edge(Axis(kPlaneAxes[p][0]) * ((k & 1) ? 0.6f : -0.6f), Axis(kPlaneAxes[p][1]) * ((k & 2) ? 0.6f : -0.6f));
    return b.Finish("16-Cell");
}

Mesh4D Cell24() {
    const float r = 0.6f / std::sqrt(2.0f);
    std::vector<Vec4> v, normals;
    for (auto& p : kPlaneAxes) for (int k = 0; k < 4; k++)
        v.push_back(Axis(p[0]) * ((k & 1) ? r : -r) + Axis(p[1]) * ((k & 2) ? r : -r));
    for (int a = 0; a < 4; a++) { normals.push_back(Axis(a)); normals.push_back(-Axis(a)); }
    for (int k = 0; k < 16; k++) normals.push_back(Vec4((k & 1) - 0.5f, (k >> 1 & 1) - 0.5f, (k >> 2 & 1) - 0.5f, (k >> 3 & 1) - 0.5f));
    Builder b;
    Neighbours(b, v, 0.6f);
    for (auto& n : normals) {  // each cell is an octahedron: 4 tetrahedra around one diagonal
        std::vector<Vec4> c;
        for (auto& p : v) if (Dot(p, n) > r - 1e-3f) c.push_back(p);
        auto opposite = [&](const Vec4& p) { Vec4 best = p; for (auto& q : c) if (Length(q - p) > Length(best - p) + 1e-4f) best = q; return best; };
        Vec4 a0 = c[0], a1 = opposite(a0), r0, r1;
        bool have = false;
        for (auto& p : c) {
            if (Length(p - a0) < 1e-4f || Length(p - a1) < 1e-4f) continue;
            if (!have) { r0 = p; have = true; }
            else if (Length(p - opposite(r0)) > 1e-4f) { r1 = p; break; }
        }
        Vec4 ring[4] = { r0, r1, opposite(r0), opposite(r1) };
        for (int i = 0; i < 4; i++) HullTet(b, a0, a1, ring[i], ring[(i + 1) % 4], n);
    }
    return b.Finish("24-Cell");
}

struct Cell600Data { std::vector<Vec4> v; std::vector<std::vector<bool>> adj; std::vector<std::array<int, 4>> cells; Builder edges; };
Cell600Data Make600() {
    Cell600Data d;
    const float R = 0.6f, phi = (1 + std::sqrt(5.0f)) / 2;
    for (int a = 0; a < 4; a++) { d.v.push_back(Axis(a) * R); d.v.push_back(Axis(a) * -R); }
    for (int k = 0; k < 16; k++) d.v.push_back(Vec4((k & 1) - 0.5f, (k >> 1 & 1) - 0.5f, (k >> 2 & 1) - 0.5f, (k >> 3 & 1) - 0.5f) * R);
    int p[4] = { 0,1,2,3 };
    do {
        int inv = 0;
        for (int i = 0; i < 4; i++) for (int j = i + 1; j < 4; j++) inv += p[i] > p[j];
        if (inv & 1) continue;
        for (int k = 0; k < 8; k++) {
            float base[4] = { (k & 1 ? 1 : -1) * phi / 2, (k & 2 ? 1 : -1) * 0.5f, (k & 4 ? 1 : -1) / (2 * phi), 0 };
            Vec4 q; for (int i = 0; i < 4; i++) q[p[i]] = base[i] * R;
            d.v.push_back(q);
        }
    } while (std::next_permutation(p, p + 4));
    d.adj = Neighbours(d.edges, d.v, R / phi);
    int n = (int)d.v.size();
    for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) if (d.adj[i][j])
        for (int k = j + 1; k < n; k++) if (d.adj[i][k] && d.adj[j][k])
            for (int l = k + 1; l < n; l++) if (d.adj[i][l] && d.adj[j][l] && d.adj[k][l]) d.cells.push_back({ i, j, k, l });
    return d;
}
Mesh4D Cell600() {
    Cell600Data d = Make600();
    Builder b; b.m.edges = d.edges.m.edges;
    for (auto& c : d.cells) HullTet(b, d.v[c[0]], d.v[c[1]], d.v[c[2]], d.v[c[3]]);
    return b.Finish("600-Cell");
}
Mesh4D Cell120() {  // dual of the 600-cell: one dodecahedron per vertex, one pentagon per edge
    Cell600Data d = Make600();
    Builder b;
    std::vector<Vec4> c;
    for (auto& q : d.cells) c.push_back(Normalize(d.v[q[0]] + d.v[q[1]] + d.v[q[2]] + d.v[q[3]]) * 0.6f);
    int n = (int)d.v.size();
    for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) if (d.adj[i][j]) {
        std::vector<Vec4> pent; Vec4 mid;
        for (size_t k = 0; k < d.cells.size(); k++) {
            auto& q = d.cells[k];
            if (std::count(q.begin(), q.end(), i) && std::count(q.begin(), q.end(), j)) { pent.push_back(c[k]); mid += c[k] * 0.2f; }
        }
        Vec4 e0 = Normalize(pent[0] - mid), e1 = pent[1] - mid;
        e1 = Normalize(e1 - e0 * Dot(e0, e1));
        std::sort(pent.begin(), pent.end(), [&](const Vec4& l, const Vec4& r) {
            return std::atan2(Dot(l - mid, e1), Dot(l - mid, e0)) < std::atan2(Dot(r - mid, e1), Dot(r - mid, e0)); });
        for (int s : { i, j }) {
            Vec4 nrm = Normalize(d.v[s]), center = nrm * Dot(pent[0], nrm);
            for (int k = 0; k < 5; k++) HullTet(b, center, mid, pent[k], pent[(k + 1) % 5], nrm);
        }
        for (int k = 0; k < 5; k++) {  // each edge belongs to 3 pentagons: keep one copy
            Vec4 a0 = pent[k], a1 = pent[(k + 1) % 5]; bool dup = false;
            for (size_t e = 0; e < b.m.edges.size() && !dup; e += 2)
                dup = Length(b.m.edges[e] + b.m.edges[e + 1] - a0 - a1) < 1e-4f;
            if (!dup) b.Edge(a0, a1);
        }
    }
    return b.Finish("120-Cell");
}

// Product of two regular polygons: A in the xz plane, B in the yw plane.
Mesh4D Duoprism(const char* name, int n, int m, float ra, float rb, float phaseB, bool smoothA, bool smoothB) {
    Builder b;
    struct P { Vec4 p, n; };
    auto ring = [](int count, float r, float phase, int ax, int ay) {
        std::vector<P> v;
        for (int i = 0; i <= count; i++) {
            float t = (i % count + phase) * 2 * kPi / count;
            Vec4 d = Axis(ax) * std::cos(t) + Axis(ay) * std::sin(t);
            v.push_back({ d * r, d });
        }
        return v;
    };
    auto A = ring(n, ra, 0, 0, 2), B = ring(m, rb, phaseB, 1, 3);
    auto side = [&](const std::vector<P>& E, bool smooth, const std::vector<P>& F) {  // (edges of E) x (disc F)
        for (size_t i = 0; i + 1 < E.size(); i++) {
            Vec4 flat = Normalize(E[i].n + E[i + 1].n);
            Vec4 n0 = smooth ? E[i].n : flat, n1 = smooth ? E[i + 1].n : flat;
            for (size_t j = 0; j + 1 < F.size(); j++) {
                Vec4 t[3] = { Vec4(), F[j].p, F[j + 1].p };
                uint32_t lo[3], hi[3];
                for (int k = 0; k < 3; k++) { lo[k] = b.Add(E[i].p + t[k], n0); hi[k] = b.Add(E[i + 1].p + t[k], n1); }
                b.Tet(lo[0], lo[1], lo[2], hi[2]); b.Tet(lo[0], lo[1], hi[1], hi[2]); b.Tet(lo[0], hi[0], hi[1], hi[2]);
            }
        }
    };
    side(A, smoothA, B); side(B, smoothB, A);
    int sa = std::max(1, n / 8), sb = std::max(1, m / 8);
    for (int j = 0; j < m; j += sb) for (int i = 0; i < n; i++) b.Edge(A[i].p + B[j].p, A[i + 1].p + B[j].p);
    for (int i = 0; i < n; i += sa) for (int j = 0; j < m; j++) b.Edge(A[i].p + B[j].p, A[i].p + B[j + 1].p);
    return b.Finish(name);
}

void BallCap(Builder& b, float y, float r, float ny) {  // solid 3-ball lying in the hyperplane at height y
    b.Grid(1, 12, 24, [=](float t, float u, float v) { return Vertex4{ Sph(u, v) * (t * r) + Vec4(0, y, 0, 0), Vec4(0, ny, 0, 0) }; });
}
void BallRings(Builder& b, float y, float r) {
    static const int pl[3][2] = { {0,2},{0,3},{2,3} };
    for (auto& p : pl) b.Curve(32, [&](float t) { return (Axis(p[0]) * std::cos(t * 2 * kPi) + Axis(p[1]) * std::sin(t * 2 * kPi)) * r + Vec4(0, y, 0, 0); });
}
Mesh4D Spherinder() {
    Builder b;
    b.Grid(12, 24, 1, [](float u, float v, float h) { Vec4 d = Sph(u, v); return Vertex4{ d * 0.5f + Vec4(0, h - 0.5f, 0, 0), d }; });
    BallCap(b, 0.5f, 0.5f, 1); BallCap(b, -0.5f, 0.5f, -1);
    BallRings(b, 0.5f, 0.5f); BallRings(b, -0.5f, 0.5f);
    for (int a : { 0, 2, 3 }) for (float s : { -0.5f, 0.5f }) b.Edge(Axis(a) * s + Vec4(0, -0.5f, 0, 0), Axis(a) * s + Vec4(0, 0.5f, 0, 0));
    return b.Finish("Spherinder");
}
Mesh4D Hypercone() {
    Builder b;
    b.Grid(12, 24, 1, [](float u, float v, float h) {
        Vec4 d = Sph(u, v);
        return Vertex4{ d * (0.5f * (1 - h)) + Vec4(0, h - 0.5f, 0, 0), Normalize(d + Vec4(0, 0.5f, 0, 0)) };
    });
    BallCap(b, -0.5f, 0.5f, -1); BallRings(b, -0.5f, 0.5f);
    for (int a : { 0, 2, 3 }) for (float s : { -0.5f, 0.5f }) b.Edge(Axis(a) * s + Vec4(0, -0.5f, 0, 0), Vec4(0, 0.5f, 0, 0));
    return b.Finish("Hypercone");
}
Mesh4D Spheritorus() {  // a small sphere swept around a big circle
    auto f = [](float u, float v, float w) {
        float a = u * 2 * kPi, t = v * kPi, p = w * 2 * kPi;
        Vec4 ring(std::cos(a), 0, std::sin(a), 0);
        Vec4 n = ring * (std::sin(t) * std::cos(p)) + Vec4(0, std::sin(t) * std::sin(p), 0, std::cos(t));
        return Vertex4{ ring * 0.38f + n * 0.17f, n };
    };
    Builder b;
    b.Grid(28, 8, 14, f);
    for (int i = 0; i < 4; i++) b.Curve(40, [&](float t) { return f(t, 0.5f, i / 4.0f).p; });
    for (float v : { 0.0f, 1.0f }) b.Curve(40, [&](float t) { return f(t, v, 0).p; });
    for (int i = 0; i < 10; i++) { b.Curve(16, [&](float t) { return f(i / 10.0f, 0.5f, t).p; }); b.Curve(8, [&](float t) { return f(i / 10.0f, t, 0).p; }); b.Curve(8, [&](float t) { return f(i / 10.0f, t, 0.5f).p; }); }
    const int n = 16; const float mid = 0.38f * 2 / (1 + std::cos(kPi / n)); auto at = [&](int i) { float a = i * 2 * kPi / n; return Vec4(std::cos(a), 0, std::sin(a), 0) * mid; };
    for (int i = 0; i < n; i++) { ConvexPiece p; p.verts = { at(i), at(i + 1) }; p.edges = { { 0, 1 } }; p.round = 0.17f; b.m.pieces.push_back(p); }   // a round tube, bent at 16 places
    return b.Finish("Spheritorus");
}
Mesh4D Tiger() {  // (|xz| - a)^2 + (|yw| - a)^2 = r^2: its slice is two tori that merge and split
    auto f = [](float u, float v, float w) {
        float a = u * 2 * kPi, c = v * 2 * kPi, p = w * 2 * kPi;
        Vec4 A(std::cos(a), 0, std::sin(a), 0), B(0, std::cos(c), 0, std::sin(c));
        Vec4 n = A * std::cos(p) + B * std::sin(p);
        return Vertex4{ (A + B) * 0.36f + n * 0.12f, n };
    };
    Builder b;
    b.Grid(24, 24, 12, f);
    for (int i = 0; i < 8; i++) for (int k = 0; k < 2; k++) {
        b.Curve(32, [&](float t) { return f(t, i / 8.0f, k / 2.0f).p; });
        b.Curve(32, [&](float t) { return f(i / 8.0f, t, k / 2.0f).p; });
    }
    const int n = 14; const float mid = 0.36f * 2 / (1 + std::cos(kPi / n)); auto at = [&](int i, int k) { float a = i * 2 * kPi / n, c = k * 2 * kPi / n; return Vec4(std::cos(a), std::cos(c), std::sin(a), std::sin(c)) * mid; };
    for (int i = 0; i < n; i++) for (int k = 0; k < n; k++) { ConvexPiece p; p.verts = { at(i, k), at(i + 1, k), at(i + 1, k + 1), at(i, k + 1) }; p.edges = { { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 } }; p.round = 0.12f; b.m.pieces.push_back(p); }
    return b.Finish("Tiger");
}
Mesh4D Terrain() {
    Builder b;
    b.Grid(30, 30, 30, [](float u, float v, float t) {
        float x = u - 0.5f, z = v - 0.5f, w = t - 0.5f, e = 1e-3f;
        Vec4 n(-(TerrainHeight(x + e, z, w) - TerrainHeight(x - e, z, w)) / (2 * e), 1,
               -(TerrainHeight(x, z + e, w) - TerrainHeight(x, z - e, w)) / (2 * e),
               -(TerrainHeight(x, z, w + e) - TerrainHeight(x, z, w - e)) / (2 * e));
        return Vertex4{ Vec4(x, TerrainHeight(x, z, w), z, w), Normalize(n) };
    });
    for (int a = 0; a < 3; a++) for (int i = 0; i < 4; i++) {
        float s = (i & 1) - 0.5f, t = (i >> 1) - 0.5f;
        b.Curve(24, [&](float k) {
            float q[3]; q[a] = k - 0.5f; q[(a + 1) % 3] = s; q[(a + 2) % 3] = t;
            return Vec4(q[0], TerrainHeight(q[0], q[1], q[2]), q[1], q[2]);
        });
    }
    b.m.closed = false; b.m.ground = true; b.m.layers = 30;
    return b.Finish("Terrain");
}

struct Entry { const char* name; Mesh4D(*make)(); std::unique_ptr<Mesh4D> mesh; };
std::vector<Entry>& Library() {
    static std::vector<Entry> lib = [] {
        std::vector<Entry> v;
        v.push_back({ "Tesseract", Tesseract });
        v.push_back({ "Hypersphere", Hypersphere });
        v.push_back({ "Spherinder", Spherinder });
        v.push_back({ "Cubinder", [] { return Duoprism("Cubinder", 40, 4, 0.5f, 0.5f * std::sqrt(2.0f), 0.5f, true, false); } });
        v.push_back({ "Duocylinder", [] { return Duoprism("Duocylinder", 40, 40, 0.5f, 0.5f, 0, true, true); } });
        v.push_back({ "Duoprism 3x6", [] { return Duoprism("Duoprism 3x6", 3, 6, 0.55f, 0.5f, 0, false, false); } });
        v.push_back({ "Hypercone", Hypercone });
        v.push_back({ "Spheritorus", Spheritorus });
        v.push_back({ "Tiger", Tiger });
        v.push_back({ "5-Cell", Cell5 });
        v.push_back({ "16-Cell", Cell16 });
        v.push_back({ "24-Cell", Cell24 });
        v.push_back({ "120-Cell", Cell120 });
        v.push_back({ "600-Cell", Cell600 });
        v.push_back({ "Terrain", Terrain });
        return v;
    }();
    return lib;
}
}

float TerrainHeight(float x, float z, float w) {
    // Rolling hills around a flat clearing; the hills change shape as you travel along W.
    float r = std::sqrt(x * x + z * z + w * w * 1.6f);
    float k = std::clamp((r - 0.2f) / 0.2f, 0.0f, 1.0f);
    k = k * k * (3 - 2 * k);
    float h = 0.45f + 0.25f * std::sin(x * 17 + w * 9) * std::cos(z * 15 - w * 6) + 0.2f * std::sin(z * 9 + x * 6 + w * 19 + 1) + 0.1f * std::cos(x * 31 - z * 27 + w * 12);
    return k * h;
}

const std::vector<std::string>& MeshNames() {
    static std::vector<std::string> names = [] { std::vector<std::string> n; for (auto& e : Library()) n.push_back(e.name); return n; }();
    return names;
}
std::function<std::shared_ptr<void>(const Mesh4D&)> PrepareMesh;
bool MeetsTet(const Vec4& a, const Vec4& b, const Vec4& c, const Vec4& d, const Vec4& from, const Vec4& way, float start, float& at, Vec4* normal) {
    const Vec4 e[3] = { b - a, c - a, d - a }; auto sub = [&](int i, int j, int k) { return e[0][i] * (e[1][j] * e[2][k] - e[1][k] * e[2][j]) - e[0][j] * (e[1][i] * e[2][k] - e[1][k] * e[2][i]) + e[0][k] * (e[1][i] * e[2][j] - e[1][j] * e[2][i]); }; const Vec4 n{ sub(1, 2, 3), -sub(0, 2, 3), sub(0, 1, 3), -sub(0, 1, 2) };
    const float down = Dot(n, way); if (std::fabs(down) < 1e-12f) return false; const float l = Dot(n, a - from) / down; if (l < start) return false; const Vec4 q = from + way * l - a; int skip = 0; for (int i = 1; i < 4; i++) if (std::fabs(n[i]) > std::fabs(n[skip])) skip = i;
    int ax[3], m = 0; for (int i = 0; i < 4; i++) if (i != skip) ax[m++] = i; auto det = [&](const Vec4& x, const Vec4& y, const Vec4& z) { return (double)x[ax[0]] * (y[ax[1]] * z[ax[2]] - y[ax[2]] * z[ax[1]]) - (double)x[ax[1]] * (y[ax[0]] * z[ax[2]] - y[ax[2]] * z[ax[0]]) + (double)x[ax[2]] * (y[ax[0]] * z[ax[1]] - y[ax[1]] * z[ax[0]]); };
    const double all = det(e[0], e[1], e[2]); if (std::fabs(all) < 1e-15) return false; const double u = det(q, e[1], e[2]) / all, v = det(e[0], q, e[2]) / all, w = det(e[0], e[1], q) / all; if (u < -1e-5 || v < -1e-5 || w < -1e-5 || u + v + w > 1 + 1e-5) return false; at = l; if (normal) *normal = n; return true;
}
constexpr uint32_t kLeaf = 4;
std::shared_ptr<const MeshTree> MakeTree(const Mesh4D& m) {
    auto t = std::make_shared<MeshTree>(); const uint32_t count = (uint32_t)(m.tets.size() / 4); if (!count) return t; Vec4 low(1e30f, 1e30f, 1e30f, 1e30f), high = low * -1; for (auto& v : m.verts) for (int i = 0; i < 4; i++) { low[i] = std::min(low[i], v.p[i]); high[i] = std::max(high[i], v.p[i]); }
    std::vector<std::pair<uint64_t, uint32_t>> keys(count); for (uint32_t k = 0; k < count; k++) {       // along a curve that goes from neighbour to neighbour
        const Vec4 c = (m.verts[m.tets[k * 4]].p + m.verts[m.tets[k * 4 + 1]].p + m.verts[m.tets[k * 4 + 2]].p + m.verts[m.tets[k * 4 + 3]].p) * 0.25f; uint64_t key = 0; uint32_t q[4]; for (int i = 0; i < 4; i++) q[i] = (uint32_t)std::clamp((c[i] - low[i]) / std::max(high[i] - low[i], 1e-9f) * 4095, 0.0f, 4095.0f); for (int b = 11; b >= 0; b--) for (int i = 0; i < 4; i++) key = key << 1 | (q[i] >> b & 1); keys[k] = { key, k }; }
    std::sort(keys.begin(), keys.end()); t->order.reserve(count); for (auto& k : keys) t->order.push_back(k.second); const float more = Length(high - low) * 1e-5f; const Vec4 rim(more, more, more, more);
    t->levels.emplace_back((count + kLeaf - 1) / kLeaf); for (uint32_t k = 0; k < count; k++) { auto& b = t->levels[0][k / kLeaf]; if (k % kLeaf == 0) b = { high + rim, low - rim }; for (int c = 0; c < 4; c++) { const Vec4& p = m.verts[m.tets[t->order[k] * 4 + c]].p; for (int i = 0; i < 4; i++) { b.low[i] = std::min(b.low[i], p[i] - more); b.high[i] = std::max(b.high[i], p[i] + more); } } }
    while (t->levels.back().size() > 1) { auto& from = t->levels.back(); std::vector<MeshTree::Box> up((from.size() + 1) / 2); for (size_t k = 0; k < up.size(); k++) { up[k] = from[k * 2]; if (k * 2 + 1 < from.size()) for (int i = 0; i < 4; i++) { up[k].low[i] = std::min(up[k].low[i], from[k * 2 + 1].low[i]); up[k].high[i] = std::max(up[k].high[i], from[k * 2 + 1].high[i]); } } t->levels.push_back(std::move(up)); }
    return t;
}
bool MeetsMesh(const Mesh4D& m, const Vec4& from, const Vec4& way, float& nearest, Vec4& normal) {
    if (!m.tree || m.tree->levels.empty()) return false; auto& t = *m.tree; bool any = false; struct Step { int level; uint32_t k; float at; }; Step stack[64]; int n = 0;
    auto enters = [&](const MeshTree::Box& b, float& at) { float a = 0, z = nearest; for (int i = 0; i < 4; i++) { if (std::fabs(way[i]) < 1e-12f) { if (from[i] < b.low[i] || from[i] > b.high[i]) return false; continue; } float x = (b.low[i] - from[i]) / way[i], y = (b.high[i] - from[i]) / way[i]; if (x > y) std::swap(x, y); a = std::max(a, x); z = std::min(z, y); } at = a; return a <= z; };
    float at; if (enters(t.levels.back()[0], at)) stack[n++] = { (int)t.levels.size() - 1, 0, at };
    while (n) {
        const Step s = stack[--n]; if (s.at > nearest) continue;
        if (!s.level) { for (uint32_t k = s.k * kLeaf; k < std::min<uint32_t>((s.k + 1) * kLeaf, (uint32_t)t.order.size()); k++) { const uint32_t* c = &m.tets[t.order[k] * 4]; float l; Vec4 x; if (MeetsTet(m.verts[c[0]].p, m.verts[c[1]].p, m.verts[c[2]].p, m.verts[c[3]].p, from, way, 0, l, &x) && l < nearest) { nearest = l; normal = x; any = true; } } continue; }
        auto& below = t.levels[s.level - 1]; Step in[2]; int c = 0; for (uint32_t k = s.k * 2; k < std::min<uint32_t>(s.k * 2 + 2, (uint32_t)below.size()); k++) if (enters(below[k], at)) in[c++] = { s.level - 1, k, at };
        if (c == 2 && in[0].at < in[1].at) std::swap(in[0], in[1]); for (int i = 0; i < c; i++) stack[n++] = in[i];       // the nearer one first
    }
    return any;
}
bool BendOnCard = false;
const Mesh4D* GetMesh(const std::string& name) {
    for (auto& e : Library()) if (name == e.name) {
        if (!e.mesh) e.mesh = std::make_unique<Mesh4D>(e.make());
        return e.mesh.get();
    }
    return Terrains::Is(name) ? Terrains::Mesh(Terrains::NameOf(name)) : Models::Mesh(name);
}

static float RayTriangle(const Vec4& d, const Vec4& a, const Vec4& b, const Vec4& c) {  // xyz only, ray from origin
    auto cross = [](const Vec4& u, const Vec4& v) { return Vec4(u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x, 0); };
    auto dot = [](const Vec4& u, const Vec4& v) { return u.x * v.x + u.y * v.y + u.z * v.z; };
    Vec4 e1 = b - a, e2 = c - a, p = cross(d, e2);
    float det = dot(e1, p);
    if (std::fabs(det) < 1e-12f) return -1;
    Vec4 s = -a; float u = dot(s, p) / det;
    if (u < 0 || u > 1) return -1;
    Vec4 q = cross(s, e1); float v = dot(d, q) / det;
    if (v < 0 || u + v > 1) return -1;
    return dot(e2, q) / det;
}

float RaycastSlice(const Mesh4D& mesh, const Affine4& toView, const Vec4& dir) {
    Settle(mesh); std::vector<Vec4> v(mesh.verts.size());
    for (size_t i = 0; i < v.size(); i++) v[i] = toView.Point(mesh.verts[i].p);
    float best = -1;
    for (size_t t = 0; t < mesh.tets.size(); t += 4) {
        Vec4 pos[4], neg[4]; int np = 0, nn = 0;
        for (int k = 0; k < 4; k++) { const Vec4& p = v[mesh.tets[t + k]]; if (p.w >= 0) pos[np++] = p; else neg[nn++] = p; }
        if (!np || !nn) continue;
        Vec4 q[4]; int n = 0;
        for (int i = 0; i < np; i++) for (int j = 0; j < nn; j++) q[n++] = Lerp(pos[i], neg[j], pos[i].w / (pos[i].w - neg[j].w));
        for (int k = 0; k + 2 < n; k++) {
            float d = RayTriangle(dir, q[k], q[k + 1], q[k + 2]);
            if (d > 0 && (best < 0 || d < best)) best = d;
        }
    }
    return best;
}
