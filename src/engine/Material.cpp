#include "Material.h"
#include "Assets.h"
#include "CustomShader.h"
#include "Log.h"
#include <filesystem>
#include <map>

namespace fs = std::filesystem;

void Surface::Reflect(Visitor& v) {
    static const char* patterns[] = { "None", "Checker", "Grid" };
    static const char* mappings[] = { "Fit Object", "World Size" };
    v.Color("Color", color);
    v.TextureRef("Texture", texture);
    v.TextureRef("Normal Map", normalMap);
    if (!v.Interactive() || !texture.empty() || !normalMap.empty()) {
        if (!v.Interactive() || !normalMap.empty()) v.Float("Normal Strength", normalStrength, 0.01f, 0, 4);
        v.Enum("Mapping", mapping, mappings, 2);
        v.Float("Texture Size", textureSize, 0.01f, 0.01f, 1000);
        v.Vector("Texture Offset", textureOffset, 0.01f);
        v.Bool("Pixelated", pixelated);
    }
    v.Enum("Pattern", pattern, patterns, 3);
    if (!v.Interactive() || pattern) { v.Color("Pattern Color", color2); v.Float("Pattern Size", patternSize, 0.01f, 0.01f, 100); }
    v.Float("Roughness", roughness, 0.01f, 0.02f, 1);
    v.Float("Specular", specular, 0.01f, 0, 1);
    v.Color("Emissive", emissive);
    v.Float("Emission", emission, 0.02f, 0, 20);
    static const char* blends[] = { "Opaque", "Cutout", "Transparent", "Additive" };
    static const char* depths[] = { "Normal", "Always On Top", "Only Behind Others", "Invisible, Hides Others" };
    static const char* stencils[] = { "Off", "Write", "Write Invisibly", "Show Inside", "Show Outside" };
    v.ShaderRef("Shader", shader, false);
    if (v.Interactive()) Shaders::Sync(shaderProperties, shader);
    v.Properties(shaderProperties);
    v.Enum("Blend", blend, blends, 4);
    if (!v.Interactive() || blend) v.Float("Opacity", opacity, 0.005f, 0, 1);
    v.Enum("Depth", depth, depths, 4);
    v.Enum("Stencil", stencil, stencils, 5);
    if (!v.Interactive() || stencil) v.Int("Stencil Value", stencilValue, 1, 255);
    v.Int("Render Order", renderOrder, -1000, 1000);
}

namespace {
struct Entry { Surface surface; bool ok = false; fs::file_time_type time{}; };
std::map<std::string, Entry>& Cache() { static std::map<std::string, Entry> c; return c; }
std::map<std::string, Surface>& Before() { static std::map<std::string, Surface> b; return b; }
std::string s_cachedRoot;
fs::path FileOf(const std::string& n) { return fs::u8path(Assets::Root() + "/materials/" + n + ".mat4d"); }
bool Parse(const std::string& text, Surface& out) {
    Json j; std::string err; if (!Json::Parse(text, j, err) || j.type != Json::Object) return false;
    Surface s; ReadFields(j, [&](Visitor& v) { s.Reflect(v); }); out = s; return true;
}
void Load(const std::string& name, Entry& e) {
    std::string text; std::error_code ec; e.time = fs::last_write_time(FileOf(name), ec); if (ec) e.time = {};
    if (!ReadTextFile(FileOf(name).u8string(), text)) { e.ok = false; LOG_ERROR("Material '%s' was not found", name.c_str()); }
    else if (!(e.ok = Parse(text, e.surface))) LOG_ERROR("Material '%s' is damaged", name.c_str());
}
}

std::vector<std::string> Materials::List() { return Assets::List("materials", { ".mat4d" }, false); }
Surface* Materials::Find(const std::string& name) {
    if (!Assets::SafeName(name)) return nullptr;
    if (s_cachedRoot != Assets::Root()) { Cache().clear(); Before().clear(); s_cachedRoot = Assets::Root(); }
    auto it = Cache().find(name);
    if (it == Cache().end()) { it = Cache().emplace(name, Entry()).first; Load(name, it->second); }
    return it->second.ok ? &it->second.surface : nullptr;
}
Surface* Materials::Change(const std::string& name) { Surface* s = Find(name); if (s) Before().emplace(name, *s); return s; }
void Materials::Restore() { for (auto& b : Before()) if (auto it = Cache().find(b.first); it != Cache().end() && it->second.ok) it->second.surface = b.second; Before().clear(); }
std::string Materials::Text(const Surface& s) { Surface c = s; return WriteFields([&](Visitor& v) { c.Reflect(v); }).Dump(); }
bool Materials::Save(const std::string& name) {
    Surface* s = Find(name); if (!s) return false;
    if (!WriteTextFile(FileOf(name).u8string(), Text(*s))) { LOG_ERROR("Could not write material '%s'", name.c_str()); return false; }
    std::error_code ec; Cache()[name].time = fs::last_write_time(FileOf(name), ec); Before().erase(name); return true;
}
bool Materials::SetText(const std::string& name, const std::string& text) { Surface* s = Find(name); return s && Parse(text, *s); }
bool Materials::Create(const std::string& name, const Surface& s) {
    std::error_code ec; if (!Assets::SafeName(name) || fs::exists(FileOf(name), ec)) return false;
    fs::create_directories(FileOf(name).parent_path(), ec); Cache().erase(name);
    return WriteTextFile(FileOf(name).u8string(), Text(s));
}
void Materials::Forget() { Cache().clear(); Before().clear(); }
void Materials::Refresh() {
    for (auto& e : Cache()) {
        std::error_code ec; auto t = fs::last_write_time(FileOf(e.first), ec); if (ec) t = {};
        if (t != e.second.time) { Load(e.first, e.second); Before().erase(e.first); }
    }
}
const Surface& Materials::Missing() { static const Surface s = [] { Surface m; m.color = m.emissive = { 1, 0, 0.8f, 1 }; m.emission = 0.5f; return m; }(); return s; }

std::vector<std::string> Textures::List() { return Assets::List("textures", {}, true); }
bool Textures::Exists(const std::string& n) { std::error_code ec; return Assets::SafeName(n) && fs::is_regular_file(fs::u8path(Assets::Root() + "/textures/" + n), ec); }
