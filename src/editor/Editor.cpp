// Editor shell: menus, toolbar, hierarchy, project, console, undo, scene files and game builds.
#include "Editor.h"
#include "../engine/Animation.h"
#include "../engine/Model.h"
#include "../engine/Assets.h"
#include "../engine/Convex4D.h"
#include "../engine/CustomShader.h"
#include "../engine/Particles.h"
#include "../engine/Results.h"
#include "../engine/Input.h"
#include "../engine/VR.h"
#include "../vr/Session.h"
#include "Export.h"
#include "../engine/Log.h"
#include "../engine/Material.h"
#include "../engine/Script.h"
#include "../game/Behaviours.h"
#include "Icons.h"
#include "Platform.h"
#include "imgui_internal.h"
#include <filesystem>

namespace fs = std::filesystem;

static std::string U8(const fs::path& p) { auto s = p.generic_u8string(); return std::string(s.begin(), s.end()); }
static fs::path P(const std::string& s) { return fs::u8path(s); }

enum { Desktop, Web, Quest }; static const char* const kPlatforms[] = { "windows", "web", "quest" };
void Editor::Init(Renderer* r, const std::string& projectRoot, const std::string& editorHome, const EditorStartup& st) {
    home = projects.home = editorHome;
    renderer = r; root = projectRoot; assetDir = root + "/assets";
    std::error_code ec;
    fs::create_directories(P(assetDir + "/scenes"), ec); fs::create_directories(P(assetDir + "/prefabs"), ec); fs::create_directories(P(assetDir + "/scripts"), ec);
    fs::create_directories(P(assetDir + "/materials"), ec); fs::create_directories(P(assetDir + "/textures"), ec); fs::create_directories(P(assetDir + "/models"), ec); fs::create_directories(P(assetDir + "/animations"), ec); fs::create_directories(P(assetDir + "/sounds"), ec); fs::create_directories(P(assetDir + "/shaders"), ec); projectDir = assetDir;
    Assets::SetRoot(assetDir); Results::SetFolder(root + "/Results");
    std::string first = st.scene.empty() ? assetDir + "/scenes/Sample.scene4d" : U8(fs::absolute(P(st.scene), ec).lexically_normal());
    if (st.scene.empty() && !fs::exists(P(first), ec)) { first = assetDir + "/scenes/Main.scene4d"; if (!fs::exists(P(first), ec)) { auto all = SceneFiles(); first = all.empty() ? "" : all[0]; } }
    if (first.empty() || !OpenScene(first)) NewScene();
    LOG_INFO("4DSpace ready. Hold the right mouse button in the Scene view to fly; press Play to walk around.");
    if (!st.select.empty()) if (auto* o = scene.Find(st.select)) selection = { o->id };
    playInVR = st.vr || st.vrSimulated; vrSimulated = st.vrSimulated;
    if (st.mode == "projection") viewMode = ViewMode::Projection; else if (st.mode == "both") viewMode = ViewMode::Both;
    if (st.tool == "rotate") tool = Tool::Rotate; else if (st.tool == "scale") tool = Tool::Scale;
    if (st.hasCam) { camPos = st.camPos; camHeading = RotatePlane(XZ, -st.yaw * kDeg) * RotatePlane(ZW, -st.turnW * kDeg); camPitch = st.pitch; }
    if (st.play) { StartPlay(); scene.gameInput = true; }
    if (!st.material.empty()) { selection.clear(); selectedMaterial = st.material; projectDir = assetDir + "/materials"; }
    if (!st.script.empty()) OpenScriptFile(st.script);
    if (!st.import.empty() && !ImportModelFile(st.import, true, false)) LOG_ERROR("Nothing was imported.");
    if (!st.animation.empty()) OpenAnimationAt(st.animation);
    if (!st.focusTab.empty()) { focusTab = st.focusTab; focusDelay = 4; }
    if (!st.buildTo.empty()) {
        BuildSettings b = LoadBuildSettings(); b.name = U8(P(st.buildTo).filename()); b.target = Desktop; for (int i = 0; i < 3; i++) if (st.platform == kPlatforms[i]) b.target = i; b.vulkan = st.graphics == "vulkan"; std::string m;
        if (!st.scene.empty()) b.start = scenePath;
        BuildGame(b, st.buildTo, false, m);
    }
}

// ---------------------------------------------------------------- frame

void Editor::DockLayout(ImGuiID dock) {
    static bool first = true; if (first && !ImGui::FindWindowSettingsByID(ImHashStr("Animation"))) settle = 5; first = false;      // panels that are new to a layout come up in front; the project belongs there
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
    ImGui::DockBuilderDockWindow("Scene", mid); ImGui::DockBuilderDockWindow("Game", mid); ImGui::DockBuilderDockWindow("Script", mid); ImGui::DockBuilderDockWindow("Shader Graph", mid);
    ImGui::DockBuilderDockWindow("Inspector", right); ImGui::DockBuilderDockWindow("4D Preview", rightBottom);
    ImGui::DockBuilderDockWindow("Project", bottom); ImGui::DockBuilderDockWindow("Console", bottom); ImGui::DockBuilderDockWindow("Particles", bottom); ImGui::DockBuilderDockWindow("Animation", bottom);
    ImGui::DockBuilderFinish(dock);
    if (focusTab.empty()) focusTab = "Scene";   // keep a tab that was asked for already
    focusDelay = 3;
}

std::string Editor::Describe() const {
    std::string s = "objects " + std::to_string([&] { int n = 0; scene.ForEach([&](GameObject&) { n++; }); return n; }()) +
        ", undo " + std::to_string(undo.size()) + ", " + (play == Play::Stopped ? "stopped" : play == Play::Playing ? "playing" : "paused") + ", " + (current != saved ? "modified" : "saved");
    if (auto* o = Primary()) {
        Vec4 p = o->World().t, c = o->transform.scale; Angles6 a = ToAngles(o->transform.rotation); char b[320];
        snprintf(b, sizeof b, ", selected %d '%s' pos %.2f %.2f %.2f %.2f rot %.1f %.1f %.1f %.1f %.1f %.1f scale %.2f %.2f %.2f %.2f", (int)selection.size(), o->name.c_str(),
                 p.x, p.y, p.z, p.w, a.a[0], a.a[1], a.a[2], a.a[3], a.a[4], a.a[5], c.x, c.y, c.z, c.w);
        s += b;
    }
    char cam[96]; snprintf(cam, sizeof cam, ", camera W %.2f", camPos.w);
    return s + cam + ", scene " + scene.name + ", score " + std::to_string(scene.score);
}

void Editor::Frame(float dt) {
    Audio::SetPaused(play == Play::Paused && !stepOnce);
    if (play == Play::Playing || stepOnce) {
        float step = stepOnce ? 1 / 60.0f : std::min(dt, 0.1f);
        scene.Update(step); physics.Update(scene, step);
        SwitchSceneIfRequested();
        stepOnce = false;
    }
    if (play != Play::Stopped && VR::Active()) RenderVR(*renderer, scene, play == Play::Paused ? "Paused in the editor" : "");
    selection.erase(std::remove_if(selection.begin(), selection.end(), [&](uint64_t id) { return !scene.Find(id); }), selection.end());

    if (!selection.empty()) selectedMaterial.clear();
    PreviewParticles(dt);
    if (ImGui::GetTime() > nextRefresh) {        // pick up files changed by other programs
        nextRefresh = ImGui::GetTime() + 1; if (materialDirty.empty()) Materials::Refresh(); if (animationDirty.empty()) Animations::Refresh(); Sounds::Refresh();
        bool fresh = Shaders::Refresh(); if (renderer->RefreshTextures() || fresh) thumbnails.clear();
    }

    MenuBar(); Toolbar(); StatusBar();
    ImGuiID dock = ImGui::GetID("MainDock");
    DockLayout(dock);
    ImGui::DockSpaceOverViewport(dock, ImGui::GetMainViewport());
    HierarchyPanel(); InspectorPanel(); ProjectPanel(); ConsolePanel();
    ImGui::SetNextWindowSize(ImVec2(400, 300), ImGuiCond_FirstUseEver);
    ScenePanel(dt); GamePanel(); ScriptPanel(); GraphPanel(dt); PreviewPanel(dt); ParticlePanel(); AnimationPanel(dt);
    if (focusDelay > 0 && --focusDelay == 0) ImGui::SetWindowFocus(focusTab.c_str());
    if (settle > 0 && --settle == 0) { ImGui::SetWindowFocus("Project"); if (focusTab.empty()) focusTab = "Scene"; focusDelay = 1; }     // back to where it was in the next frame
    projects.Popup(); if (!projects.chosen.empty()) { std::string next = std::move(projects.chosen); projects.chosen.clear(); if (next != root) { nextProject = next; RequestExit(); } }
    BuildDialog(); UnsavedDialog(); NewScriptDialog(); NewMaterialDialog(); ModelDialog();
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
    if (dirty && !ImGui::IsAnyItemActive() && gizmoActive < 0) CommitUndo();
}

void Editor::Shortcuts() {
    ImGuiIO& io = ImGui::GetIO();
    // Works even while the game has the mouse and keyboard.
    if (!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_P)) { if (play == Play::Stopped) StartPlay(); else StopPlay(); return; }
    if (scriptFocused || graphFocused || io.WantTextInput || flying || scene.gameInput || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) return;
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S)) Save(false);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S)) Save(true);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_N)) Guard([this] { NewScene(); });
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_B)) OpenBuildDialog();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z)) Undo();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y)) Redo();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D)) DuplicateSelection();
    if (!animationFocused && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) DeleteSelection();
    if (io.KeyCtrl || io.KeyAlt) return;
    if (Input::Pressed(Key::Q)) tool = Tool::Select;
    if (Input::Pressed(Key::W)) tool = Tool::Move;
    if (Input::Pressed(Key::E)) tool = Tool::Rotate;
    if (Input::Pressed(Key::R)) tool = Tool::Scale;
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
    scene.ForEach([&](GameObject& p) { if (&p != &o && p.ActiveInHierarchy() && p.Get<PlayerController>()) { p.active = false; LOG_INFO("Switched off '%s', since '%s' is the player now", p.name.c_str(), o.name.c_str()); } });
    scene.ForEach([&](GameObject& c) { auto* k = c.Get<Camera>(); if (k && k->enabled && c.ActiveInHierarchy() && !c.IsDescendantOf(&o)) { k->enabled = false; LOG_INFO("Switched off the camera '%s', since '%s' has its own", c.name.c_str(), o.name.c_str()); } });
}

void Editor::CreateMenu(GameObject* parent) {
    auto done = [&](GameObject* o) { Select(o->id); Changed(); };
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
    if (ImGui::BeginMenu("3D Model")) {
        for (auto& m : Models::List()) if (ImGui::MenuItem(m.c_str())) if (auto* o = AddModel(m, parent)) done(o);
        ImGui::Separator(); if (ImGui::MenuItem("Import...")) { auto f = Platform::OpenModel(); if (!f.empty()) OpenImportModel(f); } ImGui::EndMenu();
    }
    if (ImGui::MenuItem("Directional Light")) { auto* o = Spawn("Directional Light", parent); o->transform.rotation = RotatePlane(YZ, -40 * kDeg); o->Add<Light>(); done(o); }
    if (ImGui::MenuItem("Point Light")) { auto* o = Spawn("Point Light", parent); auto* l = o->Add<Light>(); l->type = Light::Point; l->intensity = 6; done(o); }
    if (ImGui::BeginMenu("Particles")) { for (int i = 0; i < ParticlePresets::count; i++) if (ImGui::MenuItem(ParticlePresets::names[i])) SpawnParticles(i, parent); ImGui::EndMenu(); }
    if (ImGui::MenuItem("Sound")) { auto* o = Spawn("Sound", parent); o->Add<AudioSource>(); done(o); }
    if (ImGui::MenuItem("Fullscreen Effect")) { auto* o = Spawn("Fullscreen Effect", parent); o->Add<FullscreenEffect>(); done(o); }
    if (ImGui::MenuItem("Camera")) { auto* o = Spawn("Camera", parent); o->SetWorldRotation(SceneCamera().basis); o->Add<Camera>(); done(o); }
    if (ImGui::BeginMenu("Player")) {
        for (int third = 0; third < 2; third++) if (ImGui::MenuItem(third ? "Third Person" : "First Person")) { auto* o = Spawn("Player", parent); AddPlayerController(*o, third ? "ThirdPersonController" : "FirstPersonController"); done(o); }
        ImGui::EndMenu();
    }
    ImGui::Separator();
    if (ImGui::MenuItem(ICON_CODE "  Lua Script...")) { if (parent) Select(parent->id); OpenNewScript(Primary() != nullptr); }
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
        if (ImGui::MenuItem("Save As...", "Ctrl+Shift+S", false, stopped)) Save(true);
        ImGui::Separator();
        if (ImGui::MenuItem("Load Sample Scene", nullptr, false, stopped)) Guard([this] { NewScene(); WriteSampleScripts(Scripts::Folder()); BuildSampleScene(scene); undo.clear(); current = SceneText(); saved.clear(); });
        if (ImGui::MenuItem("Load Showcase Scene", nullptr, false, stopped)) Guard([this] { NewScene(); WriteShowcaseAssets(assetDir); BuildShowcaseScene(scene); undo.clear(); current = SceneText(); saved.clear(); });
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
        if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, !selection.empty())) DuplicateSelection();
        if (ImGui::MenuItem("Delete", "Del", false, !selection.empty())) DeleteSelection();
        if (ImGui::MenuItem("Focus Selected", Input::Label(Key::F).c_str(), false, !selection.empty())) Focus();
        ImGui::Separator();
        ImGui::SetNextItemWidth(80); ImGui::DragFloat("Move Snap", &snap, 0.05f, 0.01f, 10);
        ImGui::SetNextItemWidth(80); ImGui::DragFloat("Rotation Snap", &snapAngle, 1, 1, 90);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Create")) { CreateMenu(nullptr); ImGui::EndMenu(); }
    if (ImGui::BeginMenu("Window")) {
        static const char* const panels[][2] = { { "Scene", "Scene" }, { "Game", "Game" }, { "Script", "Script Editor" }, { "Shader Graph", "Shader Graph" }, { "Particles", "Particle Editor" }, { "Animation", "Animation" }, { nullptr, nullptr },
            { "Hierarchy", "Hierarchy" }, { "Inspector", "Inspector" }, { "4D Preview", "4D Preview" }, { "Project", "Project" }, { "Console", "Console" }, { nullptr, nullptr } };
        for (auto& p : panels) if (!p[0]) ImGui::Separator(); else if (ImGui::MenuItem(p[1])) { focusTab = p[0]; focusDelay = 2; }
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
            { Tool::Rotate, ICON_ROTATE, "Rotate in any of the six 4D planes", Key::E }, { Tool::Scale, ICON_SCALE, "Scale", Key::R } };
        for (auto& t : tools) if (toggle(t.icon, tool == t.t, (std::string(t.name) + " (" + Input::Label(t.key) + ")").c_str())) tool = t.t;
        ImGui::SameLine(0, 14);
        if (toggle(localSpace ? ICON_CUBE " Local" : ICON_GLOBE " World", false, "Gizmo orientation")) localSpace = !localSpace;
        if (toggle("Snap", snapping, "Snap moves and rotations. Hold Ctrl to invert. Step sizes are in the Edit menu.")) snapping = !snapping;
        ImGui::SameLine(0, 14);
        ImGui::BeginDisabled(play != Play::Stopped);
        if (toggle(ICON_SAVE, false, "Save scene (Ctrl+S)")) Save(false);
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
        if (toggle("VR", playInVR, "Play in a VR headset, such as a Quest connected with Link or Air Link")) playInVR = !playInVR;
        ImGui::EndDisabled();
        if (play != Play::Stopped) { ImGui::SameLine(0, 14); ImGui::AlignTextToFramePadding(); ImGui::TextColored(ImVec4(1, 0.75f, 0.3f, 1), play == Play::Paused ? "Paused" : "Playing: changes are undone on Stop"); }
    }
    ImGui::End();
}

void Editor::StatusBar() {
    if (ImGui::BeginViewportSideBar("##status", ImGui::GetMainViewport(), ImGuiDir_Down, ImGui::GetFrameHeight() + 2, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::SetCursorPosY(3);
        ImGui::TextDisabled("%.0f FPS    Camera  X %.1f  Y %.1f  Z %.1f  W %.2f    Drawn %d  Off-slice %d  Tetrahedra %d", ImGui::GetIO().Framerate, camPos.x, camPos.y, camPos.z, camPos.w,
                            sceneStats.drawn, sceneStats.culled, sceneStats.tetrahedra);
        if (play != Play::Stopped) { ImGui::SameLine(0, 20); ImGui::TextDisabled("Bodies %d  Contacts %d", physics.bodyCount, physics.contactCount); }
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
    if (!toggle) { selection = { id }; return; }
    auto it = std::find(selection.begin(), selection.end(), id);
    if (it != selection.end()) selection.erase(it); else selection.push_back(id);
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
    HideAnimation();
    for (auto* o : SelectedRoots()) scene.Destroy(*o);
    scene.FlushDestroyed(); selection.clear(); gizmoActive = -1; Changed();
}
void Editor::DuplicateSelection() {
    HideAnimation();
    std::vector<uint64_t> fresh;
    for (auto* o : SelectedRoots()) fresh.push_back(scene.Instantiate(Scene::SaveObject(*o), o->parent)->id);
    if (!fresh.empty()) { selection = fresh; Changed(); }
}

static uint64_t s_dragged = 0, s_dropTarget = 0; static bool s_dropped = false;

void Editor::HierarchyNode(GameObject& o) {
    ImGui::PushID((int)o.id);
    ImGuiTreeNodeFlags f = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnDoubleClick;
    if (IsSelected(o.id)) f |= ImGuiTreeNodeFlags_Selected;
    if (o.children.empty()) f |= ImGuiTreeNodeFlags_Leaf;
    const char* icon = o.Get<Camera>() ? ICON_CAMERA : o.Get<Light>() ? ICON_LIGHT : o.Get<MeshRenderer>() ? ICON_CUBE : o.Get<ParticleSystem>() ? ICON_PARTICLES : o.Get<AudioSource>() ? ICON_SOUND : ICON_EMPTY;
    bool dim = !o.ActiveInHierarchy(), open;
    if (dim) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    if (renaming == o.id) {
        open = ImGui::TreeNodeEx("##n", f | ImGuiTreeNodeFlags_AllowOverlap, "%s", icon);
        ImGui::SameLine(); ImGui::SetNextItemWidth(-FLT_MIN);
        if (renameFocus) { ImGui::SetKeyboardFocusHere(); renameFocus = false; }
        bool enter = ImGui::InputText("##rename", renameText, sizeof renameText, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        if (enter || ImGui::IsItemDeactivated()) { if (!ImGui::IsKeyPressed(ImGuiKey_Escape) && renameText[0]) { o.name = renameText; Changed(); } renaming = 0; }
    } else {
        open = ImGui::TreeNodeEx("##n", f, "%s  %s", icon, o.name.c_str());
        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) Select(o.id, ImGui::GetIO().KeyCtrl);
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) { Select(o.id); Focus(); }
        if (ImGui::BeginDragDropSource()) { ImGui::SetDragDropPayload("OBJECT", &o.id, sizeof o.id); ImGui::TextUnformatted(o.name.c_str()); ImGui::EndDragDropSource(); }
        if (ImGui::BeginDragDropTarget()) {
            if (auto* p = ImGui::AcceptDragDropPayload("OBJECT")) { s_dragged = *(uint64_t*)p->Data; s_dropTarget = o.id; s_dropped = true; }
            if (auto* p = ImGui::AcceptDragDropPayload("SCRIPT")) { AttachScript(o, (const char*)p->Data); Select(o.id); }
            if (auto* p = ImGui::AcceptDragDropPayload("MATERIAL")) { SetMaterial(o, (const char*)p->Data); Select(o.id); }
            if (auto* p = ImGui::AcceptDragDropPayload("TEXTURE")) { SetTexture(o, (const char*)p->Data); Select(o.id); }
            ImGui::EndDragDropTarget();
        }
        if (ImGui::BeginPopupContextItem("ctx")) {
            if (!IsSelected(o.id)) Select(o.id);
            if (ImGui::MenuItem("Rename")) { renaming = o.id; renameFocus = true; snprintf(renameText, sizeof renameText, "%s", o.name.c_str()); }
            if (ImGui::MenuItem("Duplicate", "Ctrl+D")) pending = [this] { DuplicateSelection(); };
            if (ImGui::MenuItem("Delete", "Del")) pending = [this] { DeleteSelection(); };
            if (o.parent && ImGui::MenuItem("Unparent")) { s_dragged = o.id; s_dropTarget = 0; s_dropped = true; }
            if (ImGui::MenuItem("Save as Prefab")) SaveAsPrefab(o);
            ImGui::Separator();
            if (ImGui::BeginMenu("Create Child")) { CreateMenu(&o); ImGui::EndMenu(); }
            ImGui::EndPopup();
        }
    }
    if (dim) ImGui::PopStyleColor();
    if (open) { for (size_t i = 0; i < o.children.size(); i++) HierarchyNode(*o.children[i]); ImGui::TreePop(); }
    ImGui::PopID();
}

void Editor::HierarchyPanel() {
    if (ImGui::Begin("Hierarchy")) {
        if (ImGui::Button(ICON_ADD)) ImGui::OpenPopup("create");
        if (ImGui::BeginPopup("create")) { CreateMenu(nullptr); ImGui::EndPopup(); }
        ImGui::SameLine(); ImGui::SetNextItemWidth(-FLT_MIN); ImGui::InputTextWithHint("##filter", "Search", filter, sizeof filter);
        ImGui::BeginChild("tree");
        if (filter[0]) {
            scene.ForEach([&](GameObject& o) {
                if (!ImStristr(o.name.c_str(), nullptr, filter, nullptr)) return;
                ImGui::PushID((int)o.id); if (ImGui::Selectable(o.name.c_str(), IsSelected(o.id))) Select(o.id, ImGui::GetIO().KeyCtrl); ImGui::PopID();
            });
        } else for (size_t i = 0; i < scene.roots.size(); i++) HierarchyNode(*scene.roots[i]);
        ImVec2 rest = ImGui::GetContentRegionAvail();
        ImGui::InvisibleButton("rest", ImVec2(std::max(rest.x, 10.0f), std::max(rest.y, 30.0f)));   // empty area: drop to unparent, click to deselect
        if (ImGui::IsItemClicked()) selection.clear();
        if (ImGui::BeginDragDropTarget()) {
            if (auto* p = ImGui::AcceptDragDropPayload("OBJECT")) { s_dragged = *(uint64_t*)p->Data; s_dropTarget = 0; s_dropped = true; }
            if (auto* p = ImGui::AcceptDragDropPayload("MODEL")) if (auto* o = AddModel((const char*)p->Data, nullptr)) { Select(o->id); Changed(); }
            if (auto* p = ImGui::AcceptDragDropPayload("PREFAB")) if (auto* o = InstantiatePrefab((const char*)p->Data)) Select(o->id);
            ImGui::EndDragDropTarget();
        }
        if (ImGui::BeginPopupContextItem("restctx")) { CreateMenu(nullptr); ImGui::EndPopup(); }
        ImGui::EndChild();
    }
    ImGui::End();
    // Structural changes wait until the tree has been drawn.
    if (s_dropped) { s_dropped = false; if (auto* o = scene.Find(s_dragged)) if (scene.Reparent(*o, scene.Find(s_dropTarget))) Changed(); }
    if (pending && !openUnsaved && !ImGui::IsPopupOpen("Unsaved changes")) { auto f = std::move(pending); pending = nullptr; f(); }
}

// ---------------------------------------------------------------- project and console

void Editor::SaveAsPrefab(GameObject& o) {
    HideAnimation();
    std::string base; for (char c : o.name) base += strchr("<>:\"/\\|?*", c) ? '_' : c;
    std::string path = assetDir + "/prefabs/" + base + ".prefab4d"; std::error_code ec;
    for (int i = 2; fs::exists(P(path), ec); i++) path = assetDir + "/prefabs/" + base + " " + std::to_string(i) + ".prefab4d";
    if (WriteTextFile(path, Scene::SaveObject(o).Dump())) LOG_INFO("Saved prefab %s", path.c_str()); else LOG_ERROR("Could not write %s", path.c_str());
}
GameObject* Editor::InstantiatePrefab(const std::string& path) {
    std::string text, err; Json j;
    if (!ReadTextFile(path, text) || !Json::Parse(text, j, err)) { LOG_ERROR("Could not load prefab %s %s", path.c_str(), err.c_str()); return nullptr; }
    auto* o = scene.Instantiate(j);
    Vec4 p = camPos + SceneCamera().basis.Col(2) * 7; for (int i = 0; i < 4; i++) p[i] = std::round(p[i] * 2) / 2;
    o->transform.position = p; Changed();
    return o;
}

void Editor::ProjectPanel() {
    if (ImGui::Begin("Project")) {
        std::string& dir = projectDir;
        std::error_code ec;
        ImGui::BeginDisabled(dir == assetDir);
        if (ImGui::Button("Up")) dir = U8(P(dir).parent_path());
        ImGui::EndDisabled();
        ImGui::SameLine(); if (ImGui::Button("Show in Explorer")) Platform::Reveal(dir);
        ImGui::SameLine(); if (ImGui::Button(ICON_ADD " New")) ImGui::OpenPopup("new asset");
        if (ImGui::BeginPopup("new asset")) {
            if (ImGui::MenuItem(ICON_CODE "  Lua Script...")) OpenNewScript(false);
            if (ImGui::MenuItem(ICON_MATERIAL "  Material...")) OpenNewMaterial(0);
            ImGui::Separator();
            if (ImGui::MenuItem(ICON_GRAPH "  Material Shader Graph...")) OpenNewShader(false, true);
            if (ImGui::MenuItem(ICON_GRAPH "  Fullscreen Shader Graph...")) OpenNewShader(true, true);
            ImGui::Separator();
            if (ImGui::MenuItem(ICON_SHADER "  Material Shader...")) OpenNewShader(false);
            if (ImGui::MenuItem(ICON_SHADER "  Fullscreen Shader...")) OpenNewShader(true);
            ImGui::EndPopup();
        }
        ImGui::SameLine(); if (ImGui::Button(ICON_IMAGE " Import Image...")) { auto f = Platform::OpenImage(); if (!f.empty()) ImportImage(f); }
        ImGui::SetItemTooltip("Or drop image files from Explorer onto this window");
        ImGui::SameLine(); if (ImGui::Button(ICON_CUBE " Import 3D Model...")) { auto f = Platform::OpenModel(); if (!f.empty()) OpenImportModel(f); }
        ImGui::SetItemTooltip("Turns a .glb, .gltf, .obj or .stl file into a 4D model. Or drop such files from Explorer onto this window.");
        ImGui::SameLine(); if (ImGui::Button(ICON_SOUND " Import Sound...")) { auto f = Platform::OpenSound(); if (!f.empty()) ImportSound(f); }
        ImGui::SetItemTooltip("wav, mp3, m4a, aac, wma or flac. Or drop such files from Explorer onto this window.");
        ImGui::SameLine(); ImGui::TextDisabled("%s", dir.substr(root.size() + 1).c_str());
        ImGui::BeginChild("files");
        float cell = ImGui::GetFontSize() * 6.5f; int cols = std::max(1, (int)(ImGui::GetContentRegionAvail().x / (cell + 8))), n = 0;
        std::string enter;
        for (auto& e : fs::directory_iterator(P(dir), ec)) {
            std::string path = U8(e.path()), name = U8(e.path().stem()), ext = U8(e.path().extension());
            const bool sound = ext == ".wav"; const std::string soundName = sound ? U8(e.path().lexically_relative(P(assetDir + "/sounds")).replace_extension()) : ""; bool folder = e.is_directory(ec), isScene = ext == ".scene4d", prefab = ext == ".prefab4d", script = ext == ".lua", material = ext == ".mat4d", graph = ext == ".graph4d", clip = ext == ".anim4d", shader = ext == ".hlsl" || graph, model = ext == ".model4d", image = Assets::IsImage(path) && path.rfind(assetDir + "/textures/", 0) == 0;
            std::string materialName = material ? U8(e.path().lexically_relative(P(assetDir + "/materials")).replace_extension()) : "", imageName = image ? U8(e.path().lexically_relative(P(assetDir + "/textures"))) : "";
            std::string scriptName = shader ? U8(e.path().lexically_relative(P(assetDir + "/shaders"))) : script ? U8(e.path().lexically_relative(P(Scripts::Folder()))) : "";
            if (n++ % cols) ImGui::SameLine();
            ImGui::PushID(path.c_str()); ImGui::BeginGroup();
            ImVec2 p = ImGui::GetCursorScreenPos();
            bool clicked = ImGui::Selectable("##f", path == scenePath || (material && materialName == selectedMaterial), ImGuiSelectableFlags_AllowDoubleClick, ImVec2(cell, cell * 0.85f));
            bool dbl = ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0);
            if (clicked && material) { selection.clear(); selectedMaterial = materialName; }
            TextureView view = image ? renderer->Texture(imageName) : TextureView();
            if (view.raw) {
                if (ImGui::BeginItemTooltip()) { float k = ImGui::GetFontSize() * 14 / std::max(view.width, view.height); ImGui::Image((ImTextureID)(intptr_t)view.raw, ImVec2(view.width * k, view.height * k)); ImGui::Text("%s, %d x %d", imageName.c_str(), view.width, view.height); ImGui::TextDisabled("Drag onto an object to apply"); ImGui::EndTooltip(); }
            } else ImGui::SetItemTooltip("%s", folder ? name.c_str() : isScene ? (name + "\nDouble-click to open").c_str() : model ? (name + "\nDrag into the scene, double-click to change how it continues along W").c_str() : sound ? (name + "\nDouble-click to listen, drag onto the Sound of an AudioSource").c_str() : clip ? (name + "\nDouble-click to edit it with the selected object").c_str() : prefab ? (name + "\nDrag into the scene").c_str() : script ? (name + "\nDouble-click to edit, drag onto an object to attach").c_str() : shader ? (name + "\nDouble-click to edit").c_str() : material ? (name + "\nClick to edit, drag onto an object to apply").c_str() : U8(e.path().filename()).c_str());
            if (sound && ImGui::BeginDragDropSource()) { ImGui::SetDragDropPayload("SOUND", soundName.c_str(), soundName.size() + 1); ImGui::TextUnformatted(name.c_str()); ImGui::EndDragDropSource(); }
            if (model && ImGui::BeginDragDropSource()) { const std::string m = U8(e.path().lexically_relative(P(assetDir + "/models")).replace_extension()); ImGui::SetDragDropPayload("MODEL", m.c_str(), m.size() + 1); ImGui::TextUnformatted(name.c_str()); ImGui::EndDragDropSource(); }
            if (prefab && ImGui::BeginDragDropSource()) { ImGui::SetDragDropPayload("PREFAB", path.c_str(), path.size() + 1); ImGui::TextUnformatted(name.c_str()); ImGui::EndDragDropSource(); }
            if (script && ImGui::BeginDragDropSource()) { ImGui::SetDragDropPayload("SCRIPT", scriptName.c_str(), scriptName.size() + 1); ImGui::TextUnformatted(name.c_str()); ImGui::EndDragDropSource(); }
            for (int kind = 0; kind < 2; kind++) if ((kind ? image : material) && ImGui::BeginDragDropSource()) {
                const std::string& what = kind ? imageName : materialName;
                ImGui::SetDragDropPayload(kind ? "TEXTURE" : "MATERIAL", what.c_str(), what.size() + 1); ImGui::TextUnformatted(name.c_str()); ImGui::EndDragDropSource();
            }
            if (isScene && ImGui::BeginPopupContextItem("sc")) {
                ImGui::BeginDisabled(play != Play::Stopped);
                if (ImGui::MenuItem("Open")) Guard([this, path] { OpenScene(path); });
                if (ImGui::MenuItem("Build starting here...")) OpenBuildDialog(path);
                ImGui::EndDisabled(); ImGui::EndPopup();
            }
            const char* icon = folder ? ICON_FOLDER : isScene ? ICON_GLOBE : model ? ICON_CUBE : clip ? ICON_ANIMATION : sound ? ICON_SOUND : prefab ? ICON_PREFAB : script ? ICON_CODE : graph ? ICON_GRAPH : shader ? ICON_SHADER : ICON_FILE;
            ImU32 col = folder ? IM_COL32(230, 190, 100, 255) : isScene ? IM_COL32(120, 180, 255, 255) : model ? IM_COL32(120, 220, 220, 255) : clip ? IM_COL32(190, 170, 255, 255) : sound ? IM_COL32(255, 200, 130, 255) : prefab ? IM_COL32(140, 220, 150, 255) : script ? IM_COL32(200, 150, 245, 255) : shader ? IM_COL32(255, 150, 120, 255) : IM_COL32(180, 180, 190, 255);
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
                else if (script || shader) OpenScriptFile(scriptName);
                else if (sound) PreviewSound(soundName);
                else if (clip) OpenAnimation(U8(e.path().lexically_relative(P(assetDir + "/animations")).replace_extension()));
                else if (model) OpenModel(U8(e.path().lexically_relative(P(assetDir + "/models")).replace_extension()));
                else if (prefab) if (auto* o = InstantiatePrefab(path)) Select(o->id);
            }
        }
        if (!enter.empty()) dir = enter;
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
        std::string openFrom;
        for (auto& e : LogEntries()) if (showLog[(int)e.level]) {
            ImGui::PushStyleColor(ImGuiCol_Text, cols[(int)e.level]);
            if (e.count > 1) ImGui::TextWrapped("%s  (x%d)", e.text.c_str(), e.count); else ImGui::TextWrapped("%s", e.text.c_str());
            ImGui::PopStyleColor();
            bool over = ImGui::IsMouseHoveringRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()) && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
            if (e.level == LogLevel::Error && over && OpenScriptFromMessage(e.text, true)) { ImGui::SetTooltip("Double-click to open the script"); if (ImGui::IsMouseDoubleClicked(0)) openFrom = e.text; }
        }
        if (!openFrom.empty()) OpenScriptFromMessage(openFrom, false);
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
void Editor::Restore(const std::string& s) { originals.clear(); seen.clear(); Json j; std::string e; if (Json::Parse(s, j, e)) scene.Load(j); gizmoActive = -1; dirty = false; }
void Editor::Undo() {
    if (play != Play::Stopped) return;
    CommitMaterial(); if (dirty) CommitUndo();
    CommitAnimation(); if (undo.empty()) return;
    Step s = std::move(undo.back()); undo.pop_back();
    if (!s.material.empty()) { SwapMaterial(s); redo.push_back(std::move(s)); return; }
    if (!s.animation.empty()) { SwapAnimation(s); redo.push_back(std::move(s)); return; }
    redo.push_back({ std::move(current) }); current = std::move(s.scene); Restore(current);
}
void Editor::Redo() {
    if (play != Play::Stopped || redo.empty()) return;
    Step s = std::move(redo.back()); redo.pop_back();
    if (!s.material.empty()) { SwapMaterial(s); undo.push_back(std::move(s)); return; }
    if (!s.animation.empty()) { SwapAnimation(s); undo.push_back(std::move(s)); return; }
    undo.push_back({ std::move(current) }); current = std::move(s.scene); Restore(current);
}

// ---------------------------------------------------------------- play mode

void Editor::StartPlay() {
    HideAnimation(); if (dirty) CommitUndo();
    SaveAllScripts();                          // Play runs what is on screen
    editSnapshot = SceneText(); editSelection = selection; physics.Reset(); scene.time = 0; scene.score = 0; scene.globals.clear(); scene.nextScene.clear();
    play = Play::Playing; focusTab = "Game"; focusDelay = 1; vrProblem.clear();
    if (playInVR && !VRSession::Start(renderer->Device(), renderer->Context(), vrSimulated, vrProblem)) LOG_ERROR("VR could not start: %s", vrProblem.c_str());
}
void Editor::StopPlay() {
    scene.gameInput = false; Input::CaptureMouse(false); VRSession::Stop();
    Audio::StopAll(); Restore(editSnapshot); selection = editSelection; physics.Reset(); play = Play::Stopped; focusTab = "Scene"; focusDelay = 1;
}
void Editor::SetPaused(bool p) { play = p ? Play::Paused : Play::Playing; if (p) { scene.gameInput = false; Input::CaptureMouse(false); } }

// Scripts call Scene::LoadScene. While testing, scenes come straight from the project; Stop returns to the edited one.
void Editor::SwitchSceneIfRequested() {
    if (scene.nextScene.empty()) return;
    std::string want = std::move(scene.nextScene), text, err; scene.nextScene.clear();
    for (auto& path : SceneFiles()) if (SceneName(path) == want) {
        Json j;
        if (path == scenePath) text = editSnapshot;            // the open scene, including unsaved edits
        else if (!ReadTextFile(path, text)) { LOG_ERROR("Could not read %s", path.c_str()); return; }
        if (!Json::Parse(text, j, err)) { LOG_ERROR("%s is damaged: %s", path.c_str(), err.c_str()); return; }
        bool input = scene.gameInput;
        scene.SwitchTo(j); scene.gameInput = input; physics.Reset(); selection.clear(); gizmoActive = -1;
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
    return (scenePath.empty() ? std::string("Untitled") : U8(P(scenePath).stem())) + (current != saved ? "*" : "") + " - " + U8(P(root).filename()) + " - 4DSpace Editor";
}
void Editor::NewScene() {
    CommitAnimation(); originals.clear(); seen.clear(); anim = {}; scene.Clear(); selection.clear(); scenePath.clear(); undo.clear(); redo.clear();
    auto* sun = scene.Create("Sun"); sun->transform.position = { 0, 10, 0, 0 }; sun->transform.rotation = RotatePlane(XY, -30 * kDeg) * RotatePlane(YZ, -40 * kDeg); sun->Add<Light>()->intensity = 2.2f;
    auto* cam = scene.Create("Main Camera"); cam->transform.position = { 0, 2, -8, 0 }; cam->Add<Camera>();
    current = saved = SceneText(); dirty = false;
}
bool Editor::OpenScene(const std::string& path) {
    std::string text, err; Json j;
    if (!ReadTextFile(path, text)) { LOG_ERROR("Could not read %s", path.c_str()); return false; }
    if (!Json::Parse(text, j, err) || !j.Find("objects")) { LOG_ERROR("%s is not a valid scene. %s", path.c_str(), err.c_str()); return false; }
    CommitAnimation(); originals.clear(); seen.clear(); anim = {}; scene.Load(j); selection.clear(); undo.clear(); redo.clear(); scenePath = U8(P(path));
    current = saved = SceneText(); dirty = false;
    LOG_INFO("Opened %s", scenePath.c_str());
    return true;
}
bool Editor::Save(bool as) {
    if (play != Play::Stopped) { LOG_WARN("Stop the game before saving"); return false; }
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
    if (dirty) CommitUndo();
    pending = std::move(action); exiting = false;
    openUnsaved = current != saved;
}
void Editor::RequestExit() { if (play != Play::Stopped) StopPlay(); Guard([this] { wantsExit = true; }); exiting = true; openUnsaved |= AnyScriptModified(); }
void Editor::UnsavedDialog() {
    if (openUnsaved) { ImGui::OpenPopup("Unsaved changes"); openUnsaved = false; }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("Unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    std::string what = current == saved ? "" : scenePath.empty() ? "this scene" : U8(P(scenePath).filename());
    if (exiting && AnyScriptModified()) what += what.empty() ? "your scripts" : " and your scripts";
    ImGui::Text("Save changes to %s first?", what.c_str());
    bool go = false;
    if (ImGui::Button("Save")) go = (current == saved || Save(false)) && (!exiting || SaveAllScripts());
    ImGui::SameLine(); if (ImGui::Button("Don't Save")) go = true;
    ImGui::SameLine(); if (ImGui::Button("Cancel")) { pending = nullptr; nextProject.clear(); ImGui::CloseCurrentPopup(); }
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
    j.Set("name", build.name); j.Set("fullscreen", build.fullscreen); j.Set("vr", build.vr); j.Set("platform", kPlatforms[build.target]); j.Set("vulkan", build.vulkan); j.Set("start", rel(build.start)); j.Set("scenes", std::move(a));
    if (!WriteTextFile(root + "/build_settings.json", j.Dump())) LOG_WARN("Could not save build_settings.json");
}
void Editor::OpenBuildDialog(const std::string& startScene) {
    build = LoadBuildSettings(); openBuild = true; buildMessage.clear();
    if (!startScene.empty()) build.start = startScene;
    snprintf(buildName, sizeof buildName, "%s", build.name.c_str());
    snprintf(buildFolder, sizeof buildFolder, "%s", (root + "/Builds").c_str());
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
    ImGui::TextDisabled(build.target == Web ? "Creates %s/%s/index.html" : build.target == Quest ? "Creates %s/%s/%s.apk" : "Creates %s/%s/%s.exe", buildFolder, buildName, buildName);
    bool valid = buildName[0] && buildName[0] != '.' && buildFolder[0];
    for (const char* c = buildName; *c; c++) valid &= !strchr("<>:\"/\\|?*", *c) && (unsigned char)*c >= 32;
    if (!valid) ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "Enter a name without the characters < > : \" / \\ | ? *");
    if (!buildMessage.empty()) { ImGui::PushTextWrapPos(em * 34); ImGui::TextUnformatted(buildMessage.c_str()); ImGui::PopTextWrapPos(); }
    std::string out = std::string(buildFolder) + "/" + buildName; build.name = buildName;
    ImGui::BeginDisabled(!valid || build.start.empty());
    bool go = ImGui::Button("Build"); ImGui::SameLine(); bool run = ImGui::Button("Build and Run");
    ImGui::EndDisabled();
    if (go || run) { SaveBuildSettings(); BuildGame(build, out, run, buildMessage); }
    std::error_code ec;
    ImGui::SameLine(); ImGui::BeginDisabled(!valid || !fs::exists(P(out), ec)); if (ImGui::Button("Open Folder")) Platform::Reveal(out); ImGui::EndDisabled();
    ImGui::SameLine(); if (ImGui::Button("Close")) { if (valid) SaveBuildSettings(); ImGui::CloseCurrentPopup(); }
    ImGui::EndPopup();
}

// A build is a copy of this program plus game.json and scenes/. Finding game.json next to the
// executable makes it start as a game instead of the editor (see main.cpp).
bool Editor::BuildGame(const BuildSettings& b, const std::string& folder, bool run, std::string& message) {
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
    auto looks = [&](const std::string& where, const Scene& s) { auto f = s.References(); for (auto& r : f.materials) materials.push_back({ where, r }); for (auto& r : f.textures) textures.push_back({ where, r }); for (auto& r : f.shaders) shaders.push_back({ where, r }); for (auto& r : f.meshes) if (!GetMesh(r)) missing = where + " uses the mesh '" + r + "', which is missing or damaged."; for (auto& r : f.animations) if (!Animations::Find(r)) missing = where + " uses the animation '" + r + "', which is missing or damaged."; for (auto& r : f.sounds) if (!Sounds::Find(r)) missing = where + " uses the sound '" + r + "', which is missing or damaged."; };
    CommitMaterial(); CommitAnimation();
    for (auto& p : paths) {
        std::string text, err, name = SceneName(p); Json j;
        if (p == scenePath) text = SceneText();                 // include unsaved edits of the open scene
        else if (!ReadTextFile(p, text)) return fail("could not read " + p);
        if (!Json::Parse(text, j, err)) return fail(p + " is damaged: " + err);
        for (auto& s : scenes) if (same(s.first, name)) return fail("two scenes are named '" + name + "'. Scripts load scenes by name, so rename one.");
        Scene check; check.Load(j);
        if (!FindGameCamera(check)) return fail("scene '" + name + "' has no active Camera, so it would show nothing.");
        for (auto& r : check.References().scenes) links.push_back({ name, r });
        for (auto& r : check.References().scripts) used.push_back({ "scene '" + name + "'", r });
        looks("scene '" + name + "'", check);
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
    for (auto& n : Models::List()) { std::string text; if (!ReadTextFile(Models::PathOf(n), text)) return fail("could not read the model " + n); files.push_back({ "models/" + n + ".model4d", std::move(text) }); }
    for (auto& n : Animations::List()) { auto* c = Animations::Find(n); if (!c) { warnings += "\nWarning: the animation '" + n + "' is damaged and was left out."; continue; } files.push_back({ "animations/" + n + ".anim4d", c->Save() }); }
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
        g.Set("title", b.name); g.Set("start", SceneName(b.start)); files.push_back({ "game.json", g.Dump() }); files.push_back({ "shaders.json", packed.Dump() }); for (auto& s : scenes) files.push_back({ "scenes/" + s.first + ".scene4d", s.second });
        std::string result = folder + "/index.html"; const std::string platforms = home + "/platforms"; if (b.target == Web ? !ExportWeb(platforms, folder, b.name, files, error) : !ExportQuest(platforms, folder, b.name, files, vulkan, result, error)) return fail(error);
        message = "Built " + result + " with " + std::to_string(scenes.size()) + (scenes.size() == 1 ? " scene." : " scenes."); LOG_INFO("%s", message.c_str()); if (!warnings.empty()) { LOG_WARN("%s", warnings.c_str() + 1); message += warnings; }
        if (run && b.target == Web) Platform::Launch(result); if (run && b.target == Quest && !InstallOnQuest(result, b.name, error)) { message += "\nIt could not be started: " + error; LOG_WARN("%s", error.c_str()); } return true;
    }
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
        bool ours = false; for (const char* f : { "scripts/", "prefabs/", "models/", "animations/", "sounds/", "materials/", "textures/", "shaders/" }) ours |= v.str.rfind(f, 0) == 0; ours |= v.str == "shaders.json";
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
    g.Set("title", b.name); g.Set("fullscreen", b.fullscreen); g.Set("vr", b.vr); g.Set("width", 1280); g.Set("height", 720);
    g.Set("start", SceneName(b.start)); g.Set("scenes", std::move(names)); g.Set("files", std::move(fileNames));
    if (!WriteTextFile(U8(dir / "game.json"), g.Dump())) return fail("could not write game.json to " + folder);
    message = "Built " + U8(exe) + " with " + std::to_string(scenes.size()) + (scenes.size() == 1 ? " scene." : " scenes.");
    LOG_INFO("%s", message.c_str());
    if (!warnings.empty()) { LOG_WARN("%s", warnings.c_str() + 1); message += warnings; }
    if (run) Platform::Launch(U8(exe));
    return true;
}
