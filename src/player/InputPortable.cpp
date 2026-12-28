#include "../engine/Input.h"
#include <cstring>
#include <strings.h>

namespace {
const char* const kNames[(int)Key::Count] = { "W", "A", "S", "D", "Q", "E", "R", "Z", "X", "C", "F", "T", "G", "V", "B", "1", "2", "3", "4", "5", "Space", "Shift", "Ctrl", "Alt", "Enter", "Tab", "Up", "Down", "Left", "Right", "MouseLeft", "MouseRight" };
bool held[(int)Key::Count], tapped[(int)Key::Count], virt[(int)Key::Count], now[(int)Key::Count], before[(int)Key::Count], captured = false; float mx = 0, my = 0, nx = 0, ny = 0; std::string labels[(int)Key::Count]; Input::Sticks sticks;
}
void Input::NewFrame(void*) { for (int i = 0; i < (int)Key::Count; i++) { before[i] = now[i]; now[i] = held[i] || tapped[i] || virt[i]; tapped[i] = false; } mx = nx; my = ny; nx = ny = 0; }
bool Input::Down(Key k) { return now[(int)k]; }
bool Input::Pressed(Key k) { return now[(int)k] && !before[(int)k]; }
std::string Input::Label(Key k) { return labels[(int)k].empty() ? kNames[(int)k] : labels[(int)k]; }
Key Input::FromName(const char* n) { for (int i = 0; i < (int)Key::Count; i++) if (!strcasecmp(n, kNames[i])) return (Key)i; return Key::Count; }
void Input::CaptureMouse(bool on) { captured = on; }
bool Input::MouseCaptured() { return captured; }
void Input::MouseDelta(float& dx, float& dy) { dx = mx; dy = my; }
void Input::ClearVirtual() { for (bool& v : virt) v = false; sticks = {}; }
void Input::SetVirtual(Key k, bool down) { virt[(int)k] = down; }
void Input::SetSticks(const Sticks& s) { sticks = s; }
const Input::Sticks& Input::GetSticks() { return sticks; }
void Input::SetKey(Key k, bool down) { held[(int)k] = down; tapped[(int)k] |= down; }      // a short press between two frames counts too
void Input::AddMouse(float dx, float dy) { nx += dx; ny += dy; }
void Input::SetLabel(Key k, const std::string& l) { labels[(int)k] = l; }
void Input::Simulate(const std::string&) {}
void Input::SimulateMouse(float, float) {}
