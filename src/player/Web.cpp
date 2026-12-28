// A game in a browser, drawn with WebGL 2.
#include "Player.h"
#include "../engine/Input.h"
#include "../engine/Log.h"
#include "../engine/Sound.h"
#include "backends/imgui_impl_opengl3.h"
#include <emscripten.h>
#include <emscripten/html5.h>
#include <cstring>

static Player* game = nullptr; static double last = 0; extern double* FrameCost(); static bool playing = false, unlocked = false; extern "C" void PlayUnlocked(int on);

EM_JS(void, ShowState, (int playing, const char* error), { if (playing && window.gameAudio) window.gameAudio.held = false; if (window.gameState) window.gameState(!!playing, UTF8ToString(error)); });
EM_JS(void, AskLayout, (), {       // which letter is printed on each key, where the browser can tell
    if (navigator.keyboard && navigator.keyboard.getLayoutMap) navigator.keyboard.getLayoutMap().then(function(m) { m.forEach(function(v, k) { if (k.indexOf("Key") == 0 && v.length == 1) Module.ccall("SetKeyLabel", null, ["string", "string"], [k.substr(3), v.toUpperCase()]); }); }).catch(function() {});
});
extern "C" EMSCRIPTEN_KEEPALIVE void SetKeyLabel(const char* key, const char* label) { Key k = Input::FromName(key); if (k != Key::Count) Input::SetLabel(k, label); }
extern "C" EMSCRIPTEN_KEEPALIVE void RestartGame() { if (game) game->Restart(); }
extern "C" EMSCRIPTEN_KEEPALIVE const char* Describe() { static std::string s; s.clear(); if (game) { char b[200]; auto* c = FindGameCamera(game->scene); Vec4 p = c ? c->owner->World().t : Vec4(); snprintf(b, sizeof b, "scene %s, camera %.2f %.2f %.2f %.2f, drawn %d, score %d, playing %d, gl error %u, %.2f ms per frame", game->scene.name.c_str(), p.x, p.y, p.z, p.w, game->renderer.stats.drawn, game->scene.score, playing, glGetError(), *FrameCost()); s = b; for (auto& l : LogEntries()) if (l.level != LogLevel::Info) s += "\n" + l.text; } return s.c_str(); }

static Key KeyOf(const char* code) {
    if (!strncmp(code, "Key", 3)) return Input::FromName(code + 3); if (!strncmp(code, "Digit", 5)) return Input::FromName(code + 5); if (!strncmp(code, "Arrow", 5)) return Input::FromName(code + 5);
    for (const char* n : { "Shift", "Alt" }) if (!strncmp(code, n, strlen(n))) return Input::FromName(n); if (!strncmp(code, "Control", 7)) return Key::Ctrl; return Input::FromName(code);
}
static EM_BOOL OnKey(int type, const EmscriptenKeyboardEvent* e, void*) { if (unlocked && type == EMSCRIPTEN_EVENT_KEYDOWN && !strcmp(e->code, "Escape")) { PlayUnlocked(0); return true; } Key k = KeyOf(e->code); if (k == Key::Count) return false; if (type == EMSCRIPTEN_EVENT_KEYUP || playing) Input::SetKey(k, type == EMSCRIPTEN_EVENT_KEYDOWN); return playing; }
static EM_BOOL OnButton(int type, const EmscriptenMouseEvent* e, void*) {
    if (type == EMSCRIPTEN_EVENT_MOUSEDOWN && !playing) return false;       // the page starts the game
    if ((e->button == 0 || e->button == 2) && (playing || type == EMSCRIPTEN_EVENT_MOUSEUP)) Input::SetKey(e->button ? Key::MouseRight : Key::MouseLeft, type == EMSCRIPTEN_EVENT_MOUSEDOWN); return playing && type == EMSCRIPTEN_EVENT_MOUSEDOWN;
}
static EM_BOOL OnMove(int, const EmscriptenMouseEvent* e, void*) { if (playing) Input::AddMouse((float)e->movementX, (float)e->movementY); return playing; }
static void SetPlaying(bool on) { playing = on; if (!playing) for (int i = 0; i < (int)Key::Count; i++) Input::SetKey((Key)i, false); ShowState(playing, ""); }
static EM_BOOL OnLock(int, const EmscriptenPointerlockChangeEvent* e, void*) { unlocked = false; SetPlaying(e->isActive); return true; }
extern "C" EMSCRIPTEN_KEEPALIVE void PlayUnlocked(int on) { unlocked = on; SetPlaying(on); }

static double cost = 0;
static void Frame() {
    double cw, ch, now = emscripten_get_now(); float dt = last ? (float)((now - last) / 1000) : 1 / 60.0f; last = now; double ratio = std::min(emscripten_get_device_pixel_ratio(), 2.0);
    emscripten_get_element_css_size("#canvas", &cw, &ch); int w = std::max(16, (int)(cw * ratio)), h = std::max(16, (int)(ch * ratio)), ow, oh; emscripten_get_canvas_element_size("#canvas", &ow, &oh); if (ow != w || oh != h) emscripten_set_canvas_element_size("#canvas", w, h);
    ImGuiIO& io = ImGui::GetIO(); io.DisplaySize = ImVec2((float)cw, (float)ch); io.DisplayFramebufferScale = ImVec2((float)w / std::max((float)cw, 1.0f), (float)h / std::max((float)ch, 1.0f)); io.DeltaTime = std::max(dt, 0.0001f);
    Input::NewFrame(nullptr); ImGui_ImplOpenGL3_NewFrame(); ImGui::NewFrame(); game->menu = !playing && game->scene.time > 0.5f; game->Update(dt, playing);
    if (RenderGame(game->renderer, game->target, game->scene, w, h)) Renderer::Copy(game->target.srv, 0, w, h, true);
    DrawHud(ImGui::GetBackgroundDrawList(), ImVec2(0, 0), io.DisplaySize, game->scene, playing); ImGui::Render(); glBindFramebuffer(GL_FRAMEBUFFER, 0); ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    cost += (emscripten_get_now() - now - cost) * 0.1;
}
double* FrameCost() { return &cost; }
int main() {
    EmscriptenWebGLContextAttributes a; emscripten_webgl_init_context_attributes(&a); a.majorVersion = 2; a.antialias = a.alpha = a.depth = a.stencil = false; a.powerPreference = EM_WEBGL_POWER_PREFERENCE_HIGH_PERFORMANCE;
    auto c = emscripten_webgl_create_context("#canvas", &a); if (c <= 0) { ShowState(0, "This browser does not support WebGL 2."); return 1; }
    emscripten_webgl_make_context_current(c); emscripten_webgl_enable_extension(c, "EXT_texture_filter_anisotropic"); std::string error; game = new Player; if (!game->Init("/game", error)) { ShowState(0, error.c_str()); return 1; }
    Audio::Open(); emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, OnKey); emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, OnKey);
    emscripten_set_mousedown_callback("#canvas", nullptr, true, OnButton); emscripten_set_mouseup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, OnButton); emscripten_set_mousemove_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, OnMove);
    emscripten_set_pointerlockchange_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, nullptr, true, OnLock); AskLayout(); ShowState(0, ""); emscripten_set_main_loop(Frame, 0, false); return 0;
}
