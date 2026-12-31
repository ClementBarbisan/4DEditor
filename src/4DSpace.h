// Everything that a C++ script can use. A script is a file in <assets>/scripts:
//
//     #include "4DSpace.h"
//
//     struct Spin : Behaviour {
//         float speed = 90;
//         void Reflect(Visitor& v) override { v.Float("Speed", speed); }                 // shown in the Inspector, saved with the scene
//         void Update(Scene& scene, float dt) override { Rotate(XW, speed * dt); }
//     };
//     SCRIPT(Spin)
#pragma once
#include "engine/Actions.h"
#include "engine/Animation.h"
#include "engine/App.h"
#include "engine/Assets.h"
#include "engine/Components.h"
#include "engine/Humanoid.h"
#include "engine/Gizmos.h"
#include "engine/Input.h"
#include "engine/Log.h"
#include "engine/Net.h"
#include "engine/Particles.h"
#include "engine/Physics4D.h"
#include "engine/Results.h"
#include "engine/Saves.h"
#include "engine/Navigation.h"
#include "engine/Layers.h"
#include "engine/Scene.h"
#include "engine/Script.h"
#include "engine/Sound.h"
#include "engine/UI.h"
#include "engine/VR.h"
#include "game/Behaviours.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <stdexcept>
#include <type_traits>
#include <string>
#include <typeindex>
#include <typeinfo>
#include <vector>

// The camera that shows the game, in every script and every function: mainCamera->Forward(). It is the object with the tag MainCamera, or without that the first
// camera. `if (mainCamera)` tells whether there is one.
struct MainCameraObject {
    operator GameObject*() const { auto* s = Scene::Current(); return s ? s->MainCamera() : nullptr; }
    GameObject* operator->() const { GameObject* o = *this; if (!o) throw std::runtime_error("mainCamera: this scene has no active Camera"); return o; }
};
inline const MainCameraObject mainCamera;

// What scripts derive from: a component with some shortcuts to the object it is on. `owner` is that object.
struct Behaviour : Component {
    bool RunsPaused() const override { return true; }                                       // Update gets dt 0 then
    const char* TypeName() const override { auto it = Names().find(typeid(*this)); return it == Names().end() ? "Behaviour" : it->second; }
    static std::map<std::type_index, const char*>& Names() { static std::map<std::type_index, const char*> names; return names; }

    // The same as on `owner`, with the same names.
    Vec4 WorldPosition() const { return owner->WorldPosition(); } Mat4 WorldRotation() const { return owner->WorldRotation(); } Vec4 WorldScale() const { return owner->WorldScale(); }
    void SetWorldPosition(const Vec4& p) { owner->SetWorldPosition(p); } void SetWorldRotation(const Mat4& r) { owner->SetWorldRotation(r); } void SetWorldScale(const Vec4& s) { owner->SetWorldScale(s); }
    Vec4 Right() const { return owner->Right(); } Vec4 Up() const { return owner->Up(); } Vec4 Forward() const { return owner->Forward(); } Vec4 Ana() const { return owner->Ana(); }
    void SetUp(const Vec4& d) { owner->SetUp(d); } void SetForward(const Vec4& d) { owner->SetForward(d); }
    void Move(const Vec4& by) { owner->Move(by); }
    void Rotate(Plane plane, float degrees) { owner->Rotate(plane, degrees); }
    FORMERLY("WorldPosition") Vec4 Position() const { return WorldPosition(); }
    FORMERLY("SetWorldPosition") void SetPosition(const Vec4& p) { SetWorldPosition(p); }
    template <class T> T* Get() const { return owner->Get<T>(); }                           // another component of this object, or null
};

template <class T> struct ScriptRegistrar {
    static_assert(std::is_convertible<T*, Behaviour*>::value, "a script has to be a Behaviour: write struct Name : Behaviour, or class Name : public Behaviour");
    ScriptRegistrar(const char* name) { Behaviour::Names()[typeid(T)] = name; ComponentRegistrar(name, "Scripts", [] { return std::unique_ptr<Component>(new T()); }); }
};
// struct: also when a function of the engine has the same name. A class is fine too.
#ifdef _MSC_VER
#define SCRIPT(T) __pragma(warning(suppress : 4099)) static ScriptRegistrar<struct T> s_script_##T(#T);
#else
#define SCRIPT(T) static ScriptRegistrar<struct T> s_script_##T(#T);
#endif

// Arguments of events and messages, in the form that Lua scripts understand too.
inline Json Arguments() { return Json::MakeArray(); }
inline Json ToValue(const Vec4& v) { Json j = Json::MakeObject(), a = Json::MakeArray(); for (int i = 0; i < 4; i++) a.arr.emplace_back(v[i]); j.Set("v", a); return j; }
inline Json ToValue(const GameObject& o) { Json j = Json::MakeObject(); j.Set("o", std::to_string(o.id)); return j; }
template <class T> Json ToValue(const T& v) { return Json(v); }
template <class A, class... Rest> Json Arguments(const A& a, const Rest&... rest) { Json j = Json::MakeArray(); j.arr.push_back(ToValue(a)); (j.arr.push_back(ToValue(rest)), ...); return j; }
inline float NumberAt(const Json& arguments, size_t i, float otherwise = 0) { return i < arguments.arr.size() ? arguments.arr[i].FloatOr(otherwise) : otherwise; }
inline bool BoolAt(const Json& arguments, size_t i, bool otherwise = false) { return i < arguments.arr.size() ? arguments.arr[i].BoolOr(otherwise) : otherwise; }
inline std::string TextAt(const Json& arguments, size_t i) { return i < arguments.arr.size() ? arguments.arr[i].StringOr("") : ""; }
inline Vec4 ToVector(const Json& value) { Vec4 r; if (auto* v = value.Find("v")) for (size_t k = 0; k < 4 && k < v->arr.size(); k++) r[(int)k] = v->arr[k].FloatOr(0); return r; }        // the other way
inline Vec4 VectorAt(const Json& arguments, size_t i) { return i < arguments.arr.size() ? ToVector(arguments.arr[i]) : Vec4(); }
inline GameObject* ObjectAt(const Scene& s, const Json& arguments, size_t i) { if (i < arguments.arr.size()) if (auto* o = arguments.arr[i].Find("o")) return s.Find((uint64_t)strtoull(o->str.c_str(), nullptr, 10)); return nullptr; }
