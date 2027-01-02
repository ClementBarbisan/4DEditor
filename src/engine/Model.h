// 3D models made four-dimensional. A file <assets>/models/<name>.model4d keeps the 3D triangles and how they continue along W;
// the 4D surface is built from it when a scene first uses the mesh. "robot" is the whole model, "robot#2" what wears its second material.
#pragma once
#include "Json.h"
#include "Material.h"
#include "Mesh4D.h"
#include "Skeleton.h"
#include <memory>

struct GameObject; class Scene;
struct Station { float w, s, a, dw, ds, da; };   // place along W, scale and turn there, and how fast they change
// Remembers how each vertex of a built model came from its 3D points, so that the 4D shape can follow the bones.
struct ModelRig : std::enable_shared_from_this<ModelRig> {
    struct Corner { Vec4 p, n; Skeleton::Weight weight; Vec4 core; float reach = 1; }; struct From { uint32_t station, corner; };
    std::vector<Station> stations; std::vector<Corner> corners; std::vector<From> verts, edges; uint32_t surface = 0;    // surface: that many corners lie on the model, others close its ends or draw its outline
    float thickness = 1; bool body = false;    // body: shrinks towards the cores, see Model
    // One list of matrices for the whole model, or one per station when the movement travels along W.
    void Apply(const std::vector<std::vector<Affine4>>& joints, Mesh4D& out) const;
    // The same, but leaves the vertices to the graphics card, see Mesh4D::bend. Only finds out how large the shape becomes: at least as large as it is. False if that is not possible.
    bool Later(std::vector<std::vector<Affine4>>& joints, Mesh4D& out) const;
    struct Extent { std::vector<Vec4> low, high, sum; Vec4 all; float ana = 0; bool turned = false; };      // for each joint: the box around its points, and what they add up to (w: how many)
    mutable std::shared_ptr<const Extent> extent; mutable std::shared_ptr<void> loaded;        // loaded: what a renderer keeps
};
struct ModelBend : Mesh4D::Bend { std::shared_ptr<const ModelRig> rig; std::vector<std::vector<Affine4>> joints; std::vector<Vec4> centers; void Now(Mesh4D& m) const override; };
struct Model {
    // Along W it shrinks towards its middle like a hypersphere, evenly to a point, or not at all. A Body keeps its size and place: every
    // limb gets thinner around its own middle, and thin ones end sooner.
    enum { Rounded, Tapered, Straight, Body };
    struct Look { std::string name, texture; Vec4 color{ 1, 1, 1, 1 }, emissive{ 0, 0, 0, 1 }; float roughness = 0.6f; int blend = 0; };
    std::string source; int shape = Rounded; float thickness = 0.6f, twist = 0;     // thickness: along W, the longest side of the model is 1; twist: degrees around Y from one end to the other
    std::vector<Vec4> points, uvs;             // 3D positions around the middle; one uv per corner of each triangle, or none
    std::vector<uint32_t> triangles; std::vector<int> looks; std::vector<Look> materials;    // looks: which material, per triangle
    std::vector<std::vector<Vec4>> hulls;      // convex parts of the 3D shape
    int grid = 0; std::vector<float> depth;    // signed distance to the surface on a grid around the model, to close straight ends
    std::vector<Vec4> cores;                   // for a Body: the middle of the limb below each point
    // A piece of a broken model is not a 3D shape that continues along W, it is already four-dimensional: its surface, one look for each tetrahedron, and the corners
    // of the hull for collisions. All places are those in the whole model. pivot is the one that becomes the middle; bone: the one it goes with.
    std::vector<Vertex4> solid; std::vector<uint32_t> solidTets; std::vector<Vec4> shell; Vec4 pivot; int bone = -1;
    int steps = 0;                             // in how many steps a round shape goes along W; 0: by the size of the model. Not saved.
    struct Corner { Vec4 p, core; float reach; }; void Along(const std::vector<Corner>& part, std::vector<ConvexPiece>& out) const;      // for a Body without a twist: what a convex part of it is in 4D, in convex pieces
    std::vector<std::vector<Station>> Stations() const; static Vec4 Lift(const Station& s, const Vec4& p, const Vec4& core, float reach);      // how Build brings a 3D point into 4D
    Vec4 low, high;
    Skeleton skeleton; std::vector<Skeleton::Weight> weights;    // per point; empty for models that cannot move

    void Measure(); void FindCores(); void Divide(); std::vector<float> Reaches() const;     // how far along W the body goes at each point; 1: the whole thickness
    Vec4 GridPoint(int i, int j, int k) const;
    Json Save() const; bool Load(const Json& j, std::string& error);
    Mesh4D Build(int material = -1, ModelRig* rig = nullptr) const;     // -1: everything
    bool Moves() const { return !skeleton.joints.empty() && weights.size() == points.size(); }
};

// The convex hull of points in 4D; false if they are flat. Its size, its middle and how it is spread around that, for those who ask.
bool WrapConvex(const std::vector<Vec4>& points, ConvexPiece& out, float* volume = nullptr, Vec4* centroid = nullptr, Vec4* moment = nullptr);

namespace Models {
std::vector<std::string> List();
std::string PathOf(const std::string& name);
const Model* Find(const std::string& name);    // nullptr if there is none; "#2" is ignored
const Mesh4D* Mesh(const std::string& name);   // see GetMesh
const ModelRig* Rig(const std::string& name);  // for the same names; nullptr if the model cannot move
bool Write(const std::string& name, const Model& m, std::string& error);    // also replaces what is in use
void Forget();                                 // look at the files again
void Dress(Surface& s, const Model::Look& look);
// An object that wears the materials of the model. Each material after the first gets a child. nullptr if there is no such model.
GameObject* Place(Scene& scene, const std::string& name, GameObject* parent, bool solid);
}
