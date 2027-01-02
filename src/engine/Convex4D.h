// Exact collision between convex 4D shapes: polytopes from their cells, curved shapes from formulas.
#pragma once
#include "Math4D.h"
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

struct ConvexShape {
    enum Kind { Polytope, Ball, Spherinder, Cubinder, Duocylinder, Hypercone };
    struct Plane { Vec4 n; float d; };         // dot(n, p) <= d inside; the flat cells of the shape
    Kind kind = Polytope;
    std::vector<Vec4> verts;                   // polytopes only
    std::vector<std::pair<int, int>> edges;    // polytopes only
    std::vector<Plane> planes;
    float bound = 0;                           // radius around the local origin
    Vec4 centroid, moment;                     // center of mass, and mean squared distance from it per axis
};
const ConvexShape* GetConvexShape(const std::string& mesh);   // nullptr if the mesh is not convex
// Objects that are not convex, such as rings, as a set of convex parts with the mass of the whole. nullptr if the mesh has none.
struct ConvexSet {
    struct Part { ConvexShape shape; float round = 0; Vec4 center; float reach = 0, inner = 0; Vec4 low, high; };   // reach: a ball around center that holds the part, inner: one inside it; low, high: the box around it
    std::vector<Part> parts; Vec4 centroid, moment, low, high; float bound = 0;      // low, high: the box around all of them
    // Boxes around groups of parts, so that the few near something are found without looking at each.
    struct Box { Vec4 low, high; int first = 0, count = 0, other = 0; }; std::vector<Box> boxes; std::vector<int> order; void Group();
    template <class F> void Near(const F& meets, std::vector<int>& out) const {      // meets(low, high). The parts in their usual order
        out.clear(); if (boxes.empty()) { for (size_t i = 0; i < parts.size(); i++) if (meets(parts[i].low, parts[i].high)) out.push_back((int)i); return; }
        int stack[64], n = 0; stack[n++] = 0; while (n) { const int at = stack[--n]; const Box& b = boxes[at]; if (!meets(b.low, b.high)) continue; if (!b.count) { stack[n++] = b.other; stack[n++] = at + 1; continue; } for (int i = b.first; i < b.first + b.count; i++) if (const Part& p = parts[order[i]]; meets(p.low, p.high)) out.push_back(order[i]); }
        std::sort(out.begin(), out.end());
    }
};
const ConvexSet* GetConvexSet(const std::string& mesh);
ConvexSet MakeConvexSet(const struct Mesh4D& m);             // of its pieces
void ForgetConvex(const std::string& mesh);                    // after a mesh has changed
const ConvexShape* PointShape();                              // with a radius: a hypersphere

struct ConvexInstance {
    const ConvexShape* shape = nullptr;
    Vec4 origin; Mat4 rot; Vec4 scale{ 1, 1, 1, 1 };
    float radius = 0;                          // rounds the shape outwards
};
struct ConvexContact { Vec4 p; float depth; };

Vec4 ConvexSupport(const ConvexInstance& s, const Vec4& dir);  // farthest point in a direction
// Points spread around the farthest feature: the corners of a flat cell, the rim of a disc, or nearly one point.
void ConvexFeature(const ConvexInstance& s, const Vec4& dir, float spread, std::vector<Vec4>& out);
// Where a line enters and leaves the shape (its rounding radius is ignored). normal: the surface at the entry.
bool RaycastConvex(const ConvexInstance& s, const Vec4& from, const Vec4& dir, float& enter, float& leave, Vec4& normal);
// Smallest movement that separates the shapes: b must move by n * depth. Returns false when they do not touch;
// n is then a direction that separates them; with `nearest`, for shapes with a radius, it is the one of the shortest gap.
bool CollideConvex(const ConvexInstance& a, const ConvexInstance& b, Vec4& n, float& depth, std::vector<ConvexContact>& contacts, bool nearest = false);
