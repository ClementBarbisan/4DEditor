// A game running on the headset itself: Android, OpenXR, and OpenGL ES 3 or Vulkan (ENGINE_VULKAN).
#include "Player.h"
#include "../engine/Input.h"
#include "../engine/Sound.h"
#include "../engine/Log.h"
#include "../engine/App.h"
#include "../engine/Results.h"
#include "../engine/Saves.h"
#include "../engine/VR.h"
#include "../vr/Session.h"
#ifdef ENGINE_VULKAN
#include "backends/imgui_impl_vulkan.h"
#else
#include "backends/imgui_impl_opengl3.h"
#include <EGL/egl.h>
#endif
#include <android/asset_manager.h>
#include <android_native_app_glue.h>
#include <chrono>
#include <filesystem>
#include <sstream>
#include <unistd.h>

static bool ReadAsset(AAssetManager* m, const std::string& name, std::string& out) { AAsset* a = AAssetManager_open(m, name.c_str(), AASSET_MODE_BUFFER); if (!a) return false; out.assign((const char*)AAsset_getBuffer(a), (size_t)AAsset_getLength(a)); AAsset_close(a); return true; }
// The engine reads ordinary files, so the game is unpacked into the app's own folder.
static bool Unpack(android_app* app, const std::string& to) {
    std::error_code ec; std::filesystem::remove_all(to, ec); std::string list, line, data; if (!ReadAsset(app->activity->assetManager, "files.txt", list)) return false; std::istringstream in(list);
    while (std::getline(in, line)) if (!line.empty()) { std::string path = to + "/" + line; std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec); if (!ReadAsset(app->activity->assetManager, "game/" + line, data) || !WriteTextFile(path, data)) { LOG_ERROR("Could not unpack %s", line.c_str()); return false; } }
    return true;
}
#ifndef ENGINE_VULKAN
static bool StartGraphics(EGLDisplay& d, EGLConfig& c, EGLContext& x) {
    d = eglGetDisplay(EGL_DEFAULT_DISPLAY); if (!eglInitialize(d, nullptr, nullptr)) return false; const EGLint want[] = { EGL_RENDERABLE_TYPE, 0x40, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 0, EGL_NONE }, version[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE }, tiny[] = { EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE };
    EGLint n = 0; if (!eglChooseConfig(d, want, &c, 1, &n) || !n) return false; x = eglCreateContext(d, c, EGL_NO_CONTEXT, version); EGLSurface s = eglCreatePbufferSurface(d, c, tiny); return x != EGL_NO_CONTEXT && s != EGL_NO_SURFACE && eglMakeCurrent(d, s, s, x);
}
#endif
#ifdef ENGINE_VULKAN
static void NewGuiFrame() { ImGui_ImplVulkan_NewFrame(); } static void UpdateGuiTexture(ImTextureData* t) { ImGui_ImplVulkan_UpdateTexture(t); }
#else
static void NewGuiFrame() { ImGui_ImplOpenGL3_NewFrame(); } static void UpdateGuiTexture(ImTextureData* t) { ImGui_ImplOpenGL3_UpdateTexture(t); }
#endif
void android_main(android_app* app) {
    JNIEnv* env = nullptr; app->activity->vm->AttachCurrentThread(&env, nullptr); static bool resumed = false; resumed = false;
    app->onAppCmd = [](android_app*, int32_t c) { if (c == APP_CMD_RESUME) resumed = true; else if (c == APP_CMD_PAUSE) resumed = false; };
    std::string root = std::string(app->activity->internalDataPath) + "/game", error; auto game = std::make_unique<Player>();
    { const char *own = app->activity->internalDataPath, *shared = app->activity->externalDataPath; Results::SetFolder(std::string(shared ? shared : own) + "/Results", std::string(own) + "/Results"); Saves::SetFolder(std::string(own) + "/Saves"); }      // the first one can be copied to a computer
#ifdef ENGINE_VULKAN
    bool ok = true, loaded = false;          // the headset's software starts Vulkan, so the game is loaded after connecting to it
#else
    EGLDisplay display; EGLConfig config; EGLContext context; bool ok = StartGraphics(display, config, context), loaded = true; if (!ok) error = "OpenGL ES could not be started";
#endif
    if (!ok) {} else if (!Unpack(app, root)) { ok = false; error = "the game's files could not be unpacked"; } else if (loaded) ok = game->Init(root, error); if (!ok) LOG_ERROR("%s", error.c_str());
    auto last = std::chrono::steady_clock::now(), tried = last - std::chrono::seconds(10); bool leaving = !ok; if (leaving) ANativeActivity_finish(app->activity);
    while (!app->destroyRequested) {
        android_poll_source* source = nullptr; int events; while (ALooper_pollOnce(leaving || (!resumed && !VR::IsActive()) ? 100 : 0, nullptr, &events, (void**)&source) >= 0) { if (source) source->process(app, source); if (app->destroyRequested) break; }
        if (app->destroyRequested || leaving) continue; if (resumed) Audio::Open(); else Audio::Close(); auto now = std::chrono::steady_clock::now();
        if (!VR::IsActive()) {      // at the start, and again when the headset ended the session
            if (!resumed || now - tried < std::chrono::seconds(2)) { usleep(20000); continue; } tried = now;
#ifdef ENGINE_VULKAN
            const bool started = VRSession::Start(app, false, error);
            if (started && !loaded) { loaded = game->Init(root, error); if (!loaded) { LOG_ERROR("%s", error.c_str()); VRSession::Stop(); leaving = true; ANativeActivity_finish(app->activity); continue; } }
#else
            const bool started = VRSession::Start(app, display, config, context, error);
#endif
            if (!started) { LOG_ERROR("VR could not start: %s", error.c_str()); continue; }
        }
        VRSession::BeginFrame(); now = std::chrono::steady_clock::now(); float dt = std::chrono::duration<float>(now - last).count(); last = now; auto& v = VR::Get(); if (!VR::IsActive()) continue; if (!VRSession::InFrame()) { usleep(10000); continue; }
        VR::ApplyControls(); Input::NewFrame(nullptr); if (v.menu && !game->menuHeld) game->menu = !game->menu; game->menuHeld = v.menu; if (game->menu && v.hands[1].primary) game->menu = false; if (game->menu && v.hands[0].primary) game->Restart();
        ImGuiIO& io = ImGui::GetIO(); io.DisplaySize = ImVec2((float)VRSession::kHudWidth, (float)VRSession::kHudHeight); io.DeltaTime = std::max(dt, 0.0001f); NewGuiFrame(); ImGui::NewFrame();
        if (v.focused || game->Online()) game->Update(dt, v.focused); else Audio::SetPaused(true); RenderVR(game->renderer, game->scene, game->menu ? VR::PauseText() : ""); ImGui::Render();
        if (auto* d = ImGui::GetDrawData(); d->Textures) for (auto* t : *d->Textures) if (t->Status != ImTextureStatus_OK) UpdateGuiTexture(t);
        FinishVR(game->renderer);
#ifdef ENGINE_VULKAN
        Vk::Submit();
#endif
        if (App::IsQuitting()) { App::Reset(); leaving = true; ANativeActivity_finish(app->activity); }
    }
    Audio::Close(); VRSession::Stop(); app->activity->vm->DetachCurrentThread();
}
