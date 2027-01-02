// Cutting the surface of 4D shapes with flat cuts, and the new surface where a cut goes through the inside. Used to break models into pieces and to carve holes into them.
#pragma once
#include "Mesh4D.h"
#include "Model.h"
#include <array>
#include <functional>
#include <vector>

namespace Cutting {
// ---- the inside of a 3D model, as tetrahedra
using Tet = std::array<uint32_t, 4>;
struct Corner3 { Vec4 p, core; float reach = 1; };
struct Filling { std::vector<Corner3> points; std::vector<Tet> tets; std::vector<uint32_t> surface; };
Filling Fill(const std::vector<Corner3>& corners, const std::vector<uint32_t>& tris);
Filling Fill(const Model& whole);                   // points at the same place become one, so that the inside is found also where a model has seams
// Convex parts that follow the surface closely, for collisions: the corners of each. least: which part of the whole may be empty space in one of them.
std::vector<std::vector<Corner3>> Parts(const Filling& whole, size_t most, double least);
void Shared(size_t count, const std::function<void(size_t)>& work, bool now = false);        // on several processors, where there are threads. now: a picture is waiting for it

// ---- cutting in 4D
struct Bit { Vertex4 c[4]; int look; };             // a tetrahedron of the surface
struct Cell5 { Vec4 p[5]; };                        // a small part of the inside: a simplex of 4D
struct Prism4 { Vec4 p[8]; };                       // the same for a tetrahedron taken along W: four corners at one place, then the same four further on
struct HalfSpace { Vec4 n; double d; };             // inside: dot(n, p) <= d
struct Solid3 { std::vector<Vertex4> v; std::vector<std::vector<int>> faces; };    // a flat convex part of the surface. It stays whole while planes cut it and becomes tetrahedra only at the end, so there are few of them
inline double Side(const Vec4& p, const Vec4& n, double d) { return (double)p.x * n.x + (double)p.y * n.y + (double)p.z * n.z + (double)p.w * n.w - d; }
Vec4 Across(const Bit& t);                          // the direction out of a tetrahedron; its length is six times the size
Solid3 Whole(const Bit& t);
bool Cut(Solid3& s, const HalfSpace& p);            // keeps what is below; false if nothing is
bool Within(Solid3& s, const std::vector<HalfSpace>& planes, size_t skip = ~size_t(0));
void Without(const Solid3& s, const std::vector<HalfSpace>& planes, std::vector<Solid3>& to);      // what lies outside of the convex body; whole if they do not meet
void Divide(const Solid3& s, int look, std::vector<Bit>& to);
// Where a plane goes through a small part of the inside there is new surface.
void Section(const Cell5& c, const HalfSpace& plane, std::vector<Solid3>& to); void Section(const Prism4& c, const HalfSpace& plane, std::vector<Solid3>& to);
double Volume(const std::vector<Bit>& s);           // four-dimensional
std::vector<Vec4> Shell(const std::vector<Bit>& s); // the corners of a convex hull with few of them
}
