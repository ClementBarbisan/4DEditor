// What the Project panel does with files: deleting, duplicating, moving, new folders, and taking in files from Explorer.
#include "Editor.h"
#include "AssetFiles.h"
#include "ModelImport.h"
#include "Platform.h"
#include "SoundImport.h"
#include "../engine/Assets.h"
#include "../engine/CustomShader.h"
#include "../engine/Json.h"
#include "../engine/Log.h"
#include "../engine/Material.h"
#include "../engine/Model.h"
#include "../engine/Prefabs.h"
#include "../engine/States.h"
#include "imgui_internal.h"
#include <algorithm>
#include <set>

namespace fs = std::filesystem;
static std::string FileName(const std::string& p) { return fs::u8path(p).filename().u8string(); }
static std::string Count(int n, const char* what) { return std::to_string(n) + " " + what + (n == 1 ? "" : "s"); }

void Editor::ForgetAssets() { Materials::Forget(); Animations::Forget(); StateMachines::Forget(); Terrains::Forget(); Shaders::Forget(); Sounds::Refresh(); Models::Forget(); Prefabs::Forget(); renderer->ForgetTextures(); thumbnails.clear(); filePreview.reset(); }
void Editor::SettleAssets() { HideAnimation(); CommitMaterial(); CommitAnimation(); CommitStates(); if (dirty) CommitUndo(); }
// Jobs wait for the start of a frame, when nothing is being drawn.
void Editor::RunAssetJobs() { auto jobs = std::move(assetJobs); assetJobs.clear(); for (auto& j : jobs) j(); }

void Editor::DuplicateAsset(const std::string& path) {
    assetJobs.push_back([this, path] {
        if (play != Play::Stopped) return; SettleAssets(); if (!SaveAllScripts() || !SaveAllGraphs()) { LOG_ERROR("An open script or shader could not be saved, so nothing was duplicated."); return; }
        if (path == scenePath && current != saved) LOG_WARN("The copy holds what was saved last. What you changed since then is not in it.");
        std::string error; const std::string made = AssetFiles::Duplicate(path, error); if (made.empty()) { LOG_WARN("%s cannot be duplicated. %s", FileName(path).c_str(), error.c_str()); return; } ForgetAssets(); projectFile = made; if (fs::u8path(made).extension() == ".mat4d") { selection.clear(); selectedMaterial = fs::u8path(made).lexically_relative(fs::u8path(assetDir + "/materials")).replace_extension().generic_u8string(); } LOG_INFO("Duplicated %s as %s", FileName(path).c_str(), FileName(made).c_str());
    });
}
void Editor::NewAssetFolder() {
    assetJobs.push_back([this] { std::string error; const std::string made = AssetFiles::NewFolder(projectDir, error); if (made.empty()) LOG_ERROR("%s", error.c_str()); else { projectFile = made; OpenRename(made); } });
}
void Editor::MoveAsset(const std::string& path, const std::string& folder) {
    assetJobs.push_back([this, path, folder] {
        if (play != Play::Stopped || fs::u8path(path).parent_path() == fs::u8path(folder) || path == folder) return; Recovered open; ReadUnsaved(open);
        auto read = [&](const std::string& p, std::string& text) { for (auto& s : open.scripts) if (assetDir + "/scripts/" + s.first == p) { text = s.second; return true; } return false; };
        std::string error; Rename& r = assetRename; if (r.Look(path, error, read, Rename::NewPlace)) { r.into = folder; error = r.Problem(r.name); } if (!error.empty()) { LOG_WARN("%s cannot be moved there. %s", FileName(path).c_str(), error.c_str()); return; }
        snprintf(assetNewName, sizeof assetNewName, "%s", r.name.c_str()); assetRenameProblem.clear(); if (!r.mentions.empty() || !r.notes.empty()) { openAssetRename = true; return; }       // the user decides about scripts
        ApplyRename(); if (!assetRenameProblem.empty()) LOG_ERROR("%s was not moved. %s", FileName(path).c_str(), assetRenameProblem.c_str());
    });
}

void Editor::OpenDelete(const std::string& path) {
    Recovered open; ReadUnsaved(open); auto read = [&](const std::string& p, std::string& text) { for (auto& s : open.scripts) if (assetDir + "/scripts/" + s.first == p) { text = s.second; return true; } return false; };
    std::string error; Rename& r = assetDelete; if (!r.Look(path, error, read, Rename::Removal)) { LOG_WARN("%s cannot be deleted. %s", FileName(path).c_str(), error.c_str()); return; }
    if (!scenePath.empty() && !r.kinds.empty() && !AssetFiles::Within(scenePath, r.path)) {         // the open scene counts as it is now, not as it was saved
        const std::string name = FileName(scenePath); r.users.erase(std::remove_if(r.users.begin(), r.users.end(), [&](auto& u) { return u.first == name; }), r.users.end());
        Json j; std::string e; if (Json::Parse(SceneText(), j, e)) if (const int n = r.Patch(j)) r.users.push_back({ name + " (open)", n });
    }
    deleteFiles = 0; std::error_code ec; if (r.folder) for (fs::recursive_directory_iterator it(fs::u8path(path), ec), end; !ec && it != end; it.increment(ec)) deleteFiles += it->is_regular_file(ec); openAssetDelete = true;
}
// The header of a C++ script: useless without it.
static std::string HeaderOf(const std::string& path) { std::error_code ec; fs::path p = fs::u8path(path); if (p.extension() != ".cpp") return ""; p.replace_extension(".h"); return fs::exists(p, ec) ? p.generic_u8string() : ""; }
void Editor::DeleteDialog() {
    if (openAssetDelete) { ImGui::OpenPopup("Delete###DeleteAsset"); openAssetDelete = false; } ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f)); if (!ImGui::BeginPopupModal("Delete###DeleteAsset", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    Rename& r = assetDelete; const ImVec4 warn(1, 0.8f, 0.4f, 1); ImGui::Text("Delete %s%s?", r.folder ? "the folder " : "", (r.name + r.ending).c_str()); if (const std::string h = HeaderOf(r.path); !h.empty()) ImGui::Text("%s goes with it.", FileName(h).c_str()); if (r.folder) ImGui::TextUnformatted(deleteFiles ? ("It holds " + Count(deleteFiles, "file") + ".").c_str() : "It is empty.");
    int places = 0, lines = 0; for (auto& u : r.users) places += u.second; for (auto& m : r.mentions) lines += m.change;
    if (places) { ImGui::TextColored(warn, "Still used in %s:", Count(places, "place").c_str()); for (size_t i = 0; i < r.users.size() && i < 8; i++) ImGui::BulletText("%s  (%d)", r.users[i].first.c_str(), r.users[i].second); if (r.users.size() > 8) ImGui::BulletText("and %s more", Count((int)r.users.size() - 8, "file").c_str()); }
    if (lines) { ImGui::TextColored(warn, "Scripts name it in %s:", Count(lines, "line").c_str()); int n = 0; for (auto& m : r.mentions) if (m.change && n++ < 6) { const size_t s = m.before.find_first_not_of(" \t"); ImGui::BulletText("%s:%d  %s", m.file.c_str(), m.line, m.before.c_str() + s); } if (lines > 6) ImGui::BulletText("and %d more", lines - 6); }
    if (!places && !lines && !r.kinds.empty()) ImGui::TextDisabled("Nothing uses it."); if (!scenePath.empty() && AssetFiles::Within(scenePath, r.path)) ImGui::TextColored(warn, InPrefab() ? "This prefab is open. It is closed." : "This scene is open. It stays open, but is not saved anywhere any more."); ImGui::TextDisabled("It goes to the recycle bin of Windows. Undo does not bring it back.");
    if (ImGui::Button("Delete") || (!ImGui::IsWindowAppearing() && ImGui::IsKeyPressed(ImGuiKey_Enter, false))) { assetJobs.push_back([this] { ApplyDelete(); }); ImGui::CloseCurrentPopup(); } ImGui::SameLine(); if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup(); ImGui::EndPopup();
}
void Editor::ApplyDelete() {
    if (play != Play::Stopped) return; SettleAssets(); const std::string path = assetDelete.path, header = HeaderOf(path); std::string error; if (!header.empty() && !Platform::Recycle(header, error)) { LOG_ERROR("%s was not deleted. %s", FileName(header).c_str(), error.c_str()); return; } if (!Platform::Recycle(path, error)) { LOG_ERROR("%s was not deleted. %s", FileName(path).c_str(), error.c_str()); return; }
    // Nothing that is open may write the file again.
    auto gone = [&](const std::string& folder, const std::string& name, const char* ending) { return !name.empty() && AssetFiles::Within(assetDir + "/" + folder + "/" + name + ending, path); };
    CloseDeletedScripts(path); CloseDeletedGraphs(path); if (gone("materials", selectedMaterial, ".mat4d")) selectedMaterial.clear(); if (gone("animations", statesView.name, ".states4d")) statesView = {}; if (!anim.model && gone("animations", anim.clip, ".anim4d")) anim = {}; previewedSound.clear();
    std::vector<std::vector<Step>*> all{ &undo, &redo }; for (auto& w : outer) { all.push_back(&w.undo); all.push_back(&w.redo); }
    for (auto* steps : all) steps->erase(std::remove_if(steps->begin(), steps->end(), [&](Step& s) { return gone("materials", s.material, ".mat4d") || gone("animations", s.animation, ".anim4d") || gone("animations", s.states, ".states4d") || gone("terrains", Terrains::NameOf(s.terrain), ".terrain4d"); }), steps->end());
    if (InPrefab() && AssetFiles::Within(scenePath, path)) ClosePrefab(); for (size_t i = outer.size(); i-- > 0;) if (AssetFiles::Within(outer[i].path, path)) { if (i) { outer.erase(outer.begin() + i); } else { outer[i].path.clear(); outer[i].saved.clear(); } }
    while (InPrefab() && AssetFiles::Within(scenePath, path)) ClosePrefab(); if (!scenePath.empty() && AssetFiles::Within(scenePath, path)) { scenePath.clear(); saved.clear(); } if (AssetFiles::Within(projectDir, path)) projectDir = fs::u8path(path).parent_path().generic_u8string(); projectFile.clear(); ForgetAssets(); LOG_INFO("%s is in the recycle bin now", FileName(path).c_str());
}

// ---------------------------------------------------------------- files from Explorer

// The folder for a new file: the open one if files of this kind belong there.
std::string Editor::ImportFolder(const std::string& kind) const { const std::string base = assetDir + "/" + kind; return AssetFiles::Within(projectDir, base) ? projectDir : base; }
bool Editor::ImportFile(const std::string& path, const std::string& folder) {       // folder: below the one for its kind; "" is the open one
    auto into = [&](const std::string& kind) { return folder.empty() ? ImportFolder(kind) : assetDir + "/" + kind + "/" + folder; }; const std::string kind = AssetFiles::FolderFor(path);
    if (IsModelFile(path)) { OpenImportModel(path); return true; } if (IsSoundFile(path)) return !ImportSound(path, into("sounds")).empty(); if (kind == "textures") return !ImportImage(path, into(kind)).empty();
    if (kind.empty()) return false; std::string error; const std::string made = AssetFiles::CopyInto(path, into(kind), error); if (made.empty()) { LOG_WARN("%s was not imported. %s", FileName(path).c_str(), error.c_str()); return true; }
    projectDir = fs::u8path(made).parent_path().generic_u8string(); projectFile = made; const std::string now = FileName(made); LOG_INFO("Imported %s%s", FileName(path).c_str(), now == FileName(path) ? "" : (" as " + now).c_str()); return true;
}
void Editor::ImportFiles(const std::vector<std::string>& paths) {
    assetJobs.push_back([this, paths] {
        SettleAssets(); const std::string was = projectDir; std::set<std::string> unknown; int skipped = 0; std::string shown = was;      // where the last new file is
        for (auto& given : paths) {
            const fs::path p = fs::u8path(given); const std::string path = p.generic_u8string(); std::error_code ec; if (projectDir != was) shown = projectDir; projectDir = was;
            if (AssetFiles::Within(path, assetDir)) { LOG_INFO("%s is part of the project already", FileName(path).c_str()); continue; } if (AssetFiles::Within(assetDir, path)) { LOG_WARN("The folder %s holds this project itself", FileName(path).c_str()); continue; }
            if (!fs::is_directory(p, ec)) { if (!ImportFile(path, "")) unknown.insert(p.extension().empty() ? FileName(path) : p.extension().u8string()); continue; }
            std::vector<fs::path> files; bool models = false; for (fs::recursive_directory_iterator it(p, ec), end; !ec && it != end && files.size() <= 1000; it.increment(ec)) if (it->is_regular_file(ec)) { files.push_back(it->path()); models |= IsModelFile(it->path().u8string()); }
            if (files.size() > 1000) { LOG_WARN("The folder %s holds more than 1000 files, so it was not imported. Drop the parts you need.", FileName(path).c_str()); continue; } std::sort(files.begin(), files.end());
            for (auto& f : files) {          // every file goes to the folder of its kind, into a folder with the name of this one
                if (models && Assets::IsImage(f.u8string())) { skipped++; continue; } const std::string sub = f.parent_path().lexically_relative(p.parent_path()).generic_u8string(); if (!ImportFile(f.generic_u8string(), sub)) unknown.insert(f.extension().empty() ? FileName(f.u8string()) : f.extension().u8string());
            }
        }
        if (projectDir == was) projectDir = shown;
        if (skipped) LOG_INFO("%s next to 3D models came with the models. Drop them by themselves if you need them as well.", Count(skipped, "image").c_str());
        if (!unknown.empty()) { std::string list; for (auto& u : unknown) list += (list.empty() ? "" : ", ") + u; LOG_WARN("The editor does not use such files: %s", list.c_str()); } if (play == Play::Stopped) ForgetAssets();
    });
}

// ---------------------------------------------------------------- files that Explorer or another program put into the project

// Converts one file at a time, so that the editor goes on in between, and never while something else is going on.
void Editor::WatchAssets() {
    if (play != Play::Stopped || !modelFiles.empty() || !assetJobs.empty() || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) || ImGui::IsMouseDown(0)) return;
    if (assetsToConvert.empty()) { if (ImGui::GetTime() < nextAssetLook) return; nextAssetLook = ImGui::GetTime() + 1; assetsToConvert = assetWatch.Look(); if (assetsToConvert.empty()) return; if (assetsToConvert.size() > 1) LOG_INFO("%d new files in the project are being taken in...", (int)assetsToConvert.size()); }
    const AssetWatch::Item item = assetsToConvert.front(); assetsToConvert.erase(assetsToConvert.begin()); if (item.kind != AssetWatch::Elsewhere && !assetWatch.Begin(item.path)) return;
    const std::string dir = projectDir, file = projectFile; const std::string made = ConvertAsset(item); projectDir = dir; if (made.empty()) projectFile = file; assetWatch.Done(item.path, item.kind == AssetWatch::Elsewhere ? "" : made);
}
std::string Editor::ConvertAsset(const AssetWatch::Item& item) {        // what it became
    const std::string& path = item.path; std::error_code ec; const std::string name = FileName(path), rel = fs::u8path(path).lexically_relative(fs::u8path(assetDir)).parent_path().generic_u8string();
    if (item.kind == AssetWatch::Elsewhere) {        // into the folder where the editor looks for such files. The folder it is in comes along
        SettleAssets(); const std::string to = assetDir + "/" + AssetFiles::FolderFor(path) + (rel.empty() ? "" : "/" + rel); std::string error; const std::string made = AssetFiles::CopyInto(path, to, error); if (made.empty()) { LOG_WARN("%s stays where it is. %s", name.c_str(), error.c_str()); return ""; }
        if (!fs::remove(fs::u8path(path), ec)) LOG_WARN("%s is in use, so it was copied and not moved", name.c_str()); LOG_INFO("Moved %s to %s", name.c_str(), made.substr(assetDir.size() + 1).c_str()); ForgetAssets(); return made;
    }
    if (item.kind == AssetWatch::Sound) { const std::string sounds = "sounds", in = rel.compare(0, 6, sounds) ? "/" + rel : rel.substr(6); return ImportSound(path, assetDir + "/sounds" + (in == "/" ? "" : in)); }
    if (item.early) for (auto& n : Models::List()) if (auto* m = Models::Find(n); m && m->source == name) return n;        // imported by hand, before the editor kept a record
    MovementFile moves; std::string why, notes; if (ReadMovements(path, moves, why) && !moves.body) {
        std::vector<std::string> can; for (auto& n : Models::List()) if (auto* m = Models::Find(n); m && CanLearn(*m, moves)) can.push_back(n);
        if (can.empty() || (can.size() > 1 && !Human::Is(moves.skeleton))) { OpenImportModel(path); return "?"; }       // only the user knows for which one. Humanoids share theirs anyway
        const std::string who = std::find(can.begin(), can.end(), modelLearner) != can.end() ? modelLearner : can[0]; if (!AddMovements(path, who, notes, why)) { LOG_ERROR("%s: %s", name.c_str(), why.c_str()); return ""; } LOG_INFO("%s: %s The file %s was in the project folder.", who.c_str(), notes.c_str(), name.c_str()); return who;
    }
    return ImportModelFile(path, false, false) ? modelMade : "";
}
