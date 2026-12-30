// Shaders written in the project: <assets>/shaders/Name.hlsl. A file with a function `surface` shades materials,
// one with a function `fullscreen` changes the finished image. Lines such as
//     property float speed = 2 range(0, 10);
// become fields in the inspector. Types: float, bool, color, vector, texture. Name.graph4d holds the same as a graph of
// connected nodes, see ShaderGraph.h.
#pragma once
#include "Scene.h"
#include <string>
#include <vector>

struct ShaderInfo {
    bool ok = false, fullscreen = false;
    std::string error; int line = 0;
    std::vector<ScriptProperty> properties;    // with their default values
    std::string code;                          // HLSL with the property lines blanked out, so that line numbers still fit
    std::vector<int> lineNodes; int node = 0;  // for graphs: the node each line comes from, and the one with the error
    int version = 0;                           // changes when the file changes
};

namespace Shaders {
constexpr int kMaxProperties = 32, kMaxTextures = 4;
std::vector<std::string> List();               // names without extension, sorted
std::string FileName(const std::string& name); // "Name.hlsl" or "Name.graph4d"
const ShaderInfo* Find(const std::string& name);                    // nullptr if there is no such file
ShaderInfo Parse(const std::string& text);     // HLSL
ShaderInfo ParseFile(const std::string& fileName, const std::string& text);
bool IsGraph(const std::string& fileName);
void SetText(const std::string& name, const std::string& hlsl, const std::vector<int>& lineNodes);   // used in place of the file until Reload
void Reload(const std::string& name);
void Fail(const std::string& name, const std::string& error, int line, int node = 0);   // called by the renderer when it does not compile
void Forget();                                 // reads all files again
bool Refresh();                                // rereads files that changed on disk; true if there were any
void Sync(std::vector<ScriptProperty>& p, const std::string& name);  // matches values with what the shader declares now
extern const char *const kSurfaceTemplate, *const kFullscreenTemplate;
}
