// Gamepads of every kind, brought into one order: the places of an Xbox controller. PadA is always the lowest of the four buttons, whatever is printed on it.
// Xbox-compatible pads and those that a browser knows arrive in that order. For all others there is a layout, which people can also set up themselves.
#pragma once
#include "Input.h"
#include <array>

struct PadState { bool keys[16] = {}; float axes[6] = {}; };            // Key::PadA to PadRight, Analog::PadLeftX to PadRightTrigger
// Where each of them comes from: "b1" a button, "h90" the cross to the right, "a3:-1:1" an axis from its resting place to its end, "" nothing.
using PadLayout = std::array<std::string, 22>;
struct Pad {
    std::string id, name; PadKind kind = PadKind::Other; bool ready = false;     // ready: buttons and axes are in our order already
    std::vector<bool> buttons; std::vector<float> axes; int hat = -1;            // as the device reports them; hat: degrees, clockwise from the top
    PadState state;
};

namespace Pads {
constexpr int kLT = 6, kRT = 7;                // these two buttons follow the triggers, entries 20 and 21
PadKind KindOf(unsigned vendor); const char* KindName(PadKind k);       // "Xbox", "PlayStation", "Switch", "other"
std::string IdOf(unsigned vendor, unsigned product);
const PadLayout& Standard(PadKind k); const PadLayout& LayoutOf(const Pad& p);
bool GoodSource(const std::string& s); float Source(const Pad& p, const std::string& s); PadState Read(const Pad& p, const PadLayout& l);
void Report(std::vector<Pad> pads, bool listen);                        // once per frame, from whoever talks to the devices
const std::vector<Pad>& Connected();
std::string Moved(const Pad& before, const Pad& now, bool axis);        // what somebody has just pressed or pushed, as a source; "" if nothing
void SetLayout(const std::string& id, const PadLayout* l);              // null: the standard one again. Kept for all games of this person
bool HasOwnLayout(const std::string& id);
void SetStore(void (*save)(const std::string&), const std::string& text);
void Poll(void* window, bool focus);           // Windows
}
