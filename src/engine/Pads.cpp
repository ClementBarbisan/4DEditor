#include "Pads.h"
#include "Assets.h"
#include "Json.h"
#include "Log.h"
#include "Scene.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#ifdef _WIN32
#include <filesystem>
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>
#include <xinput.h>
#pragma comment(lib, "dinput8.lib")
#pragma comment(lib, "dxguid.lib")
#endif

namespace {
std::vector<Pad> s_pads; std::map<std::string, PadLayout> s_own; void (*s_store)(const std::string&) = nullptr; bool s_loaded = false;
void Load(const std::string& text) {
    Json j; std::string e; if (text.empty()) return; if (!Json::Parse(text, j, e)) { LOG_WARN("The controller layouts are damaged and were left out: %s", e.c_str()); return; }
    for (auto& kv : j.obj) { PadLayout l; bool good = kv.second.arr.size() == l.size(); for (size_t i = 0; good && i < l.size(); i++) { l[i] = kv.second.arr[i].str; good = Pads::GoodSource(l[i]); } if (good) s_own[kv.first] = l; }
}
#ifdef _WIN32
std::string LayoutFile() { size_t n = 0; wchar_t* w = nullptr; _wdupenv_s(&w, &n, L"LOCALAPPDATA"); if (!w) return ""; std::string r = std::filesystem::path(w).generic_u8string() + "/4DSpace Games/controllers.json"; free(w); return r; }
#endif
void Need() {
    if (s_loaded) return; s_loaded = true;
#ifdef _WIN32
    std::string t; if (!s_store && ReadTextFile(LayoutFile(), t)) Load(t);
#endif
}
struct Parsed { char type = 0; int index = 0; float rest = 0, end = 1; };
bool Parse(const std::string& s, Parsed& p) {
    if (s.empty()) return true; int used = 0; p.type = s[0];
    if (p.type == 'a') return sscanf(s.c_str(), "a%d:%f:%f%n", &p.index, &p.rest, &p.end, &used) == 3 && used == (int)s.size() && p.index >= 0 && p.index < 64 && std::isfinite(p.rest) && std::isfinite(p.end) && std::fabs(p.rest - p.end) > 0.1f;
    return (p.type == 'b' || p.type == 'h') && sscanf(s.c_str() + 1, "%d%n", &p.index, &used) == 1 && used + 1 == (int)s.size() && p.index >= 0 && p.index < 360;
}
}

namespace Pads {
PadKind KindOf(unsigned v) { return v == 0x054C ? PadKind::PlayStation : v == 0x057E ? PadKind::Switch : v == 0x045E ? PadKind::Xbox : PadKind::Other; }
const char* KindName(PadKind k) { return k == PadKind::Xbox ? "Xbox" : k == PadKind::PlayStation ? "PlayStation" : k == PadKind::Switch ? "Switch" : "other"; }
std::string IdOf(unsigned v, unsigned p) { char b[16]; snprintf(b, sizeof b, "%04x:%04x", v & 0xFFFF, p & 0xFFFF); return b; }
const PadLayout& Standard(PadKind k) {         // axes: X, Y, Z, turned X, turned Y, turned Z, two sliders
    static const PadLayout ps = { "b1", "b2", "b0", "b3", "b4", "b5", "", "", "b8", "b9", "b10", "b11", "h0", "h180", "h270", "h90", "a0:0:1", "a1:0:-1", "a2:0:1", "a5:0:-1", "a3:-1:1", "a4:-1:1" };
    static const PadLayout nintendo = { "b0", "b1", "b2", "b3", "b4", "b5", "", "", "b8", "b9", "b10", "b11", "h0", "h180", "h270", "h90", "a0:0:1", "a1:0:-1", "a3:0:1", "a4:0:-1", "b6", "b7" };
    static const PadLayout other = [] { PadLayout l = ps; l[20] = "b6"; l[21] = "b7"; return l; }(); return k == PadKind::PlayStation ? ps : k == PadKind::Switch ? nintendo : other;
}
bool HasOwnLayout(const std::string& id) { Need(); return s_own.count(id) != 0; }
const PadLayout& LayoutOf(const Pad& p) { Need(); auto it = s_own.find(p.id); return it != s_own.end() ? it->second : Standard(p.kind); }
bool GoodSource(const std::string& s) { Parsed p; return Parse(s, p); }
float Source(const Pad& p, const std::string& s) {
    Parsed q; if (s.empty() || !Parse(s, q)) return 0;
    if (q.type == 'b') return q.index < (int)p.buttons.size() && p.buttons[q.index] ? 1.0f : 0.0f;
    if (q.type == 'h') { if (p.hat < 0) return 0; const int d = std::abs((p.hat - q.index + 540) % 360 - 180); return d <= 50 ? 1.0f : 0.0f; }       // the cross can be between two directions
    if (q.index >= (int)p.axes.size()) return 0; const float v = p.axes[q.index]; if (v == 0 && std::fabs(q.rest) > 0.5f) return 0;     // a trigger that has not reported anything yet
    return std::clamp((v - q.rest) / (q.end - q.rest), -1.0f, 1.0f);
}
PadState Read(const Pad& p, const PadLayout& l) {
    PadState r;
    if (p.ready) { for (int i = 0; i < 16 && i < (int)p.buttons.size(); i++) r.keys[i] = p.buttons[i]; for (int i = 0; i < 6 && i < (int)p.axes.size(); i++) r.axes[i] = p.axes[i]; }
    else { for (int i = 0; i < 16; i++) r.keys[i] = Source(p, l[i]) > 0.5f; for (int i = 0; i < 6; i++) r.axes[i] = Source(p, l[16 + i]); }
    for (int i = 0; i < 6; i++) r.axes[i] = i < 4 ? Input::DeadZone(r.axes[i]) : std::max(Input::DeadZone(r.axes[i]), 0.0f); r.keys[kLT] = r.axes[4] > 0.4f; r.keys[kRT] = r.axes[5] > 0.4f; return r;
}
const std::vector<Pad>& Connected() { return s_pads; }
void Report(std::vector<Pad> pads, bool listen) {
    s_pads = std::move(pads); PadState all; bool known = false; const PadKind before = Input::PadInUse();
    for (auto& p : s_pads) {
        p.state = listen ? Read(p, LayoutOf(p)) : PadState(); bool used = false; known |= p.kind == before;
        for (int i = 0; i < 16; i++) { all.keys[i] |= p.state.keys[i]; used |= p.state.keys[i]; }
        for (int i = 0; i < 6; i++) { const float v = p.state.axes[i]; if (std::fabs(v) > std::fabs(all.axes[i])) all.axes[i] = v; used |= std::fabs(v) > 0.3f; }
        if (used) { Input::UsePad(p.kind); known = true; }
    }
    if (!known && !s_pads.empty()) Input::UsePad(s_pads[0].kind);
    for (int i = 0; i < 16; i++) Input::SetKey((Key)((int)Key::PadA + i), all.keys[i]); for (int i = 0; i < 6; i++) Input::SetAxis((Analog)((int)Analog::PadLeftX + i), all.axes[i]);
}
std::string Moved(const Pad& a, const Pad& b, bool axis) {
    float most = 0.6f; std::string r;         // axes first: many triggers report both, and the axis says more
    for (size_t i = 0; i < b.axes.size() && i < a.axes.size(); i++) { const float d = b.axes[i] - a.axes[i]; if (std::fabs(d) <= most) continue; most = std::fabs(d); char t[48]; snprintf(t, sizeof t, "a%d:%d:%d", (int)i, a.axes[i] < -0.6f ? -1 : a.axes[i] > 0.6f ? 1 : 0, d > 0 ? 1 : -1); r = t; }
    if (axis && !r.empty()) return r;
    for (size_t i = 0; i < b.buttons.size(); i++) if (b.buttons[i] && !(i < a.buttons.size() && a.buttons[i])) return "b" + std::to_string(i);
    if (b.hat >= 0 && b.hat != a.hat && b.hat % 90 == 0) return "h" + std::to_string(b.hat); return r;
}
void SetStore(void (*save)(const std::string&), const std::string& text) { s_store = save; s_loaded = true; Load(text); }
void SetLayout(const std::string& id, const PadLayout* l) {
    Need(); if (l) s_own[id] = *l; else s_own.erase(id); Json j = Json::MakeObject(); for (auto& kv : s_own) { Json a = Json::MakeArray(); for (auto& s : kv.second) a.arr.push_back(s); j.Set(kv.first, std::move(a)); }
    if (s_store) { s_store(j.Dump()); return; }
#ifdef _WIN32
    const std::string f = LayoutFile(); std::error_code ec; std::filesystem::create_directories(std::filesystem::u8path(f).parent_path(), ec); if (f.empty() || !WriteTextFile(f, j.Dump())) LOG_WARN("The controller layout could not be saved in %s", f.c_str());
#endif
}

#ifdef _WIN32
struct Device8 { IDirectInputDevice8W* d; Pad pad; std::array<bool, 8> seen{}; };
static std::vector<Device8> s_devices;
static void FindDevices(HWND window) {
    static IDirectInput8W* di = nullptr; static bool failed = false; if (failed) return;
    if (!di && FAILED(DirectInput8Create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8W, (void**)&di, nullptr))) { failed = true; LOG_WARN("Only Xbox-compatible controllers can be used: DirectInput did not start."); return; }
    for (auto& d : s_devices) { d.d->Unacquire(); d.d->Release(); } s_devices.clear(); struct Context { IDirectInput8W* di; HWND w; } c{ di, window };
    di->EnumDevices(DI8DEVCLASS_GAMECTRL, [](const DIDEVICEINSTANCEW* i, void* p) -> BOOL {
        auto& c = *(Context*)p; if (s_devices.size() >= 8) return DIENUM_STOP; IDirectInputDevice8W* d = nullptr; if (FAILED(c.di->CreateDevice(i->guidInstance, &d, nullptr))) return DIENUM_CONTINUE;
        DIPROPGUIDANDPATH path{}; path.diph = { sizeof path, sizeof path.diph, 0, DIPH_DEVICE }; std::wstring w; if (SUCCEEDED(d->GetProperty(DIPROP_GUIDANDPATH, &path.diph))) w = path.wszPath; for (auto& x : w) x = (wchar_t)towlower(x);
        DIPROPRANGE range{}; range.diph = { sizeof range, sizeof range.diph, 0, DIPH_DEVICE }; range.lMin = -10000; range.lMax = 10000;
        if (w.find(L"ig_") != std::wstring::npos || FAILED(d->SetDataFormat(&c_dfDIJoystick2)) || FAILED(d->SetCooperativeLevel(c.w, DISCL_BACKGROUND | DISCL_NONEXCLUSIVE))) { d->Release(); return DIENUM_CONTINUE; }      // "ig_": Xbox-compatible, XInput has it
        d->SetProperty(DIPROP_RANGE, &range.diph); Device8 n{ d, {} }; n.pad.kind = KindOf(LOWORD(i->guidProduct.Data1)); if (n.pad.kind == PadKind::Xbox) n.pad.kind = PadKind::Other; n.pad.id = IdOf(LOWORD(i->guidProduct.Data1), HIWORD(i->guidProduct.Data1)); n.pad.name = std::filesystem::path(i->tszProductName).u8string(); s_devices.push_back(n); return DIENUM_CONTINUE;
    }, &c, DIEDFL_ATTACHEDONLY);
}
static void PollXbox(std::vector<Pad>& out) {
    using Get = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
    static const Get get = [] { HMODULE m = LoadLibraryExW(L"xinput1_4.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); return m ? (Get)(void*)GetProcAddress(m, "XInputGetState") : nullptr; }();
    static const WORD bits[16] = { XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y, XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER, 0, 0, XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_START, XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB, XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_RIGHT };
    static ULONGLONG next[4] = {};             // asking for a pad that is not there takes long, so only now and then
    for (DWORD i = 0; get && i < 4; i++) {
        const ULONGLONG t = GetTickCount64(); if (t < next[i]) continue; XINPUT_STATE s{}; if (get(i, &s) != ERROR_SUCCESS) { next[i] = t + 2000 + i * 250; continue; }
        auto& g = s.Gamepad; Pad p; p.id = "xbox"; p.name = "Xbox-compatible controller " + std::to_string(i + 1); p.kind = PadKind::Xbox; p.ready = true; for (WORD b : bits) p.buttons.push_back((g.wButtons & b) != 0);
        p.axes = { g.sThumbLX / 32767.0f, g.sThumbLY / 32767.0f, g.sThumbRX / 32767.0f, g.sThumbRY / 32767.0f, g.bLeftTrigger / 255.0f, g.bRightTrigger / 255.0f }; out.push_back(p);
    }
}
void Poll(void* window, bool focus) {
    std::vector<Pad> pads; PollXbox(pads);
    static ULONGLONG check = 0; static size_t last = 0; if (const ULONGLONG t = GetTickCount64(); window && t >= check) {      // looking for devices is slow, so only when Windows has a different list of them
        check = t + 1000; UINT n = 0; GetRawInputDeviceList(nullptr, &n, sizeof(RAWINPUTDEVICELIST)); std::vector<RAWINPUTDEVICELIST> list(n); n = GetRawInputDeviceList(list.data(), &n, sizeof(RAWINPUTDEVICELIST)); size_t h = 1;
        if (n != (UINT)-1) { bool any = false; for (UINT i = 0; i < n && i < list.size(); i++) if (list[i].dwType == RIM_TYPEHID) { h = h * 31 + (size_t)list[i].hDevice; any = true; } if (h != last) { last = h; if (any || !s_devices.empty()) FindDevices((HWND)window); } }
    }
    for (auto& d : s_devices) {
        DIJOYSTATE2 s{}; if (FAILED(d.d->Poll())) { d.d->Acquire(); d.d->Poll(); } if (FAILED(d.d->GetDeviceState(sizeof s, &s))) { d.pad.buttons.clear(); d.pad.axes.clear(); d.pad.hat = -1; pads.push_back(d.pad); continue; }
        const LONG a[8] = { s.lX, s.lY, s.lZ, s.lRx, s.lRy, s.lRz, s.rglSlider[0], s.rglSlider[1] }; d.pad.axes.resize(8); for (int i = 0; i < 8; i++) { const float v = std::clamp(a[i] / 10000.0f, -1.0f, 1.0f); d.seen[i] |= std::fabs(v) < 0.25f; d.pad.axes[i] = v; }
        d.pad.buttons.resize(32); for (int i = 0; i < 32; i++) d.pad.buttons[i] = (s.rgbButtons[i] & 0x80) != 0; d.pad.hat = LOWORD(s.rgdwPOV[0]) == 0xFFFF ? -1 : (int)(s.rgdwPOV[0] / 100) % 360;
        Pad p = d.pad; if (p.kind == PadKind::Other && !HasOwnLayout(p.id)) for (int i = 0; i < 8; i++) if (!d.seen[i]) p.axes[i] = 0;      // unknown devices may have something else there that never rests in the middle
        pads.push_back(p);
    }
    Report(std::move(pads), focus);
}
#else
void Poll(void*, bool) {}
#endif
}
