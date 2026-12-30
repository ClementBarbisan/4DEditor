// A built game on Windows that draws with Vulkan. Direct3D games use the same program as the editor, see main.cpp.
#define VK_NO_PROTOTYPES
#include <windows.h>
#include "Player.h"
#include "../engine/Image.h"
#include "../engine/Actions.h"
#include "../engine/CppScripts.h"
#include "../engine/Input.h"
#include "../engine/Log.h"
#include "../engine/App.h"
#include "../engine/Results.h"
#include "../engine/Saves.h"
#include "../engine/Sound.h"
#include "../engine/VR.h"
#include "../vr/Session.h"
#include "../vr/Simulated.h"
#include "backends/imgui_impl_vulkan.h"
#include "backends/imgui_impl_win32.h"
#include <vulkan/vulkan_win32.h>
#include <chrono>
#include <filesystem>
#include <objbase.h>
#include <shellapi.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);
namespace fs = std::filesystem;
static int g_w = 0, g_h = 0; static bool g_close = false;
static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(h, m, w, l)) return 1;
    switch (m) { case WM_SIZE: g_w = LOWORD(l); g_h = HIWORD(l); return 0; case WM_SYSCOMMAND: if ((w & 0xfff0) == SC_KEYMENU) return 0; break; case WM_MOUSEWHEEL: Input::AddWheel(GET_WHEEL_DELTA_WPARAM(w) / (float)WHEEL_DELTA); return 0; case WM_CLOSE: g_close = true; return 0; }
    return DefWindowProcW(h, m, w, l);
}
static int Fatal(const std::string& text, bool quiet) { LOG_ERROR("%s", text.c_str()); if (!quiet) MessageBoxW(nullptr, fs::u8path(text).c_str(), L"4DSpace", MB_ICONERROR); return 1; }

struct Screen {      // the images that the window shows
    VkSurfaceKHR surface = VK_NULL_HANDLE; VkSwapchainKHR chain = VK_NULL_HANDLE; std::vector<VkImage> images; std::vector<VkSemaphore> done; VkSemaphore free[4] = {}; int next = 0, w = 0, h = 0;
    PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR capabilities; PFN_vkGetPhysicalDeviceSurfaceFormatsKHR formats; PFN_vkGetPhysicalDeviceSurfacePresentModesKHR modes; PFN_vkCreateSwapchainKHR create; PFN_vkDestroySwapchainKHR destroy; PFN_vkGetSwapchainImagesKHR list; PFN_vkAcquireNextImageKHR acquire; PFN_vkQueuePresentKHR present;
    bool Init(HWND hwnd, std::string& error) {
        auto& v = Vk::Get(); auto get = [&](auto& f, const char* n) { f = (std::decay_t<decltype(f)>)v.proc(v.instance, n); return f != nullptr; }; PFN_vkCreateWin32SurfaceKHR make; PFN_vkGetPhysicalDeviceSurfaceSupportKHR supports; VkBool32 can = VK_FALSE;
        if (!get(make, "vkCreateWin32SurfaceKHR") || !get(supports, "vkGetPhysicalDeviceSurfaceSupportKHR") || !get(capabilities, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR") || !get(formats, "vkGetPhysicalDeviceSurfaceFormatsKHR") || !get(modes, "vkGetPhysicalDeviceSurfacePresentModesKHR") || !get(create, "vkCreateSwapchainKHR") || !get(destroy, "vkDestroySwapchainKHR") || !get(list, "vkGetSwapchainImagesKHR") || !get(acquire, "vkAcquireNextImageKHR") || !get(present, "vkQueuePresentKHR")) { error = "Vulkan cannot draw into windows here."; return false; }
        VkWin32SurfaceCreateInfoKHR i{ VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR }; i.hinstance = GetModuleHandleW(nullptr); i.hwnd = hwnd; if (make(v.instance, &i, nullptr, &surface) || supports(v.gpu, v.family, surface, &can) || !can) { error = "The graphics card cannot draw into this window with Vulkan."; return false; }
        VkSemaphoreCreateInfo s{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO }; for (auto& x : free) if (!Vk::Ok(vkCreateSemaphore(v.device, &s, nullptr, &x), "making a semaphore")) return false; return true;
    }
    bool Fit(bool wait) {      // after the window changed its size
        auto& v = Vk::Get(); vkDeviceWaitIdle(v.device); VkSurfaceCapabilitiesKHR c; if (capabilities(v.gpu, surface, &c) || !c.currentExtent.width || !c.currentExtent.height) return false;
        uint32_t n = 0; formats(v.gpu, surface, &n, nullptr); std::vector<VkSurfaceFormatKHR> f(n); formats(v.gpu, surface, &n, f.data()); VkSurfaceFormatKHR use{}; for (auto& x : f) if ((x.format == VK_FORMAT_B8G8R8A8_UNORM || x.format == VK_FORMAT_R8G8B8A8_UNORM) && !use.format) use = x; if (!use.format || !(c.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) return Vk::Ok(VK_ERROR_FORMAT_NOT_SUPPORTED, "showing images in the window");
        n = 0; modes(v.gpu, surface, &n, nullptr); std::vector<VkPresentModeKHR> m(n); modes(v.gpu, surface, &n, m.data()); VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR; if (!wait) for (auto x : m) if (x == VK_PRESENT_MODE_IMMEDIATE_KHR || (x == VK_PRESENT_MODE_MAILBOX_KHR && mode != VK_PRESENT_MODE_IMMEDIATE_KHR)) mode = x;
        VkSwapchainCreateInfoKHR i{ VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR }; i.surface = surface; i.minImageCount = std::max(c.minImageCount, c.maxImageCount ? std::min(3u, c.maxImageCount) : 3u); i.imageFormat = use.format; i.imageColorSpace = use.colorSpace; i.imageExtent = c.currentExtent; i.imageArrayLayers = 1; i.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT; i.preTransform = c.currentTransform; i.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR; i.presentMode = mode; i.clipped = VK_TRUE; i.oldSwapchain = chain;
        VkSwapchainKHR old = chain; bool ok = Vk::Ok(create(v.device, &i, nullptr, &chain), "preparing the window"); if (old) destroy(v.device, old, nullptr); if (!ok) { chain = VK_NULL_HANDLE; return false; } w = (int)c.currentExtent.width; h = (int)c.currentExtent.height; n = 0; list(v.device, chain, &n, nullptr); images.resize(n); list(v.device, chain, &n, images.data());
        VkSemaphoreCreateInfo s{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO }; while (done.size() < n) { VkSemaphore x = VK_NULL_HANDLE; if (!Vk::Ok(vkCreateSemaphore(v.device, &s, nullptr, &x), "making a semaphore")) return false; done.push_back(x); } return true;
    }
    bool Show(RenderTarget& t) {       // false: call Fit
        uint32_t index = 0; VkSemaphore ready = free[next]; VkResult r = acquire(Vk::Get().device, chain, ~0ull, ready, VK_NULL_HANDLE, &index); if (r < 0) { Vk::Submit(); return r != VK_ERROR_OUT_OF_DATE_KHR ? Vk::Ok(r, "getting an image of the window") : false; } next = (next + 1) % 4;
        VkCommandBuffer c = Vk::Commands(); Vk::Change(c, t.resolved.image, Vk::kSampled, Vk::kFrom); Vk::Change(c, images[index], { VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_TRANSFER_BIT, 0 }, Vk::kTo);
        VkImageBlit b{}; b.srcSubresource = b.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }; b.srcOffsets[1] = { t.width, t.height, 1 }; b.dstOffsets[1] = { w, h, 1 }; vkCmdBlitImage(c, t.resolved.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, images[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_NEAREST);
        Vk::Change(c, images[index], Vk::kTo, { VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0 }); Vk::Change(c, t.resolved.image, Vk::kFrom, Vk::kSampled); Vk::Submit(ready, done[index]);
        VkPresentInfoKHR p{ VK_STRUCTURE_TYPE_PRESENT_INFO_KHR }; p.waitSemaphoreCount = 1; p.pWaitSemaphores = &done[index]; p.swapchainCount = 1; p.pSwapchains = &chain; p.pImageIndices = &index; r = present(Vk::Get().queue, &p); if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) return false; return Vk::Ok(r, "showing an image");
    }
};
static void Mirror(RenderTarget& t) {       // what the headset shows, cut to the window's shape
    const float black[4] = { 0, 0, 0, 1 }; Renderer::BeginFlat(t, black); Renderer::EndFlat(); const int eyes = VRSession::IsSimulated() ? 2 : 1; VkCommandBuffer c = Vk::Commands(); Vk::Change(c, t.resolved.image, Vk::kSampled, Vk::kTo);
    for (int e = 0; e < eyes; e++) {
        if (VR::Get().passthrough) {            // see-through: drawn over the test room by the interface
            auto* s = VRSession::Mirror(e); if (!s) continue; static VkDescriptorSet ids[2] = {}; static VkImageView made[2] = {}; if (made[e] != s->srv) { if (ids[e]) ImGui_ImplVulkan_RemoveTexture(ids[e]); made[e] = s->srv; ids[e] = ImGui_ImplVulkan_AddTexture(made[e], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL); }
            auto* vp = ImGui::GetMainViewport(); auto* dl = ImGui::GetBackgroundDrawList(); const ImVec2 size(vp->Size.x / eyes, vp->Size.y), pos(vp->Pos.x + e * size.x, vp->Pos.y); const float want = size.x / std::max(size.y, 1.0f), have = (float)s->width / s->height; ImVec2 a(0, 0), b(1, 1); if (want > have) { a.y = 0.5f - have / want / 2; b.y = 1 - a.y; } else { a.x = 0.5f - want / have / 2; b.x = 1 - a.x; }
            if (VRSession::IsSimulated()) DrawTestRoom(dl, pos, size, e, a, b); else dl->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), IM_COL32(45, 50, 58, 255)); dl->AddImage((ImTextureID)ids[e], pos, ImVec2(pos.x + size.x, pos.y + size.y), a, b); continue;
        }
        auto* s = VRSession::Mirror(e); if (!s) continue; const float want = (float)t.width / eyes / t.height, have = (float)s->width / s->height; const int cw = want > have ? s->width : (int)(s->height * want), ch = want > have ? (int)(s->width / want) : s->height, x = (s->width - cw) / 2, y = (s->height - ch) / 2; Vk::Change(c, s->resolved.image, Vk::kSampled, Vk::kFrom);
        VkImageBlit b{}; b.srcSubresource = b.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }; b.srcOffsets[0] = { x, y, 0 }; b.srcOffsets[1] = { x + cw, y + ch, 1 }; b.dstOffsets[0] = { t.width * e / eyes, 0, 0 }; b.dstOffsets[1] = { t.width * (e + 1) / eyes, t.height, 1 };
        vkCmdBlitImage(c, s->resolved.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t.resolved.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_LINEAR); Vk::Change(c, s->resolved.image, Vk::kFrom, Vk::kSampled);
    }
    Vk::Change(c, t.resolved.image, Vk::kTo, Vk::kSampled);
    if (auto* h = VRSession::Hud()) {       // the text panel
        static VkDescriptorSet id = VK_NULL_HANDLE; static VkImageView made = VK_NULL_HANDLE; if (made != h->srv) { if (id) ImGui_ImplVulkan_RemoveTexture(id); made = h->srv; id = ImGui_ImplVulkan_AddTexture(made, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL); }
        const ImVec2 p = ImGui::GetMainViewport()->Pos, s = ImGui::GetMainViewport()->Size; const float w = s.x * 0.4f, tall = w * h->height / h->width; ImGui::GetBackgroundDrawList()->AddImage((ImTextureID)id, ImVec2(p.x + (s.x - w) / 2, p.y + s.y - tall), ImVec2(p.x + (s.x + w) / 2, p.y + s.y));
    }
}

static int Run(const std::vector<std::string>& args) {
    std::string shot, keys, error, root, record, join, name; bool hosts = false; std::vector<float> recorded; int frames = 0; float mx = 0, my = 0; bool vr = false, simulated = false;
    for (size_t i = 1; i < args.size(); i++) {
        auto next = [&] { return i + 1 < args.size() ? args[++i] : std::string(); }; const std::string& a = args[i];
        if (a == "--host") hosts = true; else if (a == "--join") join = next(); else if (a == "--name") name = next(); else
        if (a == "--shot") shot = next(); else if (a == "--frames") frames = atoi(next().c_str()); else if (a == "--hold") keys = next(); else if (a == "--sound") record = next(); else if (a == "--mouse") { mx = (float)atof(next().c_str()); my = (float)atof(next().c_str()); } else if (a == "--vr") vr = true; else if (a == "--vrsim") { simulated = true; VRSession::SimulateScript(next()); } else { LOG_ERROR("Unknown option %s", a.c_str()); return 2; }
    }
    const bool automated = !shot.empty() || frames > 0; if (automated && frames <= 0) frames = 30; wchar_t path[2048] = L""; GetModuleFileNameW(nullptr, path, 2048); root = fs::path(path).parent_path().generic_u8string();
    std::string text, e; Json j; bool fullscreen = false; std::string title = "Game"; if (!ReadTextFile(root + "/game.json", text) || !Json::Parse(text, j, e)) return Fatal("The game's files are missing or damaged.", automated); if (auto* f = j.Find("title")) title = f->StringOr("Game"); if (auto* f = j.Find("fullscreen")) fullscreen = f->BoolOr(false); if (auto* f = j.Find("vr"); f && !simulated) vr |= f->BoolOr(false);
    ImGui_ImplWin32_EnableDpiAwareness(); const float dpi = automated ? 1.0f : ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY));
    WNDCLASSEXW wc{ sizeof wc }; wc.style = CS_CLASSDC; wc.lpfnWndProc = WndProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"4DSpaceGame"; wc.hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW); wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1)); wc.hIconSm = (HICON)LoadImageW(wc.hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0); RegisterClassExW(&wc);
    const bool popup = fullscreen && !automated; const DWORD style = popup ? WS_POPUP : WS_OVERLAPPEDWINDOW; RECT r{ 0, 0, (LONG)(1280 * dpi), (LONG)(720 * dpi) }; if (popup) r = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) }; else AdjustWindowRect(&r, style, FALSE);
    HWND hwnd = CreateWindowW(wc.lpszClassName, fs::u8path(title).c_str(), style, popup ? 0 : CW_USEDEFAULT, popup ? 0 : CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, nullptr, nullptr, wc.hInstance, nullptr); { RECT c; GetClientRect(hwnd, &c); g_w = c.right; g_h = c.bottom; }

    if ((vr || simulated) && !VRSession::Start(nullptr, simulated, error)) LOG_ERROR("VR could not start, the game runs in its window: %s", error.c_str()); error.clear();
    if (!Vk::Ready() && !Vk::Start(true, nullptr, error)) return Fatal("Vulkan could not start: " + error, automated); Screen screen; if (!screen.Init(hwnd, error)) return Fatal(error, automated);
    Results::SetFolder(root + "/Results", Results::DocumentsFolder(title)); Saves::SetFolder(automated ? root + "/Saves" : Saves::GameFolder(title)); static Player game; game.hosts = hosts; game.join = join; game.name = name; if (std::error_code ec; fs::exists(fs::u8path(root + "/Scripts.dll"), ec) && !CppScripts::Load(root + "/Scripts.dll", error)) return Fatal("The scripts of this game could not be loaded: " + error, automated); if (!game.Init(root, error)) return Fatal(error, automated); ImGui_ImplWin32_Init(hwnd); ImGui::GetStyle().ScaleAllSizes(dpi); ImGui::GetStyle().FontScaleDpi = dpi; if (automated || !keys.empty()) { Input::Simulate(keys); Input::SimulateMouse(mx, my); }
    if (!automated) Audio::Open(); else if (!record.empty()) Audio::Record(&recorded);
    if (!automated) { ShowWindow(hwnd, SW_SHOWNORMAL); UpdateWindow(hwnd); } screen.Fit(!automated && !VR::IsActive()); RenderTarget window; auto last = std::chrono::steady_clock::now(); int frame = 0, result = 0; bool running = true, quit = false; double spent = 0; int counted = 0;
    bool controls = false; if (!automated) Actions::SetUserFile(Actions::UserFile(title));
    while (running && !quit) {
        MSG msg; while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); } if (g_close) break;
        const bool visible = g_w > 0 && g_h > 0; if (!visible && !VR::IsActive()) { Sleep(30); continue; } if (visible && (g_w != screen.w || g_h != screen.h || !screen.chain)) screen.Fit(!automated && !VR::IsActive());
        auto now = std::chrono::steady_clock::now(); float dt = std::chrono::duration<float>(now - last).count(); last = now; if (automated && !game.Online()) dt = 1 / 60.0f; else if (automated) Sleep(15); VRSession::SimulateFrame(frame); VRSession::BeginFrame(); VR::ApplyControls(); Input::NewFrame(hwnd); ImGui_ImplVulkan_NewFrame(); ImGui_ImplWin32_NewFrame(); ImGui::NewFrame();
        const bool inVr = VR::IsActive(); auto& headset = VR::Get(); auto* vp = ImGui::GetMainViewport();
        if (inVr) { if (headset.menu && !game.menuHeld) game.menu = !game.menu; game.menuHeld = headset.menu; if (game.menu && headset.hands[1].primary) game.menu = false; if (game.menu && headset.hands[0].primary) game.Restart(); }
        else if (!automated) { if (!game.menu && !Input::MouseCaptured() && GetForegroundWindow() == hwnd) Input::CaptureMouse(true); if (!controls && (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || Input::Pressed(Key::PadStart))) { game.menu = !game.menu; Input::CaptureMouse(!game.menu); } }
        if (!game.menu) ImGui::SetMouseCursor(ImGuiMouseCursor_None); App::Tick(hwnd); game.Update(dt, inVr ? headset.focused : automated || Input::MouseCaptured()); RenderTarget* out = &game.target;
        if (inVr) RenderVR(game.renderer, game.scene, game.menu ? VR::PauseText() : ""); if (inVr || !visible || !RenderGame(game.renderer, game.target, game.scene, screen.w, screen.h)) { if (!window.srv || window.width != std::max(screen.w, 8) || window.height != std::max(screen.h, 8)) { Renderer::Free(window); Renderer::MakeFlat(window, std::max(screen.w, 8), std::max(screen.h, 8)); } Mirror(window); out = &window; }
        if (!inVr) DrawHud(game.renderer, ImGui::GetBackgroundDrawList(), vp->Pos, vp->Size, game.scene, !game.menu);
        if (!game.menu) controls = false; if (game.menu && !ControlsPage(controls)) {
            ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f)); ImGui::Begin("Paused", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings); const ImVec2 b(ImGui::GetFontSize() * 12, ImGui::GetFontSize() * 2.2f);
            if (ImGui::Button("Resume", b)) game.menu = false; ImGui::BeginDisabled(game.Online() && !game.scene.net->IsHost()); if (ImGui::Button("Restart", b)) game.Restart(); ImGui::EndDisabled(); if (ImGui::Button("Controls", b)) controls = true; if (NetMenu(game.scene, b)) game.menu = false; if (ImGui::Button("Quit", b)) quit = true; ImGui::End();
        }
        quit |= App::IsQuitting(); ImGui::Render(); Renderer::BeginFlat(*out, nullptr); ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), Vk::Commands()); Renderer::EndFlat(); FinishVR(game.renderer);
        if (automated && ++frame >= frames) {
            if (!shot.empty()) { Image im; im.width = out->width; im.height = out->height; if (!Vk::Read(out->resolved.image, im.width, im.height, im.rgba) || !SavePngFile(shot, im)) { LOG_ERROR("Could not write %s", shot.c_str()); result = 1; } }
            printf("state: scene %s, score %d, players %d, drawn %d, %.2f ms per frame, %s\n", game.scene.name.c_str(), game.scene.score, game.Online() ? (int)game.scene.net->players.size() : 1, game.renderer.stats.drawn, counted ? spent / counted : 0, Vk::Problem().empty() ? "no problem" : Vk::Problem().c_str()); if (!Vk::Problem().empty()) result = 1;
            if (simulated) { auto& v = SimulatedResult(); printf("vr: %d frames, %d with images, %d with text, %d with the real room, %s\n", v.frames, v.layers, v.quads, v.rooms, v.problem.empty() ? "no problem" : v.problem.c_str()); if (!v.problem.empty() || !v.layers) result = 1; } running = false;
        }
        if (screen.chain && visible) { if (!screen.Show(*out)) screen.Fit(!automated && !VR::IsActive()); } else Vk::Submit();
        if (Vk::Problem().find("(Vulkan error -4)") != std::string::npos) return Fatal("The graphics card stopped answering. Please restart the game.", automated); if (frame > 20) { spent += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - now).count(); counted++; }
    }
    Audio::Close(); Audio::Record(nullptr); if (!record.empty() && !WriteTextFile(record, Sounds::WriteRecording(recorded))) { LOG_ERROR("Could not write %s", record.c_str()); result = 1; }
    VRSession::Stop(); Vk::Stop(); ImGui_ImplVulkan_Shutdown(); ImGui_ImplWin32_Shutdown(); DestroyWindow(hwnd); return result;
}
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    if (!GetStdHandle(STD_OUTPUT_HANDLE) && AttachConsole(ATTACH_PARENT_PROCESS)) { FILE* f; freopen_s(&f, "CONOUT$", "w", stdout); } if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    setvbuf(stdout, nullptr, _IONBF, 0); int n = 0; LPWSTR* w = CommandLineToArgvW(GetCommandLineW(), &n); std::vector<std::string> args; for (int i = 0; i < n; i++) args.push_back(fs::path(w[i]).u8string()); LocalFree(w); int r = Run(args); fflush(stdout); ExitProcess((UINT)r);      // the driver frees the rest
}
