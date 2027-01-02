// The editor's part of C++ scripts: compiles them when they change, puts the new library in place of the old one, and stops the game when one crashes.
#include "Editor.h"
#include "CppProject.h"
#include "Icons.h"
#include "Platform.h"
#include "../engine/CppScripts.h"
#include "../engine/Log.h"
#include <windows.h>
#include <filesystem>
namespace fs = std::filesystem;
static fs::path P(const std::string& s) { return fs::u8path(s); }

void Editor::InitCpp(bool wait) {
    std::error_code ec; const std::string work = CppProject::Work(root); for (fs::directory_iterator it(P(work + "/loaded"), ec), end; !ec && it != end; it.increment(ec)) { std::error_code used; fs::remove(it->path(), used); }       // those of editors that are closed
    if (CppProject::Files(root).empty()) return; std::string built; const std::string now = CppProject::State(root), library = CppProject::Library(root, false); cpp.seen = now;
    if (ReadTextFile(library + ".txt", built) && built == now && fs::exists(P(library), ec)) { SwapCpp(); return; }
    StartCpp(); while (wait && cpp.builder.Running()) { Sleep(20); TickCpp(); }
}
void Editor::StartCpp() {
    if (cpp.builder.Running()) return; std::string e; Code::Builder::Steps steps; cpp.seen = cpp.building = CppProject::State(root); cpp.game = nullptr;
    if (CppProject::Files(root).empty()) { if (CppScripts::Loaded()) SwapCpp(); return; }
    if (!CppProject::Steps(root, false, steps, e) || !cpp.builder.Run(root, CppProject::Work(root), steps, e)) { cpp.failed = true; LOG_ERROR("The C++ scripts were not compiled: %s", e.c_str()); }
}
void Editor::TickCpp() {
    bool ok; std::string log; if (!cpp.builder.Running()) {
        if (GetTickCount64() < cpp.next) return; cpp.next = GetTickCount64() + 1000; std::error_code ec; const std::string state = CppProject::State(root); if (state != cpp.seen) { if (state == cpp.changing) StartCpp(); cpp.changing = state; return; }        // unchanged for a second: the other program has finished writing
        if (const auto t = fs::last_write_time(P(CppProject::Library(root, false)), ec); !ec && CppScripts::Loaded() && t != cpp.time && !cpp.waiting) { cpp.building = state; FinishCpp(); } return;      // Visual Studio compiled it
    }
    if (!cpp.builder.Poll(ok, log)) return;
    auto then = std::move(cpp.game); cpp.game = nullptr; if (ok && !then) { cpp.failed = false; LOG_INFO("The C++ scripts were compiled in %.1f seconds.", cpp.builder.Seconds()); FinishCpp(); return; }
    if (!ok) {
        auto list = Code::Errors(log, root); for (size_t i = 0; i < list.size() && i < 30; i++) LOG_ERROR("%s", list[i].c_str()); if (list.empty()) LOG_ERROR("%s", log.substr(log.size() > 1500 ? log.size() - 1500 : 0).c_str());
        if (!then) { cpp.failed = true; LOG_ERROR("The C++ scripts have errors. %s Double-click an error to open it in Visual Studio.", CppScripts::Loaded() ? "The last version that worked stays in use." : "Their components do nothing until that is fixed."); focusTab = "Console"; focusDelay = 1; }
    }
    if (then) then(ok);
}
void Editor::FinishCpp() {
    WriteTextFile(CppProject::Library(root, false) + ".txt", cpp.building); if (play != Play::Stopped) { cpp.waiting = true; LOG_INFO("The new C++ scripts are used as soon as you press Stop."); return; } SwapCpp();
}
// No object may be alive whose code is in the old library, so the scene is taken apart and put together again.
void Editor::SwapCpp() {
    cpp.waiting = false; std::error_code ec; const std::string library = CppProject::Library(root, false), work = CppProject::Work(root) + "/loaded"; const bool any = !CppProject::Files(root).empty();
    const bool open = renderer && !current.empty(); std::string before; auto chosen = selection; if (open) { HideAnimation(); if (dirty) CommitUndo(); before = SceneText(); originals.clear(); seen.clear(); scene.Clear(); }
    CppScripts::Unload(); static int count = 0; std::string copy = work + "/" + std::to_string(GetCurrentProcessId()) + "_" + std::to_string(count++) + ".dll", e; fs::create_directories(P(work), ec);
    if (any) { cpp.time = fs::last_write_time(P(library), ec); fs::copy_file(P(library), P(copy), fs::copy_options::overwrite_existing, ec); if (ec) LOG_ERROR("The C++ scripts could not be loaded: %s", ec.message().c_str()); else if (!CppScripts::Load(copy, e)) { cpp.failed = true; LOG_ERROR("The C++ scripts could not be loaded: %s", e.c_str()); } }
    if (open) { Restore(before); selection = chosen; const std::string now = SceneText(); if (saved == current) saved = now; current = now; thumbnails.clear(); }       // values that are new in a script are no change of the scene
}
// Compiles for a finished game first, if there are C++ scripts, and then goes on with `then`.
void Editor::PrepareGame(const BuildSettings& b, std::function<void(bool, const std::string&)> then) {
    if (CppProject::Files(root).empty()) { then(true, ""); return; } if (cpp.builder.Running()) cpp.builder.Stop(); std::string e, player; Code::Builder::Steps steps; const bool windows = b.target == 0; if (dirty) CommitUndo();
    if (windows) player = CppProject::Library(root, true); if (!(windows ? CppProject::Steps(root, true, steps, e) : CppProject::PlayerSteps(home, root, b.target == 2, b.vulkan, steps, player, e)) || !cpp.builder.Run(windows ? root : home, CppProject::Work(root), steps, e)) { LOG_ERROR("%s", e.c_str()); then(false, e); return; }
    cpp.game = [then, player](bool ok) { then(ok, ok ? player : "the C++ scripts could not be compiled. See the Console."); };
}
bool Editor::RunGuarded(const std::function<void()>& f) {
    if (!CppScripts::Loaded()) { f(); return true; } std::string problem; if (CppScripts::Guarded(f, problem)) return true; LogPrefix.clear(); scene.awake = false; for (auto& g : guests) g->scene.awake = false;      // no more of these scripts, not even OnDisable
    LOG_ERROR("%s", problem.c_str()); LOG_ERROR("The game was stopped because of this C++ script. The editor and your scene are safe."); if (!CppScripts::Guarded([&] { StopPlay(); }, problem)) play = Play::Stopped; focusTab = "Console"; focusDelay = 1; return false;
}

bool Editor::EditCppScript(const std::string& type, bool declaration) {
    const auto p = Code::FindScript(assetDir + "/scripts", type, declaration); if (!p.line) return false; OpenCpp(p.file, p.line); return true;
}
void Editor::OpenCpp(const std::string& file, int line) {
    std::string e; if (!CppProject::Write(root, e) || !CppProject::WriteHeaders(root, e) || !Code::Open(root, { file, line }, e, "Scripts")) LOG_ERROR("%s", e.c_str()); else if (!file.empty()) LOG_INFO("Opening %s in Visual Studio. It is compiled when you save it.", P(file).filename().u8string().c_str());
}
void Editor::AttachCppScript(GameObject& o, const std::string& file) {
    const auto types = CppProject::TypesIn(file); if (types.empty()) { LOG_ERROR("%s has no line SCRIPT(Name), so there is nothing to attach.", P(file).filename().u8string().c_str()); return; }
    for (auto& t : types) { if (o.Add(t)) continue; auto m = std::make_unique<MissingComponent>(); m->type = t; m->data = Json::MakeObject(); m->data.Set("type", t); m->data.Set("enabled", true); m->owner = &o; o.components.push_back(std::move(m)); }      // becomes the real one once it is compiled
    Changed();
}
void Editor::CreateCppScript(const std::string& name, GameObject* attachTo) {
    const std::string file = assetDir + "/scripts/" + name + ".cpp", header = assetDir + "/scripts/" + name + ".h"; std::error_code ec; const bool had = fs::exists(P(header), ec);       // a header that is there already stays
    auto put = [](const std::string& to, std::string text) { for (size_t p = 0; (p = text.find('\n', p)) != std::string::npos; p += 2) text.replace(p, 1, "\r\n"); if (WriteTextFile(to, text)) return true; LOG_ERROR("Could not create %s", to.c_str()); return false; };
    if ((!had && !put(header, CppProject::Header(name))) || !put(file, CppProject::Source(name))) return; if (attachTo) AttachCppScript(*attachTo, file); OpenCpp(file, 1); StartCpp();
}
void Editor::CppMenu() {
    ImGui::SeparatorText("C++ scripts of this project"); if (ImGui::MenuItem(ICON_ADD "  New C++ Script...")) OpenNewCpp(true);
    for (auto& f : CppProject::Files(root)) if (ImGui::MenuItem((ICON_CODE "  " + f).c_str())) OpenCpp(assetDir + "/scripts/" + f, 1);
    const bool any = !CppProject::Files(root).empty(); if (ImGui::MenuItem("Open in Visual Studio", nullptr, false, any)) OpenCpp("", 0);
    if (ImGui::MenuItem("Compile Now", nullptr, false, any && !cpp.builder.Running())) StartCpp(); ImGui::SetItemTooltip("Happens by itself whenever you save a C++ script");
}
