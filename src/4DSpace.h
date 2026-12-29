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
#include <string>
#include <typeindex>
#include <typeinfo>
#include <vector>

// What scripts derive from: a component with some shortcuts to the object it is on. `owner` is that object.
struct Behaviour : Component {
    bool RunsPaused() const override { return true; }                                       // Update gets dt 0 then
    const char* TypeName() const override { auto it = Names().find(typeid(*this)); return it == Names().end() ? "Behaviour" : it->second; }
    static std::map<std::type_index, const char*>& Names() { static std::map<std::type_index, const char*> names; return names; }

    Vec4 Position() const { return owner->World().t; }                                      // in the scene
    void SetPosition(const Vec4& p) { owner->SetWorldPosition(p); }
    void Move(const Vec4& by) { owner->SetWorldPosition(owner->World().t + by); }
    void Rotate(Plane plane, float degrees) { owner->transform.rotation = Orthonormalize(owner->transform.rotation * RotatePlane(plane, degrees * kDeg)); }
    // The object's own axes: where its right side, its top, its front and its fourth direction point.
    Vec4 Right() const { return owner->WorldRotation().Col(0); } Vec4 Up() const { return owner->WorldRotation().Col(1); }
    Vec4 Forward() const { return owner->WorldRotation().Col(2); } Vec4 Ana() const { return owner->WorldRotation().Col(3); }
    template <class T> T* Get() const { return owner->Get<T>(); }                           // another component of this object, or null
};

template <class T> struct ScriptRegistrar {
    ScriptRegistrar(const char* name) { Behaviour::Names()[typeid(T)] = name; ComponentRegistrar(name, "Scripts", [] { return std::unique_ptr<Component>(new T()); }); }
};
#define SCRIPT(T) static ScriptRegistrar<struct T> s_script_##T(#T);      // struct: also when a function of the engine has the same name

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
