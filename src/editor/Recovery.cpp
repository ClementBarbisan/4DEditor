// Keeps unsaved work in <project>/Recovery while the editor runs, and offers it after a crash. Every running editor has a file of its own, named after its process.
#include "Editor.h"
#include "../engine/Log.h"
#include "../engine/Prefabs.h"
#include <algorithm>
#include <ctime>
#include <windows.h>
namespace fs = std::filesystem;

static std::string Program(DWORD id) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id); if (!h) return ""; wchar_t p[2048]; DWORD n = 2048, code = 0; std::string r; if (GetExitCodeProcess(h, &code) && code == STILL_ACTIVE && QueryFullProcessImageNameW(h, 0, p, &n)) r = fs::path(p).filename().u8string(); CloseHandle(h); return r;
}
static bool Alive(const std::string& id) { const DWORD n = (DWORD)strtoul(id.c_str(), nullptr, 10); return n && n != GetCurrentProcessId() && Program(n) == Program(GetCurrentProcessId()); }     // Windows uses numbers again

void Editor::FindRecovery() {
    std::error_code ec; const std::string folder = root + "/Recovery"; recoveryFile = folder + "/" + std::to_string(GetCurrentProcessId()) + ".json"; found.clear();
    for (fs::directory_iterator it(fs::u8path(folder), ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path().extension() != ".json" || Alive(it->path().stem().u8string())) continue; std::string text, e; Json j; Recovered r; r.file = it->path().generic_u8string(); if (!ReadTextFile(r.file, text) || !Json::Parse(text, j, e)) continue;
        auto get = [&](const char* k) { auto* f = j.Find(k); return f ? f->StringOr("") : std::string(); }; r.scene = get("scene"); r.text = get("text"); r.time = get("time"); for (auto [k, to] : { std::pair("scripts", &r.scripts), std::pair("graphs", &r.graphs) }) if (auto* f = j.Find(k)) for (auto& kv : f->obj) to->push_back({ kv.first, kv.second.StringOr("") });
        if (auto* f = j.Find("before")) for (auto& x : f->arr) if (x.arr.size() == 2) r.before.push_back({ x.arr[0].StringOr(""), x.arr[1].StringOr("") });
        if (!r.text.empty() || !r.before.empty() || !r.scripts.empty() || !r.graphs.empty()) found.push_back(std::move(r));
    }
    std::sort(found.begin(), found.end(), [](auto& a, auto& b) { return a.time > b.time; });
}
void Editor::KeepRecovery(bool now) {
    if (!recovering || recoveryFile.empty() || wantsExit || (!now && ImGui::GetTime() < nextKeep)) return; nextKeep = ImGui::GetTime() + 2;
    Recovered r; if (current != saved) { r.scene = scenePath; r.text = current; } for (auto& w : outer) if (w.current != w.saved) r.before.push_back({ w.path, w.current }); ReadUnsaved(r); if (r.text.empty() && r.before.empty() && r.scripts.empty() && r.graphs.empty()) { if (!kept.empty()) ClearRecovery(); return; }
    Json j = Json::MakeObject(), a = Json::MakeObject(), b = Json::MakeObject(); j.Set("scene", r.scene); j.Set("text", r.text); if (!r.before.empty()) { Json l = Json::MakeArray(); for (auto& x : r.before) { Json p = Json::MakeArray(); p.arr.emplace_back(x.first); p.arr.emplace_back(x.second); l.arr.push_back(p); } j.Set("before", l); } for (auto& s : r.scripts) a.Set(s.first, s.second); for (auto& s : r.graphs) b.Set(s.first, s.second); j.Set("scripts", a); j.Set("graphs", b); const std::string text = j.Dump(); if (text == kept) return;
    char at[32]; const time_t t = time(nullptr); tm l{}; localtime_s(&l, &t); strftime(at, sizeof at, "%Y-%m-%d %H:%M", &l); j.Set("time", at);
    std::error_code ec; fs::create_directories(fs::u8path(root + "/Recovery"), ec); const fs::path part = fs::u8path(recoveryFile + ".tmp"); if (WriteTextFile(part.u8string(), j.Dump())) fs::rename(part, fs::u8path(recoveryFile), ec); else ec = std::make_error_code(std::errc::io_error);
    static bool told = false; if (ec && !told) { told = true; LOG_WARN("Unsaved work could not be kept in %s/Recovery.", root.c_str()); } if (!ec) kept = text; nextKeep = ImGui::GetTime() + 10;
}
void Editor::ClearRecovery() { kept.clear(); if (recoveryFile.empty()) return; std::error_code ec; fs::remove(fs::u8path(recoveryFile), ec); fs::remove(fs::u8path(root + "/Recovery"), ec); }      // the folder goes only when it is empty
void Editor::Recover(const Recovered& r) {
    auto all = r.before; if (!r.text.empty()) all.push_back({ r.scene, r.text });       // the scene, and prefabs that were open in the prefab editor
    for (auto& [path, text] : all) {
        Json j; std::string e; if (!Json::Parse(text, j, e) || !j.Find("objects")) { LOG_ERROR("The unsaved scene is damaged: %s", e.c_str()); return; }
        if (fs::u8path(path).extension() == ".prefab4d") { if (!OpenPrefab(PrefabName(path))) return; Restore(text); current = SceneText(); continue; }
        CommitAnimation(); CommitStates(); originals.clear(); seen.clear(); anim = {}; Prefabs::Forget(); Prefabs::Sync(j); scene.Load(j); selection.clear(); undo.clear(); redo.clear(); scenePath = path; current = SceneText(); saved.clear(); dirty = false;
    }
    OpenUnsaved(r); KeepRecovery(true); std::error_code ec; if (!kept.empty()) fs::remove(fs::u8path(r.file), ec); LOG_INFO("Your unsaved work from %s is back. Save it to keep it.", r.time.c_str());
}
void Editor::RecoveryDialog() {
    if (found.empty()) return; if (!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) ImGui::OpenPopup("Unsaved work"); ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f)); if (!ImGui::BeginPopupModal("Unsaved work", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    const Recovered r = found[0]; ImGui::Text("The editor stopped before everything was saved, on %s.", r.time.c_str()); ImGui::Spacing(); for (auto& x : r.before) ImGui::BulletText("%s", x.first.empty() ? "a new scene" : fs::u8path(x.first).filename().u8string().c_str()); if (!r.text.empty()) ImGui::BulletText("%s", r.scene.empty() ? "a new scene" : fs::u8path(r.scene).filename().u8string().c_str()); for (auto& s : r.scripts) ImGui::BulletText("%s", s.first.c_str()); for (auto& s : r.graphs) ImGui::BulletText("%s", s.first.c_str()); ImGui::Spacing();
    int done = 0; if (ImGui::Button("Recover")) done = 1; ImGui::SetItemTooltip("Opens it. Files change only when you save."); ImGui::SameLine(); if (ImGui::Button("Later")) done = 2; ImGui::SetItemTooltip("Asks again the next time"); ImGui::SameLine(); if (ImGui::Button("Delete")) done = 3; ImGui::SetItemTooltip("Goes on with what was saved last. The unsaved work is gone then.");
    if (done) { found.erase(found.begin()); ImGui::CloseCurrentPopup(); if (done == 1) Recover(r); if (done == 3) { std::error_code ec; fs::remove(fs::u8path(r.file), ec); fs::remove(fs::u8path(root + "/Recovery"), ec); } } ImGui::EndPopup();
}
