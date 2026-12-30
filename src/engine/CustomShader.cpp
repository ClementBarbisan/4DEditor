#include "CustomShader.h"
#include "Assets.h"
#include "ShaderGraph.h"
#include "Log.h"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <map>
#include <regex>

namespace fs = std::filesystem;

const char* const Shaders::kSurfaceTemplate = R"(// A material shader. It runs for every visible point of a surface.
property color glow = (0.2, 0.7, 1);
property float bands = 3 range(0.1, 20);
property float speed = 1 range(0, 10);

void surface(inout SurfaceInfo s)
{
    // s.world is the 4D position in the scene, so patterns can change along W too.
    float wave = sin(s.world.y * bands + s.world.w * 2 - time * speed) * 0.5 + 0.5;
    float rim = pow(1 - s.facing, 3);
    s.emission += glow.rgb * (pow(wave, 8) + rim);
}
)";
const char* const Shaders::kFullscreenTemplate = R"(// A fullscreen shader. It runs for every pixel of the finished image.
property color tint = (1, 0.95, 0.85);
property float vignette = 0.5 range(0, 1);

float3 fullscreen(ScreenInfo s)
{
    float2 d = s.uv - 0.5;
    float3 c = s.color * tint.rgb;
    return c * (1 - dot(d, d) * 2 * vignette);
}
)";

namespace {
struct Entry { ShaderInfo info; bool exists = false, live = false;   // live: from SetText
    fs::file_time_type time{}; };
std::map<std::string, Entry>& Cache() { static std::map<std::string, Entry> c; return c; }
std::string s_root; int s_version = 0;
fs::path PathOf(const std::string& name) { return fs::u8path(Assets::Root() + "/shaders/" + Shaders::FileName(name)); }
fs::file_time_type TimeOf(const std::string& name) { std::error_code ec; auto t = fs::last_write_time(PathOf(name), ec); return ec ? fs::file_time_type() : t; }
void Load(const std::string& name, Entry& e) {
    std::string text; e = {}; e.time = TimeOf(name); e.exists = ReadTextFile(PathOf(name).u8string(), text);
    if (e.exists) e.info = Shaders::ParseFile(Shaders::FileName(name), text);
    e.info.version = ++s_version;
    if (!e.exists) LOG_ERROR("Shader '%s' was not found", name.c_str());
    else if (!e.info.ok) LOG_ERROR("%s:%d: %s", Shaders::FileName(name).c_str(), std::max(e.info.line, 1), e.info.error.c_str());
}
// Blanks out comments, keeping every line break.
std::string WithoutComments(std::string s) {
    for (size_t i = 0; i + 1 < s.size(); i++) {
        if (s[i] == '/' && s[i + 1] == '/') while (i < s.size() && s[i] != '\n') s[i++] = ' ';
        else if (s[i] == '/' && s[i + 1] == '*') { size_t e = s.find("*/", i + 2); e = e == std::string::npos ? s.size() : e + 2; for (; i < e; i++) if (s[i] != '\n') s[i] = ' '; i--; }
    }
    return s;
}
}

bool Shaders::IsGraph(const std::string& f) { return f.size() > 8 && f.compare(f.size() - 8, 8, ".graph4d") == 0; }
std::string Shaders::FileName(const std::string& name) {     // text wins if there are both
    std::error_code ec; auto base = Assets::Root() + "/shaders/" + name;
    return name + (!fs::exists(fs::u8path(base + ".hlsl"), ec) && fs::exists(fs::u8path(base + ".graph4d"), ec) ? ".graph4d" : ".hlsl");
}
ShaderInfo Shaders::ParseFile(const std::string& file, const std::string& text) {
    if (!IsGraph(file)) return Parse(text);
    ShaderGraph g; std::string code, error; std::vector<int> lines; int bad = 0; ShaderInfo r;
    if (!g.Load(text, error) || !g.Hlsl(code, lines, error, bad)) { r.error = error; r.node = bad; r.fullscreen = g.fullscreen; return r; }
    r = Parse(code); r.lineNodes = lines; if (!r.ok && r.line > 0 && r.line <= (int)lines.size()) r.node = lines[r.line - 1];
    return r;
}
void Shaders::SetText(const std::string& name, const std::string& hlsl, const std::vector<int>& lines) {
    if (s_root != Assets::Root()) { Cache().clear(); s_root = Assets::Root(); }
    auto& e = Cache()[name]; int version = ++s_version; e.info = Parse(hlsl); e.info.lineNodes = lines; e.info.version = version; e.exists = e.live = true;
}
void Shaders::Reload(const std::string& name) { auto it = Cache().find(name); if (it != Cache().end()) Cache().erase(it); }
std::vector<std::string> Shaders::List() { auto r = Assets::List("shaders", { ".hlsl", ".graph4d" }, false); r.erase(std::unique(r.begin(), r.end()), r.end()); return r; }

ShaderInfo Shaders::Parse(const std::string& text) {
    ShaderInfo r; r.code = WithoutComments(text); r.code.erase(std::remove(r.code.begin(), r.code.end(), '\r'), r.code.end());
    static const std::regex property(R"--(^\s*property\s+(\w+)\s+([A-Za-z_]\w*)\s*(?:=\s*(\([^)]*\)|"[^"]*"|[-+.\w]+)\s*)?(?:range\s*\(\s*([-+.\w]+)\s*,\s*([-+.\w]+)\s*\)\s*)?;\s*$)--");
    auto fail = [&](int line, const std::string& e) { r.ok = false; r.line = line; r.error = e; return r; };
    int line = 0, textures = 0;
    for (size_t b = 0; b < r.code.size();) {
        size_t e = std::min(r.code.find('\n', b), r.code.size()); std::string l = r.code.substr(b, e - b); line++; std::smatch m;
        size_t first = l.find_first_not_of(" \t");
        if (first != std::string::npos && l.compare(first, 9, "property ") == 0) {
            if (!std::regex_match(l, m, property)) return fail(line, "a property looks like this: property float speed = 2 range(0, 10);");
            ScriptProperty p; p.name = m[2]; std::string type = m[1], v = m[3]; float x[4] = { 0, 0, 0, 0 }; int n = 0;
            for (auto& o : r.properties) if (o.name == p.name) return fail(line, "the property '" + p.name + "' is declared twice");
            for (size_t i = 0; i < v.size() && n < 4;) { if (isdigit((unsigned char)v[i]) || strchr("+-.", v[i])) { char* end; x[n] = strtof(v.c_str() + i, &end); if (end == v.c_str() + i) { i++; continue; } n++; i = end - v.c_str(); } else i++; }
            if (type == "float") { p.type = ScriptProperty::Number; p.number = x[0]; }
            else if (type == "bool") { p.type = ScriptProperty::Bool; p.flag = v == "true" || x[0] != 0; }
            else if (type == "color") { p.type = ScriptProperty::Color; p.vec = n ? Vec4(x[0], x[1], x[2], n > 3 ? x[3] : 1) : Vec4(1, 1, 1, 1); }
            else if (type == "vector") { p.type = ScriptProperty::Vector; p.vec = { x[0], x[1], x[2], x[3] }; }
            else if (type == "texture") { p.type = ScriptProperty::Texture; if (v.size() > 2 && v[0] == '"') p.text = v.substr(1, v.size() - 2); if (++textures > kMaxTextures) return fail(line, "a shader can have up to 4 textures"); }
            else return fail(line, "unknown property type '" + type + "'; use float, bool, color, vector or texture");
            if (m[4].matched) { p.min = strtof(m[4].str().c_str(), nullptr); p.max = strtof(m[5].str().c_str(), nullptr); }
            if ((int)r.properties.size() >= kMaxProperties) return fail(line, "a shader can have up to 32 properties");
            r.properties.push_back(p); std::fill(r.code.begin() + b, r.code.begin() + e, ' ');
        }
        b = e + 1;
    }
    static const std::regex full(R"(\bfullscreen\s*\()"), surf(R"(\bsurface\s*\()");
    r.fullscreen = std::regex_search(r.code, full);
    if (!r.fullscreen && !std::regex_search(r.code, surf)) return fail(1, "a shader needs a function 'void surface(inout SurfaceInfo s)' or 'float3 fullscreen(ScreenInfo s)'");
    r.ok = true; return r;
}
const ShaderInfo* Shaders::Find(const std::string& name) {
    if (!Assets::SafeName(name)) return nullptr;
    if (s_root != Assets::Root()) { Cache().clear(); s_root = Assets::Root(); }
    auto it = Cache().find(name); if (it == Cache().end()) { it = Cache().emplace(name, Entry()).first; Load(name, it->second); }
    return it->second.exists ? &it->second.info : nullptr;
}
void Shaders::Fail(const std::string& name, const std::string& error, int line, int node) {
    auto it = Cache().find(name); if (it == Cache().end()) return;
    it->second.info.node = node;
    it->second.info.ok = false; it->second.info.error = error; it->second.info.line = line; LOG_ERROR("%s:%d: %s", FileName(name).c_str(), line, error.c_str());
}
void Shaders::Forget() { Cache().clear(); }
bool Shaders::Refresh() {
    bool any = false; for (auto& e : Cache()) if (!e.second.live && TimeOf(e.first) != e.second.time) { Load(e.first, e.second); any = true; }
    return any;
}
void Shaders::Sync(std::vector<ScriptProperty>& p, const std::string& name) {
    if (name.empty()) { p.clear(); return; }
    auto* s = Find(name); if (!s || (!s->ok && s->properties.empty())) return;      // keep the values while the file is broken
    auto next = s->properties; auto kind = [](int t) { return t == ScriptProperty::Color ? ScriptProperty::Vector : t == ScriptProperty::Texture ? ScriptProperty::String : t; };
    for (auto& n : next) for (auto& o : p) if (o.name == n.name && kind(o.type) == kind(n.type)) { n.number = n.min < n.max ? std::clamp(o.number, n.min, n.max) : o.number; n.flag = o.flag; n.text = o.text; n.vec = o.vec; }
    p = std::move(next);
}
