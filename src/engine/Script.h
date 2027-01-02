// Lua scripting. Scripts live in <assets>/scripts and are attached to objects with the LuaScript component.
#pragma once
#include "Scene.h"
#include <memory>
#include <string>
#include <vector>

struct ScriptRuntime;

struct LuaScript : Component {
    std::string script;                        // path inside the scripts folder, e.g. "Spin.lua"
    std::vector<ScriptProperty> properties;    // values edited in the inspector
    const char* TypeName() const override;
    void Reflect(Visitor& v) override { v.ScriptRef("Script", script); v.Properties(properties); }
    void Awake(Scene&) override; void OnEnable(Scene&) override; void OnDisable(Scene&) override;
    void Start(Scene&) override;
    void Update(Scene&, float dt) override;
    void OnCollision(Scene&, GameObject& other) override;
    void OnCollisionEnd(Scene&, GameObject& other) override;
    void OnTrigger(Scene&, GameObject& other) override; void OnTriggerEnd(Scene&, GameObject& other) override;
    void OnAnimationEnd(Scene&, const std::string& clip) override;
    void OnInput(Scene&, const InputEvent& e) override;
    bool RunsPaused() const override { return true; }
    ~LuaScript() override;

    // Matches `properties` with what the script declares now, keeping values that still fit.
    void SyncProperties();
    void ApplyProperties();                    // hands `properties` to the running script
    void Restart() { Release(); started = awoken = switchedOn = false; orderSeen = 0; }

    std::shared_ptr<ScriptRuntime> runtime; int env = 0; bool failed = false;
    struct Timer { float left; int function; }; std::vector<Timer> timers;
    bool Call(int args);                       // runs the function on the Lua stack; an error is logged and stops this script
private:
    void Release(); bool Ready(Scene&, bool early);      // early: only if the script has something to do before its start
    bool CallWithObject(Scene&, const char* function, GameObject& other);
};

struct ScriptInfo { bool ok = false; std::string error; int line = 0; std::vector<ScriptProperty> properties; };

namespace Scripts {
std::string Folder();
std::vector<std::string> Names();              // everything a script can call or read, such as "scene.find" and "object:move"
std::vector<std::string> List();               // relative paths, sorted
const ScriptInfo& Inspect(const std::string& name);                       // cached until the file changes
ScriptInfo Check(const std::string& source, const std::string& name);     // syntax and declared properties
void Fire(Scene& s, const std::string& event, const Json& arguments);      // from outside of scripts; event: "scene/<name>"
int Send(Scene& s, GameObject& o, const std::string& function, const Json& arguments);      // calls it in every Lua script on o that has it, and OnMessage of the C++ components; returns how many Lua scripts
void Input(Scene& s, const InputEvent& e);     // for the functions connected with input.on
extern const char* const kTemplate;
}
