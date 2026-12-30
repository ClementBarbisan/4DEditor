// How a surface looks. A MeshRenderer has its own Surface, or refers to a material: a Surface kept in a
// file (<assets>/materials/Name.mat4d) that many objects share.
#pragma once
#include "Scene.h"
#include <string>
#include <vector>

struct Surface {
    enum { FitObject, WorldSize };             // Texture Size 1: the image spans the whole object, or one unit
    Vec4 color{ 0.8f, 0.8f, 0.82f, 1 }, color2{ 0.45f, 0.45f, 0.5f, 1 }, emissive{ 0, 0, 0, 1 };
    float emission = 0, roughness = 0.5f, specular = 0.4f, patternSize = 0.5f;
    int pattern = 0;                           // None, Checker, Grid (all evaluated in 4D)
    std::string texture, normalMap;            // files in <assets>/textures
    int mapping = FitObject; float textureSize = 1, normalStrength = 1; Vec4 textureOffset; bool pixelated = false;
    std::string shader; std::vector<ScriptProperty> shaderProperties;      // a file in <assets>/shaders, and its values
    enum { Opaque, Cutout, Transparent, Additive }; int blend = Opaque; float opacity = 1;
    enum { DepthNormal, AlwaysOnTop, OnlyBehind, HidesOnly }; int depth = DepthNormal;
    enum { NoStencil, StencilWrite, StencilWriteInvisible, StencilInside, StencilOutside }; int stencil = NoStencil, stencilValue = 1;   // see README
    int renderOrder = 0;                       // lower is drawn earlier
    bool SeeThrough() const { return blend == Transparent || blend == Additive; }
    void Reflect(Visitor& v);
};

namespace Materials {
std::vector<std::string> List();               // names without extension, sorted
Surface* Find(const std::string& name);        // nullptr if missing or damaged; edits show up at once but are not saved
Surface* Change(const std::string& name);      // the same for a running game: Restore undoes the changes when it ends
void Restore();
bool Save(const std::string& name);            // writes the current state
std::string Text(const Surface& s);
bool SetText(const std::string& name, const std::string& text);   // replaces the current state, for undo
bool Create(const std::string& name, const Surface& s);           // fails if the file exists
void Refresh();                                // rereads files that changed on disk
void Forget();                                 // reads all files again
const Surface& Missing();                      // bright pink
}
namespace Textures { std::vector<std::string> List(); bool Exists(const std::string& name); }
