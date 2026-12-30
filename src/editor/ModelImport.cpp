#include "ModelImport.h"
#include "FbxFile.h"
#include "../engine/Assets.h"
#include "../engine/Hull.h"
#include "../engine/Humanoid.h"
#include "../engine/Log.h"
#include "../engine/Scene.h"
#include "../engine/Components.h"
#include <atomic>
#include <cstring>
#include <thread>
#include <filesystem>
#include <functional>
#include <queue>
#include <sstream>
#include <unordered_map>

namespace {
namespace fs = std::filesystem;
fs::path P(const std::string& s) { return fs::u8path(s); }
struct Raw {                                   // as it comes from the file, one corner after the other
    std::vector<Vec4> points, uvs; std::vector<int> looks; std::vector<Model::Look> materials; std::vector<std::pair<std::string, std::string>> pictures; std::vector<int> picture; std::string notes;     // pictures: name and content; picture: per material, or -1
    struct Bind { int bone; double m[4][4]; };
    std::vector<Skeleton::Weight> weights; Skeleton skeleton; std::vector<Bind> binds;      // weights: per corner; binds: the exact matrices of its joints
    bool movementsOnly = false;                // wanted are the animations, with or without a body
    int Material(const std::string& n) { Model::Look l; l.name = n; materials.push_back(l); picture.push_back(-1); return (int)materials.size() - 1; }
};
std::string Lower(std::string s) { for (char& c : s) c = (char)tolower((unsigned char)c); return s; }
std::string Extension(const std::string& p) { return Lower(P(p).extension().u8string()); }
std::string Clean(std::string s) { for (char& c : s) if ((unsigned char)c < 32 || strchr("<>:\"/\\|?*#%", c)) c = '_'; while (!s.empty() && (s.back() == '.' || s.back() == ' ')) s.pop_back(); return s.empty() ? "model" : s.substr(0, 60); }
// Files named inside a model must lie next to it.
bool Beside(const std::string& model, const std::string& name, std::string& data) { if (!Assets::SafeName(name)) return false; return ReadTextFile((P(model).parent_path() / P(name)).u8string(), data); }
std::string Percent(const std::string& s) { std::string r; for (size_t i = 0; i < s.size(); i++) if (s[i] == '%' && i + 2 < s.size() && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) { r += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; } else r += s[i]; return r; }
std::string Unbase64(const std::string& s) {
    std::string r; unsigned bits = 0; int n = 0; for (char c : s) { int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1; if (v < 0) continue; bits = bits << 6 | (unsigned)v; if ((n += 6) >= 8) { n -= 8; r += (char)(bits >> n & 255); } } return r;
}

// ---------------------------------------------------------------- file formats; all are right-handed, so z turns around
bool ReadObj(const std::string& path, const std::string& text, Raw& r, std::string& error) {
    std::vector<Vec4> v, vt; std::map<std::string, int> names; int look = -1; std::istringstream in(text); std::string line;
    auto library = [&](const std::string& file) {
        std::string t; if (!Beside(path, file, t)) { r.notes += "The material file " + file + " was not found. "; return; } std::istringstream m(t); std::string l; int now = -1;
        while (std::getline(m, l)) {
            std::istringstream s(l); std::string k; s >> k; k = Lower(k); if (k == "newmtl") { std::string n; std::getline(s >> std::ws, n); while (!n.empty() && isspace((unsigned char)n.back())) n.pop_back(); now = names.count(n) ? names[n] : names[n] = r.Material(n); continue; } if (now < 0) continue; auto& o = r.materials[now];
            if (k == "kd" || k == "ke") { float a = 0, b = 0, c = 0; s >> a >> b >> c; auto screen = [](float x) { return std::pow(std::clamp(x, 0.0f, 1.0f), 1 / 2.2f); }; (k == "kd" ? o.color : o.emissive) = { screen(a), screen(b), screen(c), k == "kd" ? o.color.w : 1 }; }
            else if (k == "d") { float d = 1; s >> d; o.color.w = d; if (d < 0.99f) o.blend = Surface::Transparent; } else if (k == "ns") { float n = 0; s >> n; o.roughness = std::clamp(1 - std::sqrt(std::max(n, 0.0f) / 1000), 0.05f, 1.0f); }
            else if (k == "map_kd") { std::string n, last; std::getline(s >> std::ws, n); while (!n.empty() && isspace((unsigned char)n.back())) n.pop_back(); if (!n.empty() && n[0] == '-') { size_t e = n.rfind(' '); n = e == std::string::npos ? "" : n.substr(e + 1); } std::replace(n.begin(), n.end(), '\\', '/'); std::string data; if (!Beside(path, n, data) && !Beside(path, P(n).filename().u8string(), data)) { r.notes += "The picture " + n + " was not found. "; continue; } r.picture[now] = (int)r.pictures.size(); r.pictures.push_back({ P(n).filename().u8string(), data }); o.color = { 1, 1, 1, o.color.w }; }
        }
    };
    while (std::getline(in, line)) {
        while (!line.empty() && line.back() == '\r') line.pop_back(); std::istringstream s(line); std::string k; s >> k;
        if (k == "v") { Vec4 p; s >> p.x >> p.y >> p.z; p.z = -p.z; v.push_back(p); } else if (k == "vt") { Vec4 t; s >> t.x >> t.y; t.y = 1 - t.y; vt.push_back(t); }
        else if (k == "mtllib") { std::string n; std::getline(s >> std::ws, n); library(n); } else if (k == "usemtl") { std::string n; std::getline(s >> std::ws, n); while (!n.empty() && isspace((unsigned char)n.back())) n.pop_back(); look = names.count(n) ? names[n] : names[n] = r.Material(n); }
        else if (k == "f") {
            std::vector<std::pair<int, int>> c; std::string w; while (s >> w) { int a = atoi(w.c_str()), b = 0; size_t q = w.find('/'); if (q != std::string::npos && q + 1 < w.size() && w[q + 1] != '/') b = atoi(w.c_str() + q + 1); if (a < 0) a += (int)v.size() + 1; if (b < 0) b += (int)vt.size() + 1; if (a < 1 || a > (int)v.size()) { error = "a face uses a point that does not exist"; return false; } c.push_back({ a - 1, b >= 1 && b <= (int)vt.size() ? b - 1 : -1 }); }
            if (look < 0) look = r.Material("Default"); for (size_t i = 1; i + 1 < c.size(); i++) { for (size_t q : { size_t(0), i + 1, i }) { r.points.push_back(v[c[q].first]); r.uvs.push_back(c[q].second < 0 ? Vec4() : vt[c[q].second]); } r.looks.push_back(look); }
        }
    }
    return true;
}
bool ReadStl(const std::string& d, Raw& r, std::string& error) {
    uint32_t n = 0; if (d.size() >= 84) memcpy(&n, d.data() + 80, 4); r.Material("Default"); auto put = [&](const Vec4* p) { for (int q : { 0, 2, 1 }) { r.points.push_back({ p[q].x, p[q].z, p[q].y, 0 }); r.uvs.push_back({}); } r.looks.push_back(0); };      // z is up in such files
    if (d.size() >= 84 && d.size() >= 84 + size_t(n) * 50 && n > 0 && (d.compare(0, 5, "solid") || d.size() == 84 + size_t(n) * 50)) { for (uint32_t i = 0; i < n; i++) { float f[9]; memcpy(f, d.data() + 84 + size_t(i) * 50 + 12, 36); Vec4 p[3] = { { f[0], f[1], f[2], 0 }, { f[3], f[4], f[5], 0 }, { f[6], f[7], f[8], 0 } }; put(p); } return true; }
    std::istringstream in(d); std::string w; Vec4 p[3]; int k = 0; while (in >> w) if (w == "vertex") { in >> p[k].x >> p[k].y >> p[k].z; if (++k == 3) { put(p); k = 0; } } if (r.points.empty()) error = "it contains no triangles"; return !r.points.empty();
}
struct M4 { double m[4][4] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } }; };
M4 operator*(const M4& a, const M4& b) { M4 r; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { r.m[i][j] = 0; for (int k = 0; k < 4; k++) r.m[i][j] += a.m[i][k] * b.m[k][j]; } return r; }
M4 Inverse(const M4& a) {                      // of a matrix without perspective
    M4 r; auto& m = a.m; double c[3][3]; for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) c[j][i] = m[(i + 1) % 3][(j + 1) % 3] * m[(i + 2) % 3][(j + 2) % 3] - m[(i + 1) % 3][(j + 2) % 3] * m[(i + 2) % 3][(j + 1) % 3];
    const double d = m[0][0] * c[0][0] + m[0][1] * c[1][0] + m[0][2] * c[2][0]; if (!(std::fabs(d) > 1e-30)) return r;
    for (int i = 0; i < 3; i++) { r.m[i][3] = 0; for (int j = 0; j < 3; j++) { r.m[i][j] = c[i][j] / d; r.m[i][3] -= r.m[i][j] * m[j][3]; } } return r;
}
// The place, turn and size that a matrix stands for.
Skeleton::Place Take(const M4& a) {
    Skeleton::Place p; double s[3], r[3][3]; for (int k = 0; k < 3; k++) { s[k] = std::sqrt(a.m[0][k] * a.m[0][k] + a.m[1][k] * a.m[1][k] + a.m[2][k] * a.m[2][k]); p.move[k] = (float)a.m[k][3]; }
    if (a.m[0][0] * (a.m[1][1] * a.m[2][2] - a.m[1][2] * a.m[2][1]) - a.m[0][1] * (a.m[1][0] * a.m[2][2] - a.m[1][2] * a.m[2][0]) + a.m[0][2] * (a.m[1][0] * a.m[2][1] - a.m[1][1] * a.m[2][0]) < 0) s[0] = -s[0];
    for (int i = 0; i < 3; i++) for (int k = 0; k < 3; k++) r[i][k] = std::fabs(s[k]) > 1e-12 ? a.m[i][k] / s[k] : i == k; for (int k = 0; k < 3; k++) p.size[k] = (float)s[k];
    double q[4] = { 1 + r[0][0] - r[1][1] - r[2][2], 1 - r[0][0] + r[1][1] - r[2][2], 1 - r[0][0] - r[1][1] + r[2][2], 1 + r[0][0] + r[1][1] + r[2][2] }; int b = 0; for (int i = 1; i < 4; i++) if (q[i] > q[b]) b = i; const double w = 2 * std::sqrt(std::max(q[b], 0.0)) / 2, f = 1 / std::max(2 * w, 1e-12); Vec4 o;
    if (b == 3) o = { float((r[2][1] - r[1][2]) * f), float((r[0][2] - r[2][0]) * f), float((r[1][0] - r[0][1]) * f), float(w / 2) }; else { const int i = b, j = (b + 1) % 3, k = (b + 2) % 3; o[i] = float(w / 2); o[j] = float((r[j][i] + r[i][j]) * f); o[k] = float((r[k][i] + r[i][k]) * f); o.w = float((r[k][j] - r[j][k]) * f); }
    p.turn = Normalize(o); return p;
}
bool ReadGltf(const std::string& path, const std::string& data, Raw& r, std::string& error) {
    auto fail = [&](const std::string& why) { error = why; return false; }; std::string text = data, inside; Json j;
    if (data.size() >= 20 && !data.compare(0, 4, "glTF")) {
        text.clear(); for (size_t at = 12; at + 8 <= data.size();) { uint32_t n, kind; memcpy(&n, &data[at], 4); memcpy(&kind, &data[at + 4], 4); if (n > data.size() - at - 8) return fail("the file is cut off"); if (kind == 0x4E4F534A && text.empty()) text = data.substr(at + 8, n); else if (kind == 0x004E4942 && inside.empty()) inside = data.substr(at + 8, n); at += 8 + size_t(n); }
    }
    std::string e; if (!Json::Parse(text, j, e)) return fail("the description in the file is damaged: " + e);
    static const Json none; auto get = [&](const Json& o, const char* n) -> const Json& { auto* f = o.Find(n); return f ? *f : none; }; auto num = [&](const Json& o, const char* n, double d) { auto& f = get(o, n); return f.type == Json::Number ? f.num : d; }; auto item = [&](const char* list, double i) -> const Json& { auto& l = get(j, list); return i >= 0 && i < (double)l.arr.size() ? l.arr[(size_t)i] : none; };
    for (auto& x : get(j, "extensionsRequired").arr) { const std::string n = x.StringOr(""); if (n == "KHR_draco_mesh_compression" || n == "EXT_meshopt_compression" || n == "KHR_meshopt_compression") return fail("its triangles are compressed (" + n + "). Export it again without compression."); }
    std::vector<std::string> buffers; auto load = [&](const std::string& uri, std::string& out) { if (!uri.compare(0, 5, "data:")) { size_t c = uri.find(','); out = c == std::string::npos ? "" : Unbase64(uri.substr(c + 1)); return true; } return Beside(path, Percent(uri), out); };
    for (auto& b : get(j, "buffers").arr) { std::string d; const std::string uri = get(b, "uri").StringOr(""); if (uri.empty()) d = inside; else if (!load(uri, d)) return fail("the file " + uri + ", which belongs to it, was not found next to it"); buffers.push_back(std::move(d)); }
    // Numbers of an accessor, as doubles. Everything is checked against the size of the buffer.
    auto read = [&](double index, int want, std::vector<double>& out) {
        auto& a = item("accessors", index); if (a.type != Json::Object) return false; const std::string type = get(a, "type").StringOr(""); const int parts = type == "SCALAR" ? 1 : type == "VEC2" ? 2 : type == "VEC3" ? 3 : type == "VEC4" ? 4 : type == "MAT4" ? 16 : 0, kind = (int)num(a, "componentType", 0), bytes = kind == 5120 || kind == 5121 ? 1 : kind == 5122 || kind == 5123 ? 2 : kind == 5125 || kind == 5126 ? 4 : 0; const double dn = num(a, "count", 0); if (!parts || !bytes || parts < want || !(dn >= 0 && dn < 5e7)) return false; const size_t n = (size_t)dn; out.assign(n * want, 0); if (!a.Find("bufferView")) return true;
        auto& v = item("bufferViews", num(a, "bufferView", -1)); const double b = num(v, "buffer", -1); if (v.type != Json::Object || b < 0 || b >= (double)buffers.size()) return false; auto& d = buffers[(size_t)b]; const double start = num(v, "byteOffset", 0) + num(a, "byteOffset", 0), step = num(v, "byteStride", 0) > 0 ? num(v, "byteStride", 0) : parts * bytes; if (start < 0 || (n && start + step * double(n - 1) + parts * bytes > (double)d.size())) return false;
        const auto& unit = get(a, "normalized"); for (size_t i = 0; i < n; i++) for (int k = 0; k < want; k++) { const char* p = d.data() + (size_t)start + i * (size_t)step + k * bytes; double x = 0; if (kind == 5126) { float f; memcpy(&f, p, 4); x = f; } else if (kind == 5125) { uint32_t u; memcpy(&u, p, 4); x = u; } else if (kind == 5123) { uint16_t u; memcpy(&u, p, 2); x = unit.BoolOr(false) ? u / 65535.0 : u; } else if (kind == 5122) { int16_t u; memcpy(&u, p, 2); x = unit.BoolOr(false) ? std::max(u / 32767.0, -1.0) : u; } else if (kind == 5121) x = unit.BoolOr(false) ? (uint8_t)*p / 255.0 : (uint8_t)*p; else x = unit.BoolOr(false) ? std::max((int8_t)*p / 127.0, -1.0) : (int8_t)*p; out[i * want + k] = std::isfinite(x) ? x : 0; }
        return true;
    };
    std::map<int, int> images; auto screen = [](double x) { return (float)std::pow(std::clamp(x, 0.0, 1.0), 1 / 2.2); };
    for (auto& m : get(j, "materials").arr) {
        const int id = r.Material(get(m, "name").StringOr("Material")); auto& o = r.materials[id]; auto& p = get(m, "pbrMetallicRoughness"); auto& c = get(p, "baseColorFactor"); for (size_t i = 0; i < 4 && i < c.arr.size(); i++) o.color[(int)i] = i < 3 ? screen(c.arr[i].num) : (float)c.arr[i].num; o.roughness = std::clamp((float)num(p, "roughnessFactor", 1), 0.05f, 1.0f);
        auto& g = get(m, "emissiveFactor"); if (!get(m, "emissiveTexture").Find("index")) for (size_t i = 0; i < 3 && i < g.arr.size(); i++) o.emissive[(int)i] = screen(g.arr[i].num); const std::string mode = get(m, "alphaMode").StringOr("OPAQUE"); o.blend = mode == "MASK" ? Surface::Cutout : mode == "BLEND" ? Surface::Transparent : Surface::Opaque; if (o.blend == Surface::Opaque) o.color.w = 1;
        auto& t = get(p, "baseColorTexture"); if (!t.Find("index")) continue; const int image = (int)num(item("textures", num(t, "index", -1)), "source", -1); if (images.count(image)) { r.picture[id] = images[image]; continue; }
        auto& im = item("images", image); std::string d, n = get(im, "name").StringOr("image"), uri = get(im, "uri").StringOr(""), mime = get(im, "mimeType").StringOr(""); bool ok = false;
        if (!uri.empty()) { ok = load(uri, d); if (uri.compare(0, 5, "data:")) n = P(Percent(uri)).filename().u8string(); } else { auto& v = item("bufferViews", num(im, "bufferView", -1)); const double b = num(v, "buffer", -1), s = num(v, "byteOffset", 0), l = num(v, "byteLength", 0); if (b >= 0 && b < (double)buffers.size() && s >= 0 && l > 0 && s + l <= (double)buffers[(size_t)b].size()) { d = buffers[(size_t)b].substr((size_t)s, (size_t)l); ok = true; } }
        const char* ext = d.size() > 8 && !d.compare(1, 3, "PNG") ? ".png" : d.size() > 3 && (uint8_t)d[0] == 0xFF && (uint8_t)d[1] == 0xD8 ? ".jpg" : nullptr; if (!ok || !ext) { r.notes += "The picture " + n + " could not be used (only PNG and JPEG). "; continue; } if (Extension(n) != ext) n += ext; images[image] = r.picture[id] = (int)r.pictures.size(); r.pictures.push_back({ n, d });
    }
    int fallback = -1; size_t depth = 0; std::string bad;
    // Bones: what the animations move, and everything above and below it. The model itself is kept in the pose that its skin was made for.
    const size_t nodes = get(j, "nodes").arr.size(); std::vector<int> parent(nodes, -1), boneOf(nodes, -1); std::vector<char> moving(nodes); std::vector<M4> world(nodes); size_t channels = 0; bool shapes = false;
    auto own = [&](const Json& n) {
        M4 r; auto& mat = get(n, "matrix"); if (mat.arr.size() == 16) { for (int i = 0; i < 16; i++) r.m[i % 4][i / 4] = mat.arr[i].num; return r; }
        double t[3] = {}, q[4] = { 0, 0, 0, 1 }, s[3] = { 1, 1, 1 }; auto take = [&](const char* k, double* to, size_t c) { auto& a = get(n, k); if (a.arr.size() == c) for (size_t i = 0; i < c; i++) to[i] = a.arr[i].num; }; take("translation", t, 3); take("rotation", q, 4); take("scale", s, 3); const double x = q[0], y = q[1], z = q[2], w = q[3];
        const double rot[3][3] = { { 1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w) }, { 2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w) }, { 2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y) } }; for (int i = 0; i < 3; i++) { for (int k = 0; k < 3; k++) r.m[i][k] = rot[i][k] * s[k]; r.m[i][3] = t[i]; } return r;
    };
    for (size_t i = 0; i < nodes; i++) for (auto& c : get(get(j, "nodes").arr[i], "children").arr) if (c.num >= 0 && c.num < (double)nodes && parent[(size_t)c.num] < 0 && (size_t)c.num != i) parent[(size_t)c.num] = (int)i;
    for (size_t i = 0; i < nodes; i++) { size_t steps = 0; for (int n = (int)i; n >= 0; n = parent[n]) if (++steps > nodes) return fail("its parts contain each other"); }
    for (auto& a : get(j, "animations").arr) for (auto& c : get(a, "channels").arr) { auto& t = get(c, "target"); const double n = num(t, "node", -1); const std::string what = get(t, "path").StringOr(""); if (what == "weights") shapes = true; else if (n >= 0 && n < (double)nodes) { moving[(size_t)n] = 1; channels++; } }
    for (size_t i = 0; i < nodes; i++) { M4 m; bool any = false; for (int n = (int)i; n >= 0; n = parent[n]) { m = own(get(j, "nodes").arr[n]) * m; any |= moving[n] == 1; } world[i] = m; if (any && !moving[i]) moving[i] = 2; }
    // The bones of a skin are kept even if nothing moves them yet: humanoids can use the movements of others.
    bool keep = channels > 0; for (auto& k : get(j, "skins").arr) for (auto& x : get(k, "joints").arr) if (x.type == Json::Number && x.num >= 0 && x.num < (double)nodes) { keep = true; if (!moving[(size_t)x.num]) moving[(size_t)x.num] = 1; }
    std::function<int(int)> bone = [&](int n) { if (n < 0) return -1; if (boneOf[n] >= 0) return boneOf[n]; const int p = bone(parent[n]); Skeleton::Bone b; b.name = get(get(j, "nodes").arr[n], "name").StringOr(""); b.parent = p; b.rest = Take(own(get(j, "nodes").arr[n])); r.skeleton.bones.push_back(b); return boneOf[n] = (int)r.skeleton.bones.size() - 1; };
    auto joint = [&](int node, const M4& bind) { Raw::Bind b; b.bone = bone(node); memcpy(b.m, bind.m, sizeof b.m); r.binds.push_back(b); return (int)r.binds.size() - 1; };
    std::function<void(int, M4)> visit = [&](int index, M4 at) {
        auto& n = item("nodes", index); if (n.type != Json::Object || ++depth > 100000) return; at = at * own(n); const M4 below = at; auto& mesh = item("meshes", num(n, "mesh", -1));
        // A skin places its points by itself. Every joint would bring them to about the same place, so the first one stands for all.
        std::vector<int> joints; int rigid = -1; if (auto& skin = item("skins", num(n, "skin", -1)); skin.type == Json::Object && !get(mesh, "primitives").arr.empty()) {
            auto& list = get(skin, "joints").arr; std::vector<M4> inverse(list.size()); if (auto* f = skin.Find("inverseBindMatrices")) if (std::vector<double> v; read(f->type == Json::Number ? f->num : -1, 16, v) && v.size() >= list.size() * 16) for (size_t i = 0; i < list.size(); i++) for (int k = 0; k < 16; k++) inverse[i].m[k % 4][k / 4] = v[i * 16 + k];
            for (auto& x : list) if (!(x.type == Json::Number && x.num >= 0 && x.num < (double)nodes)) { bad = "its skin uses a bone that does not exist"; return; }
            if (!list.empty()) { at = world[(size_t)list[0].num] * inverse[0]; if (keep) { const M4 back = Inverse(at); for (size_t i = 0; i < list.size(); i++) joints.push_back(joint((int)list[i].num, inverse[i] * back)); } }
        } else if (moving[index] && !get(mesh, "primitives").arr.empty()) rigid = joint(index, Inverse(at));
        for (auto& p : get(mesh, "primitives").arr) {
            const int mode = (int)num(p, "mode", 4); if (mode < 4) continue; auto& a = get(p, "attributes"); std::vector<double> pos, uv, idx; if (!read(num(a, "POSITION", -1), 3, pos)) { bad = "the positions of a part are damaged"; continue; } auto& m = get(p, "material"); const int set = (int)num(get(get(item("materials", m.type == Json::Number ? m.num : -1), "pbrMetallicRoughness"), "baseColorTexture"), "texCoord", 0);
            const bool mapped = a.Find(("TEXCOORD_" + std::to_string(set)).c_str()) && read(num(a, ("TEXCOORD_" + std::to_string(set)).c_str(), -1), 2, uv) && uv.size() / 2 == pos.size() / 3; if (p.Find("indices")) { if (!read(num(p, "indices", -1), 1, idx)) { bad = "the triangles of a part are damaged"; continue; } } else for (size_t i = 0; i < pos.size() / 3; i++) idx.push_back((double)i);
            int look = m.type == Json::Number && m.num >= 0 && m.num < (double)get(j, "materials").arr.size() ? (int)m.num : -1; if (look < 0) look = fallback >= 0 ? fallback : fallback = r.Material("Default");
            const double turn = at.m[0][0] * (at.m[1][1] * at.m[2][2] - at.m[1][2] * at.m[2][1]) - at.m[0][1] * (at.m[1][0] * at.m[2][2] - at.m[1][2] * at.m[2][0]) + at.m[0][2] * (at.m[1][0] * at.m[2][1] - at.m[1][1] * at.m[2][0]);
            std::vector<double> bones, parts; const bool skinned = !joints.empty() && a.Find("JOINTS_0") && a.Find("WEIGHTS_0") && read(num(a, "JOINTS_0", -1), 4, bones) && read(num(a, "WEIGHTS_0", -1), 4, parts) && bones.size() / 4 == pos.size() / 3 && parts.size() == bones.size(); if (p.Find("targets")) shapes = true;
            auto weight = [&](size_t q) { Skeleton::Weight w; if (!skinned) { if (rigid >= 0) { w.joint[0] = rigid; w.part[0] = 1; } return w; } float sum = 0; for (int k = 0; k < 4; k++) { const double b = bones[q * 4 + k], x = parts[q * 4 + k]; if (x > 1e-4 && b >= 0 && b < (double)joints.size()) { w.joint[k] = joints[(size_t)b]; w.part[k] = (float)x; sum += (float)x; } } if (sum > 0) for (float& x : w.part) x /= sum; return Skeleton::Merge(w, w, 0); };
            for (size_t i = 0; i + 2 < idx.size(); i += mode == 4 ? 3 : 1) {
                size_t c[3] = { (size_t)(mode == 6 ? idx[0] : idx[i]), (size_t)idx[i + 1], (size_t)idx[i + 2] }; if (mode == 5 && i & 1) std::swap(c[1], c[2]); if (turn < 0) std::swap(c[1], c[2]); if (std::max({ c[0], c[1], c[2] }) >= pos.size() / 3) { bad = "a triangle uses a point that does not exist"; break; }
                for (size_t q : { c[0], c[2], c[1] }) { Vec4 v; for (int k = 0; k < 3; k++) v[k] = (float)(at.m[k][0] * pos[q * 3] + at.m[k][1] * pos[q * 3 + 1] + at.m[k][2] * pos[q * 3 + 2] + at.m[k][3]); v.z = -v.z; r.points.push_back(v); r.uvs.push_back(mapped ? Vec4((float)uv[q * 2], (float)uv[q * 2 + 1], 0, 0) : Vec4()); if (keep) r.weights.push_back(weight(q)); } r.looks.push_back(look);
            }
        }
        for (auto& c : get(n, "children").arr) visit((int)c.num, below);
    };
    auto& scene = item("scenes", num(j, "scene", 0)); if (auto* list = scene.Find("nodes")) for (auto& n : list->arr) visit((int)n.num, {}); else for (size_t i = 0; i < get(j, "nodes").arr.size(); i++) visit((int)i, {});
    if (r.movementsOnly) for (size_t i = 0; i < nodes; i++) if (moving[i]) bone((int)i);
    if (!bad.empty()) return fail(bad);     std::string names; int unnamed = 0; if (!r.skeleton.bones.empty()) for (auto& a : get(j, "animations").arr) {
        Skeleton::Clip c; c.name = get(a, "name").StringOr(""); if (const size_t bar = c.name.rfind('|'); bar != std::string::npos) c.name = c.name.substr(bar + 1); if (c.name.empty()) c.name = "Animation " + std::to_string(++unnamed); const std::string wanted = c.name; for (int i = 2; r.skeleton.Find(c.name); i++) c.name = wanted + " " + std::to_string(i);
        double begin = 1e30, end = 0; for (auto& ch : get(a, "channels").arr) {
            auto& target = get(ch, "target"); const double node = num(target, "node", -1); const std::string what = get(target, "path").StringOr(""); if (node < 0 || node >= (double)nodes || boneOf[(size_t)node] < 0 || what == "weights") continue;
            auto& list = get(a, "samplers").arr; const double si = num(ch, "sampler", -1); if (si < 0 || si >= (double)list.size()) return fail("an animation is damaged"); auto& smp = list[(size_t)si]; Skeleton::Track t; t.bone = boneOf[(size_t)node]; t.kind = what == "rotation" ? Skeleton::Turn : what == "scale" ? Skeleton::Size : Skeleton::Move; const std::string way = get(smp, "interpolation").StringOr("LINEAR"); t.step = way == "STEP"; const bool cubic = way == "CUBICSPLINE";
            std::vector<double> times, v; const int n = t.kind == Skeleton::Turn ? 4 : 3; if (!read(num(smp, "input", -1), 1, times) || !read(num(smp, "output", -1), n, v) || times.empty() || v.size() < times.size() * n * (cubic ? 3 : 1) || !std::is_sorted(times.begin(), times.end())) return fail("the animation " + c.name + " is damaged");
            auto value = [&](size_t i) { Vec4 x; for (int k = 0; k < n; k++) x[k] = (float)v[i * n + k]; return x; }; auto add = [&](double at, Vec4 x) { if (t.kind == Skeleton::Turn) x = Dot(x, x) > 1e-12f ? Normalize(x) : Vec4(0, 0, 0, 1); t.times.push_back((float)at); t.values.push_back(x); };
            if (!cubic) for (size_t i = 0; i < times.size(); i++) add(times[i], value(i)); else for (size_t i = 0; i < times.size(); i++) {       // curves become many short straight steps
                add(times[i], value(i * 3 + 1)); if (i + 1 == times.size()) break; const double d = times[i + 1] - times[i]; const int steps = std::clamp((int)std::ceil(d * 30), 1, 3000);
                for (int k = 1; k < steps; k++) { const float f = float(k) / steps, f2 = f * f, f3 = f2 * f; add(times[i] + d * f, value(i * 3 + 1) * (2 * f3 - 3 * f2 + 1) + value(i * 3 + 2) * float(d * (f3 - 2 * f2 + f)) + value(i * 3 + 4) * (3 * f2 - 2 * f3) + value(i * 3 + 3) * float(d * (f3 - f2))); }
            }
            begin = std::min(begin, times[0]); end = std::max(end, times.back()); c.tracks.push_back(std::move(t));
        }
        if (c.tracks.empty()) continue; for (auto& t : c.tracks) { for (float& x : t.times) x -= (float)begin; float reach = 0; for (auto& x : t.values) reach = std::max(reach, Length(x)); Skeleton::Thin(t, t.kind == Skeleton::Turn ? 2e-4f : std::max(reach, 1e-6f) * 2e-4f); } c.length = float(end - begin); names += (names.empty() ? "" : ", ") + c.name; r.skeleton.clips.push_back(std::move(c));
    }
    if (!names.empty()) r.notes += "Animations: " + names + ". "; if (shapes) r.notes += "Its shape keys (morph targets) are not taken over. "; return true;
}

// ---------------------------------------------------------------- FBX: objects with numbers, and a list of what belongs to what
// Cuts a face with any number of corners into triangles; also when it has dents.
void Cut(const std::vector<Vec4>& p, std::vector<std::array<int, 3>>& out) {
    const int n = (int)p.size(); std::vector<int> left(n); for (int i = 0; i < n; i++) left[i] = i; auto cross = [](const Vec4& a, const Vec4& b) { return Vec4(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0); };
    if (n > 3 && n < 200) {
        Vec4 up; for (int i = 1; i + 1 < n; i++) up += cross(p[i] - p[0], p[i + 1] - p[0]); auto side = [&](int a, int b, int c) { return Dot(cross(p[b] - p[a], p[c] - p[a]), up); };
        while (left.size() > 3) {
            const int m = (int)left.size(); int best = -1; float most = 0; for (int i = 0; i < m; i++) {
                const int a = left[(i + m - 1) % m], b = left[i], c = left[(i + 1) % m]; const float s = side(a, b, c); if (s <= 0) continue; bool free = true; for (int q : left) if (q != a && q != b && q != c && side(a, b, q) >= 0 && side(b, c, q) >= 0 && side(c, a, q) >= 0) { free = false; break; }
                const Vec4 x = p[a] - p[c]; const float good = s / std::max(Dot(x, x), 1e-30f); if (free && good > most) { most = good; best = i; }
            }
            if (best < 0) break; out.push_back({ left[(best + m - 1) % m], left[best], left[(best + 1) % m] }); left.erase(left.begin() + best);
        }
    }
    for (int i = 1; i + 1 < (int)left.size(); i++) out.push_back({ left[0], left[i], left[i + 1] });
}
bool ReadFbx(const std::string& path, const std::string& data, Raw& r, std::string& error) {
    FbxNode file; int version = 0; if (!ReadFbxFile(data, file, version, error)) return false; static const FbxNode nothing; auto part = [&](const char* n) -> const FbxNode& { auto* f = file.Find(n); return f ? *f : nothing; }; const FbxNode& objects = part("Objects");
    struct Link { const FbxNode* node; std::string what; }; std::map<int64_t, const FbxNode*> byId; std::map<const FbxNode*, std::vector<Link>> below, above; std::map<std::string, const FbxNode*> standard;
    for (auto& o : objects.kids) byId[o.Whole(0)] = &o; for (auto& t : part("Definitions").kids) if (t.name == "ObjectType") if (auto* p = t.Find("PropertyTemplate")) standard[t.Text(0)] = p;
    for (auto& c : part("Connections").kids) { auto a = byId.find(c.Whole(1)), b = byId.find(c.Whole(2)); if (a == byId.end() || b == byId.end() || a == b || c.values.size() < 3) continue; below[b->second].push_back({ a->second, c.Text(3) }); above[a->second].push_back({ b->second, c.Text(3) }); }
    auto property = [&](const FbxNode& o, const std::string& n, bool own = false) -> const FbxNode* { auto in = [&](const FbxNode* x) -> const FbxNode* { if (auto* l = x ? x->Find("Properties70") : nullptr) for (auto& p : l->kids) if (p.Text(0) == n && p.values.size() > 4) return &p; return nullptr; }; if (auto* p = in(&o)) return p; auto s = standard.find(o.name); return own || s == standard.end() ? nullptr : in(s->second); };
    auto number = [&](const FbxNode& o, const char* n, double d) { auto* p = property(o, n); return p && std::isfinite(p->values[4].num) ? p->values[4].num : d; }; using D3 = std::array<double, 3>; auto three = [&](const FbxNode& o, const char* n, D3 d) { auto* p = property(o, n); if (p && p->values.size() > 6) for (int i = 0; i < 3; i++) d[i] = std::isfinite(p->values[4 + i].num) ? p->values[4 + i].num : 0; return d; };
    auto linked = [&](const FbxNode* o, const char* kind, const char* type = nullptr) { std::vector<const FbxNode*> v; auto f = below.find(o); if (f != below.end()) for (auto& l : f->second) if (l.node->name == kind && (!type || l.node->Text(2) == type)) v.push_back(l.node); return v; };

    // ---- matrices
    auto shift = [](D3 v, double k = 1) { M4 m; for (int i = 0; i < 3; i++) m.m[i][3] = v[i] * k; return m; }; auto stretch = [](D3 v) { M4 m; for (int i = 0; i < 3; i++) m.m[i][i] = v[i]; return m; };
    auto turn = [](D3 v, int order = 0) { static const int first[6][3] = { { 0, 1, 2 }, { 0, 2, 1 }, { 1, 2, 0 }, { 1, 0, 2 }, { 2, 0, 1 }, { 2, 1, 0 } }; M4 r; for (int a : first[order >= 0 && order < 6 ? order : 0]) { M4 q; const double c = std::cos(v[a] * 3.14159265358979323846 / 180), s = std::sin(v[a] * 3.14159265358979323846 / 180); const int i = (a + 1) % 3, k = (a + 2) % 3; q.m[i][i] = q.m[k][k] = c; q.m[i][k] = -s; q.m[k][i] = s; r = q * r; } return r; };
    auto place = [&](const FbxNode& o, D3 t, D3 rot, D3 s) {
        const D3 zero{}; auto at = [&](const char* n) { return three(o, n, zero); }; const D3 rp = at("RotationPivot"), sp = at("ScalingPivot"), post = at("PostRotation");
        return shift(t) * shift(at("RotationOffset")) * shift(rp) * turn(at("PreRotation")) * turn(rot, (int)number(o, "RotationOrder", 0)) * Inverse(turn(post)) * shift(rp, -1) * shift(at("ScalingOffset")) * shift(sp) * stretch(s) * shift(sp, -1);
    };
    auto own = [&](const FbxNode& o) { return place(o, three(o, "Lcl Translation", {}), three(o, "Lcl Rotation", {}), three(o, "Lcl Scaling", { 1, 1, 1 })); };
    auto matrix = [](const std::vector<double>& v, M4& m) { if (v.size() != 16) return false; for (int i = 0; i < 16; i++) { if (!std::isfinite(v[i])) return false; m.m[i % 4][i / 4] = v[i]; } return true; };
    M4 axes; { FbxNode g; g = part("GlobalSettings"); const int up = (int)number(g, "UpAxis", 1), front = (int)number(g, "FrontAxis", 2), side = (int)number(g, "CoordAxis", 0); if (up >= 0 && up < 3 && front >= 0 && front < 3 && side >= 0 && side < 3 && up != front && up != side && front != side) { M4 a; for (auto& l : a.m) for (double& x : l) x = 0; a.m[3][3] = 1; a.m[0][side] = number(g, "CoordAxisSign", 1) < 0 ? -1 : 1; a.m[1][up] = number(g, "UpAxisSign", 1) < 0 ? -1 : 1; a.m[2][front] = number(g, "FrontAxisSign", 1) < 0 ? -1 : 1; axes = a; } }
    const bool turned = axes.m[0][0] != 1 || axes.m[1][1] != 1 || axes.m[2][2] != 1;

    // ---- the tree of things, parents first
    std::vector<const FbxNode*> things; std::map<const FbxNode*, int> index; std::vector<int> parent; { std::map<const FbxNode*, const FbxNode*> up; for (auto& o : objects.kids) if (o.name == "Model") { up[&o] = nullptr; for (auto& l : above[&o]) if (l.node->name == "Model" && l.what.empty()) { up[&o] = l.node; break; } }
        for (auto& u : up) { size_t steps = 0; for (auto* n = u.first; n; n = up[n]) if (++steps > up.size()) { error = "its parts contain each other"; return false; } }
        std::function<void(const FbxNode*)> add = [&](const FbxNode* n) { if (index.count(n)) return; const FbxNode* p = up[n]; if (p) add(p); index[n] = (int)things.size(); things.push_back(n); parent.push_back(p ? index[p] : -1); }; for (auto& o : objects.kids) if (o.name == "Model") add(&o); }
    const size_t count = things.size(); std::vector<M4> local(count), world(count), bound(count); std::vector<char> known(count), moving(count); std::vector<int> boneOf(count, -1); bool shapes = false; size_t channels = 0;

    // ---- pictures and materials
    auto screen = [](double x) { return (float)std::pow(std::clamp(x, 0.0, 1.0), 1 / 2.2); }; std::map<const FbxNode*, int> materials, pictures; int fallback = -1;
    auto picture = [&](const FbxNode* t) {
        if (pictures.count(t)) return pictures[t]; std::string d, n; auto names = [&](const FbxNode* o) { for (const char* k : { "RelativeFilename", "FileName", "Filename" }) if (auto* f = o->Find(k)) if (!f->Text(0).empty()) { std::string s = f->Text(0); std::replace(s.begin(), s.end(), '\\', '/'); if (n.empty()) n = s; if (d.empty() && !Beside(path, s, d)) { const std::string only = P(s).filename().u8string(); if (!Beside(path, only, d)) Beside(path, P(path).stem().u8string() + ".fbm/" + only, d); } } };
        auto videos = linked(t, "Video"); for (auto* v : videos) if (auto* c = v->Find("Content")) for (auto& x : c->values) d += data.compare(0, 7, "Kaydara") ? Unbase64(x.text) : x.text; names(t); for (auto* v : videos) names(v); n = P(n).filename().u8string(); if (n.empty()) n = "picture";
        if (d.empty()) { const std::string note = "The picture " + n + " was not found. "; if (r.notes.find(note) == std::string::npos) r.notes += note; return pictures[t] = -1; } if (const char* ext = d.size() > 8 && !d.compare(1, 3, "PNG") ? ".png" : d.size() > 3 && (uint8_t)d[0] == 0xFF && (uint8_t)d[1] == 0xD8 ? ".jpg" : nullptr) if (Extension(n) != ext && !(Extension(n) == ".jpeg" && ext[1] == 'j')) n += ext; r.pictures.push_back({ n, d }); return pictures[t] = (int)r.pictures.size() - 1;
    };
    auto material = [&](const FbxNode* m) {
        if (!m) return fallback >= 0 ? fallback : fallback = r.Material("Default"); auto f = materials.find(m); if (f != materials.end()) return f->second; const std::string label = m->Label(); const int id = materials[m] = r.Material(label.empty() ? "Material" : label); auto& o = r.materials[id];
        const D3 c = three(*m, "DiffuseColor", three(*m, "Diffuse", { 0.8, 0.8, 0.8 })), e = three(*m, "EmissiveColor", three(*m, "Emissive", {})); const double k = number(*m, "DiffuseFactor", 1), g = number(*m, "EmissiveFactor", 1); for (int i = 0; i < 3; i++) { o.color[i] = screen(c[i] * k); o.emissive[i] = screen(e[i] * g); }
        // Transparency is written in several ways; a material that nobody could see is one of those that mean the opposite.
        double seen = 1 - number(*m, "TransparencyFactor", 0); if (seen <= 0.01) seen = property(*m, "Opacity", true) ? number(*m, "Opacity", 1) : 1 - three(*m, "TransparentColor", {})[0]; if (seen <= 0.01) seen = 1; if (seen < 0.99) { o.color.w = (float)seen; o.blend = Surface::Transparent; }
        o.roughness = std::clamp(1 - (float)std::sqrt(std::max(number(*m, "ShininessExponent", number(*m, "Shininess", 20)), 0.0) / 100), 0.05f, 1.0f);
        for (auto& l : below[m]) { const std::string what = Lower(l.what); if (what != "diffusecolor" && what != "diffuse" && what.find("base_color") == std::string::npos && what.find("basecolor") == std::string::npos) continue; const FbxNode* t = l.node; if (t->name == "LayeredTexture") { auto in = linked(t, "Texture"); if (in.empty()) continue; t = in[0]; } if (t->name != "Texture") continue; if (const int p = picture(t); p >= 0) { r.picture[id] = p; o.color = { 1, 1, 1, o.color.w }; } break; }
        return id;
    };

    // ---- what moves: things with curves, and the bones of skins. The resting pose is the one that the skin was made for.
    struct Curve { std::vector<double> at, v; std::vector<int> flags; std::vector<std::array<double, 2>> slopes; };
    auto curve = [&](const FbxNode& o) {
        Curve c; c.at = o.List("KeyTime"); c.v = o.List("KeyValueFloat"); if (c.at.size() != c.v.size() || !std::is_sorted(c.at.begin(), c.at.end())) return Curve(); for (double& t : c.at) t /= 46186158000.0; for (double& x : c.v) if (!std::isfinite(x)) x = 0;
        auto &flags = o.List("KeyAttrFlags"), &values = o.List("KeyAttrDataFloat"), &uses = o.List("KeyAttrRefCount"); for (size_t i = 0; i < flags.size() && i < uses.size() && c.flags.size() < c.at.size(); i++) for (double k = 0; k < uses[i] && c.flags.size() < c.at.size(); k++) { c.flags.push_back((int)flags[i]); c.slopes.push_back(i * 4 + 1 < values.size() ? std::array<double, 2>{ values[i * 4], values[i * 4 + 1] } : std::array<double, 2>{}); } c.flags.resize(c.at.size(), 4); c.slopes.resize(c.at.size()); return c;
    };
    auto value = [](const Curve& c, double t) {
        const size_t n = c.at.size(), i = std::upper_bound(c.at.begin(), c.at.end(), t) - c.at.begin(); if (!i) return c.v[0]; if (i == n) return c.v[n - 1]; const size_t a = i - 1; const double d = c.at[i] - c.at[a], f = d > 0 ? (t - c.at[a]) / d : 0; if (c.flags[a] & 2) return c.flags[a] & 0x100 ? c.v[i] : c.v[a]; if (!(c.flags[a] & 8)) return c.v[a] + (c.v[i] - c.v[a]) * f;
        auto middle = [&](size_t k) { return k > 0 && k + 1 < n && c.at[k + 1] > c.at[k - 1] ? (c.v[k + 1] - c.v[k - 1]) / (c.at[k + 1] - c.at[k - 1]) : 0; }; const bool given = (c.flags[a] & 0x400) != 0; const double p = (given ? c.slopes[a][0] : middle(a)) * d, q = (given ? c.slopes[a][1] : middle(i)) * d, f2 = f * f, f3 = f2 * f; return c.v[a] * (2 * f3 - 3 * f2 + 1) + p * (f3 - 2 * f2 + f) + c.v[i] * (3 * f2 - 2 * f3) + q * (f3 - f2);
    };
    struct Channel { int thing, kind; const FbxNode* node; Curve part[3]; }; struct Take2 { std::string name; std::vector<Channel> channels; }; std::vector<Take2> takes;
    for (auto& o : objects.kids) if (o.name == "AnimationStack") {
        Take2 t; t.name = o.Label(); for (auto* layer : linked(&o, "AnimationLayer")) for (auto* n : linked(layer, "AnimationCurveNode")) for (auto& l : above[n]) {
            if (l.node->name != "Model") { shapes |= l.node->name == "Deformer"; continue; } const int kind = l.what == "Lcl Translation" ? 0 : l.what == "Lcl Rotation" ? 1 : l.what == "Lcl Scaling" ? 2 : -1; if (kind < 0) continue; const int thing = index[l.node]; bool twice = false; for (auto& c : t.channels) twice |= c.thing == thing && c.kind == kind; if (twice) continue;      // only the lowest layer
            Channel c{ thing, kind, n, {} }; bool any = false; for (auto& p : below[n]) if (p.node->name == "AnimationCurve") { const int k = p.what == "d|X" ? 0 : p.what == "d|Y" ? 1 : p.what == "d|Z" ? 2 : -1; if (k >= 0) { c.part[k] = curve(*p.node); any |= !c.part[k].at.empty(); } } if (any) t.channels.push_back(std::move(c));
        }
        double begin = 1e30, end = -1e30; for (auto& c : t.channels) for (auto& p : c.part) if (!p.at.empty()) { begin = std::min(begin, p.at.front()); end = std::max(end, p.at.back()); } if (end - begin < 1e-3) continue; for (auto& c : t.channels) { moving[c.thing] = 1; channels++; } takes.push_back(std::move(t));
    }
    for (auto& o : objects.kids) if (o.name == "Pose" && o.Text(2) == "BindPose") for (auto& p : o.kids) if (p.name == "PoseNode") if (auto* n = p.Find("Node")) { auto f = byId.find(n->Whole(0)); if (f != byId.end() && index.count(f->second) && f->second->Text(2) != "Mesh") known[index[f->second]] = matrix(p.List("Matrix"), bound[index[f->second]]); }
    bool keep = channels > 0; for (auto& o : objects.kids) if (o.name == "Deformer" && o.Text(2) == "Cluster") for (auto* b : linked(&o, "Model")) { const int i = index[b]; keep = true; if (moving[i] != 3) { M4 m; if (matrix(o.List("TransformLink"), m)) { bound[i] = m; known[i] = 1; } } moving[i] = 3; }
    if (r.movementsOnly) for (size_t i = 0; i < count; i++) if (!moving[i] && things[i]->Text(2) == "LimbNode") moving[i] = 1;
    for (size_t i = 0; i < count; i++) { local[i] = own(*things[i]); const int p = parent[i]; if (!moving[i] && p >= 0 && moving[p]) moving[i] = 2; world[i] = moving[i] && moving[i] != 2 && known[i] ? axes * bound[i] : (p >= 0 ? world[p] : axes) * local[i]; }
    auto inside = [&](size_t i) { return Inverse(parent[i] >= 0 ? world[parent[i]] : axes) * world[i]; };       // the resting pose, relative to the parent
    int root = -1; std::function<int(int)> bone = [&](int n) { if (n < 0) { if (turned && root < 0) { Skeleton::Bone b; b.name = "Axes"; b.rest = Take(axes); r.skeleton.bones.push_back(b); root = (int)r.skeleton.bones.size() - 1; } return root; } if (boneOf[n] >= 0) return boneOf[n]; const int p = bone(parent[n]); Skeleton::Bone b; b.name = things[n]->Label(); b.parent = p; b.rest = Take(inside(n)); r.skeleton.bones.push_back(b); return boneOf[n] = (int)r.skeleton.bones.size() - 1; };
    auto joint = [&](int thing, const M4& bind) { Raw::Bind b; b.bone = bone(thing); memcpy(b.m, bind.m, sizeof b.m); r.binds.push_back(b); return (int)r.binds.size() - 1; };

    // ---- bodies
    std::vector<char> hidden(count); for (size_t i = 0; i < count; i++) if (const int p = parent[i]; p >= 0) { hidden[i] = hidden[p]; bool levels = things[p]->Text(2) == "LodGroup"; for (auto* a : linked(things[p], "NodeAttribute")) levels |= a->Text(2) == "LodGroup"; if (levels) for (size_t k = 0; k < i; k++) if (parent[k] == p) hidden[i] = 1; }      // of several levels of detail, the first
    for (size_t i = 0; i < count; i++) if (!hidden[i]) for (auto* g : linked(things[i], "Geometry")) {
        auto &points = g->List("Vertices"), &corners = g->List("PolygonVertexIndex"); if (points.size() < 9 || corners.empty()) continue; const size_t n = points.size() / 3; const FbxNode& o = *things[i];
        const M4 offset = shift(three(o, "GeometricTranslation", {})) * turn(three(o, "GeometricRotation", {})) * stretch(three(o, "GeometricScaling", { 1, 1, 1 })); M4 at = world[i] * offset; std::vector<std::vector<std::pair<int, double>>> pull; int rigid = -1;
        struct Pull { int thing; M4 bind; const FbxNode* cluster; }; std::vector<Pull> pulls; for (auto* d : linked(g, "Deformer")) { if (d->Text(2) == "BlendShape") shapes = true; if (d->Text(2) == "Skin") for (auto* c : linked(d, "Deformer", "Cluster")) { auto b = linked(c, "Model"); M4 m; if (b.empty() || c->List("Indexes").empty()) continue; if (!matrix(c->List("Transform"), m)) { error = "its skin is damaged"; return false; } pulls.push_back({ index[b[0]], m * offset, c }); } }
        if (!pulls.empty()) {                  // every bone would bring the points to about the same place, so the first one stands for all
            at = world[pulls[0].thing] * pulls[0].bind; const M4 back = Inverse(at); pull.resize(n); for (auto& p : pulls) { const int j = joint(p.thing, p.bind * back); auto &which = p.cluster->List("Indexes"), &much = p.cluster->List("Weights"); for (size_t k = 0; k < which.size() && k < much.size(); k++) { if (!(which[k] >= 0 && which[k] < (double)n)) { error = "its skin uses a point that does not exist"; return false; } if (much[k] > 1e-4) pull[(size_t)which[k]].push_back({ j, much[k] }); } }
            for (auto& p : pull) std::sort(p.begin(), p.end(), [](auto& a, auto& b) { return a.second > b.second; });
        } else if (moving[i]) rigid = joint((int)i, Inverse(at));
        auto weight = [&](size_t q) { Skeleton::Weight w; if (pull.empty()) { if (rigid >= 0) { w.joint[0] = rigid; w.part[0] = 1; } return w; } double sum = 0; for (size_t k = 0; k < 4 && k < pull[q].size(); k++) sum += pull[q][k].second; for (size_t k = 0; k < 4 && k < pull[q].size(); k++) { w.joint[k] = pull[q][k].first; w.part[k] = float(pull[q][k].second / sum); } return w; };
        // Layers say in which way their entries belong to corners, points or faces, directly or through a list of numbers.
        struct Layer { const std::vector<double>*list = nullptr, *through = nullptr; int per = 0; }; auto layer = [&](const char* name, const char* list, const char* through) { Layer l; auto* e = g->Find(name); if (!e) return l; auto word = [&](const char* k) { auto* f = e->Find(k); return f ? f->Text(0) : std::string(); }; const std::string by = word("MappingInformationType"); l.per = by == "ByPolygonVertex" ? 1 : by == "ByVertice" || by == "ByVertex" ? 2 : by == "ByPolygon" ? 3 : by == "AllSame" ? 4 : 0; if (l.per) l.list = &e->List(list); if (word("ReferenceInformationType") != "Direct" && through) l.through = &e->List(through); return l; };
        const Layer uv = layer("LayerElementUV", "UV", "UVIndex"), look = layer("LayerElementMaterial", "Materials", nullptr); const auto wears = linked(&o, "Material"); auto entry = [](const Layer& l, size_t corner, size_t point, size_t face) -> double { if (!l.list) return -1; const size_t k = l.per == 1 ? corner : l.per == 2 ? point : l.per == 3 ? face : 0; return !l.through || l.through->empty() ? (double)k : k < l.through->size() ? (*l.through)[k] : -1; };
        const double mirrored = at.m[0][0] * (at.m[1][1] * at.m[2][2] - at.m[1][2] * at.m[2][1]) - at.m[0][1] * (at.m[1][0] * at.m[2][2] - at.m[1][2] * at.m[2][0]) + at.m[0][2] * (at.m[1][0] * at.m[2][1] - at.m[1][1] * at.m[2][0]);
        std::vector<Vec4> spots(n); for (size_t k = 0; k < n; k++) { for (int a = 0; a < 3; a++) spots[k][a] = (float)(at.m[a][0] * points[k * 3] + at.m[a][1] * points[k * 3 + 1] + at.m[a][2] * points[k * 3 + 2] + at.m[a][3]); spots[k].z = -spots[k].z; }
        std::vector<size_t> face; std::vector<Vec4> outline; std::vector<std::array<int, 3>> cut; size_t start = 0, number2 = 0; for (size_t k = 0; k < corners.size(); k++) {
            const double raw = corners[k], q = raw < 0 ? -raw - 1 : raw; if (!(q < (double)n)) { error = "a face uses a point that does not exist"; return false; } face.push_back((size_t)q); if (raw >= 0) continue;
            const double m = look.list ? entry(look, start, face[0], number2) : 0; const double chosen = look.list && m >= 0 && m < (double)look.list->size() ? (*look.list)[(size_t)m] : 0; const int id = material(chosen >= 0 && chosen < (double)wears.size() ? wears[(size_t)chosen] : nullptr);
            outline.clear(); cut.clear(); for (size_t f : face) outline.push_back(spots[f]); if (face.size() > 2) Cut(outline, cut);
            for (auto& t : cut) { for (int c : mirrored < 0 ? std::array<int, 3>{ t[0], t[1], t[2] } : std::array<int, 3>{ t[0], t[2], t[1] }) { const double u = entry(uv, start + c, face[c], number2); r.points.push_back(outline[c]); r.uvs.push_back(u >= 0 && u * 2 + 1 < (uv.list ? (double)uv.list->size() : 0) ? Vec4((float)(*uv.list)[(size_t)u * 2], 1 - (float)(*uv.list)[(size_t)u * 2 + 1], 0, 0) : Vec4()); if (keep) r.weights.push_back(weight(face[c])); } r.looks.push_back(id); }
            start = k + 1; number2++; face.clear();
        }
    }
    if (r.movementsOnly) for (size_t i = 0; i < count; i++) if (moving[i]) bone((int)i);

    // ---- movements. Angles and pivots become plain turns, 30 per second; what lies on the way between others is dropped again.
    std::string names; if (!r.skeleton.bones.empty()) for (auto& t : takes) {
        Skeleton::Clip c; c.name = t.name; if (const size_t bar = c.name.rfind('|'); bar != std::string::npos) c.name = c.name.substr(bar + 1); if (c.name.empty() || (takes.size() == 1 && (c.name.find("mixamo") != std::string::npos || !c.name.compare(0, 5, "Take ") || c.name == "Scene"))) c.name = P(path).stem().u8string(); const std::string wanted = c.name; for (int i = 2; r.skeleton.Find(c.name); i++) c.name = wanted + " " + std::to_string(i);
        double begin = 1e30, end = -1e30; for (auto& h : t.channels) for (auto& p : h.part) if (!p.at.empty()) { begin = std::min(begin, p.at.front()); end = std::max(end, p.at.back()); } const int steps = std::clamp((int)std::ceil((end - begin) * 30 - 1e-3), 1, 18000); c.length = float(end - begin);
        for (size_t i = 0; i < count; i++) {
            if (boneOf[i] < 0) continue; const FbxNode& o = *things[i]; const Channel* has[3] = {}; for (auto& h : t.channels) if (h.thing == (int)i) has[h.kind] = &h; const bool still = !has[0] && !has[1] && !has[2]; D3 base[3] = { three(o, "Lcl Translation", {}), three(o, "Lcl Rotation", {}), three(o, "Lcl Scaling", { 1, 1, 1 }) };
            for (int k = 0; k < 3; k++) if (has[k]) for (int a = 0; a < 3; a++) base[k][a] = number(*has[k]->node, a == 0 ? "d|X" : a == 1 ? "d|Y" : "d|Z", base[k][a]);
            Skeleton::Track tracks[3]; for (int k = 0; k < 3; k++) { tracks[k].bone = boneOf[i]; tracks[k].kind = k; } const Skeleton::Place rest = r.skeleton.bones[boneOf[i]].rest;
            for (int s = 0; s <= (still ? 0 : steps); s++) { const double at = begin + (end - begin) * s / steps; D3 v[3] = { base[0], base[1], base[2] }; for (int k = 0; k < 3; k++) if (has[k]) for (int a = 0; a < 3; a++) if (!has[k]->part[a].at.empty()) v[k][a] = value(has[k]->part[a], at); Skeleton::Place p = Take(place(o, v[0], v[1], v[2])); if (!tracks[1].values.empty() && Dot(tracks[1].values.back(), p.turn) < 0) p.turn = -p.turn; const Vec4 all[3] = { p.move, p.turn, p.size }; for (int k = 0; k < 3; k++) { tracks[k].times.push_back(float(at - begin)); tracks[k].values.push_back(all[k]); } }
            const Vec4 calm[3] = { rest.move, rest.turn, rest.size }; for (int k = 0; k < 3; k++) { float reach = Length(calm[k]); for (auto& x : tracks[k].values) reach = std::max(reach, Length(x)); const float fine = k == 1 ? 2e-4f : std::max(reach, 1e-6f) * 2e-4f; Skeleton::Thin(tracks[k], fine); bool idle = true; for (auto& x : tracks[k].values) idle &= std::min(Length(x - calm[k]), k == 1 ? Length(x + calm[k]) : 1e30f) < fine; if (!idle) c.tracks.push_back(std::move(tracks[k])); }      // what stays as it rests needs no track
        }
        if (c.tracks.empty()) continue; names += (names.empty() ? "" : ", ") + c.name; r.skeleton.clips.push_back(std::move(c));
    }
    if (!names.empty()) r.notes += "Animations: " + names + ". "; if (shapes) r.notes += "Its shape keys (morph targets) are not taken over. "; return true;
}
bool Read(const std::string& path, const std::string& data, Raw& r, std::string& error) { const std::string ext = Extension(path); return ext == ".obj" ? ReadObj(path, data, r, error) : ext == ".stl" ? ReadStl(data, r, error) : ext == ".fbx" ? ReadFbx(path, data, r, error) : ReadGltf(path, data, r, error); }

// ---------------------------------------------------------------- fewer triangles
struct Quadric { double a[10] = {}; void Plane(double x, double y, double z, double d, double w) { const double v[4] = { x, y, z, d }; int k = 0; for (int i = 0; i < 4; i++) for (int j = i; j < 4; j++) a[k++] += v[i] * v[j] * w; } void Add(const Quadric& q) { for (int i = 0; i < 10; i++) a[i] += q.a[i]; } double At(const Vec4& p) const { const double v[4] = { p.x, p.y, p.z, 1 }; double r = 0; int k = 0; for (int i = 0; i < 4; i++) for (int j = i; j < 4; j++) r += a[k++] * v[i] * v[j] * (i == j ? 1 : 2); return r; } };
Vec4 Cross3(const Vec4& a, const Vec4& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0 }; }
// Makes neighbours agree on which side is outside. Surfaces that already agree stay as they are.
void Orient(Model& m) {
    const uint32_t count = (uint32_t)(m.triangles.size() / 3); auto& t = m.triangles; std::map<std::pair<uint32_t, uint32_t>, std::vector<std::pair<uint32_t, bool>>> sides; std::vector<char> seen(count), turn(count);
    for (uint32_t i = 0; i < count; i++) for (int k = 0; k < 3; k++) { const uint32_t a = t[i * 3 + k], b = t[i * 3 + (k + 1) % 3]; sides[{ std::min(a, b), std::max(a, b) }].push_back({ i, a < b }); }
    auto flip = [&](uint32_t i) { std::swap(t[i * 3 + 1], t[i * 3 + 2]); if (!m.uvs.empty()) std::swap(m.uvs[i * 3 + 1], m.uvs[i * 3 + 2]); };
    for (uint32_t s = 0; s < count; s++) {
        if (seen[s]) continue; std::vector<uint32_t> part{ s }; seen[s] = 1; bool closed = true; size_t turned = 0; double volume = 0;
        for (size_t n = 0; n < part.size(); n++) { const uint32_t i = part[n]; for (int k = 0; k < 3; k++) { const uint32_t a = t[i * 3 + k], b = t[i * 3 + (k + 1) % 3]; auto& e = sides[{ std::min(a, b), std::max(a, b) }]; if (e.size() != 2) { closed = false; continue; } auto &own = e[0].first == i ? e[0] : e[1], &other = e[0].first == i ? e[1] : e[0]; if (seen[other.first]) continue; seen[other.first] = 1; turn[other.first] = turn[i] ^ (own.second == other.second); part.push_back(other.first); } }
        for (uint32_t i : part) { turned += turn[i]; volume += Dot(m.points[t[i * 3]], Cross3(m.points[t[i * 3 + 1]], m.points[t[i * 3 + 2]])) * (turn[i] ? -1 : 1); }
        if (!turned) continue; const bool other = closed ? volume < 0 : turned * 2 > part.size(); for (uint32_t i : part) if ((turn[i] != 0) != other) flip(i);
    }
    double volume = 0; for (uint32_t i = 0; i < count; i++) volume += Dot(m.points[t[i * 3]], Cross3(m.points[t[i * 3 + 1]], m.points[t[i * 3 + 2]])); if (volume < 0) for (uint32_t i = 0; i < count; i++) flip(i);
}
// Pulls the ends of edges together, the least visible change first. Points only move onto each other, so pictures keep fitting.
void Simplify(Model& m, size_t want) {
    const size_t count = m.triangles.size() / 3; if (count <= want) return; auto& t = m.triangles; std::vector<char> dead(count); std::vector<Quadric> q(m.points.size()); std::vector<std::vector<uint32_t>> at(m.points.size()); std::vector<int> stamp(m.points.size()); std::map<std::pair<uint32_t, uint32_t>, std::vector<uint32_t>> sides;
    auto normal = [&](uint32_t a, uint32_t b, uint32_t c) { return Cross3(m.points[b] - m.points[a], m.points[c] - m.points[a]); }; auto same = [&](const Vec4& a, const Vec4& b) { return Dot(a - b, a - b) < 1e-10f; };
    for (uint32_t i = 0; i < count; i++) {
        const Vec4 n = normal(t[i * 3], t[i * 3 + 1], t[i * 3 + 2]); const float l = Length(n); for (int k = 0; k < 3; k++) at[t[i * 3 + k]].push_back(i); if (l > 1e-14f) for (int k = 0; k < 3; k++) q[t[i * 3 + k]].Plane(n.x / l, n.y / l, n.z / l, -Dot(n, m.points[t[i * 3]]) / l, l);
        for (int k = 0; k < 3; k++) { uint32_t a = t[i * 3 + k], b = t[i * 3 + (k + 1) % 3]; sides[{ std::min(a, b), std::max(a, b) }].push_back(i); }
    }
    for (auto& s : sides) if (s.second.size() == 1 || (s.second.size() == 2 && m.looks[s.second[0]] != m.looks[s.second[1]])) {    // rims and borders between materials keep their line
        const uint32_t i = s.second[0], a = s.first.first, b = s.first.second; const Vec4 e = m.points[b] - m.points[a], n = Cross3(e, normal(t[i * 3], t[i * 3 + 1], t[i * 3 + 2])); const float l = Length(n); if (l > 1e-14f) for (uint32_t v : { a, b }) q[v].Plane(n.x / l, n.y / l, n.z / l, -Dot(n, m.points[a]) / l, Dot(e, e) * 10);
    }
    struct Edge { double cost; uint32_t from, to; int s1, s2; bool operator<(const Edge& o) const { return cost > o.cost; } }; std::priority_queue<Edge> todo;
    auto offer = [&](uint32_t a, uint32_t b) { Quadric s = q[a]; s.Add(q[b]); const double size = Length(m.points[a] - m.points[b]) * 1e-9; todo.push({ s.At(m.points[b]) + size, a, b, stamp[a], stamp[b] }); todo.push({ s.At(m.points[a]) + size, b, a, stamp[b], stamp[a] }); }; for (auto& s : sides) offer(s.first.first, s.first.second); sides.clear();
    size_t left = count; std::vector<std::pair<Vec4, Vec4>> move;
    while (left > want && !todo.empty()) {
        const Edge e = todo.top(); todo.pop(); if (stamp[e.from] != e.s1 || stamp[e.to] != e.s2) continue; auto corner = [&](uint32_t i, uint32_t p) { for (int k = 0; k < 3; k++) if (t[i * 3 + k] == p) return k; return -1; }; move.clear(); bool ok = true, borders = false; int shared = 0;
        for (uint32_t i : at[e.from]) if (!dead[i]) if (const int o = corner(i, e.to); o >= 0) { shared++; if (!m.uvs.empty()) move.push_back({ m.uvs[i * 3 + corner(i, e.from)], m.uvs[i * 3 + o] }); } if (!shared) continue;
        for (uint32_t i : at[e.from]) {
            if (dead[i] || corner(i, e.to) >= 0) continue; uint32_t c[3] = { t[i * 3], t[i * 3 + 1], t[i * 3 + 2] }; const Vec4 before = normal(c[0], c[1], c[2]); const int k = corner(i, e.from); c[k] = e.to; const Vec4 after = normal(c[0], c[1], c[2]); if (Dot(before, after) < 0.25f * Length(before) * Length(after)) { ok = false; break; }
            if (!m.uvs.empty()) { bool known = false; for (auto& x : move) known |= same(x.first, m.uvs[i * 3 + k]); if (!known) { ok = false; break; } }
        }
        (void)borders; if (!ok) continue;
        for (uint32_t i : at[e.from]) {
            if (dead[i]) continue; if (corner(i, e.to) >= 0) { dead[i] = 1; left--; continue; } const int k = corner(i, e.from); if (!m.uvs.empty()) for (auto& x : move) if (same(x.first, m.uvs[i * 3 + k])) { m.uvs[i * 3 + k] = x.second; break; } t[i * 3 + k] = e.to; at[e.to].push_back(i);
        }
        q[e.to].Add(q[e.from]); stamp[e.from] = -1; stamp[e.to]++; auto& list = at[e.to]; list.erase(std::remove_if(list.begin(), list.end(), [&](uint32_t i) { return dead[i] != 0; }), list.end()); std::vector<uint32_t> near2; for (uint32_t i : list) for (int k = 0; k < 3; k++) if (t[i * 3 + k] != e.to) near2.push_back(t[i * 3 + k]); std::sort(near2.begin(), near2.end()); near2.erase(std::unique(near2.begin(), near2.end()), near2.end()); for (uint32_t v : near2) offer(e.to, v);
    }
    size_t n = 0; for (size_t i = 0; i < count; i++) if (!dead[i]) { for (int k = 0; k < 3; k++) { t[n * 3 + k] = t[i * 3 + k]; if (!m.uvs.empty()) m.uvs[n * 3 + k] = m.uvs[i * 3 + k]; } m.looks[n++] = m.looks[i]; } t.resize(n * 3); m.looks.resize(n); if (!m.uvs.empty()) m.uvs.resize(n * 3);
    std::vector<uint32_t> to(m.points.size(), ~0u); std::vector<Vec4> used; for (uint32_t& i : t) { if (to[i] == ~0u) { to[i] = (uint32_t)used.size(); used.push_back(m.points[i]); } i = to[i]; } m.points = used;
    if (!m.weights.empty()) { std::vector<Skeleton::Weight> w(used.size()); for (size_t i = 0; i < to.size(); i++) if (to[i] != ~0u) w[to[i]] = m.weights[i]; m.weights = w; }
}

// ---------------------------------------------------------------- inside and outside, for the solid ends of straight models
float ToTriangle(const Vec4& p, const Vec4& a, const Vec4& b, const Vec4& c) {     // squared distance
    const Vec4 ab = b - a, ac = c - a, ap = p - a; const float d1 = Dot(ab, ap), d2 = Dot(ac, ap); if (d1 <= 0 && d2 <= 0) return Dot(ap, ap); const Vec4 bp = p - b; const float d3 = Dot(ab, bp), d4 = Dot(ac, bp); if (d3 >= 0 && d4 <= d3) return Dot(bp, bp); auto away = [&](const Vec4& q) { return Dot(p - q, p - q); }; const float vc = d1 * d4 - d3 * d2; if (vc <= 0 && d1 >= 0 && d3 <= 0) return away(a + ab * (d1 / (d1 - d3)));
    const Vec4 cp = p - c; const float d5 = Dot(ab, cp), d6 = Dot(ac, cp); if (d6 >= 0 && d5 <= d6) return Dot(cp, cp); const float vb = d5 * d2 - d1 * d6; if (vb <= 0 && d2 >= 0 && d6 <= 0) return away(a + ac * (d2 / (d2 - d6))); const float va = d3 * d6 - d5 * d4; if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) return away(b + (c - b) * ((d4 - d3) / (d4 - d3 + d5 - d6))); const float s = 1 / (va + vb + vc); return away(a + ab * (vb * s) + ac * (vc * s));
}
void MakeGrid(Model& m, int n) {
    m.grid = n; m.Measure(); m.depth.assign(size_t(n) * n * n, 0); std::atomic<int> next{ 0 }; auto work = [&] { for (int k; (k = next++) < n;) for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
        const Vec4 p = m.GridPoint(i, j, k); float d = 1e9f; double turns = 0;
        for (size_t t = 0; t + 2 < m.triangles.size(); t += 3) { const Vec4 &a = m.points[m.triangles[t]], &b = m.points[m.triangles[t + 1]], &c = m.points[m.triangles[t + 2]]; d = std::min(d, ToTriangle(p, a, b, c)); const Vec4 x = a - p, y = b - p, z = c - p; const float lx = Length(x), ly = Length(y), lz = Length(z); turns += std::atan2(Dot(x, Cross3(y, z)), lx * ly * lz + Dot(x, y) * lz + Dot(y, z) * lx + Dot(z, x) * ly); }     // the solid angle that the surface covers: all around when inside
        m.depth[i + n * (j + size_t(n) * k)] = std::sqrt(d) * (std::fabs(turns) > kPi ? -1 : 1);
    } };
    std::vector<std::thread> crew; for (unsigned i = 1; i < std::min(std::thread::hardware_concurrency(), 8u); i++) crew.emplace_back(work); work(); for (auto& t : crew) t.join();
}

// ---------------------------------------------------------------- convex parts, for collisions
std::vector<Vec4> Spread(const std::vector<Vec4>& all, int directions) {  // the points that lie farthest in many directions; all of them when they are few
    std::vector<Vec4> p; std::map<std::array<int, 3>, int> seen; for (auto& v : all) if (seen.emplace(std::array<int, 3>{ (int)std::lround(v.x * 2e4f), (int)std::lround(v.y * 2e4f), (int)std::lround(v.z * 2e4f) }, 0).second) p.push_back(v);
    if ((int)p.size() <= directions) return p;
    std::vector<int> pick; auto far = [&](const Vec4& d) { int b = 0; float bd = -1e30f; for (int i = 0; i < (int)p.size(); i++) if (float q = Dot(p[i], d); q > bd + 1e-6f) { bd = q; b = i; } if (std::find(pick.begin(), pick.end(), b) == pick.end()) pick.push_back(b); };
    for (int i = 0; i < directions; i++) { const float y = 1 - 2 * (i + 0.5f) / directions, a = i * 2.39996f, r = std::sqrt(1 - y * y); far({ r * std::cos(a), y, r * std::sin(a), 0 }); } std::vector<Vec4> r; for (int i : pick) { bool twice = false; for (auto& o : r) twice |= Dot(o - p[i], o - p[i]) < 1e-9f; if (!twice) r.push_back(p[i]); } return r;
}
struct Solid { std::vector<Vec4> soup, hull; double volume = 0, best = -1, empty = 0; int axis = 0; float place = 0; Vec4 lo{ -9, -9, -9, 0 }, hi{ 9, 9, 9, 0 }; };      // soup: triangles; empty: how much of the hull is not model
void Close(Solid& s) {
    s.hull = Spread(s.soup, 90); std::vector<std::array<double, 3>> p; for (auto& v : s.hull) p.push_back({ v.x, v.y, v.z }); ConvexHull<3> h; s.volume = 0;
    if (h.Make(p)) { s.volume = h.Volume(p); std::vector<Vec4> used; std::vector<char> on(p.size()); for (auto& f : h.facets) for (int i : f.v) if (!on[i]) { on[i] = 1; used.push_back(s.hull[i]); } s.hull = used; }
}
void Split(const Solid& s, int axis, float place, Solid& a, Solid& b) {
    a.lo = b.lo = s.lo; a.hi = b.hi = s.hi; a.hi[axis] = b.lo[axis] = place;
    for (size_t i = 0; i + 2 < s.soup.size(); i += 3) for (int side = 0; side < 2; side++) {
        const float x[3] = { s.soup[i][axis] - place, s.soup[i + 1][axis] - place, s.soup[i + 2][axis] - place }, lo = std::min({ x[0], x[1], x[2] }), hi = std::max({ x[0], x[1], x[2] });
        if (hi - lo < 1e-5f && std::fabs(lo) < 1e-5f) { if ((Cross3(s.soup[i + 1] - s.soup[i], s.soup[i + 2] - s.soup[i])[axis] < 0) != (side == 1)) continue; auto& to = side ? b : a; to.soup.insert(to.soup.end(), { s.soup[i], s.soup[i + 1], s.soup[i + 2] }); continue; }     // lies in the cut: belongs to the body it covers
        if (side ? hi < 1e-5f : lo > -1e-5f) continue;
        Vec4 out[4]; int n = 0; for (int k = 0; k < 3; k++) { const Vec4 &p = s.soup[i + k], &q = s.soup[i + (k + 1) % 3]; float d = p[axis] - place, e = q[axis] - place; if (side) { d = -d; e = -e; } if (d <= 0) out[n++] = p; if ((d < 0 && e > 0) || (d > 0 && e < 0)) out[n++] = Lerp(p, q, d / (d - e)); } auto& to = side ? b : a; for (int k = 1; k + 1 < n; k++) to.soup.insert(to.soup.end(), { out[0], out[k], out[k + 1] });
    }
}
void MakeHulls(Model& m, int most) {
    std::vector<Solid> parts(1); for (uint32_t i : m.triangles) parts[0].soup.push_back(m.points[i]); Close(parts[0]); const double whole = std::max(parts[0].volume, 1e-6);
    const Vec4 cell = m.GridPoint(1, 1, 1) - m.GridPoint(0, 0, 0); const double unit = (double)cell.x * cell.y * cell.z;
    auto look = [&](Solid& s) {                // where a cut saves the most empty space
        double full = 0; for (int k = 0; k < m.grid; k++) for (int j = 0; j < m.grid; j++) for (int i = 0; i < m.grid; i++) if (m.depth[i + m.grid * (j + size_t(m.grid) * k)] < 0) { const Vec4 p = m.GridPoint(i, j, k); bool in = true; for (int a = 0; a < 3; a++) in &= p[a] >= s.lo[a] && p[a] < s.hi[a]; full += in ? unit : 0; }
        s.best = 0; s.empty = std::max(0.0, s.volume - full); if (s.volume < whole * 0.01) { s.empty = 0; return; } for (int axis = 0; axis < 3; axis++) { float lo = 1e9f, hi = -1e9f; for (auto& v : s.soup) { lo = std::min(lo, v[axis]); hi = std::max(hi, v[axis]); } if (hi - lo < 0.05f) continue; std::vector<float> at; for (auto& v : s.soup) { bool known = v[axis] < lo + 1e-4f || v[axis] > hi - 1e-4f; for (float q : at) known |= std::fabs(q - v[axis]) < 1e-4f; if (!known) at.push_back(v[axis]); if (at.size() > 16) { at.clear(); break; } }     // simple shapes: along their own faces
            for (int k = 1; k < 10; k++) at.push_back(lo + (hi - lo) * k / 10); for (float place : at) { Solid a, b; Split(s, axis, place, a, b); Close(a); Close(b); const double gain = s.volume - a.volume - b.volume; if (gain > s.best) { s.best = gain; s.axis = axis; s.place = place; } } }
        // Sometimes the first cut does not help yet, as with rings: go on in the middle.
        if (s.empty > whole * 0.03 && s.empty > s.volume * 0.15) { if (s.best < s.empty * 0.15) { Vec4 lo = s.hull[0], hi = lo; for (auto& v : s.hull) for (int a = 0; a < 3; a++) { lo[a] = std::min(lo[a], v[a]); hi[a] = std::max(hi[a], v[a]); } for (int a = 0; a < 3; a++) if (a == 0 || hi[a] - lo[a] > hi[s.axis] - lo[s.axis] + 1e-3f) s.axis = a; s.place = (lo[s.axis] + hi[s.axis]) / 2; } s.best = std::max(s.best, s.empty * 0.5); }
    };
    look(parts[0]); while ((int)parts.size() < most) {
        size_t w = 0; for (size_t i = 1; i < parts.size(); i++) if (parts[i].best > parts[w].best) w = i; if (parts[w].best < whole * 0.012) break; Solid a, b; Split(parts[w], parts[w].axis, parts[w].place, a, b); Close(a); Close(b); look(a); look(b); parts[w] = std::move(a); parts.push_back(std::move(b));
    }
    for (auto& p : parts) if (auto h = ModelHull(p.hull); h.size() > 3) m.hulls.push_back(h);
}
}
std::vector<Vec4> ModelHull(const std::vector<Vec4>& points) {
        Solid s; s.soup = points; Close(s); auto h = Spread(s.hull, 26); std::vector<std::array<double, 3>> q; for (auto& v : h) q.push_back({ v.x, v.y, v.z }); ConvexHull<3> test; if (!test.Make(q)) { std::vector<Vec4> thick; for (auto& v : h) for (int a = 0; a < 3; a++) for (float s : { -0.004f, 0.004f }) { Vec4 x = v; x[a] += s; thick.push_back(x); } h = Spread(thick, 26); }      // flat parts, such as leaves
        return h;
}

void MakeModelGrid(Model& m, int size) { MakeGrid(m, size); }
bool IsModelFile(const std::string& p) { const std::string e = Extension(p); return e == ".obj" || e == ".glb" || e == ".gltf" || e == ".stl" || e == ".fbx"; }
static float Differ(const Skeleton::Weight& a, const Skeleton::Weight& b) { float d = 0; for (int i = 0; i < 4; i++) { float x = a.part[i]; if (x > 0) { for (int k = 0; k < 4; k++) if (b.part[k] > 0 && b.joint[k] == a.joint[i]) x -= b.part[k]; d += std::fabs(x); } bool only = b.part[i] > 0; for (int k = 0; k < 4 && only; k++) only = !(a.part[k] > 0 && a.joint[k] == b.joint[i]); if (only) d += b.part[i]; } return d; }
static bool Finish(const std::string& path, Raw& r, const ModelOptions& o, std::string& name, std::string& notes, std::string& error);
bool ImportModel(const std::string& path, const ModelOptions& o, std::string& name, std::string& notes, std::string& error) {
    std::string data; const std::string ext = Extension(path); Raw r; notes.clear(); if (!IsModelFile(path)) { error = "only .glb, .gltf, .fbx, .obj and .stl files can be read. Other programs, such as Blender, can save a model as .glb."; return false; } if (!ReadTextFile(path, data)) { error = "the file could not be opened"; return false; }
    if (!Read(path, data, r, error)) return false; if (r.points.empty()) { Raw q; q.movementsOnly = true; std::string ignored; error = ext == ".obj" || ext == ".stl" || !Read(path, data, q, ignored) || q.skeleton.clips.empty() ? "it contains no triangles" : "it contains movements, but no body. Drop it onto the editor to choose the model that should learn them, or use Add Movements in the Humanoid window"; return false; }
    return Finish(path, r, o, name, notes, error);
}
static bool Finish(const std::string& path, Raw& r, const ModelOptions& o, std::string& name, std::string& notes, std::string& error) {
    Vec4 lo = r.points[0], hi = lo; for (auto& p : r.points) for (int i = 0; i < 3; i++) { if (!std::isfinite(p[i])) { error = "it contains places that are no numbers"; return false; } lo[i] = std::min(lo[i], p[i]); hi[i] = std::max(hi[i], p[i]); } const Vec4 middle = (lo + hi) * 0.5f; const float size = std::max({ hi.x - lo.x, hi.y - lo.y, hi.z - lo.z }); if (!(size > 0)) { error = "it has no size"; return false; }
    // The longest side becomes 1. Corners at the same place become one point.
    Model m; m.source = P(path).filename().u8string(); m.shape = o.shape; m.thickness = o.thickness; m.twist = o.twist; std::map<std::array<int, 3>, std::vector<uint32_t>> known; std::vector<int> used(r.materials.size(), -1); bool mapped = false; for (int p : r.picture) mapped |= p >= 0; const size_t all = r.points.size() / 3;
    const bool moves = !r.binds.empty() && r.weights.size() == r.points.size();
    if (moves) {        // from the file into the model: moved to the middle, made smaller, z turned around
        M4 in, out; for (int i = 0; i < 3; i++) { const double side = i == 2 ? -1 : 1; in.m[i][i] = side / size; in.m[i][3] = -middle[i] / size; out.m[i][i] = side * size; out.m[i][3] = side * middle[i]; }
        auto affine = [](const M4& a) { Affine4 q; for (int i = 0; i < 3; i++) { for (int k = 0; k < 3; k++) q.m[i][k] = (float)a.m[i][k]; q.t[i] = (float)a.m[i][3]; } return q; };
        m.skeleton = r.skeleton; m.skeleton.place = affine(in); for (auto& b : r.binds) { M4 q; memcpy(q.m, b.m, sizeof b.m); m.skeleton.joints.push_back({ b.bone, affine(q * out) }); }
        m.skeleton.human = Human::Detect(m.skeleton); if (Human::Is(m.skeleton)) notes += "It is a humanoid and can use the movements of others. ";
    }
    for (size_t t = 0; t < all; t++) {
        uint32_t c[3]; for (int k = 0; k < 3; k++) { Vec4 p = (r.points[t * 3 + k] - middle) * (1 / size); p.w = 0; const std::array<int, 3> key{ (int)std::lround(p.x * 1e5f), (int)std::lround(p.y * 1e5f), (int)std::lround(p.z * 1e5f) }; auto& here = known[key]; c[k] = ~0u; const Skeleton::Weight* w = moves ? &r.weights[t * 3 + k] : nullptr;       // parts that only touch each other, and move differently, stay apart
            for (uint32_t q : here) if (!w || Differ(*w, m.weights[q]) < 0.1f) { c[k] = q; break; } if (c[k] == ~0u) { c[k] = (uint32_t)m.points.size(); here.push_back(c[k]); m.points.push_back(p); if (w) m.weights.push_back(*w); } } if (c[0] == c[1] || c[1] == c[2] || c[0] == c[2]) continue;
        const int l = r.looks[t]; if (used[l] < 0) { used[l] = (int)m.materials.size(); m.materials.push_back(r.materials[l]); } m.looks.push_back(used[l]); for (int k = 0; k < 3; k++) { m.triangles.push_back(c[k]); if (mapped) m.uvs.push_back(r.uvs[t * 3 + k]); }
    }
    if (m.triangles.empty()) { error = "its triangles are all smaller than the model by a hundred thousand times"; return false; }
    Orient(m);
    const size_t before = m.triangles.size() / 3; Simplify(m, (size_t)std::max(o.maxTriangles, 20)); if (m.triangles.size() / 3 < before) notes += "Reduced from " + std::to_string(before) + " to " + std::to_string(m.triangles.size() / 3) + " triangles. "; MakeGrid(m, 20); MakeHulls(m, std::clamp(o.parts, 1, 64));

    std::error_code ec; const std::string wanted = name.empty() ? Clean(P(path).stem().u8string()) : Clean(name); name = wanted; auto taken = [&] { for (auto& n : MeshNames()) if (Lower(n) == Lower(name)) return true; return fs::exists(P(Models::PathOf(name)), ec); }; for (int i = 2; taken(); i++) name = wanted + " " + std::to_string(i);
    fs::create_directories(P(Assets::Root() + "/models"), ec); std::map<int, std::string> written;
    for (size_t l = 0; l < used.size(); l++) if (used[l] >= 0 && r.picture[l] >= 0) {
        auto& w = written[r.picture[l]]; if (w.empty()) { auto& pic = r.pictures[r.picture[l]]; const std::string file = Clean(P(pic.first).stem().u8string()) + "_" + std::to_string(r.picture[l] + 1) + Extension(pic.first); if (!Assets::IsImage(file)) { notes += "The picture " + pic.first + " has a format that cannot be used. "; w = "-"; } else { fs::create_directories(P(Assets::Root() + "/textures/" + name), ec); w = name + "/" + file; if (!WriteTextFile(Assets::Root() + "/textures/" + w, pic.second)) { error = "could not write the picture " + w; return false; } } } if (w != "-") m.materials[used[l]].texture = w;
    }
    notes += r.notes; return Models::Write(name, m, error);
}

// Files with one movement are named after it.
static std::string NameOf(const std::string& path, const std::vector<Skeleton::Clip>& all, const Skeleton::Clip& c) { return all.size() == 1 && (c.name == "Animation 1" || c.name.find("mixamo") != std::string::npos) ? P(path).stem().u8string() : c.name; }
static std::string BoneName(const std::string& n) { const size_t c = n.rfind(':'); return Lower(c == std::string::npos ? n : n.substr(c + 1)); }
// For every bone of `from` the one of `to` with the same name, or -1. False if that holds for less than half of those that move.
static bool SameBones(const Skeleton& from, const Skeleton& to, std::vector<int>& other) {
    std::map<std::string, int> names; for (size_t i = to.bones.size(); i-- > 0;) if (!to.bones[i].name.empty()) names[BoneName(to.bones[i].name)] = (int)i; other.assign(from.bones.size(), -1); for (size_t i = 0; i < from.bones.size(); i++) if (auto f = names.find(BoneName(from.bones[i].name)); f != names.end()) other[i] = f->second;
    std::vector<bool> moves(from.bones.size()); for (auto& c : from.clips) for (auto& t : c.tracks) moves[t.bone] = true; int all = 0, found = 0; for (size_t i = 0; i < moves.size(); i++) if (moves[i]) { all++; found += other[i] >= 0; } return found > 0 && found * 2 >= all;
}
// Many files hold a pose of a single moment beside the movement, such as "tpose".
static void Moving(std::vector<Skeleton::Clip>& c) { auto still = [](const Skeleton::Clip& x) { return x.length < 0.05f; }; if (!std::all_of(c.begin(), c.end(), still)) c.erase(std::remove_if(c.begin(), c.end(), still), c.end()); }
static bool ReadMoving(const std::string& path, Raw& r, std::string& error) {
    std::string data; const std::string ext = Extension(path); if (ext != ".glb" && ext != ".gltf" && ext != ".fbx") { error = "movements come from .fbx, .glb and .gltf files."; return false; } if (!ReadTextFile(path, data)) { error = "the file could not be opened"; return false; }
    r.movementsOnly = true; if (!Read(path, data, r, error)) return false; if (r.skeleton.clips.empty()) { error = "it contains no movements"; return false; } Moving(r.skeleton.clips);
    for (int i = 0; i < 3; i++) r.skeleton.place.m[i][i] = i == 2 ? -1.0f : 1.0f; r.skeleton.human = Human::Detect(r.skeleton); return true;
}
bool ReadMovements(const std::string& path, MovementFile& f, std::string& error) {
    f = {}; Raw r; if (!ReadMoving(path, r, error)) return false; f.body = !r.points.empty(); for (auto& c : r.skeleton.clips) f.names.push_back(NameOf(path, r.skeleton.clips, c)); f.skeleton = std::move(r.skeleton); return true;
}
bool CanLearn(const Model& m, const MovementFile& f) { std::vector<int> other; return !m.skeleton.joints.empty() && ((Human::Is(m.skeleton) && Human::Is(f.skeleton)) || SameBones(f.skeleton, m.skeleton, other)); }
bool AddMovements(const std::string& path, const std::string& model, std::string& notes, std::string& error) {
    notes.clear(); const Model* old = Models::Find(model); if (!old || old->skeleton.joints.empty()) { error = "'" + model + "' has no bones"; return false; }
    Raw r; if (!ReadMoving(path, r, error)) return false;
    auto free = [&](const Model& m, const Skeleton::Clip& c) { const std::string wanted = NameOf(path, r.skeleton.clips, c); std::string clip = wanted; for (int i = 2; m.skeleton.Find(clip); i++) clip = wanted + " " + std::to_string(i); return clip; };
    if (!Human::Is(r.skeleton) || !Human::Is(old->skeleton)) {          // the same animal or machine: its bones do as they did in the file
        std::vector<int> other; if (!SameBones(r.skeleton, old->skeleton, other)) { error = "its bones are neither those of a human body, nor do they have the same names as the bones of '" + model + "'"; return false; }
        Model m = *old; double ours = 0, theirs = 0; for (size_t b = 0; b < other.size(); b++) if (other[b] >= 0) { theirs += Length(r.skeleton.bones[b].rest.move); ours += Length(m.skeleton.bones[other[b]].rest.move); } const float scale = theirs > 1e-9 && ours > 1e-9 ? float(ours / theirs) : 1; int lost = 0;
        for (auto& c : r.skeleton.clips) {
            Skeleton::Clip made; made.name = free(m, c); made.length = c.length;
            for (auto t : c.tracks) { const int from = t.bone; if (other[from] < 0) { lost++; continue; } t.bone = other[from]; if (t.kind == Skeleton::Move) for (auto& v : t.values) v = m.skeleton.bones[t.bone].rest.move + (v - r.skeleton.bones[from].rest.move) * scale; made.tracks.push_back(std::move(t)); }
            notes += (notes.empty() ? "Added " : ", ") + made.name; m.skeleton.clips.push_back(std::move(made));
        }
        notes += "."; if (lost) notes += " Some bones that move in the file do not exist here."; return Models::Write(model, m, error);
    }
    Model m = *old; const Human::Rig from(r.skeleton), to(m.skeleton); auto rest = m.skeleton.Rest(); const float size = std::max(to.leg, 1e-5f);
    for (auto& c : r.skeleton.clips) {
        const std::string clip = free(m, c);
        Skeleton::Clip made; made.name = clip; made.length = c.length; const int steps = std::clamp((int)std::ceil(c.length * 30), 1, 18000); std::vector<Skeleton::Track> turns(m.skeleton.bones.size()); Skeleton::Track hips; hips.bone = m.skeleton.human[Human::Hips];
        for (int i = 0; i <= steps; i++) {
            const float t = c.length * i / steps; auto theirs = r.skeleton.Rest(), ours = rest; r.skeleton.Sample(c, t, theirs); to.Write(from.Read(theirs), ours); hips.times.push_back(t); hips.values.push_back(ours[hips.bone].move);
            for (size_t b = 0; b < ours.size(); b++) if (to.part[b] >= 0) { turns[b].bone = (int)b; turns[b].kind = Skeleton::Turn; turns[b].times.push_back(t); turns[b].values.push_back(ours[b].turn); }
        }
        Skeleton::Thin(hips, size * 5e-4f); made.tracks.push_back(hips); for (auto& t : turns) if (!t.times.empty()) { Skeleton::Thin(t, 5e-4f); made.tracks.push_back(t); } m.skeleton.clips.push_back(made); notes += (notes.empty() ? "Added " : ", ") + clip;
    }
    notes += "."; return Models::Write(model, m, error);
}

bool MakeMannequin(std::string& name, std::string& error) {
    if (Models::Find("Mannequin")) { name = "Mannequin"; return true; }
    Raw r; r.Material("Body"); r.Material("Visor"); r.materials[0].color = { 0.93f, 0.72f, 0.42f, 1 }; r.materials[0].roughness = 0.55f; r.materials[1].color = { 0.12f, 0.16f, 0.24f, 1 }; r.materials[1].roughness = 0.2f;
    Joints j; MannequinShape(r.points, r.looks, j); r.uvs.assign(r.points.size(), {}); Vec4 lo = r.points[0], hi = lo; for (auto& p : r.points) for (int i = 0; i < 3; i++) { lo[i] = std::min(lo[i], p[i]); hi[i] = std::max(hi[i], p[i]); }
    const Vec4 middle = (lo + hi) * 0.5f; const float size = std::max({ hi.x - lo.x, hi.y - lo.y, hi.z - lo.z }); for (auto& p : j) { p = (p - middle) * (1 / size); p.w = 0; }
    ModelOptions o; o.shape = Model::Body; o.maxTriangles = 1500; o.thickness = 0.5f; std::string notes; name = "Mannequin"; if (!Finish("Mannequin", r, o, name, notes, error)) return false;
    Model m = *Models::Find(name); m.source = "made by the editor"; if (!MakeRig(m, j, error)) return false; return Models::Write(name, m, error);
}
