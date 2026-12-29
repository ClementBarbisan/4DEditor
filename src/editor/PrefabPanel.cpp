// Copies of prefabs in the scene: what differs, and moving changes into the prefab or back. The rules are in engine/Prefabs.h.
#include "Editor.h"
#include "../engine/Log.h"
#include "../engine/Prefabs.h"
#include "Icons.h"

static Json* ById(Json& j, uint64_t id) {
    if (auto* f = j.Find("id"); f && (uint64_t)f->num == id) return &j; for (auto& kv : j.obj) if (kv.first == "objects" || kv.first == "children") for (auto& c : kv.second.arr) if (auto* r = ById(c, id)) return r; return nullptr;
}
GameObject* Editor::CopyOf(GameObject& o) const { for (auto* p = &o; p; p = p->parent) if (!p->prefab.empty()) return p; return nullptr; }
void Editor::ForgetPart(GameObject& o) { o.part = 0; for (auto& c : o.children) if (c->prefab.empty()) ForgetPart(*c); }
// Changes an object of the scene as text. Afterwards everything follows the prefabs again.
void Editor::EditCopy(uint64_t id, const std::function<bool(Json&)>& edit) {
    HideAnimation(); if (dirty) CommitUndo(); Json j; std::string e; if (!Json::Parse(SceneText(), j, e)) return; Json* o = ById(j, id); if (o && edit(*o)) { Restore(j.Dump()); Changed(); }
}

void Editor::PrefabHeader(GameObject& o) {
    GameObject* top = CopyOf(o); if (!top || play != Play::Stopped) return; const bool there = Prefabs::Find(top->prefab) != nullptr; const uint64_t id = top->id;
    static uint64_t shown = 0; static double again = 0; static std::vector<Prefabs::Change> changes; if (shown != id || ImGui::GetTime() > again) { shown = id; again = ImGui::GetTime() + 0.3; Json j = Scene::SaveObject(*top); Prefabs::Mark(j); changes = Prefabs::Changes(j); }
    ImGui::PushStyleColor(ImGuiCol_Text, there ? ImVec4(0.55f, 0.75f, 1, 1) : ImVec4(1, 0.5f, 0.4f, 1)); ImGui::TextWrapped(there ? &o == top ? "Copy of the prefab '%s'" : o.part ? "Part of a copy of '%s'" : "Added to a copy of '%s'" : "The prefab '%s' is missing", top->prefab.c_str()); ImGui::PopStyleColor();
    auto unlink = [&] { std::function<void(GameObject&)> clear = [&](GameObject& x) { x.part = 0; for (auto& c : x.children) if (c->prefab.empty()) clear(*c); }; clear(*top); top->prefab.clear(); Changed(); };
    if (!there) { if (ImGui::SmallButton("Unlink")) unlink(); return; }
    const std::string count = std::to_string(changes.size()) + (changes.size() == 1 ? " change" : " changes"); ImGui::BeginDisabled(changes.empty());
    if (ImGui::SmallButton((count + "###list").c_str())) ImGui::OpenPopup("changes"); ImGui::SetItemTooltip("What is different here"); ImGui::SameLine();
    if (ImGui::SmallButton("Apply")) { const std::string name = top->prefab; EditCopy(id, [&](Json& j) { std::string e; if (!Prefabs::Write(name, j, e)) { LOG_ERROR("%s", e.c_str()); return false; } LOG_INFO("The prefab '%s' was changed. Its other copies follow, except where they differ.", name.c_str()); return true; }); shown = 0; ImGui::EndDisabled(); return; } ImGui::SetItemTooltip("Changes the prefab, and with it all of its copies in every scene"); ImGui::SameLine();
    if (ImGui::SmallButton("Revert")) { EditCopy(id, [&](Json& j) { Prefabs::Revert(j); return true; }); shown = 0; ImGui::EndDisabled(); return; } ImGui::SetItemTooltip("Makes this copy like the prefab again. Its place stays."); ImGui::EndDisabled(); ImGui::SameLine();
    if (ImGui::SmallButton("Unlink")) { unlink(); return; } ImGui::SetItemTooltip("Makes it an ordinary object that no longer follows the prefab");
    if (ImGui::BeginPopup("changes")) {
        int undo4 = -1; for (int i = 0; i < (int)changes.size(); i++) {
            auto& c = changes[i]; const char kind = c.what[0]; const std::string rest = c.what.substr(kind == '+' || kind == '-' ? 1 : 0); ImGui::PushID(i); if (ImGui::SmallButton("Revert")) undo4 = i; ImGui::SameLine();
            if (rest == "object") ImGui::Text("%s was %s", c.object.c_str(), kind == '+' ? "added" : "deleted"); else if (kind == '+' || kind == '-') ImGui::Text("%s: %s was %s", c.object.c_str(), rest.c_str(), kind == '+' ? "added" : "removed"); else ImGui::Text("%s: %s", c.object.c_str(), rest.c_str()); ImGui::PopID();
        }
        if (changes.empty()) ImGui::TextDisabled("Nothing is different."); ImGui::EndPopup(); if (undo4 >= 0) { const auto one = changes[undo4]; EditCopy(id, [&](Json& j) { Prefabs::Revert(j, &one); return true; }); shown = 0; }
    }
}
