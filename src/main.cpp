// Entry point. Starts the editor, or a built game when game.json sits next to the executable.
#include <windows.h>
#include "editor/ModelImport.h"
#include "engine/Layers.h"
#include "engine/RunOrder.h"
#include "editor/Editor.h"
#include "engine/Net.h"
#include "engine/App.h"
#include "engine/Results.h"
#include "engine/Saves.h"
#include "game/Behaviours.h"
#include "editor/FrameTimes.h"
#include "editor/Platform.h"
#include "editor/Reference.h"
#include "engine/Sound.h"
#include "engine/Actions.h"
#include "engine/Input.h"
#include "engine/Log.h"
#include "engine/Assets.h"
#include "engine/CppScripts.h"
#include "engine/VR.h"
#include "vr/Session.h"
#include "vr/Simulated.h"
#include "backends/imgui_impl_dx11.h"
#include "backends/imgui_impl_win32.h"
#include <chrono>
#include <filesystem>
#include <objbase.h>
#include <shellapi.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);
int RunSelfTest(const std::string& group);

namespace fs = std::filesystem;
static ComPtr<ID3D11Device> g_dev; static ComPtr<ID3D11DeviceContext> g_ctx; static ComPtr<IDXGISwapChain> g_swap; static ComPtr<ID3D11RenderTargetView> g_rtv;
static UINT g_w = 0, g_h = 0; static bool g_close = false; static std::vector<std::string> g_dropped;

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (ImGui_ImplWin32_WndProcHandler(h, m, w, l)) return 1;
    switch (m) {
    case WM_SIZE: if (w != SIZE_MINIMIZED) { g_w = LOWORD(l); g_h = HIWORD(l); } return 0;
    case WM_SYSCOMMAND: if ((w & 0xfff0) == SC_KEYMENU) return 0; break;   // Alt is an editor modifier
    case WM_DROPFILES:
        for (UINT i = 0, n = DragQueryFileW((HDROP)w, ~0u, nullptr, 0); i < n; i++) { std::wstring f(DragQueryFileW((HDROP)w, i, nullptr, 0), 0); DragQueryFileW((HDROP)w, i, f.data(), (UINT)f.size() + 1); g_dropped.push_back(fs::path(f).u8string()); }
        DragFinish((HDROP)w); return 0;
    case WM_MOUSEWHEEL: Input::AddWheel(GET_WHEEL_DELTA_WPARAM(w) / (float)WHEEL_DELTA); return 0;
    case WM_CLOSE: g_close = true; return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static void MakeBackBuffer() { ComPtr<ID3D11Texture2D> b; g_swap->GetBuffer(0, IID_PPV_ARGS(&b)); if (b) g_dev->CreateRenderTargetView(b.Get(), nullptr, &g_rtv); }

static int Fatal(const char* text) { LOG_ERROR("%s", text); MessageBoxA(nullptr, text, "4DSpace", MB_ICONERROR); return 1; }

static void Style(float dpi) {
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 4; s.FrameRounding = 4; s.PopupRounding = 5; s.GrabRounding = 4; s.TabRounding = 4; s.FramePadding = { 7, 4 }; s.ItemSpacing = { 7, 5 }; s.WindowBorderSize = 1;
    auto c = [&](ImGuiCol i, float r, float g, float b, float a = 1) { s.Colors[i] = ImVec4(r, g, b, a); };
    c(ImGuiCol_WindowBg, .115f, .12f, .14f); c(ImGuiCol_PopupBg, .13f, .137f, .16f); c(ImGuiCol_MenuBarBg, .09f, .095f, .11f); c(ImGuiCol_Border, .05f, .05f, .065f);
    c(ImGuiCol_FrameBg, .07f, .075f, .09f); c(ImGuiCol_FrameBgHovered, .16f, .175f, .21f); c(ImGuiCol_FrameBgActive, .2f, .22f, .27f);
    c(ImGuiCol_TitleBg, .08f, .085f, .1f); c(ImGuiCol_TitleBgActive, .08f, .085f, .1f);
    c(ImGuiCol_Button, .19f, .205f, .245f); c(ImGuiCol_ButtonHovered, .27f, .3f, .37f); c(ImGuiCol_ButtonActive, .42f, .3f, .72f);
    c(ImGuiCol_Header, .33f, .26f, .52f, .75f); c(ImGuiCol_HeaderHovered, .27f, .29f, .37f); c(ImGuiCol_HeaderActive, .42f, .3f, .72f);
    c(ImGuiCol_Tab, .1f, .105f, .125f); c(ImGuiCol_TabHovered, .33f, .27f, .5f); c(ImGuiCol_TabSelected, .2f, .2f, .27f); c(ImGuiCol_TabDimmed, .1f, .105f, .125f); c(ImGuiCol_TabDimmedSelected, .16f, .165f, .21f);
    c(ImGuiCol_TabSelectedOverline, .62f, .45f, 1); c(ImGuiCol_CheckMark, .72f, .56f, 1); c(ImGuiCol_DockingPreview, .5f, .36f, .9f, .6f);
    s.ScaleAllSizes(dpi);
    ImFontAtlas* f = ImGui::GetIO().Fonts; std::error_code ec; float size = std::round(17 * dpi);
    const char* text = "C:\\Windows\\Fonts\\segoeui.ttf";
    if (!fs::exists(text, ec) || !f->AddFontFromFileTTF(text, size)) f->AddFontDefault();
    for (const char* icons : { "C:\\Windows\\Fonts\\SegoeIcons.ttf", "C:\\Windows\\Fonts\\segmdl2.ttf" }) if (fs::exists(icons, ec)) {
        ImFontConfig fc; fc.MergeMode = true; fc.GlyphOffset = { 0, 3 * dpi };
        f->AddFontFromFileTTF(icons, size, &fc); break;
    }
    const char* mono = "C:\\Windows\\Fonts\\consola.ttf";   // second font: the script editor
    if (fs::exists(mono, ec)) f->AddFontFromFileTTF(mono, std::round(16 * dpi));
}

// A built game: the scene fills the window, Esc opens a small menu.
struct Game {
    Scene scene; Physics4D physics; RenderTarget rt; bool vrMenu = false; bool menu = false, quit = false, controls = false;
    std::string folder, start;                  // scene files and the name of the first scene
    bool Load(const std::string& name) {        // keeps score and globals
        std::string err, path = folder + "/" + name + ".scene4d", text; Json j;
        if (!ReadTextFile(path, text) || !Json::Parse(text, j, err)) { LOG_ERROR("Could not load %s %s", path.c_str(), err.c_str()); return false; }
        scene.SwitchTo(j); scene.file = name; physics.Reset(); return true;
    }
    bool Online() const { return scene.net && scene.net->state != NetSession::Ended; }
    void Restart() { if (Online() && !scene.net->IsHost()) { menu = false; return; } Audio::StopAll(); Materials::Restore(); scene.Clear(); Load(start); menu = false; }
    void Frame(Renderer& r, float dt, bool automated) {
        ImGuiViewport* vp = ImGui::GetMainViewport();
        const bool vr = VR::IsActive(); auto& headset = VR::Get();
        if (vr) {                               // the menu button of the left controller pauses
            if (headset.menu && !vrMenu) menu = !menu; vrMenu = headset.menu;
            if (menu && headset.hands[1].primary) menu = false; if (menu && headset.hands[0].primary) Restart();
        } else if (!automated) {
            if (!menu && !Input::MouseCaptured()) { if (GetForegroundWindow() == (HWND)vp->PlatformHandleRaw) Input::CaptureMouse(true); }
            if (!controls && (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || Input::Pressed(Key::PadStart))) { menu = !menu; Input::CaptureMouse(!menu); }
        }
        scene.gameInput = !menu && (vr ? headset.focused : automated || Input::MouseCaptured());
        const bool runs = !menu || Online();       // a game with others does not wait
        Audio::SetPaused(!runs); if (!menu) ImGui::SetMouseCursor(ImGuiMouseCursor_None); if (runs) { dt = std::min(dt, 0.1f); scene.Update(dt); physics.Update(scene, dt); }
        if (!scene.nextScene.empty()) { std::string n = std::move(scene.nextScene); scene.nextScene.clear(); Load(n); }
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        if (vr) { RenderVR(r, scene, menu ? VR::PauseText() : ""); MirrorVR(dl, vp->Pos, vp->Size); }
        else if (RenderGame(r, rt, scene, (int)vp->Size.x, (int)vp->Size.y)) dl->AddImage((ImTextureID)(intptr_t)rt.srv.Get(), vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y));
        if (!vr) DrawHud(r, dl, vp->Pos, vp->Size, scene, !menu);
        if (!menu) { controls = false; return; } if (ControlsPage(controls)) return;
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::Begin("Paused", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
        ImVec2 b(ImGui::GetFontSize() * 12, ImGui::GetFontSize() * 2.2f);
        if (ImGui::Button("Resume", b)) menu = false;
        ImGui::BeginDisabled(Online() && !scene.net->IsHost()); if (ImGui::Button("Restart", b)) Restart(); ImGui::EndDisabled();
        if (ImGui::Button("Controls", b)) controls = true;
        if (NetMenu(scene, b)) menu = false;
        if (ImGui::Button("Quit", b)) quit = true;
        ImGui::End();
    }
};

// Scripted UI input for automated runs: "frame:m x y" moves the mouse, "frame:d" / "frame:u" press and
// release the left button, "frame:c z" sends Ctrl+Z, "frame:k d" sends Delete ("k n" Enter, "k t" Tab, "k e" End,
// "k v" Down, "k w" Up, "k f" F2), "frame:o s" / "o c" / "o b" hold Shift / Ctrl / both until "frame:o -", "frame:t text" types,
// "frame:r" / "frame:R" press and release the right button, "frame:f path" drops a file or folder onto the window. Steps are separated by ';'.
static void PlayScript(const std::string& script, int frame) {
    ImGuiIO& io = ImGui::GetIO();
    static ImGuiKey held = ImGuiKey_None;
    if (held != ImGuiKey_None) { io.AddKeyEvent(held, false); io.AddKeyEvent(ImGuiMod_Ctrl, false); held = ImGuiKey_None; }
    for (size_t i = 0; i < script.size();) {
        size_t e = std::min(script.find(';', i), script.size()); int f = -1; char op = 0, key = 0; float x = 0, y = 0;
        std::string s = script.substr(i, e - i); i = e + 1;
        if (sscanf_s(s.c_str(), "%d:%c", &f, &op, 1) != 2 || f != frame) continue;
        const char* arg = s.c_str() + s.find(':') + 2;
        if (op == 'm' && sscanf_s(arg, "%f %f", &x, &y) == 2) io.AddMousePosEvent(x, y);
        else if (op == 'd' || op == 'u') io.AddMouseButtonEvent(0, op == 'd');
        else if (op == 'r' || op == 'R') io.AddMouseButtonEvent(1, op == 'r');
        else if (op == 'w' && sscanf_s(arg, "%f", &x) == 1) io.AddMouseWheelEvent(0, x);
        else if (op == 'f') g_dropped.push_back(arg + (*arg == ' '));
        else if (op == 'o' && sscanf_s(arg, " %c", &key, 1) == 1) { io.AddKeyEvent(ImGuiMod_Shift, key == 's' || key == 'b'); io.AddKeyEvent(ImGuiMod_Ctrl, key == 'c' || key == 'b'); io.AddKeyEvent(ImGuiMod_Alt, key == 'a'); }
        else if (op == 't') io.AddInputCharactersUTF8(arg + (*arg == ' '));
        else if (sscanf_s(arg, " %c", &key, 1) == 1) {
            held = op == 'k' ? key == 'n' ? ImGuiKey_Enter : key == 't' ? ImGuiKey_Tab : key == 'e' ? ImGuiKey_End : key == 'v' ? ImGuiKey_DownArrow : key == 'w' ? ImGuiKey_UpArrow : key == 'f' ? ImGuiKey_F2 : key == 'l' ? ImGuiKey_LeftArrow : key == 'r' ? ImGuiKey_RightArrow : key == 'p' ? ImGuiKey_PageUp : key == 'q' ? ImGuiKey_PageDown : ImGuiKey_Delete : (ImGuiKey)(ImGuiKey_A + (key - 'a'));
            if (op == 'c') io.AddKeyEvent(ImGuiMod_Ctrl, true);
            io.AddKeyEvent(held, true);
        }
    }
}

static int Run(const std::vector<std::string>& args) {
    EditorStartup st; std::string shot, keys, script, record, project, home; bool samples = false, welcome = false, hosts = false, hostsHere = false; std::string playerName; std::vector<float> recorded; int frames = 0; bool sim = false; float mx = 0, my = 0; UINT winW = 1600, winH = 940;
    for (size_t i = 1; i < args.size(); i++) {
        auto next = [&] { return i + 1 < args.size() ? args[++i] : std::string(); };
        auto num = [&] { return (float)atof(next().c_str()); };
        const std::string& a = args[i];
        if (a == "--selftest") return RunSelfTest(next());
        else if (a == "--write-reference") { const std::string to = next(); for (auto& m : Reference::Missing()) printf("not explained: %s\n", m.c_str()); return WriteTextFile(to, Reference::Text()) ? 0 : 1; }     // for the developers of the editor
        else if (a == "--write-sample") {        // for the developers of the editor: puts the built-in sample scene and its files into a project's assets
            const std::string to = Projects::Clean(next()); Assets::SetRoot(to); WriteSampleScripts(to + "/scripts"); Scene s; BuildSampleScene(s); WriteMultiplayerScripts(to + "/scripts"); Scene m; BuildMultiplayerScene(m); std::string figure, why; if (!MakeMannequin(figure, why)) { printf("%s\n", why.c_str()); return 1; } WriteHumanoidScripts(to + "/scripts"); Scene h; BuildHumanoidScene(h, figure); if (!WriteTextFile(to + "/scenes/Humanoids.scene4d", h.Save().Dump())) return 1; return WriteTextFile(to + "/scenes/Sample.scene4d", s.Save().Dump()) && WriteTextFile(to + "/scenes/Multiplayer.scene4d", m.Save().Dump()) ? 0 : 1;
        }
        else if (a == "--players") st.players = (int)num(); else if (a == "--control") st.control = (int)num(); else if (a == "--delay") st.delay = num(); else if (a == "--host") hosts = true; else if (a == "--host-here") hosts = hostsHere = true; else if (a == "--join") st.join = next(); else if (a == "--name") playerName = next();
        else if (a == "--shot") shot = next(); else if (a == "--frames") frames = (int)num(); else if (a == "--play") st.play = true;
        else if (a == "--select") st.select = next(); else if (a == "--tab") st.focusTab = next(); else if (a == "--mode") st.mode = next(); else if (a == "--tool") st.tool = next();
        else if (a == "--hold") { keys = next(); sim = true; } else if (a == "--mouse") { mx = num(); my = num(); sim = true; }
        else if (a == "--cam") { st.hasCam = true; st.camPos.x = num(); st.camPos.y = num(); st.camPos.z = num(); st.camPos.w = num(); }
        else if (a == "--yaw") st.yaw = num(); else if (a == "--pitch") st.pitch = num(); else if (a == "--turnw") st.turnW = num();
        else if (a == "--input") script = next();
        else if (a == "--vr") st.vr = true; else if (a == "--vrsim") { st.vrSimulated = true; VRSession::SimulateScript(next()); }
        else if (a == "--script") st.script = next();
        else if (a == "--material") st.material = next(); else if (a == "--file") st.file = next(); else if (a == "--sound") record = next();
        else if (a == "--project") project = next(); else if (a == "--samples") samples = true; else if (a == "--projects") welcome = true;
        else if (a == "--import") st.import = next(); else if (a == "--animation") st.animation = next(); else if (a == "--rig") st.rig = next(); else if (a == "--prefab") st.prefab = next(); else if (a == "--code") st.code = next(); else if (a == "--recovery") st.recovery = true; else if (a == "--rebuild") st.rebuild = true; else if (a == "--drop") g_dropped.push_back(next());
        else if (a == "--build") st.buildTo = next(); else if (a == "--platform") st.platform = next(); else if (a == "--graphics") st.graphics = next();
        else if (a.rfind("--", 0) != 0) st.scene = a;
        else { LOG_ERROR("Unknown option %s", a.c_str()); return 2; }
    }
    bool automated = !shot.empty() || frames > 0;
    if (automated && frames <= 0) frames = 30; st.automated = automated;

    fs::path exeDir = fs::u8path(Platform::ExePath()).parent_path(); std::error_code ec;
    bool isGame = fs::exists(exeDir / "game.json", ec), fullscreen = false;
    std::string title = "4DSpace", startScene;
    if (isGame) {
        std::string t, e; Json j;
        if (ReadTextFile((exeDir / "game.json").u8string(), t) && Json::Parse(t, j, e)) {
            if (auto* f = j.Find("title")) title = f->StringOr("Game");
            if (auto* f = j.Find("start")) startScene = f->StringOr("");
            if (auto* f = j.Find("fullscreen")) fullscreen = f->BoolOr(false);
            if (auto* f = j.Find("vr"); f && !st.vrSimulated) st.vr |= f->BoolOr(false);
            if (auto* f = j.Find("join"); f && st.join.empty() && !hosts) st.join = f->StringOr("");
            if (auto* f = j.Find("width")) winW = (UINT)std::clamp(f->FloatOr(1280), 320.0f, 7680.0f);
            if (auto* f = j.Find("height")) winH = (UINT)std::clamp(f->FloatOr(720), 240.0f, 4320.0f);
        }
    } else {
        auto above = [&](fs::path p, auto has) { for (;; p = p.parent_path()) { if (has(p)) return p.generic_u8string(); if (p == p.parent_path()) return std::string(); } };
        // Started from the source code, the editor uses the folders there and not the copies that the build puts next to the program.
        home = above(exeDir, [&](const fs::path& p) { return fs::exists(p / "4DSpace.vcxproj", ec) && fs::is_directory(p / "platforms", ec); });
        if (home.empty()) home = above(exeDir, [&](const fs::path& p) { return fs::is_directory(p / "platforms", ec) || fs::is_directory(p / "samples", ec); }); if (home.empty()) home = exeDir.generic_u8string();
        const std::string near4 = above(exeDir, [&](const fs::path& p) { return fs::is_directory(p / "assets", ec); });
        // Which project: the one asked for, that of the scene, the last one, or one around the program. Without any, the window with the projects comes first.
        if (!project.empty()) { project = Projects::Clean(project); if (std::string e; !Projects::Exists(project) && !Projects::Create(project, samples, home, e)) return automated ? (LOG_ERROR("%s", e.c_str()), 1) : Fatal(e.c_str()); }
        else if (!welcome) {
            if (!st.scene.empty()) { auto s = fs::absolute(fs::u8path(st.scene), ec).lexically_normal(); project = above(s.parent_path(), [&](const fs::path& p) { return p.filename() == "assets"; }); if (!project.empty()) project = fs::u8path(project).parent_path().generic_u8string(); }
            else if (!automated) if (auto r = Projects::Recent(home); !r.empty() && Projects::Exists(r[0])) project = r[0];
            if (project.empty()) project = near4;
            if (project.empty() && automated) { LOG_ERROR("There is no project here. Name one with --project folder; it is made if it does not exist."); return 1; }
        }
    }

    ImGui_ImplWin32_EnableDpiAwareness();
    float dpi = automated ? 1.0f : ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY));
    WNDCLASSEXW wc{ sizeof wc }; wc.style = CS_CLASSDC; wc.lpfnWndProc = WndProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"4DSpace"; wc.hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW);
    wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1)); wc.hIconSm = (HICON)LoadImageW(wc.hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    RegisterClassExW(&wc);
    bool popup = fullscreen && !automated; RECT r{ 0, 0, (LONG)(winW * dpi), (LONG)(winH * dpi) };
    DWORD style = popup ? WS_POPUP : WS_OVERLAPPEDWINDOW;
    if (popup) r = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) }; else AdjustWindowRect(&r, style, FALSE);
    std::wstring wtitle = fs::u8path(title).wstring();
    HWND hwnd = CreateWindowW(wc.lpszClassName, wtitle.c_str(), style, popup ? 0 : CW_USEDEFAULT, popup ? 0 : CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, nullptr, nullptr, wc.hInstance, nullptr);
    Platform::SetWindow(hwnd);
    if (!g_w) { RECT c; GetClientRect(hwnd, &c); g_w = c.right; g_h = c.bottom; }

    DXGI_SWAP_CHAIN_DESC sd{}; sd.BufferCount = 2; sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd; sd.SampleDesc.Count = 1; sd.Windowed = TRUE; sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    D3D_FEATURE_LEVEL want = D3D_FEATURE_LEVEL_11_0; UINT flags = 0;
#ifdef _DEBUG
    flags = D3D11_CREATE_DEVICE_DEBUG;
#endif
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, &want, 1, D3D11_SDK_VERSION, &sd, &g_swap, &g_dev, nullptr, &g_ctx);
    if (FAILED(hr)) hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &want, 1, D3D11_SDK_VERSION, &sd, &g_swap, &g_dev, nullptr, &g_ctx);
    if (FAILED(hr)) return Fatal("Could not start Direct3D 11. A graphics card with feature level 11.0 is required.");
    MakeBackBuffer(); UINT bw = g_w, bh = g_h;

    Renderer renderer;
    if (!renderer.Init(g_dev.Get(), g_ctx.Get())) return Fatal("Could not create the renderer. See the console output for details.");

    ImGui::CreateContext(); ImGuiIO& io = ImGui::GetIO();
    static std::string ini = home + "/editor_layout.ini";
    io.IniFilename = isGame || automated ? nullptr : ini.c_str();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable; io.ConfigWindowsMoveFromTitleBarOnly = true;
    Style(dpi); ImGui_ImplWin32_Init(hwnd); ImGui_ImplDX11_Init(g_dev.Get(), g_ctx.Get());

    if (!automated) Audio::Open(); else if (!record.empty()) Audio::Record(&recorded);
    if (sim || automated) { Input::Simulate(keys); Input::SimulateMouse(mx, my); }
    Editor editor; Game game; ProjectWindow choose; choose.home = home; bool ready = isGame;
    auto begin = [&](const std::string& folder) { ready = true; if (!automated) Projects::Remember(home, folder); editor.Init(&renderer, folder, home, st); };
    if (isGame) { game.folder = (exeDir / "scenes").u8string(); game.start = startScene; Assets::SetRoot(exeDir.u8string()); Actions::LoadProject(); Layers::LoadProject(); RunOrder::LoadProject(); if (!automated) Actions::SetUserFile(Actions::UserFile(title)); Results::SetFolder(exeDir.generic_u8string() + "/Results", Results::DocumentsFolder(title)); Saves::SetFolder(automated ? exeDir.generic_u8string() + "/Saves" : Saves::GameFolder(title));
        if (std::string e; (st.vr || st.vrSimulated) && !VRSession::Start(g_dev.Get(), g_ctx.Get(), st.vrSimulated, e)) LOG_ERROR("VR could not start, the game runs in its window: %s", e.c_str());
        if (std::string e, dll = (exeDir / "Scripts.dll").u8string(); fs::exists(exeDir / "Scripts.dll", ec) && !CppScripts::Load(dll, e)) return Fatal(("The scripts of this game could not be loaded: " + e).c_str());
        if (!game.Load(startScene)) return Fatal("The first scene is missing or damaged.");
        std::string e; if (hosts ? !Net::Host(game.scene, hostsHere ? -NetSession::kPort : NetSession::kPort, playerName, e) : !st.join.empty() && !Net::Join(game.scene, st.join, playerName, e)) LOG_ERROR("%s", e.c_str()); }
    else { if (!project.empty()) begin(project); DragAcceptFiles(hwnd, TRUE); }
    const bool online = isGame && (hosts || !st.join.empty());
    if (!automated) { ShowWindow(hwnd, popup || isGame ? SW_SHOWNORMAL : SW_SHOWMAXIMIZED); UpdateWindow(hwnd); }

    auto last = std::chrono::steady_clock::now(); std::string shown; int frame = 0, result = 0; bool running = true;
    while (running) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); if (msg.message == WM_QUIT) running = false; }
        if (!running) break;
        if (g_close) { g_close = false; if (isGame || !ready) break; editor.RequestExit(); }
        if (g_w && g_h && (g_w != bw || g_h != bh)) {
            g_ctx->OMSetRenderTargets(0, nullptr, nullptr); g_rtv.Reset();
            g_swap->ResizeBuffers(0, g_w, g_h, DXGI_FORMAT_UNKNOWN, 0); bw = g_w; bh = g_h; MakeBackBuffer();
        }
        auto now = std::chrono::steady_clock::now(); float dt = std::chrono::duration<float>(now - last).count(); last = now;
        if (!isGame) FrameTimes::Begin(g_dev.Get(), g_ctx.Get());
        if (automated && !online) dt = 1 / 60.0f; else if (automated) Sleep(15);       // others do not run faster than real time
        VRSession::SimulateFrame(frame); VRSession::BeginFrame(); VR::ApplyControls();
        Input::NewFrame(hwnd);
        ImGui_ImplDX11_NewFrame(); ImGui_ImplWin32_NewFrame();
        if (!script.empty()) PlayScript(script, frame);
        ImGui::NewFrame();
        if (isGame) { App::Tick(hwnd); game.Frame(renderer, dt, automated); running = !game.quit && !App::IsQuitting(); }
        else if (!ready) { g_dropped.clear(); choose.Screen(); if (!choose.chosen.empty()) begin(choose.chosen); }
        else {
            if (!g_dropped.empty()) { editor.ImportFiles(g_dropped); g_dropped.clear(); }
            editor.Frame(dt); running = !editor.wantsExit;
            std::string t = editor.WindowTitle(); if (t != shown) { SetWindowTextW(hwnd, fs::u8path(t).c_str()); shown = t; }
        }
        Audio::Tick(dt); ImGui::Render();
        const float clear[4] = { 0.05f, 0.05f, 0.06f, 1 };
        g_ctx->OMSetRenderTargets(1, g_rtv.GetAddressOf(), nullptr); g_ctx->ClearRenderTargetView(g_rtv.Get(), clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        FinishVR(renderer); if (!isGame) FrameTimes::End();
        if (automated && ++frame >= frames) {
            if (!shot.empty()) { ComPtr<ID3D11Texture2D> b; g_swap->GetBuffer(0, IID_PPV_ARGS(&b)); if (!Platform::SavePng(g_dev.Get(), g_ctx.Get(), b.Get(), shot)) { LOG_ERROR("Could not write %s", shot.c_str()); result = 1; } }
            if (isGame) printf("state: scene %s, score %d%s\n", game.scene.name.c_str(), game.scene.score, game.Online() ? (", player " + std::to_string(game.scene.net->me) + " of " + std::to_string(game.scene.net->players.size())).c_str() : ""); else printf("state: %s\n", ready ? editor.Describe().c_str() : "choosing a project");
            if (st.vrSimulated) { auto& v = SimulatedResult(); printf("vr: %d frames, %d with images, %d with text, %d with the real room, %s\n", v.frames, v.layers, v.quads, v.rooms, v.problem.empty() ? "no problem" : v.problem.c_str()); if (!v.problem.empty() || !v.layers) result = 1; }
            running = false;
        }
        hr = g_swap->Present(automated || VR::IsActive() ? 0 : 1, 0);
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) return Fatal("The graphics device was lost. Please restart.");
        if (hr == DXGI_STATUS_OCCLUDED && !automated) Sleep(30);
    }
    Audio::Close(); Audio::Record(nullptr); if (!record.empty() && !WriteTextFile(record, Sounds::WriteRecording(recorded))) { LOG_ERROR("Could not write %s", record.c_str()); result = 1; }
    VRSession::Stop(); FrameTimes::Release();
    ImGui_ImplDX11_Shutdown(); ImGui_ImplWin32_Shutdown(); ImGui::DestroyContext();
    DestroyWindow(hwnd);
    if (editor.swapProgram && editor.wantsExit) if (std::string e; !Code::SwapIn(Code::NewProgram(editor.Home()), e)) { if (automated) printf("swap: %s\n", e.c_str()); else MessageBoxA(nullptr, ("The rebuilt editor could not be put in place: " + e + ". The old one starts again.").c_str(), "4DSpace", MB_ICONWARNING); }
    if (!editor.nextProject.empty() && editor.wantsExit) { if (automated) printf("next project: %s\n", editor.nextProject.c_str()); else if (!Platform::StartEditor(editor.nextProject, editor.nextScene)) return Fatal("The other project could not be opened. Start the editor again."); }
    return result;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    // When started from a terminal, print there (unless output is already redirected).
    if (!GetStdHandle(STD_OUTPUT_HANDLE) && AttachConsole(ATTACH_PARENT_PROCESS)) { FILE* f; freopen_s(&f, "CONOUT$", "w", stdout); }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    int n = 0; LPWSTR* w = CommandLineToArgvW(GetCommandLineW(), &n); std::vector<std::string> args;
    for (int i = 0; i < n; i++) args.push_back(fs::path(w[i]).u8string());
    LocalFree(w);
    int r = Run(args);
    CoUninitialize();
    return r;
}
