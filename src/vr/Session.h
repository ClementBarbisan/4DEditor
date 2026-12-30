// The connection to a headset through OpenXR: a Quest over Link, or the Quest itself.
#pragma once
#include "../engine/Renderer.h"
#include <functional>
#include <string>

namespace VRSession {
#if defined(ENGINE_VULKAN)
bool Start(void* androidApp, bool simulated, std::string& error);          // also starts Vulkan, unless it runs already
#elif defined(_WIN32)
bool Start(ID3D11Device* dev, ID3D11DeviceContext* ctx, bool simulated, std::string& error);
#else
bool Start(void* androidApp, void* eglDisplay, void* eglConfig, void* eglContext, std::string& error);
#endif
void Stop(); bool InFrame();
void BeginFrame();                             // waits for the headset's rhythm and reads head, hands and buttons
void Render(Renderer& r, const Scene& scene);  // both eyes, when the headset wants to see them
const RenderTarget* Mirror(int eye = 0);       // what an eye sees, for the window on the PC; nullptr before the first image
const RenderTarget* Hud(); bool IsSimulated();
// Shows a text panel in front of the player. The function fills a picture of this size.
constexpr int kHudWidth = 1024, kHudHeight = 768;      // the lower half is for text, all of it for the interface of the game
void EndFrame(const std::function<void(RenderTarget&)>& drawHud);   // empty: no panel. The target is empty the first time
void SimulateScript(const std::string& steps);   // for the simulated headset, see README
void SimulateFrame(int frame);
}
