// What a game asks for: "Jump" or "Move W" instead of a key. Every action has any number of bindings, which the project,
// the player and scripts can change. The project's are in <assets>/input.json; without that file the defaults below count.
#pragma once
#include "Input.h"
#include "Json.h"

namespace Actions {
// As text: "Space", "-Q" (the other way), "Shift+Wheel" (only while Shift is held), "PadRightX*0.5" (half as strong).
struct Binding {
    Key key = Key::Count; Analog axis = Analog::Count; Key with = Key::Count; float scale = 1;     // either key or axis
    bool Same(const Binding& b) const { return key == b.key && axis == b.axis && with == b.with && (scale < 0) == (b.scale < 0); }
    Device On() const { return key != Key::Count ? Input::DeviceOf(key) : Input::DeviceOf(axis); }
};
bool Parse(const std::string& text, Binding& b); std::string Text(const Binding& b);
std::string Describe(const Binding& b, bool ways = true);      // for people: "Hold Right mouse + mouse sideways"

struct Action { std::string name; bool axis = false, builtin = false; std::string plus = "+", minus = "-"; std::vector<Binding> bindings; float hold = 0; };    // hold: how many seconds until its event is complete, 0: there is no such moment. axis: goes two ways
// How players move along W: gliding while a key is held, one step for each press, or not at all.
struct WStyle { enum { Glide, Steps, Off }; int mode = Glide; float step = 0.5f, speed = 1; bool drift = true; };  // step: also for a notch of the wheel. speed: compared to walking. drift: walking changes W too
struct Map {
    std::vector<Action> actions; WStyle w;
    Action* Find(const std::string& name); const Action* Find(const std::string& name) const { return const_cast<Map*>(this)->Find(name); }
    Json Save() const; void Load(const Json& j);               // Load changes what the file mentions
    bool Has(const char* action, const std::vector<std::string>& bindings) const; void Set(const char* action, const std::vector<std::string>& bindings, bool on);
};
bool SameBindings(const Action& a, const Action& b); bool GoodName(const Map& m, const std::string& name);

inline constexpr const char *kMoveRight = "Move Right", *kMoveForward = "Move Forward", *kMoveW = "Move W", *kLookRight = "Look Right", *kLookUp = "Look Up", *kTurnW = "Turn Into W", *kJump = "Jump", *kRun = "Run", *kThrow = "Throw", *kStraighten = "Straighten";
// Ready-made choices for the fourth direction, to switch on and off together.
struct Choice { const char* action; const char* label; std::vector<std::string> bindings; };
const std::vector<Choice>& WChoices();

const Map& Defaults(); const Map& Project(); Map& Current();   // Current: the project's with the player's changes, and those of scripts
void LoadProject(); bool SaveProject(const Map& m);             // SaveProject: also makes them the current ones
void SetProject(const Map& m); void Restore();                 // Restore: forget what scripts changed
void SetUserFile(const std::string& path);                     // where this player's own choices are kept; empty: nowhere
void SetUserStore(void (*save)(const std::string&), const std::string& text); void SaveUser();
std::string UserFile(const std::string& game);                 // Windows: a file in the user's profile

struct Amount { float held = 0, moved = 0; };                  // held: -1 to 1, as long as it lasts. moved: in this frame; a notch of the wheel or 100 pixels are 1
Amount Value(const std::string& action); Amount Value(const std::string& action, Device only);
bool Exists(const std::string& action); bool Down(const std::string& action); bool Pressed(const std::string& action);
std::string Hint(const std::string& action, Device d);                // "Q/E or mouse wheel"; empty without bindings on that device
std::string Listen(bool axis);                                 // the binding for what was pressed just now; "" if nothing was

struct WMove { int last = 0; void Read(float& glide, float& steps); };     // Move W with the chosen style. glide: -speed to speed; steps: how many in this frame
}

// What an action goes through. Start: it begins. Progress: every frame after that. Cancel: it was let go, or the game lost the controls.
// An action with a hold time gets Complete when that time is over and nothing after it; Cancel means that it was let go too early.
struct InputEvent {
    enum Phase { Start, Progress, Complete, Cancel }; std::string action; Phase phase = Start;
    float value = 0, time = 0, progress = 0;       // value: 1 for a key, 0 to 1 for a trigger, -1 to 1 for two ways. time: seconds since the start. progress: 0 to 1, of the hold time
    std::string device, controller;                // "keyboard", "mouse", "gamepad" or "vr"; for a gamepad "Xbox", "PlayStation", "Switch" or "other"
    static const char* Name(Phase p);              // "start", "progress", "complete", "cancel"
    Json Table() const;                            // as scripts get it
};
struct InputTracker {                              // each scene has its own
    struct State { std::string action; bool on = false, done = false, wait = false, moving = false; float time = 0, quiet = 0; std::string device, controller; }; std::vector<State> states;
    std::vector<InputEvent> Step(float dt, bool input);     // input: whether the player controls this scene. What was held before that counts from the next press
};
