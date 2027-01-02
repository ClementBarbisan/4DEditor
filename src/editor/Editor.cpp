// Editor shell: menus, toolbar, hierarchy, project, console, undo, scene files and game builds.
#include "Editor.h"
#include "ObjectTools.h"
#include "FrameTimes.h"
#include "ModelBreak.h"
#include "AssetFiles.h"
#include "../engine/Layers.h"
#include "../engine/RunOrder.h"
#include "../engine/Actions.h"
#include "../engine/Animation.h"
#include "../engine/Humanoid.h"
#include "../engine/Model.h"
#include "../engine/Assets.h"
#include "../engine/Convex4D.h"
#include "../engine/CppScripts.h"
#include "../engine/CustomShader.h"
#include "../engine/UI.h"
#include "CppProject.h"
#include "../engine/Particles.h"
#include "../engine/App.h"
#include "../engine/Results.h"
#include "../engine/Saves.h"
#include "../engine/Input.h"
#include "../engine/VR.h"
#include "../vr/Session.h"
#include "Export.h"
#include "../engine/Log.h"
#include "../engine/Material.h"
#include "../engine/Prefabs.h"
#include "../engine/Script.h"
#include "../game/Behaviours.h"
#include "Icons.h"
#include "ModelImport.h"
#include "Platform.h"
#include "imgui_internal.h"
#include <deque>
#include <map>
#include <set>
#include <filesystem>

namespace fs = std::filesystem;

static std::string U8(const fs::path& p) { auto s = p.generic_u8string(); return std::string(s.begin(), s.end()); }
static fs::path P(const std::string& s) { return fs::u8path(s); }

enum { Desktop, Web, Quest }; static const char* const kPlatforms[] = { "windows", "web", "quest" };
void Editor::Init(Renderer* r, const std::string& projectRoot, const std::string& editorHome, const EditorStartup& st) {
    ownClipboard = st.automated;
    home = projects.home = editorHome; { std::error_code e2; showStats = !fs::exists(P(home + "/hide_stats"), e2); }
    renderer = r; root = projectRoot; assetDir = root + "/assets";
    std::error_code ec;
    fs::create_directories(P(assetDir + "/scenes"), ec); fs::create_directories(P(assetDir + "/prefabs"), ec); fs::create_directories(P(assetDir + "/scripts"), ec);
    fs::create_directories(P(assetDir + "/materials"), ec); fs::create_directories(P(assetDir + "/textures"), ec); fs::create_directories(P(assetDir + "/models"), ec); fs::create_directories(P(assetDir + "/animations"), ec); fs::create_directories(P(assetDir + "/sounds"), ec); fs::create_directories(P(assetDir + "/shaders"), ec); projectDir = assetDir;
    Code::RemoveOld(); Assets::SetRoot(assetDir); Prefabs::Forget(); recovering = !st.automated || st.recovery; Actions::LoadProject(); Layers::LoadProject(); RunOrder::LoadProject(); Results::SetFolder(root + "/Results"); Saves::SetFolder(root + "/Saves");
    InitCpp(st.automated);
    std::string first = st.scene.empty() ? assetDir + "/scenes/Sample.scene4d" : U8(fs::absolute(P(st.scene), ec).lexically_normal());
    if (st.scene.empty() && !fs::exists(P(first), ec)) { first = assetDir + "/scenes/Main.scene4d"; if (!fs::exists(P(first), ec)) { auto all = SceneFiles(); first = all.empty() ? "" : all[0]; } }
    if (first.empty() || !OpenScene(first)) NewScene();
    if (recovering) FindRecovery(); assetWatch.Open(assetDir, root + "/imported.json");
    LOG_INFO("4DSpace ready. Hold the right mouse button in the Scene view to fly; press Play to walk around.");
    if (!st.select.empty()) if (auto* o = scene.Find(st.select)) selection = { o->id };
    playInVR = st.vr || st.vrSimulated; vrSimulated = st.vrSimulated;
    if (st.mode == "projection") viewMode = ViewMode::Projection; else if (st.mode == "both") viewMode = ViewMode::Both;
    if (st.tool == "rotate") tool = Tool::Rotate; else if (st.tool == "scale") tool = Tool::Scale; else if (st.tool == "sculpt") tool = Tool::Sculpt;
    if (st.hasCam) { camPos = st.camPos; camHeading = RotatePlane(XZ, -st.yaw * kDeg) * RotatePlane(ZW, -st.turnW * kDeg); camPitch = st.pitch; }
    testPlayers = std::clamp(st.players, 1, 4); testDelay = st.delay; if (st.play) { StartPlay(); if (st.control > 0) { testControl = true; testFocus = std::min(st.control - 1, (int)guests.size()); } PlayerScene(testFocus).gameInput = true; }
    if (!st.file.empty()) { projectFile = assetDir + "/" + st.file; projectDir = U8(P(projectFile).parent_path()); }
    if (!st.material.empty()) { selection.clear(); selectedMaterial = st.material; projectDir = assetDir + "/materials"; }
    if (!st.script.empty()) OpenScriptFile(st.script);
    if (!st.import.empty() && !ImportModelFile(st.import, true, false)) LOG_ERROR("Nothing was imported.");
    if (!st.rig.empty()) { std::string name = st.rig.substr(0, st.rig.find('=')), error; if (name == "Mannequin" && !MakeMannequin(name, error)) LOG_ERROR("%s", error.c_str()); OpenRig(name); if (st.rig.size() > name.size()) { const std::string m = st.rig.substr(name.size() + 1); size_t i = rig.model.skeleton.clips.size(); for (size_t k = 0; k < i; k++) if (rig.model.skeleton.clips[k].name == m) rig.movement = (int)k; for (auto& n : Human::Movements()) { if (n == m) rig.movement = (int)i; i++; } } }
    if (!st.prefab.empty()) EditPrefab(st.prefab);
    if (!st.animation.empty()) OpenAnimationAt(st.animation);
    if (!st.focusTab.empty()) { focusTab = st.focusTab; focusDelay = 4; }
    if (!st.code.empty()) EditCode(st.code, false); if (st.rebuild) StartBuild(Code::Builder::Editor);
    if (!st.buildTo.empty()) {
        BuildSettings b = LoadBuildSettings(); b.name = U8(P(st.buildTo).filename()); b.target = Desktop; for (int i = 0; i < 3; i++) if (st.platform == kPlatforms[i]) b.target = i; b.vulkan = st.graphics == "vulkan"; std::string m;
        if (!st.scene.empty()) b.start = scenePath; bool done = false;
        PrepareGame(b, [&](bool ok, const std::string& player) { done = true; if (ok) BuildGame(b, st.buildTo, false, m, player); else LOG_ERROR("Build failed: %s", player.c_str()); }); while (!done) { Sleep(20); TickCpp(); }
    }
}

// ---------------------------------------------------------------- frame

void Editor::DockLayout(ImGuiID dock) {
    static bool first = true; if (first && !ImGui::FindWindowSettingsByID(ImHashStr("States"))) settle = 5; first = false;      // panels that are new to a layout come up in front; the project belongs there
    if (ImGui::DockBuilderGetNode(dock) && !resetLayout) return; settle = 5;
    resetLayout = false;
    ImGui::DockBuilderRemoveNode(dock);
    ImGui::DockBuilderAddNode(dock, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dock, ImGui::GetMainViewport()->WorkSize);
    ImGuiID mid = dock, right, left, bottom, rightBottom;
    ImGui::DockBuilderSplitNode(mid, ImGuiDir_Right, 0.24f, &right, &mid);
    ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.36f, &rightBottom, &right);
    ImGui::DockBuilderSplitNode(mid, ImGuiDir_Down, 0.24f, &bottom, &mid);
    ImGui::DockBuilderSplitNode(mid, ImGuiDir_Left, 0.22f, &left, &mid);
    ImGui::DockBuilderDockWindow("Hierarchy", left);
    ImGui::DockBuilderDockWindow("Scene", mid); ImGui::DockBuilderDockWindow("Game", mid); ImGui::DockBuilderDockWindow("Script", mid); ImGui::DockBuilderDockWindow("Shader Graph", mid); ImGui::DockBuilderDockWindow("States", mid);
    ImGui::DockBuilderDockWindow("Inspector", right); ImGui::DockBuilderDockWindow("4D Preview", rightBottom);
    ImGui::DockBuilderDockWindow("Project", bottom); ImGui::DockBuilderDockWindow("Console", bottom); ImGui::DockBuilderDockWindow("Particles", bottom); ImGui::DockBuilderDockWindow("Animation", bottom);
    ImGui::DockBuilderFinish(dock);
    if (focusTab.empty()) focusTab = "Scene";   // keep a tab that was asked for already
    focusDelay = 3;
}

std::string Editor::Describe() const {
    std::string s = "objects " + std::to_string([&] { int n = 0; scene.ForEach([&](GameObject&) { n++; }); return n; }()) +
        ", undo " + std::to_string(undo.size()) + ", " + (play == Play::Stopped ? "stopped" : play == Play::Playing ? "playing" : "paused") + ", " + (current != saved ? "modified" : "saved");
    for (auto& g : guests) { const auto& n = *g->scene.net; int own = 0, all = 0; g->scene.ForEach([&](GameObject& o) { all++; own += n.OwnerOf(o) == n.me; }); s += ", player " + std::to_string(n.me) + (n.state == NetSession::Running ? " in " : " not in ") + g->scene.name + " with " + std::to_string(all) + " objects, " + std::to_string(own) + " its own"; }
    if (auto* o = Primary()) {
        Vec4 p = o->WorldPosition(), c = o->transform.scale; Angles6 a = ToAngles(o->transform.rotation); char b[320];
        snprintf(b, sizeof b, ", selected %d '%s' pos %.2f %.2f %.2f %.2f rot %.1f %.1f %.1f %.1f %.1f %.1f scale %.2f %.2f %.2f %.2f", (int)selection.size(), o->name.c_str(),
                 p.x, p.y, p.z, p.w, a.a[0], a.a[1], a.a[2], a.a[3], a.a[4], a.a[5], c.x, c.y, c.z, c.w);
        s += b;
    }
    char cam[96]; snprintf(cam, sizeof cam, ", camera W %.2f", camPos.w);
    return s + cam + ", scene " + scene.name + ", score " + std::to_string(scene.score);
}

void Editor::Frame(float dt) {
    if (assetRenameNow) ApplyRename(); if (!assetJobs.empty()) RunAssetJobs(); WatchAssets();
    Audio::SetPaused(play == Play::Paused && !stepOnce);
    if (play == Play::Playing || stepOnce) {
        float step = stepOnce ? 1 / 60.0f : std::min(dt, 0.1f);
        if (wire) wire->now += step; testFocus = std::min(testFocus, (int)guests.size());
        for (int i = 0; i <= (int)guests.size(); i++) {
            if (!guests.empty()) LogPrefix = "[Player " + std::to_string(i + 1) + "] "; Scene& s = PlayerScene(i); Physics4D& p = i ? guests[i - 1]->physics : physics; if (i != testFocus) s.gameInput = false;
            if (!RunGuarded([&] { { FrameTimes::Measure m(FrameTimes::Logic); s.Update(step); } { FrameTimes::Measure m(FrameTimes::Physics); p.Update(s, step); } SwitchSceneIfRequested(s, p); })) break;
        }
        LogPrefix.clear(); Audio::SetAudience(guests.empty() ? nullptr : &PlayerScene(testFocus));
        stepOnce = false; if (App::IsQuitting() && play != Play::Stopped) { LOG_INFO("The game has quit."); StopPlay(); }
    }
    if (play != Play::Stopped && VR::IsActive()) { FrameTimes::Measure m(FrameTimes::Drawing); FrameTimes::MeasureGame g; RenderVR(*renderer, scene, play == Play::Paused ? "Paused in the editor" : ""); }
    selection.erase(std::remove_if(selection.begin(), selection.end(), [&](uint64_t id) { return !scene.Find(id); }), selection.end());

    if (!selection.empty()) selectedMaterial.clear();
    PreviewParticles(dt);
    if (ImGui::GetTime() > nextRefresh) {        // pick up files changed by other programs
        nextRefresh = ImGui::GetTime() + 1; if (materialDirty.empty()) Materials::Refresh(); if (animationDirty.empty()) Animations::Refresh(); if (statesDirty.empty()) StateMachines::Refresh(); if (terrainDirty.empty() && !sculpt.active) Terrains::Refresh(); Sounds::Refresh();
        bool fresh = Shaders::Refresh(); if (renderer->RefreshTextures() || fresh) thumbnails.clear();
    }

    MenuBar(); Toolbar(); StatusBar();
    ImGuiID dock = ImGui::GetID("MainDock");
    DockLayout(dock);
    ImGui::DockSpaceOverViewport(dock, ImGui::GetMainViewport());
    HierarchyPanel(); InspectorPanel(); ProjectPanel(); ConsolePanel();
    ImGui::SetNextWindowSize(ImVec2(400, 300), ImGuiCond_FirstUseEver);
    ScenePanel(dt); GamePanel(); ScriptPanel(); GraphPanel(dt); PreviewPanel(dt); ParticlePanel(); AnimationPanel(dt); StatesPanel();
    if (focusDelay > 0 && --focusDelay == 0) ImGui::SetWindowFocus(focusTab.c_str());
    if (settle > 0 && --settle == 0) { ImGui::SetWindowFocus("Project"); if (focusTab.empty()) focusTab = "Scene"; focusDelay = 1; }     // back to where it was in the next frame
    projects.Popup(); if (!projects.chosen.empty()) { std::string next = std::move(projects.chosen); projects.chosen.clear(); if (next != root) { nextProject = next; RequestExit(); } }
    CheckBuild(); TickCpp(); Code::Tick(); InputWindow(); LayersWindow(); OrderWindow(); BuildDialog(); UnsavedDialog(); NewScriptDialog(); NewMaterialDialog(); RenameDialog(); DeleteDialog(); ModelDialog(); BreakDialog(); RigDialog(dt); RecoveryDialog();
    if (openAbout) { ImGui::OpenPopup("About 4DSpace"); openAbout = false; }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("About 4DSpace", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("4DSpace: an engine and editor for worlds with four spatial dimensions.");
        ImGui::TextDisabled("UI: Dear ImGui %s", IMGUI_VERSION);
        if (ImGui::Button("Close")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    Shortcuts();
    if (!materialDirty.empty() && !ImGui::IsAnyItemActive()) CommitMaterial();
    if (!animationDirty.empty() && !ImGui::IsAnyItemActive() && gizmoActive < 0) CommitAnimation();
    if (!statesDirty.empty() && !ImGui::IsAnyItemActive()) CommitStates();
    if (dirty && !ImGui::IsAnyItemActive() && gizmoActive < 0) { KeepInPrefab(); CommitUndo(); }
    KeepRecovery(false);
}

// The editor's own C++ code, when it runs from its source folder.
void Editor::CodeMenu() {
    if (!ImGui::BeginMenu("Code")) return; const bool source = Code::HasSource(home); 
    CppMenu(); ImGui::SeparatorText("The editor itself"); std::string e; if (ImGui::MenuItem("Open C++ Project in Visual Studio", nullptr, false, source) && !Code::Open(home, {}, e)) LOG_ERROR("%s", e.c_str());
    if (!source) ImGui::TextDisabled("This editor runs without its source code.\nGet the source folder to change it. Scripts need none of this.");
    static std::vector<std::string> types; if (ImGui::IsWindowAppearing()) { types.clear(); for (auto& t : ComponentTypes()) if (t.category == "Scripts" && t.name != "LuaScript" && !Code::FindScript(assetDir + "/scripts", t.name).line) types.push_back(t.name); }
    for (auto& t : types) if (ImGui::MenuItem(t.c_str(), nullptr, false, source)) EditCode(t, false);
    ImGui::Separator();
    if (ImGui::MenuItem("Rebuild and Restart", "Ctrl+Shift+B", false, source && !builder.Running())) StartBuild(Code::Builder::Editor); ImGui::SetItemTooltip("Saves your work, compiles the C++ code and starts the editor again with it");
    if (ImGui::MenuItem("Rebuild Web and Quest Players", nullptr, false, source && !builder.Running())) StartBuild(Code::Builder::Players); ImGui::SetItemTooltip("Games for the web and the Quest use C++ changes only after this. It needs Python, Emscripten and the Android NDK.");
    if (builder.Running() && ImGui::MenuItem("Stop Building")) { builder.Stop(); LOG_INFO("Building was stopped."); } ImGui::EndMenu();
}
void Editor::EditCode(const std::string& type, bool declaration) {
    if (EditCppScript(type, declaration)) return; const Code::Place p = Code::Find(home, type, declaration); std::string e; if (!p.line) { LOG_ERROR("The code of %s was not found.", type.c_str()); return; }
    if (Code::Open(home, p, e)) LOG_INFO("Opening %s, line %d, in Visual Studio.", U8(P(p.file).lexically_relative(P(home))).c_str(), p.line); else LOG_ERROR("%s", e.c_str());
}
void Editor::StartBuild(Code::Builder::Kind kind) {
    if (std::string e; !builder.Start(home, kind, e)) { LOG_ERROR("Building did not start: %s", e.c_str()); return; }
    LOG_INFO(kind == Code::Builder::Editor ? "Building the C++ code. You can go on working; the editor starts again when it is done." : "Building the players for the web and the Quest.");
}
void Editor::CheckBuild() {
    bool ok; std::string log; if (!builder.Poll(ok, log)) return;
    if (!ok) {
        auto list = Code::Errors(log, home); for (size_t i = 0; i < list.size() && i < 30; i++) LOG_ERROR("%s", list[i].c_str()); if (list.empty()) LOG_ERROR("%s", log.substr(log.size() > 1500 ? log.size() - 1500 : 0).c_str());
        LOG_ERROR("Building failed. The editor goes on as it was. Double-click an error to open it in Visual Studio."); focusTab = "Console"; focusDelay = 1; return;
    }
    if (builder.What() == Code::Builder::Players) { LOG_INFO("The web and Quest players are up to date. Games built from now on use them."); return; }
    LOG_INFO("The C++ code was built in %.0f seconds. Starting the editor again.", builder.Seconds()); if (play != Play::Stopped) StopPlay(); if (dirty) CommitUndo(); if (!materialDirty.empty()) CommitMaterial(); if (!animationDirty.empty()) CommitAnimation(); CommitStates();
    while (InPrefab() && (current == saved || Save(false))) ClosePrefab(); if (InPrefab()) { swapProgram = true; nextProject = root; nextScene = outer[0].path; RequestExit(); return; }
    SaveAllScripts(); SaveAllGraphs(); if (!scenePath.empty() && current != saved) Save(false); swapProgram = true; nextProject = root; nextScene = scenePath; RequestExit();       // it still asks about a scene without a name
}

// The project's controls. They are kept in assets/input.json and are part of built games.
void Editor::InputWindow() {
    if (focusTab == "Input") inputOpen = true; if (!inputOpen) return; const float em = ImGui::GetFontSize(); auto* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(em * 42, std::min(em * 46, vp->WorkSize.y * 0.85f)), ImGuiCond_FirstUseEver); ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    if (ImGui::Begin("Input", &inputOpen)) { static Actions::Map edited; static bool pendingSave = false; if (!pendingSave) edited = Actions::Project(); if (ControlsEditor(edited, Actions::Defaults(), true)) pendingSave = true; if (pendingSave && !ImGui::IsAnyItemActive()) { pendingSave = false; Actions::SaveProject(edited); } }
    ImGui::End(); if (!inputOpen) StopListening();
}

void Editor::Shortcuts() {
    if (ListeningForKey()) return;
    if (drop.id) return;         // it is not part of the scene yet
    ImGuiIO& io = ImGui::GetIO();
    // Works even while the game has the mouse and keyboard.
    if (!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_P)) { if (play == Play::Stopped) StartPlay(); else StopPlay(); return; }
    if (play == Play::Stopped && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_P)) { StartPlay(true); return; }
    if (scriptFocused || graphFocused || io.WantTextInput || flying || scene.gameInput || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) return;
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S)) Save(false);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S)) Save(true);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_N)) Guard([this] { NewScene(); });
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_B)) OpenBuildDialog();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_B) && Code::HasSource(home) && !builder.Running()) StartBuild(Code::Builder::Editor);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z)) Undo();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y)) Redo();
    if (!projectFocused && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D)) DuplicateSelection();
    if (!projectFocused && !animationFocused && !statesFocused) {
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C)) CopySelection(); if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_X)) CutSelection(); if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V)) PasteObjects(false);
        if (ImGui::IsKeyPressed(ImGuiKey_F2, false)) RenameObject(); if (ImGui::IsKeyPressed(ImGuiKey_End, false)) DropToFloor(); if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_F)) AlignWithView();
    }
    if (!animationFocused && !statesFocused && !projectFocused && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) DeleteSelection();
    if (io.KeyCtrl || io.KeyAlt) return;
    if (Input::Pressed(Key::Q)) tool = Tool::Select;
    if (Input::Pressed(Key::W)) tool = Tool::Move;
    if (Input::Pressed(Key::E)) tool = Tool::Rotate;
    if (Input::Pressed(Key::R)) tool = Tool::Scale;
    if (Input::Pressed(Key::T)) tool = Tool::Sculpt;
    if (Input::Pressed(Key::F)) Focus();
}

// Turns an object into a player. It replaces a controller the object has; other players and cameras of the scene are
// switched off, since only one of them can be in charge.
void Editor::AddPlayerController(GameObject& o, const std::string& type) {
    PlayerController* old = o.Get<PlayerController>(); Component* made = o.Add(type); if (!made) return;
    if (old) {
        Json j = WriteFields([&](Visitor& v) { old->Reflect(v); }); ReadFields(j, [&](Visitor& v) { made->Reflect(v); });
        o.components.erase(std::find_if(o.components.begin(), o.components.end(), [&](auto& c) { return c.get() == old; }));
    }
    CompletePlayer(scene, o);
    scene.ForEach([&](GameObject& p) { if (&p != &o && p.IsActiveInHierarchy() && p.Get<PlayerController>()) { p.active = false; LOG_INFO("Switched off '%s', since '%s' is the player now", p.name.c_str(), o.name.c_str()); } });
    scene.ForEach([&](GameObject& c) { auto* k = c.Get<Camera>(); if (k && k->enabled && c.IsActiveInHierarchy() && !c.IsDescendantOf(&o)) { k->enabled = false; LOG_INFO("Switched off the camera '%s', since '%s' has its own", c.name.c_str(), o.name.c_str()); } });
}

void Editor::CreateMenu(GameObject* parent) {
    const int bone = createOnBone; auto done = [&](GameObject* o) { if (bone >= 0 && parent) PutOnBone(*o, *parent, bone); Select(o->id); Changed(); };
    if (ImGui::MenuItem("Empty Object")) done(Spawn("GameObject", parent));
    if (ImGui::BeginMenu("4D Shape")) {
        for (auto& m : MeshNames()) if (ImGui::MenuItem(m.c_str())) {
            auto* o = Spawn(m, parent); o->Add<MeshRenderer>()->mesh = m;
            auto* c = o->Add<Collider>();
            c->shape = Collider::For(m);
            if (m == "Terrain") o->transform.scale = { 60, 5, 60, 60 };
            done(o);
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Physics Object")) {
        for (auto& m : MeshNames()) if (m != "Terrain" && ImGui::MenuItem(m.c_str())) {
            auto* o = Spawn(m, parent); o->Add<MeshRenderer>()->mesh = m;
            o->Add<Collider>()->shape = Collider::For(m); o->Add<Rigidbody>(); done(o);
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Joined Objects")) {
        auto part = [&](GameObject* in, const char* name, const char* mesh, Vec4 at, Vec4 size, bool falls) { auto* o = scene.Create(name, in); o->transform.position = at; o->transform.scale = size; auto* r = o->Add<MeshRenderer>(); r->mesh = mesh; r->color = { 0.62f, 0.48f, 0.34f, 1 }; auto* c = o->Add<Collider>(); c->shape = Collider::For(mesh); if (falls) o->Add<Rigidbody>(); return o; };
        if (ImGui::MenuItem("Door")) { auto* g = Spawn("Door", parent); part(g, "Post", "Tesseract", { -0.75f, 0, 0, 0 }, { 0.15f, 2.2f, 0.15f, 2 }, false); auto* d = part(g, "Panel", "Tesseract", { 0, 0, 0, 0 }, { 1.3f, 2, 0.1f, 2 }, true); auto* j = d->Add<Joint>(); j->to = "Post"; j->anchor = { -0.5f, 0, 0, 0 }; j->min = -110; j->max = 110; d->Get<Rigidbody>()->angularDamping = 1.5f; done(g); }
        if (ImGui::MenuItem("Weight on a Rope")) { auto* g = Spawn("Rope", parent); part(g, "Hook", "Hypersphere", { 0, 2, 0, 0 }, Vec4(1, 1, 1, 1) * 0.25f, false); auto* w = part(g, "Weight", "Hypersphere", { 1, 0, 0, 0 }, Vec4(1, 1, 1, 1) * 0.8f, true); auto* j = w->Add<Joint>(); j->kind = Joint::Rope; j->to = "Hook"; j->thickness = 0.06f; done(g); }
        if (ImGui::MenuItem("Chain")) { auto* g = Spawn("Chain", parent); part(g, "Link 0", "Hypersphere", { 0, 2, 0, 0 }, Vec4(1, 1, 1, 1) * 0.25f, false); for (int i = 1; i <= 8; i++) { auto* l = part(g, ("Link " + std::to_string(i)).c_str(), "Tesseract", { 0.4f * i - 0.2f, 2, 0, 0 }, { 0.36f, 0.12f, 0.12f, 0.3f }, true); auto* j = l->Add<Joint>(); j->kind = Joint::Ball; j->to = "Link " + std::to_string(i - 1); j->anchor = { -0.55f, 0, 0, 0 }; } done(g); }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Terrain to Shape")) {
        if (ImGui::MenuItem("Flat")) if (auto* o = NewTerrain(Terrains::Flat, 64, parent)) done(o);
        if (ImGui::MenuItem("Flat, Fine Detail")) if (auto* o = NewTerrain(Terrains::Flat, 96, parent)) done(o);
        if (ImGui::MenuItem("Hills")) if (auto* o = NewTerrain(Terrains::Hills, 64, parent)) done(o);
        if (auto all = Terrains::List(); !all.empty()) { ImGui::SeparatorText("Of this project"); for (auto& n : all) if (ImGui::MenuItem(n.c_str())) if (auto* o = AddTerrain(n, parent)) done(o); }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("3D Model")) {
        for (auto& m : Models::List()) if (ImGui::MenuItem(m.c_str())) if (auto* o = AddModel(m, parent)) done(o);
        ImGui::Separator(); if (ImGui::MenuItem("Import...")) { auto f = Platform::OpenModel(); if (!f.empty()) OpenImportModel(f); } ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Humanoid")) { HumanoidMenu(parent); ImGui::EndMenu(); }
    if (ImGui::MenuItem("Directional Light")) { auto* o = Spawn("Directional Light", parent); o->transform.rotation = RotatePlane(YZ, -40 * kDeg); o->Add<Light>(); done(o); }
    if (ImGui::MenuItem("Point Light")) { auto* o = Spawn("Point Light", parent); auto* l = o->Add<Light>(); l->type = Light::Point; l->intensity = 6; done(o); }
    if (ImGui::BeginMenu("Particles")) { for (int i = 0; i < ParticlePresets::count; i++) if (ImGui::MenuItem(ParticlePresets::names[i])) SpawnParticles(i, parent); ImGui::EndMenu(); }
    if (ImGui::MenuItem("Sound")) { auto* o = Spawn("Sound", parent); o->Add<AudioSource>(); done(o); }
    if (ImGui::BeginMenu("UI")) { UIMenu(parent, done); ImGui::EndMenu(); }
    if (ImGui::MenuItem("Infinite Plane")) { auto* o = Spawn("Infinite Plane", parent); o->transform.position = {}; o->Add<Collider>()->shape = Collider::Plane; done(o); } ImGui::SetItemTooltip("An invisible ground or wall without an end, in every direction and along W");
    if (ImGui::MenuItem("Endless Space")) { auto* o = Spawn("Endless Space", parent); o->transform.position = {}; o->Add<EndlessSpace>(); done(o); } ImGui::SetItemTooltip("Repeats the scene on all sides. Who leaves on one side comes back in on the opposite one");
    if (ImGui::MenuItem("Fullscreen Effect")) { auto* o = Spawn("Fullscreen Effect", parent); o->Add<FullscreenEffect>(); done(o); }
    if (ImGui::MenuItem("Camera")) { auto* o = Spawn("Camera", parent); o->SetWorldRotation(SceneCamera().basis); if (!scene.FindWithTag(kMainCamera) && !FindGameCamera(scene)) o->tag = kMainCamera; o->Add<Camera>(); done(o); }
    if (ImGui::BeginMenu("Player")) {
        for (int third = 0; third < 2; third++) if (ImGui::MenuItem(third ? "Third Person" : "First Person")) { auto* o = Spawn("Player", parent); AddPlayerController(*o, third ? "ThirdPersonController" : "FirstPersonController"); done(o); }
        if (ImGui::MenuItem("Start Spot")) { auto* o = Spawn("Start Spot", parent); o->Add<StartSpot>(); done(o); } ImGui::SetItemTooltip("The player, which is a prefab, appears here when the scene starts");
        ImGui::EndMenu();
    }
    ImGui::Separator();
    if (ImGui::MenuItem(ICON_CODE "  Lua Script...")) { if (parent) Select(parent->id); OpenNewScript(Primary() != nullptr); }
    if (ImGui::MenuItem(ICON_CODE "  C++ Script...")) { if (parent) Select(parent->id); OpenNewCpp(Primary() != nullptr); }
}

void Editor::MenuBar() {
    if (!ImGui::BeginMainMenuBar()) return;
    bool stopped = play == Play::Stopped;
    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("New Project...", nullptr, false, stopped)) projects.Open(true);
        if (ImGui::MenuItem("Open Project...", nullptr, false, stopped)) projects.Open(false);
        ImGui::Separator();
        if (ImGui::MenuItem("New Scene", "Ctrl+N", false, stopped)) Guard([this] { NewScene(); });
        if (ImGui::MenuItem("Open Scene...", nullptr, false, stopped)) Guard([this] { auto p = Platform::OpenFile(assetDir + "/scenes"); if (!p.empty()) OpenScene(p); });
        if (ImGui::MenuItem("Save", "Ctrl+S", false, stopped)) Save(false);
        if (ImGui::MenuItem("Save As...", "Ctrl+Shift+S", false, stopped && !InPrefab())) Save(true);
        ImGui::Separator();
        if (ImGui::MenuItem("Load Sample Scene", nullptr, false, stopped)) Guard([this] { NewScene(); WriteSampleScripts(Scripts::Folder()); BuildSampleScene(scene); undo.clear(); current = SceneText(); saved.clear(); });
        if (ImGui::MenuItem("Load Showcase Scene", nullptr, false, stopped)) Guard([this] { NewScene(); WriteShowcaseAssets(assetDir); BuildShowcaseScene(scene); undo.clear(); current = SceneText(); saved.clear(); });
        if (ImGui::MenuItem("Load Multiplayer Scene", nullptr, false, stopped)) Guard([this] { WriteMultiplayerScripts(assetDir + "/scripts"); NewScene(); BuildMultiplayerScene(scene); undo.clear(); current = SceneText(); saved.clear(); });
        if (ImGui::MenuItem("Load Humanoid Scene", nullptr, false, stopped)) Guard([this] { std::string figure, error; if (!MakeMannequin(figure, error)) { LOG_ERROR("%s", error.c_str()); return; } WriteHumanoidScripts(assetDir + "/scripts"); NewScene(); BuildHumanoidScene(scene, figure); undo.clear(); current = SceneText(); saved.clear(); });
        if (ImGui::MenuItem("Load Mixed Reality Scene", nullptr, false, stopped)) Guard([this] { NewScene(); BuildMixedRealityScene(scene); undo.clear(); current = SceneText(); saved.clear(); });
        ImGui::Separator();
        if (ImGui::MenuItem(ICON_BUILD "  Build Game...", "Ctrl+B", false, stopped)) OpenBuildDialog();
        ImGui::Separator();
        if (ImGui::MenuItem("Exit")) RequestExit();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Edit")) {
        if (ImGui::MenuItem("Undo", "Ctrl+Z", false, stopped && !undo.empty())) Undo();
        if (ImGui::MenuItem("Redo", "Ctrl+Y", false, stopped && !redo.empty())) Redo();
        ImGui::Separator();
        if (ImGui::MenuItem("Select All", "Ctrl+A in Hierarchy", false, !rows.empty())) { selection = rows; anchor = rows.front(); }
        if (ImGui::MenuItem("Copy", "Ctrl+C", false, !selection.empty())) CopySelection();
        if (ImGui::MenuItem("Cut", "Ctrl+X", false, !selection.empty())) CutSelection();
        if (ImGui::MenuItem("Paste", "Ctrl+V", false, CanPaste())) PasteObjects(false);
        if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, !selection.empty())) DuplicateSelection();
        if (ImGui::MenuItem("Rename", "F2", false, !selection.empty())) RenameObject();
        if (ImGui::MenuItem("Drop to Floor", "End", false, !selection.empty())) DropToFloor();
        if (ImGui::MenuItem("Align with View", "Ctrl+Shift+F", false, !selection.empty() && !InPrefab())) AlignWithView(); ImGui::SetItemTooltip("Puts the selected object where the camera of the Scene view is, looking the same way");
        if (ImGui::MenuItem("Delete", "Del", false, !selection.empty())) DeleteSelection();
        if (ImGui::MenuItem("Focus Selected", Input::Label(Key::F).c_str(), false, !selection.empty())) Focus();
        ImGui::Separator();
        ImGui::SetNextItemWidth(80); ImGui::DragFloat("Move Snap", &snap, 0.05f, 0.01f, 10);
        ImGui::SetNextItemWidth(80); ImGui::DragFloat("Rotation Snap", &snapAngle, 1, 1, 90);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Create")) { CreateMenu(nullptr); ImGui::EndMenu(); }
    CodeMenu();
    if (ImGui::BeginMenu("Window")) {
        static const char* const panels[][2] = { { "Scene", "Scene" }, { "Game", "Game" }, { "Script", "Script Editor" }, { "Shader Graph", "Shader Graph" }, { "Particles", "Particle Editor" }, { "Animation", "Animation" }, { "States", "Animation States" }, { nullptr, nullptr },
            { "Hierarchy", "Hierarchy" }, { "Inspector", "Inspector" }, { "4D Preview", "4D Preview" }, { "Project", "Project" }, { "Console", "Console" }, { nullptr, nullptr } };
        for (auto& p : panels) if (!p[0]) ImGui::Separator(); else if (ImGui::MenuItem(p[1])) { focusTab = p[0]; focusDelay = 2; }
        if (ImGui::MenuItem("Input", nullptr, inputOpen)) inputOpen = !inputOpen; if (ImGui::MenuItem("Collision Layers", nullptr, layersOpen)) layersOpen = !layersOpen; if (ImGui::MenuItem("Script Order", nullptr, orderOpen)) orderOpen = !orderOpen; ImGui::Separator();
        if (ImGui::MenuItem("Reset Layout")) resetLayout = true; ImGui::EndMenu(); }
    if (ImGui::BeginMenu("Help")) { if (ImGui::MenuItem("About")) openAbout = true; ImGui::EndMenu(); }
    ImGui::EndMainMenuBar();
}

void Editor::Toolbar() {
    float h = ImGui::GetFrameHeight() + 10;
    if (ImGui::BeginViewportSideBar("##toolbar", ImGui::GetMainViewport(), ImGuiDir_Up, h, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings)) {
        auto toggle = [](const char* label, bool on, const char* tip) {
            if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            bool r = ImGui::Button(label);
            if (on) ImGui::PopStyleColor();
            ImGui::SetItemTooltip("%s", tip); ImGui::SameLine(0, 4); return r;
        };
        struct { Tool t; const char* icon; const char* name; Key key; } tools[] = { { Tool::Select, ICON_SELECT, "Select", Key::Q }, { Tool::Move, ICON_MOVE, "Move along X, Y, Z, W", Key::W },
            { Tool::Rotate, ICON_ROTATE, "Rotate in any of the six 4D planes", Key::E }, { Tool::Scale, ICON_SCALE, "Scale", Key::R }, { Tool::Sculpt, ICON_TERRAIN, "Shape a terrain with brushes", Key::T } };
        for (auto& t : tools) if (toggle(t.icon, tool == t.t, (std::string(t.name) + " (" + Input::Label(t.key) + ")").c_str())) tool = t.t;
        ImGui::SameLine(0, 14);
        if (toggle(localSpace ? ICON_CUBE " Local" : ICON_GLOBE " World", false, "Gizmo orientation")) localSpace = !localSpace;
        if (toggle("Snap", snapping, "Snap moves and rotations. Hold Ctrl to invert. Step sizes are in the Edit menu.")) snapping = !snapping;
        ImGui::SameLine(0, 14);
        ImGui::BeginDisabled(play != Play::Stopped);
        if (toggle(ICON_SAVE, false, InPrefab() ? "Save the prefab (Ctrl+S)" : "Save scene (Ctrl+S)")) Save(false);
        ImGui::BeginDisabled(undo.empty()); if (toggle(ICON_UNDO, false, "Undo (Ctrl+Z)")) Undo(); ImGui::EndDisabled();
        ImGui::BeginDisabled(redo.empty()); if (toggle(ICON_REDO, false, "Redo (Ctrl+Y)")) Redo(); ImGui::EndDisabled();
        if (toggle(ICON_BUILD " Build", false, "Build a standalone game (Ctrl+B)")) OpenBuildDialog();
        ImGui::EndDisabled();

        float w = ImGui::CalcTextSize(ICON_PLAY).x + ImGui::GetStyle().FramePadding.x * 2;
        ImGui::SameLine(ImGui::GetWindowWidth() / 2 - w * 1.5f - 4);
        if (toggle(play == Play::Stopped ? ICON_PLAY : ICON_STOP, play != Play::Stopped, play == Play::Stopped ? "Play (Ctrl+P)" : "Stop and restore the scene (Ctrl+P)")) { if (play == Play::Stopped) StartPlay(); else StopPlay(); }
        ImGui::BeginDisabled(play == Play::Stopped);
        if (toggle(ICON_PAUSE, play == Play::Paused, "Pause")) SetPaused(play == Play::Playing);
        if (toggle(ICON_STEP, false, "Advance one frame")) { SetPaused(true); stepOnce = true; }
        ImGui::EndDisabled();
        ImGui::SameLine(0, 14); ImGui::BeginDisabled(play != Play::Stopped);
        if (toggle(ICON_PLAY " Here", false, "Play from here: the player starts where the Scene view is, on the ground below its camera (Ctrl+Shift+P)")) StartPlay(true);
        if (toggle("VR", playInVR, "Play in a VR headset, such as a Quest connected with Link or Air Link")) playInVR = !playInVR;
        ImGui::EndDisabled(); PlayerMenu();
        if (play != Play::Stopped) { ImGui::SameLine(0, 14); ImGui::AlignTextToFramePadding(); ImGui::TextColored(ImVec4(1, 0.75f, 0.3f, 1), play == Play::Paused ? "Paused" : "Playing: changes are undone on Stop"); }
    }
    ImGui::End();
}

// How many players take part when the game is tested.
void Editor::PlayerMenu() {
    const std::string label = testPlayers == 1 ? testOpen ? "1 Player, open" : "1 Player" : std::to_string(testPlayers) + " Players"; const bool on = testPlayers > 1 || testOpen, stopped = play == Play::Stopped;
    ImGui::SameLine(0, 4); if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive)); if (ImGui::Button((label + "###players").c_str())) ImGui::OpenPopup("players"); if (on) ImGui::PopStyleColor(); ImGui::SetItemTooltip("Test multiplayer: how many players start with Play");
    ImGui::SameLine(0, 4); if (!ImGui::BeginPopup("players")) return; const float em = ImGui::GetFontSize(); ImGui::SeparatorText("Test multiplayer");
    ImGui::BeginDisabled(!stopped); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Players"); for (int i = 1; i <= 4; i++) { ImGui::SameLine(); ImGui::RadioButton(std::to_string(i).c_str(), &testPlayers, i); }
    ImGui::Checkbox("Let other devices join", &testOpen); ImGui::SetItemTooltip("Built games in your network can join while you play here. Windows may ask whether to allow it."); ImGui::EndDisabled();
    if (testOpen) { static std::vector<std::string> list; if (ImGui::IsWindowAppearing()) list = NetLinks::Addresses(); for (auto& a : list) ImGui::Text("Address: %s", a.c_str()); }
    ImGui::SetNextItemWidth(em * 9); if (ImGui::SliderFloat("Delay", &testDelay, 0, 500, "%.0f ms", ImGuiSliderFlags_AlwaysClamp) && wire) wire->delay = testDelay / 1000; ImGui::SetItemTooltip("How long messages take in each direction, as over the internet. It can be changed while playing.");
    if (!stopped && scene.net) {
        ImGui::SeparatorText("Now"); auto& n = *scene.net; for (auto& p : n.players) { const Vec4 c = Net::ColorOf(p.id); ImGui::TextColored(ImVec4(c.x, c.y, c.z, 1), "%s", p.name.c_str()); if (p.id > 1) { ImGui::SameLine(); ImGui::TextDisabled("%.0f ms there and back", p.ping * 1000); } }
        ImGui::TextDisabled("Sent %.0f KB, received %.0f KB", n.sentBytes / 1024.0, n.receivedBytes / 1024.0); if (!n.error.empty()) ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "%s", n.error.c_str());
    }
    ImGui::PushTextWrapPos(em * 20); ImGui::TextDisabled("Each player gets a view in the Game panel; click one to control it. Hierarchy, Inspector and Scene view show player 1, the host. Objects need a NetworkObject to be the same for everyone."); ImGui::PopTextWrapPos(); ImGui::EndPopup();
}

void Editor::StatusBar() {
    if (ImGui::BeginViewportSideBar("##status", ImGui::GetMainViewport(), ImGuiDir_Down, ImGui::GetFrameHeight() + 2, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::SetCursorPosY(3);
        ImGui::TextDisabled("%.0f FPS    Camera  X %.1f  Y %.1f  Z %.1f  W %.2f    Drawn %d  Off-slice %d  Tetrahedra %d", ImGui::GetIO().Framerate, camPos.x, camPos.y, camPos.z, camPos.w,
                            sceneStats.drawn, sceneStats.culled, sceneStats.tetrahedra);
        if (play != Play::Stopped) { ImGui::SameLine(0, 20); ImGui::TextDisabled("Bodies %d  Contacts %d", physics.bodyCount, physics.contactCount); }
        if (cpp.builder.Running()) { ImGui::SameLine(0, 20); ImGui::TextColored(ImVec4(1, 0.75f, 0.3f, 1), "%s... %.0f s", cpp.builder.Doing().c_str(), cpp.builder.Seconds()); }
        if (builder.Running()) { ImGui::SameLine(0, 20); ImGui::TextColored(ImVec4(1, 0.75f, 0.3f, 1), "%s... %.0f s", builder.Doing().c_str(), builder.Seconds()); ImGui::SameLine(); if (ImGui::SmallButton("Stop")) { builder.Stop(); LOG_INFO("Building was stopped."); } }
        // The latest message, if it is an error, so that it is seen while the Console is hidden.
        if (auto& log = LogEntries(); !log.empty() && log.back().level == LogLevel::Error) {
            std::string first = log.back().text.substr(0, log.back().text.find('\n'));
            ImGui::SameLine(0, 20); ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.45f, 0.4f, 1)); ImGui::Text(ICON_ERROR "  %s", first.c_str()); ImGui::PopStyleColor();
            if (ImGui::IsItemClicked()) { focusTab = "Console"; focusDelay = 1; }
        }
    }
    ImGui::End();
}

// ---------------------------------------------------------------- hierarchy

GameObject* Editor::Spawn(const std::string& name, GameObject* parent) {
    auto* o = scene.Create(name, parent);
    if (parent) return o;
    Vec4 p = camPos + SceneCamera().basis.Col(2) * 7;
    for (int i = 0; i < 4; i++) p[i] = std::round(p[i] * 2) / 2;
    o->transform.position = p;
    return o;
}
void Editor::Select(uint64_t id, bool toggle) {
    anchor = id; boneModel = 0; previewFile.clear();
    if (!toggle) { selection = { id }; return; }
    auto it = std::find(selection.begin(), selection.end(), id);
    if (it != selection.end()) selection.erase(it); else selection.push_back(id);
}
void Editor::SelectRange(uint64_t id, bool keep) {
    auto from = std::find(rows.begin(), rows.end(), anchor), to = std::find(rows.begin(), rows.end(), id);
    if (from == rows.end() && Primary()) { anchor = Primary()->id; from = std::find(rows.begin(), rows.end(), anchor); }
    if (from == rows.end() || to == rows.end()) { Select(id); return; }      // the start is folded away or gone
    if (from > to) std::swap(from, to);
    if (!keep) selection.clear();
    for (auto i = from; i <= to; ++i) if (!IsSelected(*i)) selection.push_back(*i);
    selection.erase(std::find(selection.begin(), selection.end(), id)); selection.push_back(id);     // the last one is the one being edited
}
// As in Windows: Shift selects a range, Ctrl adds or removes one, Ctrl+Shift adds a range.
void Editor::ClickRow(uint64_t id) {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.KeyShift) { rangeTo = id; rangeKeep = io.KeyCtrl; }                // once all rows are known
    else if (io.KeyCtrl) Select(id, true);
    else collapseTo = id;          // when the button is released: until then it may be dragged, also onto a field of the object that is shown in the Inspector
}
void Editor::SelectionKeys() {
    const ImGuiIO& io = ImGui::GetIO(); if (rows.empty() || io.WantTextInput || io.KeyAlt || scene.gameInput || !ImGui::IsWindowFocused()) return;
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_A)) { selection = rows; anchor = rows.front(); return; }
    const int step = (int)ImGui::IsKeyPressed(ImGuiKey_DownArrow) - (int)ImGui::IsKeyPressed(ImGuiKey_UpArrow); if (!step || io.KeyCtrl) return;
    const auto at = selection.empty() ? rows.end() : std::find(rows.begin(), rows.end(), selection.back());
    const uint64_t id = at == rows.end() ? rows.front() : rows[std::clamp((int)(at - rows.begin()) + step, 0, (int)rows.size() - 1)];
    if (io.KeyShift) SelectRange(id, false); else Select(id);
    scrollTo = id;
}
std::vector<GameObject*> Editor::SelectedRoots() const {
    std::vector<GameObject*> r;
    for (auto id : selection) if (auto* o = scene.Find(id)) {
        bool covered = false;
        for (auto* p = o->parent; p; p = p->parent) covered |= IsSelected(p->id);
        if (!covered) r.push_back(o);
    }
    return r;
}
void Editor::DeleteSelection() {
    HideAnimation(); if (InPrefab() && IsSelected(prefabRoot)) { LOG_WARN("The topmost object of a prefab cannot be deleted."); return; }
    for (auto* o : SelectedRoots()) scene.Destroy(*o);
    scene.FlushDestroyed(); selection.clear(); gizmoActive = -1; Changed();
}
void Editor::DuplicateSelection() {
    HideAnimation();
    std::vector<uint64_t> fresh;
    std::deque<Json> saved; std::vector<std::pair<const Json*, GameObject*>> all; for (auto* o : SelectedRoots()) { saved.push_back(Scene::SaveObject(*o)); all.push_back({ &saved.back(), o->parent }); }
    for (auto* n : scene.Instantiate(all)) { if (n->prefab.empty()) ForgetPart(*n); fresh.push_back(n->id); }
    if (!fresh.empty()) { selection = fresh; Changed(); }
}

static uint64_t s_dragged = 0, s_dropTarget = 0; static bool s_dropped = false; static int s_dropBone = -1;

void Editor::HierarchyNode(GameObject& o) {
    ImGui::PushID((int)o.id); rows.push_back(o.id);
    ImGuiTreeNodeFlags f = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnDoubleClick;
    if (IsSelected(o.id)) f |= ImGuiTreeNodeFlags_Selected;
    const Model* bones = BonesOf(o); if (o.children.empty() && !bones) f |= ImGuiTreeNodeFlags_Leaf;
    const char* icon = o.Get<Camera>() ? ICON_CAMERA : o.Get<Light>() ? ICON_LIGHT : o.Get<MeshRenderer>() ? ICON_CUBE : o.Get<ParticleSystem>() ? ICON_PARTICLES : o.Get<AudioSource>() ? ICON_SOUND : o.Get<UIElement>() ? ICON_UI : ICON_EMPTY;
    bool dim = !o.IsActiveInHierarchy(), open; if (renaming && renaming != o.id) if (auto* r = scene.Find(renaming); r && r->IsDescendantOf(&o)) ImGui::SetNextItemOpen(true);
    if (dim) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    if (renaming == o.id) {
        open = ImGui::TreeNodeEx("##n", f | ImGuiTreeNodeFlags_AllowOverlap, "%s", icon);
        ImGui::SameLine(); ImGui::SetNextItemWidth(-FLT_MIN);
        if (renameFocus) { ImGui::SetKeyboardFocusHere(); renameFocus = false; }
        bool enter = ImGui::InputText("##rename", renameText, sizeof renameText, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        if (enter || ImGui::IsItemDeactivated()) { if (!ImGui::IsKeyPressed(ImGuiKey_Escape) && renameText[0]) { o.name = renameText; Changed(); } renaming = 0; }
    } else {
        const bool copy = !o.prefab.empty() && !dim; if (copy) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.75f, 1, 1)); open = ImGui::TreeNodeEx("##n", f, "%s  %s", icon, o.name.c_str()); if (copy) { ImGui::PopStyleColor(); ImGui::SetItemTooltip("A copy of the prefab '%s'", o.prefab.c_str()); }
        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) ClickRow(o.id);
        if (scrollTo == o.id) { if (!ImGui::IsItemVisible()) ImGui::SetScrollHereY(); scrollTo = 0; }
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0) && !ImGui::GetIO().KeyShift && !ImGui::GetIO().KeyCtrl) { Select(o.id); Focus(); }
        if (ImGui::BeginDragDropSource()) { ImGui::SetDragDropPayload("OBJECT", &o.id, sizeof o.id); if (selection.size() > 1 && IsSelected(o.id)) ImGui::Text("%d objects", (int)selection.size()); else ImGui::TextUnformatted(o.name.c_str()); ImGui::EndDragDropSource(); }
        if (ImGui::BeginDragDropTarget()) {
            if (auto* p = ImGui::AcceptDragDropPayload("OBJECT")) { s_dragged = *(uint64_t*)p->Data; s_dropTarget = o.id; s_dropped = true; }
            if (auto* p = ImGui::AcceptDragDropPayload("SCRIPT")) { AttachScript(o, (const char*)p->Data); Select(o.id); }
            if (auto* p = ImGui::AcceptDragDropPayload("MATERIAL")) { SetMaterial(o, (const char*)p->Data); Select(o.id); }
            if (auto* p = ImGui::AcceptDragDropPayload("TEXTURE")) { SetTexture(o, (const char*)p->Data); Select(o.id); }
            ImGui::EndDragDropTarget();
        }
        if (ImGui::BeginPopupContextItem("ctx")) {
            if (!IsSelected(o.id)) Select(o.id);
            if (ImGui::MenuItem("Rename", "F2")) { Select(o.id); RenameObject(); }
            if (ImGui::MenuItem("Copy", "Ctrl+C")) CopySelection(); if (ImGui::MenuItem("Cut", "Ctrl+X")) pending = [this] { CutSelection(); };
            if (ImGui::MenuItem("Paste", "Ctrl+V", false, CanPaste())) pending = [this] { PasteObjects(false); }; if (ImGui::MenuItem("Paste as Child", nullptr, false, CanPaste())) pending = [this, id = o.id] { Select(id); PasteObjects(true); };
            if (ImGui::MenuItem("Duplicate", "Ctrl+D")) pending = [this] { DuplicateSelection(); };
            if (ImGui::MenuItem("Delete", "Del")) pending = [this] { DeleteSelection(); };
            if (auto* b = o.Get<BoneAttachment>(); b && o.parent) if (auto* m = BonesOf(*o.parent)) {
                if (const int i = b->Find(m->skeleton); i >= 0 && ImGui::MenuItem("Move to Its Bone")) { AttachToBone(scene, o, *o.parent, i, true); Changed(); }
                if (ImGui::MenuItem("Detach from Bone")) { DetachFromBone(o); Changed(); }
            }
            if (o.parent && !(InPrefab() && o.parent->id == prefabRoot) && ImGui::MenuItem("Unparent")) { s_dragged = o.id; s_dropTarget = 0; s_dropped = true; }
            if (ImGui::MenuItem("Drop to Floor", "End")) DropToFloor(); if (ImGui::MenuItem("Align with View", "Ctrl+Shift+F", false, !InPrefab())) { Select(o.id); AlignWithView(); } if (ImGui::MenuItem("Save as Prefab", nullptr, false, !(InPrefab() && o.id == prefabRoot))) SaveAsPrefab(o);
            if (auto* r = o.Get<MeshRenderer>(); r && CanBreak(r->mesh) && ImGui::MenuItem("Make Destructible...", nullptr, false, play == Play::Stopped)) { Select(o.id); OpenBreak(r->mesh, &o); }
            if (auto* c = CopyOf(o); c && ImGui::MenuItem("Open Prefab", nullptr, false, play == Play::Stopped)) EditPrefab(c->prefab);
            if (const auto copies = SelectedCopies(); !copies.empty()) {
                ImGui::BeginDisabled(play != Play::Stopped); if (ImGui::MenuItem("Unpack Prefab")) UnpackPrefabs(copies, false); ImGui::SetItemTooltip("Makes it an ordinary object that no longer follows the prefab.\nPrefabs inside of it stay copies of their own.");
                if (ImGui::MenuItem("Unpack Completely")) UnpackPrefabs(copies, true); ImGui::SetItemTooltip("The same, and prefabs inside of it are unpacked as well."); ImGui::EndDisabled();
            }
            ImGui::Separator();
            if (ImGui::BeginMenu("Create Child")) { CreateMenu(&o); ImGui::EndMenu(); }
            ImGui::EndPopup();
        }
    }
    if (dim) ImGui::PopStyleColor();
    if (open) {
        // The bones come first. What follows a bone is shown below it, although it is a child of the model.
        std::vector<int> on(o.children.size(), -1); if (bones) { for (size_t i = 0; i < on.size(); i++) if (auto* b = o.children[i]->Get<BoneAttachment>()) on[i] = b->Find(bones->skeleton); for (size_t i = 0; i < bones->skeleton.bones.size(); i++) if (bones->skeleton.bones[i].parent < 0) BoneNode(o, *bones, (int)i, on); }
        for (size_t i = 0; i < o.children.size(); i++) if (i >= on.size() || on[i] < 0) HierarchyNode(*o.children[i]); ImGui::TreePop();
    }
    ImGui::PopID();
}
void Editor::BoneNode(GameObject& o, const Model& m, int bone, const std::vector<int>& on) {
    const auto& all = m.skeleton.bones; bool leaf = true; for (auto& b : all) leaf &= b.parent != bone; for (int i : on) leaf &= i != bone; int part = -1; for (int i = 0; i < Human::Count; i++) if (m.skeleton.human[i] == bone) part = i;
    ImGui::PushID(bone); ImGuiTreeNodeFlags f = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnDoubleClick; if (leaf) f |= ImGuiTreeNodeFlags_Leaf; if (SelectedBone(o.id) == bone) f |= ImGuiTreeNodeFlags_Selected;
    if (all[bone].parent < 0) ImGui::SetNextItemOpen(true, ImGuiCond_Once); ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.72f, 0.78f, 0.95f, 1)); const bool open = ImGui::TreeNodeEx("##bone", f, ICON_BONE "  %s", all[bone].name.c_str()); ImGui::PopStyleColor();
    if (part >= 0) ImGui::SetItemTooltip("%s\nDrop an object here to attach it.", Human::NameOf(part)); else ImGui::SetItemTooltip("Drop an object here to attach it.");
    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) { Select(o.id); boneModel = o.id; boneIndex = bone; }
    if (ImGui::BeginDragDropTarget()) {
        if (auto* p = ImGui::AcceptDragDropPayload("OBJECT")) { s_dragged = *(uint64_t*)p->Data; s_dropTarget = o.id; s_dropBone = bone; s_dropped = true; }
        if (auto* p = ImGui::AcceptDragDropPayload("MODEL")) if (auto* g = AddModel((const char*)p->Data, nullptr)) { PutOnBone(*g, o, bone); Select(g->id); Changed(); }
        if (auto* p = ImGui::AcceptDragDropPayload("PREFAB")) if (auto* g = InstantiatePrefab((const char*)p->Data)) { AttachToBone(scene, *g, o, bone, true); Select(g->id); Changed(); } ImGui::EndDragDropTarget();
    }
    if (ImGui::BeginPopupContextItem("ctx")) { if (ImGui::BeginMenu("Create on This Bone")) { createOnBone = bone; CreateMenu(&o); createOnBone = -1; ImGui::EndMenu(); } if (ImGui::MenuItem("Copy Name")) ImGui::SetClipboardText(all[bone].name.c_str()); ImGui::EndPopup(); }
    if (open) { for (size_t i = 0; i < on.size() && i < o.children.size(); i++) if (on[i] == bone) HierarchyNode(*o.children[i]); for (size_t i = 0; i < all.size(); i++) if (all[i].parent == bone) BoneNode(o, m, (int)i, on); ImGui::TreePop(); }
    ImGui::PopID();
}
// New things on a bone start at its place, at a size that suits the figure.
void Editor::PutOnBone(GameObject& o, GameObject& model, int bone) {
    if (!AttachToBone(scene, o, model, bone, true)) return; auto* m = BonesOf(model); const float grown = std::max(Length(model.World().m.Col(1)), 1e-6f), tall = (m->high.y - m->low.y) * grown; auto* r = o.Get<MeshRenderer>(); const Model* own = r ? Models::Find(r->mesh) : nullptr;
    const float size = r ? tall * 0.15f / (own ? std::max(own->high.y - own->low.y, 1e-3f) : 1) : 1; o.transform.scale = Vec4(1, 1, 1, 1) * (size / grown);
}

void Editor::HierarchyPanel() {
    if (ImGui::Begin("Hierarchy")) {
        if (InPrefab()) PrefabBar(false);
        if (ImGui::Button(ICON_ADD)) ImGui::OpenPopup("create");
        if (ImGui::BeginPopup("create")) { CreateMenu(nullptr); ImGui::EndPopup(); }
        ImGui::SameLine(); const float side = ImGui::GetFrameHeight(); ImGui::SetNextItemWidth(-(side + ImGui::GetStyle().ItemSpacing.x)); ImGui::InputTextWithHint("##filter", "Search", filter, sizeof filter);
        ImGui::SetItemTooltip("Part of a name, tag:Enemy, or component:Rigidbody (short c:Rigidbody).\nTogether they narrow it down: wall c:Collider tag:Enemy\nFor scripts, component also looks at the name of the file."); ImGui::SameLine();
        if (ImGui::Button(filter[0] ? ICON_CLOSE "###find" : ICON_SEARCH "###find", ImVec2(side, 0))) { if (filter[0]) filter[0] = 0; else ImGui::OpenPopup("find"); } ImGui::SetItemTooltip(filter[0] ? "Show all objects" : "Search by component");
        if (ImGui::BeginPopup("find")) {
            std::map<std::string, int> types; scene.ForEach([&](GameObject& o) { std::set<std::string> own; for (auto& c : o.components) own.insert(c->TypeName()); for (auto& t : own) types[t]++; }); ImGui::SeparatorText("Objects with"); if (types.empty()) ImGui::TextDisabled("No components in this scene");
            for (auto& t : types) if (ImGui::MenuItem(t.first.c_str(), std::to_string(t.second).c_str())) snprintf(filter, sizeof filter, "component:%s", t.first.c_str()); ImGui::EndPopup();
        }
        ImGui::BeginChild("tree"); rows.clear();
        if (filter[0]) {
            scene.ForEach([&](GameObject& o) {
                if (!ObjectTools::Matches(o, filter)) return;
                rows.push_back(o.id); ImGui::PushID((int)o.id); ImGui::Selectable(o.name.c_str(), IsSelected(o.id)); if (ImGui::IsItemClicked()) ClickRow(o.id); if (scrollTo == o.id) { if (!ImGui::IsItemVisible()) ImGui::SetScrollHereY(); scrollTo = 0; } ImGui::PopID();
            });
        } else for (size_t i = 0; i < scene.roots.size(); i++) HierarchyNode(*scene.roots[i]);
        ImVec2 rest = ImGui::GetContentRegionAvail();
        ImGui::InvisibleButton("rest", ImVec2(std::max(rest.x, 10.0f), std::max(rest.y, 30.0f)));   // empty area: drop to unparent, click to deselect
        if (ImGui::IsItemClicked() && !ImGui::GetIO().KeyShift && !ImGui::GetIO().KeyCtrl) selection.clear();
        if (ImGui::BeginDragDropTarget()) {
            if (auto* p = ImGui::AcceptDragDropPayload("OBJECT")) { s_dragged = *(uint64_t*)p->Data; s_dropTarget = 0; s_dropped = true; }
            if (auto* p = ImGui::AcceptDragDropPayload("MODEL")) if (auto* o = AddModel((const char*)p->Data, nullptr)) { Select(o->id); Changed(); }
            if (auto* p = ImGui::AcceptDragDropPayload("PREFAB")) if (auto* o = InstantiatePrefab((const char*)p->Data)) Select(o->id);
            ImGui::EndDragDropTarget();
        }
        if (ImGui::BeginPopupContextItem("restctx")) { if (ImGui::MenuItem("Paste", "Ctrl+V", false, CanPaste())) pending = [this] { selection.clear(); PasteObjects(false); }; ImGui::Separator(); CreateMenu(nullptr); ImGui::EndPopup(); }
        if (rangeTo) SelectRange(rangeTo, rangeKeep);
        rangeTo = 0;
        if (collapseTo && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) { const ImGuiIO& io = ImGui::GetIO(); if (io.MouseDragMaxDistanceSqr[0] < io.MouseDragThreshold * io.MouseDragThreshold) Select(collapseTo); collapseTo = 0; }
        SelectionKeys();
        ImGui::EndChild();
    }
    ImGui::End();
    // Structural changes wait until the tree has been drawn.
    if (s_dropped) { s_dropped = false; if (auto* o = scene.Find(s_dragged)) {
        std::vector<GameObject*> all{ o };
        if (IsSelected(o->id)) { all = SelectedRoots(); auto row = [&](GameObject* g) { return std::find(rows.begin(), rows.end(), g->id); }; std::stable_sort(all.begin(), all.end(), [&](GameObject* a, GameObject* b) { return row(a) < row(b); }); }
        bool moved = false; GameObject* to = scene.Find(s_dropTarget); if (s_dropBone >= 0 && to) for (auto* one : all) moved |= AttachToBone(scene, *one, *to, s_dropBone, false);
        else for (auto* one : all) { const bool was = one->Get<BoneAttachment>() != nullptr; if (was && (one->parent == to || !to || !to->IsDescendantOf(one))) { DetachFromBone(*one); moved = true; } moved |= scene.Reparent(*one, to); }
        if (!IsSelected(o->id)) Select(o->id); if (moved) Changed();
    } s_dropBone = -1; }
    if (pending && !openUnsaved && !ImGui::IsPopupOpen("Unsaved changes")) { auto f = std::move(pending); pending = nullptr; f(); }
}

// ---------------------------------------------------------------- project and console

void Editor::SaveAsPrefab(GameObject& o) {
    HideAnimation();
    std::string base; for (char c : o.name) base += strchr("<>:\"/\\|?*", c) ? '_' : c;
    std::string path = assetDir + "/prefabs/" + base + ".prefab4d"; std::error_code ec;
    for (int i = 2; fs::exists(P(path), ec); i++) path = assetDir + "/prefabs/" + base + " " + std::to_string(i) + ".prefab4d";
    const std::string name = U8(P(path).stem()); EditCopy(o.id, [name](Json& j) { std::string e; if (!Prefabs::Write(name, j, e)) { LOG_ERROR("%s", e.c_str()); return false; } LOG_INFO("Saved the prefab '%s'. This object is a copy of it now: it follows when the prefab changes.", name.c_str()); return true; });
}
GameObject* Editor::InstantiatePrefab(const std::string& path) {
    std::string text, err; Json j;
    if (!ReadTextFile(path, text) || !Json::Parse(text, j, err)) { LOG_ERROR("Could not load prefab %s %s", path.c_str(), err.c_str()); return nullptr; }
    const std::string name = U8(P(path).lexically_relative(P(assetDir + "/prefabs")).replace_extension()); if (InPrefab() && Prefabs::Contains(name, PrefabName(scenePath))) { LOG_ERROR("The prefab '%s' cannot contain itself.", PrefabName(scenePath).c_str()); return nullptr; } if (auto* known = Prefabs::Find(name)) { j = *known; Prefabs::Link(j, name); }
    auto* o = scene.Instantiate(j);
    Vec4 p = camPos + SceneCamera().basis.Col(2) * 7; for (int i = 0; i < 4; i++) p[i] = std::round(p[i] * 2) / 2;
    o->transform.position = p; Changed();
    return o;
}

void Editor::ProjectPanel() {
    projectFocused = false;
    if (ImGui::Begin("Project")) {
        projectFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows); std::string& dir = projectDir;
        std::error_code ec; if (!fs::is_directory(P(dir), ec)) dir = assetDir; const bool stopped = play == Play::Stopped; if (!ImGui::GetDragDropPayload()) draggedFile.clear();
        // Files are dragged as what they are, so that other panels know what to do with them. A folder only wants to know which file it was.
        auto dropInto = [&](const std::string& folder) {
            if (draggedFile.empty() || !stopped || !ImGui::BeginDragDropTarget()) return; if (auto* now = ImGui::GetDragDropPayload(); now && strcmp(now->DataType, "OBJECT")) if (ImGui::AcceptDragDropPayload(now->DataType)) MoveAsset(draggedFile, folder); ImGui::EndDragDropTarget(); };
        ImGui::BeginDisabled(dir == assetDir);
        if (ImGui::Button("Up")) dir = U8(P(dir).parent_path());
        ImGui::EndDisabled(); if (dir != assetDir) dropInto(U8(P(dir).parent_path()));
        ImGui::SameLine(); if (ImGui::Button("Show in Explorer")) Platform::Reveal(dir);
        ImGui::SameLine(); if (ImGui::Button(ICON_ADD " New")) ImGui::OpenPopup("new asset");
        if (ImGui::BeginPopup("new asset")) {
            if (ImGui::MenuItem(ICON_FOLDER "  Folder...", nullptr, false, stopped && dir != assetDir)) NewAssetFolder(); ImGui::Separator();
            if (ImGui::MenuItem(ICON_CODE "  Lua Script...")) OpenNewScript(false);
            if (ImGui::MenuItem(ICON_CODE "  C++ Script...")) OpenNewCpp(false);
            if (ImGui::MenuItem(ICON_MATERIAL "  Material...")) OpenNewMaterial(0);
            if (ImGui::MenuItem(ICON_PREFAB "  Prefab", nullptr, false, stopped)) NewPrefab();
            ImGui::Separator();
            if (ImGui::MenuItem(ICON_GRAPH "  Material Shader Graph...")) OpenNewShader(false, true);
            if (ImGui::MenuItem(ICON_GRAPH "  Fullscreen Shader Graph...")) OpenNewShader(true, true);
            ImGui::Separator();
            if (ImGui::MenuItem(ICON_SHADER "  Material Shader...")) OpenNewShader(false);
            if (ImGui::MenuItem(ICON_SHADER "  Fullscreen Shader...")) OpenNewShader(true);
            ImGui::EndPopup();
        }
        ImGui::SameLine(); if (ImGui::Button(ICON_IMAGE " Import Image...")) { auto f = Platform::OpenImage(); if (!f.empty()) ImportImage(f, ImportFolder("textures")); }
        ImGui::SetItemTooltip("Or drop image files from Explorer onto this window");
        ImGui::SameLine(); if (ImGui::Button(ICON_CUBE " Import 3D Model...")) { auto f = Platform::OpenModel(); if (!f.empty()) OpenImportModel(f); }
        ImGui::SetItemTooltip("Turns an .fbx, .glb, .gltf, .obj or .stl file into a 4D model. Or drop such files from Explorer onto this window.");
        ImGui::SameLine(); if (ImGui::Button(ICON_SOUND " Import Sound...")) { auto f = Platform::OpenSound(); if (!f.empty()) ImportSound(f, ImportFolder("sounds")); }
        ImGui::SetItemTooltip("wav, mp3, m4a, aac, wma or flac. Or drop such files from Explorer onto this window.");
        ImGui::SameLine(); ImGui::TextDisabled("%s", dir.substr(root.size() + 1).c_str());
        ImGui::BeginChild("files");
        float cell = ImGui::GetFontSize() * 6.5f; int cols = std::max(1, (int)(ImGui::GetContentRegionAvail().x / (cell + 8))), n = 0;
        std::string enter;
        for (auto& e : fs::directory_iterator(P(dir), ec)) {
            std::string path = U8(e.path()), name = U8(e.path().stem()), ext = U8(e.path().extension());
            const bool sound = ext == ".wav"; const std::string soundName = sound ? U8(e.path().lexically_relative(P(assetDir + "/sounds")).replace_extension()) : ""; bool folder = e.is_directory(ec), isScene = ext == ".scene4d", prefab = ext == ".prefab4d", script = ext == ".lua", cppFile = ext == ".cpp" || ext == ".h", material = ext == ".mat4d", graph = ext == ".graph4d", clip = ext == ".anim4d", moves = ext == ".states4d", shader = ext == ".hlsl" || graph, model = ext == ".model4d", land = ext == ".terrain4d", image = Assets::IsImage(path) && path.rfind(assetDir + "/textures/", 0) == 0;
            std::string materialName = material ? U8(e.path().lexically_relative(P(assetDir + "/materials")).replace_extension()) : "", imageName = image ? U8(e.path().lexically_relative(P(assetDir + "/textures"))) : "";
            std::string scriptName = shader ? U8(e.path().lexically_relative(P(assetDir + "/shaders"))) : script ? U8(e.path().lexically_relative(P(Scripts::Folder()))) : "";
            if (n++ % cols) ImGui::SameLine();
            ImGui::PushID(path.c_str()); ImGui::BeginGroup();
            ImVec2 p = ImGui::GetCursorScreenPos();
            bool clicked = ImGui::Selectable("##f", path == scenePath || path == projectFile || (material && materialName == selectedMaterial), ImGuiSelectableFlags_AllowDoubleClick, ImVec2(cell, cell * 0.85f));
            bool dbl = ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0);
            if (clicked || (ImGui::IsItemHovered() && ImGui::IsMouseClicked(1))) { projectFile = path; if (clicked && !folder) { previewFile = previewLast = inspectFile = path; previewSelection = selection; if (!material) selectedMaterial.clear(); } }
            if (clicked && material) { selection.clear(); selectedMaterial = materialName; }
            TextureView view = image ? renderer->Texture(imageName) : TextureView();
            if (view.raw) {
                if (ImGui::BeginItemTooltip()) { float k = ImGui::GetFontSize() * 14 / std::max(view.width, view.height); ImGui::Image((ImTextureID)(intptr_t)view.raw, ImVec2(view.width * k, view.height * k)); ImGui::Text("%s, %d x %d", imageName.c_str(), view.width, view.height); ImGui::TextDisabled("Drag onto an object to apply"); ImGui::EndTooltip(); }
            } else ImGui::SetItemTooltip("%s", folder ? name.c_str() : isScene ? (name + "\nDouble-click to open").c_str() : model ? (name + "\nDrag into the scene, double-click to change how it continues along W").c_str() : sound ? (name + "\nDouble-click to listen, drag onto the Sound of an AudioSource").c_str() : land ? (name + "\nA terrain. Drag into the scene").c_str() : moves ? (name + "\nAnimation states. Double-click to edit").c_str() : clip ? (name + "\nDouble-click to edit it with the selected object").c_str() : prefab ? (name + "\nDrag into the scene").c_str() : ext == ".cpp" ? (name + "\nC++. Double-click to edit it in Visual Studio, drag onto an object to attach").c_str() : script ? (name + "\nDouble-click to edit, drag onto an object to attach").c_str() : shader ? (name + "\nDouble-click to edit").c_str() : material ? (name + "\nClick to edit, drag onto an object to apply").c_str() : U8(e.path().filename()).c_str());
            if (folder) dropInto(path);
            if (dir != assetDir && ImGui::IsItemActive() && ImGui::IsMouseDragging(0)) draggedFile = path;
            if (dir != assetDir && (folder || isScene || moves || clip || shader || ext == ".h") && ImGui::BeginDragDropSource()) { ImGui::SetDragDropPayload("ASSET", path.c_str(), path.size() + 1); ImGui::TextUnformatted(name.c_str()); ImGui::EndDragDropSource(); }
            if (sound && ImGui::BeginDragDropSource()) { ImGui::SetDragDropPayload("SOUND", soundName.c_str(), soundName.size() + 1); ImGui::TextUnformatted(name.c_str()); ImGui::EndDragDropSource(); }
            if (model && ImGui::BeginDragDropSource()) { const std::string m = U8(e.path().lexically_relative(P(assetDir + "/models")).replace_extension()); ImGui::SetDragDropPayload("MODEL", m.c_str(), m.size() + 1); ImGui::TextUnformatted(name.c_str()); ImGui::EndDragDropSource(); }
            if (land && ImGui::BeginDragDropSource()) { const std::string m = Terrains::MeshOf(U8(e.path().lexically_relative(P(assetDir + "/terrains")).replace_extension())); ImGui::SetDragDropPayload("MODEL", m.c_str(), m.size() + 1); ImGui::TextUnformatted(name.c_str()); ImGui::EndDragDropSource(); }
            if (prefab && ImGui::BeginDragDropSource()) { ImGui::SetDragDropPayload("PREFAB", path.c_str(), path.size() + 1); ImGui::TextUnformatted(name.c_str()); ImGui::EndDragDropSource(); }
            if (ext == ".cpp" && ImGui::BeginDragDropSource()) { const std::string rel = U8(e.path().lexically_relative(P(Scripts::Folder()))); ImGui::SetDragDropPayload("SCRIPT", rel.c_str(), rel.size() + 1); ImGui::TextUnformatted(name.c_str()); ImGui::EndDragDropSource(); }
            if (script && ImGui::BeginDragDropSource()) { ImGui::SetDragDropPayload("SCRIPT", scriptName.c_str(), scriptName.size() + 1); ImGui::TextUnformatted(name.c_str()); ImGui::EndDragDropSource(); }
            for (int kind = 0; kind < 2; kind++) if ((kind ? image : material) && ImGui::BeginDragDropSource()) {
                const std::string& what = kind ? imageName : materialName;
                ImGui::SetDragDropPayload(kind ? "TEXTURE" : "MATERIAL", what.c_str(), what.size() + 1); ImGui::TextUnformatted(name.c_str()); ImGui::EndDragDropSource();
            }
            if (ImGui::BeginPopupContextItem("sc")) {
                ImGui::BeginDisabled(play != Play::Stopped);
                if (isScene) { if (ImGui::MenuItem("Open")) Guard([this, path] { OpenScene(path); }); if (ImGui::MenuItem("Build starting here...")) OpenBuildDialog(path); ImGui::Separator(); }
                if (prefab) { if (ImGui::MenuItem("Open")) EditPrefab(PrefabName(path)); if (ImGui::MenuItem("Place in Scene")) if (auto* o = InstantiatePrefab(path)) Select(o->id); ImGui::Separator(); }
                if (model) { if (ImGui::MenuItem("Break into Pieces...")) OpenBreak(U8(e.path().lexically_relative(P(assetDir + "/models")).replace_extension()), nullptr); ImGui::Separator(); }
                if (ImGui::MenuItem("Rename...", "F2")) OpenRename(path);
                if (ImGui::MenuItem("Duplicate", "Ctrl+D")) DuplicateAsset(path);
                if (ImGui::BeginMenu("Move to")) { const auto all = AssetFiles::Destinations(path); for (auto& f : all) if (ImGui::MenuItem((ICON_FOLDER "  " + f.substr(assetDir.size() + 1)).c_str())) MoveAsset(path, f); if (all.empty()) ImGui::TextDisabled("There is no other folder for it"); ImGui::EndMenu(); }
                if (ImGui::MenuItem("Delete...", "Del")) OpenDelete(path);
                ImGui::EndDisabled(); ImGui::Separator(); if (ImGui::MenuItem("Show in Explorer")) Platform::Reveal(folder ? path : dir); ImGui::EndPopup();
            }
            const char* icon = folder ? ICON_FOLDER : isScene ? ICON_GLOBE : model ? ICON_CUBE : land ? ICON_TERRAIN : moves ? ICON_GRAPH : clip ? ICON_ANIMATION : sound ? ICON_SOUND : prefab ? ICON_PREFAB : script || cppFile ? ICON_CODE : graph ? ICON_GRAPH : shader ? ICON_SHADER : ICON_FILE;
            ImU32 col = folder ? IM_COL32(230, 190, 100, 255) : isScene ? IM_COL32(120, 180, 255, 255) : model ? IM_COL32(120, 220, 220, 255) : land ? IM_COL32(140, 200, 110, 255) : clip || moves ? IM_COL32(190, 170, 255, 255) : sound ? IM_COL32(255, 200, 130, 255) : prefab ? IM_COL32(140, 220, 150, 255) : cppFile ? IM_COL32(110, 170, 255, 255) : script ? IM_COL32(200, 150, 245, 255) : shader ? IM_COL32(255, 150, 120, 255) : IM_COL32(180, 180, 190, 255);
            ImDrawList* dl = ImGui::GetWindowDrawList(); float is = ImGui::GetFontSize() * 2.4f;
            if (material || view.raw) {
                ImTextureID picture = material ? MaterialThumbnail(materialName) : (ImTextureID)(intptr_t)view.raw; float a = view.raw ? (float)view.width / view.height : 1, h = is + 6, w = std::min(h * a, cell); h = w / a;
                ImVec2 c(p.x + cell / 2, p.y + 4 + is / 2); dl->AddImage(picture, ImVec2(c.x - w / 2, c.y - h / 2), ImVec2(c.x + w / 2, c.y + h / 2));
            } else dl->AddText(ImGui::GetFont(), is, ImVec2(p.x + (cell - is) / 2, p.y + 4), col, icon);
            ImVec2 ts = ImGui::CalcTextSize(name.c_str());
            dl->PushClipRect(p, ImVec2(p.x + cell, p.y + cell), true);
            dl->AddText(ImVec2(p.x + std::max(2.0f, (cell - ts.x) / 2), p.y + is + 8), ImGui::GetColorU32(ImGuiCol_Text), name.c_str());
            dl->PopClipRect();
            ImGui::EndGroup(); ImGui::PopID();
            if (dbl) {
                if (folder) enter = path;
                else if (isScene && play == Play::Stopped) Guard([this, path] { OpenScene(path); });
                else if (script || shader) OpenScriptFile(scriptName); else if (cppFile) OpenCpp(path, 0);
                else if (sound) PreviewSound(soundName);
                else if (moves) OpenStates(U8(e.path().lexically_relative(P(assetDir + "/animations")).replace_extension()));
                else if (clip) OpenAnimation(U8(e.path().lexically_relative(P(assetDir + "/animations")).replace_extension()));
                else if (model) OpenModel(U8(e.path().lexically_relative(P(assetDir + "/models")).replace_extension()));
                else if (prefab) EditPrefab(PrefabName(path));
            }
        }
        if (!enter.empty()) { dir = enter; projectFile.clear(); }
        if (ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered() && ImGui::IsMouseClicked(0)) { projectFile.clear(); previewFile.clear(); }
        if (ImGui::BeginPopupContextWindow("empty", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) { if (ImGui::MenuItem(ICON_FOLDER "  New Folder...", nullptr, false, stopped && dir != assetDir)) NewAssetFolder(); if (ImGui::MenuItem("Show in Explorer")) Platform::Reveal(dir); ImGui::EndPopup(); }
        if (ImGui::IsWindowFocused() && !projectFile.empty() && stopped && P(projectFile).parent_path() == P(dir)) {
            if (ImGui::IsKeyPressed(ImGuiKey_F2, false)) OpenRename(projectFile); else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D)) DuplicateAsset(projectFile); else if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) OpenDelete(projectFile);
        }
        ImGui::EndChild();
    }
    ImGui::End();
}

void Editor::ConsolePanel() {
    if (ImGui::Begin("Console")) {
        if (ImGui::Button("Clear")) LogEntries().clear();
        const char* names[] = { "Info", "Warnings", "Errors" };
        const ImVec4 cols[] = { ImVec4(0.85f, 0.87f, 0.9f, 1), ImVec4(1, 0.8f, 0.35f, 1), ImVec4(1, 0.45f, 0.4f, 1) };
        for (int i = 0; i < 3; i++) { ImGui::SameLine(); ImGui::Checkbox(names[i], &showLog[i]); }
        ImGui::BeginChild("log");
        std::string openFrom, problem; Code::Place cppPlace;
        for (auto& e : LogEntries()) if (showLog[(int)e.level]) {
            ImGui::PushStyleColor(ImGuiCol_Text, cols[(int)e.level]);
            if (e.count > 1) ImGui::TextWrapped("%s  (x%d)", e.text.c_str(), e.count); else ImGui::TextWrapped("%s", e.text.c_str());
            ImGui::PopStyleColor();
            bool over = ImGui::IsMouseHoveringRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()) && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
            if (e.level == LogLevel::Error && over && OpenScriptFromMessage(e.text, true)) { ImGui::SetTooltip("Double-click to open the script"); if (ImGui::IsMouseDoubleClicked(0)) openFrom = e.text; }
            else if (const auto own = e.level == LogLevel::Error && over ? Code::FromMessage(root, e.text, "assets/scripts/") : Code::Place(); own.line) { ImGui::SetTooltip("Double-click to open it in Visual Studio"); if (ImGui::IsMouseDoubleClicked(0)) cppPlace = own; }
            else if (e.level == LogLevel::Error && over) if (const auto at = Code::FromMessage(home, e.text); at.line) { ImGui::SetTooltip("Double-click to open it in Visual Studio"); std::string why; if (ImGui::IsMouseDoubleClicked(0) && !Code::Open(home, at, why)) problem = why; }
        }
        if (cppPlace.line) OpenCpp(cppPlace.file, cppPlace.line); if (!openFrom.empty()) OpenScriptFromMessage(openFrom, false); if (!problem.empty()) LOG_ERROR("%s", problem.c_str());
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) ImGui::SetScrollHereY(1);
        ImGui::EndChild();
    }
    ImGui::End();
}

// ---------------------------------------------------------------- undo: whole-scene snapshots

void Editor::CommitUndo() {
    dirty = false;
    if (play != Play::Stopped) return;
    std::string now = SceneText();
    if (now == current) return;
    undo.push_back({ std::move(current) }); current = std::move(now); redo.clear();
    if (undo.size() > 200) undo.erase(undo.begin());
}
void Editor::Restore(const std::string& s) { originals.clear(); seen.clear(); Json j; std::string e; if (Json::Parse(s, j, e)) { Prefabs::Sync(j); scene.Load(j); } gizmoActive = -1; dirty = false; }
void Editor::Undo() {
    if (play != Play::Stopped) return;
    CommitMaterial(); if (dirty) CommitUndo();
    CommitAnimation(); CommitStates(); if (undo.empty()) return;
    Step s = std::move(undo.back()); undo.pop_back();
    if (!s.material.empty()) { SwapMaterial(s); redo.push_back(std::move(s)); return; }
    if (!s.animation.empty()) { SwapAnimation(s); redo.push_back(std::move(s)); return; }
    if (!s.terrain.empty()) { SwapTerrain(s); redo.push_back(std::move(s)); return; }
    if (!s.states.empty()) { SwapStates(s); redo.push_back(std::move(s)); return; }
    redo.push_back({ std::move(current) }); Restore(s.scene); current = SceneText();
}
void Editor::Redo() {
    if (play != Play::Stopped || redo.empty()) return;
    Step s = std::move(redo.back()); redo.pop_back();
    if (!s.material.empty()) { SwapMaterial(s); undo.push_back(std::move(s)); return; }
    if (!s.animation.empty()) { SwapAnimation(s); undo.push_back(std::move(s)); return; }
    if (!s.terrain.empty()) { SwapTerrain(s); undo.push_back(std::move(s)); return; }
    if (!s.states.empty()) { SwapStates(s); undo.push_back(std::move(s)); return; }
    undo.push_back({ std::move(current) }); Restore(s.scene); current = SceneText();
}

// ---------------------------------------------------------------- play mode

void Editor::StartPlay(bool here) {
    if (InPrefab()) { AskPrefab([this, here] { StartPlay(here && !InPrefab()); }); return; }       // the game runs in the scene
    HideAnimation(); CommitStates(); if (dirty) CommitUndo(); if (cpp.failed) LOG_WARN("The C++ scripts have errors, so this is %s.", CppScripts::Loaded() ? "the last version that worked" : "the game without them");
    SaveAllScripts();                          // Play runs what is on screen
    App::Reset(); editSnapshot = SceneText(); editSelection = selection; physics.Reset(); scene.time = 0; scene.score = 0; scene.globals.clear(); scene.nextScene.clear();
    KeepRecovery(true);                        // a script that never ends stops the editor as well
    playScene = scene.file = scenePath.empty() ? "Untitled" : SceneName(scenePath); testFocus = 0; scene.net.reset();
    if (testPlayers > 1 || testOpen) {
        scene.net = NetSession::Host("Player 1"); wire = std::make_shared<NetLinks::Wire>(); wire->delay = testDelay / 1000;
        if (std::string e; testOpen && !scene.net->OpenDoor(NetSession::kPort, false, e)) LOG_ERROR("Other devices cannot join: %s", e.c_str());
        for (int i = 1; i < testPlayers; i++) { std::unique_ptr<NetLink> a, b; NetLinks::Pair(wire, a, b); scene.net->Add(std::move(a)); guests.push_back(std::make_unique<Guest>()); guests.back()->scene.net = NetSession::Join(std::move(b), "Player " + std::to_string(i + 1)); }
    }
    scene.tellEmpty = true; scene.toldEmpty.clear(); scene.arrived = nullptr;
    if (here) scene.arrived = [at = camPos, facing = camHeading](Scene& s) {
        auto* p = Net::LocalPlayer(s); if (!p) { LOG_WARN("Play from here: this scene has no player, so it starts as usual"); return; }
        StartSpot::Put(*p, at, facing); if (float gap = 0; ObjectTools::FloorBelow(s, *p, gap)) StartSpot::Put(*p, at - Axis(1) * gap, facing);
    };
    play = Play::Playing; focusTab = "Game"; focusDelay = 1; vrProblem.clear();
    if (playInVR && !VRSession::Start(renderer->Device(), renderer->Context(), vrSimulated, vrProblem)) LOG_ERROR("VR could not start: %s", vrProblem.c_str());
}
void Editor::StopPlay() {
    auto end = [&] { for (auto& g : guests) g->scene.End(); scene.End(); }; if (std::string problem; !CppScripts::Loaded()) end(); else if (!CppScripts::Guarded(end, problem)) LOG_ERROR("%s", problem.c_str());
    scene.gameInput = false; Input::CaptureMouse(false); VRSession::Stop(); scene.tellEmpty = false; scene.arrived = nullptr;
    Audio::StopAll(); Audio::SetAudience(nullptr); guests.clear(); wire.reset(); scene.net.reset(); testFocus = 0; Restore(editSnapshot); selection = editSelection; physics.Reset(); play = Play::Stopped; focusTab = "Scene"; focusDelay = 1; Actions::Restore(); Layers::Restore(); Materials::Restore(); App::Reset(); if (cpp.waiting) SwapCpp();
}
void Editor::SetPaused(bool p) { play = p ? Play::Paused : Play::Playing; if (p) { for (int i = 0; i <= (int)guests.size(); i++) PlayerScene(i).gameInput = false; Input::CaptureMouse(false); } }

// Scripts call Scene::LoadScene. While testing, scenes come straight from the project; Stop returns to the edited one.
void Editor::SwitchSceneIfRequested(Scene& s, Physics4D& p) {
    if (s.nextScene.empty()) return;
    std::string want = std::move(s.nextScene), text, err; s.nextScene.clear(); auto files = SceneFiles(); if (scenePath.empty()) files.push_back("");
    for (auto& path : files) if ((path.empty() ? playScene : SceneName(path)) == want) {
        Json j;
        if (path == scenePath) text = editSnapshot;            // the open scene, including unsaved edits
        else if (!ReadTextFile(path, text)) { LOG_ERROR("Could not read %s", path.c_str()); return; }
        if (!Json::Parse(text, j, err)) { LOG_ERROR("%s is damaged: %s", path.c_str(), err.c_str()); return; }
        Prefabs::Sync(j); bool input = s.gameInput;
        s.SwitchTo(j); s.file = want; s.gameInput = input; p.Reset(); if (&s != &scene) return; selection.clear(); gizmoActive = -1;
        LOG_INFO("Switched to scene '%s'", want.c_str());
        return;
    }
    LOG_ERROR("LoadScene: there is no scene named '%s' in the project", want.c_str());
}
std::string Editor::SceneName(const std::string& path) { return U8(P(path).stem()); }
std::vector<std::string> Editor::SceneFiles() const {
    std::vector<std::string> r; std::error_code ec;
    for (fs::recursive_directory_iterator it(P(assetDir), ec), end; !ec && it != end; it.increment(ec)) if (it->path().extension() == ".scene4d") r.push_back(U8(it->path()));
    std::sort(r.begin(), r.end());
    return r;
}

// ---------------------------------------------------------------- scene files

std::string Editor::WindowTitle() const {
    return (scenePath.empty() ? std::string("Untitled") : U8(P(scenePath).stem())) + (InPrefab() ? " (prefab)" : "") + (current != saved ? "*" : "") + " - " + U8(P(root).filename()) + " - 4DSpace Editor";
}
void Editor::NewScene() {
    CommitAnimation(); CommitStates(); originals.clear(); seen.clear(); anim = {}; scene.Clear(); selection.clear(); scenePath.clear(); undo.clear(); redo.clear();
    auto* sun = scene.Create("Sun"); sun->transform.position = { 0, 10, 0, 0 }; sun->transform.rotation = RotatePlane(XY, -30 * kDeg) * RotatePlane(YZ, -40 * kDeg); sun->Add<Light>()->intensity = 2.2f;
    auto* cam = scene.Create("Main Camera"); cam->transform.position = { 0, 2, -8, 0 }; cam->tag = kMainCamera; cam->Add<Camera>();
    current = saved = SceneText(); dirty = false;
}
bool Editor::OpenScene(const std::string& path) {
    std::string text, err; Json j;
    if (!ReadTextFile(path, text)) { LOG_ERROR("Could not read %s", path.c_str()); return false; }
    if (!Json::Parse(text, j, err) || !j.Find("objects")) { LOG_ERROR("%s is not a valid scene. %s", path.c_str(), err.c_str()); return false; }
    CommitAnimation(); CommitStates(); originals.clear(); seen.clear(); anim = {}; Prefabs::Forget(); Prefabs::Sync(j); scene.Load(j); selection.clear(); undo.clear(); redo.clear(); scenePath = U8(P(path));
    current = saved = SceneText(); dirty = false;
    LOG_INFO("Opened %s", scenePath.c_str());
    return true;
}
bool Editor::Save(bool as) {
    if (play != Play::Stopped) { LOG_WARN("Stop the game before saving"); return false; } if (InPrefab()) return SavePrefab();
    std::string path = scenePath;
    if (as || path.empty()) path = Platform::SaveFile(assetDir + "/scenes", scene.name);
    if (path.empty()) return false;
    if (dirty) CommitUndo();
    std::string name = U8(P(path).stem()); if (as || scenePath.empty()) scene.name = name;
    current = SceneText();
    if (!WriteTextFile(path, current)) { LOG_ERROR("Could not write %s", path.c_str()); return false; }
    saved = current; scenePath = U8(P(path)); LOG_INFO("Saved %s", scenePath.c_str());
    return true;
}
void Editor::Guard(std::function<void()> action) {
    if (InPrefab()) { AskPrefab([this, action] { Guard(action); }); return; }
    if (dirty) CommitUndo();
    pending = std::move(action); exiting = false;
    openUnsaved = current != saved;
}
void Editor::RequestExit() { if (play != Play::Stopped) StopPlay(); if (InPrefab()) { AskPrefab([this] { RequestExit(); }); return; } Guard([this] { wantsExit = true; ClearRecovery(); }); exiting = true; openUnsaved |= AnyScriptModified(); }
void Editor::UnsavedDialog() {
    if (openUnsaved) { ImGui::OpenPopup("Unsaved changes"); openUnsaved = false; }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("Unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    std::string what = current == saved ? "" : scenePath.empty() ? "this scene" : InPrefab() ? "the prefab '" + PrefabName(scenePath) + "'" : U8(P(scenePath).filename());
    if (exiting && AnyScriptModified()) what += what.empty() ? "your scripts" : " and your scripts";
    ImGui::Text("Save changes to %s first?", what.c_str());
    bool go = false;
    if (ImGui::Button("Save")) go = (current == saved || Save(false)) && (!exiting || SaveAllScripts());
    ImGui::SameLine(); if (ImGui::Button("Don't Save")) go = true;
    ImGui::SameLine(); if (ImGui::Button("Cancel")) { pending = nullptr; nextProject.clear(); nextScene.clear(); if (swapProgram) LOG_INFO("The new version is used after the next Rebuild and Restart."); swapProgram = false; ImGui::CloseCurrentPopup(); }
    if (go) { ImGui::CloseCurrentPopup(); auto f = std::move(pending); pending = nullptr; if (f) f(); }
    ImGui::EndPopup();
}

// ---------------------------------------------------------------- building a standalone game

// The scene list lives in build_settings.json in the project folder, with paths relative to assets/.
Editor::BuildSettings Editor::LoadBuildSettings() const {
    BuildSettings b; std::string text, err; Json j; auto files = SceneFiles();
    auto resolve = [&](const Json& v) { std::string p = assetDir + "/" + v.StringOr(""); return std::find(files.begin(), files.end(), p) != files.end() ? p : std::string(); };
    b.name = U8(P(root).filename());
    if (ReadTextFile(root + "/build_settings.json", text) && Json::Parse(text, j, err)) {
        if (auto* f = j.Find("name")) b.name = f->StringOr("Game");
        if (auto* f = j.Find("fullscreen")) b.fullscreen = f->BoolOr(false);
        if (auto* f = j.Find("vr")) b.vr = f->BoolOr(false);
        if (auto* f = j.Find("join")) b.join = f->StringOr("");
        if (auto* f = j.Find("vulkan")) b.vulkan = f->BoolOr(false);
        if (auto* f = j.Find("platform")) for (int i = 0; i < 3; i++) if (f->str == kPlatforms[i]) b.target = i;
        if (auto* f = j.Find("scenes")) for (auto& v : f->arr) if (auto p = resolve(v); !p.empty()) b.scenes.push_back(p);
        if (auto* f = j.Find("start")) b.start = resolve(*f);
    } else b.scenes = files;
    if (b.start.empty()) b.start = !scenePath.empty() ? scenePath : b.scenes.empty() ? "" : b.scenes[0];
    return b;
}
void Editor::SaveBuildSettings() {
    auto rel = [&](const std::string& p) { return p.rfind(assetDir + "/", 0) == 0 ? p.substr(assetDir.size() + 1) : p; };
    Json j = Json::MakeObject(), a = Json::MakeArray();
    for (auto& s : build.scenes) a.arr.push_back(rel(s));
    j.Set("name", build.name); j.Set("fullscreen", build.fullscreen); j.Set("vr", build.vr); j.Set("join", build.join); j.Set("platform", kPlatforms[build.target]); j.Set("vulkan", build.vulkan); j.Set("start", rel(build.start)); j.Set("scenes", std::move(a));
    if (!WriteTextFile(root + "/build_settings.json", j.Dump())) LOG_WARN("Could not save build_settings.json");
}
void Editor::OpenBuildDialog(const std::string& startScene) {
    if (InPrefab()) { AskPrefab([this, startScene] { OpenBuildDialog(startScene); }); return; }
    build = LoadBuildSettings(); openBuild = true; buildMessage.clear();
    if (!startScene.empty()) build.start = startScene;
    snprintf(buildName, sizeof buildName, "%s", build.name.c_str());
    snprintf(buildJoin, sizeof buildJoin, "%s", build.join.c_str()); snprintf(buildFolder, sizeof buildFolder, "%s", (root + "/Builds").c_str());
}
void Editor::BuildDialog() {
    if (openBuild) { ImGui::OpenPopup("Build Game"); openBuild = false; }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("Build Game", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    float em = ImGui::GetFontSize(), w = em * 24;
    auto has = [&](const std::string& p) { return std::find(build.scenes.begin(), build.scenes.end(), p) != build.scenes.end(); };
    if (!build.start.empty() && !has(build.start)) build.scenes.push_back(build.start);   // the start scene is always included

    ImGui::TextUnformatted("Scenes in the game");
    if (ImGui::BeginTable("scenes", 3, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter, ImVec2(em * 34, em * 10))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Include", ImGuiTableColumnFlags_WidthFixed); ImGui::TableSetupColumn("Start", ImGuiTableColumnFlags_WidthFixed); ImGui::TableSetupColumn("Scene");
        ImGui::TableHeadersRow();
        for (auto& p : SceneFiles()) {
            ImGui::PushID(p.c_str()); ImGui::TableNextRow();
            ImGui::TableNextColumn(); bool on = has(p);
            ImGui::BeginDisabled(p == build.start);
            if (ImGui::Checkbox("##in", &on)) { if (on) build.scenes.push_back(p); else build.scenes.erase(std::remove(build.scenes.begin(), build.scenes.end(), p), build.scenes.end()); }
            ImGui::EndDisabled();
            ImGui::TableNextColumn(); if (ImGui::RadioButton("##start", p == build.start)) build.start = p;
            ImGui::TableNextColumn(); ImGui::TextUnformatted(SceneName(p).c_str());
            if (p == scenePath) { ImGui::SameLine(); ImGui::TextDisabled("(open now)"); }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (scenePath.empty()) ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "The open scene has never been saved. Save it to be able to include it.");
    ImGui::SetNextItemWidth(w); ImGui::InputText("Game name", buildName, sizeof buildName);
    ImGui::SetNextItemWidth(w); ImGui::InputText("Output folder", buildFolder, sizeof buildFolder);
    ImGui::SameLine(); if (ImGui::Button("Browse...")) { auto f = Platform::PickFolder(buildFolder); if (!f.empty()) snprintf(buildFolder, sizeof buildFolder, "%s", f.c_str()); }
    ImGui::SetNextItemWidth(w); ImGui::Combo("Platform", &build.target, "Windows\0Web browser\0Meta Quest (standalone)\0");
    int graphics = build.vulkan; if (build.target != Web) { ImGui::SetNextItemWidth(w); if (ImGui::Combo("Graphics", &graphics, build.target == Quest ? "OpenGL ES\0Vulkan\0" : "Direct3D 11\0Vulkan\0")) build.vulkan = graphics; }
    ImGui::BeginDisabled(build.target != Desktop); ImGui::Checkbox("Start in full screen", &build.fullscreen);
    ImGui::Checkbox("Start in VR", &build.vr); ImGui::SetItemTooltip("Uses the connected headset. Without one, the game runs in its window."); ImGui::EndDisabled();
    if (Net::Uses(scene) || buildJoin[0]) { ImGui::SetNextItemWidth(w); if (ImGui::InputTextWithHint("Join at start", "Address, or empty", buildJoin, sizeof buildJoin)) build.join = buildJoin; ImGui::SetItemTooltip("The game joins the one that runs at this address, such as 192.168.1.5. Needed on the Quest, which has no field for it.\nLeave it empty to choose in the game's menu."); }
    ImGui::TextDisabled(build.target == Web ? "Creates %s/%s/index.html" : build.target == Quest ? "Creates %s/%s/%s.apk" : "Creates %s/%s/%s.exe", buildFolder, buildName, buildName);
    bool valid = buildName[0] && buildName[0] != '.' && buildFolder[0];
    for (const char* c = buildName; *c; c++) valid &= !strchr("<>:\"/\\|?*", *c) && (unsigned char)*c >= 32;
    if (!valid) ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "Enter a name without the characters < > : \" / \\ | ? *");
    if (!buildMessage.empty()) { ImGui::PushTextWrapPos(em * 34); ImGui::TextUnformatted(buildMessage.c_str()); ImGui::PopTextWrapPos(); }
    std::string out = std::string(buildFolder) + "/" + buildName; build.name = buildName;
    ImGui::BeginDisabled(!valid || build.start.empty() || cpp.game);
    bool go = ImGui::Button("Build"); ImGui::SameLine(); bool run = ImGui::Button("Build and Run");
    ImGui::EndDisabled();
    if (go || run) { SaveBuildSettings(); buildMessage = "Compiling the C++ scripts..."; const BuildSettings b = build; PrepareGame(b, [this, b, out, run](bool ok, const std::string& player) { if (ok) BuildGame(b, out, run, buildMessage, player); else buildMessage = "Build failed: " + player; }); }
    std::error_code ec;
    ImGui::SameLine(); ImGui::BeginDisabled(!valid || !fs::exists(P(out), ec)); if (ImGui::Button("Open Folder")) Platform::Reveal(out); ImGui::EndDisabled();
    ImGui::SameLine(); if (ImGui::Button("Close")) { if (valid) SaveBuildSettings(); ImGui::CloseCurrentPopup(); }
    ImGui::EndPopup();
}

// A build is a copy of this program plus game.json and scenes/. Finding game.json next to the
// executable makes it start as a game instead of the editor (see main.cpp).
bool Editor::BuildGame(const BuildSettings& b, const std::string& folder, bool run, std::string& message, const std::string& cppPlayer) {
    auto fail = [&](const std::string& m) { message = "Build failed: " + m; LOG_ERROR("%s", message.c_str()); return false; };
    std::vector<std::string> paths = b.scenes;
    if (b.start.empty()) return fail("choose a start scene.");
    if (std::find(paths.begin(), paths.end(), b.start) == paths.end()) paths.push_back(b.start);
    if (dirty) CommitUndo();
    if (!SaveAllScripts()) return fail("a script could not be saved. See the Console.");

    // Check everything before writing anything.
    std::vector<std::pair<std::string, std::string>> scenes; std::vector<std::pair<std::string, std::string>> links, used, files;   // files: path in the build, contents
    auto same = [](const std::string& x, const std::string& y) { return _stricmp(x.c_str(), y.c_str()) == 0; };   // file names ignore case
    std::vector<std::pair<std::string, std::string>> materials, textures, shaders; std::string missing;
    auto looks = [&](const std::string& where, const Scene& s) { auto f = s.References(); for (auto& r : f.materials) materials.push_back({ where, r }); for (auto& r : f.textures) textures.push_back({ where, r }); for (auto& r : f.shaders) shaders.push_back({ where, r }); for (auto& r : f.meshes) if (!GetMesh(r)) missing = where + " uses the mesh '" + r + "', which is missing or damaged."; for (auto& r : f.animations) if (!Animations::Find(r)) missing = where + " uses the animation '" + r + "', which is missing or damaged."; for (auto& r : f.prefabs) if (!Prefabs::Find(r)) missing = where + " uses the prefab '" + r + "', which is missing or damaged."; for (auto& r : f.states) if (!StateMachines::Find(r)) missing = where + " uses the animation states '" + r + "', which are missing or damaged."; for (auto& r : f.sounds) if (!Sounds::Find(r)) missing = where + " uses the sound '" + r + "', which is missing or damaged."; };
    CommitMaterial(); CommitAnimation(); CommitStates();
    for (auto& p : paths) {
        std::string text, err, name = SceneName(p); Json j;
        if (p == scenePath) text = SceneText();                 // include unsaved edits of the open scene
        else if (!ReadTextFile(p, text)) return fail("could not read " + p);
        if (!Json::Parse(text, j, err)) return fail(p + " is damaged: " + err);
        for (auto& s : scenes) if (same(s.first, name)) return fail("two scenes are named '" + name + "'. Scripts load scenes by name, so rename one.");
        if (Prefabs::Sync(j)) text = j.Dump();
        Scene check; check.Load(j);
        if (!FindGameCamera(check)) return fail("scene '" + name + "' has no active Camera, so it would show nothing.");
        for (auto& r : check.References().scenes) links.push_back({ name, r });
        for (auto& r : check.References().scripts) used.push_back({ "scene '" + name + "'", r });
        looks("scene '" + name + "'", check); check.ForEach([&](GameObject& o) { for (auto& c : o.components) if (dynamic_cast<MissingComponent*>(c.get())) missing = "scene '" + name + "': the component " + c->TypeName() + " of '" + o.name + "' does not exist or does not compile."; });
        scenes.push_back({ name, text });
    }
    for (auto& l : links) {
        bool found = false; for (auto& s : scenes) found |= s.first == l.second;
        if (!found) return fail("scene '" + l.first + "' leads to '" + l.second + "', which is not included. Tick it in the list or change the link.");
    }

    // Every script and prefab goes along, since scripts can load them by name.
    std::error_code ec; std::string warnings;
    for (fs::recursive_directory_iterator it(P(assetDir + "/prefabs"), ec), end; !ec && it != end; it.increment(ec)) if (it->path().extension() == ".prefab4d") {
        std::string rel = U8(it->path().lexically_relative(P(assetDir))), text, err; Json j;
        if (!ReadTextFile(U8(it->path()), text) || !Json::Parse(text, j, err)) return fail(rel + " is damaged.");
        Scene check; check.Instantiate(j); for (auto& r : check.References().scripts) used.push_back({ rel, r });
        looks(rel, check); files.push_back({ rel, text });
    }
    for (auto& u : used) { auto& i = Scripts::Inspect(u.second); if (!i.ok) return fail(u.first + " uses the script '" + u.second + "', which has a problem: " + i.error); }
    for (auto& n : Scripts::List()) {
        std::string text; if (!ReadTextFile(Scripts::Folder() + "/" + n, text)) return fail("could not read script " + n);
        for (size_t p = 0; (p = text.find("scene.load", p)) != std::string::npos; p += 10) {
            size_t a = text.find_first_not_of(" (", p + 10), line = text.rfind('\n', p), comment = text.find("--", line == std::string::npos ? 0 : line);
            if (a == std::string::npos || (text[a] != '"' && text[a] != '\'') || comment < p) continue;
            size_t e = text.find(text[a], a + 1); if (e == std::string::npos) continue;
            std::string to = text.substr(a + 1, e - a - 1); bool found = false; for (auto& s : scenes) found |= s.first == to;
            if (!found) warnings += "\nWarning: " + n + " loads the scene '" + to + "', which is not included.";
        }
        files.push_back({ "scripts/" + n, text });
    }

    if (!missing.empty()) return fail(missing);
    files.push_back({ "input.json", Actions::Project().Save().Dump() }); files.push_back({ "layers.json", Layers::Project().Save() }); files.push_back({ "order.json", RunOrder::Project().Save() });
    for (auto& n : Models::List()) { std::string text; if (!ReadTextFile(Models::PathOf(n), text)) return fail("could not read the model " + n); files.push_back({ "models/" + n + ".model4d", std::move(text) }); }
    for (auto& n : Terrains::List()) { auto* t = Terrains::Find(n); if (!t) { warnings += "\nWarning: the terrain '" + n + "' is damaged and was left out."; continue; } files.push_back({ "terrains/" + n + ".terrain4d", t->Save() }); }
    for (auto& n : Animations::List()) { auto* c = Animations::Find(n); if (!c) { warnings += "\nWarning: the animation '" + n + "' is damaged and was left out."; continue; } files.push_back({ "animations/" + n + ".anim4d", c->Save() }); }
    for (auto& n : StateMachines::List()) { auto* m = StateMachines::Find(n); if (!m) { warnings += "\nWarning: the animation states '" + n + "' are damaged and were left out."; continue; } files.push_back({ "animations/" + n + ".states4d", m->Save() }); }
    for (auto& n : Sounds::List()) { std::string text; if (!Sounds::Find(n)) { warnings += "\nWarning: the sound '" + n + "' is damaged and was left out."; continue; } if (!ReadTextFile(Sounds::PathOf(n), text)) return fail("could not read the sound " + n); files.push_back({ "sounds/" + n + ".wav", std::move(text) }); }
    for (auto& m : materials) if (!Materials::Find(m.second)) return fail(m.first + " uses the material '" + m.second + "', which is missing or damaged.");
    for (auto& n : Materials::List()) {
        Surface* s = Materials::Find(n); if (!s) { warnings += "\nWarning: the material '" + n + "' is damaged and was left out."; continue; }
        auto f = ReferencesOf([&](Visitor& v) { s->Reflect(v); }); std::string where = "the material '" + n + "'";
        for (auto& t : f.textures) textures.push_back({ where, t });
        for (auto& t : f.shaders) shaders.push_back({ where, t });
        files.push_back({ "materials/" + n + ".mat4d", Materials::Text(*s) });
    }
    for (auto& s : shaders) {
        auto* i = Shaders::Find(s.second); if (!i) return fail(s.first + " uses the shader '" + s.second + "', which was not found.");
        if (!i->ok) return fail(s.first + " uses the shader '" + s.second + "', which has a problem: " + i->error);
    }
    for (auto& n : Shaders::List()) {
        std::string text, error, file = Shaders::FileName(n); int line = 0; if (!ReadTextFile(assetDir + "/shaders/" + file, text)) return fail("could not read shader " + file);
        if (!renderer->CheckShader(n, Shaders::ParseFile(file, text), error, line)) {
            for (auto& s : shaders) if (s.second == n) return fail(s.first + " uses the shader '" + n + "', which has a problem: " + error);
            warnings += "\nWarning: the shader '" + n + "' has a problem: " + error;
        }
        files.push_back({ "shaders/" + file, text });
    }
    for (auto& t : textures) if (!Textures::Exists(t.second)) return fail(t.first + " uses the texture '" + t.second + "', which was not found.");
    for (auto& n : Textures::List()) { std::string data; if (!ReadTextFile(assetDir + "/textures/" + n, data)) return fail("could not read texture " + n); files.push_back({ "textures/" + n, std::move(data) }); }

    const bool vulkan = b.vulkan && b.target != Web;
    if (b.target != Desktop) {
        // Browsers and the Quest get ready-made shaders and images in one format and of a size they can handle.
        for (auto& f : files) if (f.first.rfind("textures/", 0) == 0 && !ToPng(assetDir + "/" + f.first, 2048, f.second)) return fail("the texture " + f.first + " could not be converted");
        Json packed, g = Json::MakeObject(); std::string error; if (!renderer->Portable(Shaders::List(), packed, error, vulkan) || (vulkan && !ToSpirv(packed, error))) return fail(error);
        g.Set("title", b.name); if (!b.join.empty()) g.Set("join", b.join); g.Set("start", SceneName(b.start)); files.push_back({ "game.json", g.Dump() }); files.push_back({ "shaders.json", packed.Dump() }); for (auto& s : scenes) files.push_back({ "scenes/" + s.first + ".scene4d", s.second });
        std::string result = folder + "/index.html"; const std::string platforms = home + "/platforms"; if (b.target == Web ? !ExportWeb(platforms, folder, b.name, files, error, cppPlayer) : !ExportQuest(platforms, folder, b.name, files, vulkan, result, error, cppPlayer)) return fail(error);
        message = "Built " + result + " with " + std::to_string(scenes.size()) + (scenes.size() == 1 ? " scene." : " scenes."); LOG_INFO("%s", message.c_str()); if (!warnings.empty()) { LOG_WARN("%s", warnings.c_str() + 1); message += warnings; }
        if (run && b.target == Web) Platform::Launch(result); if (run && b.target == Quest && !InstallOnQuest(result, b.name, error)) { message += "\nIt could not be started: " + error; LOG_WARN("%s", error.c_str()); } return true;
    }
    if (!cppPlayer.empty()) { std::string library; if (!ReadTextFile(cppPlayer, library)) return fail("could not read " + cppPlayer); files.push_back({ "Scripts.dll", std::move(library) }); }
    std::string program = Platform::ExePath();
    if (vulkan) {
        Json packed; std::string error; if (!renderer->Portable(Shaders::List(), packed, error, true) || !ToSpirv(packed, error)) return fail(error); files.push_back({ "shaders.json", packed.Dump() });
        program = home + "/platforms/windows-vulkan/player.exe"; if (!fs::exists(P(program), ec)) return fail("the Vulkan player is missing from platforms/windows-vulkan. Run build.bat.");
    }
    fs::path dir = P(folder), exe = dir / P(b.name + ".exe");
    fs::create_directories(dir / "scenes", ec);
    if (ec) return fail("could not create " + folder + ": " + ec.message());
    fs::copy_file(P(program), exe, fs::copy_options::overwrite_existing, ec);
    if (ec) return fail("could not write " + U8(exe) + ". Is the game still running?");
    // Drop scenes that an earlier build listed but this one does not.
    std::string old, err; Json oj;
    if (ReadTextFile(U8(dir / "game.json"), old) && Json::Parse(old, oj, err)) if (auto* f = oj.Find("scenes")) for (auto& v : f->arr) {
        bool keep = v.str.empty() || v.str.find_first_of("/\\:") != std::string::npos;
        for (auto& s : scenes) keep |= same(s.first, v.str);
        if (!keep) fs::remove(dir / "scenes" / P(v.str + ".scene4d"), ec);
    }
    if (oj.Find("files")) for (auto& v : oj.Find("files")->arr) {
        bool ours = false; for (const char* f : { "scripts/", "prefabs/", "models/", "animations/", "sounds/", "materials/", "textures/", "shaders/" }) ours |= v.str.rfind(f, 0) == 0; ours |= v.str == "shaders.json" || v.str == "Scripts.dll";
        ours = ours && v.str.find("..") == std::string::npos && v.str.find(':') == std::string::npos;
        for (auto& f : files) if (same(f.first, v.str)) ours = false;
        if (ours) fs::remove(dir / P(v.str), ec);
    }
    Json fileNames = Json::MakeArray();
    for (auto& f : files) {
        fs::create_directories((dir / P(f.first)).parent_path(), ec);
        if (!WriteTextFile(U8(dir / P(f.first)), f.second)) return fail("could not write " + f.first + " to " + folder);
        fileNames.arr.push_back(f.first);
    }
    Json g = Json::MakeObject(), names = Json::MakeArray();
    for (auto& s : scenes) {
        if (!WriteTextFile(U8(dir / "scenes" / P(s.first + ".scene4d")), s.second)) return fail("could not write scene '" + s.first + "' to " + folder);
        names.arr.push_back(s.first);
    }
    g.Set("title", b.name); g.Set("fullscreen", b.fullscreen); g.Set("vr", b.vr); if (!b.join.empty()) g.Set("join", b.join); g.Set("width", 1280); g.Set("height", 720);
    g.Set("start", SceneName(b.start)); g.Set("scenes", std::move(names)); g.Set("files", std::move(fileNames));
    if (!WriteTextFile(U8(dir / "game.json"), g.Dump())) return fail("could not write game.json to " + folder);
    message = "Built " + U8(exe) + " with " + std::to_string(scenes.size()) + (scenes.size() == 1 ? " scene." : " scenes.");
    LOG_INFO("%s", message.c_str());
    if (!warnings.empty()) { LOG_WARN("%s", warnings.c_str() + 1); message += warnings; }
    if (run) Platform::Launch(U8(exe));
    return true;
}
