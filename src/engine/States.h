// Animation states: which animation an Animator plays, and what leads from one to the next. They are kept in
// <assets>/animations/<name>.states4d, and any number of Animators can use the same ones.
#pragma once
#include <map>
#include <string>
#include <vector>

struct StateMachine {
    enum Kind { Number, Switch, Trigger };                       // a trigger is on for a moment only, and used up by the way that asks for it
    enum Test { Above, Below, On, Off };                         // Above and Below: numbers
    enum { Once, Loop, PingPong };                               // the same as in Animator
    struct Value { std::string name; int kind = Number; float start = 0; };
    struct Rule { std::string value; int test = Above; float number = 0; };
    struct State { std::string name, clip, speedBy; float speed = 1; int loop = Loop; float x = 0, y = 0; };      // speedBy: a value that the speed is multiplied with. x, y: in the editor
    struct Way { std::string from, to; std::vector<Rule> rules; float wait = 0, fade = 0.2f; };                  // from: empty for any state. All rules must hold. wait: how much of the animation must have played, 1 is all of it
    std::vector<State> states; std::vector<Way> ways; std::vector<Value> values; std::string start; float anyX = 40, anyY = 220;

    State* Find(const std::string& name); const State* Find(const std::string& name) const { return const_cast<StateMachine*>(this)->Find(name); }
    int KindOf(const std::string& value) const;                  // -1: there is no such value
    void Rename(const std::string& state, const std::string& to); void Remove(const std::string& state); void RenameValue(const std::string& value, const std::string& to);
    std::string Save() const; bool Load(const std::string& text, std::string& error);
    struct Known { const char* name; int kind; const char* help; };
    static const std::vector<Known>& Measured();                 // values that every machine has, taken from how the object moves
};

namespace StateMachines {
std::vector<std::string> List(); std::string PathOf(const std::string& name);
StateMachine* Find(const std::string& name);                    // nullptr if missing or damaged; read again when the file changes, after Refresh
bool Write(const std::string& name); bool SetText(const std::string& name, const std::string& text); bool Create(const std::string& name, const StateMachine& m); void Refresh(); void Forget();      // as for Animations
}
