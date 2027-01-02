#include "Navigation.h"
#include "Layers.h"
#include "Animation.h"
#include "App.h"
#include "Humanoid.h"
#include "Results.h"
#include "Saves.h"
#include "Sound.h"
#include "Model.h"
#include "Net.h"
#include "Script.h"
#include "UI.h"
#include "VR.h"
#include "Assets.h"
#include "Components.h"
#include "Destruction.h"
#include "Carving.h"
#include "Convex4D.h"
#include "CustomShader.h"
#include "Actions.h"
#include "Input.h"
#include "Log.h"
#include "Mesh4D.h"
#include "Particles.h"
#include "Physics4D.h"
#include "Gizmos.h"
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#include <cmath>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>

// Lua is compiled as C++, so its errors unwind the stack and destructors run.
namespace fs = std::filesystem;
REGISTER_COMPONENT(LuaScript, "Scripts");

const char* const Scripts::kTemplate =
R"(-- Values listed here appear in the Inspector, with their comments as tips.
properties = {
    speed = 45,        -- degrees per second
}

-- Runs once when the game starts.
function start()
end

-- Runs every frame. dt is the time since the last frame, in seconds.
function update(dt)
    self:rotate("XW", properties.speed * dt)
end

-- Runs when something touches this object (it needs a Collider).
function on_collision(other)
end
)";

// An event: a list of functions, each belonging to the script that connected it.
struct ScriptEvent {
    struct Listener { int id, function; LuaScript* owner; bool once; };
    std::string name, key; std::vector<Listener> listeners; int nextId = 1;      // key: how other scripts find it, empty without a name
};
struct ScriptRuntime {
    lua_State* L = nullptr; Scene* scene = nullptr; LuaScript* current = nullptr;
    int depth = 0, ticks = 0, firing = 0;
    std::map<std::string, std::shared_ptr<ScriptEvent>> events; std::vector<std::weak_ptr<ScriptEvent>> allEvents; size_t purgeAt = 64;
    std::shared_ptr<ScriptEvent> Event(const std::string& key, const std::string& name);
    ScriptRuntime(Scene* s);
    ~ScriptRuntime() { if (L) lua_close(L); }
};

namespace {
constexpr int kTick = 1000000, kMaxTicks = 40;     // about a second of nonstop work before a script is stopped

ScriptRuntime& Runtime(lua_State* L) { return **(ScriptRuntime**)lua_getextraspace(L); }
Scene& SceneOf(lua_State* L) {
    Scene* s = Runtime(L).scene;
    if (!s) luaL_error(L, "the scene is not available here; use it inside start() or update()");
    return *s;
}

// ---------------------------------------------------------------- vec4
void Push(lua_State* L, const Vec4& v) { *(Vec4*)lua_newuserdatauv(L, sizeof(Vec4), 0) = v; luaL_setmetatable(L, "vec4"); }
Vec4 ToVec(lua_State* L, int i) { return *(Vec4*)luaL_checkudata(L, i, "vec4"); }
int VecNew(lua_State* L) { Push(L, { (float)luaL_optnumber(L, 1, 0), (float)luaL_optnumber(L, 2, 0), (float)luaL_optnumber(L, 3, 0), (float)luaL_optnumber(L, 4, 0) }); return 1; }
int VecAdd(lua_State* L) { Push(L, ToVec(L, 1) + ToVec(L, 2)); return 1; }
int VecSub(lua_State* L) { Push(L, ToVec(L, 1) - ToVec(L, 2)); return 1; }
int VecMul(lua_State* L) {
    if (lua_isnumber(L, 1)) Push(L, ToVec(L, 2) * (float)lua_tonumber(L, 1));
    else if (lua_isnumber(L, 2)) Push(L, ToVec(L, 1) * (float)lua_tonumber(L, 2));
    else Push(L, ToVec(L, 1) * ToVec(L, 2));
    return 1;
}
int VecDiv(lua_State* L) { Push(L, ToVec(L, 1) * (1 / (float)luaL_checknumber(L, 2))); return 1; }
int VecNeg(lua_State* L) { Push(L, -ToVec(L, 1)); return 1; }
int VecEq(lua_State* L) { Vec4 d = ToVec(L, 1) - ToVec(L, 2); lua_pushboolean(L, Dot(d, d) == 0); return 1; }
int VecStr(lua_State* L) { Vec4 v = ToVec(L, 1); lua_pushfstring(L, "(%f, %f, %f, %f)", (double)v.x, (double)v.y, (double)v.z, (double)v.w); return 1; }
int VecDot(lua_State* L) { lua_pushnumber(L, Dot(ToVec(L, 1), ToVec(L, 2))); return 1; }
int VecNormalized(lua_State* L) { Push(L, Normalize(ToVec(L, 1))); return 1; }
void Push(lua_State* L, const Angles6& a); int VecAsUp(lua_State* L) { Push(L, ToAngles(ToVec(L, 1).AsUp())); return 1; } int VecAsForward(lua_State* L) { Push(L, ToAngles(ToVec(L, 1).AsForward())); return 1; }
int AxisIndex(const char* k) { return k[0] && !k[1] ? k[0] == 'x' ? 0 : k[0] == 'y' ? 1 : k[0] == 'z' ? 2 : k[0] == 'w' ? 3 : -1 : -1; }
int VecIndex(lua_State* L) {
    Vec4 v = ToVec(L, 1); const char* k = luaL_checkstring(L, 2); int a = AxisIndex(k);
    if (a >= 0) lua_pushnumber(L, v[a]);
    else if (!strcmp(k, "length")) lua_pushnumber(L, Length(v));
    else if (!strcmp(k, "normalized")) lua_pushcfunction(L, VecNormalized);
    else if (!strcmp(k, "dot")) lua_pushcfunction(L, VecDot);
    else if (!strcmp(k, "as_up")) lua_pushcfunction(L, VecAsUp); else if (!strcmp(k, "as_forward")) lua_pushcfunction(L, VecAsForward);
    else return luaL_error(L, "vec4 has no field '%s'", k);
    return 1;
}
int VecNewIndex(lua_State* L) {
    Vec4* v = (Vec4*)luaL_checkudata(L, 1, "vec4"); const char* k = luaL_checkstring(L, 2); int a = AxisIndex(k);
    if (a < 0) return luaL_error(L, "vec4 has no field '%s'", k);
    (*v)[a] = (float)luaL_checknumber(L, 3); return 0;
}

// ---------------------------------------------------------------- objects: handles by id, so a destroyed object is detected
struct Handle { uint64_t id; };
void Push(lua_State* L, GameObject* o) {
    if (!o) { lua_pushnil(L); return; }
    ((Handle*)lua_newuserdatauv(L, sizeof(Handle), 0))->id = o->id; luaL_setmetatable(L, "object");
}
GameObject* TryObject(lua_State* L, int i) { auto* h = (Handle*)luaL_checkudata(L, i, "object"); auto* o = SceneOf(L).Find(h->id); return o && !o->destroyed ? o : nullptr; }
GameObject& Object(lua_State* L, int i) { auto* o = TryObject(L, i); if (!o) luaL_error(L, "this object has been destroyed"); return *o; }

template <class T> T& Need(lua_State* L, GameObject& o, const char* type) {
    T* c = o.Get<T>(); if (!c) luaL_error(L, "'%s' has no %s component", o.name.c_str(), type); return *c;
}
int PlaneIndex(lua_State* L, int i) {
    const char* p = luaL_checkstring(L, i);
    for (int k = 0; k < 6; k++) if (!_stricmp(p, kPlaneNames[k])) return k;
    return luaL_error(L, "unknown plane '%s'; use XY, XZ, YZ, XW, YW or ZW", p);
}
Vec4 ScaleArg(lua_State* L, int i) { if (lua_isnumber(L, i)) return Vec4(1, 1, 1, 1) * (float)lua_tonumber(L, i); return ToVec(L, i); }

// Reads or writes one Reflect() field by its inspector name.
bool IsPrefab(const std::string& n) { std::string text; return Assets::SafeName(n) && ReadTextFile(Assets::Root() + "/prefabs/" + n + ".prefab4d", text); }
struct FieldVisitor : Visitor {
    lua_State* L; const char* want; int value; bool found = false;   // value: stack index to write, 0 to read
    FieldVisitor(lua_State* L, const char* w, int v) : L(L), want(w), value(v) {}
    bool Is(const char* n) { if (found || _stricmp(n, want)) return false; return found = true; }
    void Float(const char* n, float& v, float, float mn, float mx) override {
        if (!Is(n)) return;
        if (!value) lua_pushnumber(L, v); else { v = (float)luaL_checknumber(L, value); if (mn < mx) v = std::clamp(v, mn, mx); }
    }
    void Bool(const char* n, bool& v) override { if (!Is(n)) return; if (value) v = lua_toboolean(L, value); else lua_pushboolean(L, v); }
    void Vector(const char* n, Vec4& v, float) override { if (!Is(n)) return; if (value) v = ToVec(L, value); else Push(L, v); }
    void Color(const char* n, Vec4& v) override { Vector(n, v, 0); }
    void Planes(const char* n, Angles6& a) override {
        if (!Is(n)) return;
        if (value) { luaL_checktype(L, value, LUA_TTABLE); for (int i = 0; i < 6; i++) { if (lua_getfield(L, value, kPlaneNames[i]) != LUA_TNIL) a.a[i] = (float)luaL_checknumber(L, -1); lua_pop(L, 1); } }
        else { lua_newtable(L); for (int i = 0; i < 6; i++) { lua_pushnumber(L, a.a[i]); lua_setfield(L, -2, kPlaneNames[i]); } }
    }
    void Enum(const char* n, int& v, const char* const* names, int count) override {
        if (!Is(n)) return;
        if (!value) { lua_pushstring(L, names[v]); return; }
        const char* s = luaL_checkstring(L, value);
        for (int i = 0; i < count; i++) if (!_stricmp(s, names[i])) { v = i; return; }
        luaL_error(L, "'%s' is not a valid value for %s", s, n);
    }
    void Text(const char* n, std::string& v) override { if (!Is(n)) return; if (value) v = luaL_checkstring(L, value); else lua_pushstring(L, v.c_str()); }
    void MeshRef(const char* n, std::string& v) override { if (_stricmp(n, want)) return; if (value && !GetMesh(luaL_checkstring(L, value))) luaL_error(L, "there is no mesh named '%s'", lua_tostring(L, value)); Text(n, v); }
    void MaterialRef(const char* n, std::string& v) override { if (_stricmp(n, want)) return; if (value && *luaL_checkstring(L, value) && !Materials::Find(lua_tostring(L, value))) luaL_error(L, "there is no material named '%s'", lua_tostring(L, value)); Text(n, v); }
    void TextureRef(const char* n, std::string& v) override { if (_stricmp(n, want)) return; if (value && *luaL_checkstring(L, value) && !Textures::Exists(lua_tostring(L, value))) luaL_error(L, "there is no texture named '%s'", lua_tostring(L, value)); Text(n, v); }
    void SceneRef(const char* n, std::string& v) override { Text(n, v); }
    void ScriptRef(const char* n, std::string& v) override { Text(n, v); }
    void SoundRef(const char* n, std::string& v) override { if (_stricmp(n, want)) return; if (value && *luaL_checkstring(L, value) && !Sounds::Find(lua_tostring(L, value))) luaL_error(L, "there is no sound named '%s'", lua_tostring(L, value)); Text(n, v); }
    void ClipRef(const char* n, std::string& v, bool model) override { if (_stricmp(n, want)) return; if (value && !model && *luaL_checkstring(L, value) && !Animations::Find(lua_tostring(L, value))) luaL_error(L, "there is no animation named '%s'", lua_tostring(L, value)); Text(n, v); }
    void StatesRef(const char* n, std::string& v) override { if (_stricmp(n, want)) return; if (value && *luaL_checkstring(L, value) && !StateMachines::Find(lua_tostring(L, value))) luaL_error(L, "there are no animation states named '%s'", lua_tostring(L, value)); Text(n, v); }
    void PrefabRef(const char* n, std::string& v) override { if (_stricmp(n, want)) return; if (value && *luaL_checkstring(L, value) && !IsPrefab(lua_tostring(L, value))) luaL_error(L, "there is no prefab named '%s'", lua_tostring(L, value)); Text(n, v); }
    void Linked(const char* n, RefBase& r, const char* type, RefBase::Finder find) override {       // as the object, nil for none
        if (!Is(n)) return; auto there = [&](GameObject* o, int number) { return o && !o->destroyed && (!find || find(*o, number)); };
        if (!value && !r.prefab.empty()) { lua_pushstring(L, r.prefab.c_str()); return; }        // a prefab as its name, which scene.spawn_prefab takes
        if (value && lua_type(L, value) == LUA_TSTRING) { const std::string p = lua_tostring(L, value); if (!p.empty() && !IsPrefab(p.c_str())) luaL_error(L, "there is no prefab named '%s'", p.c_str()); if (auto* o = p.empty() ? nullptr : SceneOf(L).Original(p); o && !there(o, 0)) luaL_error(L, "the prefab '%s' has no %s component", p.c_str(), type); r = {}; r.prefab = p; return; }
        if (!value) { auto* o = SceneOf(L).Find(r.object); if (there(o, r.number)) Push(L, o); else lua_pushnil(L); return; }
        GameObject* o = lua_isnil(L, value) ? nullptr : TryObject(L, value); if (o && !there(o, 0)) luaL_error(L, "'%s' has no %s component", o->name.c_str(), type); r = {}; if (o) r.object = o->id;
    }
    void ShaderRef(const char* n, std::string& v, bool full) override {
        if (_stricmp(n, want)) return;
        if (value && *luaL_checkstring(L, value)) { auto* s = Shaders::Find(lua_tostring(L, value)); if (!s || s->fullscreen != full) luaL_error(L, "there is no %s shader named '%s'", full ? "fullscreen" : "material", lua_tostring(L, value)); }
        Text(n, v);
    }
    void Properties(std::vector<ScriptProperty>& list) override {
        for (auto& p : list) switch (p.type) {
            case ScriptProperty::Number: Float(p.name.c_str(), p.number, 0, p.min, p.max); break;
            case ScriptProperty::Bool: Bool(p.name.c_str(), p.flag); break;
            case ScriptProperty::String: Text(p.name.c_str(), p.text); break;
            case ScriptProperty::Texture: TextureRef(p.name.c_str(), p.text); break;
            case ScriptProperty::Prefab: PrefabRef(p.name.c_str(), p.text); break;
            default: Vector(p.name.c_str(), p.vec, 0);
        }
    }
};
void SyncShader(Component& c) { if (auto* m = dynamic_cast<Drawable*>(&c)) Shaders::Sync(m->shaderProperties, m->shader); else if (auto* e = dynamic_cast<FullscreenEffect*>(&c)) Shaders::Sync(e->properties, e->shader); }
// "Collider", or "Collider 2" for the second one on the same object. Null if there is none.
Component* TryComponent(GameObject& o, const char* type) {
    std::string t = type; int n = 1; if (const size_t s = t.rfind(' '); s != std::string::npos && s + 1 < t.size() && t.find_first_not_of("0123456789", s + 1) == std::string::npos) { n = atoi(t.c_str() + s + 1); t.resize(s); }
    t = CurrentTypeName(t.c_str()); for (auto& c : o.components) if (!c->removed && !_stricmp(c->TypeName(), t.c_str()) && --n == 0) return c.get(); return nullptr;
}
std::string NameOf(const GameObject& o, const Component& c) { int n = 0; for (auto& x : o.components) { if (!x->removed && !strcmp(x->TypeName(), c.TypeName())) n++; if (x.get() == &c) break; } return n > 1 ? c.TypeName() + (" " + std::to_string(n)) : c.TypeName(); }
Component& FindComponent(lua_State* L, GameObject& o, const char* type) {
    if (auto* c = TryComponent(o, type)) return *c;
    luaL_error(L, "'%s' has no %s component", o.name.c_str(), type); return *o.components[0];
}

// Six angles in degrees, a table such as { XY = 0, XW = 45 }
Angles6 ToPlanes(lua_State* L, int i) { luaL_checktype(L, i, LUA_TTABLE); Angles6 a; for (int k = 0; k < 6; k++) { if (lua_getfield(L, i, kPlaneNames[k]) != LUA_TNIL) a.a[k] = (float)luaL_checknumber(L, -1); lua_pop(L, 1); } return a; }
void Push(lua_State* L, const Angles6& a) { lua_newtable(L); for (int i = 0; i < 6; i++) { lua_pushnumber(L, a.a[i]); lua_setfield(L, -2, kPlaneNames[i]); } }
int ObjMove(lua_State* L) { auto& o = Object(L, 1); o.Move(ToVec(L, 2)); return 0; }
int ObjRotate(lua_State* L) { auto& o = Object(L, 1); int p = PlaneIndex(L, 2); o.Rotate(p, (float)luaL_checknumber(L, 3)); return 0; }
int ObjDestroy(lua_State* L) { if (auto* o = TryObject(L, 1)) SceneOf(L).Destroy(*o); return 0; }
int ObjExists(lua_State* L) { lua_pushboolean(L, TryObject(L, 1) != nullptr); return 1; }
int ObjDistance(lua_State* L) { lua_pushnumber(L, Length(Object(L, 1).WorldPosition() - Object(L, 2).WorldPosition())); return 1; }
int ObjSeeWhole(lua_State* L) {     // from and to in the W of the scene; nil turns it off
    auto& o = Object(L, 1); o.whole = !lua_isnoneornil(L, 2); if (!o.whole) return 0; const float a = (float)luaL_checknumber(L, 2), b = (float)luaL_optnumber(L, 3, a), w = o.WorldPosition().w;
    o.wholeFrom = std::min(a, b) - w; o.wholeTo = std::max(a, b) - w; return 0;
}
int ObjPush(lua_State* L) { auto& o = Object(L, 1); Need<Rigidbody>(L, o, "Rigidbody").Push(ToVec(L, 2)); return 0; }
int ObjShatter(lua_State* L) { auto& o = Object(L, 1); auto& d = Need<Destructible>(L, o, "Destructible"); auto& s = *Runtime(L).scene; const float f = (float)luaL_optnumber(L, 3, -1); if (lua_isnoneornil(L, 2)) { if (f < 0) d.Break(s); else d.Break(s, o.WorldPosition(), f); } else d.Break(s, ToVec(L, 2), f); return 0; }
int ObjCarve(lua_State* L) { auto& c = Need<Carvable>(L, Object(L, 1), "Carvable"); const Vec4 at = ToVec(L, 2), way = lua_isnoneornil(L, 3) ? Vec4() : ToVec(L, 3); c.Carve(*Runtime(L).scene, at, way, (float)luaL_optnumber(L, 4, -1)); return 0; }
int ObjDamage(lua_State* L) { auto& d = Need<Destructible>(L, Object(L, 1), "Destructible"); auto& s = *Runtime(L).scene; const float n = (float)luaL_checknumber(L, 2); if (lua_isnoneornil(L, 3)) d.Damage(s, n); else d.Damage(s, n, ToVec(L, 3)); lua_pushnumber(L, d.health); return 1; }
int ObjEmit(lua_State* L) { auto& o = Object(L, 1); Need<ParticleSystem>(L, o, "ParticleSystem").Emit((int)std::clamp(luaL_checknumber(L, 2), 0.0, 100000.0)); return 0; }
int ObjStartParticles(lua_State* L) { auto& o = Object(L, 1); auto& p = Need<ParticleSystem>(L, o, "ParticleSystem"); p.started = true; p.Restart(Runtime(L).scene->env, true); return 0; }
int ObjStopParticles(lua_State* L) { auto& o = Object(L, 1); auto& p = Need<ParticleSystem>(L, o, "ParticleSystem"); p.started = true; p.emitting = false; return 0; }
int ObjHasTag(lua_State* L) { lua_pushboolean(L, Object(L, 1).HasTag(luaL_checkstring(L, 2))); return 1; }
int ObjHas(lua_State* L) { auto& o = Object(L, 1); lua_pushboolean(L, TryComponent(o, luaL_checkstring(L, 2)) != nullptr); return 1; }
int ObjAdd(lua_State* L) { auto& o = Object(L, 1); const char* t = luaL_checkstring(L, 2); auto* c = o.Add(t); if (!c) return luaL_error(L, "there is no component type '%s'", t); lua_pushstring(L, NameOf(o, *c).c_str()); return 1; }
int ObjRemove(lua_State* L) { auto& o = Object(L, 1); auto* c = TryComponent(o, luaL_checkstring(L, 2)); if (c) o.Remove(*c); lua_pushboolean(L, c != nullptr); return 1; }
int ObjComponents(lua_State* L) { auto& o = Object(L, 1); lua_newtable(L); int n = 0; for (auto& c : o.components) if (!c->removed) { lua_pushstring(L, NameOf(o, *c).c_str()); lua_rawseti(L, -2, ++n); } return 1; }
int ObjGet(lua_State* L) {
    auto& o = Object(L, 1); auto& c = FindComponent(L, o, luaL_checkstring(L, 2)); const char* f = luaL_checkstring(L, 3);
    if (!_stricmp(f, "Enabled")) { lua_pushboolean(L, c.enabled); return 1; }
    FieldVisitor v(L, f, 0);
    if (auto* m = dynamic_cast<Drawable*>(&c)) { Surface s = m->Look(); Shaders::Sync(s.shaderProperties, s.shader); s.Reflect(v); }   // with a material: its values
    SyncShader(c); if (!v.found) c.Reflect(v);
    return v.found ? 1 : luaL_error(L, "%s has no field '%s'", c.TypeName(), f);
}
int ObjSet(lua_State* L) {
    auto& o = Object(L, 1); auto& c = FindComponent(L, o, luaL_checkstring(L, 2)); const char* f = luaL_checkstring(L, 3); luaL_checkany(L, 4);
    if (!_stricmp(f, "Enabled")) { c.enabled = lua_toboolean(L, 4); return 0; }
    FieldVisitor v(L, f, 4);
    if (auto* m = dynamic_cast<Drawable*>(&c); m && !m->material.empty()) {                  // changing the look of one object must not
        Surface s = m->Look(); Shaders::Sync(s.shaderProperties, s.shader); s.Reflect(v); if (v.found) { m->MakeUnique(); static_cast<Surface&>(*m) = s; return 0; }   // touch others that share its material
    }
    SyncShader(c); c.Reflect(v);
    if (auto* l = dynamic_cast<LuaScript*>(&c)) l->ApplyProperties();
    return v.found ? 0 : luaL_error(L, "%s has no field '%s'", c.TypeName(), f);
}
int ObjFindChild(lua_State* L) {
    auto& o = Object(L, 1); const char* n = luaL_checkstring(L, 2);
    std::vector<GameObject*> todo; for (auto& c : o.children) todo.push_back(c.get());
    for (size_t i = 0; i < todo.size(); i++) { if (!todo[i]->destroyed && todo[i]->name == n) { Push(L, todo[i]); return 1; } for (auto& c : todo[i]->children) todo.push_back(c.get()); }
    lua_pushnil(L); return 1;
}
int ObjChildren(lua_State* L) { auto& o = Object(L, 1); lua_newtable(L); int n = 0; for (auto& c : o.children) if (!c->destroyed) { Push(L, c.get()); lua_rawseti(L, -2, ++n); } return 1; }
Json ToJson(lua_State* L, int i, int depth = 0);
// For C++ components. What has no counterpart there, such as a function, arrives as nothing.
Json ToCpp(lua_State* L, int i) {
    struct Job { int i; Json out; } job{ lua_absindex(L, i), {} }; lua_pushcfunction(L, [](lua_State* L) { auto* j = (Job*)lua_touserdata(L, 1); j->out = ToJson(L, 2); return 0; });
    lua_pushlightuserdata(L, &job); lua_pushvalue(L, job.i); if (lua_pcall(L, 2, 0, 0) != LUA_OK) { lua_pop(L, 1); return Json(); } return job.out;
}
int ObjSend(lua_State* L) {     // object:send("open", ...) calls open(...) in every script on that object that defines it
    auto& o = Object(L, 1); const char* f = luaL_checkstring(L, 2); int args = lua_gettop(L) - 2, calls = 0;
    auto& rt = Runtime(L);
    std::vector<LuaScript*> targets; for (auto& c : o.components) if (auto* s = dynamic_cast<LuaScript*>(c.get())) if (s->env && !s->removed && s->runtime.get() == &rt && !s->failed) targets.push_back(s);
    for (auto* s : targets) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, s->env); lua_pushstring(L, f); lua_rawget(L, -2); lua_remove(L, -2);
        if (!lua_isfunction(L, -1)) { lua_pop(L, 1); continue; }
        for (int i = 0; i < args; i++) lua_pushvalue(L, 3 + i);
        LuaScript* before = rt.current; rt.current = s; lua_call(L, args, 0); rt.current = before; calls++;
    }
    if (Json a = Json::MakeArray(); rt.scene) { for (int i = 0; i < args; i++) a.arr.push_back(ToCpp(L, 3 + i)); const std::string name = f; std::vector<Component*> all; for (auto& c : o.components) if (c->enabled && !dynamic_cast<LuaScript*>(c.get())) all.push_back(c.get()); for (auto* c : all) c->OnMessage(*rt.scene, name, a); }
    lua_pushinteger(L, calls); return 1;
}

int ObjPlay(lua_State* L) {     // object:play("Walk" [, fade | { fade=, speed=, loop=true|false|"pingpong", restart= }])
    auto& o = Object(L, 1); const std::string clip = luaL_checkstring(L, 2); Animator::Options opt; Animator* a = o.Get<Animator>();
    if (lua_isnumber(L, 3)) opt.fade = std::max(0.0f, (float)lua_tonumber(L, 3));
    else if (!lua_isnoneornil(L, 3)) {
        luaL_checktype(L, 3, LUA_TTABLE); const int top = lua_gettop(L);
        for (lua_pushnil(L); lua_next(L, 3); lua_settop(L, top + 1)) {
            const std::string k = lua_type(L, top + 1) == LUA_TSTRING ? lua_tostring(L, top + 1) : "?"; const int v = top + 2;
            if (k == "fade") opt.fade = std::max(0.0f, (float)luaL_checknumber(L, v)); else if (k == "speed") opt.speed = (float)luaL_checknumber(L, v); else if (k == "restart") opt.restart = lua_toboolean(L, v);
            else if (k == "loop") { if (lua_type(L, v) == LUA_TSTRING) { if (_stricmp(lua_tostring(L, v), "pingpong")) return luaL_error(L, "loop can be true, false or \"pingpong\""); opt.loop = Animator::PingPong; } else opt.loop = lua_toboolean(L, v) ? Animator::Loop : Animator::Once; }
            else return luaL_error(L, "unknown option '%s'; play knows fade, speed, loop and restart", k.c_str());
        }
        lua_settop(L, top);
    }
    if (!a) { a = o.Add<Animator>(); a->playOnStart = false; a->loop = Animator::Once; } if (!a->started) { a->started = true; a->Start(SceneOf(L)); } std::string error;      // otherwise its start, later in this frame or in the next one, would forget what plays
    if (!a->Play(clip, opt, error)) { std::string all; for (auto& n : a->ModelClips()) all += (all.empty() ? "" : ", ") + n; for (auto& n : Animations::List()) all += (all.empty() ? "" : ", ") + n; return luaL_error(L, "%s; there %s", error.c_str(), all.empty() ? "are none yet" : ("are: " + all).c_str()); }
    return 0;
}
int ObjStopAnimation(lua_State* L) { if (auto* a = Object(L, 1).Get<Animator>()) a->Stop(luaL_optstring(L, 2, "")); return 0; }
int ObjIsPlaying(lua_State* L) { auto* a = Object(L, 1).Get<Animator>(); lua_pushboolean(L, a && a->IsPlaying(luaL_optstring(L, 2, ""))); return 1; }
int ObjAnimations(lua_State* L) {
    auto& o = Object(L, 1); Animator temp; temp.owner = &o; Animator* a = o.Get<Animator>(); auto all = (a ? a : &temp)->ModelClips(); for (auto& n : Animations::List()) all.push_back(n);
    lua_newtable(L); for (size_t i = 0; i < all.size(); i++) { lua_pushstring(L, all[i].c_str()); lua_rawseti(L, -2, (lua_Integer)i + 1); } return 1;
}

int ObjSeek(lua_State* L) {     // object:seek("Walk", 1.5)
    auto* a = Object(L, 1).Get<Animator>(); const char* c = luaL_checkstring(L, 2); const float t = (float)luaL_checknumber(L, 3); lua_pushboolean(L, a && a->Seek(c, t)); return 1;
}
int ObjAnimationTime(lua_State* L) { auto* a = Object(L, 1).Get<Animator>(); float t = 0, n = 0; if (!a || !a->At(luaL_optstring(L, 2, ""), t, n)) { lua_pushnil(L); return 1; } lua_pushnumber(L, t); lua_pushnumber(L, n); return 2; }

// Animation states. The Animator can be on the object, or on a part of it such as the model of a player.
Animator* StatesOf(GameObject& o) { if (auto* a = o.Get<Animator>(); a && !a->states.empty()) return a; for (auto& c : o.children) if (!c->destroyed) if (auto* a = StatesOf(*c)) return a; return nullptr; }
Animator& NeedStates(lua_State* L) { auto& o = Object(L, 1); auto* a = StatesOf(o); if (!a) luaL_error(L, "'%s' has no Animator with states", o.name.c_str()); if (!a->started) { a->started = true; a->Start(SceneOf(L)); } return *a; }
int ObjState(lua_State* L) { auto* a = StatesOf(Object(L, 1)); if (a && !a->State().empty()) lua_pushstring(L, a->State().c_str()); else lua_pushnil(L); return 1; }
int ObjSetState(lua_State* L) { auto& a = NeedStates(L); const char* n = luaL_checkstring(L, 2); const float f = (float)luaL_optnumber(L, 3, a.fade); bool ok; { std::string e; ok = a.Enter(n, std::max(f, 0.0f), e); if (!ok) lua_pushstring(L, e.c_str()); } return ok ? 0 : lua_error(L); }
int ObjAnimationValue(lua_State* L) {
    auto& a = NeedStates(L); const char* n = luaL_checkstring(L, 2); auto* m = StateMachines::Find(a.states); const int kind = m ? m->KindOf(n) : -1; if (kind < 0) return luaL_error(L, "the animation states have no value named '%s'", n);
    if (kind == StateMachine::Number) lua_pushnumber(L, a.Value(n)); else lua_pushboolean(L, a.Value(n) != 0); return 1;
}
int ObjSetAnimationValue(lua_State* L) {      // (name [, value]); without a value: on, for triggers
    auto& a = NeedStates(L); const char* n = luaL_checkstring(L, 2); const float x = lua_isnoneornil(L, 3) ? 1 : lua_isboolean(L, 3) ? (float)lua_toboolean(L, 3) : (float)luaL_checknumber(L, 3);
    bool ok; { std::string e; ok = a.SetValue(n, x, e); if (!ok) lua_pushstring(L, e.c_str()); } return ok ? 0 : lua_error(L);
}

// ---------------------------------------------------------------- sounds
struct SoundHandle { uint64_t id; };
int GroupArg(lua_State* L, int i) { const int g = FindSoundGroup(luaL_checkstring(L, i)); if (g < 0) luaL_error(L, "there is no group of sounds named '%s'; there are effects, music, voices and interface", lua_tostring(L, i)); return g; }
void ReadSoundOptions(lua_State* L, int i, SoundParams& p, float& fade, uint64_t* object) {     // object: null if the sound belongs to one already
    if (lua_isnoneornil(L, i)) return; luaL_checktype(L, i, LUA_TTABLE); const int top = lua_gettop(L);
    for (lua_pushnil(L); lua_next(L, i); lua_settop(L, top + 1)) {
        const std::string k = lua_type(L, top + 1) == LUA_TSTRING ? lua_tostring(L, top + 1) : "?"; const int v = top + 2; auto num = [&](float low, float high) { const float f = (float)luaL_checknumber(L, v); return f >= low ? std::min(f, high) : low; };
        if (k == "volume") p.volume = num(0, 4); else if (k == "pitch") p.pitch = num(0.05f, 8); else if (k == "loop") p.loop = lua_toboolean(L, v); else if (k == "fade") fade = num(0, 1000);
        else if (k == "near") p.nearDistance = num(0.01f, 1e6f); else if (k == "far") p.farDistance = num(0.02f, 1e6f); else if (k == "muffling") p.muffling = num(0, 1); else if (k == "walls") p.walls = num(0, 1); else if (k == "group") p.group = GroupArg(L, v);
        else if (k == "at" && object) { p.spatial = true; if (luaL_testudata(L, v, "object")) { auto& o = Object(L, v); *object = o.id; p.position = o.WorldPosition(); } else p.position = ToVec(L, v); }
        else luaL_error(L, "unknown option '%s'; sounds know volume, pitch, loop, fade, group, near, far, muffling, walls%s", k.c_str(), object ? " and at" : "");
    }
    lua_settop(L, top);
}
std::shared_ptr<const SoundClip> SoundArg(lua_State* L, int i) {
    const char* n = luaL_checkstring(L, i); auto c = Sounds::Find(n); if (c) return c;
    { std::string all; for (auto& x : Sounds::List()) all += (all.empty() ? "" : ", ") + x; lua_pushfstring(L, "there is no sound named '%s'; there %s", n, all.empty() ? "are none yet" : ("are: " + all).c_str()); } luaL_argerror(L, i, lua_tostring(L, -1)); return c;
}
int PushSound(lua_State* L, uint64_t id) { auto* h = (SoundHandle*)lua_newuserdatauv(L, sizeof(SoundHandle), 0); h->id = id; luaL_setmetatable(L, "sound"); return 1; }
SoundHandle& SoundOf(lua_State* L) { return *(SoundHandle*)luaL_checkudata(L, 1, "sound"); }
int SoundPlay(lua_State* L) {       // sound.play("Bell" [, { volume=, pitch=, loop=, fade=, group=, at=, near=, far=, muffling=, walls= }])
    SoundParams p; float fade = 0; uint64_t object = 0; ReadSoundOptions(L, 2, p, fade, &object); Scene& s = SceneOf(L); uint64_t id = 0; { id = Audio::Play(SoundArg(L, 1), p, &s, object, fade); } return PushSound(L, id);
}
int SoundStopAll(lua_State* L) { const float f = (float)luaL_optnumber(L, 1, 0); Audio::StopScene(&SceneOf(L), false, f); return 0; }
int SoundVolume(lua_State* L) {      // ([group] [, value])
    if (lua_type(L, 1) == LUA_TSTRING) { const int g = GroupArg(L, 1); if (!lua_isnoneornil(L, 2)) Audio::SetGroupVolume(g, (float)luaL_checknumber(L, 2)); lua_pushnumber(L, Audio::GroupVolume(g)); return 1; }
    if (!lua_isnoneornil(L, 1)) Audio::SetVolume((float)luaL_checknumber(L, 1)); lua_pushnumber(L, Audio::Volume()); return 1;
}
int SoundList(lua_State* L) { lua_newtable(L); int n = 0; for (auto& x : Sounds::List()) { lua_pushstring(L, x.c_str()); lua_rawseti(L, -2, ++n); } return 1; }
int UiOpen(lua_State* L) { lua_pushboolean(L, UI::Open(SceneOf(L))); return 1; }
int UiPointing(lua_State* L) { lua_pushboolean(L, UI::IsPointing(SceneOf(L))); return 1; }
int UiFocus(lua_State* L) { auto& u = SceneOf(L).ui; u.focus = Object(L, 1).id; u.keys = true; return 0; }
int HandleStop(lua_State* L) { Audio::Stop(SoundOf(L).id, (float)luaL_optnumber(L, 2, 0)); return 0; }
int HandlePlaying(lua_State* L) { lua_pushboolean(L, Audio::IsPlaying(SoundOf(L).id)); return 1; }
int SoundIndex(lua_State* L) {
    const uint64_t id = SoundOf(L).id; const std::string k = luaL_checkstring(L, 2); if (k == "stop") { lua_pushcfunction(L, HandleStop); return 1; } if (k == "is_playing") { lua_pushcfunction(L, HandlePlaying); return 1; }
    SoundParams p; Audio::Get(id, p); if (k == "volume") lua_pushnumber(L, p.volume); else if (k == "pitch") lua_pushnumber(L, p.pitch); else if (k == "walls") lua_pushnumber(L, p.walls); else if (k == "group") { std::string g = kSoundGroups[std::clamp(p.group, 0, SoundGroups - 1)]; g[0] = (char)tolower(g[0]); lua_pushstring(L, g.c_str()); } else if (k == "position") Push(L, p.position); else if (k == "time") lua_pushnumber(L, Audio::Position(id)); else return luaL_error(L, "sounds have no field '%s'", k.c_str()); return 1;
}
int SoundNewIndex(lua_State* L) {   // sounds that are over ignore it
    const uint64_t id = SoundOf(L).id; const std::string k = luaL_checkstring(L, 2); SoundParams p; const bool live = Audio::Get(id, p);
    if (k == "volume") p.volume = std::clamp((float)luaL_checknumber(L, 3), 0.0f, 4.0f); else if (k == "pitch") p.pitch = std::clamp((float)luaL_checknumber(L, 3), 0.05f, 8.0f); else if (k == "walls") p.walls = std::clamp((float)luaL_checknumber(L, 3), 0.0f, 1.0f); else if (k == "group") p.group = GroupArg(L, 3); else if (k == "position") { p.position = ToVec(L, 3); p.spatial = true; } else return luaL_error(L, "cannot set '%s' on a sound", k.c_str());
    if (live) Audio::Set(id, p); return 0;
}
int ObjPlaySound(lua_State* L) {    // object:play_sound() plays its AudioSource; object:play_sound("Bell" [, options]) any sound, at the object
    auto& o = Object(L, 1); Scene& s = SceneOf(L);
    if (lua_isnoneornil(L, 2)) { auto& a = Need<AudioSource>(L, o, "AudioSource"); if (a.sound.empty()) return luaL_error(L, "the AudioSource of '%s' has no sound", o.name.c_str()); a.started = true; a.Play(s); return PushSound(L, a.voice); }
    SoundParams p; float fade = 0; p.spatial = true; p.position = o.WorldPosition(); ReadSoundOptions(L, 3, p, fade, nullptr); uint64_t id = 0; { id = Audio::Play(SoundArg(L, 2), p, &s, o.id, fade); } return PushSound(L, id);
}
int ObjStopSound(lua_State* L) { Audio::StopObject(&SceneOf(L), Object(L, 1).id, (float)luaL_optnumber(L, 2, 0)); return 0; }

// ---------------------------------------------------------------- humanoids
Humanoid& Figure(lua_State* L, GameObject** at = nullptr) { auto* f = FigureOf(Object(L, 1)); if (!f) luaL_error(L, "neither '%s' nor anything below it is a humanoid", Object(L, 1).name.c_str()); if (at) *at = f; auto* h = f->Get<Humanoid>(); if (!h) { h = f->Add<Humanoid>(); h->automatic = false; } return *h; }
int Part(lua_State* L, int i) { const int b = Human::Find(luaL_checkstring(L, i)); if (b < 0) luaL_error(L, "there is no part of the body named '%s'; there are for example Head, Chest, Left Hand and Right Foot", lua_tostring(L, i)); return b; }
bool Aim(lua_State* L, int i, Vec4& at) { if (lua_isnoneornil(L, i)) return false; at = luaL_testudata(L, i, "object") ? Object(L, i).WorldPosition() : ToVec(L, i); return true; }
int ObjBone(lua_State* L) { const int b = Part(L, 2); auto* f = FigureOf(Object(L, 1)); Vec4 at; if (!f || !BonePlace(*f, b, at)) lua_pushnil(L); else Push(L, at); return 1; }
int ObjLook(lua_State* L) { auto& h = Figure(L); Vec4 at; const bool on = Aim(L, 2, at); h.Aim(h.look, on ? &at : nullptr); return 0; }
int ObjReach(lua_State* L) { const int b = Part(L, 2); if (b != Human::LeftHand && b != Human::RightHand) return luaL_error(L, "only the Left Hand and the Right Hand can reach for something"); auto& h = Figure(L); Vec4 at; const bool on = Aim(L, 3, at); h.Aim(h.hands[b == Human::RightHand], on ? &at : nullptr); return 0; }
GameObject* WithBones(GameObject& o) { if (BonesOf(o)) return &o; for (auto& c : o.children) if (!c->destroyed) if (auto* r = WithBones(*c)) return r; return nullptr; }
int ObjAttach(lua_State* L) {   // object:attach(figure, "Right Hand" [, jump])
    auto &o = Object(L, 1), &to = Object(L, 2); const char* n = luaL_checkstring(L, 3); auto* m = WithBones(to); if (!m) return luaL_error(L, "neither '%s' nor anything below it has bones", to.name.c_str());
    auto& s = BonesOf(*m)->skeleton; int b = Human::Find(n); if (b >= 0) b = s.human[b]; if (b < 0) for (size_t i = 0; i < s.bones.size(); i++) if (!_stricmp(s.bones[i].name.c_str(), n)) { b = (int)i; break; }
    if (b < 0) return luaL_error(L, "'%s' has no bone named '%s'", m->name.c_str(), n); if (!AttachToBone(SceneOf(L), o, *m, b, lua_isnoneornil(L, 4) || lua_toboolean(L, 4))) return luaL_error(L, "'%s' cannot be attached to '%s'", o.name.c_str(), m->name.c_str()); return 0;
}
// object:set_parent(other, keep_place): nil for the top of the scene; keep_place is true if it is left out
int ObjectSetParent(lua_State* L) {
    auto& o = Object(L, 1); GameObject* p = lua_isnoneornil(L, 2) ? nullptr : &Object(L, 2); auto& s = SceneOf(L); if (p && s.net && s.net->state == NetSession::Running && s.net->NetIdOf(o)) return luaL_error(L, "'%s' is shared with other players, so it cannot have a parent", o.name.c_str());
    if (p == &o || (p && p->IsDescendantOf(&o))) return luaL_error(L, "'%s' cannot be below itself", o.name.c_str()); s.SetParent(o, p, lua_isnoneornil(L, 3) || lua_toboolean(L, 3)); lua_settop(L, 1); return 1;
}
int ObjDetach(lua_State* L) { lua_pushboolean(L, DetachFromBone(SceneOf(L), Object(L, 1))); return 1; }
bool InNet(Scene& s) { return s.net && s.net->state == NetSession::Running; }
int ObjTouching(lua_State* L); int ObjIsTouching(lua_State* L); int ObjEvent(lua_State* L);
Navigator& Guide(lua_State* L) { return Need<Navigator>(L, Object(L, 1), "Navigator"); }
int ObjGoTo(lua_State* L) { auto& n = Guide(L); if (luaL_testudata(L, 2, "object")) n.GoTo(Object(L, 2)); else n.GoTo(ToVec(L, 2)); return 0; }
int ObjStopGoing(lua_State* L) { Guide(L).Stop(); return 0; }
int ObjIsGoing(lua_State* L) { auto* n = Object(L, 1).Get<Navigator>(); lua_pushboolean(L, n && n->IsGoing()); return 1; }
// Names from before. Scripts that use them go on working; the reference shows only the new ones.
struct Former { const char *was, *now; }; const Former kFormerMethods[] = { { "play", "play_animation" }, { "seek", "seek_animation" }, { "is_playing", "is_playing_animation" } };
static const luaL_Reg kMethods[] = { { "move", ObjMove }, { "has_tag", ObjHasTag }, { "rotate", ObjRotate }, { "destroy", ObjDestroy }, { "exists", ObjExists }, { "distance_to", ObjDistance }, { "see_whole", ObjSeeWhole }, { "bone", ObjBone }, { "attach", ObjAttach }, { "go_to", ObjGoTo }, { "stop_going", ObjStopGoing }, { "is_going", ObjIsGoing }, { "detach", ObjDetach }, { "set_parent", ObjectSetParent }, { "look", ObjLook }, { "reach", ObjReach }, { "push", ObjPush }, { "shatter", ObjShatter }, { "damage", ObjDamage }, { "emit", ObjEmit }, { "start_particles", ObjStartParticles }, { "stop_particles", ObjStopParticles },
        { "play_animation", ObjPlay }, { "stop_animation", ObjStopAnimation }, { "is_playing_animation", ObjIsPlaying }, { "animations", ObjAnimations }, { "seek_animation", ObjSeek }, { "animation_time", ObjAnimationTime }, { "animation_state", ObjState }, { "set_animation_state", ObjSetState }, { "animation_value", ObjAnimationValue }, { "set_animation_value", ObjSetAnimationValue }, { "play_sound", ObjPlaySound }, { "stop_sound", ObjStopSound },
        { "carve", ObjCarve }, { "has", ObjHas }, { "add", ObjAdd }, { "remove", ObjRemove }, { "components", ObjComponents }, { "get", ObjGet }, { "set", ObjSet }, { "find_child", ObjFindChild }, { "children", ObjChildren }, { "send", ObjSend }, { "touching", ObjTouching }, { "is_touching", ObjIsTouching }, { "event", ObjEvent } };
int ObjIndex(lua_State* L) {
    const char* k = luaL_checkstring(L, 2); for (auto& f : kFormerMethods) if (!strcmp(k, f.was)) k = f.now;
    for (auto& m : kMethods) if (!strcmp(k, m.name)) { lua_pushcfunction(L, m.func); return 1; }
    auto& o = Object(L, 1); auto is = [&](const char* n) { return !strcmp(k, n); };
    static const char* dirs[] = { "right", "up", "forward", "ana" };
    for (int i = 0; i < 4; i++) { if (is(dirs[i])) { Push(L, o.WorldRotation().Col(i)); return 1; } if (!strncmp(k, "local_", 6) && !strcmp(k + 6, dirs[i])) { Push(L, o.transform.rotation.Col(i)); return 1; } }
    if (is("name")) lua_pushstring(L, o.name.c_str());
    else if (is("mine")) { auto& s = SceneOf(L); lua_pushboolean(L, !InNet(s) || s.net->Mine(o)); }
    else if (is("tag")) lua_pushstring(L, o.tag.c_str());
    else if (is("layer")) { auto& c = Need<Collider>(L, o, "Collider"); lua_pushstring(L, c.layer.empty() ? "Default" : c.layer.c_str()); }
    else if (is("active")) lua_pushboolean(L, o.active);
    else if (is("position")) Push(L, o.WorldPosition());
    else if (is("local_position")) Push(L, o.transform.position);
    else if (is("scale")) Push(L, o.transform.scale);
    else if (is("rotation")) Push(L, ToAngles(o.WorldRotation()));
    else if (is("local_rotation")) Push(L, ToAngles(o.transform.rotation));
    else if (is("parent")) Push(L, o.parent);
    else if (is("velocity")) Push(L, Need<Rigidbody>(L, o, "Rigidbody").velocity);
    else if (is("spin")) Push(L, Need<Rigidbody>(L, o, "Rigidbody").Spin());
    else if (is("grounded")) lua_pushboolean(L, Need<Rigidbody>(L, o, "Rigidbody").grounded);
    else if (is("color")) Push(L, Need<Drawable>(L, o, "MeshRenderer").Look().color);
    else if (is("material")) lua_pushstring(L, Need<Drawable>(L, o, "MeshRenderer").material.c_str());
    else if (is("mesh")) lua_pushstring(L, Need<MeshRenderer>(L, o, "MeshRenderer").mesh.c_str());
    else if (is("visible")) lua_pushboolean(L, Need<MeshRenderer>(L, o, "MeshRenderer").enabled);
    else return luaL_error(L, "objects have no field '%s'", k);
    return 1;
}
int ObjNewIndex(lua_State* L) {
    auto& o = Object(L, 1); const char* k = luaL_checkstring(L, 2); auto is = [&](const char* n) { return !strcmp(k, n); };
    if (is("name")) o.name = luaL_checkstring(L, 3);
    else if (is("tag")) o.tag = luaL_optstring(L, 3, "");
    else if (is("layer")) { const std::string n = luaL_optstring(L, 3, ""); Need<Collider>(L, o, "Collider").layer = n == "Default" ? "" : n; }
    else if (is("active")) o.active = lua_toboolean(L, 3);
    else if (is("position")) o.SetWorldPosition(ToVec(L, 3));
    else if (is("local_position")) o.transform.position = ToVec(L, 3);
    else if (is("scale")) o.transform.scale = ScaleArg(L, 3);
    else if (is("rotation")) o.SetWorldRotation(FromAngles(ToPlanes(L, 3)));
    else if (is("local_rotation")) o.transform.rotation = FromAngles(ToPlanes(L, 3));
    else if (is("up")) o.SetUp(ToVec(L, 3)); else if (is("forward")) o.SetForward(ToVec(L, 3)); else if (is("local_up")) o.transform.SetUp(ToVec(L, 3)); else if (is("local_forward")) o.transform.SetForward(ToVec(L, 3));
    else if (is("velocity")) { auto& r = Need<Rigidbody>(L, o, "Rigidbody"); const Vec4 v = ToVec(L, 3); r.velocity = v; if (!r.started) r.startVelocity = v; }      // a body that was just made takes its start values in the next frame
    else if (is("spin")) Need<Rigidbody>(L, o, "Rigidbody").SetSpin(ToPlanes(L, 3));
    else if (is("parent")) {
        GameObject* p = lua_isnil(L, 3) ? nullptr : &Object(L, 3); auto& s = SceneOf(L); if (p && InNet(s) && s.net->NetIdOf(o)) return luaL_error(L, "'%s' is shared with other players, so it cannot have a parent", o.name.c_str());
        if (p == &o || (p && p->IsDescendantOf(&o))) return luaL_error(L, "'%s' cannot be below itself", o.name.c_str()); if (p != o.parent) s.Reparent(o, p);
    }
    else if (is("color")) { Vec4 c = ToVec(L, 3); auto& m = Need<Drawable>(L, o, "MeshRenderer"); m.MakeUnique(); m.color = c; }
    else if (is("material")) { const char* n = luaL_optstring(L, 3, ""); if (*n && !Materials::Find(n)) return luaL_error(L, "there is no material named '%s'", n); Need<Drawable>(L, o, "MeshRenderer").material = n; }
    else if (is("mesh")) { const char* m = luaL_checkstring(L, 3); if (!GetMesh(m)) return luaL_error(L, "there is no mesh named '%s'", m); Need<MeshRenderer>(L, o, "MeshRenderer").mesh = m; }
    else if (is("visible")) Need<MeshRenderer>(L, o, "MeshRenderer").enabled = lua_toboolean(L, 3);
    else return luaL_error(L, "cannot set '%s' on an object", k);
    return 0;
}
int ObjEq(lua_State* L) { lua_pushboolean(L, ((Handle*)luaL_checkudata(L, 1, "object"))->id == ((Handle*)luaL_checkudata(L, 2, "object"))->id); return 1; }
int ObjStr(lua_State* L) { auto* o = Runtime(L).scene ? TryObject(L, 1) : nullptr; lua_pushfstring(L, "object '%s'", o ? o->name.c_str() : "(destroyed)"); return 1; }

// ---------------------------------------------------------------- physics questions
void ReadOptions(lua_State* L, int i, QueryFilter& f, float* radius, Mat4* rotation) {
    if (lua_isnoneornil(L, i)) return;
    luaL_checktype(L, i, LUA_TTABLE); int top = lua_gettop(L);
    for (lua_pushnil(L); lua_next(L, i); lua_settop(L, top + 1)) {
        std::string k = lua_type(L, top + 1) == LUA_TSTRING ? lua_tostring(L, top + 1) : "?"; int v = top + 2;
        if (k == "ignore") {
            if (!lua_istable(L, v)) { if (auto* o = TryObject(L, v)) f.ignore.push_back(o); }
            else for (lua_Integer n = 1; lua_rawgeti(L, v, n) != LUA_TNIL; n++) { if (auto* o = TryObject(L, lua_gettop(L))) f.ignore.push_back(o); lua_settop(L, v); }
        }
        else if (k == "triggers") f.triggers = lua_toboolean(L, v);
        else if (k == "layers") f.layers = luaL_checkstring(L, v); else if (k == "not_layers") f.notLayers = luaL_checkstring(L, v);
        else if (k == "radius" && radius) *radius = std::max(0.0f, (float)luaL_checknumber(L, v));
        else if (k == "rotation" && rotation) {
            luaL_checktype(L, v, LUA_TTABLE); Angles6 a;
            for (int p = 0; p < 6; p++) { if (lua_getfield(L, v, kPlaneNames[p]) != LUA_TNIL) a.a[p] = (float)luaL_checknumber(L, -1); lua_settop(L, v); }
            *rotation = FromAngles(a);
        }
        else luaL_error(L, "unknown option '%s'; this function knows ignore, triggers, layers, not_layers%s%s", k.c_str(), radius ? ", radius" : "", rotation ? ", rotation" : "");
    }
    lua_settop(L, top);
}
void Push(lua_State* L, const RayHit& h) {
    lua_newtable(L); Push(L, h.object); lua_setfield(L, -2, "object"); Push(L, h.point); lua_setfield(L, -2, "point");
    Push(L, h.normal); lua_setfield(L, -2, "normal"); lua_pushnumber(L, h.distance); lua_setfield(L, -2, "distance");
}
void PushList(lua_State* L, const std::vector<GameObject*>& v) { lua_newtable(L); for (size_t i = 0; i < v.size(); i++) { Push(L, v[i]); lua_rawseti(L, -2, (lua_Integer)i + 1); } }
int Ray(lua_State* L, bool all) {               // (from, direction [, distance] [, options])
    Vec4 from = ToVec(L, 1), dir = ToVec(L, 2); float distance = 1000, radius = 0; QueryFilter f; int options = 4;
    if (lua_istable(L, 3)) options = 3; else distance = (float)luaL_optnumber(L, 3, 1000);
    ReadOptions(L, options, f, &radius, nullptr);
    if (!(Length(dir) > 0)) return luaL_error(L, "the direction of a ray cannot be zero");
    auto hits = RaycastAll(SceneOf(L), from, dir, distance, radius, f);
    if (!all) { if (hits.empty()) lua_pushnil(L); else Push(L, hits[0]); return 1; }
    lua_newtable(L); for (size_t i = 0; i < hits.size(); i++) { Push(L, hits[i]); lua_rawseti(L, -2, (lua_Integer)i + 1); } return 1;
}
int PhysRaycast(lua_State* L) { return Ray(L, false); }
// gizmos: lines that only the editor shows
Vec4 GizmoColor(lua_State* L, int i) { return lua_isnoneornil(L, i) ? Gizmos::kYellow : ToVec(L, i); } float GizmoTime(lua_State* L, int i) { return (float)luaL_optnumber(L, i, 0); }
int GizmoLine(lua_State* L) { const Vec4 a = ToVec(L, 1), b = ToVec(L, 2), c = GizmoColor(L, 3); Gizmos::Line(SceneOf(L), a, b, c, GizmoTime(L, 4)); return 0; }
int GizmoRay(lua_State* L) { const Vec4 a = ToVec(L, 1), b = ToVec(L, 2), c = GizmoColor(L, 3); Gizmos::Ray(SceneOf(L), a, b, c, GizmoTime(L, 4)); return 0; }
int GizmoPoint(lua_State* L) { const Vec4 a = ToVec(L, 1), c = GizmoColor(L, 2); Gizmos::Point(SceneOf(L), a, c, GizmoTime(L, 3)); return 0; }
int GizmoSphere(lua_State* L) { const Vec4 a = ToVec(L, 1); const float r = (float)luaL_checknumber(L, 2); const Vec4 c = GizmoColor(L, 3); Gizmos::Sphere(SceneOf(L), a, r, c, GizmoTime(L, 4)); return 0; }
int GizmoClear(lua_State* L) { Gizmos::Clear(SceneOf(L)); return 0; }
int GizmoRaycast(lua_State* L) {               // (from, direction [, distance] [, options] [, seconds])
    const Vec4 from = ToVec(L, 1), dir = ToVec(L, 2); float distance = 1000, radius = 0; QueryFilter f; int options = 4; if (lua_istable(L, 3)) options = 3; else distance = (float)luaL_optnumber(L, 3, 1000);
    float seconds = 0; if (options == 4 && lua_type(L, 4) == LUA_TNUMBER) seconds = GizmoTime(L, 4); else { ReadOptions(L, options, f, &radius, nullptr); seconds = GizmoTime(L, options + 1); }
    if (!(Length(dir) > 0)) return luaL_error(L, "the direction of a ray cannot be zero"); RayHit h; if (Gizmos::Raycast(SceneOf(L), from, dir, distance, h, radius, f, seconds)) Push(L, h); else lua_pushnil(L); return 1;
}
int PhysRaycastAll(lua_State* L) { return Ray(L, true); }
int PhysOverlapSphere(lua_State* L) { Vec4 c = ToVec(L, 1); float r = (float)luaL_checknumber(L, 2); QueryFilter f; ReadOptions(L, 3, f, nullptr, nullptr); PushList(L, OverlapSphere(SceneOf(L), c, r, f)); return 1; }
int PhysOverlapBox(lua_State* L) { Vec4 c = ToVec(L, 1), s = ScaleArg(L, 2); QueryFilter f; Mat4 r; ReadOptions(L, 3, f, nullptr, &r); PushList(L, OverlapBox(SceneOf(L), c, s, r, f)); return 1; }
int ObjTouching(lua_State* L) { auto& o = Object(L, 1); Need<Collider>(L, o, "Collider"); PushList(L, Touching(SceneOf(L), o)); return 1; }
int ObjIsTouching(lua_State* L) { auto &a = Object(L, 1), &b = Object(L, 2); Need<Collider>(L, a, "Collider"); Need<Collider>(L, b, "Collider"); lua_pushboolean(L, AreTouching(SceneOf(L), a, b)); return 1; }

int PhysLayersCollide(lua_State* L) {           // (a, b [, on]): whether two collision layers collide; changes it until the game ends
    const char *a = luaL_checkstring(L, 1), *b = luaL_checkstring(L, 2); if (!lua_isnoneornil(L, 3)) Layers::Set(a, b, lua_toboolean(L, 3)); lua_pushboolean(L, Layers::Collide(a, b)); return 1;
}
int PhysPath(lua_State* L) {                    // (from, to [, options]): list of places, and whether it leads all the way
    Vec4 from, to; if (!Aim(L, 1, from) || !Aim(L, 2, to)) return luaL_error(L, "say from where to where: two objects or places"); PathOptions o; for (int i : { 1, 2 }) if (luaL_testudata(L, i, "object")) { auto& x = Object(L, i); o.ignore.push_back(&x); if (i == 1) o.as = x.Get<Collider>(); }
    if (!lua_isnoneornil(L, 3)) {
        luaL_checktype(L, 3, LUA_TTABLE); lua_settop(L, 3);
        for (lua_pushnil(L); lua_next(L, 3); lua_settop(L, 4)) {
            const std::string k = lua_type(L, 4) == LUA_TSTRING ? lua_tostring(L, 4) : "?"; auto number = [&](float low) { return std::max(low, (float)luaL_checknumber(L, 5)); };
            if (k == "radius") o.radius = number(0.01f); else if (k == "height") o.height = number(0.02f); else if (k == "step") o.step = number(0); else if (k == "cell") o.cell = number(0.1f); else if (k == "fly") o.fly = lua_toboolean(L, 5); else if (k == "along_w") o.alongW = lua_toboolean(L, 5);
            else if (k == "ignore") { if (!lua_istable(L, 5)) { if (auto* x = TryObject(L, 5)) o.ignore.push_back(x); } else for (lua_Integer n = 1; lua_rawgeti(L, 5, n) != LUA_TNIL; n++) { if (auto* x = TryObject(L, 6)) o.ignore.push_back(x); lua_settop(L, 5); } }
            else return luaL_error(L, "unknown option '%s'; physics.path knows radius, height, step, cell, fly, along_w, ignore", k.c_str());
        }
    }
    const Path p = FindPath(SceneOf(L), from, to, o); lua_newtable(L); for (size_t i = 0; i < p.points.size(); i++) { Push(L, p.points[i]); lua_rawseti(L, -2, (lua_Integer)i + 1); } lua_pushboolean(L, p.complete); return 2;
}

// ---------------------------------------------------------------- events
using EventRef = std::shared_ptr<ScriptEvent>;
struct Connection { std::weak_ptr<ScriptEvent> event; int id; };
void Push(lua_State* L, const EventRef& e) { new (lua_newuserdatauv(L, sizeof(EventRef), 0)) EventRef(e); luaL_setmetatable(L, "event"); }
EventRef& ToEvent(lua_State* L, int i) { return *(EventRef*)luaL_checkudata(L, i, "event"); }
int EventGc(lua_State* L) { ToEvent(L, 1).~EventRef(); return 0; }
int EventNew(lua_State* L) {                    // event("name"): the same event for every script; event(): a new one without a name
    auto& rt = Runtime(L); const char* n = luaL_optstring(L, 1, nullptr);
    Push(L, rt.Event(n ? std::string("scene/") + n : "", n ? n : "unnamed")); return 1;
}
int ObjEvent(lua_State* L) { auto& o = Object(L, 1); const char* n = luaL_checkstring(L, 2); Push(L, Runtime(L).Event(std::to_string(o.id) + "/" + n, o.name + "." + n)); return 1; }
int Connect(lua_State* L, bool once) {
    EventRef e = ToEvent(L, 1); luaL_checktype(L, 2, LUA_TFUNCTION); auto& rt = Runtime(L);
    Connection c{ e, 0 };
    if (rt.scene) {                             // without a scene the script is only being checked
        if (!rt.current) return luaL_error(L, "events can only be connected while the game runs");
        lua_pushvalue(L, 2); c.id = e->nextId++; e->listeners.push_back({ c.id, luaL_ref(L, LUA_REGISTRYINDEX), rt.current, once });
    }
    new (lua_newuserdatauv(L, sizeof(Connection), 0)) Connection(c); luaL_setmetatable(L, "connection"); return 1;
}
int EventConnect(lua_State* L) { return Connect(L, false); }
int EventOnce(lua_State* L) { return Connect(L, true); }
bool Remove(lua_State* L, ScriptEvent& e, int id) {
    for (size_t i = 0; i < e.listeners.size(); i++) if (e.listeners[i].id == id) { luaL_unref(L, LUA_REGISTRYINDEX, e.listeners[i].function); e.listeners.erase(e.listeners.begin() + i); return true; }
    return false;
}
int EventFire(lua_State* L) {                   // event:fire(...) or event(...); returns how many functions ran
    EventRef e = ToEvent(L, 1); auto& rt = Runtime(L); int args = lua_gettop(L) - 1, calls = 0;
    if (!rt.scene) return 0;
    if (rt.firing >= 20) return luaL_error(L, "the event '%s' keeps firing itself", e->name.c_str());
    struct Depth { int& d; Depth(int& x) : d(x) { d++; } ~Depth() { d--; } } depth(rt.firing);
    std::vector<int> ids; for (auto& l : e->listeners) ids.push_back(l.id);        // the list may change while it runs
    for (int id : ids) {
        auto it = std::find_if(e->listeners.begin(), e->listeners.end(), [&](auto& l) { return l.id == id; });
        if (it == e->listeners.end() || it->owner->failed || it->owner->removed || it->owner->owner->destroyed) continue;
        LuaScript* c = it->owner; luaL_checkstack(L, args + 4, "too many arguments"); lua_rawgeti(L, LUA_REGISTRYINDEX, it->function);
        if (it->once) Remove(L, *e, id);
        for (int i = 0; i < args; i++) lua_pushvalue(L, 2 + i);
        c->Call(args); calls++;
    }
    if (!e->key.empty() && rt.scene->HasListeners(e->key)) { Json a = Json::MakeArray(); for (int i = 0; i < args; i++) a.arr.push_back(ToCpp(L, 2 + i)); calls += rt.scene->CallListeners(e->key, a); }      // C++ components
    lua_pushinteger(L, calls); return 1;
}
int EventIndex(lua_State* L) {
    EventRef& e = ToEvent(L, 1); const char* k = luaL_checkstring(L, 2);
    if (!strcmp(k, "fire")) lua_pushcfunction(L, EventFire); else if (!strcmp(k, "connect")) lua_pushcfunction(L, EventConnect); else if (!strcmp(k, "once")) lua_pushcfunction(L, EventOnce);
    else if (!strcmp(k, "name")) lua_pushstring(L, e->name.c_str()); else if (!strcmp(k, "listeners")) lua_pushinteger(L, (lua_Integer)e->listeners.size());
    else return luaL_error(L, "events have no field '%s'; use fire, connect, once, name or listeners", k);
    return 1;
}
int EventEq(lua_State* L) { lua_pushboolean(L, ToEvent(L, 1) == ToEvent(L, 2)); return 1; }
int EventStr(lua_State* L) { lua_pushfstring(L, "event '%s'", ToEvent(L, 1)->name.c_str()); return 1; }
int ConnectionGc(lua_State* L) { ((Connection*)luaL_checkudata(L, 1, "connection"))->~Connection(); return 0; }
int Disconnect(lua_State* L) { auto* c = (Connection*)luaL_checkudata(L, 1, "connection"); auto e = c->event.lock(); lua_pushboolean(L, e && Remove(L, *e, c->id)); return 1; }

// ---------------------------------------------------------------- multiplayer
Json ToJson(lua_State* L, int i, int depth) {
    i = lua_absindex(L, i); luaL_checkstack(L, 8, "too much to send"); if (depth > 8) luaL_error(L, "this table is nested too deeply to be sent");
    switch (lua_type(L, i)) {
    case LUA_TNIL: return Json(); case LUA_TBOOLEAN: return Json((bool)lua_toboolean(L, i)); case LUA_TNUMBER: { const double n = lua_tonumber(L, i); if (!std::isfinite(n)) luaL_error(L, "this number is not finite and cannot be sent"); return Json(n); }
    case LUA_TSTRING: { size_t n; const char* t = lua_tolstring(L, i, &n); return Json(std::string(t, n)); }
    case LUA_TTABLE: {
        Json r = Json::MakeObject(), list = Json::MakeArray(); const size_t n = lua_rawlen(L, i); for (size_t k = 1; k <= n; k++) { lua_rawgeti(L, i, (lua_Integer)k); list.arr.push_back(ToJson(L, -1, depth + 1)); lua_pop(L, 1); } r.Set("l", list); Json map = Json::MakeObject();
        for (lua_pushnil(L); lua_next(L, i); lua_pop(L, 1)) { if (lua_type(L, -2) == LUA_TSTRING) map.Set(lua_tostring(L, -2), ToJson(L, -1, depth + 1)); else if (!lua_isinteger(L, -2) || lua_tointeger(L, -2) < 1 || (size_t)lua_tointeger(L, -2) > n) luaL_error(L, "tables that are sent are lists, or have names as keys"); }
        r.Set("m", map); return r;
    }
    default:
        if (luaL_testudata(L, i, "vec4")) { const Vec4 v = ToVec(L, i); Json r = Json::MakeObject(), a = Json::MakeArray(); for (int k = 0; k < 4; k++) a.arr.push_back(v[k]); r.Set("v", a); return r; }
        if (luaL_testudata(L, i, "object")) { auto& s = SceneOf(L); auto* o = TryObject(L, i); Json r = Json::MakeObject(); uint64_t id = o && s.net ? s.net->NetIdOf(*o) : 0; const bool alone = !s.net || s.net->state != NetSession::Running; if (o && !id && !alone) for (auto& p : s.net->players) if (s.net->PlayerObject(s, p.id) == o) id = 1ull << 48 | (uint64_t)p.id;
            if (o && !id && !alone) luaL_error(L, "'%s' is not shared with the other players; give it a NetworkObject", o->name.c_str()); r.Set("o", std::to_string(id ? id : o ? o->id : 0)); return r; }
        luaL_error(L, "a %s cannot be sent to other players", luaL_typename(L, i)); return Json();
    }
}
void PushJson(lua_State* L, const Json& j) {
    luaL_checkstack(L, 8, "too much was received");
    switch (j.type) {
    case Json::Bool: lua_pushboolean(L, j.num != 0); break; case Json::String: lua_pushlstring(L, j.str.data(), j.str.size()); break;
    case Json::Number: if (j.num == std::floor(j.num) && std::fabs(j.num) < 1e15) lua_pushinteger(L, (lua_Integer)j.num); else lua_pushnumber(L, j.num); break;
    case Json::Object: {
        if (auto* v = j.Find("v"); v && v->arr.size() == 4) { Vec4 r; for (int i = 0; i < 4; i++) r[i] = v->arr[i].FloatOr(0); Push(L, r); break; }
        if (auto* o = j.Find("o")) { auto& s = SceneOf(L); const uint64_t id = strtoull(o->str.c_str(), nullptr, 10); Push(L, !s.net || s.net->state != NetSession::Running ? s.Find(id) : id >> 48 ? s.net->PlayerObject(s, (int)(id & 255)) : s.net->ByNetId(s, id)); break; }
        lua_newtable(L); if (auto* l = j.Find("l")) for (size_t i = 0; i < l->arr.size(); i++) { PushJson(L, l->arr[i]); lua_rawseti(L, -2, (lua_Integer)i + 1); } if (auto* m = j.Find("m")) for (auto& kv : m->obj) { PushJson(L, kv.second); lua_setfield(L, -2, kv.first.c_str()); } break;
    }
    default: lua_pushnil(L);
    }
}
int Answer(lua_State* L, bool ok, const std::string& e) { lua_pushboolean(L, ok); if (ok) return 1; lua_pushstring(L, e.c_str()); return 2; }
int NetHost(lua_State* L) { std::string e; const int p = (int)luaL_optinteger(L, 1, NetSession::kPort); if (p < 1 || p > 65535) return luaL_error(L, "a port is a number from 1 to 65535"); auto& s = SceneOf(L); return Answer(L, Net::Host(s, p, luaL_optstring(L, 2, ""), e), e); }
int NetJoin(lua_State* L) { std::string e; auto& s = SceneOf(L); return Answer(L, Net::Join(s, luaL_checkstring(L, 1), luaL_optstring(L, 2, ""), e), e); }
int NetLeave(lua_State* L) { Net::Leave(SceneOf(L)); return 0; }
int NetState(lua_State* L) { auto& s = SceneOf(L); lua_pushstring(L, !s.net || (s.net->state == NetSession::Ended && s.net->error.empty()) ? "alone" : s.net->state == NetSession::Joining ? "joining" : s.net->state == NetSession::Running ? s.net->IsHost() ? "hosting" : "joined" : "failed"); if (!s.net || s.net->error.empty()) return 1; lua_pushstring(L, s.net->error.c_str()); return 2; }
int NetActive(lua_State* L) { lua_pushboolean(L, InNet(SceneOf(L))); return 1; }
int NetIsHost(lua_State* L) { auto& s = SceneOf(L); lua_pushboolean(L, !InNet(s) || s.net->IsHost()); return 1; }
int NetMe(lua_State* L) { auto& s = SceneOf(L); lua_pushinteger(L, InNet(s) ? s.net->me : 1); return 1; }
int NetPlayers(lua_State* L) {                  // a list of { id, name, ping, object }
    auto& s = SceneOf(L); lua_newtable(L); std::vector<NetSession::Player> all; if (InNet(s)) all = s.net->players; else all.push_back({ 1, "Player 1", 0 }); int n = 0;
    for (auto& p : all) { lua_newtable(L); lua_pushinteger(L, p.id); lua_setfield(L, -2, "id"); lua_pushstring(L, p.name.c_str()); lua_setfield(L, -2, "name"); lua_pushnumber(L, p.ping); lua_setfield(L, -2, "ping"); Push(L, InNet(s) ? s.net->PlayerObject(s, p.id) : Net::LocalPlayer(s)); lua_setfield(L, -2, "object"); lua_rawseti(L, -2, ++n); }
    return 1;
}
int NetPlayer(lua_State* L) { auto& s = SceneOf(L); const int id = (int)luaL_optinteger(L, 1, InNet(s) ? s.net->me : 1); Push(L, InNet(s) ? s.net->PlayerObject(s, id) : id == 1 ? Net::LocalPlayer(s) : nullptr); return 1; }
const char* MessageName(lua_State* L, int i) { const char* n = luaL_checkstring(L, i); if (!*n || strlen(n) > 64) luaL_error(L, "a name has 1 to 64 letters"); return n; }
int SendFrom(lua_State* L, int to, int name) {
    auto& s = SceneOf(L); const char* n = MessageName(L, name); Json a = Json::MakeArray(); for (int i = name + 1; i <= lua_gettop(L); i++) a.arr.push_back(ToJson(L, i)); if (a.Dump().size() > 60000) return luaL_error(L, "this is too much for one message");
    if (InNet(s)) { const auto net = s.net; net->Send(s, n, a, to); } else if (to <= 1) { a.arr.insert(a.arr.begin(), Json(1)); Scripts::Fire(s, std::string("net/") + n, a); } return 0;
}
int NetSend(lua_State* L) { return SendFrom(L, 0, 1); }
int NetSendTo(lua_State* L) { const int to = (int)luaL_checkinteger(L, 1); if (to < 1 || to > 255) return luaL_error(L, "there is no player %d", to); return SendFrom(L, to, 2); }
int Listen(lua_State* L, const char* kind) { std::string n = MessageName(L, 1); luaL_checktype(L, 2, LUA_TFUNCTION); lua_settop(L, 2); Push(L, Runtime(L).Event(kind + n, n)); lua_replace(L, 1); return Connect(L, false); }
int NetOn(lua_State* L) { return Listen(L, "net/"); }
int NetOnChange(lua_State* L) { return Listen(L, "value/"); }
int NetSet(lua_State* L) {
    auto& s = SceneOf(L); const std::string n = MessageName(L, 1); luaL_checkany(L, 2); const Json j = ToJson(L, 2); if (j.Dump().size() > 60000) return luaL_error(L, "this is too much for one value");
    if (!s.net) s.net = NetSession::Host(""); const auto net = s.net; net->Set(s, n, j); return 0;      // alone it works the same way
}
int NetGet(lua_State* L) { auto& s = SceneOf(L); const char* n = luaL_checkstring(L, 1); if (s.net) if (auto i = s.net->Values().find(n); i != s.net->Values().end()) { PushJson(L, i->second); return 1; } lua_settop(L, 2); return 1; }
int NetShare(lua_State* L) { auto& o = Object(L, 1); if (o.parent) return luaL_error(L, "only objects without a parent can be shared"); Net::Share(SceneOf(L), o); lua_settop(L, 1); return 1; }
int NetTake(lua_State* L) { auto& o = Object(L, 1); auto& s = SceneOf(L); lua_pushboolean(L, !InNet(s) || s.net->Take(s, o)); return 1; }
int NetOwner(lua_State* L) { auto& o = Object(L, 1); auto& s = SceneOf(L); const int w = InNet(s) ? s.net->OwnerOf(o) : 0; lua_pushinteger(L, w ? w : InNet(s) ? s.net->me : 1); return 1; }

// ---------------------------------------------------------------- scene, input, game
int SceneFind(lua_State* L) { Push(L, SceneOf(L).Find(std::string(luaL_checkstring(L, 1)))); return 1; }
int PushAll(lua_State* L, const std::vector<GameObject*>& r) { lua_newtable(L); for (size_t i = 0; i < r.size(); i++) { Push(L, r[i]); lua_rawseti(L, -2, (lua_Integer)i + 1); } return 1; }
int SceneFindAll(lua_State* L) { return PushAll(L, SceneOf(L).FindAll(luaL_checkstring(L, 1))); }
int SceneFindWithTag(lua_State* L) { Push(L, SceneOf(L).FindWithTag(luaL_checkstring(L, 1))); return 1; }
int SceneFindWithComponent(lua_State* L) { Push(L, SceneOf(L).FindWithComponent(luaL_checkstring(L, 1))); return 1; }
int SceneFindAllWithComponent(lua_State* L) { return PushAll(L, SceneOf(L).FindAllWithComponent(luaL_checkstring(L, 1))); }
int SceneFindAllWithTag(lua_State* L) { return PushAll(L, SceneOf(L).FindAllWithTag(luaL_checkstring(L, 1))); }
// Names that scripts did not set themselves. main_camera is looked up anew each time, since the camera can change.
int GlobalIndex(lua_State* L) { const char* k = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : ""; if (strcmp(k, "main_camera") || !Runtime(L).scene) lua_pushnil(L); else Push(L, SceneOf(L).MainCamera()); return 1; }
int SceneLoad(lua_State* L) { SceneOf(L).LoadScene(luaL_checkstring(L, 1)); return 0; }
int SceneTime(lua_State* L) { lua_pushnumber(L, SceneOf(L).time); return 1; }
int SceneName(lua_State* L) { lua_pushstring(L, SceneOf(L).name.c_str()); return 1; }
int SceneGet(lua_State* L) { const char* f = luaL_checkstring(L, 1); FieldVisitor v(L, f, 0); SceneOf(L).env.Reflect(v); return v.found ? 1 : luaL_error(L, "scenes have no setting '%s'", f); }
int SceneSet(lua_State* L) { const char* f = luaL_checkstring(L, 1); luaL_checkany(L, 2); FieldVisitor v(L, f, 2); SceneOf(L).env.Reflect(v); return v.found ? 0 : luaL_error(L, "scenes have no setting '%s'", f); }
int SceneLabel(lua_State* L) { lua_settop(L, 3); const char* t = luaL_tolstring(L, 1, nullptr); Vec4 at; if (!Aim(L, 2, at)) return luaL_error(L, "say where the text belongs: an object or a place"); SceneOf(L).labels.push_back({ at, t, lua_isnoneornil(L, 3) ? Vec4(1, 1, 1, 1) : ToVec(L, 3) }); return 0; }
int SceneSpawn(lua_State* L) {
    Scene& s = SceneOf(L); luaL_checktype(L, 1, LUA_TTABLE); lua_settop(L, 1);
    auto field = [&](const char* k) { lua_settop(L, 1); return lua_getfield(L, 1, k) != LUA_TNIL; };
    std::string mesh = "Tesseract"; Vec4 pos, scale(1, 1, 1, 1), color(0.8f, 0.8f, 0.82f, 1);
    if (field("mesh")) mesh = luaL_checkstring(L, 2);
    if (!GetMesh(mesh)) return luaL_error(L, "there is no mesh named '%s'", mesh.c_str());
    std::string material = field("material") ? luaL_checkstring(L, 2) : "";
    if (!material.empty() && !Materials::Find(material)) return luaL_error(L, "there is no material named '%s'", material.c_str());
    if (field("position")) pos = ToVec(L, 2);
    if (field("scale")) scale = ScaleArg(L, 2);
    const bool own = field("color") || !material.empty(); if (field("color")) color = ToVec(L, 2);
    std::string name = field("name") ? luaL_checkstring(L, 2) : mesh, script = field("script") ? luaL_checkstring(L, 2) : "";
    bool physics = field("physics") && lua_toboolean(L, 2), solid = physics || (field("solid") && lua_toboolean(L, 2));
    GameObject* o = own || mesh.find('#') != std::string::npos ? nullptr : Models::Place(s, mesh, nullptr, solid);     // 3D models bring their own looks
    if (o) o->name = name; else {
        o = s.Create(name); auto* m = o->Add<MeshRenderer>(); m->mesh = mesh; m->color = color; m->material = material;
        if (solid) o->Add<Collider>()->shape = Collider::For(mesh);
    }
    o->transform.position = pos; o->transform.scale = scale;
    if (physics) o->Add<Rigidbody>();
    if (!script.empty()) o->Add<LuaScript>()->script = script;
    lua_settop(L, 1); Push(L, o); return 1;
}
// prefab("Bullet") as a property: the Inspector shows a field for prefabs. The script gets the name.
int PrefabNew(lua_State* L) { const char* n = luaL_optstring(L, 1, ""); lua_newtable(L); lua_pushstring(L, n); lua_setfield(L, -2, "prefab"); return 1; }
// The name of a prefab or an object to copy, the place, and maybe six angles or an object that is turned the same way.
int SceneSpawnPrefab(lua_State* L) {
    auto turn = [&](GameObject* o) {
        if (lua_isnoneornil(L, 3)) return; if (luaL_testudata(L, 3, "object")) { o->SetWorldRotation(Object(L, 3).WorldRotation()); return; }
        o->SetWorldRotation(FromAngles(ToPlanes(L, 3)));
    };
    if (!lua_isnoneornil(L, 3) && !luaL_testudata(L, 3, "object")) luaL_checktype(L, 3, LUA_TTABLE);
    if (luaL_testudata(L, 1, "object")) { auto& from = Object(L, 1); const Vec4 at = lua_isnoneornil(L, 2) ? from.WorldPosition() : ToVec(L, 2); auto* o = lua_isnoneornil(L, 3) ? SceneOf(L).SpawnPrefab(from, at) : SceneOf(L).SpawnPrefab(from, at, luaL_testudata(L, 3, "object") ? Object(L, 3).WorldRotation() : FromAngles(ToPlanes(L, 3))); Push(L, o); return 1; }
    if (lua_istable(L, 1)) { lua_getfield(L, 1, "prefab"); lua_replace(L, 1); } if (lua_type(L, 1) == LUA_TSTRING && !*lua_tostring(L, 1)) return luaL_error(L, "no prefab is chosen");
    std::string n = luaL_checkstring(L, 1), text, err; Json j;
    if (n.find("..") != std::string::npos || !ReadTextFile(Assets::Root() + "/prefabs/" + n + ".prefab4d", text)) return luaL_error(L, "there is no prefab named '%s'", n.c_str());
    if (!Json::Parse(text, j, err)) return luaL_error(L, "prefab '%s' is damaged", n.c_str());
    GameObject* o = SceneOf(L).Instantiate(j); if (!lua_isnoneornil(L, 2)) o->transform.position = ToVec(L, 2); turn(o); SceneOf(L).Wake(*o);
    Push(L, o); return 1;
}
int ReadKey(lua_State* L) { const char* n = luaL_checkstring(L, 1); Key k = Input::FromName(n); if (k == Key::Count) luaL_error(L, "unknown key or action '%s'", n); return (int)k; }
int HandArg(lua_State* L) { static const char* const names[] = { "left", "right", nullptr }; return luaL_checkoption(L, 1, "right", names); }
int VrActive(lua_State* L) { lua_pushboolean(L, VR::IsActive()); return 1; }
int PushPose(lua_State* L, const VR::Pose& p) { if (!p.tracked) { lua_pushnil(L); return 1; } Push(L, p.pos); Push(L, p.rot.Col(2)); Push(L, p.rot.Col(1)); return 3; }   // position, forward, up
int VrHead(lua_State* L) { return PushPose(L, VR::HeadInScene(SceneOf(L))); }
int VrHand(lua_State* L) { return PushPose(L, VR::HandInScene(SceneOf(L), HandArg(L))); }
int VrAim(lua_State* L) { return PushPose(L, VR::HandInScene(SceneOf(L), HandArg(L), true)); }
int VrTrigger(lua_State* L) { lua_pushnumber(L, VR::Get().hands[HandArg(L)].trigger); return 1; }
int VrGrip(lua_State* L) { lua_pushnumber(L, VR::Get().hands[HandArg(L)].squeeze); return 1; }
int VrStick(lua_State* L) { auto& h = VR::Get().hands[HandArg(L)]; lua_pushnumber(L, h.x); lua_pushnumber(L, h.y); return 2; }
int VrButton(lua_State* L) {
    static const char* const names[] = { "a", "b", "x", "y", "left_stick", "right_stick", "menu", nullptr }; auto& v = VR::Get(); auto &l = v.hands[0], &r = v.hands[1];
    const bool on[] = { r.primary, r.secondary, l.primary, l.secondary, l.stick, r.stick, v.menu }; lua_pushboolean(L, on[luaL_checkoption(L, 1, nullptr, names)]); return 1;
}
int VrPassthrough(lua_State* L) { lua_pushboolean(L, VR::Get().passthrough); return 1; }
int VrScan(lua_State* L) { auto& v = VR::Get(); v.wantRoom = v.scanRoom = true; return 0; }
int VrRoom(lua_State* L) {                     // a list of { label, position, size }, in the scene; empty without a scan
    auto& v = VR::Get(); v.wantRoom = v.active; const VR::Rig rig = VR::RigOf(SceneOf(L)); lua_newtable(L); int n = 0; if (rig.valid) for (auto& p : v.room) {
        lua_newtable(L); lua_pushstring(L, p.label.c_str()); lua_setfield(L, -2, "label"); Push(L, VR::InScene(rig, p.pose).pos); lua_setfield(L, -2, "position"); Push(L, p.size); lua_setfield(L, -2, "size"); lua_rawseti(L, -2, ++n); }
    return 1;
}
int VrBare(lua_State* L) { lua_pushboolean(L, VR::Get().hands[HandArg(L)].bare); return 1; }
const char* const kFingers[] = { "index", "middle", "ring", "little", nullptr };
int VrPinch(lua_State* L) { auto& h = VR::Get().hands[HandArg(L)]; int f = luaL_checkoption(L, 2, "index", kFingers); lua_pushnumber(L, h.bare ? h.pinch[f] : f == 0 ? h.trigger : 0); return 1; }
int VrFinger(lua_State* L) {                    // where the tip of a finger is; nil without a bare hand
    static const char* const names[] = { "thumb", "index", "middle", "ring", "little", "palm", "wrist", nullptr }; auto& h = VR::Get().hands[HandArg(L)]; int f = luaL_checkoption(L, 2, "index", names);
    if (!h.bare) { lua_pushnil(L); return 1; } return PushPose(L, VR::InScene(VR::RigOf(SceneOf(L)), h.joints[f == 5 ? VR::Palm : f == 6 ? VR::Wrist : VR::ThumbTip + 5 * f]));
}
int VrVibrate(lua_State* L) { VR::Vibrate(HandArg(L), (float)luaL_optnumber(L, 2, 0.5), (float)luaL_optnumber(L, 3, 0.1)); return 0; }
// input.down and input.pressed take the name of an action or of a key.
int InputDown(lua_State* L) { const std::string n = luaL_checkstring(L, 1); const bool action = Actions::Exists(n), on = action ? Actions::Down(n) : Input::Down((Key)ReadKey(L)); lua_pushboolean(L, (action ? SceneOf(L).IsPlaying() : SceneOf(L).gameInput) && on); return 1; }
int InputPressed(lua_State* L) { const std::string n = luaL_checkstring(L, 1); const bool action = Actions::Exists(n), on = action ? Actions::Pressed(n) : Input::Pressed((Key)ReadKey(L)); lua_pushboolean(L, (action ? SceneOf(L).IsPlaying() : SceneOf(L).gameInput) && on); return 1; }
Actions::Action& ReadAction(lua_State* L) { auto* a = Actions::Current().Find(luaL_checkstring(L, 1)); if (!a) luaL_error(L, "there is no action '%s'. Add it in Window > Input", lua_tostring(L, 1)); return *a; }
int InputValue(lua_State* L) { auto& a = ReadAction(L); const auto v = SceneOf(L).IsPlaying() ? Actions::Value(a.name.c_str()) : Actions::Amount(); lua_pushnumber(L, v.held); lua_pushnumber(L, v.moved); return 2; }
int InputLabel(lua_State* L) { auto& a = ReadAction(L); std::string t = Actions::Hint(a.name.c_str(), Input::LastUsed()); if (t.empty()) t = Actions::Hint(a.name.c_str(), Device::Desk); lua_pushstring(L, t.c_str()); return 1; }
int InputBindings(lua_State* L) { auto& a = ReadAction(L); lua_newtable(L); for (size_t i = 0; i < a.bindings.size(); i++) { lua_pushstring(L, Actions::Text(a.bindings[i]).c_str()); lua_rawseti(L, -2, (int)i + 1); } return 1; }
int InputBind(lua_State* L) {
    ReadAction(L); luaL_checktype(L, 2, LUA_TTABLE); const int n = (int)std::min<lua_Integer>((lua_Integer)lua_rawlen(L, 2), 64);
    for (int i = 1; i <= n; i++) { lua_rawgeti(L, 2, i); Actions::Binding b; const char* t = lua_tostring(L, -1); if (!t || !Actions::Parse(t, b)) return luaL_error(L, "'%s' is not a key, button or stick", t ? t : "?"); lua_pop(L, 1); }
    auto& a = ReadAction(L); a.bindings.clear(); for (int i = 1; i <= n; i++) { lua_rawgeti(L, 2, i); Actions::Binding b; if (Actions::Parse(lua_tostring(L, -1), b)) a.bindings.push_back(b); lua_pop(L, 1); } Actions::SaveUser(); return 0;
}
int InputAny(lua_State* L) { const std::string t = Actions::Listen(lua_toboolean(L, 1) != 0); if (t.empty() || !SceneOf(L).gameInput) lua_pushnil(L); else lua_pushstring(L, t.c_str()); return 1; }
int InputWMode(lua_State* L) {
    static const char* const modes[] = { "glide", "steps", "off", nullptr }; auto& w = Actions::Current().w;
    if (!lua_isnoneornil(L, 1)) { const int m = luaL_checkoption(L, 1, nullptr, modes); float step = (float)luaL_optnumber(L, 2, w.step); if (!std::isfinite(step)) step = w.step; w.mode = m; w.step = std::clamp(step, 0.01f, 100.0f); Actions::SaveUser(); }
    lua_pushstring(L, modes[w.mode]); lua_pushnumber(L, w.step); return 2;
}
// input.on("Jump", "start", f) or input.on("Jump", { start = f, progress = g, cancel = h })
int InputOn(lua_State* L) {
    static const char* const phases[] = { "start", "progress", "complete", "cancel", nullptr }; const std::string a = ReadAction(L).name; auto& rt = Runtime(L);
    auto connect = [&](const char* phase) { Push(L, rt.Event("input/" + a + "/" + phase, a + "." + phase)); lua_replace(L, 1); return Connect(L, false); };
    if (!lua_istable(L, 2)) { const char* p = phases[luaL_checkoption(L, 2, nullptr, phases)]; luaL_checktype(L, 3, LUA_TFUNCTION); lua_settop(L, 3); lua_remove(L, 2); return connect(p); }
    lua_settop(L, 2); for (lua_pushnil(L); lua_next(L, 2); lua_pop(L, 1)) { if (lua_type(L, -2) != LUA_TSTRING) return luaL_error(L, "use the names start, progress, complete and cancel"); luaL_checkoption(L, -2, nullptr, phases); if (!lua_isfunction(L, -1)) return luaL_error(L, "'%s' needs a function", lua_tostring(L, -2)); }
    lua_newtable(L); lua_insert(L, 1); lua_remove(L, 2);          // 1: the connections, 2: the functions
    for (int i = 0; phases[i]; i++) {
        lua_getfield(L, 2, phases[i]); if (lua_isnil(L, -1)) { lua_pop(L, 1); continue; }
        lua_pushcfunction(L, EventConnect); Push(L, rt.Event("input/" + a + "/" + phases[i], a + "." + phases[i])); lua_rotate(L, -3, -1); lua_call(L, 2, 1); lua_setfield(L, 1, phases[i]);
    }
    lua_settop(L, 1); return 1;
}
int InputMouse(lua_State* L) { float x = 0, y = 0; if (SceneOf(L).IsPlaying()) Input::MouseDelta(x, y); lua_pushnumber(L, x); lua_pushnumber(L, y); return 2; }
// Materials that objects share. What a script changes lasts until the game ends.
int MaterialList(lua_State* L) { lua_newtable(L); int n = 0; for (auto& x : Materials::List()) { lua_pushstring(L, x.c_str()); lua_rawseti(L, -2, ++n); } return 1; }
int MaterialField(lua_State* L, bool set) {
    const char *n = luaL_checkstring(L, 1), *f = luaL_checkstring(L, 2); Surface* s = set ? Materials::Change(n) : Materials::Find(n); if (!s) return luaL_error(L, "there is no material named '%s'", n);
    Shaders::Sync(s->shaderProperties, s->shader); FieldVisitor v(L, f, set ? 3 : 0); if (set) luaL_checkany(L, 3); s->Reflect(v); return !v.found ? luaL_error(L, "materials have no field '%s'", f) : set ? 0 : 1;
}
int MaterialGet(lua_State* L) { return MaterialField(L, false); }
int MaterialSet(lua_State* L) { return MaterialField(L, true); }

// Saved games. Lists and tables with names, numbers, texts, true or false, and vec4.
Json ToSaved(lua_State* L, int i, int depth) {
    i = lua_absindex(L, i); luaL_checkstack(L, 8, "too much to save"); if (depth > 32) luaL_error(L, "this table is nested too deeply to be saved, or contains itself");
    switch (lua_type(L, i)) {
    case LUA_TBOOLEAN: return Json((bool)lua_toboolean(L, i)); case LUA_TNUMBER: { const double n = lua_tonumber(L, i); if (!std::isfinite(n)) luaL_error(L, "this number is not finite and cannot be saved"); return Json(n); }
    case LUA_TSTRING: { size_t n; const char* t = lua_tolstring(L, i, &n); return Json(std::string(t, n)); }
    case LUA_TTABLE: {
        const size_t n = lua_rawlen(L, i); Json r = n ? Json::MakeArray() : Json::MakeObject(); for (size_t k = 1; k <= n; k++) { lua_rawgeti(L, i, (lua_Integer)k); if (lua_isnil(L, -1)) luaL_error(L, "a list that is saved cannot have gaps"); r.arr.push_back(ToSaved(L, -1, depth + 1)); lua_pop(L, 1); }
        for (lua_pushnil(L); lua_next(L, i); lua_pop(L, 1)) if (lua_type(L, -2) == LUA_TSTRING && !n) r.Set(lua_tostring(L, -2), ToSaved(L, -1, depth + 1)); else if (!n || !lua_isinteger(L, -2) || lua_tointeger(L, -2) < 1 || (size_t)lua_tointeger(L, -2) > n) luaL_error(L, "a table that is saved is a list, or has names as keys, not both");
        return r;
    }
    default: if (luaL_testudata(L, i, "vec4")) { const Vec4 v = ToVec(L, i); Json r = Json::MakeObject(), a = Json::MakeArray(); for (int k = 0; k < 4; k++) a.arr.push_back(v[k]); r.Set("v", a); return r; }
    }
    if (luaL_testudata(L, i, "object")) luaL_error(L, "objects cannot be saved; save what you need to know about them, such as name and position"); luaL_error(L, "a %s cannot be saved", luaL_typename(L, i)); return Json();
}
void PushSaved(lua_State* L, const Json& j) {
    luaL_checkstack(L, 8, "too much was saved");
    if (j.type == Json::Array) { lua_newtable(L); for (size_t i = 0; i < j.arr.size(); i++) { PushSaved(L, j.arr[i]); lua_rawseti(L, -2, (lua_Integer)i + 1); } return; } auto* v = j.Find("v");
    if (j.type != Json::Object || (j.obj.size() == 1 && v && v->type == Json::Array && v->arr.size() == 4)) { PushJson(L, j); return; } lua_newtable(L); for (auto& f : j.obj) { PushSaved(L, f.second); lua_setfield(L, -2, f.first.c_str()); }
}
const char* SaveName(lua_State* L) { const char* n = luaL_checkstring(L, 1); if (!Saves::GoodName(n)) luaL_error(L, "'%s' cannot be the name of a saved game. Use letters, digits, spaces, - and _", n); return n; }
int SaveWrite(lua_State* L) { const char* n = SaveName(L); luaL_checkany(L, 2); if (lua_isnil(L, 2)) return luaL_error(L, "there is nothing to save; saves.delete removes a saved game"); std::string e; const bool ok = Saves::Write(n, ToSaved(L, 2, 0), e); return Answer(L, ok, e); }
int SaveRead(lua_State* L) { Json j; std::string e; if (Saves::Read(SaveName(L), j, e)) { PushSaved(L, j); return 1; } lua_pushnil(L); if (e.empty()) return 1; lua_pushstring(L, e.c_str()); return 2; }
int SaveList(lua_State* L) { lua_newtable(L); int n = 0; for (auto& x : Saves::List()) { lua_pushstring(L, x.c_str()); lua_rawseti(L, -2, ++n); } return 1; }
int SaveDelete(lua_State* L) { lua_pushboolean(L, Saves::Delete(SaveName(L))); return 1; }

// The program itself.
int AppQuit(lua_State*) { App::Quit(); return 0; }
int AppPause(lua_State* L) { auto& s = SceneOf(L); if (!lua_isnoneornil(L, 1)) s.paused = lua_toboolean(L, 1); lua_pushboolean(L, s.IsStopped()); return 1; }
int AppSpeed(lua_State* L) { auto& s = SceneOf(L); if (!lua_isnoneornil(L, 1)) { const double v = luaL_checknumber(L, 1); if (!(v >= 0 && v <= 10)) return luaL_error(L, "the speed is a number from 0 to 10; 1 is normal"); s.speed = (float)v; } lua_pushnumber(L, s.speed); return 1; }
int AppTime(lua_State* L) { lua_pushnumber(L, SceneOf(L).clock); return 1; }
int AppFullscreen(lua_State* L) { if (!lua_isnoneornil(L, 1)) App::SetFullscreen(lua_toboolean(L, 1)); lua_pushboolean(L, App::IsFullscreen()); return 1; }
int AppSize(lua_State* L) { if (!lua_isnoneornil(L, 1)) App::SetWindow((int)std::clamp(luaL_checknumber(L, 1), 1.0, 1e5), (int)std::clamp(luaL_checknumber(L, 2), 1.0, 1e5)); auto& u = SceneOf(L).ui; int w = 0, h = 0; App::Size(w, h); if (!w) { h = (int)std::lround(u.pixels); w = (int)std::lround(u.width * u.pixels / 1080); } lua_pushinteger(L, w); lua_pushinteger(L, h); return 2; }
int GameIndex(lua_State* L) {   // game.score and any other game.name = number, kept when scenes change
    Scene& s = SceneOf(L); std::string k = luaL_checkstring(L, 2);
    if (k == "score") { lua_pushinteger(L, s.score); return 1; }
    auto it = s.globals.find(k); if (it == s.globals.end()) lua_pushnil(L); else lua_pushnumber(L, it->second); return 1;
}
int GameNewIndex(lua_State* L) {
    Scene& s = SceneOf(L); std::string k = luaL_checkstring(L, 2);
    if (k == "score") s.score = (int)luaL_checknumber(L, 3); else if (lua_isnil(L, 3)) s.globals.erase(k); else s.globals[k] = (float)luaL_checknumber(L, 3);
    return 0;
}
int Print(lua_State* L) {
    std::string s; int n = lua_gettop(L);
    for (int i = 1; i <= n; i++) { size_t l; const char* t = luaL_tolstring(L, i, &l); if (i > 1) s += "  "; s.append(t, l); lua_pop(L, 1); }
    LOG_INFO("%s", s.c_str()); return 0;
}
int Hud(lua_State* L) { const char* t = luaL_tolstring(L, 1, nullptr); SceneOf(L).hud.push_back(t); return 0; }
const char* ResultName(lua_State* L) {
    const char* n = luaL_checkstring(L, 1); if (!Runtime(L).current) luaL_error(L, "results can only be saved while the game runs");
    if (!Results::GoodName(n)) luaL_error(L, "'%s' cannot be a result file. Use a plain name that ends in .csv, .txt or .json", n); return n;
}
int ResultsNew(lua_State* L) { lua_pushstring(L, Results::New(ResultName(L)).c_str()); return 1; }
int ResultsAdd(lua_State* L) { const char* n = ResultName(L); const char* t = luaL_checkstring(L, 2); std::string e; const bool ok = Results::Add(n, t, e); lua_pushboolean(L, ok); if (ok) return 1; lua_pushstring(L, e.c_str()); return 2; }
int ResultsFolder(lua_State* L) { lua_pushstring(L, Results::Folder().c_str()); return 1; }
int After(lua_State* L) {
    float t = (float)luaL_checknumber(L, 1); luaL_checktype(L, 2, LUA_TFUNCTION);
    LuaScript* c = Runtime(L).current; if (!c) return luaL_error(L, "after() can only be used while the game runs");
    lua_pushvalue(L, 2); c->timers.push_back({ t, luaL_ref(L, LUA_REGISTRYINDEX) }); return 0;
}

void Hook(lua_State* L, lua_Debug*) { if (++Runtime(L).ticks > kMaxTicks) luaL_error(L, "the script ran for too long; is there an endless loop?"); }
int Traceback(lua_State* L) { const char* m = lua_tostring(L, 1); luaL_traceback(L, L, m ? m : "error", 1); return 1; }

// Calls the function below its arguments on the stack. Lua errors never escape from here.
bool Call(ScriptRuntime& rt, int args, std::string& error, bool trace) {
    lua_State* L = rt.L; int base = lua_gettop(L) - args, r;
    lua_pushcfunction(L, trace ? Traceback : [](lua_State* S) { lua_settop(S, 1); return 1; }); lua_insert(L, base);
    if (rt.depth++ == 0) rt.ticks = 0;
    r = lua_pcall(L, args, 0, base); rt.depth--;
    if (r != LUA_OK) { const char* m = lua_tostring(L, -1); error = m ? m : "unknown error"; lua_pop(L, 1); }
    lua_remove(L, base);
    return r == LUA_OK;
}

// Runs the script file's top level in a fresh environment and leaves that environment on the stack.
bool LoadChunk(ScriptRuntime& rt, const std::string& source, const std::string& name, GameObject* self, std::string& error) {
    lua_State* L = rt.L;
    lua_newtable(L); lua_newtable(L); lua_pushglobaltable(L); lua_setfield(L, -2, "__index"); lua_setmetatable(L, -2);
    if (self) { Push(L, self); lua_setfield(L, -2, "self"); }
    if (luaL_loadbufferx(L, source.data(), source.size(), ("@" + name).c_str(), "t") != LUA_OK) { error = lua_tostring(L, -1); lua_pop(L, 2); return false; }
    lua_pushvalue(L, -2); lua_setupvalue(L, -2, 1);
    if (!Call(rt, 0, error, self != nullptr)) { lua_pop(L, 1); return false; }
    return true;
}
int ErrorLine(const std::string& e, const std::string& name) { size_t p = e.find(name + ":"); return p == std::string::npos ? 0 : atoi(e.c_str() + p + name.size() + 1); }

std::vector<ScriptProperty> ReadDeclared(lua_State* L, int env) {
    std::vector<ScriptProperty> r;
    lua_pushstring(L, "properties"); lua_rawget(L, env);
    if (lua_istable(L, -1)) {
        lua_pushnil(L);
        while (lua_next(L, -2)) {
            ScriptProperty p; bool ok = lua_type(L, -2) == LUA_TSTRING;
            if (ok) {
                p.name = lua_tostring(L, -2);
                if (lua_type(L, -1) == LUA_TNUMBER) { p.type = ScriptProperty::Number; p.number = (float)lua_tonumber(L, -1); }
                else if (lua_isboolean(L, -1)) { p.type = ScriptProperty::Bool; p.flag = lua_toboolean(L, -1); }
                else if (lua_type(L, -1) == LUA_TSTRING) { p.type = ScriptProperty::String; p.text = lua_tostring(L, -1); }
                else if (lua_istable(L, -1)) { ok = lua_getfield(L, -1, "prefab") == LUA_TSTRING; if (ok) { p.type = ScriptProperty::Prefab; p.text = lua_tostring(L, -1); } lua_pop(L, 1); }
                else if (luaL_testudata(L, -1, "vec4")) { p.type = ScriptProperty::Vector; p.vec = ToVec(L, -1); }
                else ok = false;
            }
            if (ok) r.push_back(p);
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    std::sort(r.begin(), r.end(), [](auto& a, auto& b) { return a.name < b.name; });
    return r;
}
std::string PathOf(const std::string& name) { return Assets::Root() + "/scripts/" + name; }
using Assets::SafeName;
}

std::shared_ptr<ScriptEvent> ScriptRuntime::Event(const std::string& key, const std::string& name) {
    auto it = events.find(key); if (!key.empty() && it != events.end()) return it->second;
    if (allEvents.size() >= purgeAt) {          // forget events of destroyed objects that nobody refers to any more
        for (auto i = events.begin(); i != events.end();) { bool gone = scene && isdigit((unsigned char)i->first[0]) && !scene->Find((uint64_t)strtoull(i->first.c_str(), nullptr, 10)); i = gone && i->second.use_count() == 1 ? events.erase(i) : std::next(i); }
        allEvents.erase(std::remove_if(allEvents.begin(), allEvents.end(), [](auto& w) { return w.expired(); }), allEvents.end()); purgeAt = allEvents.size() * 2 + 64;
    }
    auto e = std::make_shared<ScriptEvent>(); e->name = name; e->key = key; allEvents.push_back(e); if (!key.empty()) events[key] = e; return e;
}
ScriptRuntime::ScriptRuntime(Scene* s) : scene(s) {
    L = luaL_newstate(); *(ScriptRuntime**)lua_getextraspace(L) = this;
    // Only harmless libraries: scripts in a downloaded scene must not reach files or the system.
    for (auto& lib : { luaL_Reg{ "_G", luaopen_base }, { "math", luaopen_math }, { "string", luaopen_string }, { "table", luaopen_table }, { "coroutine", luaopen_coroutine }, { "utf8", luaopen_utf8 } }) { luaL_requiref(L, lib.name, lib.func, 1); lua_pop(L, 1); }
    for (const char* bad : { "dofile", "loadfile", "load", "collectgarbage" }) { lua_pushnil(L); lua_setglobal(L, bad); }

    static const luaL_Reg vec[] = { { "__add", VecAdd }, { "__sub", VecSub }, { "__mul", VecMul }, { "__div", VecDiv }, { "__unm", VecNeg }, { "__eq", VecEq }, { "__tostring", VecStr }, { "__index", VecIndex }, { "__newindex", VecNewIndex }, { nullptr, nullptr } };
    static const luaL_Reg obj[] = { { "__index", ObjIndex }, { "__newindex", ObjNewIndex }, { "__eq", ObjEq }, { "__tostring", ObjStr }, { nullptr, nullptr } };
    static const luaL_Reg sc[] = { { "find", SceneFind }, { "find_all", SceneFindAll }, { "find_with_tag", SceneFindWithTag }, { "find_all_with_tag", SceneFindAllWithTag }, { "find_with_component", SceneFindWithComponent }, { "find_all_with_component", SceneFindAllWithComponent }, { "load", SceneLoad }, { "spawn", SceneSpawn }, { "spawn_prefab", SceneSpawnPrefab }, { "time", SceneTime }, { "get", SceneGet }, { "set", SceneSet }, { "label", SceneLabel }, { "name", SceneName }, { nullptr, nullptr } };
    static const luaL_Reg in[] = { { "down", InputDown }, { "pressed", InputPressed }, { "mouse", InputMouse }, { "value", InputValue }, { "label", InputLabel }, { "bindings", InputBindings }, { "bind", InputBind }, { "any", InputAny }, { "w_mode", InputWMode }, { "on", InputOn }, { nullptr, nullptr } };
    static const luaL_Reg vr[] = { { "is_active", VrActive }, { "head", VrHead }, { "hand", VrHand }, { "aim", VrAim }, { "trigger", VrTrigger }, { "grip", VrGrip }, { "stick", VrStick }, { "button", VrButton }, { "vibrate", VrVibrate }, { "is_bare", VrBare }, { "passthrough", VrPassthrough }, { "room", VrRoom }, { "scan_room", VrScan }, { "pinch", VrPinch }, { "finger", VrFinger }, { nullptr, nullptr } };
    luaL_newlib(L, vr); lua_setglobal(L, "vr");
    static const luaL_Reg gm[] = { { "__index", GameIndex }, { "__newindex", GameNewIndex }, { nullptr, nullptr } };
    auto meta = [&](const char* n, const luaL_Reg* f) { luaL_newmetatable(L, n); luaL_setfuncs(L, f, 0); lua_pushboolean(L, 0); lua_setfield(L, -2, "__metatable"); };
    static const luaL_Reg ev[] = { { "__index", EventIndex }, { "__call", EventFire }, { "__eq", EventEq }, { "__tostring", EventStr }, { "__gc", EventGc }, { nullptr, nullptr } };
    static const luaL_Reg cn[] = { { "__gc", ConnectionGc }, { "disconnect", Disconnect }, { nullptr, nullptr } };
    static const luaL_Reg ph[] = { { "raycast", PhysRaycast }, { "raycast_all", PhysRaycastAll }, { "overlap_sphere", PhysOverlapSphere }, { "overlap_box", PhysOverlapBox }, { "path", PhysPath }, { "layers_collide", PhysLayersCollide }, { nullptr, nullptr } };
    static const luaL_Reg sn[] = { { "play", SoundPlay }, { "stop_all", SoundStopAll }, { "volume", SoundVolume }, { "list", SoundList }, { nullptr, nullptr } }, sh[] = { { "__index", SoundIndex }, { "__newindex", SoundNewIndex }, { nullptr, nullptr } };
    static const luaL_Reg ui[] = { { "is_open", UiOpen }, { "is_pointing", UiPointing }, { "focus", UiFocus }, { nullptr, nullptr } }; luaL_newlib(L, ui); lua_setglobal(L, "ui");
    luaL_newlib(L, sn); lua_setglobal(L, "sound"); meta("sound", sh); lua_pop(L, 1);
    meta("event", ev); meta("connection", cn); lua_pushvalue(L, -1); lua_setfield(L, -2, "__index"); lua_pop(L, 2);
    static const luaL_Reg rs[] = { { "new", ResultsNew }, { "add", ResultsAdd }, { "folder", ResultsFolder }, { nullptr, nullptr } }; luaL_newlib(L, rs); lua_setglobal(L, "results");
    static const luaL_Reg nt[] = { { "host", NetHost }, { "join", NetJoin }, { "leave", NetLeave }, { "state", NetState }, { "is_active", NetActive }, { "is_host", NetIsHost }, { "me", NetMe }, { "players", NetPlayers }, { "player", NetPlayer }, { "send", NetSend }, { "send_to", NetSendTo },
        { "on", NetOn }, { "on_change", NetOnChange }, { "set", NetSet }, { "get", NetGet }, { "share", NetShare }, { "take", NetTake }, { "owner", NetOwner }, { nullptr, nullptr } }; luaL_newlib(L, nt); lua_setglobal(L, "net");
    static const luaL_Reg ap[] = { { "quit", AppQuit }, { "pause", AppPause }, { "speed", AppSpeed }, { "time", AppTime }, { "fullscreen", AppFullscreen }, { "size", AppSize }, { nullptr, nullptr } }; luaL_newlib(L, ap); lua_setglobal(L, "app");
    static const luaL_Reg sv[] = { { "write", SaveWrite }, { "read", SaveRead }, { "list", SaveList }, { "delete", SaveDelete }, { nullptr, nullptr } }; luaL_newlib(L, sv); lua_setglobal(L, "saves");
    static const luaL_Reg mt[] = { { "list", MaterialList }, { "get", MaterialGet }, { "set", MaterialSet }, { nullptr, nullptr } }; luaL_newlib(L, mt); lua_setglobal(L, "materials");
    static const luaL_Reg gz[] = { { "line", GizmoLine }, { "ray", GizmoRay }, { "point", GizmoPoint }, { "sphere", GizmoSphere }, { "raycast", GizmoRaycast }, { "clear", GizmoClear }, { nullptr, nullptr } }; luaL_newlib(L, gz); lua_setglobal(L, "gizmos");
    luaL_newlib(L, ph); lua_setglobal(L, "physics"); lua_register(L, "event", EventNew);
    meta("vec4", vec); meta("object", obj); lua_pop(L, 2);
    luaL_newlib(L, sc); lua_setglobal(L, "scene"); luaL_newlib(L, in); lua_setglobal(L, "input");
    lua_newtable(L); meta("game", gm); lua_setmetatable(L, -2); lua_setglobal(L, "game");
    lua_register(L, "vec4", VecNew); lua_register(L, "prefab", PrefabNew); lua_register(L, "print", Print); lua_register(L, "log", Print); lua_register(L, "hud", Hud); lua_register(L, "after", After);
    for (const char* lib : { "vr", "net" }) { lua_getglobal(L, lib); lua_getfield(L, -1, "is_active"); lua_setfield(L, -2, "active"); lua_pop(L, 1); }       // the former name
    lua_pushglobaltable(L); lua_newtable(L); lua_pushcfunction(L, GlobalIndex); lua_setfield(L, -2, "__index"); lua_pushboolean(L, 0); lua_setfield(L, -2, "__metatable"); lua_setmetatable(L, -2); lua_pop(L, 1);
    lua_sethook(L, Hook, LUA_MASKCOUNT, kTick);
}

// ---------------------------------------------------------------- library

std::vector<std::string> Scripts::Names() {
    ScriptRuntime rt(nullptr); lua_State* L = rt.L; std::vector<std::string> r; for (auto& m : kMethods) r.push_back(std::string("object:") + m.name);
    for (const char* f : { "name", "tag", "layer", "active", "position", "local_position", "rotation", "local_rotation", "scale", "right", "up", "forward", "ana", "local_right", "local_up", "local_forward", "local_ana", "parent", "velocity", "spin", "grounded", "color", "material", "mesh", "visible", "mine" }) r.push_back(std::string("object.") + f);
    const std::set<std::string> usual = { "_G", "math", "string", "table", "coroutine", "utf8" }; lua_State* plain = luaL_newstate(); luaL_requiref(plain, "_G", luaopen_base, 1); lua_settop(plain, 0);
    lua_pushglobaltable(L); for (lua_pushnil(L); lua_next(L, 1); lua_settop(L, 2)) {
        const std::string n = lua_tostring(L, 2); const bool own = lua_getglobal(plain, n.c_str()) == LUA_TNIL || n == "print"; lua_settop(plain, 0); if (!own || usual.count(n)) continue; const size_t before = r.size();
        if (lua_istable(L, 3)) for (lua_pushnil(L); lua_next(L, 3); lua_settop(L, 4)) r.push_back(n + "." + lua_tostring(L, 4)); if (r.size() == before) r.push_back(n);
    }
    r.push_back("main_camera"); lua_close(plain); for (const char* old : { "vr.active", "net.active" }) r.erase(std::remove(r.begin(), r.end(), old), r.end()); std::sort(r.begin(), r.end()); return r;
}
std::string Scripts::Folder() { return Assets::Root() + "/scripts"; }
std::vector<std::string> Scripts::List() {
    std::vector<std::string> r; std::error_code ec; fs::path base = fs::u8path(Folder());
    for (fs::recursive_directory_iterator it(base, ec), end; !ec && it != end; it.increment(ec)) if (it->path().extension() == ".lua") r.push_back(it->path().lexically_relative(base).generic_u8string());
    std::sort(r.begin(), r.end()); return r;
}
ScriptInfo Scripts::Check(const std::string& source, const std::string& name) {
    ScriptInfo i; ScriptRuntime rt(nullptr);
    i.ok = LoadChunk(rt, source, name, nullptr, i.error);
    if (i.ok) i.properties = ReadDeclared(rt.L, lua_gettop(rt.L)); else i.line = ErrorLine(i.error, name);
    return i;
}
const ScriptInfo& Scripts::Inspect(const std::string& name) {
    struct Entry { fs::file_time_type time; ScriptInfo info; }; static std::map<std::string, Entry> cache;
    std::error_code ec; auto t = SafeName(name) ? fs::last_write_time(fs::u8path(PathOf(name)), ec) : fs::file_time_type();
    std::string text;
    if (!SafeName(name) || ec) { Entry& e = cache[name]; e = {}; e.info.error = "script file not found"; return e.info; }
    auto it = cache.find(name); if (it != cache.end() && it->second.time == t && it->second.info.error != "script file not found") return it->second.info;
    Entry& e = cache[name]; e.time = t;
    if (ReadTextFile(PathOf(name), text)) e.info = Check(text, name); else { e.info = {}; e.info.error = "script file not found"; }
    return e.info;
}

// ---------------------------------------------------------------- component

// Fires an event of the scene with these values. Errors in the functions stop only their own scripts.
void Scripts::Fire(Scene& s, const std::string& key, const Json& args) {
    const auto rt = s.scripts; if (!rt) { s.CallListeners(key, args); return; } auto it = rt->events.find(key); if (it == rt->events.end() || it->second->listeners.empty()) { s.CallListeners(key, args); return; } const auto e = it->second; struct Values { const Json* args; EventRef e; } v{ &args, e }; std::string error; lua_State* L = rt->L;
    lua_pushcfunction(L, [](lua_State* L) { auto* v = (Values*)lua_touserdata(L, 1); lua_settop(L, 0); lua_pushcfunction(L, EventFire); Push(L, v->e); for (auto& a : v->args->arr) PushJson(L, a); lua_call(L, (int)v->args->arr.size() + 1, 0); return 0; });
    lua_pushlightuserdata(L, &v); if (!Call(*rt, 1, error, true)) LOG_ERROR("%s", error.c_str());
}

LuaScript::~LuaScript() { Release(); }
void LuaScript::Release() {
    if (runtime) for (auto& w : runtime->allEvents) if (auto e = w.lock())
        for (size_t i = e->listeners.size(); i-- > 0;) if (e->listeners[i].owner == this) { luaL_unref(runtime->L, LUA_REGISTRYINDEX, e->listeners[i].function); e->listeners.erase(e->listeners.begin() + i); }
    if (runtime && env) { luaL_unref(runtime->L, LUA_REGISTRYINDEX, env); for (auto& t : timers) luaL_unref(runtime->L, LUA_REGISTRYINDEX, t.function); }
    env = 0; timers.clear(); runtime.reset(); failed = false;
}
void LuaScript::SyncProperties() {
    const ScriptInfo& i = Scripts::Inspect(script);
    if (!i.ok) return;                          // keep the stored values while the script is broken
    auto next = i.properties;
    for (auto& n : next) for (auto& o : properties) if (o.name == n.name) { if (o.type == n.type) n = o; else if (n.type == ScriptProperty::Prefab && o.type == ScriptProperty::String) n.text = o.text; }       // files know only text
    properties = std::move(next);
}

void LuaScript::ApplyProperties() {
    if (!env) return;
    lua_State* L = runtime->L; int top = lua_gettop(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, env); lua_pushstring(L, "properties"); lua_rawget(L, -2);
    if (lua_istable(L, -1)) for (auto& p : properties) {
        lua_pushstring(L, p.name.c_str());
        if (p.type == ScriptProperty::Number) lua_pushnumber(L, p.number); else if (p.type == ScriptProperty::Bool) lua_pushboolean(L, p.flag);
        else if (p.type == ScriptProperty::String || p.type == ScriptProperty::Prefab) lua_pushstring(L, p.text.c_str()); else Push(L, p.vec);
        lua_rawset(L, -3);
    }
    lua_settop(L, top);
}
static bool Run(LuaScript& c, int args) {
    ScriptRuntime& rt = *c.runtime; std::string error; LuaScript* before = rt.current; rt.current = &c;
    bool ok = Call(rt, args, error, true); rt.current = before;
    if (!ok) { c.failed = true; LOG_ERROR("%s\n(on object '%s'; this script is stopped)", error.c_str(), c.owner->name.c_str()); }
    return ok;
}
bool LuaScript::Call(int args) { return Run(*this, args); }
static bool PushFunction(LuaScript& c, const char* name) {
    if (!c.env || c.failed) return false;
    lua_State* L = c.runtime->L; lua_rawgeti(L, LUA_REGISTRYINDEX, c.env); lua_pushstring(L, name); lua_rawget(L, -2); lua_remove(L, -2);
    if (lua_isfunction(L, -1)) return true;
    lua_pop(L, 1); return false;
}
bool LuaScript::Ready(Scene& s, bool early) {
    if (env || failed || script.empty()) return env && !failed;
    std::string source, error;
    if (early && (!SafeName(script) || !ReadTextFile(PathOf(script), source) || (source.find("awake") == std::string::npos && source.find("on_enable") == std::string::npos))) return false;      // the others begin with their start, or report there what is wrong
    if (!SafeName(script) || !ReadTextFile(PathOf(script), source)) { failed = true; LOG_ERROR("Script '%s' on '%s' was not found", script.c_str(), owner->name.c_str()); return false; }
    SyncProperties();
    if (!s.scripts) s.scripts = std::make_shared<ScriptRuntime>(&s);
    runtime = s.scripts; lua_State* L = runtime->L;
    LuaScript* before = runtime->current; runtime->current = this;      // events may be connected at the top of the file
    bool loaded = LoadChunk(*runtime, source, script, owner, error); runtime->current = before;
    if (!loaded) { failed = true; LOG_ERROR("%s\n(on object '%s')", error.c_str(), owner->name.c_str()); return false; }
    env = luaL_ref(L, LUA_REGISTRYINDEX); ApplyProperties(); return true;
}
void LuaScript::Awake(Scene& s) { if (Ready(s, true) && PushFunction(*this, "awake")) Run(*this, 0); }
void LuaScript::OnEnable(Scene& s) { if (Ready(s, true) && PushFunction(*this, "on_enable")) Run(*this, 0); }
void LuaScript::OnDisable(Scene&) { if (PushFunction(*this, "on_disable")) Run(*this, 0); }
void LuaScript::Start(Scene& s) { if (Ready(s, false) && PushFunction(*this, "start")) Run(*this, 0); }
void LuaScript::Update(Scene&, float dt) {
    if (!env || failed) return;
    lua_State* L = runtime->L;
    for (size_t i = 0; i < timers.size() && !failed;) {
        if ((timers[i].left -= dt) > 0) { i++; continue; }
        int f = timers[i].function; timers.erase(timers.begin() + i);
        lua_rawgeti(L, LUA_REGISTRYINDEX, f); luaL_unref(L, LUA_REGISTRYINDEX, f); Run(*this, 0);
    }
    if (PushFunction(*this, "update")) { lua_pushnumber(L, dt); Run(*this, 1); }
}
bool LuaScript::CallWithObject(Scene&, const char* f, GameObject& other) { if (!PushFunction(*this, f)) return false; Push(runtime->L, &other); Run(*this, 1); return true; }
void LuaScript::OnCollision(Scene& s, GameObject& o) { CallWithObject(s, "on_collision", o); }
void LuaScript::OnCollisionEnd(Scene& s, GameObject& o) { CallWithObject(s, "on_collision_end", o); }
void LuaScript::OnTrigger(Scene& s, GameObject& o) { if (!CallWithObject(s, "on_trigger", o)) OnCollision(s, o); }
void LuaScript::OnTriggerEnd(Scene& s, GameObject& o) { if (!CallWithObject(s, "on_trigger_end", o)) OnCollisionEnd(s, o); }
void LuaScript::OnInput(Scene&, const InputEvent& e) { if (PushFunction(*this, "on_input")) { PushJson(runtime->L, e.Table()); Run(*this, 1); } }
int Scripts::Send(Scene& s, GameObject& o, const std::string& f, const Json& args) {
    int n = 0; std::vector<LuaScript*> all; for (auto& c : o.components) if (auto* s = dynamic_cast<LuaScript*>(c.get()); s && s->enabled) all.push_back(s);
    for (auto* l : all) if (PushFunction(*l, f.c_str())) { for (auto& a : args.arr) PushJson(l->runtime->L, a); Run(*l, (int)args.arr.size()); n++; }
    std::vector<Component*> rest; for (auto& c : o.components) if (c->enabled && !dynamic_cast<LuaScript*>(c.get())) rest.push_back(c.get()); for (auto* c : rest) c->OnMessage(s, f, args); return n;
}
void Scripts::Input(Scene& s, const InputEvent& e) {
    const std::string key = "input/" + e.action + "/" + InputEvent::Name(e.phase); if (!s.scripts) return; auto it = s.scripts->events.find(key); if (it == s.scripts->events.end() || it->second->listeners.empty()) return;
    Json a = Json::MakeArray(); a.arr.push_back(e.Table()); Fire(s, key, a);
}
void LuaScript::OnAnimationEnd(Scene&, const std::string& clip) { if (PushFunction(*this, "on_animation_end")) { lua_pushstring(runtime->L, clip.c_str()); Run(*this, 1); } }
