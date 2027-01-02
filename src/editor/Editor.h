#pragma once
#include "../engine/Humanoid.h"
#include "../engine/Animation.h"
#include "../engine/Components.h"
#include "../engine/Net.h"
#include "../engine/Physics4D.h"
#include "../engine/Script.h"
#include "../engine/Sound.h"
#include "../engine/Terrain.h"
#include "AssetWatch.h"
#include "GameView.h"
#include "Code.h"
#include "Projects.h"
#include "Rename.h"
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// Options for automated runs, see README.
struct EditorStartup {
    std::string platform, graphics, join, scene, select, focusTab, mode, tool, buildTo, script, material, import, animation, rig, code, file;
    std::string prefab;      // opened for editing
    bool automated = false, recovery = false, rebuild = false, play = false, hasCam = false, vr = false, vrSimulated = false;
    int players = 1, control = 0; float delay = 0;      // control: which player gets the keyboard, from 1
    Vec4 camPos; float yaw = 0, pitch = 0, turnW = 0;
};

class Editor {
public:
    Editor(); ~Editor();
    void Init(Renderer* renderer, const std::string& projectRoot, const std::string& editorHome, const EditorStartup& start);
    void Frame(float dt);
    void RequestExit();
    void ImportFiles(const std::vector<std::string>& paths);   // dropped onto the window
    bool wantsExit = false; std::string nextProject, nextScene;       // open this one after the exit
    bool swapProgram = false; const std::string& Home() const { return home; }      // the editor was rebuilt: replace the program before that
    std::string WindowTitle() const;
    std::string Describe() const;              // one-line state summary for automated runs

private:
    enum class Tool { Select, Move, Rotate, Scale, Sculpt };
    enum class Play { Stopped, Playing, Paused };

    // Editor.cpp
    void MenuBar(); void Toolbar(); void StatusBar(); void DockLayout(ImGuiID dock); void Shortcuts();
    void HierarchyPanel(); void HierarchyNode(GameObject& o);
    void ProjectPanel(); void ConsolePanel(); void BuildDialog(); void UnsavedDialog();
    void CreateMenu(GameObject* parent);
    GameObject* Spawn(const std::string& name, GameObject* parent);
    void NewScene(); bool OpenScene(const std::string& path); bool Save(bool as); void Guard(std::function<void()> action);
    void StartPlay(bool here = false); void StopPlay(); void SetPaused(bool p);
    std::vector<std::string> SceneFiles() const;         // every scene in the project, sorted
    static std::string SceneName(const std::string& path);
    void SwitchSceneIfRequested(Scene& s, Physics4D& p);
    struct BuildSettings { std::vector<std::string> scenes; std::string start, name, join; bool fullscreen = false, vr = false, vulkan = false; int target = 0; };   // scenes and start are paths
    bool BuildGame(const BuildSettings& b, const std::string& folder, bool run, std::string& message, const std::string& cppPlayer = "");       // cppPlayer: from PrepareGame
    BuildSettings LoadBuildSettings() const; void SaveBuildSettings();
    void OpenBuildDialog(const std::string& startScene = "");
    void Changed() { dirty = true; }
    void CommitUndo(); void Undo(); void Redo(); void Restore(const std::string& snapshot);
    // PrefabPanel.cpp
    GameObject* CopyOf(GameObject& o) const; void EditCopy(uint64_t id, std::function<bool(struct Json&)> edit); void PrefabHeader(GameObject& o); std::vector<uint64_t> SelectedCopies() const; void UnpackPrefabs(const std::vector<uint64_t>& ids, bool completely); static void ForgetPart(GameObject& o);
    // The prefab editor: while a prefab is open, `scene` holds its contents and scenePath is its file. What was open before waits in `outer`, the scene first.
    bool InPrefab() const { return !outer.empty(); } static std::string PrefabName(const std::string& path); void EditPrefab(const std::string& name); bool OpenPrefab(const std::string& name); void ClosePrefab(); void AskPrefab(std::function<void()> then); void BackTo(size_t level);
    bool SavePrefab(); void KeepInPrefab(); void PrefabBar(bool path); void NewPrefab();
    // Recovery.cpp: unsaved work, for after a crash. A file in Recovery for each running editor.
    struct Recovered { std::string file, scene, text, time; std::vector<std::pair<std::string, std::string>> before; std::vector<std::pair<std::string, std::string>> scripts, graphs; }; std::vector<Recovered> found; std::string kept, recoveryFile; double nextKeep = 0; bool recovering = false;
    void FindRecovery(); void KeepRecovery(bool now); void ClearRecovery(); void RecoveryDialog(); void Recover(const Recovered& r); void ReadUnsaved(Recovered& r) const; void OpenUnsaved(const Recovered& r); std::vector<std::pair<std::string, std::string>> UnsavedGraphs() const; void OpenUnsavedGraph(const std::string& name, const std::string& text);
    void DeleteSelection(); void DuplicateSelection(); void SaveAsPrefab(GameObject& o); GameObject* InstantiatePrefab(const std::string& path);
    GameObject* Primary() const { return selection.empty() ? nullptr : scene.Find(selection.back()); }
    bool IsSelected(uint64_t id) const { return std::find(selection.begin(), selection.end(), id) != selection.end(); }
    void Select(uint64_t id, bool toggle = false);
    void BoneNode(GameObject& o, const struct Model& m, int bone, const std::vector<int>& on); void PutOnBone(GameObject& o, GameObject& model, int bone); void DrawBones(const Camera4& cam, ImVec2 pos, ImVec2 size); void DrawLinks(const Camera4& cam, ImVec2 pos, ImVec2 size);
    int SelectedBone(uint64_t id) const { return boneModel == id && selection.size() == 1 && selection[0] == id ? boneIndex : -1; }
    void SelectRange(uint64_t id, bool keep);            // from the anchor to id, in the order of the Hierarchy
    void ClickRow(uint64_t id); void SelectionKeys();
    std::vector<GameObject*> SelectedRoots() const;      // selected objects without a selected ancestor

    // ObjectPanel.cpp
    std::string clipboard; bool ownClipboard = false;     // ownClipboard: automated runs leave the one of Windows alone
    bool CanPaste() const; void CopySelection(); void CutSelection(); void PasteObjects(bool asChild); void RenameObject(); void DropToFloor(); void AlignWithView(); void PasteComponent(const std::string& text);

    // SceneView.cpp
    void ScenePanel(float dt); void GamePanel(); bool DrawGame(RenderTarget& t, Scene& s, int w, int h); void StatsOverlay(ImVec2 pos, ImVec2 size); void PreviewPanel(float dt);
    void FlyCamera(float dt); void ArrowCamera(float dt); void DropObjects(ImVec2 pos, ImVec2 size); void EndDrop(); void DrawGizmos(const Scene& s, const Camera4& cam, ImVec2 pos, ImVec2 size); void DrawColliders(const Scene& s, const Camera4& cam, ImVec2 pos, ImVec2 size, bool chosen); void Focus(); void Gizmo(const Camera4& cam, ImVec2 pos, ImVec2 size, bool hovered);
    void AxisWidget(const Camera4& cam, ImVec2 center, float r); void WRuler(ImVec2 pos, ImVec2 size);
    struct RulerView { float range = 12, height = 0, scroll = 0, from = 0; int drag = 0; bool moved = false; uint64_t grabbed = 0, shown = 0; std::vector<std::pair<uint64_t, Vec4>> grabs; std::map<uint64_t, int> lanes; size_t count = 0; float packed = 0; int side = 0; float start[4] = {}; Vec4 part, scale, at; struct Grab { uint64_t id; float from, to; Vec4 part, scale, at; }; std::vector<Grab> parts; uint64_t dropped = 0; } wruler;       // drag: 1 the slice, 2 bars, 3 a limit of the scene. height: in lines of text, 0 for the usual one. shown: the selected object that was scrolled to. side: the end of a bar that is dragged, -1 or 1; start: both ends and the range of Seen Whole before that, part: how much each axis of the object adds to its reach
    void Icons(const Camera4& cam, ImVec2 pos, ImVec2 size); void Pick(const Camera4& cam, ImVec2 pos, ImVec2 size); uint64_t ObjectAt(const Camera4& cam, ImVec2 pos, ImVec2 size, bool icons) const;
    Camera4 SceneCamera() const; float ShaderTime() const;

    // Inspector.cpp
    void InspectorPanel();

    // MaterialPanel.cpp
    struct Step { std::string scene, material, text, animation, states, terrain; };  // undo: a whole scene, or the text of one material, animation or terrain. terrain: as a mesh is named
    int MaterialUsers(const std::string& name) const; void SetMaterial(GameObject& o, const std::string& name); void SetTexture(GameObject& o, const std::string& texture);
    std::string ImportSound(const std::string& path, const std::string& folder = ""); void PreviewSound(const std::string& name); uint64_t previewVoice = 0; std::string previewedSound;
    std::string ImportImage(const std::string& path, const std::string& folder = ""); void NewMaterialDialog(); ImTextureID MaterialThumbnail(const std::string& name);
    void MaterialChanged(const std::string& name, const std::string& before); void CommitMaterial(); void SwapMaterial(Step& s);
    void OpenNewMaterial(uint64_t target) { openNewMaterial = true; newMaterialTarget = target; newMaterialName[0] = 0; }
    bool EditMaterial(const std::string& name);
    void AddPlayerController(GameObject& o, const std::string& type);

    // ModelPanel.cpp
    GameObject* AddModel(const std::string& name, GameObject* parent); void OpenImportModel(const std::string& path); void OpenModel(const std::string& name); void ModelDialog(); bool ImportModelFile(const std::string& path, bool place, bool falls);

    // RenamePanel.cpp
    void OpenRename(const std::string& path); void RenameDialog(); void ApplyRename(); void RenameOpenScripts(const Rename& r); void RenameOpenGraphs(const Rename& r);
    Rename assetRename; std::string projectFile, assetRenameProblem; char assetNewName[128] = ""; bool openAssetRename = false, assetRenameNow = false;     // projectFile: the one that was clicked. The renaming itself waits for the start of the next frame, when nothing is being drawn

    // AssetPanel.cpp
    std::vector<std::function<void()>> assetJobs; Rename assetDelete; bool openAssetDelete = false, projectFocused = false; int deleteFiles = 0; std::string draggedFile;       // draggedFile: of the Project panel, on its way
    AssetWatch assetWatch; std::vector<AssetWatch::Item> assetsToConvert; double nextAssetLook = 0; void WatchAssets(); std::string ConvertAsset(const AssetWatch::Item& item);      // files that other programs put into the project
    void RunAssetJobs(); void SettleAssets(); void ForgetAssets(); void DuplicateAsset(const std::string& path); void MoveAsset(const std::string& path, const std::string& folder); void NewAssetFolder(); void OpenDelete(const std::string& path); void DeleteDialog(); void ApplyDelete();
    void CloseDeletedScripts(const std::string& path); void CloseDeletedGraphs(const std::string& path); std::string ImportFolder(const std::string& kind) const; bool ImportFile(const std::string& path, const std::string& folder);

    // TerrainPanel.cpp
    struct { TerrainBrush brush; bool active = false; uint64_t object = 0; float level = 0; } sculpt; std::string terrainDirty, terrainBefore;
    GameObject* AddTerrain(const std::string& name, GameObject* parent); GameObject* NewTerrain(int start, int across, GameObject* parent); void OwnTerrain(GameObject& o); void CommitTerrain(); void SwapTerrain(Step& s); void SculptBar(); bool Sculpt(const Camera4& cam, ImVec2 pos, ImVec2 size, bool hovered, float dt);

    // RigPanel.cpp
    struct RigView { bool open = false, bones = false, guessed = false, turned = false, mirror = true, dirty = true; std::string name, problem, notes; Model model; std::array<Vec4, Human::Count> joints; float yaw = 0, time = 0; int movement = -1, dragged = -1; } rig;
    void OpenRig(const std::string& name); bool PrepareRig(); bool ApplyRig(); void RigDialog(float dt); void HumanoidMenu(GameObject* parent);

    // ParticlePanel.cpp
    void ParticlePanel(); void PreviewParticles(float dt); void SpawnParticles(int preset, GameObject* parent);

    // AnimationPanel.cpp
    struct Original { uint64_t id; std::string component, field, material; AnimatedField value; Mat4 rotation; std::shared_ptr<Surface> look; };   // look: with `material`, for objects that share one
    struct AnimationView { uint64_t object = 0; std::string clip; bool model = false, shown = false, playing = false, record = false, grabbed = false; float time = 0, from = 0, span = 0, length = 0; int track = -1, key = -1; };
    void AnimationPanel(float dt); void OpenAnimation(const std::string& name); void OpenAnimationAt(const std::string& what); void HideAnimation(); void ShowAnimation(GameObject& root); void PutOriginals(bool swap); void Remember(GameObject& root); std::string SceneText();
    AnimationClip* EditClip(); void CommitAnimation(); void SwapAnimation(Step& s); void SetKey(const std::string& object, const AnimatedField& f, const AnimatedField* before);
    AnimationView anim; std::vector<Original> originals; std::map<std::string, AnimatedField> seen; std::string animationDirty, animationBefore; bool animationFocused = false; char newAnimationName[64] = "";

    // StatesPanel.cpp, LayersPanel.cpp, OrderPanel.cpp
    struct StatesState { std::string name, state, from, link; uint64_t object = 0; int way = -1; bool any = false, linking = false, fit = true; float zoom = 1, menuX = 0, menuY = 0; ImVec2 pan, last; char fresh[64] = ""; } statesView; std::string statesDirty, statesBefore; bool statesFocused = false;
    void StatesPanel(); void OpenStates(const std::string& name); StateMachine* EditStates(); void CommitStates(); void SwapStates(Step& s); bool layersOpen = false; void LayersWindow(); bool orderOpen = false; void OrderWindow(); std::vector<std::string> TagNames() const; bool TagAndLayer(GameObject& o, const std::vector<GameObject*>& others); std::vector<std::string> LayerNames() const;

    // ScriptPanel.cpp
    struct OpenScript;
    void ScriptPanel(); void CodeEditor(OpenScript& s); void NewScriptDialog();
    void OpenScriptFile(const std::string& name, int line = 0); bool OpenScriptFromMessage(const std::string& message, bool dryRun);
    bool SaveScript(OpenScript& s); bool SaveAllScripts(); bool AnyScriptModified() const;
    void ReloadScript(const std::string& name); void AttachScript(GameObject& o, const std::string& name);
    void OpenNewScript(bool attach) { openNewScript = true; attachNewScript = attach; newKind = 0; newScriptName[0] = 0; }

    // GraphPanel.cpp
    struct OpenGraph;
    void GraphPanel(float dt); void GraphCanvas(OpenGraph& g); void GraphPreview(OpenGraph& g, float width, float dt); void GraphAddMenu(OpenGraph& g);
    void OpenGraphFile(const std::string& name); bool SaveGraph(OpenGraph& g); bool SaveAllGraphs(); bool AnyGraphModified() const;
    void OpenNewShader(bool fullscreen, bool graph = false) { openNewScript = true; newKind = (fullscreen ? 2 : 1) + (graph ? 2 : 0); newScriptName[0] = 0; }
    // CppPanel.cpp
    struct CppState { Code::Builder builder; std::function<void(bool)> game; std::string seen, changing, building; std::filesystem::file_time_type time; unsigned long long next = 0; bool failed = false, waiting = false; } cpp;     // game: what comes after compiling for a finished game. waiting: a new library is there, but the game still runs
    void InitCpp(bool wait); void StartCpp(); void TickCpp(); void FinishCpp(); void SwapCpp(); bool RunGuarded(const std::function<void()>& f); void PrepareGame(const BuildSettings& b, std::function<void(bool, const std::string&)> then);
    bool EditCppScript(const std::string& type, bool declaration); void OpenCpp(const std::string& file, int line); void AttachCppScript(GameObject& o, const std::string& file); void CreateCppScript(const std::string& name, GameObject* attachTo); void CppMenu();
    void UIMenu(GameObject* parent, const std::function<void(GameObject*)>& done); void PlaceUI(ImVec2 pos, ImVec2 size, bool hovered); int uiDrag = 0; ImVec2 uiMouse; float uiStart[4] = {};      // UIPanel.cpp. uiDrag: 1 moves, 2 changes the size
    void OpenNewCpp(bool attach) { OpenNewScript(attach); newKind = 5; }
    ScriptInfo CheckCode(const std::string& name, const std::string& text);

    Renderer* renderer = nullptr;
    std::string root, home, scenePath; ProjectWindow projects;       // root: the project; home: where the editor is
    Scene scene; Physics4D physics;
    // Several players in this editor: the scene above is the host, the others are scenes of their own that join it.
    struct Guest { Scene scene; Physics4D physics; RenderTarget view; }; std::vector<std::unique_ptr<Guest>> guests; std::shared_ptr<NetLinks::Wire> wire;
    int testPlayers = 1, testFocus = 0; float testDelay = 0; bool testOpen = false, testControl = false; std::string playScene;      // testControl: automated runs do not need the mouse
    Scene& PlayerScene(int i) { return i ? guests[i - 1]->scene : scene; } void PlayerMenu(); void GameView4(int i, ImVec2 pos, ImVec2 size);
    Play play = Play::Stopped; bool stepOnce = false, playInVR = false, vrSimulated = false; std::string vrProblem; std::string editSnapshot; std::vector<uint64_t> editSelection;
    std::vector<uint64_t> selection, rows;       // rows: what the Hierarchy shows, from top to bottom
    uint64_t anchor = 0, rangeTo = 0, collapseTo = 0, scrollTo = 0; bool rangeKeep = false;      // anchor: where a range starts, the last object clicked without Shift
    std::vector<Step> undo, redo; std::string current, saved; bool dirty = false;
    struct Waiting { std::string path, current, saved; std::vector<Step> undo, redo; std::vector<uint64_t> selection; uint64_t root = 0; Vec4 camPos; Mat4 camHeading; float camPitch = 0; }; std::vector<Waiting> outer; uint64_t prefabRoot = 0;
    std::function<void()> pending; bool openUnsaved = false, exiting = false;

    RenderStats sceneStats, gameStats; bool showStats = true, showGizmos = true, showColliders = false;
    RenderTarget sceneRT, gameRT, previewRT, insetRT, particleRT;
    bool particlesPaused = false; float particleSpeed = 1, particleYaw = 0, particlePitch = -12, particleZoom = 5, particleW = 0;
    Vec4 camPos{ -7, 6, -15, 0 }; Mat4 camHeading = RotatePlane(XZ, -24 * kDeg); float camPitch = -17, camSpeed = 8; bool flying = false;
    ViewMode viewMode = ViewMode::Slice; bool showGrid = true, showGhosts = true, showShadows = true, showEffects = true;
    Tool tool = Tool::Move; bool localSpace = false, lockScale = false; float snap = 0.5f, snapAngle = 15; bool snapping = false;

    struct { uint64_t id = 0; bool tried = false, over = false; std::vector<Vec4> outline; } drop;      // the object that follows the mouse while a model or prefab is dragged over the Scene view
    int gizmoHot = -1, gizmoActive = -1; ImVec2 gizmoMouse, gizmoDir, gizmoDir2; float gizmoUnits = 0; Vec4 gizmoA, gizmoB;
    struct Grab { uint64_t id; Vec4 pos; Mat4 rot; Vec4 scale; }; std::vector<Grab> grabs;

    bool previewSpin = true; int previewMode = 2, previewFileMode = 0; Mat4 previewRot; std::string previewFile, previewLast; std::vector<uint64_t> previewSelection; std::shared_ptr<struct FilePreview> filePreview; std::string inspectFile; void LoadFilePreview(); bool FileShown(); bool PreviewFile(float dt); bool AssetInspector();      // previewFile: the clicked file, until something is selected
    char filter[128] = ""; uint64_t renaming = 0; char renameText[128] = ""; bool renameFocus = false;
    std::string selectedMaterial, materialDirty, materialBefore; int previewShape = 0; bool openNewMaterial = false; uint64_t newMaterialTarget = 0; char newMaterialName[64] = "";
    struct Thumbnail { RenderTarget target; std::string text; }; std::map<std::string, Thumbnail> thumbnails; double nextRefresh = 0;
    std::string projectDir;
    std::string breakMesh, breakProblem; uint64_t breakObject = 0, makeWhole = 0; int breakPieces = 24, breakPattern = 1; float breakWeight = 10; Vec4 breakInside{ 0.45f, 0.42f, 0.4f, 1 }; bool openBreak = false, breakAll = true; const Component* showComponent = nullptr; std::vector<GameObject*> ObjectsOf(const std::string& model); void OpenBreak(const std::string& mesh, GameObject* o); void BreakDialog();      // breakObject: becomes destructible; 0: all objects with the model do if breakAll. showComponent: the Inspector scrolls to it
    std::vector<std::string> modelFiles; std::string modelProblem; std::string modelRead, modelLearner, modelMade /* by the last import */; struct MovementFile* modelMoves = nullptr; std::vector<std::string> modelLearners; bool modelOnlyMoves = false; void MovementsDialog(); void LookAtModelFile(); int modelShape = 3 /* Model::Body */, modelTriangles = 3000, modelParts = 12; float modelThickness = 0.6f, modelTwist = 0; bool modelPlace = true, modelFalls = false;   // the import window
    std::string assetDir; bool showLog[3] = { true, true, true };
    uint64_t boneModel = 0; int boneIndex = -1, createOnBone = -1;      // the bone that was clicked in the Hierarchy
    bool inputOpen = false; void InputWindow();
    Code::Builder builder; void CodeMenu(); void EditCode(const std::string& type, bool declaration); void StartBuild(Code::Builder::Kind kind); void CheckBuild();
    bool openBuild = false; BuildSettings build; char buildName[64] = ""; char buildJoin[128] = "", buildFolder[512] = ""; std::string buildMessage;
    std::vector<std::unique_ptr<OpenScript>> scripts; std::string activeScript, closingScript; bool scriptFocused = false, showReference = true;
    std::vector<std::shared_ptr<OpenGraph>> graphs; std::string activeGraph; bool graphFocused = false; char nodeFilter[64] = "";
    bool openNewScript = false, attachNewScript = false; int newKind = 0;   // 0 script, 1 material shader, 2 fullscreen shader, 3 and 4 the same as graphs, 5 C++ script
    char newScriptName[64] = "", referenceFilter[64] = "";
    std::string focusTab; int focusDelay = 0, settle = 0; bool resetLayout = false, showDemo = false, openAbout = false;
};
