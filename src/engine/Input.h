// Game input. Letter and digit keys are physical positions, so WASD-style layouts also work on AZERTY and others.
#pragma once
#include <string>

enum class Key { W, A, S, D, Q, E, R, Z, X, C, F, T, G, V, B, N1, N2, N3, N4, N5, Space, Shift, Ctrl, Alt, Enter, Tab, Up, Down, Left, Right, MouseLeft, MouseRight, Count };

namespace Input {
void NewFrame(void* hwnd);                 // call once per frame
bool Down(Key k);
bool Pressed(Key k);                       // went down this frame
std::string Label(Key k);                  // what is printed on that key in the current layout
Key FromName(const char* name);            // "W", "1", "Space", "MouseLeft"...; Key::Count if unknown
void CaptureMouse(bool on);                // hides the cursor position; movement arrives through MouseDelta
bool MouseCaptured();
void MouseDelta(float& dx, float& dy);
// What VR controllers hold down and where their sticks point, on top of keyboard and mouse. Set before NewFrame.
struct Sticks { float right = 0, forward = 0, ana = 0, turn = 0, turnW = 0; };
void ClearVirtual(); void SetVirtual(Key k, bool down); void SetSticks(const Sticks& s); const Sticks& GetSticks();
void SetKey(Key k, bool down); void AddMouse(float dx, float dy); void SetLabel(Key k, const std::string& label);   // games outside Windows report their input here
void Simulate(const std::string& keys);    // automated runs: hold these letters, '_' is Space
void SimulateMouse(float dx, float dy);
}
