// What holds what: the inside of a model as a grid of cells in all four dimensions. What is not connected any more, at any W, to where the model stands has to fall. Used by Carvable.
#pragma once
#include "Cutting.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <random>

struct Support {
    enum { Stands, Falls, Crushed, Gone };      // Crushed: gives way, so that the part above comes off. Gone: has fallen before
    struct Grain { Vec4 p; float m; int cell; };
    struct Cell { Vec4 middle; std::array<int, 4> at; double whole = 0, now = 0; bool ground = false, edge = false; char state = Stands; };
    struct Link { int a, b; };
    std::vector<Grain> grains; std::vector<Cell> cells; std::vector<Link> links; std::vector<int> grid; Vec4 low, step, scale; float unit = 1; int n[4] = {}; bool ready = false; int foot = 1; bool footLow = true; float needs = 0; std::vector<double> first;       // foot: the axis that goes down, and on which side. needs: which part of a layer has to be left, at one W at least, to hold what is above. first: what each layer had at each W

    int Index(const Vec4& p, int* q) const { int k = 0; for (int i = 3; i >= 0; i--) { q[i] = (int)std::floor((p[i] - low[i]) / step[i]); if (q[i] < 0 || q[i] >= n[i]) return -1; k = k * n[i] + q[i]; } return k; }
    int Grid(const int* q) const { int k = 0; for (int i = 3; i >= 0; i--) { if (q[i] < 0 || q[i] >= n[i]) return -1; k = k * n[i] + q[i]; } return grid[k]; }
    // The state at a place. Between cells that have something, the nearest one counts.
    int At(const Vec4& p) const {
        int q[4]; const int k = Index(p, q); if (k >= 0 && grid[k] >= 0 && cells[grid[k]].state != Crushed) return cells[grid[k]].state; for (int i = 0; i < 4; i++) q[i] = (int)std::floor((p[i] - low[i]) / step[i]);
        float best = 1e30f; int r = Stands; for (int c = 0; c < 81; c++) { const int o[4] = { q[0] + c % 3 - 1, q[1] + c / 3 % 3 - 1, q[2] + c / 9 % 3 - 1, q[3] + c / 27 - 1 }, g = Grid(o); if (g < 0 || cells[g].state == Crushed) continue; const float d = Length((cells[g].middle - p) * scale); if (d < best) { best = d; r = cells[g].state; } } return r;
    }

    void Build(const std::vector<Cutting::Prism4>& blocks, const std::vector<Cutting::Cell5>& simplices, const Vec4& size, float hole) {
        scale = size; for (int i = 0; i < 4; i++) scale[i] = std::max(std::fabs(scale[i]), 1e-4f); Vec4 high(-1e9f, -1e9f, -1e9f, -1e9f); low = high * -1; auto reach = [&](const Vec4* p, int c) { for (int k = 0; k < c; k++) for (int i = 0; i < 4; i++) { low[i] = std::min(low[i], p[k][i]); high[i] = std::max(high[i], p[k][i]); } };
        for (auto& b : blocks) reach(b.p, 8); for (auto& b : simplices) reach(b.p, 5); if (low.x > high.x) return; const Vec4 wide = (high - low) * scale; const float most = std::max({ wide.x, wide.y, wide.z, wide.w }); unit = std::clamp(hole * 0.3f, most / 44, most / 8);
        for (int i = 0; i < 4; i++) { step[i] = unit / scale[i]; n[i] = std::max(1, (int)std::ceil(wide[i] / unit + 0.01f)); low[i] -= (n[i] * step[i] - (high[i] - low[i])) / 2; } grid.assign((size_t)n[0] * n[1] * n[2] * n[3], -1);
        std::mt19937 random(4711); auto any = [&] { return (random() >> 8) / 16777216.0f; }; const double cell = (double)step.x * step.y * step.z * step.w;
        auto fill = [&](double volume, float extent, auto&& place) {        // a grain stands for the part of the volume around it
            if (!(volume > cell * 1e-7)) return; const int count = std::clamp((int)std::ceil(std::max(volume / cell * 6, (double)extent / unit)), 1, 4000);
            for (int i = 0; i < count; i++) { const Vec4 p = place(); int q[4]; const int k = Index(p, q); if (k < 0) continue; if (grid[k] < 0) { grid[k] = (int)cells.size(); Cell c; for (int a = 0; a < 4; a++) { c.at[a] = q[a]; c.middle[a] = low[a] + (q[a] + 0.5f) * step[a]; } cells.push_back(c); } const float m = float(volume / cell / count); cells[grid[k]].whole += m; grains.push_back({ p, m, grid[k] }); } };
        auto det = [](const Vec4& a, const Vec4& b, const Vec4& c, const Vec4& d) { return std::fabs((double)Dot(Cross(a, b, c), d)); };
        auto wideOf = [&](const Vec4* p, int c) { float r = 0; for (int i = 1; i < c; i++) r = std::max(r, Length((p[i] - p[0]) * scale)); return r; };
        auto weights = [&](float* w, int c) { float s = 0; for (int i = 0; i < c; i++) s += w[i] = -std::log(any() + 1e-7f); for (int i = 0; i < c; i++) w[i] /= s; };
        for (auto& b : blocks) { Vec4 e[4], up; for (int k = 0; k < 4; k++) { e[k] = (b.p[k] + b.p[k + 4]) * 0.5f; up += (b.p[k + 4] - b.p[k]) * 0.25f; } fill(det(e[1] - e[0], e[2] - e[0], e[3] - e[0], up) / 6, wideOf(b.p, 8), [&] { float w[4]; weights(w, 4); const float t = any(); Vec4 p; for (int k = 0; k < 4; k++) p += (b.p[k] * (1 - t) + b.p[k + 4] * t) * w[k]; return p; }); }
        for (auto& b : simplices) fill(det(b.p[1] - b.p[0], b.p[2] - b.p[0], b.p[3] - b.p[0], b.p[4] - b.p[0]) / 24, wideOf(b.p, 5), [&] { float w[5]; weights(w, 5); Vec4 p; for (int k = 0; k < 5; k++) p += b.p[k] * w[k]; return p; });
        for (auto& c : cells) c.now = c.whole;
        for (size_t i = 0; i < cells.size(); i++) for (int c = 0; c < 81; c++) { const int d[4] = { c % 3 - 1, c / 3 % 3 - 1, c / 9 % 3 - 1, c / 27 - 1 }; const int l = d[0] * d[0] + d[1] * d[1] + d[2] * d[2] + d[3] * d[3]; if (!l || l > 2) continue; const int q[4] = { cells[i].at[0] + d[0], cells[i].at[1] + d[1], cells[i].at[2] + d[2], cells[i].at[3] + d[3] }, g = Grid(q); if (g > (int)i) links.push_back({ (int)i, g }); else if (g < 0 && l == 1) cells[i].edge = true; }
    }
    void Remove(const Vec4& at, const Vec4& reach, const std::vector<Cutting::HalfSpace>& planes) {
        size_t k = 0; for (auto& g : grains) { bool in = true; for (int i = 0; i < 4 && in; i++) in = std::fabs(g.p[i] - at[i]) <= reach[i]; for (size_t i = 0; i < planes.size() && in; i++) in = Cutting::Side(g.p, planes[i].n, planes[i].d) <= 0; if (in) cells[g.cell].now -= g.m; else grains[k++] = g; } grains.resize(k); for (auto& c : cells) if (c.now < c.whole * 1e-3) c.now = 0;
    }

    bool Holds(int i) const { return cells[i].state == Stands && cells[i].now > cells[i].whole * 0.15; }        // less than that is too thin
    template <class F> void Groups(F&& each) const {         // what hangs together now
        std::vector<int> root(cells.size()); std::iota(root.begin(), root.end(), 0); auto top = [&](int i) { while (root[i] != i) i = root[i] = root[root[i]]; return i; }; 
        for (auto& l : links) if (Holds(l.a) && Holds(l.b)) root[top(l.a)] = top(l.b); std::map<int, std::vector<int>> all; for (int i = 0; i < (int)cells.size(); i++) if (Holds(i)) all[top(i)].push_back(i); for (auto& g : all) each(g.second);
    }
    int Slabs() const { return foot == 3 ? 1 : n[3]; }
    // For each layer from the foot up, and each W: how much of it stands on the ground by what is below. What only hangs from above holds nothing.
    std::vector<double> Carries() const {
        const int count = n[foot]; auto layer = [&](int i) { return footLow ? cells[i].at[foot] : count - 1 - cells[i].at[foot]; }; std::vector<std::vector<int>> in(count); std::vector<std::vector<std::pair<int, int>>> tied(count); const int slabs = Slabs(); std::vector<double> r((size_t)count * slabs);
        for (int i = 0; i < (int)cells.size(); i++) if (Holds(i)) in[layer(i)].push_back(i); for (auto& l : links) if (Holds(l.a) && Holds(l.b)) tied[std::max(layer(l.a), layer(l.b))].push_back({ l.a, l.b });
        std::vector<int> root(cells.size()); std::iota(root.begin(), root.end(), 0); auto top = [&](int i) { while (root[i] != i) i = root[i] = root[root[i]]; return i; }; std::vector<char> on(cells.size()); for (size_t i = 0; i < cells.size(); i++) on[i] = Holds((int)i) && cells[i].ground;
        for (int y = 0; y < count; y++) { for (auto [a, b] : tied[y]) { a = top(a); b = top(b); if (a != b) { root[a] = b; on[b] |= on[a]; } } for (int i : in[y]) if (on[top(i)]) r[(size_t)y * slabs + (slabs > 1 ? cells[i].at[3] : 0)] += cells[i].now; } return r;
    }
    // ground: for each cell, whether it touches something solid: 2, if that is below it, else 1. What is only beside it does not carry it, unless there is nothing below at all, as for a beam between two walls. False: it stands on nothing, so nothing can fall.
    bool Start(const std::vector<char>& ground) {
        bool any = false; const char least = std::count(ground.begin(), ground.end(), 2) > 0 ? 2 : 1; for (size_t i = 0; i < cells.size(); i++) any |= cells[i].ground = ground[i] >= least; if (!any) for (auto& c : cells) any |= c.ground = c.at[foot] == (footLow ? 0 : n[foot] - 1);         // it hovers: then it stands on its lowest part
        if (!any) return false;
        std::vector<std::vector<int>> loose; std::vector<double> now; for (auto& c : cells) { now.push_back(c.now); c.now = c.whole; } Groups([&](const std::vector<int>& g) { bool on = false; for (int i : g) on |= cells[i].ground; if (!on) loose.push_back(g); });
        // Loose bits of the model hang on what is nearest to them.
        std::vector<int> main; { std::vector<char> off(cells.size()); for (auto& g : loose) for (int i : g) off[i] = 1; for (size_t i = 0; i < cells.size(); i++) if (!off[i]) main.push_back((int)i); }
        for (auto& g : loose) { int from = g[0], to = -1; float best = 1e30f; const size_t skip = 1 + g.size() / 64; for (size_t k = 0; k < g.size(); k += skip) for (int i : main) { const Vec4 d = (cells[i].middle - cells[g[k]].middle) * scale; const float l = Dot(d, d); if (l < best) { best = l; from = g[k]; to = i; } } if (to >= 0) links.push_back({ from, to }); }
        first = Carries(); for (size_t i = 0; i < cells.size(); i++) cells[i].now = now[i]; return ready = true;
    }
    // Marks what falls, and what gives way between it and the rest. False: everything stands.
    bool Judge(std::vector<std::pair<Vec4, Vec4>>& boxes) {
        std::vector<int> seam;
        if (needs > 0) { const std::vector<double> left = Carries(); int weak = -1; double least = needs; const int slabs = Slabs();
            for (int y = 0; y < n[foot]; y++) { auto near3 = [&](const std::vector<double>& v, int w) { double r = 0; for (int i = std::max(w - 1, 0); i <= std::min(w + 1, slabs - 1); i++) r += v[(size_t)y * slabs + i]; return r; }; double most = 0, best = 0; for (int w = 0; w < slabs; w++) most = std::max(most, near3(first, w)); for (int w = 0; w < slabs; w++) if (const double a = near3(first, w); a > most * 0.3) best = std::max(best, near3(left, w) / a); if (best > 0 && best < least) { least = best; weak = y; } }       // the W where the most is left counts
            if (weak >= 0) { for (size_t i = 0; i < cells.size(); i++) if ((footLow ? cells[i].at[foot] : n[foot] - 1 - cells[i].at[foot]) == weak && cells[i].state == Stands && cells[i].now > 0) { cells[i].state = Crushed; seam.push_back((int)i); } } }      // too little is left there: it gives way
        std::vector<int> over; Groups([&](const std::vector<int>& g) { for (int i : g) if (cells[i].ground) return; over.insert(over.end(), g.begin(), g.end()); }); if (over.empty()) { for (int i : seam) cells[i].state = Stands; return false; } for (int i : over) cells[i].state = Falls;
        for (auto& l : links) for (auto [a, b] : { std::pair(l.a, l.b), std::pair(l.b, l.a) }) if (cells[a].state == Falls && cells[b].state == Stands && cells[b].now > 0) { cells[b].state = Crushed; seam.push_back(b); }      // the thin rest between them
        std::vector<char> done(cells.size()); for (int i : seam) if (!done[i]) {       // as few boxes as possible
            auto lo = cells[i].at, hi = lo; done[i] = 1; for (bool grown = true; grown;) { grown = false; for (int a = 0; a < 4; a++) for (int side = 0; side < 2; side++) {
                auto l = lo, h = hi; l[a] = h[a] = side ? hi[a] + 1 : lo[a] - 1; bool good = true, some = false; std::vector<int> in; std::array<int, 4> q; for (q[0] = l[0]; q[0] <= h[0] && good; q[0]++) for (q[1] = l[1]; q[1] <= h[1] && good; q[1]++) for (q[2] = l[2]; q[2] <= h[2] && good; q[2]++) for (q[3] = l[3]; q[3] <= h[3] && good; q[3]++) { const int g = Grid(q.data()); if (g < 0 || cells[g].now <= 0) continue; if (cells[g].state != Crushed) good = false; else if (!done[g]) { some = true; in.push_back(g); } }
                if (!good || !some) continue; (side ? hi : lo)[a] = l[a]; for (int g : in) done[g] = 1; grown = true; } }
            Vec4 a, b; for (int k = 0; k < 4; k++) { a[k] = low[k] + lo[k] * step[k]; b[k] = low[k] + (hi[k] + 1) * step[k]; } boxes.push_back({ a, b }); }
        return true;
    }
    void Settle() { size_t k = 0; for (auto& g : grains) if (cells[g.cell].state == Stands) grains[k++] = g; grains.resize(k); for (auto& c : cells) if (c.state != Stands) { c.state = c.state == Crushed ? Crushed : Gone; c.now = 0; } }       // afterwards
};
