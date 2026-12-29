#include "Input.h"
#include "Pads.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#ifdef _WIN32
#include <windows.h>
#endif

namespace {
constexpr int kKeysCount = (int)Key::Count, kAxes = (int)Analog::Count;
struct Info { const char* name; int scan, vk; const char* label; };   // Windows: scan code for keys that go by position, else a virtual key
const Info kKeys[] = {
    { "A", 0x1E }, { "B", 0x30 }, { "C", 0x2E }, { "D", 0x20 }, { "E", 0x12 }, { "F", 0x21 }, { "G", 0x22 }, { "H", 0x23 }, { "I", 0x17 }, { "J", 0x24 }, { "K", 0x25 }, { "L", 0x26 }, { "M", 0x32 },
    { "N", 0x31 }, { "O", 0x18 }, { "P", 0x19 }, { "Q", 0x10 }, { "R", 0x13 }, { "S", 0x1F }, { "T", 0x14 }, { "U", 0x16 }, { "V", 0x2F }, { "W", 0x11 }, { "X", 0x2D }, { "Y", 0x15 }, { "Z", 0x2C },
    { "0", 0x0B }, { "1", 0x02 }, { "2", 0x03 }, { "3", 0x04 }, { "4", 0x05 }, { "5", 0x06 }, { "6", 0x07 }, { "7", 0x08 }, { "8", 0x09 }, { "9", 0x0A },
    { "F1", 0, 0x70 }, { "F2", 0, 0x71 }, { "F3", 0, 0x72 }, { "F4", 0, 0x73 }, { "F5", 0, 0x74 }, { "F6", 0, 0x75 }, { "F7", 0, 0x76 }, { "F8", 0, 0x77 }, { "F9", 0, 0x78 }, { "F10", 0, 0x79 }, { "F11", 0, 0x7A }, { "F12", 0, 0x7B },
    { "Space", 0, 0x20 }, { "Shift", 0, 0x10 }, { "Ctrl", 0, 0x11 }, { "Alt", 0, 0x12 }, { "Enter", 0, 0x0D }, { "Tab", 0, 0x09 }, { "Backspace", 0, 0x08 }, { "Insert", 0, 0x2D }, { "Delete", 0, 0x2E }, { "Home", 0, 0x24 }, { "End", 0, 0x23 },
    { "PageUp", 0, 0x21, "Page Up" }, { "PageDown", 0, 0x22, "Page Down" }, { "Up", 0, 0x26 }, { "Down", 0, 0x28 }, { "Left", 0, 0x25 }, { "Right", 0, 0x27 }, { "Comma", 0x33 }, { "Period", 0x34 },
    { "MouseLeft", 0, 0x01, "Left mouse" }, { "MouseRight", 0, 0x02, "Right mouse" }, { "MouseMiddle", 0, 0x04, "Middle mouse" }, { "MouseBack", 0, 0x05, "Mouse back" }, { "MouseForward", 0, 0x06, "Mouse forward" }, { "WheelUp", 0, 0, "Wheel up" }, { "WheelDown", 0, 0, "Wheel down" },
    { "PadA", 0, 0, "Pad A" }, { "PadB", 0, 0, "Pad B" }, { "PadX", 0, 0, "Pad X" }, { "PadY", 0, 0, "Pad Y" }, { "PadLB", 0, 0, "Pad LB" }, { "PadRB", 0, 0, "Pad RB" }, { "PadLT", 0, 0, "Pad LT" }, { "PadRT", 0, 0, "Pad RT" }, { "PadBack", 0, 0, "Pad Back" }, { "PadStart", 0, 0, "Pad Start" },
    { "PadLS", 0, 0, "Press left pad stick" }, { "PadRS", 0, 0, "Press right pad stick" }, { "PadUp", 0, 0, "Pad up" }, { "PadDown", 0, 0, "Pad down" }, { "PadLeft", 0, 0, "Pad left" }, { "PadRight", 0, 0, "Pad right" },
    { "VRA", 0, 0, "VR A" }, { "VRB", 0, 0, "VR B" }, { "VRX", 0, 0, "VR X" }, { "VRY", 0, 0, "VR Y" }, { "VRLeftStick", 0, 0, "Press left VR stick" }, { "VRRightStick", 0, 0, "Press right VR stick" },
    { "VRLeftTrigger", 0, 0, "Left VR trigger" }, { "VRRightTrigger", 0, 0, "Right VR trigger" }, { "VRLeftGrip", 0, 0, "Left VR grip" }, { "VRRightGrip", 0, 0, "Right VR grip" } };
static_assert(sizeof kKeys / sizeof *kKeys == (size_t)Key::Count, "one entry for each key");
const char* const kAxisNames[] = { "MouseX", "MouseY", "Wheel", "PadLeftX", "PadLeftY", "PadRightX", "PadRightY", "PadLeftTrigger", "PadRightTrigger", "VRLeftX", "VRLeftY", "VRRightX", "VRRightY" };
static_assert(sizeof kAxisNames / sizeof *kAxisNames == (size_t)Analog::Count, "one entry for each axis");

bool held[kKeysCount], tapped[kKeysCount], virt[kKeysCount], real[kKeysCount], wasReal[kKeysCount], now[kKeysCount], before[kKeysCount];
float axes[kAxes], shown[kAxes], wasShown[kAxes], virtAxes[kAxes]; float addX = 0, addY = 0, addWheel = 0;
bool captured = false, simulated = false; std::string sim, labels[kKeysCount]; float sx = 0, sy = 0; Device last = Device::Desk; PadKind pad = PadKind::Xbox;
bool Same(const char* a, const char* b) { for (; *a && *b; a++, b++) if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false; return *a == *b; }

#ifdef _WIN32
POINT anchor; bool skip = false;
int VirtualKey(Key k) { auto& i = kKeys[(int)k]; return i.scan ? (int)MapVirtualKeyW(i.scan, MAPVK_VSC_TO_VK) : i.vk; }
void Poll(void* hwnd) {
    const bool focus = GetForegroundWindow() == (HWND)hwnd;
    for (int i = 0; i < (int)Key::WheelUp; i++) held[i] = focus && (GetAsyncKeyState(VirtualKey((Key)i)) & 0x8000);
    Pads::Poll(hwnd, focus); if (!focus) addWheel = 0;
    if (!captured) return; if (!focus) { captured = false; return; }
    POINT p; GetCursorPos(&p); if (!skip) { addX = (float)(p.x - anchor.x); addY = (float)(p.y - anchor.y); } skip = false; SetCursorPos(anchor.x, anchor.y);
}
#else
void Poll(void*) {}
#endif
// Automated runs do not listen to the real devices.
void Pretend() {
    std::string plain; for (bool& h : held) h = false; for (float& a : axes) a = 0; addWheel = 0; addX = sx; addY = sy;
    for (size_t i = 0; i < sim.size(); i++) {
        if (sim[i] != '[') { plain += sim[i]; continue; } const size_t e = std::min(sim.find(']', i), sim.size()); std::string n = sim.substr(i + 1, e - i - 1); i = e;
        float v = 1; if (const size_t q = n.find('='); q != std::string::npos) { v = (float)atof(n.c_str() + q + 1); n.resize(q); }
        if (n == "PadKind") pad = (PadKind)std::clamp((int)v, 0, 3); else if (const Key k = Input::FromName(n.c_str()); k != Key::Count) held[(int)k] = v != 0;
        else if (const Analog a = Input::AnalogFromName(n.c_str()); a == Analog::Wheel) addWheel = v; else if (a == Analog::MouseX) addX = v; else if (a == Analog::MouseY) addY = v; else if (a != Analog::Count) axes[(int)a] = v;
    }
    for (int i = 0; i < kKeysCount; i++) if (!kKeys[i].name[1] && plain.find(kKeys[i].name[0]) != std::string::npos) held[i] = true;
    if (plain.find('_') != std::string::npos) held[(int)Key::Space] = true;
}
}

void Input::NewFrame(void* hwnd) {
    if (simulated) Pretend(); else Poll(hwnd);
    if (addWheel) { tapped[(int)(addWheel > 0 ? Key::WheelUp : Key::WheelDown)] = true; }
    axes[(int)Analog::MouseX] = addX; axes[(int)Analog::MouseY] = addY; axes[(int)Analog::Wheel] = addWheel; addX = addY = addWheel = 0;
    for (int i = 0; i < kKeysCount; i++) {
        before[i] = now[i]; wasReal[i] = real[i]; const Device d = DeviceOf((Key)i);
        real[i] = held[i] || tapped[i] || (d == Device::VR && virt[i]); now[i] = real[i] || virt[i]; tapped[i] = false; if (real[i] && !wasReal[i]) last = d;
    }
    for (int i = 0; i < kAxes; i++) { wasShown[i] = shown[i]; shown[i] = axes[i] + virtAxes[i]; if (std::fabs(shown[i]) > (Moves((Analog)i) ? 0 : 0.3f)) last = DeviceOf((Analog)i); }
}
float Input::DeadZone(float v) { const float a = std::fabs(v); return a < 0.15f ? 0.0f : (v < 0 ? -1.0f : 1.0f) * std::min((a - 0.15f) / 0.85f, 1.0f); }
void Input::ClearVirtual() { for (bool& v : virt) v = false; for (float& a : virtAxes) a = 0; }
void Input::SetVirtual(Key k, bool down) { virt[(int)k] = down; }
void Input::SetVirtual(Analog a, float v) { virtAxes[(int)a] = v; }
bool Input::Down(Key k) { return now[(int)k]; }
bool Input::Pressed(Key k) { return now[(int)k] && !before[(int)k]; }
bool Input::Held(Key k) { return real[(int)k]; }
bool Input::WasHeld(Key k) { return wasReal[(int)k]; }
Device Input::LastUsed() { return last; }
PadKind Input::PadInUse() { return pad; }
void Input::UsePad(PadKind k) { pad = k; }
const char* Input::Name(Key k) { return k < Key::Count ? kKeys[(int)k].name : ""; }
const char* Input::Name(Analog a) { return a < Analog::Count ? kAxisNames[(int)a] : ""; }
Device Input::DeviceOf(Key k) { return k >= Key::VRA ? Device::VR : k >= Key::PadA ? Device::Pad : Device::Desk; }
Device Input::DeviceOf(Analog a) { return a >= Analog::VRLeftX ? Device::VR : a >= Analog::PadLeftX ? Device::Pad : Device::Desk; }
Key Input::FromName(const char* n) { for (int i = 0; i < kKeysCount; i++) if (Same(n, kKeys[i].name)) return (Key)i; return Key::Count; }
Analog Input::AnalogFromName(const char* n) { for (int i = 0; i < kAxes; i++) if (Same(n, kAxisNames[i])) return (Analog)i; return Analog::Count; }
std::string Input::Label(Key k) {
    static const char* const sony[] = { "Cross", "Circle", "Square", "Triangle", "L1", "R1", "L2", "R2", "Create", "Options", "L3", "R3" }, *const nintendo[] = { "Pad B", "Pad A", "Pad Y", "Pad X", "Pad L", "Pad R", "Pad ZL", "Pad ZR", "Pad Minus", "Pad Plus" };
    if (const int n = (int)k - (int)Key::PadA; n >= 0) { if (pad == PadKind::PlayStation && n < 12) return sony[n]; if (pad == PadKind::Switch && n < 10) return nintendo[n]; }
    auto& i = kKeys[(int)k]; if (!labels[(int)k].empty()) return labels[(int)k];
#ifdef _WIN32
    if (i.scan) { const wchar_t c = (wchar_t)MapVirtualKeyW(VirtualKey(k), MAPVK_VK_TO_CHAR); return c > 32 && c < 127 ? std::string(1, (char)c) : "?"; }
#endif
    return i.label ? i.label : i.name;
}
float Input::Value(Analog a) {
#ifdef _WIN32
    if (a <= Analog::MouseY && !captured && !simulated) return 0;
#endif
    return shown[(int)a];
}
float Input::WasValue(Analog a) { return wasShown[(int)a]; }
void Input::MouseDelta(float& dx, float& dy) { dx = Value(Analog::MouseX); dy = Value(Analog::MouseY); }
void Input::CaptureMouse(bool on) {
#ifdef _WIN32
    if (on && !captured) { GetCursorPos(&anchor); skip = true; shown[(int)Analog::MouseX] = shown[(int)Analog::MouseY] = 0; }
#endif
    captured = on;
}
bool Input::MouseCaptured() { return captured; }
void Input::SetKey(Key k, bool down) { held[(int)k] = down; tapped[(int)k] |= down; }      // a short press between two frames counts too
void Input::SetAxis(Analog a, float v) { axes[(int)a] = v; }
void Input::AddMouse(float dx, float dy) { addX += dx; addY += dy; }
void Input::AddWheel(float n) { addWheel += n; }
void Input::SetLabel(Key k, const std::string& l) { labels[(int)k] = l; }
void Input::Simulate(const std::string& keys) { simulated = true; sim = keys; }
void Input::SimulateMouse(float dx, float dy) { simulated = true; sx = dx; sy = dy; }
