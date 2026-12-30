// Convex hulls of points in 3 or 4 dimensions. Points are moved by a hair first, so that none lie exactly in one plane.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <vector>

template <int N> struct ConvexHull {
    using P = std::array<double, N>;
    struct Facet { std::array<int, N> v; P n; double d; };       // dot(n, p) = d, n points outwards
    std::vector<Facet> facets;

    static double Dot(const P& a, const P& b) { double r = 0; for (int i = 0; i < N; i++) r += a[i] * b[i]; return r; }
    static P Sub(const P& a, const P& b) { P r; for (int i = 0; i < N; i++) r[i] = a[i] - b[i]; return r; }
    static P Normal(const std::vector<P>& p, const std::array<int, N>& v) {
        P e[N - 1], n; for (int i = 1; i < N; i++) e[i - 1] = Sub(p[v[i]], p[v[0]]);
        if constexpr (N == 3) n = { e[0][1] * e[1][2] - e[0][2] * e[1][1], e[0][2] * e[1][0] - e[0][0] * e[1][2], e[0][0] * e[1][1] - e[0][1] * e[1][0] };
        else { auto det = [&](int i, int j, int k) { return e[0][i] * (e[1][j] * e[2][k] - e[1][k] * e[2][j]) - e[0][j] * (e[1][i] * e[2][k] - e[1][k] * e[2][i]) + e[0][k] * (e[1][i] * e[2][j] - e[1][j] * e[2][i]); }; n = { det(1, 2, 3), -det(0, 2, 3), det(0, 1, 3), -det(0, 1, 2) }; }
        return n;
    }
    // False when the points are flat.
    bool Make(const std::vector<P>& points) {
        facets.clear(); if (points.size() < N + 1) return false; P lo = points[0], hi = lo; for (auto& p : points) for (int i = 0; i < N; i++) { lo[i] = std::min(lo[i], p[i]); hi[i] = std::max(hi[i], p[i]); }
        double size = 0; for (int i = 0; i < N; i++) size = std::max(size, hi[i] - lo[i]); if (!(size > 0)) return false;
        std::vector<P> p = points; unsigned seed = 12345; for (auto& q : p) for (double& x : q) { seed = seed * 1664525u + 1013904223u; x += ((seed >> 8 & 0xFFFF) / 65535.0 - 0.5) * size * 2e-6; }
        std::vector<int> start{ 0 }; std::vector<P> basis;      // a first simplex: again and again the point farthest from what is there
        while ((int)start.size() < N + 1) {
            int far = -1; double best = size * 1e-4; P dir{};
            for (int i = 0; i < (int)p.size(); i++) { P e = Sub(p[i], p[start[0]]); for (auto& b : basis) { double q = Dot(e, b); for (int k = 0; k < N; k++) e[k] -= b[k] * q; } double l = std::sqrt(Dot(e, e)); if (l > best) { best = l; far = i; dir = e; } }
            if (far < 0) return false; for (double& x : dir) x /= best; basis.push_back(dir); start.push_back(far);
        }
        P center{}; for (int i : start) for (int k = 0; k < N; k++) center[k] += p[i][k] / (N + 1);
        auto add = [&](const std::array<int, N>& v) { Facet f{ v, Normal(p, v), 0 }; double l = std::sqrt(Dot(f.n, f.n)); if (l < 1e-300) return; for (double& x : f.n) x /= l; f.d = Dot(f.n, p[v[0]]); if (Dot(f.n, center) > f.d) { for (double& x : f.n) x = -x; f.d = -f.d; } facets.push_back(f); };
        for (int s = 0; s <= N; s++) { std::array<int, N> v; int k = 0; for (int i = 0; i <= N; i++) if (i != s) v[k++] = start[i]; add(v); }
        for (int i = 0; i < (int)p.size(); i++) {
            if (std::find(start.begin(), start.end(), i) != start.end()) continue;
            std::map<std::array<int, N - 1>, int> rim; std::vector<Facet> keep; const double eps = size * 1e-10;
            for (auto& f : facets) { if (Dot(f.n, p[i]) - f.d <= eps) { keep.push_back(f); continue; } for (int s = 0; s < N; s++) { std::array<int, N - 1> r; int k = 0; for (int j = 0; j < N; j++) if (j != s) r[k++] = f.v[j]; std::sort(r.begin(), r.end()); rim[r]++; } }
            if (keep.size() == facets.size() || keep.empty()) continue; facets = std::move(keep);
            for (auto& r : rim) if (r.second == 1) { std::array<int, N> v; for (int j = 0; j < N - 1; j++) v[j] = r.first[j]; v[N - 1] = i; add(v); }
        }
        return (int)facets.size() > N;
    }
    double Volume(const std::vector<P>& p) const {               // 3D only
        double v = 0; for (auto& f : facets) { P n = Normal(p, f.v); v += std::fabs(Dot(n, n) > 0 ? std::sqrt(Dot(n, n)) : 0) * (Dot(f.n, p[f.v[0]]) - Dot(f.n, p[facets[0].v[0]])) / 6; } return std::fabs(v);
    }
};
