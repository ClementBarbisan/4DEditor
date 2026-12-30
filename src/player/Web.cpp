// A game in a browser, drawn with WebGL 2.
#include "Player.h"
#include "../engine/Actions.h"
#include "../engine/App.h"
#include "../engine/Input.h"
#include "../engine/Log.h"
#include "../engine/Pads.h"
#include "../engine/Sound.h"
#include "backends/imgui_impl_opengl3.h"
#include <emscripten.h>
#include <emscripten/html5.h>
#include <algorithm>
#include <cmath>
#include <cstring>

static Player* game = nullptr; static double last = 0; extern double* FrameCost(); static bool playing = false, unlocked = false, controls = false; extern "C" void PlayUnlocked(int on);

EM_JS(void, ShowState, (int playing, const char* error), { if (playing && window.gameAudio) window.gameAudio.held = false; if (window.gameState) window.gameState(!!playing, UTF8ToString(error)); });
EM_JS(void, AskLayout, (), {       // which letter is printed on each key, where the browser can tell
    if (navigator.keyboard && navigator.keyboard.getLayoutMap) navigator.keyboard.getLayoutMap().then(function(m) { m.forEach(function(v, k) { if (k.indexOf("Key") == 0 && v.length == 1) Module.ccall("SetKeyLabel", null, ["string", "string"], [k.substr(3), v.toUpperCase()]); }); }).catch(function() {});
});
extern "C" EMSCRIPTEN_KEEPALIVE void SetKeyLabel(const char* key, const char* label) { Key k = Input::FromName(key); if (k != Key::Count) Input::SetLabel(k, label); }
extern "C" EMSCRIPTEN_KEEPALIVE const char* JoinGame(const char* address, const char* name) { static std::string e; e.clear(); if (game) Net::Join(game->scene, address, name, e); return e.c_str(); }
extern "C" EMSCRIPTEN_KEEPALIVE void LeaveGame() { if (game) Net::Leave(game->scene); }
extern "C" EMSCRIPTEN_KEEPALIVE const char* NetStatus() {      // for the page: "" when the game is for one player
    static std::string s; s.clear(); if (!game || !Net::Uses(game->scene)) return ""; auto& n = game->scene.net; if (!n || n->state == NetSession::Ended) return (s = "alone" + (n && !n->error.empty() ? ":" + n->error : "")).c_str(); if (n->state == NetSession::Joining) return "joining";
    s = "joined:"; for (auto& p : n->players) s += (p.id == 1 && &p == &n->players[0] ? "" : ", ") + p.name; return s.c_str();
}
EM_JS(char*, KeptControls, (), { var s = ""; try { s = localStorage.getItem("4dspace controls " + location.pathname) || ""; } catch (e) {} return stringToNewUTF8(s); });
EM_JS(void, KeepControls, (const char* text), { try { localStorage.setItem("4dspace controls " + location.pathname, UTF8ToString(text)); } catch (e) {} });
EM_JS(char*, KeptPads, (), { var s = ""; try { s = localStorage.getItem("4dspace controllers") || ""; } catch (e) {} return stringToNewUTF8(s); });
EM_JS(void, KeepPads, (const char* text), { try { localStorage.setItem("4dspace controllers", UTF8ToString(text)); } catch (e) {} });
extern "C" EMSCRIPTEN_KEEPALIVE void OpenControls() { controls = !playing; }
extern "C" EMSCRIPTEN_KEEPALIVE void RestartGame() { if (game) game->Restart(); }
extern "C" EMSCRIPTEN_KEEPALIVE const char* Describe() { static std::string s; s.clear(); if (game) { char b[200]; auto* c = FindGameCamera(game->scene); Vec4 p = c ? c->owner->WorldPosition() : Vec4(); snprintf(b, sizeof b, "scene %s, camera %.2f %.2f %.2f %.2f, drawn %d, score %d, playing %d, gl error %u, %.2f ms per frame", game->scene.name.c_str(), p.x, p.y, p.z, p.w, game->renderer.stats.drawn, game->scene.score, playing, glGetError(), *FrameCost()); s = b; for (auto& l : LogEntries()) if (l.level != LogLevel::Info) s += "\n" + l.text; } return s.c_str(); }

static Key KeyOf(const char* code) {
    if (!strncmp(code, "Key", 3)) return Input::FromName(code + 3); if (!strncmp(code, "Digit", 5)) return Input::FromName(code + 5); if (!strncmp(code, "Arrow", 5)) return Input::FromName(code + 5);
    for (const char* n : { "Shift", "Alt" }) if (!strncmp(code, n, strlen(n))) return Input::FromName(n); if (!strncmp(code, "Control", 7)) return Key::Ctrl; return Input::FromName(code);
}
static EM_BOOL OnKey(int type, const EmscriptenKeyboardEvent* e, void*) { if (unlocked && type == EMSCRIPTEN_EVENT_KEYDOWN && !strcmp(e->code, "Escape")) { PlayUnlocked(0); return true; } if (controls && !strcmp(e->code, "Escape")) { ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, type == EMSCRIPTEN_EVENT_KEYDOWN); return true; } Key k = KeyOf(e->code); if (k == Key::Count) return false; if (type == EMSCRIPTEN_EVENT_KEYUP || playing || controls) Input::SetKey(k, type == EMSCRIPTEN_EVENT_KEYDOWN); return (playing || controls) && (k < Key::F1 || k > Key::F12); }      // F5 and F12 stay the browser's
static EM_BOOL OnButton(int type, const EmscriptenMouseEvent* e, void*) {
    static const Key keys[] = { Key::MouseLeft, Key::MouseMiddle, Key::MouseRight, Key::MouseBack, Key::MouseForward }; const bool down = type == EMSCRIPTEN_EVENT_MOUSEDOWN; if (e->button > 4) return false;
    if (controls || !down) { ImGuiIO& io = ImGui::GetIO(); io.AddMousePosEvent((float)e->clientX, (float)e->clientY); io.AddMouseButtonEvent(e->button == 1 ? 2 : e->button == 2 ? 1 : e->button, down); }
    if (down && !playing && !controls) return false;       // the page starts the game
    Input::SetKey(keys[e->button], down); return down;
}
static EM_BOOL OnWheel(int, const EmscriptenWheelEvent* e, void*) {
    if (!playing && !controls) return false; const float n = std::clamp((float)-e->deltaY / (e->deltaMode ? 3 : 100), -5.0f, 5.0f); Input::AddWheel(n); if (controls) ImGui::GetIO().AddMouseWheelEvent(0, n); return true;
}
EM_JS(void, ShowStart, (), { if (window.gameStart) window.gameStart(); });
static bool Numbers(const char* id, unsigned& vendor, unsigned& product) {      // "... Vendor: 054c Product: 0ce6)" or "054c-0ce6-..."
    const char* v = strstr(id, "Vendor: "), *p = strstr(id, "Product: "); if (v && p) return sscanf(v + 8, "%4x", &vendor) == 1 && sscanf(p + 9, "%4x", &product) == 1; return sscanf(id, "%4x-%4x-", &vendor, &product) == 2;
}
EM_JS(char*, PadName, (int index), { var p = navigator.getGamepads()[index]; return stringToNewUTF8(p ? p.id : ""); });       // the copy in EmscriptenGamepadEvent ends after 63 letters, before the maker
static void ReadPads() {                       // the browser's standard layout has the same order as Key
    std::vector<Pad> pads; if ((playing || controls) && emscripten_sample_gamepad_data() == EMSCRIPTEN_RESULT_SUCCESS) for (int i = 0; i < emscripten_get_num_gamepads(); i++) {
        EmscriptenGamepadEvent g; if (emscripten_get_gamepad_status(i, &g) != EMSCRIPTEN_RESULT_SUCCESS || !g.connected) continue; Pad p; char* whole = PadName(g.index); const std::string id = *whole ? whole : g.id; free(whole); p.name = id; if (const size_t e = p.name.find(" ("); e != std::string::npos && e) p.name.resize(e); p.ready = !strcmp(g.mapping, "standard");
        unsigned v = 0, d = 0; if (Numbers(id.c_str(), v, d)) { p.kind = Pads::KindOf(v); p.id = Pads::IdOf(v, d); } else { p.kind = id.find("Xbox") != std::string::npos || id.find("xinput") != std::string::npos || id.find("XInput") != std::string::npos ? PadKind::Xbox : PadKind::Other; p.id = p.name; }
        for (int k = 0; k < g.numButtons && k < 64; k++) p.buttons.push_back(g.digitalButton[k]); for (int k = 0; k < g.numAxes && k < 64; k++) p.axes.push_back((float)g.axis[k]);
        if (p.ready) { p.axes.resize(4); p.axes[1] *= -1; p.axes[3] *= -1; for (int k = 6; k < 8; k++) p.axes.push_back(k < g.numButtons ? (float)g.analogButton[k] : 0); } pads.push_back(p);
    }
    Pads::Report(std::move(pads), true);
}
static EM_BOOL OnMove(int, const EmscriptenMouseEvent* e, void*) { if (playing) Input::AddMouse((float)e->movementX, (float)e->movementY); if (controls) ImGui::GetIO().AddMousePosEvent((float)e->clientX, (float)e->clientY); return playing; }
static void SetPlaying(bool on) { playing = on; if (on) controls = false; if (!playing) for (int i = 0; i < (int)Key::Count; i++) Input::SetKey((Key)i, false); ShowState(playing, ""); }
static EM_BOOL OnLock(int, const EmscriptenPointerlockChangeEvent* e, void*) { unlocked = false; SetPlaying(e->isActive); return true; }
extern "C" EMSCRIPTEN_KEEPALIVE void PlayUnlocked(int on) { unlocked = on; SetPlaying(on); }

static double cost = 0;
static void Frame() {
    double cw, ch, now = emscripten_get_now(); float dt = last ? (float)((now - last) / 1000) : 1 / 60.0f; last = now; double ratio = std::min(emscripten_get_device_pixel_ratio(), 2.0);
    emscripten_get_element_css_size("#canvas", &cw, &ch); int w = std::max(16, (int)(cw * ratio)), h = std::max(16, (int)(ch * ratio)), ow, oh; emscripten_get_canvas_element_size("#canvas", &ow, &oh); if (ow != w || oh != h) emscripten_set_canvas_element_size("#canvas", w, h);
    ImGuiIO& io = ImGui::GetIO(); io.DisplaySize = ImVec2((float)cw, (float)ch); io.DisplayFramebufferScale = ImVec2((float)w / std::max((float)cw, 1.0f), (float)h / std::max((float)ch, 1.0f)); io.DeltaTime = std::max(dt, 0.0001f);
    ReadPads(); Input::NewFrame(nullptr); ImGui_ImplOpenGL3_NewFrame(); ImGui::NewFrame(); game->menu = !playing && game->scene.clock > 0.5f; game->Update(dt, playing);
    if (App::IsQuitting()) {      // a page cannot close itself, so it shows its start again
        App::Reset(); App::SetFullscreen(false); Net::Leave(game->scene); emscripten_exit_pointerlock(); unlocked = false; SetPlaying(false); game->Restart(); ShowStart();
    }
    if (RenderGame(game->renderer, game->target, game->scene, w, h)) Renderer::Copy(game->target.srv, 0, w, h, true);
    DrawHud(game->renderer, ImGui::GetBackgroundDrawList(), ImVec2(0, 0), io.DisplaySize, game->scene, playing); if (controls) { ControlsPage(controls); if (!controls) ShowState(0, ""); } ImGui::Render(); glBindFramebuffer(GL_FRAMEBUFFER, 0); ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData()); FinishBoards(game->renderer);
    cost += (emscripten_get_now() - now - cost) * 0.1;
}
double* FrameCost() { return &cost; }
int main() {
    EmscriptenWebGLContextAttributes a; emscripten_webgl_init_context_attributes(&a); a.majorVersion = 2; a.antialias = a.alpha = a.depth = a.stencil = false; a.powerPreference = EM_WEBGL_POWER_PREFERENCE_HIGH_PERFORMANCE;
    auto c = emscripten_webgl_create_context("#canvas", &a); if (c <= 0) { ShowState(0, "This browser does not support WebGL 2."); return 1; }
    emscripten_webgl_make_context_current(c); emscripten_webgl_enable_extension(c, "EXT_texture_filter_anisotropic"); std::string error; game = new Player; { char* j = (char*)EM_ASM_PTR({ return stringToNewUTF8(new URLSearchParams(location.search).get("join") || ""); }); char* n = (char*)EM_ASM_PTR({ return stringToNewUTF8(new URLSearchParams(location.search).get("name") || ""); }); game->join = j; game->name = n; free(j); free(n); } if (!game->Init("/game", error)) { ShowState(0, error.c_str()); return 1; }
    { char* k = KeptControls(); Actions::SetUserStore([](const std::string& t) { KeepControls(t.c_str()); }, k); free(k); k = KeptPads(); Pads::SetStore([](const std::string& t) { KeepPads(t.c_str()); }, k); free(k); }
    emscripten_set_wheel_callback("#canvas", nullptr, true, OnWheel); Audio::Open(); emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, OnKey); emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, OnKey);
    emscripten_set_mousedown_callback("#canvas", nullptr, true, OnButton); emscripten_set_mouseup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, OnButton); emscripten_set_mousemove_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, OnMove);
    emscripten_set_pointerlockchange_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, nullptr, true, OnLock); AskLayout(); ShowState(0, ""); emscripten_set_main_loop(Frame, 0, false); return 0;
}
