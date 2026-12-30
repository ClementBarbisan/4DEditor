#include "Actions.h"
#include "Pads.h"
#include "Assets.h"
#include "Log.h"
#include "Scene.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#ifdef _WIN32
#include <filesystem>
#endif

namespace Actions {
bool Parse(const std::string& text, Binding& out) {
    Binding b; std::string s; for (char c : text) if (c != ' ') s += c;
    if (!s.empty() && (s[0] == '-' || s[0] == '+')) { if (s[0] == '-') b.scale = -1; s.erase(0, 1); }
    if (size_t p = s.find('*'); p != std::string::npos) { char* end; const float f = strtof(s.c_str() + p + 1, &end); if (*end || end == s.c_str() + p + 1 || !std::isfinite(f) || f == 0) return false; b.scale *= std::clamp(f, -100.0f, 100.0f); s.resize(p); }
    if (size_t p = s.find('+'); p != std::string::npos) { b.with = Input::FromName(s.substr(0, p).c_str()); if (b.with == Key::Count) return false; s.erase(0, p + 1); }
    b.key = Input::FromName(s.c_str()); if (b.key == Key::Count) b.axis = Input::AnalogFromName(s.c_str());
    if (b.key == Key::Count && b.axis == Analog::Count) return false; if (b.with != Key::Count && b.with == b.key) return false; out = b; return true;
}
std::string Text(const Binding& b) {
    std::string s = b.scale < 0 ? "-" : ""; if (b.with != Key::Count) s += std::string(Input::Name(b.with)) + "+"; s += b.key != Key::Count ? Input::Name(b.key) : Input::Name(b.axis);
    if (const float a = std::fabs(b.scale); a != 1) { char t[32]; snprintf(t, sizeof t, "*%g", a); s += t; } return s;
}
std::string Describe(const Binding& b, bool ways) {
    static const char* const both[] = { "mouse sideways", "mouse up/down", "mouse wheel", "left pad stick sideways", "left pad stick up/down", "right pad stick sideways", "right pad stick up/down", "left pad trigger", "right pad trigger", "left VR stick sideways", "left VR stick up/down", "right VR stick sideways", "right VR stick up/down" };
    std::string s = b.key != Key::Count ? Input::Label(b.key) : b.axis != Analog::Count ? both[(int)b.axis] : ""; if (ways && b.axis != Analog::Count && (b.scale < 0) != (b.axis == Analog::MouseY)) s += " (reversed)";
    if (b.with != Key::Count) s = Input::Label(b.with) + " + " + s; else if (b.key == Key::Count && !s.empty()) s[0] = (char)toupper(s[0]); return s;
}

Action* Map::Find(const std::string& n) { for (auto& a : actions) if (a.name == n) return &a; return nullptr; }
bool SameBindings(const Action& a, const Action& b) { if (a.bindings.size() != b.bindings.size()) return false; for (size_t i = 0; i < a.bindings.size(); i++) if (Text(a.bindings[i]) != Text(b.bindings[i])) return false; return true; }
bool GoodName(const Map& m, const std::string& n) {
    if (n.empty() || n.size() > 40 || n.front() == ' ' || n.back() == ' ' || Input::FromName(n.c_str()) != Key::Count || Input::AnalogFromName(n.c_str()) != Analog::Count) return false;
    for (unsigned char c : n) if (c < 32 || c == '"') return false; return !m.Find(n);
}
bool Map::Has(const char* action, const std::vector<std::string>& list) const {
    const Action* a = Find(action); if (!a) return false;
    for (auto& t : list) { Binding b; bool found = false; if (Parse(t, b)) for (auto& c : a->bindings) found |= c.Same(b); if (!found) return false; } return true;
}
void Map::Set(const char* action, const std::vector<std::string>& list, bool on) {
    Action* a = Find(action); if (!a) return;
    for (auto& t : list) { Binding b; if (!Parse(t, b)) continue; a->bindings.erase(std::remove_if(a->bindings.begin(), a->bindings.end(), [&](const Binding& c) { return c.Same(b); }), a->bindings.end()); if (on) a->bindings.push_back(b); }
}
static const char* const kModes[] = { "glide", "steps", "off" };
static Json SaveW(const WStyle& w) { Json j = Json::MakeObject(); j.Set("mode", kModes[std::clamp(w.mode, 0, 2)]); j.Set("step", w.step); j.Set("speed", w.speed); j.Set("drift", w.drift); return j; }
static Json SaveAction(const Action& a) { Json o = Json::MakeObject(), b = Json::MakeArray(); o.Set("name", a.name); if (!a.builtin) { o.Set("axis", a.axis); if (a.axis) { o.Set("plus", a.plus); o.Set("minus", a.minus); } } for (auto& x : a.bindings) b.arr.push_back(Text(x)); o.Set("bindings", std::move(b)); return o; }
static Json WithHold(Json j, const Action& a) { if (a.hold > 0) j.Set("hold", a.hold); return j; }      // players do not change it, so it is not part of their file
Json Map::Save() const { Json j = Json::MakeObject(), list = Json::MakeArray(); for (auto& a : actions) list.arr.push_back(WithHold(SaveAction(a), a)); j.Set("w", SaveW(w)); j.Set("actions", std::move(list)); return j; }
void Map::Load(const Json& j) {
    if (auto* f = j.Find("w")) {
        if (auto* m = f->Find("mode")) for (int i = 0; i < 3; i++) if (m->str == kModes[i]) w.mode = i;
        auto number = [&](const char* n, float& v, float lo, float hi) { if (auto* x = f->Find(n)) if (const float a = x->FloatOr(v); std::isfinite(a)) v = std::clamp(a, lo, hi); };
        number("step", w.step, 0.01f, 100); number("speed", w.speed, 0, 100); if (auto* d = f->Find("drift")) w.drift = d->BoolOr(w.drift);
    }
    if (auto* f = j.Find("actions")) for (auto& o : f->arr) {
        auto* n = o.Find("name"); if (!n) continue; Action* a = Find(n->str);
        if (!a) { if (!GoodName(*this, n->str) || actions.size() >= 500) continue; actions.push_back({}); a = &actions.back(); a->name = n->str; }
        if (!a->builtin) { if (auto* x = o.Find("axis")) a->axis = x->BoolOr(false); if (auto* x = o.Find("plus")) a->plus = x->StringOr("+"); if (auto* x = o.Find("minus")) a->minus = x->StringOr("-"); }
        if (auto* x = o.Find("hold")) if (const float h = x->FloatOr(0); std::isfinite(h)) a->hold = std::clamp(h, 0.0f, 60.0f);
        if (auto* b = o.Find("bindings")) { a->bindings.clear(); for (auto& t : b->arr) { Binding x; if (Parse(t.str, x)) a->bindings.push_back(x); else LOG_WARN("Input: \"%s\" of the action %s is not known and was left out.", t.str.c_str(), a->name.c_str()); } }
    }
}

const Map& Defaults() {
    static const Map map = [] {
        Map m; auto add = [&](const char* name, const char* plus, const char* minus, std::vector<const char*> list) { Action a; a.name = name; a.builtin = true; a.axis = *plus != 0; if (a.axis) { a.plus = plus; a.minus = minus; } for (auto* t : list) { Binding b; if (Parse(t, b)) a.bindings.push_back(b); } m.actions.push_back(a); };
        add(kMoveRight, "Right", "Left", { "D", "-A", "PadLeftX", "VRLeftX" });
        add(kMoveForward, "Forward", "Back", { "W", "-S", "PadLeftY", "VRLeftY" });
        add(kMoveW, "Ana", "Kata", { "E", "-Q", "PadRB", "-PadLB", "VRRightY" });
        add(kLookRight, "Right", "Left", { "MouseX", "PadRightX", "VRRightX" });
        add(kLookUp, "Up", "Down", { "-MouseY", "PadRightY" });
        add(kTurnW, "Ana", "Kata", { "MouseRight+MouseX", "PadLT+PadRightX", "VRX+VRRightX" });
        add(kJump, "", "", { "Space", "PadA", "VRA" });
        add(kRun, "", "", { "Shift", "PadLS", "VRLeftStick" });
        add(kThrow, "", "", { "MouseLeft", "PadRT", "VRRightTrigger" });
        add(kStraighten, "", "", { "R", "PadY", "VRB" });
        return m;
    }(); return map;
}
const std::vector<Choice>& WChoices() {
    static const std::vector<Choice> list = {
        { kMoveW, "Keys E and Q", { "E", "-Q" } }, { kMoveW, "Mouse wheel", { "Wheel" } },
        { kMoveW, "Hold the right mouse button and move the mouse up or down", { "-MouseRight+MouseY" } }, { kMoveW, "Hold the middle mouse button and move the mouse up or down", { "-MouseMiddle+MouseY" } },
        { kMoveW, "Gamepad: RB and LB", { "PadRB", "-PadLB" } }, { kMoveW, "Gamepad: up and down on the cross", { "PadUp", "-PadDown" } }, { kMoveW, "VR: right stick up and down", { "VRRightY" } },
        { kTurnW, "Hold the right mouse button and move the mouse sideways", { "MouseRight+MouseX" } }, { kTurnW, "Hold the middle mouse button and move the mouse sideways", { "MouseMiddle+MouseX" } },
        { kTurnW, "Gamepad: hold LT and use the right stick", { "PadLT+PadRightX" } }, { kTurnW, "VR: hold X and use the right stick", { "VRX+VRRightX" } } };
    return list;
}

static Map s_project = Defaults(), s_current = Defaults(); static std::string s_userFile, s_user; static void (*s_store)(const std::string&) = nullptr;
const Map& Project() { return s_project; }
Map& Current() { return s_current; }
void Restore() {
    s_current = s_project; Json j; std::string e; if (s_user.empty() || !Json::Parse(s_user, j, e)) return;
    Map m = s_current; m.Load(j); if (m.actions.size() > s_current.actions.size()) m.actions.resize(s_current.actions.size()); s_current = m;      // actions that the game no longer has are dropped
}
void SetProject(const Map& m) { s_project = m; Restore(); }
static std::string ProjectFile() { return Assets::Root() + "/input.json"; }
void LoadProject() {
    Map m = Defaults(); std::string text, e; Json j;
    if (ReadTextFile(ProjectFile(), text)) { if (Json::Parse(text, j, e)) m.Load(j); else LOG_ERROR("input.json is damaged, the default controls are used: %s", e.c_str()); }
    SetProject(m);
}
bool SaveProject(const Map& m) { SetProject(m); if (WriteTextFile(ProjectFile(), m.Save().Dump())) return true; LOG_ERROR("Could not save %s", ProjectFile().c_str()); return false; }
void SetUserFile(const std::string& path) { s_userFile = path; s_store = nullptr; s_user.clear(); if (!path.empty()) ReadTextFile(path, s_user); Restore(); }
void SetUserStore(void (*save)(const std::string&), const std::string& text) { s_store = save; s_userFile.clear(); s_user = text; Restore(); }
void SaveUser() {
    if (!s_store && s_userFile.empty()) return;
    Json j = Json::MakeObject(), list = Json::MakeArray(); for (auto& a : s_current.actions) if (auto* p = s_project.Find(a.name); p && !SameBindings(*p, a)) list.arr.push_back(SaveAction(a));       // only what differs, so that a new version of the game can bring new controls
    if (SaveW(s_current.w).Dump() != SaveW(s_project.w).Dump()) j.Set("w", SaveW(s_current.w)); j.Set("actions", std::move(list)); const std::string text = j.Dump(); if (text == s_user) return; s_user = text; if (s_store) { s_store(text); return; }
#ifdef _WIN32
    std::error_code ec; std::filesystem::create_directories(std::filesystem::u8path(s_userFile).parent_path(), ec);
#endif
    if (!WriteTextFile(s_userFile, text)) LOG_WARN("The controls could not be saved in %s", s_userFile.c_str());
}
std::string UserFile(const std::string& game) {
#ifdef _WIN32
    size_t n = 0; wchar_t* w = nullptr; _wdupenv_s(&w, &n, L"LOCALAPPDATA"); if (!w) return ""; std::string r = std::filesystem::path(w).generic_u8string() + "/4DSpace Games/"; free(w);
    for (char c : game) r += strchr("\\/:*?\"<>|", c) || (unsigned char)c < 32 ? '_' : c; while (!r.empty() && (r.back() == '.' || r.back() == ' ')) r.back() = '_'; return r + "/controls.json";
#else
    (void)game; return "";
#endif
}

// "Wheel" pauses while "Shift+Wheel" is in use, so that one control can do two things.
static bool Active(const Binding& b) {
    if (b.with != Key::Count) return Input::Held(b.with);
    for (auto& a : s_current.actions) for (auto& o : a.bindings) if (o.with != Key::Count && o.key == b.key && o.axis == b.axis && Input::Held(o.with)) return false; return true;
}
static Amount Sum(const std::string& action, int only) {
    Amount r; const Action* a = s_current.Find(action); if (!a) return r;
    for (auto& b : a->bindings) {
        if ((only >= 0 && b.On() != (Device)only) || !Active(b)) continue;
        if (b.key == Key::WheelUp || b.key == Key::WheelDown) r.moved += Input::Held(b.key) ? b.scale : 0; else if (b.key != Key::Count) r.held += Input::Held(b.key) ? b.scale : 0;
        else if (Input::Moves(b.axis)) r.moved += Input::Value(b.axis) * b.scale * (b.axis == Analog::Wheel ? 1 : 0.01f); else r.held += Input::Value(b.axis) * b.scale;
    }
    r.held = std::clamp(r.held, -1.0f, 1.0f); return r;
}
Amount Value(const std::string& a) { return Sum(a, -1); }
Amount Value(const std::string& a, Device d) { return Sum(a, (int)d); }
bool Exists(const std::string& n) { return s_current.Find(n) != nullptr; }
static bool On(const Binding& b, bool axisAction, bool before) {
    if (b.key != Key::Count) return before ? Input::WasHeld(b.key) : Input::Held(b.key);
    if (Input::Moves(b.axis) && before) return false; const float v = (before ? Input::WasValue(b.axis) : Input::Value(b.axis)) * (b.scale < 0 ? -1 : 1), least = Input::Moves(b.axis) ? 0 : 0.5f; return axisAction ? std::fabs(v) > least : v > least;
}
bool Down(const std::string& n) { if (auto* a = s_current.Find(n)) for (auto& b : a->bindings) if (On(b, a->axis, false) && Active(b)) return true; return false; }
bool Pressed(const std::string& n) { if (auto* a = s_current.Find(n)) for (auto& b : a->bindings) if (On(b, a->axis, false) && !On(b, a->axis, true) && Active(b)) return true; return false; }

std::string Hint(const std::string& n, Device d) {
    const Action* a = s_current.Find(n); if (!a) return ""; std::vector<std::string> parts; std::string plus, minus;
    for (auto& b : a->bindings) if (b.On() == d) { if (a->axis && b.key != Key::Count && b.with == Key::Count) { auto& s = b.scale < 0 ? minus : plus; if (s.empty()) s = Input::Label(b.key); } else parts.push_back(Describe(b, false)); }
    if (!plus.empty() || !minus.empty()) parts.insert(parts.begin(), minus.empty() ? plus : plus.empty() ? minus : minus + "/" + plus);
    std::string r; for (size_t i = 0; i < parts.size() && i < 3; i++) r += (i ? " or " : "") + parts[i]; return r;
}
std::string Listen(bool axis) {
    for (int i = 0; i < (int)Analog::Count; i++) {
        const Analog x = (Analog)i; if (x <= Analog::MouseY || (!axis && (x == Analog::Wheel || x == Analog::PadLeftTrigger || x == Analog::PadRightTrigger))) continue;      // for a button these count as keys, below
        const float v = Input::Value(x), was = Input::WasValue(x); if (Input::Moves(x) ? v != 0 : std::fabs(v) > 0.6f && std::fabs(was) <= 0.6f) return std::string(v < 0 ? "-" : "") + Input::Name(x);
    }
    for (int i = 0; i < (int)Key::Count; i++) { const Key k = (Key)i; if (axis && (k == Key::WheelUp || k == Key::WheelDown || k == Key::PadLT || k == Key::PadRT)) continue; if (Input::Held(k) && !Input::WasHeld(k)) return Input::Name(k); }
    return "";
}
void WMove::Read(float& glide, float& steps) {
    const WStyle& w = s_current.w; glide = steps = 0; if (w.mode == WStyle::Off) { last = 0; return; }
    const Amount a = Value(kMoveW); steps = a.moved; const int now = a.held > 0.5f ? 1 : a.held < -0.5f ? -1 : 0;
    if (w.mode == WStyle::Glide) glide = a.held * w.speed; else if (now && now != last) steps += now; last = now;
}
// What an action is doing now, and the binding behind it.
struct Reading { bool on = false, moving = false; float value = 0; const Binding* from = nullptr; };
static Reading ReadNow(const Action& a, bool was) {
    Reading r; float most = 0;
    for (auto& b : a.bindings) {
        if (!Active(b)) continue; const bool wheel = b.key == Key::WheelUp || b.key == Key::WheelDown, moves = wheel || (b.key == Key::Count && Input::Moves(b.axis)); float v = b.key != Key::Count ? (Input::Held(b.key) ? b.scale : 0) : Input::Value(b.axis) * b.scale * (moves && b.axis != Analog::Wheel ? 0.01f : 1);
        if (!a.axis) { if (!On(b, false, false)) continue; v = std::fabs(v); r.on = true; r.value = std::max(r.value, v); } else r.value += v; if (std::fabs(v) > most) { most = std::fabs(v); r.from = &b; r.moving = moves; }
    }
    if (!r.moving) r.value = std::clamp(r.value, -1.0f, 1.0f); if (a.axis) r.on = r.moving ? r.value != 0 : std::fabs(r.value) > (was ? 0.02f : 0.1f); return r;
}
}

const char* InputEvent::Name(Phase p) { static const char* const n[] = { "start", "progress", "complete", "cancel" }; return n[p]; }
Json InputEvent::Table() const {
    Json m = Json::MakeObject(), j = Json::MakeObject(); m.Set("action", action); m.Set("phase", Name(phase)); m.Set("value", value); m.Set("time", time); m.Set("progress", progress); m.Set("device", device); if (!controller.empty()) m.Set("controller", controller); j.Set("m", std::move(m)); return j;
}
std::vector<InputEvent> InputTracker::Step(float dt, bool input) {
    std::vector<InputEvent> out;
    for (auto& a : Actions::Current().actions) {
        auto it = std::find_if(states.begin(), states.end(), [&](auto& s) { return s.action == a.name; }); if (it == states.end()) { State n; n.action = a.name; n.wait = true; states.push_back(n); it = states.end() - 1; } State& s = *it;
        Actions::Reading r = Actions::ReadNow(a, s.on); if (!input) { s.wait = true; r = {}; } else if (s.wait) { if (!r.on || Actions::Pressed(a.name)) s.wait = false; else r = {}; }
        auto tell = [&](InputEvent::Phase p) { InputEvent e; e.action = a.name; e.phase = p; e.value = r.value; e.time = s.time; e.progress = a.hold > 0 ? std::min(s.time / a.hold, 1.0f) : 0; e.device = s.device; e.controller = s.controller; out.push_back(e); };
        if (r.on) {
            const auto& b = *r.from; const Device d = b.On(); s.device = d == Device::VR ? "vr" : d == Device::Pad ? "gamepad" : b.key != Key::Count && b.key < Key::MouseLeft ? "keyboard" : "mouse"; s.controller = d == Device::Pad ? Pads::KindName(Input::PadInUse()) : ""; s.quiet = 0; s.moving = r.moving;
            if (!s.on) { s.on = true; s.done = false; s.time = 0; tell(InputEvent::Start); continue; }
            s.time += dt; if (!s.done) tell(InputEvent::Progress); if (a.hold > 0 && !s.done && s.time >= a.hold) { s.done = true; tell(InputEvent::Complete); }
        } else if (s.on) {
            s.time += dt; s.quiet += dt; if (input && s.moving && s.quiet < 0.15f) continue;      // wheel and mouse stop for a moment between two movements
            s.on = false; r.value = 0; if (!s.done) tell(InputEvent::Cancel);
        }
    }
    return out;
}
