#include "Animation.h"
#include "Assets.h"
#include "Components.h"
#include "Scene.h"
#include "RunOrder.h"
#include "Sound.h"
#include "CustomShader.h"
#include "Log.h"
#include "Net.h"
#include "Actions.h"
#include "Script.h"
#include "UI.h"
#include "../game/Behaviours.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

// ---------------------------------------------------------------- visitors

namespace {
Json ToJson(const Vec4& v) { Json a = Json::MakeArray(); for (int i = 0; i < 4; i++) a.arr.emplace_back(v[i]); return a; }
Json ToJson(const Angles6& v) { Json a = Json::MakeArray(); for (float f : v.a) a.arr.emplace_back(f); return a; }
void FromJson(const Json* j, Vec4& v) { if (j) for (int i = 0; i < 4 && i < (int)j->arr.size(); i++) v[i] = j->arr[i].FloatOr(v[i]); }
void FromJson(const Json* j, Angles6& v) { if (j) for (int i = 0; i < 6 && i < (int)j->arr.size(); i++) v.a[i] = j->arr[i].FloatOr(v.a[i]); }

struct SaveVisitor : Visitor {
    Json& j;
    SaveVisitor(Json& j) : j(j) {}
    void Float(const char* n, float& v, float, float, float) override { j.Set(n, v); }
    void Bool(const char* n, bool& v) override { j.Set(n, v); }
    void Vector(const char* n, Vec4& v, float) override { j.Set(n, ToJson(v)); }
    void Planes(const char* n, Angles6& v) override { j.Set(n, ToJson(v)); }
    void Color(const char* n, Vec4& v) override { j.Set(n, ToJson(v)); }
    void Enum(const char* n, int& v, const char* const* names, int count) override { j.Set(n, names[std::clamp(v, 0, count - 1)]); }
    void Text(const char* n, std::string& v) override { j.Set(n, v); }
    void MeshRef(const char* n, std::string& v) override { j.Set(n, v); }
    void SceneRef(const char* n, std::string& v) override { j.Set(n, v); }
    void ScriptRef(const char* n, std::string& v) override { j.Set(n, v); }
    void Linked(const char* n, RefBase& r, const char*, RefBase::Finder) override { Json o = Json::MakeObject(); o.Set("ref", r.object ? std::to_string(r.object) : ""); if ((r.object || !r.prefab.empty()) && r.number) o.Set("number", r.number); if (!r.prefab.empty()) o.Set("prefab", r.prefab); j.Set(n, std::move(o)); }
    void Properties(std::vector<ScriptProperty>& v) override {
        Json a = Json::MakeArray();
        for (auto& p : v) {
            Json o = Json::MakeObject(); o.Set("name", p.name);
            if (p.type == ScriptProperty::Number) o.Set("value", p.number); else if (p.type == ScriptProperty::Bool) o.Set("value", p.flag);
            else if (p.type == ScriptProperty::String || p.type == ScriptProperty::Texture || p.type == ScriptProperty::Prefab) o.Set("value", p.text); else o.Set("value", ToJson(p.vec));
            a.arr.push_back(std::move(o));
        }
        j.Set("Properties", std::move(a));
    }
};
struct LoadVisitor : Visitor {  // missing fields keep their defaults, so old files still load
    const Json& j;
    LoadVisitor(const Json& j) : j(j) {}
    void Float(const char* n, float& v, float, float min, float max) override {
        if (auto* f = j.Find(n)) { v = f->FloatOr(v); if (min < max) v = std::clamp(v, min, max); }
    }
    void Bool(const char* n, bool& v) override { if (auto* f = j.Find(n)) v = f->BoolOr(v); }
    void Vector(const char* n, Vec4& v, float) override { FromJson(j.Find(n), v); }
    void Planes(const char* n, Angles6& v) override { FromJson(j.Find(n), v); }
    void Color(const char* n, Vec4& v) override { FromJson(j.Find(n), v); }
    void Enum(const char* n, int& v, const char* const* names, int count) override {
        if (auto* f = j.Find(n)) for (int i = 0; i < count; i++) if (f->str == names[i]) v = i;
    }
    void Text(const char* n, std::string& v) override { if (auto* f = j.Find(n)) v = f->StringOr(v.c_str()); }
    void MeshRef(const char* n, std::string& v) override { Text(n, v); }
    void SceneRef(const char* n, std::string& v) override { Text(n, v); }
    void ScriptRef(const char* n, std::string& v) override { Text(n, v); }
    void Linked(const char* n, RefBase& r, const char*, RefBase::Finder) override { auto* f = j.Find(n); if (!f || !f->Find("ref")) return; r.object = References::Id(*f->Find("ref")); auto* p = f->Find("prefab"); r.prefab = p && !r.object ? p->StringOr("") : ""; auto* k = f->Find("number"); r.number = k ? std::max((int)k->FloatOr(0), 0) : 0; r.seen = nullptr; }
    void Properties(std::vector<ScriptProperty>& v) override {
        auto* a = j.Find("Properties"); if (!a) return;
        v.clear();
        for (auto& o : a->arr) {
            auto *n = o.Find("name"), *x = o.Find("value"); if (!n || !x) continue;
            ScriptProperty p; p.name = n->str;
            if (x->type == Json::Number) p.number = x->FloatOr(0); else if (x->type == Json::Bool) { p.type = ScriptProperty::Bool; p.flag = x->BoolOr(false); }
            else if (x->type == Json::String) { p.type = ScriptProperty::String; p.text = x->str; } else { p.type = ScriptProperty::Vector; FromJson(x, p.vec); }
            v.push_back(p);
        }
    }
};
struct RefVisitor : Visitor {
    AssetReferences refs; std::string shader;
    void ShaderRef(const char*, std::string& v, bool) override { shader = v; if (!v.empty()) refs.shaders.push_back(v); }
    void MaterialRef(const char*, std::string& v) override { if (!v.empty()) refs.materials.push_back(v); }
    void TextureRef(const char*, std::string& v) override { if (!v.empty()) refs.textures.push_back(v); }
    void Float(const char*, float&, float, float, float) override {}
    void Bool(const char*, bool&) override {}
    void Vector(const char*, Vec4&, float) override {}
    void Planes(const char*, Angles6&) override {}
    void Color(const char*, Vec4&) override {}
    void Enum(const char*, int&, const char* const*, int) override {}
    void Text(const char*, std::string&) override {}
    void SoundRef(const char*, std::string& v) override { if (!v.empty()) refs.sounds.push_back(v); }
    void PrefabRef(const char*, std::string& v) override { if (!v.empty()) refs.prefabs.push_back(v); }
    void Linked(const char*, RefBase& r, const char*, RefBase::Finder) override { if (!r.prefab.empty()) refs.prefabs.push_back(r.prefab); }
    void StatesRef(const char*, std::string& v) override { if (!v.empty()) refs.states.push_back(v); }
    void ClipRef(const char*, std::string& v, bool model) override { if (v.empty()) return; if (!model) refs.animations.push_back(v); else if (const size_t at = v.rfind('/'); at != std::string::npos && v.compare(0, 9, "Humanoid/")) refs.meshes.push_back(v.substr(0, at)); }      // "Robot/Dance" belongs to the model Robot
    void MeshRef(const char*, std::string& v) override { if (!v.empty()) refs.meshes.push_back(v); }
    void ScriptRef(const char*, std::string& v) override { shader.clear(); if (!v.empty()) refs.scripts.push_back(v); }
    void Properties(std::vector<ScriptProperty>& v) override {
        if (shader.empty()) return;
        auto p = v; Shaders::Sync(p, shader); for (auto& x : p) if (x.type == ScriptProperty::Texture && !x.text.empty()) refs.textures.push_back(x.text);
    }
    void SceneRef(const char*, std::string& v) override { if (!v.empty()) refs.scenes.push_back(v); }
};
struct EmptyRefs : RefVisitor {     // references to objects and components that lead nowhere
    std::vector<std::pair<std::string, bool>> found;        // the field, and whether it was never set
    void Linked(const char* n, RefBase& r, const char*, RefBase::Finder) override { if (!r.Target()) found.push_back({ n, !r.object && r.prefab.empty() }); }
};
}

// ---------------------------------------------------------------- registry

std::vector<ComponentType>& ComponentTypes() { static std::vector<ComponentType> t; return t; }
ComponentRegistrar::ComponentRegistrar(const char* name, const char* category, std::function<std::unique_ptr<Component>()> f) {
    ComponentTypes().push_back({ name, category, std::move(f) });
}
const char* CurrentTypeName(const char* n) { return !_stricmp(n, "PlayerController4D") ? "FirstPersonController" : n; }
std::unique_ptr<Component> CreateComponent(const std::string& saved) {
    std::string name = CurrentTypeName(saved.c_str());
    for (auto& t : ComponentTypes()) if (t.name == name) return t.create();
    return nullptr;
}

// ---------------------------------------------------------------- GameObject

Affine4 GameObject::World() const { return parent ? parent->World() * transform.Local() : transform.Local(); }
Vec4 GameObject::WorldPosition() const { return parent ? parent->World().Point(transform.position) : transform.position; }
Vec4 GameObject::WorldScale() const { return parent ? parent->WorldScale() * transform.scale : transform.scale; }
void GameObject::SetWorldScale(const Vec4& s) { const Vec4 above = parent ? parent->WorldScale() : Vec4(1, 1, 1, 1); for (int i = 0; i < 4; i++) transform.scale[i] = above[i] ? s[i] / above[i] : s[i]; }
Mat4 GameObject::WorldRotation() const { return parent ? parent->WorldRotation() * transform.rotation : transform.rotation; }
void GameObject::SetWorldPosition(const Vec4& p) { transform.position = parent ? Inverse(parent->World()).Point(p) : p; }
void GameObject::SetWorldRotation(const Mat4& r) { transform.rotation = Orthonormalize(parent ? Transpose(parent->WorldRotation()) * r : r); }
const GameObject* GameObject::WholeSource() const { for (auto* o = this; o; o = o->parent) if (o->whole) return o; return nullptr; }
float GameObject::WholeShift(float w) const { auto* o = WholeSource(); return o ? std::clamp(w - o->WorldPosition().w, o->wholeFrom, std::max(o->wholeFrom, o->wholeTo)) : 0; }
bool GameObject::IsActiveInHierarchy() const { return active && !destroyed && (!parent || parent->IsActiveInHierarchy()); }
bool GameObject::IsDescendantOf(const GameObject* o) const {
    for (auto* p = parent; p; p = p->parent) if (p == o) return true;
    return false;
}
Component* GameObject::Add(const std::string& type) {
    auto c = CreateComponent(type);
    if (!c) return nullptr;
    c->owner = this;
    components.push_back(std::move(c));
    return components.back().get();
}

// ---------------------------------------------------------------- Scene

void Environment::Reflect(Visitor& v) {
    v.Color("Sky Top", skyTop);
    v.Color("Sky Horizon", skyHorizon);
    v.Color("Ground", ground);
    v.Float("Ambient", ambient, 0.01f, 0, 3);
    v.Float("Fog Density", fogDensity, 0.0005f, 0, 0.5f);
    v.Vector("Gravity", gravity);
    v.Bool("Passthrough", passthrough);
    v.Bool("Limit W", limitW); v.Float("Lowest W", lowestW, 0.05f); v.Float("Highest W", highestW, 0.05f);
}

GameObject* Scene::Create(const std::string& n, GameObject* parent) {
    auto o = std::make_unique<GameObject>();
    o->id = nextId++; o->name = n; o->parent = parent;
    auto& list = parent ? parent->children : roots;
    list.push_back(std::move(o)); indexStale = true;
    return list.back().get();
}

static void Visit(GameObject& o, const std::function<void(GameObject&)>& f) {
    f(o);
    for (size_t i = 0; i < o.children.size(); i++) Visit(*o.children[i], f);
}
void Scene::ForEach(const std::function<void(GameObject&)>& f) const {
    for (size_t i = 0; i < roots.size(); i++) Visit(*roots[i], f);  // by index: f may add objects
}
GameObject* Scene::Find(uint64_t id) const {
    if (indexStale) { index.clear(); ForEach([&](GameObject& o) { index[o.id] = &o; }); indexStale = false; }
    auto it = index.find(id);
    return it == index.end() ? nullptr : it->second;
}
void RefBase::To(const GameObject& o) { const auto* s = Scene::Current(); const std::string* p = s ? s->IsOriginal(o) : nullptr; object = p ? 0 : o.id; prefab = p ? *p : ""; number = 0; seen = nullptr; }
GameObject* Scene::Original(const std::string& name) const {
    auto i = originals.find(name); if (i == originals.end()) {
        std::string text, error; Json j; i = originals.emplace(name, nullptr).first;
        if (!Assets::SafeName(name) || !ReadTextFile(Assets::Root() + "/prefabs/" + name + ".prefab4d", text) || !Json::Parse(text, j, error)) LOG_ERROR("There is no prefab named '%s'", name.c_str()); else { i->second = std::make_unique<Scene>(); i->second->Instantiate(j); }
    }
    return i->second && !i->second->roots.empty() ? i->second->roots[0].get() : nullptr;
}
const std::string* Scene::IsOriginal(const GameObject& o) const { if (originals.empty()) return nullptr; const GameObject* top = &o; while (top->parent) top = top->parent; for (auto& [name, s] : originals) if (s && !s->roots.empty() && s->roots[0].get() == top) return &name; return nullptr; }
void Scene::Destroy(GameObject& o) { if (auto* p = IsOriginal(o)) { LOG_WARN("The prefab '%s' itself cannot be destroyed, only the copies that SpawnPrefab makes of it", p->c_str()); return; } o.destroyed = true; }
GameObject* RefBase::Target() const { if (!prefab.empty()) { auto* now = Scene::Current(); return now ? now->Original(prefab) : nullptr; } auto* s = object ? Scene::Current() : nullptr; auto* o = s ? s->Find(object) : nullptr; return o && !o->destroyed ? o : nullptr; }
uint64_t References::Id(const Json& j) { const uint64_t id = j.type == Json::String ? strtoull(j.str.c_str(), nullptr, 10) : 0; return id < (1ull << 53) ? id : 0; }
void References::Each(Json& object, bool below, const std::function<void(Json&)>& f) {
    for (auto& [key, v] : object.obj) {
        if (key == "components") { for (auto& c : v.arr) for (auto& field : c.obj) if (field.second.type == Json::Object) for (auto& x : field.second.obj) if (x.first == "ref" && x.second.type == Json::String) f(x.second); }
        else if (below && (key == "children" || key == "objects")) for (auto& c : v.arr) Each(c, true, f);
    }
}
bool References::Any(const Json& object) { bool any = false; Each(const_cast<Json&>(object), true, [&](Json& id) { any |= !id.str.empty(); }); return any; }
bool GameObject::HasTag(const std::string& t) const { return !t.empty() && !_stricmp(tag.c_str(), t.c_str()); }
static Scene* s_current = nullptr;
Scene* Scene::Current() { return s_current; }
void Scene::MakeCurrent() { s_current = this; }
Scene::~Scene() { if (s_current == this) s_current = nullptr; }
GameObject* Scene::MainCamera() const { auto* c = FindGameCamera(*this); return c ? c->owner : nullptr; }
std::vector<GameObject*> Scene::FindAll(const std::string& n) const { std::vector<GameObject*> r; ForEach([&](GameObject& o) { if (!o.destroyed && o.name == n) r.push_back(&o); }); return r; }
std::vector<GameObject*> Scene::FindAllWithTag(const std::string& t) const { std::vector<GameObject*> r; ForEach([&](GameObject& o) { if (!o.destroyed && o.HasTag(t)) r.push_back(&o); }); return r; }
std::vector<GameObject*> Scene::FindAllWithComponent(const std::string& type) const { const char* t = CurrentTypeName(type.c_str()); std::vector<GameObject*> r; ForEach([&](GameObject& o) { if (o.destroyed) return; for (auto& c : o.components) if (!c->removed && !_stricmp(c->TypeName(), t)) { r.push_back(&o); return; } }); return r; }
GameObject* Scene::FindWithComponent(const std::string& type) const { GameObject* off = nullptr; for (auto* o : FindAllWithComponent(type)) { if (o->IsActiveInHierarchy()) return o; if (!off) off = o; } return off; }
GameObject* Scene::FindWithTag(const std::string& t) const {
    GameObject *r = nullptr, *inactive = nullptr;   // as in Find
    ForEach([&](GameObject& o) { if (r || o.destroyed || !o.HasTag(t)) return; if (o.IsActiveInHierarchy()) r = &o; else if (!inactive) inactive = &o; });
    return r ? r : inactive;
}
GameObject* Scene::Find(const std::string& n) const {
    GameObject *r = nullptr, *inactive = nullptr;   // an active object wins over one that is switched off
    ForEach([&](GameObject& o) { if (r || o.destroyed || o.name != n) return; if (o.IsActiveInHierarchy()) r = &o; else if (!inactive) inactive = &o; });
    return r ? r : inactive;
}

void GameObject::Remove(Component& c) { c.removed = true; c.enabled = false; if (auto* a = dynamic_cast<AudioSource*>(&c)) Audio::Stop(a->voice, 0.05f); }
static bool Flush(std::vector<std::unique_ptr<GameObject>>& list) {
    size_t before = list.size();
    list.erase(std::remove_if(list.begin(), list.end(), [](auto& o) { return o->destroyed; }), list.end());
    bool removed = list.size() != before;
    for (auto& o : list) { auto& c = o->components; if (std::any_of(c.begin(), c.end(), [](auto& x) { return x->removed; })) c.erase(std::remove_if(c.begin(), c.end(), [](auto& x) { return x->removed; }), c.end()); removed |= Flush(o->children); }
    return removed;
}
void Scene::FlushDestroyed() { SwitchOff(); if (Flush(roots)) indexStale = true; }
static void Each(const std::vector<std::unique_ptr<GameObject>>& list, bool on, const std::function<void(Component&, bool)>& f) { for (auto& o : list) { const bool a = on && o->active && !o->destroyed; for (auto& c : o->components) f(*c, a); Each(o->children, a, f); } }
void Scene::SwitchOff() {
    if (!awake) return; std::vector<Component*> off; Each(roots, true, [&](Component& c, bool on) { if (c.switchedOn && !(on && c.enabled && !c.removed)) off.push_back(&c); });
    RunOrder::Sort(off); for (auto* c : off) { c->switchedOn = false; c->OnDisable(*this); }
}
void Scene::End() {
    if (!awake) return; awake = false; MakeCurrent(); std::vector<Component*> all; Each(roots, true, [&](Component& c, bool) { if (c.switchedOn) all.push_back(&c); });
    RunOrder::Sort(all); for (auto* c : all) { c->switchedOn = false; c->OnDisable(*this); }
}
void Scene::Wake(GameObject& o) {
    if (!awake || o.destroyed || !o.IsActiveInHierarchy()) return; std::vector<Component*> all; std::function<void(GameObject&)> add = [&](GameObject& x) { if (!x.active || x.destroyed) return; for (auto& c : x.components) all.push_back(c.get()); for (auto& k : x.children) add(*k); }; add(o);
    RunOrder::Sort(all); for (auto* c : all) if (!c->awoken && !c->removed) { c->awoken = true; c->Awake(*this); }
    for (auto* c : all) if (!c->switchedOn && c->enabled && !c->removed && !c->owner->destroyed && c->owner->IsActiveInHierarchy()) { c->switchedOn = true; c->OnEnable(*this); }
}

GameObject* Scene::FindNear(const GameObject& from, const std::string& name) const {
    std::function<GameObject*(const GameObject&)> below = [&](const GameObject& o) -> GameObject* { for (auto& c : o.children) if (!c->destroyed && c->name == name && c.get() != &from) return c.get(); for (auto& c : o.children) if (auto* r = below(*c)) return r; return nullptr; };
    if (name.empty()) return nullptr;
    if (auto* r = below(from)) return r; for (auto* p = from.parent; p; p = p->parent) { if (p->name == name && !p->destroyed) return p; if (auto* r = below(*p)) return r; }
    GameObject* r = nullptr; ForEach([&](GameObject& o) { if (!r && &o != &from && !o.destroyed && o.name == name) r = &o; }); return r;
}
bool GameObject::SetParent(GameObject* p, bool keepPlace) { auto* s = Scene::Current(); if (!s || s->Find(id) != this) { LOG_WARN("SetParent: '%s' is not in the scene that runs", name.c_str()); return false; } return s->SetParent(*this, p, keepPlace); }
bool Scene::SetParent(GameObject& o, GameObject* p, bool keepPlace) {
    if (p == o.parent) return true; auto no = [&](const char* why) { LOG_WARN("SetParent: '%s' %s", o.name.c_str(), why); return false; };
    if (p && (p == &o || p->IsDescendantOf(&o))) return no("cannot be below itself"); if (IsOriginal(o) || (p && Find(p->id) != p)) return no("and its parent have to be in the scene, not in a prefab");
    if (p && net && net->state == NetSession::Running && net->NetIdOf(o)) return no("is shared with other players, so it cannot have a parent");
    const Transform4 own = o.transform; const Vec4 size = o.WorldScale(); if (!Reparent(o, p)) return false; if (keepPlace) o.SetWorldScale(size); else o.transform = own; return true;
}
bool Scene::Reparent(GameObject& o, GameObject* np) {
    if (np == &o || np == o.parent || (np && np->IsDescendantOf(&o))) return false;
    Affine4 world = o.World(); Mat4 rot = o.WorldRotation();
    auto& from = o.parent ? o.parent->children : roots;
    auto it = std::find_if(from.begin(), from.end(), [&](auto& p) { return p.get() == &o; });
    auto owned = std::move(*it);
    from.erase(it);
    o.parent = np;
    (np ? np->children : roots).push_back(std::move(owned));
    o.SetWorldPosition(world.t);
    o.SetWorldRotation(rot);
    return true;
}

static bool Online(const Scene& s) { return s.net && s.net->state != NetSession::Ended; }       // the others would not wait
bool Scene::IsStopped() const { return (paused || speed <= 0) && !Online(*this); }
float Scene::Scaled(float dt) const { return Online(*this) ? dt : IsStopped() ? 0 : dt * std::clamp(speed, 0.0f, 10.0f); }
void Scene::Update(float real) {
    MakeCurrent();
    hold = false; const bool stopped = IsStopped(); const float dt = Scaled(real);
    time += dt; clock += real;
    hud.clear(); labels.clear(); gizmos.erase(std::remove_if(gizmos.begin(), gizmos.end(), [&](GizmoLine& g) { g.left -= dt; return g.left <= 0 && (dt > 0 || g.left == 0); }), gizmos.end());
    if (!begun) { begun = true; StartSpot::Begin(*this); }
    const auto session = net; if (session) session->Begin(*this, real); if (arrived) { const auto f = std::move(arrived); arrived = nullptr; f(*this); }
    std::vector<Component*> live, asleep; awake = true;
    for (int round = 0; round < 10; round++) {          // Awake can switch on other objects, which wake up in the same frame
        live.clear(); asleep.clear(); Each(roots, true, [&](Component& c, bool on) { if (!on || c.removed) return; if (c.enabled) live.push_back(&c); if (!c.awoken) asleep.push_back(&c); });
        if (asleep.empty()) break; RunOrder::Sort(asleep); for (auto* c : asleep) if (!c->awoken && !c->owner->destroyed && !c->removed) { c->awoken = true; c->Awake(*this); }
    }
    RunOrder::Sort(live); auto runs = [](Component* c) { return c->enabled && !c->removed && !c->owner->destroyed && c->owner->IsActiveInHierarchy(); };
    for (auto* c : live) if (!c->switchedOn && runs(c)) { c->switchedOn = true; c->OnEnable(*this); }
    std::vector<Component*> fresh; for (auto* c : live) if (!c->started && runs(c)) { c->started = true; c->Start(*this); if (tellEmpty) fresh.push_back(c); }
    for (auto* c : fresh) if (!c->owner->destroyed && !c->removed) {          // now, as Start often finds them
        EmptyRefs v; c->Reflect(v); for (auto& [field, never] : v.found) if (toldEmpty.insert(std::string(c->TypeName()) + "/" + field + "/" + c->owner->name).second) LOG_WARN("%s on '%s': %s %s", c->TypeName(), c->owner->name.c_str(), field.c_str(), never ? "is not set" : "refers to something that is not there");
    }
    UI::Update(*this, real);
    if (!inputs) inputs = std::make_shared<InputTracker>();
    for (auto& e : std::shared_ptr<InputTracker>(inputs)->Step(real, IsPlaying())) {
        if (scripts) Scripts::Input(*this, e);
        for (auto* c : live) if (!c->owner->destroyed && !c->removed && (!stopped || c->RunsPaused())) c->OnInput(*this, e);
    }
    RunTimers(dt);
    for (auto* c : live) if (!c->owner->destroyed && !c->removed && (!stopped || c->RunsPaused())) c->Update(*this, dt);
    if (session && session == net) session->End(*this, real);
    FlushDestroyed();
    PoseModels(*this);
    Audio::Hold(this, IsStopped()); PlaySounds(*this);
}

Json Scene::SaveObject(const GameObject& o) {
    Json j = Json::MakeObject();
    j.Set("id", (double)o.id);
    if (!o.prefab.empty()) j.Set("prefab", o.prefab); if (o.part) j.Set("part", (double)o.part);
    j.Set("name", o.name);
    if (!o.tag.empty()) j.Set("tag", o.tag);
    j.Set("active", o.active);
    j.Set("position", ToJson(o.transform.position));
    j.Set("rotation", ToJson(ToAngles(o.transform.rotation)));
    j.Set("scale", ToJson(o.transform.scale));
    if (o.whole) { Json r = Json::MakeArray(); r.arr.push_back((double)o.wholeFrom); r.arr.push_back((double)o.wholeTo); j.Set("seenWhole", std::move(r)); }
    Json comps = Json::MakeArray();
    for (auto& c : o.components) if (!c->removed) {
        Json cj = Json::MakeObject();
        if (auto* m = dynamic_cast<MissingComponent*>(c.get())) { cj = m->data; for (auto& f : cj.obj) if (f.first == "enabled") f.second = Json(m->enabled); comps.arr.push_back(std::move(cj)); continue; }
        cj.Set("type", c->TypeName());
        cj.Set("enabled", c->enabled);
        SaveVisitor v(cj);
        c->Reflect(v);
        comps.arr.push_back(std::move(cj));
    }
    j.Set("components", std::move(comps));
    Json kids = Json::MakeArray();
    for (auto& k : o.children) if (!k->destroyed) kids.arr.push_back(SaveObject(*k));
    j.Set("children", std::move(kids));
    return j;
}

std::unique_ptr<GameObject> Scene::ReadObject(const Json& j, bool keepIds) {
    auto o = std::make_unique<GameObject>();
    if (auto* f = j.Find("id"); keepIds && f && f->num >= 1) { o->id = (uint64_t)f->num; nextId = std::max(nextId, o->id + 1); }
    else o->id = nextId++;
    if (auto* f = j.Find("prefab")) o->prefab = f->StringOr(""); if (auto* f = j.Find("part"); f && f->num >= 1) o->part = (uint64_t)f->num;
    if (auto* f = j.Find("name")) o->name = f->StringOr("GameObject");
    if (auto* f = j.Find("tag")) o->tag = f->StringOr("");
    if (auto* f = j.Find("active")) o->active = f->BoolOr(true);
    FromJson(j.Find("position"), o->transform.position);
    FromJson(j.Find("scale"), o->transform.scale);
    if (auto* f = j.Find("seenWhole"); f && f->arr.size() == 2) { o->whole = true; o->wholeFrom = (float)f->arr[0].num; o->wholeTo = std::max(o->wholeFrom, (float)f->arr[1].num); }
    Angles6 e; FromJson(j.Find("rotation"), e);
    o->transform.rotation = FromAngles(e);
    if (auto* cs = j.Find("components")) for (auto& cj : cs->arr) {
        auto* t = cj.Find("type");
        std::string type = t ? t->str : "";
        Component* c = o->Add(type);
        if (!c) {
            LOG_WARN("Unknown component '%s' on '%s'. It does nothing, but its values are kept.", type.c_str(), o->name.c_str()); if (type.empty()) continue;
            auto m = std::make_unique<MissingComponent>(); m->type = type; m->data = cj; m->owner = o.get(); if (auto* f = cj.Find("enabled")) m->enabled = f->BoolOr(true); o->components.push_back(std::move(m)); continue;
        }
        if (auto* f = cj.Find("enabled")) c->enabled = f->BoolOr(true);
        LoadVisitor v(cj);
        c->Reflect(v);
    }
    if (auto* ks = j.Find("children")) for (auto& k : ks->arr) {
        o->children.push_back(ReadObject(k, keepIds));
        o->children.back()->parent = o.get();
    }
    return o;
}

GameObject* Scene::SpawnFile(const std::string& prefab, const Vec4& position, const Mat4* rotation) {
    std::string text, error; Json j; if (!Assets::SafeName(prefab) || !ReadTextFile(Assets::Root() + "/prefabs/" + prefab + ".prefab4d", text) || !Json::Parse(text, j, error)) { LOG_ERROR("There is no prefab named '%s'", prefab.c_str()); return nullptr; }
    auto* o = Instantiate(j); o->SetWorldPosition(position); if (rotation) o->SetWorldRotation(*rotation); Wake(*o); return o;
}
GameObject* Scene::SpawnPrefab(const std::string& prefab, const Vec4& position) { return SpawnFile(prefab, position, nullptr); }
GameObject* Scene::SpawnPrefab(const std::string& prefab, const Vec4& position, const Mat4& rotation) { return SpawnFile(prefab, position, &rotation); }
GameObject* Prefab::Spawn(Scene& s, const Vec4& position) const { return name.empty() ? nullptr : s.SpawnPrefab(name, position); }
GameObject* Prefab::Spawn(Scene& s, const Vec4& position, const Mat4& rotation) const { return name.empty() ? nullptr : s.SpawnPrefab(name, position, rotation); }
GameObject* Scene::SpawnPrefab(const GameObject* original, const Vec4& position) { if (original) return SpawnPrefab(*original, position); LOG_WARN("SpawnPrefab: nothing is chosen, so there is nothing to copy"); return nullptr; }
GameObject* Scene::SpawnPrefab(const GameObject* original, const Vec4& position, const Mat4& rotation) { if (original) return SpawnPrefab(*original, position, rotation); LOG_WARN("SpawnPrefab: nothing is chosen, so there is nothing to copy"); return nullptr; }
GameObject* Scene::SpawnPrefab(const GameObject& original, const Vec4& position) { return SpawnPrefab(original, position, original.WorldRotation()); }
GameObject* Scene::SpawnPrefab(const GameObject& original, const Vec4& position, const Mat4& rotation) {
    const Vec4 size = original.WorldScale(); Json j = SaveObject(original); auto* o = Instantiate(j); o->active = true; o->transform.position = position; o->transform.rotation = Orthonormalize(rotation); o->transform.scale = size; Wake(*o); return o;
}

// ---------------------------------------------------------------- events and timers of C++ components

bool Scene::Alive(uint64_t object, const Component* who) const { if (!who) return true; auto* o = Find(object); if (o && !o->destroyed) for (auto& c : o->components) if (c.get() == who) return !c->removed; return false; }
void Scene::Hear(const std::string& key, Component* who, Listener call) { native.events[key].push_back({ who ? who->owner->id : 0, who, std::move(call) }); }
void Scene::On(const std::string& e, Component* who, Listener call) { Hear("scene/" + e, who, std::move(call)); }
void Scene::On(const GameObject& o, const std::string& e, Component* who, Listener call) { native.events[std::to_string(o.id) + "/" + e].push_back({ who ? who->owner->id : 0, who, std::move(call) }); }
void Scene::Fire(const std::string& e, const Json& a) { Scripts::Fire(*this, "scene/" + e, a); }
void Scene::Fire(const GameObject& o, const std::string& e, const Json& a) { Scripts::Fire(*this, std::to_string(o.id) + "/" + e, a); }
void Scene::After(float seconds, Component* who, std::function<void()> call) { native.timers.push_back({ who ? who->owner->id : 0, who, seconds, std::move(call) }); }
bool Scene::HasListeners(const std::string& key) const { auto it = native.events.find(key); return it != native.events.end() && !it->second.empty(); }
int Scene::CallListeners(const std::string& key, const Json& a) {
    auto it = native.events.find(key); if (it == native.events.end()) return 0; if (native.depth >= 20) { LOG_ERROR("The event '%s' keeps firing itself", key.substr(key.find('/') + 1).c_str()); return 0; }
    auto& list = it->second; list.erase(std::remove_if(list.begin(), list.end(), [&](auto& l) { return !Alive(l.object, l.who); }), list.end());
    struct Depth { int& d; Depth(int& x) : d(x) { d++; } ~Depth() { d--; } } depth(native.depth); int n = 0; const auto now = list;        // the list may change while it runs
    for (auto& l : now) if (Alive(l.object, l.who) && (!l.who || l.who->enabled)) { l.call(a); n++; }
    return n;
}
void Scene::RunTimers(float dt) {
    std::vector<Native::Timer> due; for (auto& t : native.timers) if ((t.left -= dt) <= 0) due.push_back(std::move(t));
    if (due.empty()) return; native.timers.erase(std::remove_if(native.timers.begin(), native.timers.end(), [](auto& t) { return t.left <= 0; }), native.timers.end());
    for (auto& t : due) if (Alive(t.object, t.who)) t.call();
}

std::vector<GameObject*> Scene::Instantiate(const std::vector<std::pair<const Json*, GameObject*>>& all, const std::function<bool(uint64_t)>& outside) {
    std::vector<GameObject*> r; bool any = false; for (auto& x : all) any |= References::Any(*x.first);
    auto put = [&](std::unique_ptr<GameObject> o, GameObject* parent) { o->parent = parent; auto& list = parent ? parent->children : roots; list.push_back(std::move(o)); indexStale = true; r.push_back(list.back().get()); };
    if (!any) { for (auto& [j, parent] : all) put(ReadObject(*j, false), parent); return r; }
    // The new ids are given out here already, so that the references can follow.
    uint64_t next = nextId; std::map<uint64_t, uint64_t> fresh; std::vector<Json> copies; for (auto& x : all) copies.push_back(*x.first);
    std::function<void(Json&)> number = [&](Json& o) {
        Json* id = nullptr; for (auto& [k, v] : o.obj) if (k == "id") id = &v; if (id && id->num >= 1) fresh.emplace((uint64_t)id->num, next); if (id) *id = Json((double)next); else o.Set("id", (double)next); next++;
        for (auto& [k, v] : o.obj) if (k == "children") for (auto& c : v.arr) number(c); };
    for (auto& c : copies) number(c);
    for (auto& c : copies) References::Each(c, true, [&](Json& ref) { const uint64_t id = References::Id(ref); auto i = fresh.find(id); if (i != fresh.end()) ref = Json(std::to_string(i->second)); else if (id && outside && !outside(id)) ref = Json(""); });
    for (size_t i = 0; i < all.size(); i++) put(ReadObject(copies[i], true), all[i].second); return r;
}
GameObject* Scene::Instantiate(const Json& j, GameObject* parent) {
    if (References::Any(j)) return Instantiate({ { &j, parent } })[0];
    auto o = ReadObject(j, false);
    o->parent = parent;
    auto& list = parent ? parent->children : roots;
    list.push_back(std::move(o)); indexStale = true;
    return list.back().get();
}

Json Scene::Save() const {
    Json j = Json::MakeObject();
    j.Set("format", "4DSpace scene");
    j.Set("version", 1);
    j.Set("name", name);
    Json e = Json::MakeObject();
    SaveVisitor v(e);
    const_cast<Environment&>(env).Reflect(v);
    j.Set("environment", std::move(e));
    Json objs = Json::MakeArray();
    for (auto& o : roots) if (!o->destroyed) objs.arr.push_back(SaveObject(*o));
    j.Set("objects", std::move(objs));
    Json shared = Json::MakeArray(); for (auto& l : lanes) { Json one = Json::MakeArray(); for (auto id : l) if (auto* o = Find(id); o && !o->destroyed) one.arr.push_back((double)id); if (one.arr.size() > 1) shared.arr.push_back(std::move(one)); } if (!shared.arr.empty()) j.Set("lanes", std::move(shared));
    return j;
}

const std::vector<uint64_t>* Scene::LaneOf(uint64_t id) const { for (auto& l : lanes) if (std::find(l.begin(), l.end(), id) != l.end()) return &l; return nullptr; }
void Scene::MergeLanes(const std::vector<uint64_t>& ids) {
    std::vector<uint64_t> all; auto add = [&](uint64_t id) { if (Find(id) && std::find(all.begin(), all.end(), id) == all.end()) all.push_back(id); };
    for (auto id : ids) { if (auto* l = LaneOf(id)) { const auto whole = *l; SplitLane(id); for (auto x : whole) add(x); } add(id); } if (all.size() > 1) lanes.push_back(std::move(all));
}
void Scene::SplitLane(uint64_t id) { lanes.erase(std::remove_if(lanes.begin(), lanes.end(), [&](auto& l) { return std::find(l.begin(), l.end(), id) != l.end(); }), lanes.end()); }
void Scene::LeaveLane(uint64_t id) { for (auto& l : lanes) l.erase(std::remove(l.begin(), l.end(), id), l.end()); lanes.erase(std::remove_if(lanes.begin(), lanes.end(), [](auto& l) { return l.size() < 2; }), lanes.end()); }

void Scene::Clear() { End(); lanes.clear(); gizmos.clear(); Audio::Hold(this, false); Audio::StopScene(this, true, 0.05f); paused = false; speed = 1; clock = 0; native.events.clear(); native.timers.clear(); begun = false; roots.clear(); originals.clear(); index.clear(); indexStale = true; scripts.reset(); inputs.reset(); env = {}; name = "Untitled"; nextId = firstMade = 1; time = 0; score = 0; globals.clear(); nextScene.clear(); hud.clear(); const float width = ui.width, pixels = ui.pixels; ui = {}; ui.width = width; ui.pixels = pixels; }

void Scene::Load(const Json& j) {
    Clear();
    if (auto* f = j.Find("name")) name = f->StringOr("Untitled");
    if (auto* e = j.Find("environment")) { LoadVisitor v(*e); env.Reflect(v); }
    if (auto* os = j.Find("objects")) for (auto& o : os->arr) roots.push_back(ReadObject(o, true));
    References::Each(const_cast<Json&>(j), true, [&](Json& ref) { nextId = std::max(nextId, References::Id(ref) + 1); });       // the number of an object that was deleted is not given to another one, which something would then refer to
    indexStale = true; firstMade = nextId; loads++;
    if (auto* ls = j.Find("lanes")) for (auto& l : ls->arr) { std::vector<uint64_t> ids; for (auto& id : l.arr) if (id.num >= 1) ids.push_back((uint64_t)id.num); MergeLanes(ids); }
}

void Scene::LoadScene(const std::string& n) { if (!net || !net->Redirect(*this, n)) nextScene = n; }
void Scene::SwitchTo(const Json& j) {
    End(); int keepScore = score; auto keepGlobals = std::move(globals);
    Load(j);
    score = keepScore; globals = std::move(keepGlobals);
}
Vec4 ParticleKeys::At(const std::vector<ParticleKey>& k, float t) {
    if (k.empty()) return { 1, 1, 1, 1 };
    if (t <= k.front().t) return k.front().v;
    for (size_t i = 1; i < k.size(); i++) if (t < k[i].t) return k[i - 1].v + (k[i].v - k[i - 1].v) * ((t - k[i - 1].t) / std::max(k[i].t - k[i - 1].t, 1e-6f));
    return k.back().v;
}
std::string ParticleKeys::Text(const std::vector<ParticleKey>& keys, bool color) {
    std::string r; char b[120];
    for (auto& k : keys) { if (color) snprintf(b, sizeof b, "%.5g:%.5g,%.5g,%.5g,%.5g", k.t, k.v.x, k.v.y, k.v.z, k.v.w); else snprintf(b, sizeof b, "%.5g:%.5g", k.t, k.v.x); r += (r.empty() ? "" : "; ") + std::string(b); }
    return r;
}
bool ParticleKeys::Parse(const std::string& text, std::vector<ParticleKey>& keys, bool color) {
    std::vector<ParticleKey> r; const char* c = text.c_str();
    while (*c) {
        ParticleKey k; float n[5]; int want = color ? 5 : 2;
        for (int i = 0; i < want; i++) { char* e; n[i] = strtof(c, &e); if (e == c || !std::isfinite(n[i])) return false; c = e; while (*c == ' ') c++; if (i + 1 < want) { if (*c != (i ? ',' : ':')) return false; c++; } }
        k.t = std::clamp(n[0], 0.0f, 1.0f); k.v = color ? Vec4(n[1], n[2], n[3], n[4]) : Vec4(n[1], 0, 0, 0); r.push_back(k);
        while (*c == ' ' || *c == ';') c++;
    }
    if (r.empty() || r.size() > 64) return false;
    std::stable_sort(r.begin(), r.end(), [](auto& a, auto& b) { return a.t < b.t; }); keys = r; return true;
}

AssetReferences ReferencesOf(const std::function<void(Visitor&)>& reflect) { RefVisitor v; reflect(v); return v.refs; }
AssetReferences Scene::References() const { return ReferencesOf([&](Visitor& v) { ForEach([&](GameObject& o) { for (auto& c : o.components) c->Reflect(v); }); }); }

Json WriteFields(const std::function<void(Visitor&)>& reflect) { Json j = Json::MakeObject(); SaveVisitor v(j); reflect(v); return j; }
void ReadFields(const Json& j, const std::function<void(Visitor&)>& reflect) { LoadVisitor v(j); reflect(v); }

bool ReadTextFile(const std::string& path, std::string& out) {
    std::ifstream f(std::filesystem::u8path(path), std::ios::binary);
    if (!f) return false;
    std::stringstream s; s << f.rdbuf(); out = s.str();
    return true;
}
bool WriteTextFile(const std::string& path, const std::string& text) {
    // Write next to the target, then swap, so a failed save never destroys the old file.
    std::error_code ec;
    auto p = std::filesystem::u8path(path), tmp = p; tmp += ".tmp";
    { std::ofstream f(tmp, std::ios::binary); f << text; f.flush(); if (!f) return false; }
    std::filesystem::rename(tmp, p, ec);
    return !ec;
}
