#include "Player.h"
#include "../engine/Layers.h"
#include "../engine/RunOrder.h"
#include "../engine/Actions.h"
#include "../engine/App.h"
#include "../engine/Assets.h"
#include "../engine/Log.h"
#include "../engine/Sound.h"
#include "../engine/VR.h"
#ifdef ENGINE_VULKAN
#include "backends/imgui_impl_vulkan.h"
#else
#include "backends/imgui_impl_opengl3.h"
#endif
#include <algorithm>

bool Player::Load(const std::string& name) {
    std::string err, text; Json j; if (!ReadTextFile(root + "/scenes/" + name + ".scene4d", text) || !Json::Parse(text, j, err)) { LOG_ERROR("Could not load the scene %s %s", name.c_str(), err.c_str()); return false; }
    scene.SwitchTo(j); scene.file = name; physics.Reset(); return true;
}
void Player::Restart() { if (Online() && !scene.net->IsHost()) { menu = false; return; } Audio::StopAll(); Materials::Restore(); scene.Clear(); Load(start); menu = false; }
bool Player::Init(const std::string& folder, std::string& error) {
    root = folder; Assets::SetRoot(root); Actions::LoadProject(); Layers::LoadProject(); RunOrder::LoadProject(); std::string text, e; Json game, shaders;
    if (!ReadTextFile(root + "/game.json", text) || !Json::Parse(text, game, e) || !ReadTextFile(root + "/shaders.json", text) || !Json::Parse(text, shaders, e)) { error = "The game's files are missing or damaged."; return false; }
    if (auto* f = game.Find("start")) start = f->StringOr(""); if (auto* f = game.Find("title")) title = f->StringOr("Game"); if (auto* f = game.Find("fullscreen")) fullscreen = f->BoolOr(false);
    IMGUI_CHECKVERSION(); ImGui::CreateContext(); ImGuiIO& io = ImGui::GetIO(); io.IniFilename = nullptr; 
#ifdef _WIN32
    if (!io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf"))
#endif
    io.Fonts->AddFontDefaultVector();
    ImGui::GetStyle().FontSizeBase = 18; ImGui::StyleColorsDark();
#ifdef ENGINE_VULKAN
    auto& v = Vk::Get(); ImGui_ImplVulkan_InitInfo i{}; i.ApiVersion = VK_API_VERSION_1_1; i.Instance = v.instance; i.PhysicalDevice = v.gpu; i.Device = v.device; i.QueueFamily = v.family; i.Queue = v.queue; i.DescriptorPoolSize = 256; i.MinImageCount = 2; i.ImageCount = 16; i.PipelineInfoMain.RenderPass = Renderer::FlatPass(); i.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;      // text is drawn up to twice for each of the 4 frames on their way
    const bool gui = ImGui_ImplVulkan_LoadFunctions(VK_API_VERSION_1_1, [](const char* n, void*) { return Vk::Get().proc(Vk::Get().instance, n); }) && ImGui_ImplVulkan_Init(&i);
#else
    const bool gui = ImGui_ImplOpenGL3_Init("#version 300 es");
#endif
    if (!gui || !renderer.Init(shaders)) { error = "The graphics could not be started."; return false; }
    if (!Load(start)) { error = "The first scene is missing or damaged."; return false; }
    std::string e2; if (auto* f = game.Find("join"); f && join.empty() && !hosts) join = f->StringOr(""); if (hosts ? !Net::Host(scene, NetSession::kPort, name, e2) : !join.empty() && !Net::Join(scene, join, name, e2)) LOG_ERROR("%s", e2.c_str()); return true;
}
void Player::Update(float dt, bool input) {
    const bool runs = !menu || Online(); Audio::SetPaused(!runs); struct AtEnd { float dt; ~AtEnd() { Audio::Tick(dt); } } sound{ dt }; scene.gameInput = input && !menu; if (!runs) return; dt = std::min(dt, 0.1f); scene.Update(dt); physics.Update(scene, dt);
    if (!scene.nextScene.empty()) { std::string n = std::move(scene.nextScene); scene.nextScene.clear(); Load(n); }
}
