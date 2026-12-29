// A 4D object's surface is three-dimensional, so meshes are made of tetrahedra rather than triangles.
#pragma once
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
    const Mesh4D* rest = nullptr;    // of shapes that move: the resting one, which has the same tetrahedra
    uint64_t version = 0;         // shapes that move get a new, unique number whenever they change; others keep 0
};

const std::vector<std::string>& MeshNames();
const Mesh4D* GetMesh(const std::string& name);  // nullptr if unknown; built on first use

// Height of the built-in terrain in its unit space (x, z, w in [-0.5, 0.5]).
float TerrainHeight(float x, float z, float w);

// Closest hit of a ray (in camera view space) with the object's visible cross-section. Returns distance or -1.
float RaycastSlice(const Mesh4D& mesh, const Affine4& localToView, const Vec4& dirView);
