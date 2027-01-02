// A 4D object's surface is three-dimensional, so meshes are made of tetrahedra rather than triangles.
#pragma once
#include <memory>
#include <functional>
#include "Math4D.h"
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

struct Vertex4 { Vec4 p, n, t; };             // t: place in the image (x, y), where w is 1

// A convex part of a mesh, for collisions: the hull of the corners, grown by a rounding radius.
struct ConvexPiece {
    std::vector<Vec4> verts; std::vector<std::pair<int, int>> edges;
    std::vector<std::pair<Vec4, float>> planes;   // flat cells: dot(n, p) <= d inside; empty for rounded pieces
    float round = 0;
};

// Finds quickly where a line meets a mesh. Each level has a box around two boxes of the one below; those of the first are around a few tetrahedra.
struct MeshTree { struct Box { Vec4 low, high; }; std::vector<uint32_t> order; std::vector<std::vector<Box>> levels; };

struct Mesh4D {
    std::string name;
    std::vector<Vertex4> verts;
    std::vector<uint32_t> tets;   // 4 indices per tetrahedron
    std::vector<Vec4> edges;      // 2 points per wireframe segment
    float radius = 0;             // bounding radius around the origin
    Vec4 halfExtent;              // largest |coordinate| on each axis
    std::vector<ConvexPiece> pieces;   // shapes that are not in the table of exact formulas; together they fill the object
    bool hasMass = false; Vec4 centroid, moment;   // of the pieces, for models; see ConvexShape
    bool closed = true;           // false for the terrain sheet
    bool ground = false;          // a terrain: too large for outlines
    int layers = 0;               // the tetrahedra and the vertices come in that many equal layers along W, from -0.5 to 0.5: only a few of them are in a slice
    const Mesh4D* rest = nullptr;    // of shapes that move: the resting one, which has the same tetrahedra
    uint64_t version = 0;         // shapes that move get a new, unique number whenever they change; others keep 0
    std::shared_ptr<void> loaded; // what PrepareMesh made of it
    std::shared_ptr<const MeshTree> tree;      // of meshes that holes were cut into
    // A model that moves, while BendOnCard is set: the graphics card moves the vertices. `verts` and `edges` are then out of date until somebody calls Settle.
    struct Bend { virtual ~Bend() = default; virtual void Now(Mesh4D& m) const = 0; }; mutable std::shared_ptr<const Bend> bend;
};

// Brings a finished mesh to the graphics card, from any thread, so that the picture that shows it first does not have to wait. Set by a renderer that can.
// Where a line meets a tetrahedron: from + way * at, if that is from `start` on.
bool MeetsTet(const Vec4& a, const Vec4& b, const Vec4& c, const Vec4& d, const Vec4& from, const Vec4& way, float start, float& at, Vec4* normal = nullptr);
std::shared_ptr<const MeshTree> MakeTree(const Mesh4D& m);
bool MeetsMesh(const Mesh4D& m, const Vec4& from, const Vec4& way, float& nearest, Vec4& normal);       // needs its tree. nearest: as far as is looked; then where it is met
extern std::function<std::shared_ptr<void>(const Mesh4D&)> PrepareMesh;
extern bool BendOnCard;                                             // set by a renderer that can move the vertices of models itself
inline void Settle(const Mesh4D& m) { if (auto b = std::move(m.bend)) { m.bend = nullptr; b->Now(const_cast<Mesh4D&>(m)); } }      // for all who look at the vertices

const std::vector<std::string>& MeshNames();
const Mesh4D* GetMesh(const std::string& name);  // nullptr if unknown; built on first use

// Height of the built-in terrain in its unit space (x, z, w in [-0.5, 0.5]).
float TerrainHeight(float x, float z, float w);

// Closest hit of a ray (in camera view space) with the object's visible cross-section. Returns distance or -1.
float RaycastSlice(const Mesh4D& mesh, const Affine4& localToView, const Vec4& dirView);
