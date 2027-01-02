// Shaping terrains in the Scene view.
#define IMGUI_DEFINE_MATH_OPERATORS
#include "Editor.h"
#include "../engine/Log.h"
#include "../engine/Terrain.h"
#include "Icons.h"
#include "imgui_internal.h"
#include <algorithm>
#include <cmath>
#include <filesystem>

static MeshRenderer* GroundOf(GameObject* o) { auto* r = o ? o->Get<MeshRenderer>() : nullptr; return r && (r->mesh == "Terrain" || Terrains::Is(r->mesh)) ? r : nullptr; }
static std::string FreeName(std::string wanted) {
    while (!wanted.empty() && (std::isdigit((unsigned char)wanted.back()) || wanted.back() == ' ')) wanted.pop_back(); if (wanted.empty()) wanted = "Terrain"; std::error_code ec;
    for (int i = 1;; i++) { const std::string n = wanted + " " + std::to_string(i); if (!std::filesystem::exists(std::filesystem::u8path(Terrains::PathOf(n)), ec)) return n; }
}

GameObject* Editor::AddTerrain(const std::string& name, GameObject* parent) {
    if (!Terrains::Find(name)) { LOG_ERROR("The terrain '%s' could not be used", name.c_str()); return nullptr; } const size_t cut = name.rfind('/'); auto* o = Spawn(cut == std::string::npos ? name : name.substr(cut + 1), parent); if (!parent) o->transform.position.y = 0;
    auto* r = o->Add<MeshRenderer>(); r->mesh = Terrains::MeshOf(name); r->color = { 0.36f, 0.52f, 0.28f, 1 }; o->Add<Collider>()->shape = Collider::Terrain; o->transform.scale = { 60, 5, 60, 60 }; return o;
}
GameObject* Editor::NewTerrain(int start, int across, GameObject* parent) {
    const std::string n = FreeName("Terrain"); if (!Terrains::Create(n, across, 32, start)) { LOG_ERROR("Could not write %s", Terrains::PathOf(n).c_str()); return nullptr; } tool = Tool::Sculpt; return AddTerrain(n, parent);
}
// Its own file, so that shaping it changes no other object.
void Editor::OwnTerrain(GameObject& o) {
    auto* r = GroundOf(&o); if (!r) return; CommitTerrain(); const std::string old = Terrains::NameOf(r->mesh), n = FreeName(old.empty() ? "Terrain" : old);
    if (!(old.empty() ? Terrains::Create(n, 64, 32, Terrains::Hills) : Terrains::Copy(old, n))) { LOG_ERROR("Could not write %s", Terrains::PathOf(n).c_str()); return; } r->mesh = Terrains::MeshOf(n); tool = Tool::Sculpt; Changed();
}
void Editor::CommitTerrain() {
    if (terrainDirty.empty()) return; const std::string mesh = std::move(terrainDirty); terrainDirty.clear(); auto* t = Terrains::Find(Terrains::NameOf(mesh)); if (!t) return;
    if (dirty) CommitUndo(); Step s; s.terrain = mesh; s.text = std::move(terrainBefore); undo.push_back(std::move(s)); redo.clear(); if (undo.size() > 200) undo.erase(undo.begin()); Terrains::Write(Terrains::NameOf(mesh));
}
void Editor::SwapTerrain(Step& s) { const std::string n = Terrains::NameOf(s.terrain); auto* t = Terrains::Find(n); if (!t) return; std::string now = t->Save(); if (!Terrains::SetText(n, s.text)) return; Terrains::Write(n); s.text = std::move(now); }

void Editor::SculptBar() {
    const float em = ImGui::GetFontSize(); auto& b = sculpt.brush; ImGui::SetCursorPosX(ImGui::GetCursorPosX() + em * 0.4f); ImGui::BeginDisabled(play != Play::Stopped);
    static const char* const names[] = { "Raise", "Lower", "Smooth", "Flatten", "Roughen" }; static const char* const tips[] = { "Lifts the ground. Hold Shift to lower it, Ctrl to smooth it.", "Pushes the ground down. Hold Shift to lift it, Ctrl to smooth it.", "Evens out steps and peaks, along W too", "Brings the ground to the height where you start to drag", "Adds small bumps" };
    for (int i = 0; i < 5; i++) { if (i) ImGui::SameLine(0, 4); const bool on = b.kind == i; if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive)); if (ImGui::Button(names[i])) b.kind = i; if (on) ImGui::PopStyleColor(); ImGui::SetItemTooltip("%s", tips[i]); }
    ImGui::SameLine(0, 12); ImGui::SetNextItemWidth(em * 6); ImGui::DragFloat("##size", &b.size, 0.05f, 0.1f, 500, "Size %.1f", ImGuiSliderFlags_AlwaysClamp); ImGui::SetItemTooltip("How far the brush reaches along X and Z. Ctrl and the mouse wheel change it too.");
    ImGui::SameLine(); ImGui::SetNextItemWidth(em * 7); ImGui::DragFloat("##strength", &b.strength, 0.05f, 0.05f, 200, "Strength %.1f", ImGuiSliderFlags_AlwaysClamp); ImGui::SetItemTooltip("How quickly it works. Raising: units per second.");
    ImGui::SameLine(); ImGui::BeginDisabled(b.everyW); ImGui::SetNextItemWidth(em * 7); ImGui::DragFloat("##reach", &b.reach, 0.05f, 0.1f, 500, "Along W %.1f", ImGuiSliderFlags_AlwaysClamp); ImGui::EndDisabled(); ImGui::SetItemTooltip("How far it reaches along W from the slice that you see. Beyond that the ground stays as it is, so a hill ends when you travel along W.");
    ImGui::SameLine(); ImGui::Checkbox("Every W", &b.everyW); ImGui::SetItemTooltip("Shapes the ground alike in all slices, from one end of W to the other"); ImGui::EndDisabled();
    GameObject* o = Primary(); auto* r = GroundOf(o); ImGui::SameLine(0, 12); ImGui::BeginDisabled(play != Play::Stopped);
    if (r && r->mesh == "Terrain") { if (ImGui::Button("Make It Editable")) OwnTerrain(*o); ImGui::SetItemTooltip("The built-in terrain is a formula. This makes a file with the same hills for this object, which can be shaped."); }
    else if (r) { int users = 0; scene.ForEach([&](GameObject& g) { auto* q = g.Get<MeshRenderer>(); users += q && q->mesh == r->mesh; }); if (users > 1) { if (ImGui::Button("Make Its Own")) OwnTerrain(*o); ImGui::SetItemTooltip("%d objects show this terrain, and all of them change together. This gives the selected one its own copy.", users); } else ImGui::TextDisabled("%s", Terrains::NameOf(r->mesh).c_str()); }
    else { bool any = false; scene.ForEach([&](GameObject& g) { any |= GroundOf(&g) != nullptr; }); if (any) ImGui::TextDisabled("Click a terrain"); else if (ImGui::Button(ICON_ADD " New Terrain")) { if (auto* made = NewTerrain(Terrains::Flat, 64, nullptr)) { Select(made->id); Changed(); } } }
    ImGui::EndDisabled();
}

// Returns whether the mouse is over a terrain, so that a click selects nothing else.
bool Editor::Sculpt(const Camera4& cam, ImVec2 pos, ImVec2 size, bool hovered, float dt) {
    const bool down = ImGui::IsMouseDown(ImGuiMouseButton_Left); if (sculpt.active && !down) { sculpt.active = false; CommitTerrain(); } if (tool != Tool::Sculpt || play != Play::Stopped || (!hovered && !sculpt.active) || flying) return false;
    const ImVec2 m = ImGui::GetMousePos(); const float f = size.y / 2 / std::tan(cam.fovY / 2); const Vec4 way = Normalize(cam.basis * Vec4((m.x - pos.x - size.x / 2) / f, -(m.y - pos.y - size.y / 2) / f, 1, 0));
    GameObject* o = Primary(); RayHit h; if (sculpt.active) o = scene.Find(sculpt.object);
    if (GroundOf(o)) { if (!RaycastTerrain(*o, cam.pos, way, 2000, h)) return sculpt.active; }
    else { o = nullptr; scene.ForEach([&](GameObject& g) { RayHit x; if (GroundOf(&g) && g.IsActiveInHierarchy() && RaycastTerrain(g, cam.pos, way, o ? h.distance : 2000, x)) { h = x; o = &g; } }); if (!o) return false; if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) { Select(o->id); return true; } }
    auto* r = GroundOf(o); const std::string name = Terrains::NameOf(r->mesh); auto* t = name.empty() ? nullptr : Terrains::Find(name); const Affine4 world = o->World(); Vec4 s; for (int i = 0; i < 4; i++) s[i] = std::max(Length(world.m.Col(i)), 1e-4f);
    auto unit = [&](const Vec4& p) { const Vec4 l = p - world.t; return Vec4(l.x / s.x, l.y / s.y, l.z / s.z, l.w / s.w); }; const Vec4 at = unit(h.point); const ImGuiIO& io = ImGui::GetIO(); TerrainBrush b = sculpt.brush;
    if (io.KeyCtrl) b.kind = TerrainBrush::Smooth; else if (io.KeyShift && b.kind <= TerrainBrush::Lower) b.kind ^= 1;
    if (t && hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) { CommitTerrain(); sculpt.active = true; sculpt.object = o->id; sculpt.level = at.y; terrainBefore = t->Save(); }
    if (t && sculpt.active && Terrains::Paint(name, at, s, b, std::min(dt, 0.05f), sculpt.level)) terrainDirty = r->mesh;
    // The brush, lying on the ground.
    ImDrawList* dl = ImGui::GetWindowDrawList(); auto level = [&](Vec4 v) { v.y = 0; return v; }; const Vec4 right = level(cam.basis.Col(0)), ahead = level(cam.basis.Col(2)), up = level(cam.basis.Col(1)), on = Dot(ahead, ahead) > Dot(up, up) ? ahead : up;
    const ImU32 color = !t ? IM_COL32(170, 170, 170, 220) : b.kind == TerrainBrush::Lower ? IM_COL32(255, 140, 90, 255) : b.kind == TerrainBrush::Raise ? IM_COL32(140, 230, 130, 255) : IM_COL32(120, 200, 255, 255);
    for (float part : { 1.0f, 0.5f }) {
        ImVec2 last; bool was = false; for (int i = 0; i <= 64; i++) {
            const float a = i * 2 * kPi / 64; Vec4 d = Normalize(right) * std::cos(a) + Normalize(on) * std::sin(a); const float l = std::sqrt((d.x * d.x + d.z * d.z) / (b.size * b.size) + (b.everyW ? 0 : d.w * d.w / (b.reach * b.reach))); d = d * (part / std::max(l, 1e-3f));
            Vec4 u = unit(h.point + d); const float x = std::clamp(u.x, -0.5f, 0.5f), z = std::clamp(u.z, -0.5f, 0.5f), w = std::clamp(u.w, -0.5f, 0.5f); const Vec4 p = world.t + Vec4(x * s.x, (t ? t->At(x, z, w) : TerrainHeight(x, z, w)) * s.y, z * s.z, w * s.w), v = cam.ToView(p);
            const bool seen = v.z > cam.nearZ; const ImVec2 q = seen ? ImVec2(pos.x + size.x / 2 + v.x / v.z * f, pos.y + size.y / 2 - v.y / v.z * f) : ImVec2(); if (seen && was) { dl->AddLine(last, q, IM_COL32(0, 0, 0, 130), part == 1 ? 4.0f : 2.0f); dl->AddLine(last, q, color, part == 1 ? 2.0f : 1.0f); } last = q; was = seen;
        }
    }
    if (!t && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) LOG_WARN("This is the built-in terrain. Use Make It Editable above the Scene view first."); return true;
}
