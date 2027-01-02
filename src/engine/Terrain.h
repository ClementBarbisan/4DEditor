// Terrains that are made by hand: a height for every place of a grid over X, Z and W. They are kept in
// <assets>/terrains/<name>.terrain4d. A MeshRenderer shows one with the mesh "Terrain/<name>", and a Collider of the shape Terrain
// beside it is then exactly what is seen. Everything here is in the unit space of the mesh: X, Z and W from -0.5 to 0.5.
#pragma once
#include "Mesh4D.h"
#include <string>
#include <vector>

struct TerrainShape {
    int across = 64, along = 32;               // cells along X and Z, and along W
    std::vector<float> heights;                // X first, then Z, then W
    float slope = 0;                           // the steepest there is, or a little more; see Measure

    size_t Index(int x, int z, int w) const { return x + (size_t)(across + 1) * (z + (size_t)(across + 1) * w); }
    size_t Count() const { return (size_t)(across + 1) * (across + 1) * (along + 1); }
    float At(float x, float z, float w) const; // on the surface itself, between the places of the grid too
    void Measure();                            // after any change
    std::string Save() const; bool Load(const std::string& text, std::string& error);
};
struct TerrainBrush {
    enum { Raise, Lower, Smooth, Flatten, Roughen };
    int kind = Raise; float size = 5, strength = 5, reach = 5; bool everyW = false;       // all in units of the world. strength: per second. reach: along W
};

namespace Terrains {
enum { Flat, Hills };
bool Is(const std::string& mesh);              // whether the name of a mesh means one of these
std::string NameOf(const std::string& mesh); std::string MeshOf(const std::string& name);      // "Terrain/Valley" and "Valley"
std::vector<std::string> List(); std::string PathOf(const std::string& name);
TerrainShape* Find(const std::string& name);   // nullptr if missing or damaged; read again when the file changes, after Refresh
const Mesh4D* Mesh(const std::string& name);
bool Create(const std::string& name, int across, int along, int start); bool Copy(const std::string& from, const std::string& to);
bool Write(const std::string& name); bool SetText(const std::string& name, const std::string& text); void Refresh(); void Forget();      // as for Animations
// Works on the place `at`, as long as dt seconds do. size: of the object. level: the height that Flatten aims at. Returns whether anything has changed.
bool Paint(const std::string& name, const Vec4& at, const Vec4& size, const TerrainBrush& brush, float dt, float level);
}
