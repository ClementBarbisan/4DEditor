// The Humanoid window: gives a figure bones, or says which of its bones are which part of the body, and tries out movements.
#include "Editor.h"
#include "Icons.h"
#include "ModelImport.h"
#include "Platform.h"
#include "../engine/Components.h"
#include "../engine/Log.h"
#include <algorithm>
#include <imgui.h>

void Editor::OpenRig(const std::string& name) {
    auto* m = Models::Find(name); if (!m) return; rig = {}; rig.name = name; rig.model = *m; rig.open = true; rig.bones = m->Moves(); rig.turned = false;
    if (rig.bones) { if (Human::Is(m->skeleton)) { const Human::Rig r(m->skeleton); rig.turned = (m->skeleton.place.m * r.axes.Col(2)).z > 0; } } else if (!GuessJoints(rig.model, false, rig.joints, rig.problem)) for (auto& j : rig.joints) j = {}; else rig.guessed = true;
}
// Before a movement can be shown, the figure needs its bones and points that follow them.
bool Editor::PrepareRig() {
    if (!rig.dirty) return rig.problem.empty(); rig.dirty = false; Human::Forget(); if (rig.bones) { rig.problem = Human::Problem(rig.model.skeleton); return rig.problem.empty(); } rig.problem.clear(); if (!rig.guessed) { rig.problem = "The joints have not been found yet."; return false; } return MakeRig(rig.model, rig.joints, rig.problem);
}
bool Editor::ApplyRig() {
    rig.dirty = true; if (!PrepareRig()) return false; if (!Models::Write(rig.name, rig.model, rig.problem)) return false;
    // Figures that are in the scene already can move now.
    if (play == Play::Stopped) { bool any = false; scene.ForEach([&](GameObject& o) { if (auto* r = o.Get<MeshRenderer>(); r && r->mesh.substr(0, r->mesh.find('#')) == rig.name && FigureOf(o) == &o && !o.Get<Animator>() && !(o.parent && FigureOf(*o.parent) == o.parent)) { o.Add<Animator>(); o.Add<Humanoid>(); any = true; } }); if (any) Changed(); }
    LOG_INFO("'%s' is a humanoid now", rig.name.c_str()); return true;
}

void Editor::RigDialog(float dt) {
    if (!rig.open) return; const char* title = "Humanoid"; if (!ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title); const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f)); if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    auto& m = rig.model; const ImVec2 size(em * 26, em * 30); const bool showing = rig.movement >= 0 && PrepareRig(); const auto names = [&] { std::vector<std::string> r; for (auto& c : m.skeleton.clips) if (rig.bones) r.push_back(c.name); for (auto& n : Human::Movements()) r.push_back(Human::kFolder + n); return r; }();

    // ---- the figure
    const ImVec2 at = ImGui::GetCursorScreenPos(); ImGui::InvisibleButton("figure", size); const bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive(); auto* draw = ImGui::GetWindowDrawList(); draw->AddRectFilled(at, ImVec2(at.x + size.x, at.y + size.y), IM_COL32(24, 25, 30, 255), 4); draw->PushClipRect(at, ImVec2(at.x + size.x, at.y + size.y), true);
    std::vector<Vec4> points = m.points; std::vector<Affine4> places; const bool body = rig.bones || showing; Skeleton::Pose pose;
    if (body) {
        pose = m.skeleton.Rest(); if (showing && rig.movement < (int)names.size()) { rig.time += dt; if (const auto f = Motion::Find(m, names[rig.movement])) f.Pose(m.skeleton, f.length > 0 ? std::fmod(rig.time, f.length) : 0, true, pose); }
        if (showing) { const auto now = m.skeleton.Matrices(pose); for (size_t i = 0; i < points.size(); i++) points[i] = Skeleton::Mix(now, m.weights[i]).Point(points[i]); } places = m.skeleton.Places(pose); for (auto& p : places) p = m.skeleton.place * p;
    }
    const Vec4 middle = (m.low + m.high) * 0.5f; const float tall = std::max(m.high.y - m.low.y, 1e-3f), scale = std::min(size.y / (tall * 1.15f), size.x / (std::max(m.high.x - m.low.x, m.high.z - m.low.z) * 1.08f)), turn = (rig.yaw + (rig.turned ? 180 : 0)) * kDeg, c = std::cos(turn), s = std::sin(turn);
    auto view = [&](const Vec4& p) { const Vec4 q = p - middle; return Vec4(q.x * c + q.z * s, q.y, q.z * c - q.x * s, 0); }; auto screen = [&](const Vec4& q) { return ImVec2(at.x + size.x / 2 + q.x * scale, at.y + size.y / 2 - q.y * scale); };
    struct Face { float depth; ImVec2 p[3]; ImU32 color; }; std::vector<Face> faces; faces.reserve(m.triangles.size() / 3);
    for (size_t t = 0; t + 2 < m.triangles.size(); t += 3) {
        const Vec4 a = view(points[m.triangles[t]]), b = view(points[m.triangles[t + 1]]), d = view(points[m.triangles[t + 2]]), u = b - a, v = d - a; Vec4 n = Normalize(Vec4(u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x, 0)); if (n.z > 0) n = -n;
        const Vec4 look = m.materials[std::clamp(m.looks[t / 3], 0, (int)m.materials.size() - 1)].color; const float light = 0.35f + 0.65f * std::max(0.0f, Dot(n, Normalize(Vec4(-0.4f, 0.6f, -0.7f, 0)))); faces.push_back({ a.z + b.z + d.z, { screen(a), screen(b), screen(d) }, ImGui::ColorConvertFloat4ToU32(ImVec4(look.x * light, look.y * light, look.z * light, 1)) });
    }
    std::sort(faces.begin(), faces.end(), [](auto& a, auto& b) { return a.depth > b.depth; }); const auto flags = draw->Flags; draw->Flags &= ~ImDrawListFlags_AntiAliasedFill; for (auto& f : faces) draw->AddTriangleFilled(f.p[0], f.p[1], f.p[2], f.color); draw->Flags = flags;
    // Bones as lines, joints as dots
    auto joint = [&](int b, Vec4& p) { if (body) { const int i = m.skeleton.human[b]; if (i < 0) return false; p = places[i].t; } else { if (!rig.guessed) return false; p = rig.joints[b]; } p.w = 0; return true; };
    int near2 = -1; float best = em * 0.8f; const ImVec2 mouse = ImGui::GetIO().MousePos; auto away = [&](const ImVec2& p) { return std::hypot(p.x - mouse.x, p.y - mouse.y); };
    for (int b = 0; b < Human::Count; b++) { Vec4 p, q; if (!joint(b, p)) continue; int up = Human::ParentOf(b); while (up >= 0 && !joint(up, q)) up = Human::ParentOf(up); if (up >= 0) draw->AddLine(screen(view(q)), screen(view(p)), IM_COL32(255, 255, 255, 170), 2); if (const float d = away(screen(view(p))); hovered && d < best) { best = d; near2 = b; } }
    if (active && ImGui::IsMouseClicked(0)) rig.dragged = near2;
    for (int b = 0; b < Human::Count; b++) if (Vec4 p; joint(b, p)) { const bool hot = active ? rig.dragged == b : near2 == b; const int side = Human::MirrorOf(b) == b ? 0 : b < Human::RightShoulder || (b >= Human::LeftThigh && b <= Human::LeftToes) ? 1 : 2; const ImVec2 q = screen(view(p)); draw->AddCircleFilled(q, hot ? em * 0.38f : em * 0.26f, side == 0 ? IM_COL32(255, 220, 90, 255) : side == 1 ? IM_COL32(110, 190, 255, 255) : IM_COL32(255, 130, 110, 255)); draw->AddCircle(q, hot ? em * 0.38f : em * 0.26f, IM_COL32(20, 20, 25, 255), 0, 1.5f); if (hot) draw->AddText(ImVec2(q.x + em * 0.6f, q.y - em * 0.5f), IM_COL32(255, 255, 255, 255), Human::NameOf(b)); }
    if (active && ImGui::IsMouseDragging(0, 0)) {
        const ImVec2 d = ImGui::GetIO().MouseDelta; if (rig.dragged < 0) rig.yaw += d.x * 0.6f;
        else if (!body) { const float x = d.x / scale, y = -d.y / scale; const Vec4 by(x * c, y, x * s, 0); rig.joints[rig.dragged] += by; if (const int o = Human::MirrorOf(rig.dragged); rig.mirror && o != rig.dragged) rig.joints[o] += Vec4(-by.x, by.y, by.z, 0); rig.dirty = true; }
    }
    if (!active) rig.dragged = -1; draw->PopClipRect(); ImGui::SameLine(0, em);

    // ---- what it says
    ImGui::BeginGroup(); ImGui::PushItemWidth(em * 13); ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + em * 22); ImGui::TextUnformatted(rig.name.c_str()); ImGui::SameLine(); ImGui::TextDisabled(rig.bones ? "%d bones" : "no bones yet", (int)m.skeleton.bones.size());
    if (rig.bones) {
        ImGui::TextDisabled("Say which bone is which part of the body. Names with * are needed."); const auto& bones = m.skeleton.bones; auto label = [&](int i) { return i < 0 ? std::string("(none)") : bones[i].name.empty() ? "Bone " + std::to_string(i + 1) : bones[i].name; };
        if (ImGui::BeginChild("parts", ImVec2(em * 22, em * 18), ImGuiChildFlags_Borders)) { ImGui::PushItemWidth(em * 11); for (int b = 0; b < Human::Count; b++) {
            ImGui::PushID(b); int& v = m.skeleton.human[b]; if (ImGui::BeginCombo("##bone", label(v).c_str(), ImGuiComboFlags_HeightLarge)) { for (int i = -1; i < (int)bones.size(); i++) { ImGui::PushID(i); if (ImGui::Selectable(label(i).c_str(), i == v)) { v = i; rig.dirty = true; } ImGui::PopID(); } ImGui::EndCombo(); }
            ImGui::SameLine(); if (Human::Needed(b)) ImGui::Text("%s *", Human::NameOf(b)); else ImGui::TextDisabled("%s", Human::NameOf(b)); ImGui::PopID(); } ImGui::PopItemWidth(); } ImGui::EndChild();
        if (ImGui::Button("Find by Name")) { const auto found = Human::Detect(m.skeleton); if (found[Human::Hips] >= 0) { m.skeleton.human = found; rig.dirty = true; } else rig.problem = "The names do not say enough. Choose the bones in the list."; } ImGui::SameLine();
        if (ImGui::Button("Make New Bones...")) { rig.bones = false; rig.movement = -1; rig.dirty = true; rig.problem.clear(); rig.guessed = GuessJoints(m, rig.turned, rig.joints, rig.problem); } ImGui::SetItemTooltip("Replaces the bones of this model. Its own movements are lost.");
    } else {
        ImGui::TextDisabled("Drag each dot to the middle of its joint. Drag beside the figure to turn it, and check from the side as well. Blue is its left, red its right."); ImGui::Checkbox("Both sides alike", &rig.mirror);
        if (ImGui::Checkbox("It faces the other way", &rig.turned)) { rig.guessed = GuessJoints(m, rig.turned, rig.joints, rig.problem); if (rig.guessed) rig.problem.clear(); rig.dirty = true; } if (ImGui::Button("Find Joints Again")) { rig.problem.clear(); rig.guessed = GuessJoints(m, rig.turned, rig.joints, rig.problem); rig.dirty = true; }
        ImGui::SetItemTooltip("Works for figures that stand upright with their arms held away from the body");
    }
    ImGui::SeparatorText("Movements"); if (ImGui::BeginCombo("Try", rig.movement < 0 || rig.movement >= (int)names.size() ? "(at rest)" : names[rig.movement].c_str(), ImGuiComboFlags_HeightLarge)) { if (ImGui::Selectable("(at rest)", rig.movement < 0)) rig.movement = -1; for (int i = 0; i < (int)names.size(); i++) if (ImGui::Selectable(names[i].c_str(), i == rig.movement)) { rig.movement = i; rig.time = 0; } ImGui::EndCombo(); }
    ImGui::BeginDisabled(play != Play::Stopped); if (ImGui::Button("Add Movements from File...")) if (auto f = Platform::OpenModel(); !f.empty()) if (ApplyRig()) {
        std::string notes, error; const auto keep = rig.name; if (AddMovements(f, keep, notes, error)) { LOG_INFO("%s: %s", keep.c_str(), notes.c_str()); OpenRig(keep); rig.notes = notes; } else rig.problem = error; }
    ImGui::SetItemTooltip("Takes the movements of an .fbx, .glb or .gltf file, such as those from Mixamo. Its figure can be built differently, as long as it is a humanoid too."); ImGui::EndDisabled();
    if (!rig.problem.empty()) ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "%s", rig.problem.c_str()); else if (!rig.notes.empty()) ImGui::TextDisabled("%s", rig.notes.c_str()); ImGui::PopTextWrapPos(); ImGui::PopItemWidth(); ImGui::EndGroup();
    bool close = false; ImGui::Spacing(); ImGui::BeginDisabled(play != Play::Stopped); if (ImGui::Button(rig.bones ? "Apply" : "Make Humanoid")) close = ApplyRig(); ImGui::EndDisabled(); ImGui::SameLine(); if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) close = true;
    if (close) { rig.open = false; rig.model = {}; Human::Forget(); ImGui::CloseCurrentPopup(); } ImGui::EndPopup();
}

void Editor::HumanoidMenu(GameObject* parent) {
    auto done = [&](GameObject* o) { Select(o->id); Changed(); }; std::vector<std::string> all; for (auto& n : Models::List()) if (auto* m = Models::Find(n); m && m->Moves() && Human::Is(m->skeleton) && n != "Mannequin") all.push_back(n);
    for (int player = 0; player < 2; player++) {
        if (player) ImGui::SeparatorText("As a player, seen from behind"); all.insert(all.begin(), "Mannequin");
        for (auto& n : all) { ImGui::PushID(player); if (ImGui::MenuItem(n.c_str())) if (std::string name = n, error; n != "Mannequin" || MakeMannequin(name, error)) {
            if (!player) { if (auto* o = AddModel(name, parent)) { const Model* m = Models::Find(name); o->transform.scale = Vec4(1, 1, 1, 1) * (1.8f / std::max(m->high.y - m->low.y, 0.01f)); done(o); } }
            else { auto* o = Spawn("Player", parent); AddFigure(scene, *o, name, 1.6f); AddPlayerController(*o, "ThirdPersonController"); done(o); }
        } else LOG_ERROR("The mannequin could not be made: %s", error.c_str()); ImGui::PopID(); } all.erase(all.begin());
    }
    ImGui::Separator(); if (ImGui::MenuItem("Import...")) { auto f = Platform::OpenModel(); if (!f.empty()) OpenImportModel(f); }
}
