#include "Terrain.h"
#include "Assets.h"
#include "Json.h"
#include "Log.h"
#include "Scene.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <map>
#include <memory>
namespace fs = std::filesystem;

// The same tetrahedra as in the mesh: a cell is cut along the order of the three fractions.
float TerrainShape::At(float x, float z, float w) const {
    const float f[3] = { std::clamp(x + 0.5f, 0.0f, 1.0f) * across, std::clamp(z + 0.5f, 0.0f, 1.0f) * across, std::clamp(w + 0.5f, 0.0f, 1.0f) * along };
    const int c[3] = { std::min((int)f[0], across - 1), std::min((int)f[1], across - 1), std::min((int)f[2], along - 1) }; const size_t step[3] = { 1, (size_t)across + 1, (size_t)(across + 1) * (across + 1) };
    const float t[3] = { f[0] - c[0], f[1] - c[1], f[2] - c[2] }; int o[3] = { 0, 1, 2 }; if (t[o[0]] < t[o[1]]) std::swap(o[0], o[1]); if (t[o[1]] < t[o[2]]) std::swap(o[1], o[2]); if (t[o[0]] < t[o[1]]) std::swap(o[0], o[1]);
    size_t i = Index(c[0], c[1], c[2]); float h = heights[i], last = h; for (int a : o) { i += step[a]; h += (heights[i] - last) * t[a]; last = heights[i]; } return h;
}
void TerrainShape::Measure() {
    float most[3] = {}; const int nx = across + 1; const size_t layer = (size_t)nx * nx, n = heights.size(); const float* h = heights.data();
    for (size_t row = 0; row < n; row += nx) for (int i = 1; i < nx; i++) most[0] = std::max(most[0], std::fabs(h[row + i] - h[row + i - 1]));
    for (size_t base = 0; base < n; base += layer) for (size_t i = nx; i < layer; i++) most[1] = std::max(most[1], std::fabs(h[base + i] - h[base + i - nx]));
    for (size_t i = layer; i < n; i++) most[2] = std::max(most[2], std::fabs(h[i] - h[i - layer]));
    slope = std::sqrt(most[0] * most[0] * across * across + most[1] * most[1] * across * across + most[2] * most[2] * along * along);
}

// ---------------------------------------------------------------- as text: the steps from one height to the next, in a few letters each

namespace {
constexpr float kStep = 1.0f / 8192;
const char* const kLetters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
std::string ToLetters(const std::string& s) {
    std::string r; r.reserve(s.size() * 4 / 3 + 4); auto at = [&](size_t i) { return i < s.size() ? (uint32_t)(uint8_t)s[i] : 0u; };
    for (size_t i = 0; i < s.size(); i += 3) { const uint32_t v = at(i) << 16 | at(i + 1) << 8 | at(i + 2); r += kLetters[v >> 18]; r += kLetters[v >> 12 & 63]; r += i + 1 < s.size() ? kLetters[v >> 6 & 63] : '='; r += i + 2 < s.size() ? kLetters[v & 63] : '='; } return r;
}
std::string FromLetters(const std::string& s) {
    std::string r; r.reserve(s.size() * 3 / 4); uint32_t bits = 0; int n = 0;
    for (char c : s) { const int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1; if (v < 0) continue; bits = bits << 6 | (uint32_t)v; if ((n += 6) >= 8) { n -= 8; r += (char)(bits >> n & 255); } } return r;
}
void Put(std::string& s, uint32_t v) { while (v > 127) { s += (char)(v | 128); v >>= 7; } s += (char)v; }
bool Take(const std::string& s, size_t& at, uint32_t& v) { v = 0; for (int shift = 0; shift < 35; shift += 7) { if (at >= s.size()) return false; const uint32_t b = (uint8_t)s[at++]; v |= (b & 127) << shift; if (b < 128) return true; } return false; }
}
std::string TerrainShape::Save() const {
    std::string s; int32_t last = 0; uint32_t same = 0; auto flush = [&] { if (same) { s += '\0'; Put(s, same - 1); same = 0; } };
    for (float h : heights) { const int32_t v = (int32_t)std::lround(h / kStep), d = v - last; last = v; if (!d) { same++; continue; } flush(); Put(s, (uint32_t)d << 1 ^ (uint32_t)(d >> 31)); } flush();
    Json j = Json::MakeObject(); j.Set("format", "4DSpace terrain"); j.Set("version", 1.0); j.Set("across", (double)across); j.Set("along", (double)along); j.Set("heights", ToLetters(s)); return j.Dump();
}
bool TerrainShape::Load(const std::string& text, std::string& error) {
    Json j; if (!Json::Parse(text, j, error)) return false; auto *a = j.type == Json::Object ? j.Find("across") : nullptr, *b = a ? j.Find("along") : nullptr, *h = b ? j.Find("heights") : nullptr;
    if (!h) { error = "this is no terrain"; return false; } TerrainShape t; t.across = (int)a->FloatOr(0); t.along = (int)b->FloatOr(0); if (t.across < 2 || t.across > 256 || t.along < 1 || t.along > 128) { error = "its size makes no sense"; return false; }
    const std::string s = FromLetters(h->StringOr("")); const size_t n = t.Count(); t.heights.reserve(n); int32_t last = 0; size_t at = 0;
    while (t.heights.size() < n) {
        uint32_t v; if (!Take(s, at, v)) { error = "heights are missing"; return false; } if (!v) { uint32_t same; if (!Take(s, at, same) || same >= n - t.heights.size()) { error = "its heights are damaged"; return false; } t.heights.insert(t.heights.end(), same + 1, last * kStep); continue; }
        last = (int32_t)((uint32_t)last + (v >> 1 ^ (0u - (v & 1)))); t.heights.push_back(last * kStep);
    }
    t.Measure(); *this = std::move(t); return true;
}

// ---------------------------------------------------------------- the mesh

namespace {
struct Entry { TerrainShape shape; Mesh4D mesh; bool ok = false, stale = true, drawn = false; fs::file_time_type time{}; };
std::map<std::string, std::unique_ptr<Entry>> all; std::string root;       // entries stay, since graphics cards remember their meshes
uint64_t NextVersion() { static std::atomic<uint64_t> v{ 1ull << 52 }; return ++v; }

// Brings the vertices of some places up to date, with the last one included.
void Move(Entry& e, int x0, int x1, int z0, int z1, int w0, int w1) {
    auto& t = e.shape; auto& m = e.mesh; const int n = t.across, l = t.along; auto h = [&](int x, int z, int w) { return t.heights[t.Index(x, z, w)]; };
    auto rise = [&](float a, float b, int cells, int of) { return (b - a) * of / cells; };
    for (int k = std::max(w0, 0); k <= std::min(w1, l); k++) for (int j = std::max(z0, 0); j <= std::min(z1, n); j++) for (int i = std::max(x0, 0); i <= std::min(x1, n); i++) {
        auto& v = m.verts[t.Index(i, j, k)]; const int a = std::max(i - 1, 0), b = std::min(i + 1, n), c = std::max(j - 1, 0), d = std::min(j + 1, n), f = std::max(k - 1, 0), g = std::min(k + 1, l);
        v.p = Vec4((float)i / n - 0.5f, h(i, j, k), (float)j / n - 0.5f, (float)k / l - 0.5f); v.n = Normalize(Vec4(-rise(h(a, j, k), h(b, j, k), b - a, n), 1, -rise(h(i, c, k), h(i, d, k), d - c, n), -rise(h(i, j, f), h(i, j, g), g - f, l)));
    }
    m.edges.clear(); auto line = [&](int count, auto at) { for (int i = 0; i < count; i++) { m.edges.push_back(m.verts[at(i)].p); m.edges.push_back(m.verts[at(i + 1)].p); } };
    for (int s = 0; s < 4; s++) { const int p = s & 1, q = s >> 1; line(n, [&](int i) { return t.Index(i, p * n, q * l); }); line(n, [&](int i) { return t.Index(p * n, i, q * l); }); line(l, [&](int i) { return t.Index(p * n, q * n, i); }); }
    float high = 0; for (float v : t.heights) high = std::max(high, std::fabs(v)); m.halfExtent = { 0.5f, high, 0.5f, 0.5f }; m.radius = std::sqrt(0.75f + high * high);
}
void Show(Entry& e, const std::string& name) {
    auto& t = e.shape; auto& m = e.mesh; m.name = Terrains::MeshOf(name); m.closed = false; m.ground = true; m.rest = &m; const int n = t.across, l = t.along; if (e.drawn) m.version = NextVersion(); e.drawn = true;       // a terrain that never changes keeps 0
    if (m.verts.size() != t.Count() || m.layers != l) {
        m.verts.assign(t.Count(), {}); m.layers = l; m.tets.clear(); m.tets.reserve((size_t)n * n * l * 24); static const int order[6][2] = { {1,2},{1,4},{2,1},{2,4},{4,1},{4,2} };
        for (int k = 0; k < l; k++) for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) { auto c = [&](int b) { return (uint32_t)t.Index(i + (b & 1), j + (b >> 1 & 1), k + (b >> 2 & 1)); }; for (auto& p : order) m.tets.insert(m.tets.end(), { c(0), c(p[0]), c(p[0] | p[1]), c(7) }); }
    }
    Move(e, 0, n, 0, n, 0, l);
}
fs::file_time_type TimeOf(const std::string& n) { std::error_code ec; auto t = fs::last_write_time(fs::u8path(Terrains::PathOf(n)), ec); return ec ? fs::file_time_type{} : t; }
void Load(const std::string& n, Entry& e) {
    e.stale = false; e.time = TimeOf(n); e.ok = false; std::string text, error; if (!ReadTextFile(Terrains::PathOf(n), text)) return;
    if (!(e.ok = e.shape.Load(text, error))) { LOG_ERROR("The terrain '%s' is damaged: %s", n.c_str(), error.c_str()); return; } Show(e, n);
}
Entry* Get(const std::string& n) {
    if (!Assets::SafeName(n)) return nullptr; if (root != Assets::Root()) { root = Assets::Root(); Terrains::Forget(); }
    auto& e = all[n]; if (!e) e = std::make_unique<Entry>(); if (e->stale) Load(n, *e); return e->ok ? e.get() : nullptr;
}
bool Add(const std::string& n, const TerrainShape& t) {
    std::error_code ec; if (!Assets::SafeName(n) || fs::exists(fs::u8path(Terrains::PathOf(n)), ec)) return false; fs::create_directories(fs::u8path(Terrains::PathOf(n)).parent_path(), ec);
    if (!WriteTextFile(Terrains::PathOf(n), t.Save())) return false; if (auto i = all.find(n); i != all.end()) i->second->stale = true; return true;
}
// Gentle bumps of about the size 1, from -1 to 1.
float Noise(float x, float y, float z) {
    auto spot = [](int a, int b, int c) { uint32_t h = (uint32_t)a * 374761393u + (uint32_t)b * 668265263u + (uint32_t)c * 2147483647u; h = (h ^ h >> 13) * 1274126177u; return (float)((h ^ h >> 16) & 0xffff) / 32767.5f - 1; };
    const float f[3] = { std::floor(x), std::floor(y), std::floor(z) }; float t[3] = { x - f[0], y - f[1], z - f[2] }; for (float& v : t) v = v * v * (3 - 2 * v); float r = 0;
    for (int i = 0; i < 8; i++) r += spot((int)f[0] + (i & 1), (int)f[1] + (i >> 1 & 1), (int)f[2] + (i >> 2)) * (i & 1 ? t[0] : 1 - t[0]) * (i & 2 ? t[1] : 1 - t[1]) * (i & 4 ? t[2] : 1 - t[2]); return r;
}
}

static const std::string kPrefix = "Terrain/";
bool Terrains::Is(const std::string& m) { return m.size() > kPrefix.size() && !m.compare(0, kPrefix.size(), kPrefix); }
std::string Terrains::NameOf(const std::string& m) { return Is(m) ? m.substr(kPrefix.size()) : ""; }
std::string Terrains::MeshOf(const std::string& n) { return kPrefix + n; }
std::vector<std::string> Terrains::List() { return Assets::List("terrains", { ".terrain4d" }, false); }
std::string Terrains::PathOf(const std::string& n) { return Assets::Root() + "/terrains/" + n + ".terrain4d"; }
TerrainShape* Terrains::Find(const std::string& n) { auto* e = Get(n); return e ? &e->shape : nullptr; }
const Mesh4D* Terrains::Mesh(const std::string& n) { auto* e = Get(n); return e ? &e->mesh : nullptr; }
bool Terrains::Create(const std::string& n, int across, int along, int start) {
    TerrainShape t; t.across = std::clamp(across, 2, 256); t.along = std::clamp(along, 1, 128); t.heights.assign(t.Count(), 0);
    if (start == Hills) for (int k = 0; k <= t.along; k++) for (int j = 0; j <= t.across; j++) for (int i = 0; i <= t.across; i++) t.heights[t.Index(i, j, k)] = TerrainHeight((float)i / t.across - 0.5f, (float)j / t.across - 0.5f, (float)k / t.along - 0.5f);
    return Add(n, t);
}
bool Terrains::Copy(const std::string& from, const std::string& to) { auto* t = Find(from); return t && Add(to, *t); }
bool Terrains::Write(const std::string& n) { auto* e = Get(n); if (!e) return false; if (!WriteTextFile(PathOf(n), e->shape.Save())) { LOG_ERROR("Could not write the terrain '%s'", n.c_str()); return false; } e->time = TimeOf(n); return true; }
bool Terrains::SetText(const std::string& n, const std::string& text) { auto* e = Get(n); std::string error; if (!e || !e->shape.Load(text, error)) return false; Show(*e, n); return true; }
void Terrains::Forget() { for (auto& e : all) e.second->stale = true; }
void Terrains::Refresh() { for (auto& e : all) if (!e.second->stale && TimeOf(e.first) != e.second->time) e.second->stale = true; }

bool Terrains::Paint(const std::string& name, const Vec4& at, const Vec4& size, const TerrainBrush& b, float dt, float level) {
    auto* e = Get(name); if (!e || dt <= 0) return false; auto& t = e->shape; const int n = t.across, l = t.along; const Vec4 s(std::max(std::fabs(size.x), 1e-3f), std::max(std::fabs(size.y), 1e-3f), std::max(std::fabs(size.z), 1e-3f), std::max(std::fabs(size.w), 1e-3f));
    const float rx = std::max(b.size, s.x / n) / s.x, rz = std::max(b.size, s.z / n) / s.z, rw = std::max(b.reach, s.w / l) / s.w;        // a brush always meets a few places of the grid
    auto range = [](float middle, float reach, int cells, int& from, int& to) { from = std::max((int)std::ceil((middle - reach + 0.5f) * cells), 0); to = std::min((int)std::floor((middle + reach + 0.5f) * cells), cells); return from <= to; };
    int x0, x1, z0, z1, w0 = 0, w1 = l; if (!range(at.x, rx, n, x0, x1) || !range(at.z, rz, n, z0, z1) || (!b.everyW && !range(at.w, rw, l, w0, w1))) return false;
    const float part = 1 - std::exp(-b.strength * dt), up = b.strength * dt / s.y * (size.y < 0 ? -1 : 1), bump = std::max(b.size / 3, 1e-3f); bool any = false;
    std::vector<float> was; const int nx = x1 - x0 + 3, nz = z1 - z0 + 3; if (b.kind == TerrainBrush::Smooth) {       // as it was before, with what is around it
        was.resize((size_t)nx * nz * (w1 - w0 + 3)); size_t q = 0; for (int k = w0 - 1; k <= w1 + 1; k++) for (int j = z0 - 1; j <= z1 + 1; j++) for (int i = x0 - 1; i <= x1 + 1; i++) was[q++] = t.heights[t.Index(std::clamp(i, 0, n), std::clamp(j, 0, n), std::clamp(k, 0, l))]; }
    for (int k = w0; k <= w1; k++) for (int j = z0; j <= z1; j++) for (int i = x0; i <= x1; i++) {
        const float x = (float)i / n - 0.5f, z = (float)j / n - 0.5f, w = (float)k / l - 0.5f, dx = (x - at.x) / rx, dz = (z - at.z) / rz, dw = b.everyW ? 0 : (w - at.w) / rw, d = dx * dx + dz * dz + dw * dw; if (d >= 1) continue;
        float f = 1 - std::sqrt(d); f = f * f * (3 - 2 * f); float& h = t.heights[t.Index(i, j, k)]; const float old = h;
        if (b.kind == TerrainBrush::Raise) h += up * f; else if (b.kind == TerrainBrush::Lower) h -= up * f; else if (b.kind == TerrainBrush::Flatten) h += (level - h) * (part * f);
        else if (b.kind == TerrainBrush::Roughen) h += up * f * Noise(x * s.x / bump, z * s.z / bump, b.everyW ? 0 : w * s.w / bump);
        else { const size_t q = (size_t)(i - x0 + 1) + (size_t)nx * ((j - z0 + 1) + (size_t)nz * (k - w0 + 1)), y = (size_t)nx * nz; h += ((was[q - 1] + was[q + 1] + was[q - nx] + was[q + nx] + was[q - y] + was[q + y]) / 6 - h) * (part * f); }
        h = std::clamp(h, -100.0f, 100.0f); any |= h != old;
    }
    if (!any) return false; t.Measure(); e->mesh.version = NextVersion(); Move(*e, x0 - 1, x1 + 1, z0 - 1, z1 + 1, w0 - 1, w1 + 1); return true;
}
