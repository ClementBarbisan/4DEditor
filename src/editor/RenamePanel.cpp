// Renaming files of the project: the window, and bringing up to date what the editor has open. Rename.cpp changes the files.
#include "Editor.h"
#include "../engine/RunOrder.h"
#include "../engine/Assets.h"
#include "../engine/CustomShader.h"
#include "../engine/Json.h"
#include "../engine/Log.h"
#include "../engine/Material.h"
#include "../engine/Model.h"
#include "../engine/Prefabs.h"
#include "../engine/States.h"

void Editor::OpenRename(const std::string& path) {
    Recovered open; ReadUnsaved(open);
    auto read = [&](const std::string& p, std::string& text) { for (auto& s : open.scripts) if (assetDir + "/scripts/" + s.first == p) { text = s.second; return true; } return false; };
    std::string error; if (!assetRename.Look(path, error, read)) { LOG_WARN("%s cannot be renamed. %s", std::filesystem::u8path(path).filename().u8string().c_str(), error.c_str()); return; }
    snprintf(assetNewName, sizeof assetNewName, "%s", assetRename.name.c_str()); assetRenameProblem.clear(); openAssetRename = true;
}
void Editor::RenameDialog() {
    if (openAssetRename) { ImGui::OpenPopup("###RenameAsset"); openAssetRename = false; }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f)); if (!ImGui::BeginPopupModal(assetRename.into.empty() ? "Rename###RenameAsset" : "Move###RenameAsset", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    const float em = ImGui::GetFontSize(); Rename& r = assetRename; const bool moves = !r.into.empty(); bool close = !assetRenameNow && !r.newPath.empty();       // it is done
    ImGui::TextDisabled("%s", r.folder ? "Folder" : (r.name + r.ending).c_str()); if (moves) ImGui::Text("to %s", r.into.substr(assetDir.size() + 1).c_str()); else if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere(); ImGui::SetNextItemWidth(em * 22);
    bool go = !moves && ImGui::InputText("Name", assetNewName, sizeof assetNewName, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll); const std::string name = assetNewName, problem = r.Problem(name);
    if (!problem.empty() && !name.empty()) ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "%s", problem.c_str());
    int places = 0; std::string where; for (auto& u : r.users) { places += u.second; where += (where.empty() ? "" : "\n") + u.first + (u.second > 1 ? "  (" + std::to_string(u.second) + ")" : ""); }
    if (places) { ImGui::Text("Used in %d place%s of %d file%s, which will follow.", places, places == 1 ? "" : "s", (int)r.users.size(), r.users.size() == 1 ? "" : "s"); ImGui::SetItemTooltip("%s", where.c_str()); }
    else if (!r.kinds.empty()) ImGui::TextDisabled("No saved scene or other file uses it.");
    if (!r.mentions.empty()) {
        ImGui::Separator(); ImGui::TextUnformatted("Scripts with this name in quotes. Tick the lines that mean this file:");
        ImGui::BeginChild("lines", ImVec2(em * 42, std::min((float)r.mentions.size(), 8.0f) * ImGui::GetFrameHeightWithSpacing() + em), ImGuiChildFlags_Borders);
        for (size_t i = 0; i < r.mentions.size(); i++) { auto& m = r.mentions[i]; ImGui::PushID((int)i); ImGui::Checkbox("##on", &m.change); ImGui::SameLine(); ImGui::TextDisabled("%s:%d", m.file.c_str(), m.line); ImGui::SameLine(); const size_t s = m.before.find_first_not_of(" \t"); ImGui::TextUnformatted(m.before.c_str() + s); ImGui::PopID(); }
        ImGui::EndChild();
    }
    if (!r.notes.empty()) { ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "Not changed, look at these yourself:"); for (auto& n : r.notes) ImGui::BulletText("%s", n.c_str()); }
    if (AnyScriptModified() || AnyGraphModified()) ImGui::TextDisabled("Open scripts and shaders are saved first.");
    if (!assetRenameProblem.empty()) ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "%s", assetRenameProblem.c_str());
    ImGui::BeginDisabled(!problem.empty()); go |= ImGui::Button(moves ? "Move" : "Rename"); ImGui::EndDisabled(); ImGui::SameLine(); close |= ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape);
    if (go && !close && problem.empty()) { if (name == r.name && !moves) close = true; else assetRenameNow = true; }
    if (close) ImGui::CloseCurrentPopup(); ImGui::EndPopup();
}
void Editor::ApplyRename() {
    assetRenameNow = false; if (play != Play::Stopped) return; Rename& r = assetRename;
    HideAnimation(); CommitMaterial(); CommitStates(); if (dirty) CommitUndo(); if (!SaveAllScripts() || !SaveAllGraphs()) { assetRenameProblem = "An open script or shader could not be saved."; return; }
    if (!r.Apply(assetNewName, assetRenameProblem)) return;
    // What is open, and the steps of Undo, use the new name as well.
    const bool same = current == saved, itself = !scenePath.empty() && r.MapPath(scenePath) == r.newPath; scenePath = r.MapPath(scenePath); projectDir = r.MapPath(projectDir); projectFile = r.newPath;
    RenameOpenScripts(r); RenameOpenGraphs(r); r.Map(Rename::Material, selectedMaterial); r.Map(Rename::States, statesView.name); if (anim.model) r.MapClip(anim.clip); else r.Map(Rename::Animation, anim.clip); previewedSound.clear();
    for (auto* steps : { &undo, &redo }) for (auto& s : *steps) {
        r.Map(Rename::Material, s.material); r.Map(Rename::Animation, s.animation); r.Map(Rename::States, s.states); r.Map(Rename::Terrain, s.terrain); if (!s.scene.empty()) { s.scene = r.PatchScene(s.scene, itself); continue; }
        if (!s.material.empty()) r.PatchFile("x.mat4d", s.text); else if (!s.states.empty()) r.PatchFile("x.states4d", s.text);
    }
    for (auto& w : outer) {      // what waits behind an open prefab
        const bool equal = w.current == w.saved, self = !w.path.empty() && r.MapPath(w.path) == r.newPath; w.path = r.MapPath(w.path); w.current = r.PatchScene(w.current, self); w.saved = equal ? w.current : r.PatchScene(w.saved, self);
        for (auto* steps : { &w.undo, &w.redo }) for (auto& s : *steps) { r.Map(Rename::Material, s.material); r.Map(Rename::Animation, s.animation); r.Map(Rename::States, s.states); r.Map(Rename::Terrain, s.terrain); if (!s.scene.empty()) s.scene = r.PatchScene(s.scene, self); else if (!s.material.empty()) r.PatchFile("x.mat4d", s.text); else if (!s.states.empty()) r.PatchFile("x.states4d", s.text); }
    }
    ForgetAssets(); RunOrder::LoadProject();
    const std::string before = saved; Restore(r.PatchScene(current, itself)); current = SceneText(); saved = same ? current : r.PatchScene(before, itself);
    int places = 0, lines = 0; for (auto& u : r.users) places += u.second; for (auto& m : r.mentions) lines += m.change;
    std::string more; if (places) more = ", and in " + std::to_string(places) + " place" + (places == 1 ? " that uses it" : "s that use it"); if (lines) more += ", and in " + std::to_string(lines) + " line" + (lines == 1 ? "" : "s") + " of scripts";
    LOG_INFO("%s %s to %s%s", r.into.empty() ? "Renamed" : "Moved", (r.name + r.ending).c_str(), r.into.empty() ? std::filesystem::u8path(r.newPath).filename().u8string().c_str() : r.into.substr(assetDir.size() + 1).c_str(), more.c_str());
}
