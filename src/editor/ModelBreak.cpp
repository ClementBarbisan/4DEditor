#include "ModelBreak.h"
#include "ModelImport.h"
#include "ObjectTools.h"
#include "../engine/Destruction.h"
#include "../engine/Animation.h"
#include "../engine/Assets.h"
#include "../engine/Components.h"
#include "../engine/Cutting.h"
#include "../engine/Hull.h"
#include "../engine/Prefabs.h"
#include "../engine/Scene.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <functional>
#include <map>
#include <random>
#include <set>

namespace fs = std::filesystem;
namespace {
using namespace Cutting;
// The new surface where a plane of a piece goes through a small part of the inside. The three directions u span the plane.
void Lid(const Prism4& c, const std::vector<HalfSpace>& planes, size_t which, const Vec4 (&u)[3], bool mapped, int look, std::vector<Bit>& to) {
    std::vector<Solid3> parts; Section(c, planes[which], parts);
    for (auto& s : parts) { if (mapped) for (auto& v : s.v) v.t = { Dot(v.p, u[0]), Dot(v.p, u[1]), 0, 1 }; if (Within(s, planes, which)) Divide(s, look, to); }
}
struct Box4 { Vec4 lo{ 1e9f, 1e9f, 1e9f, 1e9f }, hi{ -1e9f, -1e9f, -1e9f, -1e9f }; void Add(const Vec4& p) { for (int a = 0; a < 4; a++) { lo[a] = std::min(lo[a], p[a]); hi[a] = std::max(hi[a], p[a]); } } Vec4 Middle() const { return (lo + hi) * 0.5f; } };
Box4 Around(const std::vector<Bit>& s) { Box4 b; for (auto& t : s) for (auto& c : t.c) b.Add(c.p); return b; }
// What hangs together, as separate parts. Shells that overlap, such as the boards of a crate, count as together.
std::vector<std::vector<Bit>> Apart(const std::vector<Bit>& s) {
    std::vector<uint32_t> up; auto top = [&](uint32_t i) { while (up[i] != i) i = up[i] = up[up[i]]; return i; }; std::map<std::array<int, 4>, uint32_t> known; std::vector<uint32_t> first(s.size());
    for (size_t t = 0; t < s.size(); t++) for (int k = 0; k < 4; k++) { const Vec4& p = s[t].c[k].p; auto f = known.emplace(std::array<int, 4>{ (int)std::lround(p.x * 5e3f), (int)std::lround(p.y * 5e3f), (int)std::lround(p.z * 5e3f), (int)std::lround(p.w * 5e3f) }, (uint32_t)up.size()); if (f.second) up.push_back(f.first->second); if (!k) first[t] = f.first->second; else up[top(f.first->second)] = top(first[t]); }
    std::map<uint32_t, Box4> boxes; for (size_t t = 0; t < s.size(); t++) for (auto& c : s[t].c) boxes[top(first[t])].Add(c.p);
    for (bool more = true; more && boxes.size() > 1;) { more = false; for (auto a = boxes.begin(); a != boxes.end(); ++a) for (auto b = std::next(a); b != boxes.end();) { bool touch = true; for (int k = 0; k < 4; k++) touch &= a->second.lo[k] < b->second.hi[k] + 1e-3f && b->second.lo[k] < a->second.hi[k] + 1e-3f; if (!touch) { ++b; continue; } up[top(b->first)] = top(a->first); a->second.Add(b->second.lo); a->second.Add(b->second.hi); b = boxes.erase(b); more = true; } }
    if (boxes.size() < 2) return { s }; std::map<uint32_t, std::vector<Bit>> r; for (size_t t = 0; t < s.size(); t++) r[top(first[t])].push_back(s[t]); std::vector<std::vector<Bit>> all; for (auto& p : r) all.push_back(std::move(p.second)); return all;
}
}
double SolidVolume(const Model& m) { std::vector<Bit> s; for (size_t t = 0; t + 3 < m.solidTets.size(); t += 4) s.push_back({ { m.solid[m.solidTets[t]], m.solid[m.solidTets[t + 1]], m.solid[m.solidTets[t + 2]], m.solid[m.solidTets[t + 3]] }, 0 }); return Volume(s); }

std::vector<Model> BreakModel(const Model& original, const BreakOptions& o, std::vector<float>& volumes) {
    volumes.clear(); if (original.triangles.empty()) return {}; Model whole = original; if (const size_t n = whole.triangles.size() / 3; n > 400) whole.steps = n > 3000 ? 2 : 4; const bool body = whole.shape == Model::Body && whole.cores.size() == whole.points.size(), mapped = !whole.uvs.empty(); const int inside = (int)whole.materials.size(), want = std::clamp(o.pieces, 2, 200);
    // The inside. Points at the same place become one, so that it is found also where a model has seams.
    const Filling fill = Fill(whole); const auto runs = whole.Stations(); std::vector<Cell5> cells; std::vector<Prism4> blocks; std::vector<Bit> surface;
    for (auto& run : runs) for (size_t k = 0; k + 1 < run.size(); k++) for (auto& t : fill.tets) {
        Vec4 a[4], b[4]; for (int i = 0; i < 4; i++) { const auto& c = fill.points[t[i]]; a[i] = Model::Lift(run[k], c.p, c.core, c.reach); b[i] = Model::Lift(run[k + 1], c.p, c.core, c.reach); }
        blocks.push_back({ { a[0], a[1], a[2], a[3], b[0], b[1], b[2], b[3] } }); cells.push_back({ { a[0], a[1], a[2], a[3], b[3] } }); cells.push_back({ { a[0], a[1], a[2], b[2], b[3] } }); cells.push_back({ { a[0], a[1], b[1], b[2], b[3] } }); cells.push_back({ { a[0], b[0], b[1], b[2], b[3] } });
    }
    { Model bare = whole; bare.skeleton.clips.clear(); bare.weights.clear(); bare.hulls.clear(); bare.grid = 0; bare.depth.clear(); for (int l = 0; l < inside; l++) { const Mesh4D m = bare.Build(l); for (size_t t = 0; t < m.tets.size(); t += 4) surface.push_back({ { m.verts[m.tets[t]], m.verts[m.tets[t + 1]], m.verts[m.tets[t + 2]], m.verts[m.tets[t + 3]] }, l }); } }
    if (whole.shape == Model::Straight) for (int end = 0; end < 2; end++) for (auto& t : fill.tets) { Bit x; x.look = 0; for (int i = 0; i < 4; i++) { x.c[i].p = Model::Lift(end ? runs[0].back() : runs[0].front(), fill.points[t[i]].p, {}, 1); x.c[i].n = Axis(3) * (end ? 1.0f : -1.0f); } surface.push_back(x); }

    // Around which places the pieces form: anywhere in the four dimensions, and far from each other.
    std::mt19937 random((unsigned)o.pattern * 7919u + 17u); auto any = [&] { return (random() >> 8) / 16777216.0f; }; Vec4 stretch; for (int a = 0; a < 4; a++) stretch[a] = std::max(std::fabs(o.scale[a]), 1e-3f); if (whole.Moves()) stretch.w *= 0.4f;     // a figure breaks rather between its bones
    std::vector<double> sum; double total = 0; for (auto& c : cells) { Vec4 e[4]; for (int i = 0; i < 4; i++) e[i] = c.p[i + 1] - c.p[0]; Bit b; b.c[0].p = {}; for (int i = 0; i < 3; i++) b.c[i + 1].p = e[i]; total += std::fabs(Dot(Across(b), e[3])); sum.push_back(total); }
    std::vector<double> skin; double area = 0; for (auto& b : surface) { area += Length(Across(b)); skin.push_back(area); } if (skin.empty() || !(area > 0)) return {}; std::vector<Vec4> seeds;
    while ((int)seeds.size() < want) {
        Vec4 best; float most = -1; for (int c = 0; c < 6; c++) {
            float w[5], all = 0; for (float& x : w) all += x = -std::log(1 - any() * 0.9999f); Vec4 p; if (c % 2 && total > 0) { const size_t i = std::min((size_t)(std::lower_bound(sum.begin(), sum.end(), any() * total) - sum.begin()), sum.size() - 1); for (int k = 0; k < 5; k++) p += cells[i].p[k] * (w[k] / all); } else { const size_t i = std::min((size_t)(std::lower_bound(skin.begin(), skin.end(), any() * area) - skin.begin()), skin.size() - 1); for (int k = 0; k < 4; k++) p += surface[i].c[k].p * (w[k] / (all - w[4])); }
            float d = 1e9f; for (auto& s : seeds) d = std::min(d, Length((p - s) * stretch)); if (d > most) { most = d; best = p; }
        }
        seeds.push_back(best);
    }
    std::vector<std::vector<std::vector<Bit>>> made(seeds.size()); Shared(seeds.size(), [&](size_t i) {
        std::vector<HalfSpace> planes; std::vector<size_t> order; for (size_t k = 0; k < seeds.size(); k++) if (k != i) order.push_back(k); std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return Length((seeds[a] - seeds[i]) * stretch) < Length((seeds[b] - seeds[i]) * stretch); });
        for (size_t k : order) { const Vec4 way = (seeds[k] - seeds[i]) * stretch * stretch; if (Dot(way, way) < 1e-14f) continue; const Vec4 n = Normalize(way), m = (seeds[i] + seeds[k]) * 0.5f; planes.push_back({ n, Side(m, n, 0) }); }
        std::vector<Bit> piece; std::vector<Prism4> near2 = blocks;
        for (auto& b : surface) { bool all = true, none = false; for (auto& p : planes) { int out = 0; for (auto& c : b.c) out += Side(c.p, p.n, p.d) > 0; all &= !out; if (none = out == 4; none) break; } if (none) continue; if (all) { piece.push_back(b); continue; } Solid3 x = Whole(b); if (Within(x, planes)) Divide(x, b.look, piece); }
        for (auto& p : planes) near2.erase(std::remove_if(near2.begin(), near2.end(), [&](const Prism4& c) { for (auto& q : c.p) if (Side(q, p.n, p.d) <= 0) return false; return true; }), near2.end());
        for (size_t w = 0; w < planes.size(); w++) {
            const HalfSpace& p = planes[w]; Vec4 u[3]; int found = 0; for (int a = 0; a < 4 && found < 3; a++) { Vec4 v = Axis(a) - p.n * p.n[a]; for (int k = 0; k < found; k++) v -= u[k] * Dot(v, u[k]); if (Dot(v, v) > 0.02f) u[found++] = Normalize(v); }
            for (auto& c : near2) Lid(c, planes, w, u, mapped, inside, piece);
        }
        piece.erase(std::remove_if(piece.begin(), piece.end(), [](const Bit& b) { return Length(Across(b)) < 1e-10f; }), piece.end()); if (!piece.empty()) made[i] = Apart(piece); });
    std::vector<std::vector<Bit>> parts; std::vector<double> size; double full = 0; for (auto& m : made) for (auto& p : m) { size.push_back(std::fabs(Volume(p))); full += size.back(); parts.push_back(std::move(p)); }
    // Crumbs go with their neighbour, and there are not many more pieces than asked for.
    while (parts.size() > 1) {
        const size_t s = std::min_element(size.begin(), size.end()) - size.begin(); if (size[s] > full * 0.04 / want && parts.size() <= (size_t)want * 3 / 2) break; if (full <= 0 && parts.size() <= (size_t)want) break;
        const Vec4 m = Around(parts[s]).Middle(); size_t near2 = s ? 0 : 1; float least = 1e30f; for (size_t i = 0; i < parts.size(); i++) if (i != s) if (const float d = Length((Around(parts[i]).Middle() - m) * stretch); d < least) { least = d; near2 = i; } parts[near2].insert(parts[near2].end(), parts[s].begin(), parts[s].end()); size[near2] += size[s]; parts.erase(parts.begin() + s); size.erase(size.begin() + s);
    }

    std::vector<Model> r; Model::Look in; in.name = "Inside"; in.color = o.inside; in.roughness = 0.9f;
    for (size_t i = 0; i < parts.size(); i++) {
        Model m; m.source = whole.source; m.shape = whole.shape; m.thickness = whole.thickness; m.twist = whole.twist; m.materials = whole.materials; m.materials.push_back(in); const Box4 box = Around(parts[i]); m.pivot = box.Middle(); m.shell = Shell(parts[i]);
        std::map<std::array<int, 12>, uint32_t> known; for (auto& t : parts[i]) { for (auto& c : t.c) { const Vec4 n = Dot(c.n, c.n) > 1e-12f ? Normalize(c.n) : Axis(1); std::array<int, 12> key{}; for (int a = 0; a < 4; a++) { key[a] = (int)std::lround(c.p[a] * 1e5f); key[4 + a] = (int)std::lround(n[a] * 200); key[8 + a] = (int)std::lround(std::clamp(c.t[a], -1e4f, 1e4f) * 1e4f); } auto f = known.emplace(key, (uint32_t)m.solid.size()); if (f.second) m.solid.push_back({ c.p, n, c.t }); m.solidTets.push_back(f.first->second); } m.looks.push_back(t.look); }
        if (whole.Moves()) {        // the bone that moves most of it
            std::map<int, float> share; auto count = [&](size_t p) { for (int k = 0; k < 4; k++) if (whole.weights[p].part[k] > 0) share[whole.skeleton.joints[whole.weights[p].joint[k]].bone] += whole.weights[p].part[k]; }; size_t best = 0; for (size_t p = 0; p < whole.points.size(); p++) { const Vec4 q = whole.points[p]; bool here = true; for (int a = 0; a < 3; a++) here &= q[a] > box.lo[a] - 1e-4f && q[a] < box.hi[a] + 1e-4f; if (here) count(p); if (Length(q - m.pivot) < Length(whole.points[best] - m.pivot)) best = p; }
            if (share.empty()) count(best); float most = 0; for (auto& s : share) if (s.second > most) { most = s.second; m.bone = s.first; }
        }
        volumes.push_back((float)size[i]); r.push_back(std::move(m));
    }
    return r;
}

Model BoxModel() {
    Model m; m.source = "Tesseract"; m.shape = Model::Straight; m.thickness = 1; m.materials.emplace_back(); for (int i = 0; i < 8; i++) m.points.push_back({ i & 1 ? 0.5f : -0.5f, i & 2 ? 0.5f : -0.5f, i & 4 ? 0.5f : -0.5f, 0 });
    for (auto& q : { std::array<uint32_t, 4>{ 0, 4, 6, 2 }, { 1, 3, 7, 5 }, { 0, 1, 5, 4 }, { 2, 6, 7, 3 }, { 0, 2, 3, 1 }, { 4, 5, 7, 6 } }) m.triangles.insert(m.triangles.end(), { q[0], q[1], q[2], q[0], q[2], q[3] }); m.looks.assign(12, 0); MakeModelGrid(m, 12); return m;
}
bool CanBreak(const std::string& mesh) { return mesh == "Tesseract" || Models::Find(mesh); }

bool BakePieces(const std::string& mesh, const BreakOptions& o, std::string& prefab, std::string& notes, std::string& error) {
    const std::string name = mesh.substr(0, mesh.find('#')); const Model* found = name == "Tesseract" ? nullptr : Models::Find(name); if (!found && name != "Tesseract") { error = "there is no 3D model '" + name + "'"; return false; } const Model whole = found ? *found : BoxModel();
    std::vector<float> volumes; const auto parts = BreakModel(whole, o, volumes); if (parts.size() < 2) { error = "it is empty, or already a piece"; return false; }
    // Boxes are used in many sizes, and each looks best with pieces of its own.
    const std::string base = prefab.empty() ? name + " Pieces" : prefab, folder = Assets::Root() + "/models/" + base; std::error_code ec; fs::create_directories(fs::u8path(folder), ec);
    for (size_t i = parts.size() + 1; fs::exists(fs::u8path(folder + "/Piece " + std::to_string(i) + ".model4d"), ec); i++) fs::remove(fs::u8path(folder + "/Piece " + std::to_string(i) + ".model4d"), ec);
    for (size_t i = 0; i < parts.size(); i++) if (!Models::Write(base + "/Piece " + std::to_string(i + 1), parts[i], error)) return false;
    double full = 0; for (float v : volumes) full += v; Scene s; auto* top = s.Create(base.substr(base.rfind('/') + 1)); int parts4 = 0;
    for (size_t i = 0; i < parts.size(); i++) {
        const std::string piece = base + "/Piece " + std::to_string(i + 1); auto* g = Models::Place(s, piece, top, true); if (!g) continue; g->transform.position = parts[i].pivot; if (auto* c = g->Get<Collider>()) c->shape = Collider::For(g->Get<MeshRenderer>()->mesh);
        g->Add<Rigidbody>()->mass = std::max((float)(full > 0 ? o.weight * volumes[i] / full : o.weight / parts.size()), 0.01f); if (auto* m = GetMesh(g->Get<MeshRenderer>()->mesh)) parts4 += (int)m->pieces.size();
    }
    if ((int)top->children.size() < 2) { error = "its pieces have no volume"; return false; } Json j = Scene::SaveObject(*top); if (!Prefabs::Write(base, j, error)) return false; prefab = base;
    notes = std::to_string(top->children.size()) + " pieces with " + std::to_string(parts4) + " collision parts"; return true;
}

bool MakeBreakable(const std::string& model, const std::string& pieces, std::string& prefab, std::string& error) {
    prefab = model + " Breakable"; if (Prefabs::Find(prefab)) return true; Scene s; auto* o = Models::Place(s, model, nullptr, true); if (!o) { error = "there is no 3D model '" + model + "'"; return false; }
    o->name = prefab.substr(prefab.rfind('/') + 1); o->Get<Collider>()->shape = Collider::For(o->Get<MeshRenderer>()->mesh); o->Add<Destructible>()->pieces = pieces; return Prefabs::Write(prefab, Scene::SaveObject(*o), error);
}
std::string WholeOf(const GameObject& o) {
    auto* d = o.Get<Destructible>(); if (!d || o.children.empty() || !Destructible::Holds(*o.children[0])) return ""; const std::string end = " Pieces"; const std::string& p = d->pieces;
    if (p.size() <= end.size() || p.compare(p.size() - end.size(), end.size(), end)) return ""; const std::string model = p.substr(0, p.size() - end.size()); return Models::Find(model) ? model : "";
}
GameObject* MakeWhole(Scene& scene, GameObject& o) {
    const std::string model = WholeOf(o); auto* g = model.empty() ? nullptr : Models::Place(scene, model, o.parent, true); if (!g) return nullptr;
    g->name = o.name == model.substr(model.rfind('/') + 1) + " Pieces" ? g->name : o.name; g->transform = o.transform; g->active = o.active; g->tag = o.tag; g->whole = o.whole; g->wholeFrom = o.wholeFrom; g->wholeTo = o.wholeTo;
    for (auto& c : o.components) if (!dynamic_cast<MeshRenderer*>(c.get()) && !dynamic_cast<Animator*>(c.get())) { Component* to = nullptr; for (auto& x : g->components) if (!strcmp(x->TypeName(), c->TypeName())) to = x.get(); if (!to) to = g->Add(std::string(c->TypeName())); if (to) { to->enabled = c->enabled; ObjectTools::Change(*to, ObjectTools::FieldsOf(*to), ObjectTools::FieldsOf(*c)); } }
    g->Get<Collider>()->shape = Collider::For(g->Get<MeshRenderer>()->mesh); g->Get<Collider>()->size = { 1, 1, 1, 1 }; scene.Destroy(o); scene.FlushDestroyed(); return g;
}
