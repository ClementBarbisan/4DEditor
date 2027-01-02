#include "Projects.h"
#include "Icons.h"
#include "Platform.h"
#include "../engine/Components.h"
#include "../engine/Json.h"
#include "../engine/Log.h"
#include "../engine/Scene.h"
#include "../game/Behaviours.h"
#include "imgui.h"
#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;
static fs::path P(const std::string& s) { return fs::u8path(s); }
static std::string ListFile(const std::string& home) { return home + "/recent_projects.json"; }
static bool Same(const std::string& a, const std::string& b) { return _wcsicmp(P(a).c_str(), P(b).c_str()) == 0; }

std::string Projects::Clean(const std::string& path) { std::error_code ec; std::string s = fs::absolute(P(path), ec).lexically_normal().generic_u8string(); while (s.size() > 3 && s.back() == '/') s.pop_back(); return s; }
std::string Projects::NameOf(const std::string& f) { std::string n = P(f).filename().u8string(); return n.empty() ? f : n; }
bool Projects::Exists(const std::string& f) { std::error_code ec; return !f.empty() && fs::is_directory(P(f + "/assets"), ec); }

bool Projects::Create(const std::string& folder, bool samples, const std::string& home, std::string& error) {
    std::error_code ec; const fs::path assets = P(folder + "/assets"); if (fs::exists(assets, ec)) { error = "There is a project in this folder already."; return false; }
    fs::create_directories(P(folder), ec); if (!fs::is_directory(P(folder), ec)) { error = "The folder could not be made. Choose another place."; return false; }
    // Built up under another name, so that a failure never leaves half a project behind.
    const fs::path part = P(folder + "/assets.new"); if (fs::exists(part, ec)) { error = "Remove the folder assets.new first. It is left over from an attempt that failed."; return false; }
    fs::create_directory(part, ec); if (ec) { error = "The folder cannot be written to. Choose another place."; return false; }
    auto fail = [&](const std::string& m) { std::error_code e; fs::remove_all(part, e); error = m; return false; };
    for (const char* d : { "scenes", "prefabs", "scripts", "materials", "textures", "models", "animations", "sounds", "shaders", "terrains" }) { fs::create_directories(part / d, ec); if (ec) return fail("The project could not be written: " + ec.message()); }
    if (samples) {
        if (!fs::is_directory(P(home + "/samples/scenes"), ec)) return fail("The examples are missing from " + home + "/samples.");
        fs::copy(P(home + "/samples"), part, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec); if (ec) return fail("The examples could not be copied: " + ec.message());
    } else { Scene s; BuildEmptyScene(s); if (!WriteTextFile((part / "scenes/Main.scene4d").generic_u8string(), s.Save().Dump())) return fail("The first scene could not be written."); }
    fs::rename(part, assets, ec); if (ec) return fail("The project could not be finished: " + ec.message()); LOG_INFO("Created the project %s", folder.c_str()); return true;
}
std::vector<std::string> Projects::Recent(const std::string& home) {
    std::vector<std::string> r; std::string text, e; Json j; if (ReadTextFile(ListFile(home), text) && Json::Parse(text, j, e)) if (auto* f = j.Find("projects")) for (auto& v : f->arr) if (!v.str.empty()) r.push_back(v.str); return r;
}
static void WriteList(const std::string& home, const std::vector<std::string>& list) { Json j = Json::MakeObject(), a = Json::MakeArray(); for (auto& p : list) a.arr.push_back(p); j.Set("projects", std::move(a)); if (!WriteTextFile(ListFile(home), j.Dump())) LOG_WARN("Could not save the list of projects"); }
void Projects::Forget(const std::string& home, const std::string& folder) { auto r = Recent(home); r.erase(std::remove_if(r.begin(), r.end(), [&](auto& p) { return Same(p, folder); }), r.end()); WriteList(home, r); }
void Projects::Remember(const std::string& home, const std::string& folder) { auto r = Recent(home); r.erase(std::remove_if(r.begin(), r.end(), [&](auto& p) { return Same(p, folder); }), r.end()); r.insert(r.begin(), folder); if (r.size() > 12) r.resize(12); WriteList(home, r); }

// ---------------------------------------------------------------- window

void ProjectWindow::Reset() { error.clear(); missing.clear(); recent = Projects::Recent(home); listed = true; if (!location[0]) snprintf(location, sizeof location, "%s", (Platform::Documents() + "/4DSpace Projects").c_str()); }
void ProjectWindow::Open(bool c) { open = true; creating = c; Reset(); }
void ProjectWindow::Pick(const std::string& picked) {
    std::string f = Projects::Clean(picked); if (!Projects::Exists(f) && Same(Projects::NameOf(f), "assets")) f = P(f).parent_path().generic_u8string();       // the assets folder itself was chosen
    error.clear(); missing.clear(); if (Projects::Exists(f)) chosen = f; else missing = f;
}
void ProjectWindow::Contents() {
    const float em = ImGui::GetFontSize(), wide = em * 30; const ImVec4 red(1, 0.5f, 0.4f, 1);
    ImGui::SeparatorText("New project");
    ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Name"); ImGui::SameLine(em * 5); ImGui::SetNextItemWidth(wide - em * 5); if (creating) { ImGui::SetKeyboardFocusHere(); creating = false; } bool go = ImGui::InputText("##name", name, sizeof name, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Place"); ImGui::SameLine(em * 5); ImGui::SetNextItemWidth(wide - em * 8); ImGui::InputText("##place", location, sizeof location); ImGui::SameLine(0, 4);
    if (ImGui::Button(ICON_FOLDER "##place", ImVec2(-FLT_MIN, 0))) { std::error_code ec; auto f = Platform::PickFolder(fs::is_directory(P(location), ec) ? location : ""); if (!f.empty()) snprintf(location, sizeof location, "%s", f.c_str()); }
    ImGui::Dummy(ImVec2(0, 0)); ImGui::SameLine(em * 5); if (ImGui::RadioButton("Empty", !samples)) samples = false; ImGui::SameLine(); if (ImGui::RadioButton("With the example scenes", samples)) samples = true;
    std::string n = name, bad; while (!n.empty() && (n.back() == ' ' || n.back() == '.')) n.pop_back(); while (!n.empty() && n[0] == ' ') n.erase(0, 1);
    if (n.empty()) bad = "Give the project a name."; else if (n.find_first_of("\\/:*?\"<>|") != std::string::npos) bad = "A name cannot contain \\ / : * ? \" < > |"; else if (!P(location).is_absolute()) bad = "Choose a place for the project."; else if (Projects::Exists(std::string(location) + "/" + n)) bad = "There is a project with this name already.";
    ImGui::Dummy(ImVec2(0, 0)); ImGui::SameLine(em * 5); ImGui::BeginDisabled(!bad.empty()); go &= bad.empty(); if (ImGui::Button(ICON_ADD "  Create Project") || go) { const std::string f = Projects::Clean(std::string(location) + "/" + n); missing.clear(); if (Projects::Create(f, samples, home, error)) chosen = f; } ImGui::EndDisabled();
    if (!bad.empty()) { ImGui::SameLine(); ImGui::TextDisabled("%s", bad.c_str()); }
    if (!error.empty()) { ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wide); ImGui::TextColored(red, "%s", error.c_str()); ImGui::PopTextWrapPos(); }

    ImGui::Spacing(); ImGui::SeparatorText("Open a project"); std::string forget;
    if (!recent.empty()) { ImGui::BeginChild("recent", ImVec2(wide, std::min((float)recent.size(), 5.0f) * (em * 2.7f + ImGui::GetStyle().ItemSpacing.y)));
        for (auto& p : recent) {
            ImGui::PushID(p.c_str()); const bool there = Projects::Exists(p); const ImVec2 at = ImGui::GetCursorScreenPos(); if (ImGui::Selectable("##p", false, ImGuiSelectableFlags_AllowOverlap, ImVec2(0, em * 2.7f))) Pick(p);
            ImGui::SetItemTooltip(there ? "Open it" : "This folder has no project any more. Click to make a new one there."); auto* dl = ImGui::GetWindowDrawList(); const float right = at.x + ImGui::GetWindowWidth() - em * 3;
            dl->PushClipRect(at, ImVec2(right, at.y + em * 2.7f), true); dl->AddText(ImVec2(at.x + 6, at.y + em * 0.15f), ImGui::GetColorU32(there ? ImGuiCol_Text : ImGuiCol_TextDisabled), (Projects::NameOf(p) + (there ? "" : "  (missing)")).c_str()); dl->AddText(ImVec2(at.x + 6, at.y + em * 1.35f), ImGui::GetColorU32(ImGuiCol_TextDisabled), p.c_str()); dl->PopClipRect();
            ImGui::SameLine(); ImGui::SetCursorPosX(ImGui::GetWindowWidth() - em * 2.6f); if (ImGui::Button("x")) forget = p; ImGui::SetItemTooltip("Take it off this list. The files stay."); ImGui::PopID();
        }
        ImGui::EndChild(); }
    if (!forget.empty()) { Projects::Forget(home, forget); recent = Projects::Recent(home); }
    if (ImGui::Button(ICON_FOLDER "  Choose a Folder...")) { auto f = Platform::PickFolder(""); if (!f.empty()) Pick(f); }
    if (!missing.empty()) {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wide); ImGui::TextWrapped("There is no project in %s yet.", missing.c_str()); ImGui::PopTextWrapPos();
        if (ImGui::Button("Create It There")) { if (Projects::Create(missing, samples, home, error)) chosen = missing; missing.clear(); }
    }
}
void ProjectWindow::Popup() {
    if (open) { ImGui::OpenPopup("Projects"); open = false; } ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f)); bool keep = true;
    if (!ImGui::BeginPopupModal("Projects", &keep, ImGuiWindowFlags_AlwaysAutoResize)) return; Contents(); if (!chosen.empty() || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup(); ImGui::EndPopup();
}
void ProjectWindow::Screen() {
    if (!listed) Reset(); auto* vp = ImGui::GetMainViewport(); ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::Begin("Welcome", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking);
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.6f); ImGui::TextUnformatted("4DSpace"); ImGui::PopFont(); ImGui::TextDisabled("Worlds with four spatial dimensions"); ImGui::Spacing(); Contents(); ImGui::End();
}
