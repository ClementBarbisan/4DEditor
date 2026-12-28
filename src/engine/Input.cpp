#include "Input.h"
#include <windows.h>

namespace {
bool virt[(int)Key::Count]; Input::Sticks sticks;
bool now[(int)Key::Count], before[(int)Key::Count], captured = false, skip = false, simulated = false;
POINT anchor; float mx = 0, my = 0, sx = 0, sy = 0; std::string sim;
struct Info { const char* name; int scan, vk; };   // scan code for keys that go by position, else a virtual key
const Info kKeys[(int)Key::Count] = {
    { "W", 0x11 }, { "A", 0x1E }, { "S", 0x1F }, { "D", 0x20 }, { "Q", 0x10 }, { "E", 0x12 }, { "R", 0x13 }, { "Z", 0x2C }, { "X", 0x2D }, { "C", 0x2E }, { "F", 0x21 },
    { "T", 0x14 }, { "G", 0x22 }, { "V", 0x2F }, { "B", 0x30 }, { "1", 0x02 }, { "2", 0x03 }, { "3", 0x04 }, { "4", 0x05 }, { "5", 0x06 },
    { "Space", 0, VK_SPACE }, { "Shift", 0, VK_SHIFT }, { "Ctrl", 0, VK_CONTROL }, { "Alt", 0, VK_MENU }, { "Enter", 0, VK_RETURN }, { "Tab", 0, VK_TAB },
    { "Up", 0, VK_UP }, { "Down", 0, VK_DOWN }, { "Left", 0, VK_LEFT }, { "Right", 0, VK_RIGHT }, { "MouseLeft", 0, VK_LBUTTON }, { "MouseRight", 0, VK_RBUTTON } };
int VirtualKey(Key k) { auto& i = kKeys[(int)k]; return i.scan ? (int)MapVirtualKeyW(i.scan, MAPVK_VSC_TO_VK) : i.vk; }
}

void Input::NewFrame(void* hwnd) {
    bool focus = GetForegroundWindow() == (HWND)hwnd;
    for (int i = 0; i < (int)Key::Count; i++) {
        before[i] = now[i];
        now[i] = focus && !simulated && (GetAsyncKeyState(VirtualKey((Key)i)) & 0x8000);
        if (simulated) now[i] = kKeys[i].scan ? sim.find(kKeys[i].name[0]) != std::string::npos : (Key)i == Key::Space && sim.find('_') != std::string::npos;
        now[i] |= virt[i];
    }
    mx = sx; my = sy;
    if (captured && !simulated) {
        if (!focus) { captured = false; return; }
        POINT p; GetCursorPos(&p);
        if (!skip) { mx = (float)(p.x - anchor.x); my = (float)(p.y - anchor.y); }
        skip = false;
        SetCursorPos(anchor.x, anchor.y);
    }
}
void Input::ClearVirtual() { for (bool& v : virt) v = false; sticks = {}; }
void Input::SetVirtual(Key k, bool down) { virt[(int)k] = down; }
void Input::SetSticks(const Sticks& s) { sticks = s; }
const Input::Sticks& Input::GetSticks() { return sticks; }
bool Input::Down(Key k) { return now[(int)k]; }
bool Input::Pressed(Key k) { return now[(int)k] && !before[(int)k]; }
std::string Input::Label(Key k) {
    auto& i = kKeys[(int)k];
    if (!i.scan) return i.name;
    wchar_t c = (wchar_t)MapVirtualKeyW(VirtualKey(k), MAPVK_VK_TO_CHAR);
    return c > 32 && c < 127 ? std::string(1, (char)c) : "?";
}
Key Input::FromName(const char* n) { for (int i = 0; i < (int)Key::Count; i++) if (!_stricmp(n, kKeys[i].name)) return (Key)i; return Key::Count; }
void Input::CaptureMouse(bool on) {
    if (on && !captured) { GetCursorPos(&anchor); skip = true; mx = my = 0; }
    captured = on;
}
bool Input::MouseCaptured() { return captured; }
void Input::MouseDelta(float& dx, float& dy) { dx = captured || simulated ? mx : 0; dy = captured || simulated ? my : 0; }
void Input::SetKey(Key, bool) {}
void Input::AddMouse(float, float) {}
void Input::SetLabel(Key, const std::string&) {}
void Input::Simulate(const std::string& keys) { simulated = true; sim = keys; }
void Input::SimulateMouse(float dx, float dy) { simulated = true; sx = dx; sy = dy; }
