// Game input: what keyboard, mouse, gamepad and VR controllers do right now. Games ask for actions instead, see Actions.h.
// Letter and digit keys are physical positions, so WASD-style layouts also work on AZERTY and others.
#pragma once
#include <string>
#include <vector>

enum class Key {
    A, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z, N0, N1, N2, N3, N4, N5, N6, N7, N8, N9,
    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12, Space, Shift, Ctrl, Alt, Enter, Tab, Backspace, Insert, Delete, Home, End, PageUp, PageDown, Up, Down, Left, Right, Comma, Period,
    MouseLeft, MouseRight, MouseMiddle, MouseBack, MouseForward, WheelUp, WheelDown,         // the wheel is "down" for one frame
    PadA, PadB, PadX, PadY, PadLB, PadRB, PadLT, PadRT, PadBack, PadStart, PadLS, PadRS, PadUp, PadDown, PadLeft, PadRight,     // LS, RS: pressing the sticks
    VRA, VRB, VRX, VRY, VRLeftStick, VRRightStick, VRLeftTrigger, VRRightTrigger, VRLeftGrip, VRRightGrip, Count
};
// Sticks and triggers have a position from -1 to 1. Mouse and wheel report how far they moved in this frame, in pixels and notches.
enum class Analog { MouseX, MouseY, Wheel, PadLeftX, PadLeftY, PadRightX, PadRightY, PadLeftTrigger, PadRightTrigger, VRLeftX, VRLeftY, VRRightX, VRRightY, Count };
enum class Device { Desk, Pad, VR };           // Desk: keyboard and mouse

enum class PadKind { Xbox, PlayStation, Switch, Other };     // what is printed on the buttons, see Pads.h

namespace Input {
void NewFrame(void* hwnd);                 // call once per frame
bool Down(Key k);                          // also true when a VR controller stands in for that key
bool Pressed(Key k);                       // went down this frame
bool Held(Key k); bool WasHeld(Key k);     // the key itself, now and in the frame before
float Value(Analog a); float WasValue(Analog a);
std::string Label(Key k);                  // what is printed on that key in the current layout
const char* Name(Key k); const char* Name(Analog a);
Key FromName(const char* name);            // "W", "1", "Space", "MouseLeft"...; Key::Count if unknown
Analog AnalogFromName(const char* name);
Device DeviceOf(Key k); Device DeviceOf(Analog a);
inline bool Moves(Analog a) { return a <= Analog::Wheel; }      // reports movement, not a position
Device LastUsed();                         // to show the right buttons on the screen
PadKind PadInUse(); void UsePad(PadKind k);
void CaptureMouse(bool on);                // hides the cursor position; movement arrives through MouseDelta
bool MouseCaptured();
void MouseDelta(float& dx, float& dy);
// What VR controllers hold down, on top of keyboard and mouse. Set before NewFrame.
void ClearVirtual(); void SetVirtual(Key k, bool down); void SetVirtual(Analog a, float value);
void AddWheel(float notches);
void SetKey(Key k, bool down); void SetAxis(Analog a, float value); void AddMouse(float dx, float dy); void SetLabel(Key k, const std::string& label);   // games outside Windows report their input here
float DeadZone(float v);                   // sticks do not rest exactly in the middle
void Simulate(const std::string& keys);    // automated runs: hold these letters, '_' is Space, "[PadA]" any key by its name, "[Wheel=1]" an axis
void SimulateMouse(float dx, float dy);
}
