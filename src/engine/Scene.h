// GameObject / Component model, scene serialization and the component registry.
#pragma once
#include "Json.h"
#include "Math4D.h"
#include <cstdint>
#include <functional>
#include <set>
#include <map>
#include <memory>
#include <string>
#include <stdexcept>
#include <typeinfo>
#include <unordered_map>
#include <vector>

class Scene;
struct GameObject; struct Component;

// How things are named here, so that a name can be guessed:
//   World...       in the scene: WorldPosition(), WorldRotation(), WorldScale(), and SetWorld... to change it. `transform` is relative to the parent
//   Is..., Has...  questions that are answered with yes or no
//   ...End         the opposite of an event that begins: OnCollision, OnCollisionEnd
// Angles that people write or read are in degrees: Rotate, Angles6, SetSpin. Names that were different before still work, but the compiler says what they are called now.
#define FORMERLY(now) [[deprecated("it is called " now " now")]]

// A value that a Lua script or a shader exposes to the inspector.
struct ScriptProperty {
    enum Type { Number, Bool, String, Vector, Color, Texture, Prefab };   // Texture: a file name in `text`; Prefab: a name
    std::string name; Type type = Number;
    float number = 0; bool flag = false; std::string text; Vec4 vec; float min = 0, max = 0;   // min == max: unbounded
};
struct ScriptRuntime;
constexpr const char* kMainCamera = "MainCamera";      // a tag

// A value that changes over the life of a particle: keys sorted by time, 0 to 1. Numbers use only v.x.
struct ParticleKey { float t = 0; Vec4 v; };
namespace ParticleKeys {
Vec4 At(const std::vector<ParticleKey>& keys, float t);
std::string Text(const std::vector<ParticleKey>& keys, bool color);          // "0:1; 0.5:0.2" or "0:1,0.5,0.2,1; ..."
bool Parse(const std::string& text, std::vector<ParticleKey>& keys, bool color);   // leaves keys alone if the text is wrong
}

// A prefab that a script works with. As a field, v.PrefabRef("Bullet", bullet), it is chosen in the Inspector, and follows when the prefab gets another name.
struct Prefab {
    std::string name;                          // the file in assets/prefabs, without its ending; empty: none is chosen
    Prefab() = default; Prefab(const char* n) : name(n) {} Prefab(std::string n) : name(std::move(n)) {}
    explicit operator bool() const { return !name.empty(); } bool empty() const { return name.empty(); }
    operator const std::string&() const { return name; }
    GameObject* Spawn(class Scene& scene, const Vec4& position) const;        // a copy of it; null if none is chosen or the file is gone
    GameObject* Spawn(class Scene& scene, const Vec4& position, const Mat4& rotation) const;
};

// What Ref<T> below keeps: the object by its number, so that it may get another name, and which of its components of that kind.
struct RefBase {
    uint64_t object = 0; int number = 0;       // 0: none; number: 0 for the first one
    std::string prefab;                        // or a prefab, by its name. Then it refers to the original: it is not in the scene and nothing runs on it, but it can be read, and SpawnPrefab makes copies of it
    mutable const Component* seen = nullptr;   // the one that was found last. Only compared, as it may be gone
    using Finder = Component* (*)(const GameObject&, int);
    GameObject* Target() const;                // in the scene that runs; null if there is none, or it was destroyed
    void To(const GameObject& o);              // refers to this one from now on
};
template <class T> struct Ref;

// Every component describes its fields once in Reflect(). Saving, loading, undo and the
// inspector are all visitors over that description.
struct Visitor {
    virtual ~Visitor() = default;
    virtual void Float(const char* name, float& v, float speed = 0.05f, float min = 0, float max = 0) = 0;  // min==max: unbounded
    virtual void Bool(const char* name, bool& v) = 0;
    virtual void Vector(const char* name, Vec4& v, float speed = 0.05f) = 0;
    virtual void Planes(const char* name, Angles6& v) = 0;
    virtual void Color(const char* name, Vec4& v) = 0;
    virtual void Enum(const char* name, int& v, const char* const* names, int count) = 0;
    virtual void Text(const char* name, std::string& v) = 0;
    virtual void MeshRef(const char* name, std::string& v) = 0;
    virtual void SceneRef(const char* name, std::string& v) = 0;    // name of another scene, checked when building a game
    virtual void ScriptRef(const char* name, std::string& v) = 0;   // Lua file, checked when building a game
    virtual void Properties(std::vector<ScriptProperty>& v) = 0;
    virtual void MaterialRef(const char* name, std::string& v) { Text(name, v); }
    virtual void TextureRef(const char* name, std::string& v) { Text(name, v); }
    virtual void SoundRef(const char* name, std::string& v) { Text(name, v); }
    virtual void ActionRef(const char* name, std::string& v) { Text(name, v); }     // an action of Window > Input
    virtual void ClipRef(const char* name, std::string& v, bool /*of a model*/) { Text(name, v); }      // an animation, or one that came with the model
    virtual void StatesRef(const char* name, std::string& v) { Text(name, v); }     // animation states
    virtual void ObjectRef(const char* name, std::string& v) { Text(name, v); }     // the name of another object, see Scene::FindNear
    virtual void LayerRef(const char* name, std::string& v, bool /*several*/) { Text(name, v); }        // collision layers, several with commas between them
    virtual void ShaderRef(const char* name, std::string& v, bool /*fullscreen*/) { Text(name, v); }   // its properties follow with Properties()
    virtual void Int(const char* name, int& v, int min = 0, int max = 0) { float f = (float)v; Float(name, f, 0.1f, (float)min, (float)max); v = (int)std::lround(f); }
    virtual void Keys(const char* name, std::vector<ParticleKey>& v, bool color) { std::string s = ParticleKeys::Text(v, color); Text(name, s); ParticleKeys::Parse(s, v, color); }
    virtual void PrefabRef(const char* name, std::string& v) { Text(name, v); }     // the name of a prefab, for Scene::SpawnPrefab
    void PrefabRef(const char* name, Prefab& v) { PrefabRef(name, v.name); }
    // An object, or a component of it if `find` is given. type: what it is called.
    virtual void Linked(const char* /*name*/, RefBase&, const char* /*type*/, RefBase::Finder /*find*/) {}
    template <class T> void ComponentRef(const char* name, Ref<T>& v) { Linked(name, v, Ref<T>::Type(), Ref<T>::kFind); }
    template <class T> void ObjectRef(const char* name, Ref<T>& v) { ComponentRef(name, v); }
    virtual bool Interactive() const { return false; }              // the inspector: fields without effect may be left out
};

struct InputEvent; struct InputTracker;
struct Component {
    GameObject* owner = nullptr;
    bool enabled = true;
    bool started = false;
    bool removed = false;                      // by GameObject::Remove, gone at the end of the frame
    bool awoken = false, switchedOn = false; int order = 0, orderSeen = 0;      // Awake ran; OnEnable ran last, not OnDisable. order: see RunOrder.h
    virtual ~Component() = default;
    virtual const char* TypeName() const = 0;
    virtual void Reflect(Visitor&) {}
    virtual void Awake(Scene&) {}                                   // once, as soon as its object is there and active, even if the component is switched off. Every Awake runs before the first Start
    virtual void OnEnable(Scene&) {}                                // each time it begins to run: after Awake, and when it or its object was switched on again
    virtual void OnDisable(Scene&) {}                               // each time it stops: switched off, removed or destroyed, or the scene ends
    virtual void Start(Scene&) {}                                   // once, before its first Update
    virtual void Update(Scene&, float /*dt*/) {}
    virtual void OnCollision(Scene&, GameObject& /*other*/) {}      // first contact
    virtual void OnCollisionEnd(Scene& s, GameObject& other) { OnCollisionExit(s, other); }      // contact ended
    virtual void OnCollisionExit(Scene&, GameObject& /*other*/) {}  // the former name of OnCollisionEnd
    virtual void OnTrigger(Scene& s, GameObject& other) { OnCollision(s, other); }              // the same when one of the two colliders is a trigger. Without these two such touches count as collisions
    virtual void OnTriggerEnd(Scene& s, GameObject& other) { OnCollisionEnd(s, other); }
    virtual void OnAnimationEnd(Scene&, const std::string& /*clip*/) {}
    virtual void OnInput(Scene&, const InputEvent&) {}              // an action starts, goes on, completes or is cancelled; see Actions.h
    virtual bool RunsPaused() const { return false; }               // while the scene is stopped: Update(scene, 0) and OnInput go on, as for scripts that open and close a menu
    virtual void OnMessage(Scene&, const std::string& /*name*/, const Json& /*arguments, a list*/) {}      // Scripts::Send or, in Lua, object:send
};

// Takes the place of a component whose type is not known, such as a C++ script that does not compile right now. Keeps its values for when it is back.
struct MissingComponent : Component { std::string type; Json data; const char* TypeName() const override { return type.c_str(); } };

struct ComponentType { std::string name, category; std::function<std::unique_ptr<Component>()> create; };
std::vector<ComponentType>& ComponentTypes();
std::unique_ptr<Component> CreateComponent(const std::string& name);
const char* CurrentTypeName(const char* name);    // today's name of a component that was renamed
struct ComponentRegistrar { ComponentRegistrar(const char* name, const char* category, std::function<std::unique_ptr<Component>()> f); };
#define REGISTER_COMPONENT(T, CATEGORY) \
    const char* T::TypeName() const { return #T; } \
    static ComponentRegistrar s_register_##T(#T, CATEGORY, [] { return std::unique_ptr<Component>(new T()); })

struct GameObject;
struct Transform4 {
    Vec4 position;
    Mat4 rotation;             // orthonormal
    Vec4 scale{ 1, 1, 1, 1 };
    GameObject* owner = nullptr;                // the object that it belongs to; null for one that stands for itself, such as a copy in a variable
    Transform4() = default; Transform4(const Transform4& t) : position(t.position), rotation(t.rotation), scale(t.scale) {}
    Transform4& operator=(const Transform4& t) { position = t.position; rotation = t.rotation; scale = t.scale; return *this; }     // the owner stays
    Affine4 Local() const { return { rotation * Diagonal(scale), position }; }
    // Where its axes point, relative to the parent as everything here. GameObject has the same for the world.
    Vec4 Right() const { return rotation.Col(0); } Vec4 Up() const { return rotation.Col(1); } Vec4 Forward() const { return rotation.Col(2); } Vec4 Ana() const { return rotation.Col(3); }
    // Turns it so that its top or its front points this way. SetUp turns as little as possible; SetForward keeps it upright.
    void SetUp(const Vec4& d) { rotation = Orthonormalize(RotateTowards(Up(), d) * rotation); } void SetForward(const Vec4& d) { if (Length(d) > 1e-6f) rotation = Orthonormalize(d.AsForward()); }
};

struct GameObject {
    GameObject() { transform.owner = this; } GameObject(const GameObject&) = delete; GameObject& operator=(const GameObject&) = delete;
    uint64_t id = 0;
    std::string name = "GameObject";
    std::string tag;                           // what kind of thing it is, "Enemy". Several objects can have the same; case does not matter. See Scene::FindWithTag, and MainCamera below
    bool HasTag(const std::string& t) const;
    bool active = true;
    bool destroyed = false;    // removed at the end of the frame
    Transform4 transform;
    // Seen whole: while the viewer's W is between position W + wholeFrom and + wholeTo, the object and everything below it is cut through its middle, so it
    // shows its full size. Further away it shrinks as usual. Collisions follow the same rule, so that what is seen can be touched.
    bool whole = false; float wholeFrom = 0, wholeTo = 0;
    const GameObject* WholeSource() const;     // this object or the closest one above it with that setting, or null
    float WholeShift(float w) const;           // how far along W it is moved for a viewer at w
    // A copy of a prefab knows where it came from, see Prefabs.h. prefab: on its topmost object. part: the id that this object has in the prefab.
    std::string prefab; uint64_t part = 0;
    GameObject* parent = nullptr;
    std::vector<std::unique_ptr<GameObject>> children;
    std::vector<std::unique_ptr<Component>> components;

    // Its place in the scene. transform.position, .rotation and .scale are the same relative to the parent.
    Vec4 WorldPosition() const; Mat4 WorldRotation() const; Vec4 WorldScale() const;
    void SetWorldPosition(const Vec4& p); void SetWorldRotation(const Mat4& r); void SetWorldScale(const Vec4& s);
    Affine4 World() const;                     // all three in one, to bring points from the object into the scene: World().Point(p)
    // Where its right side, its top, its front and its fourth direction point in the scene.
    Vec4 Right() const { return WorldRotation().Col(0); } Vec4 Up() const { return WorldRotation().Col(1); } Vec4 Forward() const { return WorldRotation().Col(2); } Vec4 Ana() const { return WorldRotation().Col(3); }
    void SetUp(const Vec4& d) { SetWorldRotation(RotateTowards(Up(), d) * WorldRotation()); } void SetForward(const Vec4& d) { if (Length(d) > 1e-6f) SetWorldRotation(d.AsForward()); }     // see Transform4
    // Puts it below another object, or with nullptr at the top of the scene. keepPlace: it stays where it is in the world, with its rotation and size. Without, its
    // transform stays as it is and counts from the new parent, so that it jumps there: with transform.position = {} it is exactly at the parent. False if it cannot be.
    bool SetParent(GameObject* newParent, bool keepPlace = true);
    void Move(const Vec4& by) { SetWorldPosition(WorldPosition() + by); }
    void Rotate(int plane, float degrees) { transform.rotation = Orthonormalize(transform.rotation * RotatePlane(plane, degrees * kDeg)); }       // around itself, in one of its own planes: XY, XW, ...
    bool IsActiveInHierarchy() const; FORMERLY("IsActiveInHierarchy") bool ActiveInHierarchy() const { return IsActiveInHierarchy(); }
    bool IsDescendantOf(const GameObject* o) const;

    template <class T> T* Get() const {
        for (auto& c : components) if (!c->removed) if (auto* t = dynamic_cast<T*>(c.get())) return t;
        return nullptr;
    }
    template <class T> T* Add() {
        auto c = std::make_unique<T>(); T* r = c.get(); r->owner = this;
        components.push_back(std::move(c));
        return r;
    }
    Component* Add(const std::string& type);
    void Remove(Component& c);                 // one of this object's; it stops at once and is gone at the end of the frame
};

struct Environment {
    Vec4 skyTop{ 0.16f, 0.30f, 0.62f, 1 }, skyHorizon{ 0.74f, 0.80f, 0.90f, 1 }, ground{ 0.28f, 0.27f, 0.30f, 1 };
    float ambient = 0.55f, fogDensity = 0.006f;
    Vec4 gravity{ 0, -9.81f, 0, 0 };
    bool passthrough = false;                  // in VR: the cameras' view of the real room in place of the sky
    bool limitW = false; float lowestW = -2, highestW = 2;      // players and other bodies stay between them
    float KeepW(float w) const { return limitW ? std::clamp(w, std::min(lowestW, highestW), std::max(lowestW, highestW)) : w; }
    void Reflect(Visitor& v);
};

// The interface of a game while it runs, see UI.h. Lengths are in units of which a screen is 1080 high.
struct UIState { float width = 1920, pixels = 1080, x = 0, y = 0; bool open = false, keys = false; uint64_t over = 0, held = 0, focus = 0; float wait = 0;      // open: there is something to click. x, y: the pointer. keys: it is used without one
    uint64_t board = 0, worldOver = 0, worldHeld = 0; float boardX = 0, boardY = 0; bool ray = false; int hand = 1; Vec4 rayFrom, rayTo; };     // the same for a canvas in the scene, and the line from a controller to what it points at

class Scene {
public:
    Scene() = default;
    std::string name = "Untitled";
    Environment env;
    std::vector<std::unique_ptr<GameObject>> roots;

    // Runtime state, valid while playing.
    float time = 0;
    bool paused = false; float speed = 1;      // set by scripts: the game stands still, or runs slower or faster (0 to 10). A game with others ignores both; loading a scene resets them
    bool IsStopped() const; FORMERLY("IsStopped") bool Stopped() const { return IsStopped(); } float Scaled(float dt) const;    // what these two make of the time of a frame
    float clock = 0;                           // like time, but goes on while the game is paused, always at the same speed
    int score = 0;                             // kept when switching scenes
    std::map<std::string, float> globals;      // free-form values for scripts, also kept when switching scenes
    std::shared_ptr<ScriptRuntime> scripts;    // Lua state, created by the first script that starts
    bool hold = false;                         // physics waits during this frame, for example until the real room is known
    struct Impact { float speed = 0; Vec4 point, direction; } impact;      // during OnCollision: how fast the two came together, where, and which way the other one was going
    std::string nextScene;                     // see LoadScene
    UIState ui; bool IsPlaying() const { return gameInput && !ui.open; }      // IsPlaying: the player walks and acts, no menu is open
    FORMERLY("IsPlaying") bool Playing() const { return IsPlaying(); }
    bool gameInput = false;                    // true when the game view has the mouse and keyboard
    std::shared_ptr<InputTracker> inputs;      // which actions are going on
    std::vector<std::string> hud;              // text lines, rebuilt by components every frame
    struct GizmoLine { Vec4 from, to, color; float left; }; std::vector<GizmoLine> gizmos;       // see Gizmos.h. left: seconds, 0 for one frame
    struct Label { Vec4 at; std::string text; Vec4 color; }; std::vector<Label> labels;     // text at a place in the scene, rebuilt every frame too
    std::shared_ptr<class NetSession> net;     // the game with other machines, if any; kept when switching scenes
    std::string file;                          // the name that LoadScene knows this scene by, set by whoever loads it
    int loads = 0;                             // how many times Load ran
    std::vector<std::vector<uint64_t>> lanes;  // for the editor: objects that share one bar on the W ruler. Kept with the scene
    const std::vector<uint64_t>* LaneOf(uint64_t id) const; void MergeLanes(const std::vector<uint64_t>& ids); void SplitLane(uint64_t id); void LeaveLane(uint64_t id);      // MergeLanes: lanes that one of them is in join as a whole
    bool begun = false;                        // the first Update has come, so the player is there
    bool awake = false;                        // the first Awake has run. From then on copies that SpawnPrefab makes wake up at once
    void Wake(GameObject& o);                  // Awake and OnEnable of a new object and everything below it, if the scene runs
    void SwitchOff();                          // OnDisable of what was switched off or destroyed
    void End();                                // OnDisable of everything, before the scene is left
    std::function<void(Scene&)> arrived;       // called once, when the player is there and before anything starts
    bool tellEmpty = false; std::set<std::string> toldEmpty;       // the editor: say which references of components that start are not set, each only once
    // Events and timers for C++. Lua scripts share the events: event("name"):fire(...) there reaches On("name", ...) here, and the other way round.
    // They end by themselves together with the component they belong to.
    using Listener = std::function<void(const Json& /*arguments, a list*/)>;
    void On(const std::string& event, Component* who, Listener call);                       // like event("name") in Lua
    void On(const GameObject& o, const std::string& event, Component* who, Listener call);  // like object:event("name")
    void Hear(const std::string& key, Component* who, Listener call);                      // any key of CallListeners; see Net::On
    void Fire(const std::string& event, const Json& arguments = Json::MakeArray());
    void Fire(const GameObject& o, const std::string& event, const Json& arguments = Json::MakeArray());
    void After(float seconds, Component* who, std::function<void()> call);
    int CallListeners(const std::string& key, const Json& arguments); bool HasListeners(const std::string& key) const;      // the C++ ones only; key: "scene/<event>" or "<id>/<event>"
    bool FromFile(uint64_t id) const { return id < firstMade; }      // or made later

    GameObject* Create(const std::string& name, GameObject* parent = nullptr);
    GameObject* Find(uint64_t id) const;
    GameObject* Find(const std::string& name) const;
    std::vector<GameObject*> FindAll(const std::string& name) const;
    GameObject* FindWithTag(const std::string& tag) const; std::vector<GameObject*> FindAllWithTag(const std::string& tag) const;
    GameObject* FindWithComponent(const std::string& type) const; std::vector<GameObject*> FindAllWithComponent(const std::string& type) const;      // "Rigidbody"; an active object goes first in FindWithComponent. With the C++ type: FindWith<Rigidbody>()
    template <class T> std::vector<GameObject*> FindAllWith() const { std::vector<GameObject*> r; ForEach([&](GameObject& o) { if (!o.destroyed && o.Get<T>()) r.push_back(&o); }); return r; }
    template <class T> GameObject* FindWith() const { GameObject* off = nullptr; for (auto* o : FindAllWith<T>()) { if (o->IsActiveInHierarchy()) return o; if (!off) off = o; } return off; }
    GameObject* MainCamera() const;            // the object whose Camera shows the game: the one with the tag MainCamera, or without that the first one. Null if there is none
    static Scene* Current();                   // the scene that is being updated right now, or was last
    void MakeCurrent(); ~Scene();
    GameObject* FindNear(const GameObject& from, const std::string& name) const;       // the same, but starts below and beside `from`, so that copies of a group find their own parts
    void ForEach(const std::function<void(GameObject&)>& f) const;   // depth first, all objects
    GameObject* SpawnPrefab(const std::string& prefab, const Vec4& position);      // a file in assets/prefabs, without its ending; null if there is none
    GameObject* SpawnPrefab(const std::string& prefab, const Vec4& position, const Mat4& rotation);
    GameObject* SpawnPrefab(const GameObject& original, const Vec4& position);        // a copy of an object as it is now, with everything below it. It is on, also when the original is off
    GameObject* SpawnPrefab(const GameObject& original, const Vec4& position, const Mat4& rotation);
    // For a Ref<GameObject>, which may refer to an object or to a prefab. Null, with a warning, if it is empty.
    GameObject* SpawnPrefab(const GameObject* original, const Vec4& position); GameObject* SpawnPrefab(const GameObject* original, const Vec4& position, const Mat4& rotation);
    GameObject* SpawnFile(const std::string& prefab, const Vec4& position, const Mat4* rotation);
    GameObject* Original(const std::string& prefab) const;            // what references to a prefab lead to; null if there is no such prefab
    const std::string* IsOriginal(const GameObject& o) const;         // its name, if o belongs to one
    void Destroy(GameObject& o);
    void FlushDestroyed();
    bool SetParent(GameObject& o, GameObject* newParent, bool keepPlace = true);      // see GameObject::SetParent
    bool Reparent(GameObject& o, GameObject* newParent);              // keeps the world position and rotation

    // Switches to another scene, by file name without extension, once the current frame is finished.
    void LoadScene(const std::string& sceneName);
    void SwitchTo(const Json& j);              // loads j but keeps score and globals; called by the editor and the game
    struct AssetReferences References() const; // files that objects refer to

    void Update(float dt);                     // starts new components, then updates active ones

    Json Save() const;
    void Load(const Json& j);
    static Json SaveObject(const GameObject& o);
    GameObject* Instantiate(const Json& j, GameObject* parent = nullptr);  // assigns fresh ids
    // Several that belong together: references between them lead to the new ones. Those to other objects stay if `outside` says so, or without it.
    std::vector<GameObject*> Instantiate(const std::vector<std::pair<const Json*, GameObject*>>& all, const std::function<bool(uint64_t)>& outside = nullptr);
    void Clear();

private:
    uint64_t nextId = 1, firstMade = 1;
    mutable std::map<std::string, std::unique_ptr<Scene>> originals;       // prefabs that references lead to
    mutable std::unordered_map<uint64_t, GameObject*> index; mutable bool indexStale = true;   // for Find(id)
    std::unique_ptr<GameObject> ReadObject(const Json& j, bool keepIds);
    struct Native {      // what C++ components asked for
        struct Call { uint64_t object; Component* who; Listener call; }; struct Timer { uint64_t object; Component* who; float left; std::function<void()> call; };
        std::map<std::string, std::vector<Call>> events; std::vector<Timer> timers; int depth = 0;
    } native;
    bool Alive(uint64_t object, const Component* who) const; void RunTimers(float dt);
};

// A reference to a component of any object, or with Ref<GameObject> to an object. As a field, v.ComponentRef("Body", body) or v.ObjectRef("Door", door), it is chosen
// in the Inspector. Scripts set it like a pointer, body = other.Get<Rigidbody>(), and use it like one. It is null again once the thing is gone, so it never dangles.
template <class T> struct Ref : RefBase {
    Ref() = default; Ref(std::nullptr_t) {}
    Ref(T* t) { if (!t || !t->owner) return; To(*t->owner); seen = t; for (auto& c : t->owner->components) { if (c.get() == seen) break; if (!c->removed && dynamic_cast<T*>(c.get())) number++; } }
    T* Get() const {
        auto* o = Target(); int n = number; if (!o) return nullptr;
        for (auto& c : o->components) if (!c->removed) if (auto* t = dynamic_cast<T*>(c.get())) if (seen ? c.get() == seen : n-- == 0) { seen = c.get(); return t; }
        return nullptr;
    }
    operator T*() const { return Get(); }
    T* operator->() const { T* t = Get(); if (!t) throw std::runtime_error(std::string("a reference to ") + Type() + " is empty: none is chosen, or it is gone. Ask with if (...) first"); return t; }
    static const char* Type() { const char* n = typeid(T).name(); for (const char* c = n; *c; c++) if (*c == ' ' || *c == ':') n = c + 1; return n; }
    static Component* Find(const GameObject& o, int n) { for (auto& c : o.components) if (!c->removed) if (auto* t = dynamic_cast<T*>(c.get()); t && n-- == 0) return t; return nullptr; }
    static constexpr Finder kFind = &Ref::Find;
};
template <> struct Ref<GameObject> : RefBase {
    Ref() = default; Ref(std::nullptr_t) {} Ref(GameObject* o) { if (o) To(*o); } Ref(GameObject& o) { To(o); }
    GameObject* Get() const { return Target(); } operator GameObject*() const { return Target(); }
    GameObject* operator->() const { auto* o = Target(); if (!o) throw std::runtime_error("a reference to an object is empty: none is chosen, or it is gone. Ask with if (...) first"); return o; }
    static const char* Type() { return "GameObject"; }
    static constexpr Finder kFind = nullptr;
};
// References in saved objects: { "ref": "12", "number": 1 }, the id as text because numbers are compared with a tolerance.
namespace References {
uint64_t Id(const Json& ref);                  // 0 if it is none, or refers to nothing
void Each(Json& object, bool below, const std::function<void(Json& id)>& f);        // the ids of all references of its components; below: also of the objects below it
bool Any(const Json& object);                  // of it and what is below
}

struct AssetReferences { std::vector<std::string> scenes, scripts, materials, textures, shaders, meshes, animations, states, sounds, prefabs; };
AssetReferences ReferencesOf(const std::function<void(Visitor&)>& reflect);

// A single Reflect() description to and from JSON, for assets that are not part of a scene.
Json WriteFields(const std::function<void(Visitor&)>& reflect);
void ReadFields(const Json& j, const std::function<void(Visitor&)>& reflect);
bool ReadTextFile(const std::string& path, std::string& out);
bool WriteTextFile(const std::string& path, const std::string& text);   // UTF-8 paths
