// Copies of prefabs in the scene: what differs, and moving changes into the prefab or back. The rules are in engine/Prefabs.h.
#include "Editor.h"
#include "../engine/Log.h"
#include "../engine/Prefabs.h"
#include "Icons.h"
#include "../engine/UI.h"
#include <set>
#include <cmath>
namespace fs = std::filesystem;

static Json* ById(Json& j, uint64_t id) {
    if (auto* f = j.Find("id"); f && (uint64_t)f->num == id) return &j; for (auto& kv : j.obj) if (kv.first == "objects" || kv.first == "children") for (auto& c : kv.second.arr) if (auto* r = ById(c, id)) return r; return nullptr;
}
GameObject* Editor::CopyOf(GameObject& o) const { for (auto* p = &o; p; p = p->parent) if (!p->prefab.empty()) return p; return nullptr; }
void Editor::ForgetPart(GameObject& o) { o.part = 0; for (auto& c : o.children) if (c->prefab.empty()) ForgetPart(*c); }
// Changes an object of the scene as text. Afterwards everything follows the prefabs again.
// Makes all objects anew, so it waits for the start of the next frame: whoever asks for it is still drawing them. `edit` must hold copies of what it needs.
void Editor::EditCopy(uint64_t id, std::function<bool(Json&)> edit) {
    assetJobs.push_back([this, id, edit = std::move(edit)] { if (play != Play::Stopped) return;
    HideAnimation(); if (dirty) CommitUndo(); Json j; std::string e; if (!Json::Parse(SceneText(), j, e)) return; Json* o = ById(j, id); if (o && edit(*o)) { Restore(j.Dump()); Changed(); } });
}

// The copies that hold the selected objects.
std::vector<uint64_t> Editor::SelectedCopies() const { std::vector<uint64_t> r; for (auto id : selection) if (auto* o = scene.Find(id)) if (auto* c = CopyOf(*o); c && std::find(r.begin(), r.end(), c->id) == r.end()) r.push_back(c->id); return r; }
void Editor::UnpackPrefabs(const std::vector<uint64_t>& ids, bool completely) {
    assetJobs.push_back([this, ids, completely] {
        if (play != Play::Stopped) return; HideAnimation(); if (dirty) CommitUndo(); Json j; std::string e, names; if (!Json::Parse(SceneText(), j, e)) return; int n = 0;
        for (auto id : ids) if (Json* o = ById(j, id)) if (auto* p = o->Find("prefab"); p && !p->str.empty()) { Prefabs::Unpack(*o, completely); n++; if (auto* name = o->Find("name")) names = name->str; } if (!n) return;
        Restore(j.Dump()); Changed(); if (n == 1) LOG_INFO("Unpacked '%s'. It is an ordinary object now.", names.c_str()); else LOG_INFO("Unpacked %d objects. They are ordinary objects now.", n);
    });
}

void Editor::PrefabHeader(GameObject& o) {
    GameObject* top = CopyOf(o); if (!top || play != Play::Stopped) return; const bool there = Prefabs::Find(top->prefab) != nullptr; const uint64_t id = top->id;
    static uint64_t shown = 0; static double again = 0; static std::vector<Prefabs::Change> changes; if (shown != id || ImGui::GetTime() > again) { shown = id; again = ImGui::GetTime() + 0.3; Json j = Scene::SaveObject(*top); Prefabs::Mark(j); changes = Prefabs::Changes(j); }
    ImGui::PushStyleColor(ImGuiCol_Text, there ? ImVec4(0.55f, 0.75f, 1, 1) : ImVec4(1, 0.5f, 0.4f, 1)); ImGui::TextWrapped(there ? &o == top ? "Copy of the prefab '%s'" : o.part ? "Part of a copy of '%s'" : "Added to a copy of '%s'" : "The prefab '%s' is missing", top->prefab.c_str()); ImGui::PopStyleColor();
    if (!there) { if (ImGui::SmallButton("Unpack")) UnpackPrefabs({ id }, false); return; }
    if (ImGui::SmallButton("Open")) EditPrefab(top->prefab); ImGui::SetItemTooltip("Edits the prefab itself. All copies follow when you save it."); ImGui::SameLine();
    const std::string count = std::to_string(changes.size()) + (changes.size() == 1 ? " change" : " changes"); ImGui::BeginDisabled(changes.empty());
    static std::set<std::string> left; auto key = [](const Prefabs::Change& c) { return std::to_string(c.part) + " " + c.what; };       // left: not ticked
    if (ImGui::SmallButton((count + "###list").c_str())) { left.clear(); ImGui::OpenPopup("changes"); } ImGui::SetItemTooltip("What is different here"); ImGui::SameLine();
    if (ImGui::SmallButton("Apply...")) { left.clear(); ImGui::OpenPopup("changes"); } ImGui::SetItemTooltip("Choose what goes into the prefab, and with it into all of its copies in every scene"); ImGui::SameLine();
    if (ImGui::SmallButton("Revert")) { EditCopy(id, [](Json& j) { Prefabs::Revert(j); return true; }); shown = 0; ImGui::EndDisabled(); return; } ImGui::SetItemTooltip("Makes this copy like the prefab again. Its place stays."); ImGui::EndDisabled(); ImGui::SameLine();
    if (ImGui::SmallButton("Unpack")) UnpackPrefabs({ id }, false); ImGui::SetItemTooltip("Makes it an ordinary object that no longer follows the prefab. It looks the same afterwards.");
    if (ImGui::BeginPopup("changes")) {
        const float em = ImGui::GetFontSize(); ImGui::TextDisabled("Changes of this copy"); if (ImGui::SmallButton("All")) left.clear(); ImGui::SameLine(); if (ImGui::SmallButton("None")) for (auto& c : changes) left.insert(key(c)); ImGui::Separator();
        float wide = em * 16; std::vector<std::string> rows; for (auto& c : changes) {
            const char kind = c.what[0]; const std::string rest = c.what.substr(kind == '+' || kind == '-' ? 1 : 0);
            rows.push_back(rest == "object" ? c.object + " was " + (kind == '+' ? "added" : "deleted") : kind == '+' || kind == '-' ? c.object + ": " + rest + " was " + (kind == '+' ? "added" : "removed") : c.object + ": " + rest); wide = std::max(wide, ImGui::CalcTextSize(rows.back().c_str()).x + em * 3.5f);
        }
        ImGui::BeginChild("rows", ImVec2(std::min(wide, em * 34), std::min((float)std::max<size_t>(changes.size(), 1), 14.0f) * ImGui::GetFrameHeightWithSpacing())); std::vector<Prefabs::Change> chosen;
        for (size_t i = 0; i < changes.size(); i++) { const std::string k = key(changes[i]); bool on = !left.count(k); ImGui::PushID((int)i); if (ImGui::Checkbox(rows[i].c_str(), &on)) { if (on) left.erase(k); else left.insert(k); } ImGui::PopID(); if (on) chosen.push_back(changes[i]); }
        if (changes.empty()) ImGui::TextDisabled("Nothing is different."); ImGui::EndChild(); ImGui::Separator();
        const std::string n = std::to_string(chosen.size()); ImGui::BeginDisabled(chosen.empty());
        if (ImGui::Button(("Apply " + n + " to Prefab###apply").c_str())) { const std::string name = top->prefab; EditCopy(id, [name, chosen](Json& j) { std::string e; if (!Prefabs::Apply(j, chosen, e)) { LOG_ERROR("%s", e.c_str()); return false; } LOG_INFO("The prefab '%s' got %d change%s. Its other copies follow, except where they differ.", name.c_str(), (int)chosen.size(), chosen.size() == 1 ? "" : "s"); return true; }); shown = 0; ImGui::CloseCurrentPopup(); } ImGui::SetItemTooltip("All copies of the prefab get them, in every scene. What is not ticked stays a change of this copy.");
        ImGui::SameLine(); if (ImGui::Button(("Revert " + n + "###revert").c_str())) { EditCopy(id, [chosen](Json& j) { for (auto& c : chosen) Prefabs::Revert(j, &c); return true; }); shown = 0; ImGui::CloseCurrentPopup(); } ImGui::SetItemTooltip("Makes this copy like the prefab again there"); ImGui::EndDisabled(); ImGui::EndPopup();
    }
}

// ---------------------------------------------------------------- the prefab editor

std::string Editor::PrefabName(const std::string& path) { const std::string p = "/prefabs/"; const size_t i = path.find("/assets" + p); const std::string rest = i == std::string::npos ? fs::u8path(path).filename().u8string() : path.substr(i + 7 + p.size()); return fs::u8path(rest).replace_extension().generic_u8string(); }
void Editor::EditPrefab(const std::string& name) { assetJobs.push_back([this, name] { if (play == Play::Stopped) OpenPrefab(name); }); }       // at the start of the next frame: this one still draws the objects
bool Editor::OpenPrefab(const std::string& name) {
    const std::string path = assetDir + "/prefabs/" + name + ".prefab4d"; if (path == scenePath) return true;
    for (auto& w : outer) if (w.path == path) { LOG_WARN("The prefab '%s' is open already. Go back to it with the path above the Scene view.", name.c_str()); return false; }
    SettleAssets(); Prefabs::Forget(); const Json* file = Prefabs::Find(name); if (!file) { LOG_ERROR("The prefab '%s' is missing or damaged.", name.c_str()); return false; }
    Json j = Json::MakeObject(), list = Json::MakeArray(); list.arr.push_back(*file); j.Set("name", name); j.Set("objects", std::move(list));
    outer.push_back({ scenePath, std::move(current), std::move(saved), std::move(undo), std::move(redo), selection, prefabRoot, camPos, camHeading, camPitch }); undo.clear(); redo.clear(); anim = {}; originals.clear(); seen.clear();
    Prefabs::Sync(j); scene.Load(j); scenePath = path; GameObject& top = *scene.roots[0]; prefabRoot = top.id; top.transform.position = {}; selection = { prefabRoot }; anchor = prefabRoot; boneModel = 0; gizmoActive = -1; filter[0] = 0; renaming = 0; current = saved = SceneText(); dirty = false;
    // The camera looks at all of it, in the ordinary slice.
    float r = 1; for (auto& it : Renderer::Collect(scene)) r = std::max(r, Length(it.world.t) + it.worldRadius); r = std::min(r, 40.0f); camHeading = Mat4(); camPitch = -17; camPos = {}; camPos = SceneCamera().basis.Col(2) * -(r * 2.0f + 1); focusTab = top.Get<UIElement>() ? "Game" : "Scene"; focusDelay = 1; return true;
}
// Goes back to what was open before, without saving. Copies in there follow what was saved.
void Editor::ClosePrefab() {
    if (outer.empty()) return; SettleAssets(); anim = {}; Waiting w = std::move(outer.back()); outer.pop_back(); scenePath = w.path; undo = std::move(w.undo); redo = std::move(w.redo); prefabRoot = w.root; camPos = w.camPos; camHeading = w.camHeading; camPitch = w.camPitch;
    const bool same = w.current == w.saved; Restore(w.current); current = SceneText(); saved = same ? current : w.saved; selection = w.selection; anchor = selection.empty() ? 0 : selection.back(); boneModel = 0; filter[0] = 0; renaming = 0; focusTab = "Scene"; focusDelay = 1;
}
void Editor::AskPrefab(std::function<void()> then) { KeepInPrefab(); if (dirty) CommitUndo(); pending = [this, then = std::move(then)] { ClosePrefab(); if (then) then(); }; exiting = false; openUnsaved = current != saved; }
void Editor::BackTo(size_t level) { if (outer.size() > level) AskPrefab([this, level] { BackTo(level); }); }
bool Editor::SavePrefab() {
    HideAnimation(); KeepInPrefab(); if (dirty) CommitUndo(); current = SceneText(); Json j; std::string e; const std::string name = PrefabName(scenePath); Json* top = Json::Parse(current, j, e) ? ById(j, prefabRoot) : nullptr;
    if (!top || !Prefabs::Replace(name, *top, e)) { LOG_ERROR("The prefab '%s' was not saved. %s", name.c_str(), e.c_str()); return false; } saved = current; LOG_INFO("Saved the prefab '%s'. Its copies follow, except where they differ.", name.c_str()); return true;
}
// A prefab is one object with everything below it, so what is made beside it goes into it.
void Editor::KeepInPrefab() {
    if (!InPrefab() || play != Play::Stopped) return; GameObject* top = scene.Find(prefabRoot); if (!top) { Restore(current); return; }
    std::vector<GameObject*> beside; for (auto& o : scene.roots) if (o.get() != top) beside.push_back(o.get()); for (auto* o : beside) scene.Reparent(*o, top);
}
// Where we are: the scene, and the prefabs that were opened from it. In the narrow Hierarchy only the last one.
void Editor::PrefabBar(bool path) {
    if (ImGui::Button("\uE72B##back")) BackTo(outer.size() - 1); ImGui::SetItemTooltip("Back to %s", outer.size() == 1 ? "the scene" : PrefabName(outer.back().path).c_str()); ImGui::SameLine(); const std::string star = current != saved ? "*" : "";
    if (path) for (size_t i = 0; i < outer.size(); i++) { ImGui::PushID((int)i); if (ImGui::Button(i ? PrefabName(outer[i].path).c_str() : outer[i].path.empty() ? "Untitled" : SceneName(outer[i].path).c_str())) BackTo(i); ImGui::PopID(); ImGui::SameLine(); ImGui::TextDisabled(">"); ImGui::SameLine(); }
    ImGui::AlignTextToFramePadding(); ImGui::TextColored(ImVec4(0.55f, 0.75f, 1, 1), ICON_PREFAB "  %s%s", PrefabName(scenePath).c_str(), star.c_str());
    if (path) { ImGui::SameLine(); ImGui::BeginDisabled(current == saved); if (ImGui::Button(ICON_SAVE " Save")) SavePrefab(); ImGui::SetItemTooltip("Ctrl+S. All copies of the prefab follow."); ImGui::EndDisabled(); }
}
void Editor::NewPrefab() {
    const std::string folder = ImportFolder("prefabs"); std::string path = folder + "/New Prefab.prefab4d", e; std::error_code ec; for (int i = 2; fs::exists(fs::u8path(path), ec); i++) path = folder + "/New Prefab " + std::to_string(i) + ".prefab4d";
    const std::string name = PrefabName(path); Scene s; Json j = Scene::SaveObject(*s.Create(fs::u8path(path).stem().u8string())); if (!Prefabs::Replace(name, j, e)) { LOG_ERROR("%s", e.c_str()); return; } projectFile = path; EditPrefab(name);
}
