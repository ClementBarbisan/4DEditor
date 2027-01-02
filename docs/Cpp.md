# C++ scripts

A C++ script is a component. It lives in `assets/scripts`, as a `.h` and a `.cpp` or in one `.cpp`, and a file can hold several. How to make one is in the [README](../README.md#scripts-in-c). All fields of the other components are in the [Reference](Reference.md).

- [The parts of a script](#the-parts-of-a-script)
- [Fields](#fields)
- [The object and its place](#the-object-and-its-place)
- [Other objects and components](#other-objects-and-components)
- [Input](#input)
- [Events, messages and timers](#events-messages-and-timers)
- [Physics](#physics)
- [Interface, sounds and scenes](#interface-sounds-and-scenes)
- [Pausing, saving and quitting](#pausing-saving-and-quitting)
- [Multiplayer](#multiplayer)
- [VR](#vr)
- [Visual Studio](#visual-studio)
- [Finished games](#finished-games)
- [Good to know](#good-to-know)

## The parts of a script

```cpp
#include "4DSpace.h"

struct Coin : Behaviour {
    float speed = 90; int worth = 1;

    void Reflect(Visitor& v) override {                     // the fields in the Inspector
        v.Float("Speed", speed);
        v.Int("Worth", worth);
    }
    void Start(Scene& scene) override {}                    // once, at the beginning
    void Update(Scene& scene, float dt) override {          // every frame
        Rotate(XW, speed * dt);
    }
    void OnCollision(Scene& scene, GameObject& other) override {        // needs a Collider
        scene.score += worth;
        scene.Destroy(*owner);
    }
};
SCRIPT(Coin)
```

`SCRIPT(Coin)` makes it a component with that name. `owner` is the object it is on. Every component has it, and so has a transform: `collider->owner`, `hit.object->transform.owner`.

### When each part runs

| Function | When |
|---|---|
| `Awake(Scene&)` | Once, as soon as the object is there and active, even if the script itself is switched off. Every `Awake` of a scene runs before the first `OnEnable` and `Start` |
| `OnEnable(Scene&)` | Each time it begins to run: after `Awake`, and when the script or its object was switched on again |
| `Start(Scene&)` | Once, before its first `Update` |
| `Update(Scene&, float dt)` | Every frame |
| `OnDisable(Scene&)` | Each time it stops: switched off, removed or destroyed, or the scene ends or changes |

Find and prepare your own things in `Awake`, and use those of other scripts in `Start`: by then all of them are ready.

`scene.SpawnPrefab` runs `Awake` and `OnEnable` of the copy before it returns. `Start` follows in the next frame, so it sees the values that you set right after spawning. An object that other players share gets its number only after `Awake`, so use `Net` from `Start` on.

Switching on and off is noticed once per frame: `OnDisable` runs at the end of the frame, `OnEnable` at the beginning of the next one. Switching off and on again within one frame calls neither. `OnDisable` does not run when the window of a built game is closed.

```cpp
#include "4DSpace.h"

struct Lantern : Behaviour {
    Light* lamp = nullptr;

    void Awake(Scene& scene) override { lamp = Get<Light>(); }
    void OnEnable(Scene& scene) override { if (lamp) lamp->enabled = true; }
    void OnDisable(Scene& scene) override { if (lamp) lamp->enabled = false; }
};
SCRIPT(Lantern)
```

**Which script goes first:** open **Window > Script Order**, press **Add Script**, type a part of its name, and give it a number. Lower numbers go first, and everything that is not listed has 0. So -10 runs before all others, and 10 after them. It counts for all functions of the table, in C++ and Lua together, and is kept in `assets/order.json`. With equal numbers the order of the Hierarchy decides, then that of the Inspector.

## Fields

Everything in `Reflect` appears in the Inspector, is saved with the scene and can be undone. Other variables are for the running game only.

| Code | Field |
|---|---|
| `v.Float("Speed", f, 0.1f, 0, 10)` | A number. The last three are optional: how fast dragging changes it, and its limits |
| `v.Int("Count", i, 0, 10)` | A whole number, with limits if you like |
| `v.Bool("Locked", b)` | A box to tick |
| `v.Text("Title", s)` | Text, a `std::string` |
| `v.Vector("Target", p)` | Four numbers, a `Vec4` |
| `v.Color("Color", c)` | A color, a `Vec4` |
| `v.Enum("Mode", i, names, 3)` | A choice; `names` is an array of texts, `i` an `int` |
| `v.PrefabRef("Bullet", p)` | A prefab, a `Prefab`: drag one onto the field. Then `p.Spawn(scene, place)`, or `p.Spawn(scene, place, rotation)` |
| `v.ComponentRef("Body", r)` | A component of any object, a `Ref<Rigidbody>`: drag the object or a prefab onto the field, or choose it. See [References](#references) |
| `v.ObjectRef("Door", r)` | An object or a prefab, a `Ref<GameObject>` |
| `v.TextureRef("Image", s)` | An image. Also `SceneRef`, `SoundRef`, `MaterialRef`, `MeshRef` and `ScriptRef` |

When a field gets another name, the values that scenes have under the old one are lost.

Write a comment next to a variable, and the Inspector shows it when the mouse rests on the name of the field:

    float speed = 90;            // degrees per second

    // How often it can jump before it has to land.
    int jumps = 2;

It can stand behind the variable, on the lines right above it, or behind its line in `Reflect`. Saving the file is enough; nothing has to be compiled.

### References

`Ref<Type>` refers to a component of any object, also to one of your own scripts. `Ref<GameObject>` refers to an object. You choose it in the Inspector, and the script uses it like a pointer:

```cpp
#include "4DSpace.h"

struct Opener : Behaviour {
    Ref<GameObject> door;
    Ref<Collider> barrier;
    Ref<Light> lamp;
    void Reflect(Visitor& v) override {
        v.ObjectRef("Door", door);
        v.ComponentRef("Barrier", barrier);
        v.ComponentRef("Lamp", lamp);
    }
    void OnCollision(Scene&, GameObject& other) override {
        if (barrier) barrier->enabled = false;
        if (door) door->Move({ 0, 3, 0, 0 });
        if (!lamp) lamp = other.Get<Light>();             // set by the script
        if (lamp) lamp->intensity = 5;
    }
};
SCRIPT(Opener)
```

- **Is something missing?** When a scene plays in the editor, the Console names each reference that is still not set after `Start`, such as `Opener on 'Lever': Door is not set`. Each is told once, and it is only a warning.
- **Setting it in a script** works as with a pointer: `barrier = owner->Get<Collider>()`, `barrier = nullptr`. A script can also set the reference of another one: `hit.object->Get<Opener>()->lamp = light`.
- **Ask with `if (barrier)`** before you use it. It is empty when nothing is chosen, and again once the object or the component is gone. Using an empty one stops the script with a message.
- **Names do not matter.** The object can get another name, and several can have the same one.
- **Copies and prefabs:** a reference to something inside the copied group or prefab leads to the same part of the copy. A prefab cannot refer to objects of a scene, so such a reference only stays on the copy where you chose it.
- **Prefabs:** you can also drag a prefab from the Project panel onto the field. The reference then leads to the original. It is not in the scene and nothing runs on it, but you can read it, and `scene.SpawnPrefab(door, position)` makes copies, as it does of an object. For a `Ref<Rigidbody>` and the like the topmost object of the prefab needs that component; copy it with `scene.SpawnPrefab(*body->owner, position)`.
- `barrier.Get()` is the pointer itself: `if (auto* c = barrier.Get())`.
- For a script of your own, such as `Ref<Player>`, write `struct Player;` in the header and `#include "Player.h"` in the .cpp file.

In Lua, `object:get("Opener", "Lamp")` gives the object that has the component, the name of a prefab, or nil, and `object:set("Opener", "Lamp", other)` sets it.

## The object and its place

| Code | What it does |
|---|---|
| `WorldPosition()`, `SetWorldPosition(p)`, `Move(by)` | Its place in the scene |
| `WorldRotation()`, `SetWorldRotation(r)` | How it is turned in the scene |
| `WorldScale()`, `SetWorldScale(s)` | Its size in the scene |
| `Rotate(XW, degrees)` | Turns it in one of the planes `XY`, `XZ`, `YZ`, `XW`, `YW` and `ZW` |
| `Right()`, `Up()`, `Forward()`, `Ana()` | Where its own axes point in the scene |
| `SetUp(direction)`, `SetForward(direction)` | Turns it so that its top, or its front, points that way in the scene: `SetForward(target - WorldPosition())`. `SetForward` keeps it upright |
| `owner->transform` | `position`, `rotation` and `scale`, and `Right()`, `Up()`, `Forward()`, `Ana()`, `SetUp()` and `SetForward()`, all relative to the object above it. On a child these do not change when its parent moves |
| `owner->name`, `owner->tag`, `owner->active`, `owner->parent`, `owner->children` | The rest of it |

All of these work the same on any other object: `other->WorldPosition()`, `other->Forward()`, `other->Rotate(XW, 90)`.

`Vec4` has `x`, `y`, `z` and `w`, `+ - *`, and `Length(v)`, `Normalize(v)` and `Dot(a, b)`. `v.AsUp()` is the rotation of something whose top points along `v`, and `v.AsForward()` the same for its front. That is what `SpawnPrefab` takes as its third value, for example for sparks that fly away from a wall: `scene.SpawnPrefab("Sparks", hit.point, hit.normal.AsUp())`. `RotateTowards(a, b)` turns any direction onto another.

### How things are named

- **World...** is the place in the scene, `transform` the one relative to the parent.
- Questions with yes or no start with **Is** or **Has**: `scene.IsPlaying()`, `animator->IsPlaying("Walk")`, `navigator->IsGoing()`, `object->HasTag("Enemy")`.
- Angles are in degrees. Only `Rigidbody::angular` and `RotatePlane` take radians, as formulas need them; `body->Spin()` and `body->SetSpin(angles)` are the same in degrees.

Lua has the same things with small letters:

| C++ | Lua |
|---|---|
| `WorldPosition()`, `transform.position` | `object.position`, `object.local_position` |
| `WorldRotation()`, `transform.rotation` | `object.rotation`, `object.local_rotation` |
| `transform.scale` | `object.scale` |
| `Right()`, `Up()`, `Forward()`, `Ana()` | `object.right`, `object.up`, `object.forward`, `object.ana` |
| `transform.Forward()` and the others | `object.local_forward` and the others |
| `SetUp(v)`, `SetForward(v)` | `object.up = v`, `object.forward = v` |
| `v.AsUp()`, `v.AsForward()` | `v:as_up()`, `v:as_forward()` |
| `body->velocity`, `body->Push(v)`, `body->Spin()` | `object.velocity`, `object:push(v)`, `object.spin` |
| `scene.Find`, `FindAll`, `FindWithTag`, `FindAllWithTag` | `scene.find`, `find_all`, `find_with_tag`, `find_all_with_tag` |
| `scene.FindWith<Rigidbody>()`, `FindAllWith<Rigidbody>()` | `scene.find_with_component("Rigidbody")`, `find_all_with_component` |
| `mainCamera` | `main_camera` |
| `Awake`, `OnEnable`, `OnDisable`, `Start`, `Update` | `awake`, `on_enable`, `on_disable`, `start`, `update` |
| `OnCollision`, `OnCollisionEnd` | `on_collision`, `on_collision_end` |
| `EndlessSpace::Of(s)` with `size`, `viewDistance`; null without one | the component `EndlessSpace` of its object |
| `OnTrigger`, `OnTriggerEnd` | `on_trigger`, `on_trigger_end` |

Some names were different before. They still work, and the compiler says what they are called now: `Position()` and `SetPosition` (`WorldPosition()`, `SetWorldPosition`), `Playing()`, `Stopped()`, `Going()`, `Finished()`, `Quitting()`, `Fullscreen()`, `VR::Active()` and `ActiveInHierarchy()` (all with `Is` in front), `OnCollisionExit` (`OnCollisionEnd`), `ReleaseFromBone` (`DetachFromBone`).

### Tags and the main camera

Every object can have a tag, chosen at the top of the Inspector. `scene.FindWithTag("Player")` gives one object, `scene.FindAllWithTag("Enemy")` all of them. Case does not matter.

`mainCamera` is the object whose Camera shows the game, in every script and function without looking for it. That is the one with the tag `MainCamera`, or without that the first active Camera.

```cpp
#include "4DSpace.h"

struct Radar : Behaviour {
    void Update(Scene& scene, float dt) override {
        if (!mainCamera) return;                                            // the scene has no active Camera
        for (GameObject* enemy : scene.FindAllWithTag("Enemy"))
            if (Dot(Normalize(enemy->WorldPosition() - mainCamera->WorldPosition()), mainCamera->Forward()) > 0.98f) scene.hud.push_back("Aiming at " + enemy->name);
    }
    void OnCollision(Scene& scene, GameObject& other) override {
        if (other.HasTag("Enemy")) scene.Destroy(other);
    }
};
SCRIPT(Radar)
```

## Other objects and components

```cpp
#include "4DSpace.h"

struct Turret : Behaviour {
    void Start(Scene& scene) override {
        if (auto* light = Get<Light>()) light->intensity = 5;               // on this object; null if there is none
        GameObject* ball = scene.Create("Ball");                            // a new object
        ball->transform.position = WorldPosition() + Up() * 2;
        ball->Add<MeshRenderer>()->mesh = "Hypersphere";
        ball->Add<Collider>()->shape = Collider::Hypersphere;
        ball->Add<Rigidbody>()->startVelocity = Forward() * 8;
        ball_ = ball->id;
    }
    void Update(Scene& scene, float dt) override {
        GameObject* ball = scene.Find(ball_);                               // null when it no longer exists
        if (ball && Length(ball->WorldPosition() - WorldPosition()) > 50) scene.Destroy(*ball);
        if (GameObject* player = scene.Find("Player")) scene.hud.push_back("Player at " + std::to_string(player->WorldPosition().w));
    }
    uint64_t ball_ = 0;
};
SCRIPT(Turret)
```

`object->Remove(*light)` takes a component away at the end of the frame. `object->SetParent(&other)` puts an object below another one, and it stays where it is in the world, with its size. With `object->SetParent(&other, false)` its `transform` stays the same and counts from the new parent, so that it jumps there. `object->SetParent(nullptr)` takes it out again. What is held like that, such as a weapon, should have a kinematic Rigidbody or none, or physics moves it away. An object can have several components of a kind: go through `object->components`.

Keep the `id` of an object from one frame to the next, not a pointer: objects can disappear. A field of the type `Prefab` refers to a prefab: you choose it in the Inspector, and it follows when the prefab is renamed in the Project panel. `bullet.Spawn(scene, place)` makes a copy, `if (bullet)` tells whether one is chosen, and `Spawn` gives null if none is. `scene.SpawnPrefab("Enemy", place)` does the same with a name. Instead of the name you can give an object, `scene.SpawnPrefab(*object, place)`: then the copy is like that object is now. A rotation can follow as the third value, such as `owner->WorldRotation()`.

```cpp
#include "4DSpace.h"

struct Shooter : Behaviour {
    Prefab bullet;                                                          // chosen in the Inspector
    float speed = 20;
    void Reflect(Visitor& v) override { v.PrefabRef("Bullet", bullet); v.Float("Speed", speed); }
    void Update(Scene& scene, float dt) override {
        if (!scene.IsPlaying() || !Actions::Pressed("Throw")) return;
        if (!mainCamera) return; const Vec4 aim = mainCamera->Forward();
        GameObject* shot = bullet.Spawn(scene, WorldPosition() + aim * 1.5f, mainCamera->WorldRotation());
        if (shot) if (auto* body = shot->Get<Rigidbody>()) body->velocity = aim * speed;
    }
};
SCRIPT(Shooter)
```

### Another script

A script gets to know another one with `#include "Health.h"`, and then finds it like any other component. This is `Health.cpp`:

```cpp
#include "4DSpace.h"

struct Health : Behaviour {
    int health = 100;
    void Reflect(Visitor& v) override { v.Int("Health", health); }
    void Hurt(Scene& scene, int by) { health -= by; if (health <= 0) scene.Destroy(*owner); }
};
SCRIPT(Health)
```

And this `Trap.cpp`, which uses it:

```cpp
#include "4DSpace.h"
#include "Health.h"

struct Trap : Behaviour {
    int damage = 10;
    void Reflect(Visitor& v) override { v.Int("Damage", damage); }
    void OnCollision(Scene& scene, GameObject& other) override {
        if (auto* it = other.Get<Health>()) it->Hurt(scene, damage);       // only what has a Health
    }
};
SCRIPT(Trap)
```

New scripts have a `.h` with the `struct` and a `.cpp` with the functions and `SCRIPT`. A short one can be a single `.cpp`, like all examples here; the editor then provides its `.h` for the others.

- Write `OnTrigger` for what should happen only when something goes into a trigger. Always add `override`: the compiler then tells you when a name is wrong.
- `OnCollision` needs a Collider on both objects and a Rigidbody on at least one. `other` is the object with the Collider: `Get` does not look at its children or its parent.
- In a single `.cpp` that others include, functions outside of the `struct` have to be `static` or `inline`.
- If two scripts need each other, both need a `.h` of their own, and each `.cpp` includes both. An [event or a message](#events-messages-and-timers) needs no include at all.
- `class Health : public Behaviour { public: ... };` works as well. In a `struct` everything is public by itself, so others can use `it->health` without more words.

## Input

Use the actions of Window > Input, so that players can change the keys and gamepads work:

```cpp
#include "4DSpace.h"

struct Hop : Behaviour {
    void Update(Scene& scene, float dt) override {
        if (!scene.IsPlaying()) return;                                       // a menu is open, or the game does not have the keys
        if (Actions::Pressed("Jump")) Move(Vec4(0, 1, 0, 0));
        if (Input::Down(Key::R)) Rotate(ZW, 90 * dt);
    }
};
SCRIPT(Hop)
```

`Actions::Value("Move Forward").held` is -1 to 1. `Actions::Hint("Jump")` is the name of the key or button, for texts.

`OnInput` hears about all actions as they start, go on and end, whatever device they come from:

```cpp
#include "4DSpace.h"

struct Charge : Behaviour {
    void OnInput(Scene& scene, const InputEvent& e) override {
        if (e.action != "Throw") return;
        if (e.phase == InputEvent::Start) LOG_INFO("Charging with %s", e.device.c_str());                 // keyboard, mouse, gamepad or vr
        if (e.phase == InputEvent::Progress) owner->transform.scale = Vec4(1, 1, 1, 1) * (1 + e.time);
        if (e.phase == InputEvent::Complete) LOG_INFO("Held for the Hold time of Window > Input");
        if (e.phase == InputEvent::Cancel) owner->transform.scale = Vec4(1, 1, 1, 1);
    }
};
SCRIPT(Charge)
```

## Events, messages and timers

C++ and Lua scripts use the same events, so they can be mixed.

```cpp
#include "4DSpace.h"

struct Alarm : Behaviour {
    void Start(Scene& scene) override {
        scene.On("door_opened", this, [this, &scene](const Json& a) {       // event("door_opened"):fire(3, "east") in Lua
            LOG_INFO("Door %.0f, %s", NumberAt(a, 0), TextAt(a, 1).c_str());
            scene.Fire("alarm", Arguments(WorldPosition(), 5));                  // event("alarm"):connect(function(place, n) ... end)
        });
        scene.After(2, this, [this] { Move(Up()); });                       // once, in two seconds
    }
    void OnMessage(Scene& scene, const std::string& name, const Json& a) override {     // object:send("silence", 1) in Lua, and on_click of a button
        if (name == "silence") enabled = false;
    }
};
SCRIPT(Alarm)
```

`this` makes sure that nothing is called after the component is gone. Arguments are read with `NumberAt`, `BoolAt`, `TextAt`, `VectorAt` and `ObjectAt(scene, a, i)`. `Scripts::Send(scene, object, "name", Arguments(1))` calls a function of the scripts on an object. `scene.On(object, ...)` and `scene.Fire(object, ...)` are for the events of one object.

`scene.globals["lives"]` is `game.lives` in Lua.

## Physics

```cpp
#include "4DSpace.h"

struct Pusher : Behaviour {
    void Update(Scene& scene, float dt) override {
        RayHit hit;
        if (Raycast(scene, WorldPosition(), Forward(), 10, hit, 0, { { owner } }) && hit.object)        // not itself
            if (auto* body = hit.object->Get<Rigidbody>()) body->velocity += Forward() * dt;
    }
};
SCRIPT(Pusher)
```

| Code | What it does |
|---|---|
| `Raycast(scene, from, direction, distance, hit)` | The first thing on a line. A `radius` after `hit` sweeps a ball |
| `RaycastAll(scene, from, direction, distance)` | Everything on it, nearest first |
| `OverlapSphere(scene, center, radius)`, `OverlapBox(scene, center, size, rotation)` | The objects in a ball or box |
| `Touching(scene, *owner)`, `AreTouching(scene, a, b)` | What touches a collider right now |
| `body->velocity`, `body->Push(impulse)`, `body->SetSpin(degrees)` | Moves a Rigidbody. `velocity` is relative to the scene; a value set before the first frame counts, too |
| `collider->enabled = false` | It touches nothing any more, and rays go through. A Rigidbody goes on falling, through the floor as well: `body->kinematic = true` holds it where it is |
| `void OnCollision(Scene&, GameObject&)`, `void OnCollisionEnd(Scene&, GameObject&)` | A touch begins, or ends. One of the two needs a Rigidbody |
| `void OnTrigger(Scene&, GameObject&)`, `void OnTriggerEnd(Scene&, GameObject&)` | The same when one of the two Colliders is a trigger. Without them, `OnCollision` and `OnCollisionEnd` are called for triggers as well |

All of the questions take a `QueryFilter` at the end, see below.

### Seeing a ray

```cpp
#include "4DSpace.h"

struct Crosshair : Behaviour {
    void Update(Scene& scene, float dt) override {
        if (!mainCamera) return;
        RayHit hit; QueryFilter filter; filter.ignore = { owner };
        if (Gizmos::Raycast(scene, mainCamera->WorldPosition(), mainCamera->Forward(), 200, hit, 0, filter, 2) && hit.object)
            LOG_INFO("%s", hit.object->name.c_str());
    }
};
SCRIPT(Crosshair)
```

`Gizmos::Raycast` asks the same as `Raycast` and shows the ray in the editor, here for 2 seconds: green up to what was hit, with a cross and an arrow for the direction of the surface, or red if nothing was. Without the seconds it is there for one frame, which is right for a ray that is asked in every `Update`.

| Code | What it shows |
|---|---|
| `Gizmos::Line(scene, from, to, color, seconds)` | A line. The color is a `Vec4`, yellow if left out |
| `Gizmos::Ray(scene, from, direction, color, seconds)` | An arrow, as long as the direction |
| `Gizmos::Point(scene, place, color, seconds)` | A small cross |
| `Gizmos::Sphere(scene, center, radius, color, seconds)` | The outline of a ball |
| `Gizmos::Clear(scene)` | Nothing any more |

They are drawn over everything in the Scene and Game views, and **Gizmos** above the Scene view hides them. What is not in the visible slice along W is faint. A ray from the camera is only a dot in the Game view, since you look along it: give it some seconds and move, or look at it in the Scene view. Finished games show none of them.

### Finding a way, layers and joints

```cpp
#include "4DSpace.h"

struct Guard : Behaviour {
    void Start(Scene& scene) override {
        owner->Get<Collider>()->layer = "Enemy"; owner->Get<Collider>()->passes = "Enemy";     // they walk through each other
        if (auto* navigator = Get<Navigator>()) if (auto* player = scene.Find("Player")) navigator->GoTo(*player);
    }
    void OnMessage(Scene& scene, const std::string& name, const Json&) override {
        if (name == "on_arrive") LOG_INFO("Got you");
        if (name == "on_no_path") LOG_INFO("There is no way");
    }
    void Update(Scene& scene, float dt) override {
        QueryFilter walls; walls.ignore = { owner }; walls.notLayers = "Enemy"; RayHit hit;
        if (Raycast(scene, WorldPosition(), Forward(), 2, hit, 0, walls)) LOG_INFO("%s is ahead", hit.object->name.c_str());
        Path way = FindPath(scene, WorldPosition(), Vec4(0, 1, 0, 5));          // takes up to a few milliseconds, or much longer when there is no way: not in every frame
        if (way.complete && way.points.size() > 2) LOG_INFO("The first corner is at W %.1f", way.points[1].w);
        enabled = false;
    }
};
SCRIPT(Guard)
```

`owner->Add<Joint>()` ties the object to the one named in `to`; `kind`, `anchor`, `plane`, `motorSpeed` and the others are the fields of the Inspector. `joint->at` tells how far it has turned or moved, `joint->force` how strongly it is pulled. When it breaks, `OnMessage` gets `on_joint_break`.

`Get<Collider>()->layer` is the layer shown in the Inspector. The table of Window > Collision Layers is `Layers::Collide(a, b)` and, until the game ends, `Layers::Set(a, b, false)`.

### Things that break

An object with a Destructible and baked pieces breaks by a hard hit, or when you say so. While `OnCollision` runs, `scene.impact` tells how fast the two came together, where, and which way the other one was going.

```cpp
#include "4DSpace.h"

struct Explosive : Behaviour {
    void OnCollision(Scene& scene, GameObject& other) override {
        if (scene.impact.speed < 8) return;
        for (GameObject* near : OverlapSphere(scene, scene.impact.point, 3))
            if (auto* d = near->Get<Destructible>()) d->Damage(scene, 60, scene.impact.point);
    }
};
SCRIPT(Explosive)
```

`Break(scene)` breaks it at once, `Break(scene, place, force)` from a place. `scene.On(*object, "break", this, ...)` hears about it.

### Holes

A Carvable lets holes be knocked into the model itself, where it is hit, with nothing baked before. Fast bodies do that on their own. A shot tells where it goes:

```cpp
#include "4DSpace.h"

struct HoleGun : Behaviour {
    void OnInput(Scene& scene, const InputEvent& e) override {
        if (e.action != "Shoot" || e.phase != InputEvent::Start) return;
        RayHit hit; const Vec4 from = owner->WorldPosition(), way = owner->WorldRotation().Col(2);
        if (Raycast(scene, from, way, 100, hit))
            if (auto* wall = hit.object->Get<Carvable>()) wall->Carve(scene, hit.point, way, 1.5f);
    }
};
SCRIPT(HoleGun)
```

The last number is how wide the hole is; without it the component decides. Without a direction the hole is made around the place. It appears a few frames later, because it is cut beside the game. `scene.On(*object, "carve", this, ...)` hears about it, and `"collapse"` about parts that fall because too little holds them any more at any W (`needs`). `depthW` is how far a hole goes along W; 0 is right through. `falls = false` keeps them in the air.

### Animation states

```cpp
#include "4DSpace.h"

struct Fighter : Behaviour {
    void Update(Scene& scene, float dt) override {
        auto* animator = Get<Animator>(); std::string error; if (!animator || animator->states.empty()) return;
        if (Input::Pressed(Key::F) && !animator->SetValue("Hit", 1, error)) LOG_WARN("%s", error.c_str());       // 1 also sets off a trigger
        if (animator->State() == "Fall" && animator->Value("Climb") < -20) animator->Enter("Panic", 0.2f, error);
    }
    void OnMessage(Scene& scene, const std::string& name, const Json& arguments) override {
        if (name == "on_state") LOG_INFO("Now %s, before %s", arguments.arr[0].str.c_str(), arguments.arr[1].str.c_str());
    }
};
SCRIPT(Fighter)
```

## Interface, sounds and scenes

| Code | What it does |
|---|---|
| `scene.hud.push_back("text")` | A line of text for this frame |
| `object->Get<UIText>()->text = "Hello"` | Changes a part of the [interface](../README.md#menus-and-other-interface) |
| `Get<AudioSource>()->Play(scene)` | Plays the sound of an AudioSource |
| `Audio::Play(Sounds::Find("Bell"), SoundParams(), &scene)` | Plays any sound of the project once. With `spatial = true` and a `position` in the `SoundParams` it comes from there |
| `Audio::SetGroupVolume(MusicSounds, 0.5f)` | The volume of one group: `EffectSounds`, `MusicSounds`, `VoiceSounds` or `InterfaceSounds`. A sound belongs to the `group` in its `SoundParams`, and `walls` there says how much of it walls keep back |
| `scene.LoadScene("Level 2")` | Goes to another scene |
| `LOG_INFO("%d", n)`, `LOG_WARN(...)`, `LOG_ERROR(...)` | Writes to the Console |
| `scene.labels.push_back({ place, "text", Vec4(1, 1, 1, 1) })` | Text at a place in the scene, for this frame |
| `scene.env.gravity`, `scene.env.fogDensity`, ... | The settings of the scene |
| `if (auto* m = Materials::Change("Lava")) m->emission = 5;` | Changes a material for all objects that use it, until the game ends |
| `Get<Animator>()->Seek("Open", 1.5f)` | Jumps to a moment of an animation; `At` tells where it is |
| `AttachToBone(scene, *owner, figure, bone, true)`, `DetachFromBone(scene, *owner)` | Moves with a bone of a model, and lets go |
| `Get<Rigidbody>()->angular` | How fast it turns, in radians per second for each plane |

A button, slider or switch tells the scripts on its object with `OnMessage`: `on_click`, or `on_change` with the new value. Its **Event** reaches everyone who listens with `scene.On`. The same is true for interface on a **UICanvas**, which floats in the scene. The player points at it with the middle of the screen, so a click there should not fire the weapon as well:

```cpp
#include "4DSpace.h"

struct Terminal : Behaviour {
    void OnMessage(Scene& scene, const std::string& name, const Json& a) override {
        if (name == "on_click") UI::SetValue(scene, "doors", UI::Value(scene, "doors") + 1);      // shown by a text with {doors}
        if (name == "on_change") LOG_INFO("The slider is at %.2f", NumberAt(a, 0));
    }
    void Update(Scene& scene, float dt) override {
        if (scene.IsPlaying() && Input::Pressed(Key::MouseLeft) && !UI::IsPointing(scene)) LOG_INFO("Bang");
    }
};
SCRIPT(Terminal)
```

## Pausing, saving and quitting

```cpp
#include "4DSpace.h"

struct PauseMenu : Behaviour {
    void Update(Scene& scene, float dt) override {                          // goes on while the game is paused, with dt 0
        if (Input::Pressed(Key::Tab)) scene.paused = !scene.paused;
        scene.speed = Input::Down(Key::B) ? 0.3f : 1;                       // slow motion
    }
    void OnMessage(Scene& scene, const std::string& name, const Json& a) override {
        std::string error; Json saved = Json::MakeObject();
        if (name == "save") {
            saved.Set("score", scene.score); saved.Set("place", ToValue(WorldPosition()));       // saves.read("Slot 1").place is a vec4 in Lua
            if (!Saves::Write("Slot 1", saved, error)) LOG_ERROR("%s", error.c_str());
        }
        if (name == "load" && Saves::Read("Slot 1", saved, error)) {
            if (auto* score = saved.Find("score")) scene.score = (int)score->FloatOr(0);
            if (auto* place = saved.Find("place")) SetWorldPosition(ToVector(*place));
        }
        if (name == "quit") App::Quit();
    }
};
SCRIPT(PauseMenu)
```

Results for people to read go into text files: `const std::string file = Results::New("Scores.csv"); Results::Add(file, "Ana,12", error);`. See [Saving results](../README.md#saving-results).

`App::SetFullscreen(true)` and `App::SetWindow(1280, 720)` change the window of a finished game. While the game is paused, only scripts and the interface are updated. `scene.clock` counts the seconds without regard to pauses. A script that should wait too returns false: `bool RunsPaused() const override { return false; }`.

The headers of the engine list everything else. In Visual Studio, F12 on a name leads there.

## Multiplayer

What a game with others is made of is in the [README](../README.md#multiplayer). In C++ the functions of `net` begin with `Net::`. They work alone as well, so nothing has to be asked first.

```cpp
#include "4DSpace.h"

struct Round : Behaviour {
    void Start(Scene& scene) override {
        Net::On(scene, "cheer", this, [](int from, const Json& a) { LOG_INFO("Player %d: %s", from, TextAt(a, 0).c_str()); });
        Net::OnChange(scene, "score", this, [](const Json& value) { LOG_INFO("The score is %.0f", value.FloatOr(0)); });
    }
    void OnCollision(Scene& scene, GameObject& other) override {
        if (!Net::IsMine(scene, *owner)) return;                             // only the machine that moves it decides
        Net::Send(scene, "cheer", Arguments("Goal!"));                       // to everyone, yourself included
        if (Net::IsHost(scene)) Net::Set(scene, "score", Net::Get(scene, "score").FloatOr(0) + 1);       // everyone has it, also those who join later
    }
};
SCRIPT(Round)
```

`Net::Me(scene)` is your number, 1 for the host. `Net::Owner(scene, object)` is the number of the player who moves an object, and `Net::Player(scene, 2)` the object of player 2. `Net::LocalPlayer(scene)` is your player. `Net::Share(scene, object)` gives an object that a script made to everyone. `Net::Host` and `Net::Join` begin a game, `Net::Leave` ends it.

**Hurting another player.** Your scripts run only on your own player. What you see of the others is a figure with their looks and Collider, so `other.Get<Fighter>()` is null there. Tell the machine of that player instead:

```cpp
#include "4DSpace.h"

struct Fighter : Behaviour {
    int health = 100;
    void Start(Scene& scene) override {
        Net::On(scene, "hurt", this, [this](int from, const Json& a) { Hurt((int)NumberAt(a, 0)); });
    }
    void Hurt(int amount) { health -= amount; LOG_INFO("Health: %d", health); }
};
SCRIPT(Fighter)

struct Arrow : Behaviour {
    void OnCollision(Scene& scene, GameObject& other) override {
        const int hit = Net::Owner(scene, other);
        if (auto* me = other.Get<Fighter>()) me->Hurt(10);                                        // my own player
        else if (&other == Net::Player(scene, hit)) Net::Send(scene, "hurt", Arguments(10), hit);   // somebody else's
    }
};
SCRIPT(Arrow)
```

## VR

Everything about the headset is in `VR::Get()`. Hand 0 is the left one, 1 the right one.

```cpp
#include "4DSpace.h"

struct Pointer : Behaviour {
    void Update(Scene& scene, float dt) override {
        if (!VR::IsActive()) return;                                         // not shown in a headset
        const VR::Pose aim = VR::HandInScene(scene, 1, true);                // held for pointing; without true as it is gripped
        if (!aim.tracked || UI::IsPointing(scene)) return;                   // a canvas gets the trigger then
        RayHit hit; const VR::Hand& hand = VR::Get().hands[1];
        if (hand.trigger > 0.7f && Raycast(scene, aim.pos, aim.rot.Col(2), 20, hit) && hit.object) { SetWorldPosition(hit.point); VR::Vibrate(1, 0.4f, 0.1f); }
    }
};
SCRIPT(Pointer)
```

`VR::HeadInScene(scene)` is the head. A hand has `trigger`, `squeeze`, the stick `x` and `y`, `primary` (A or X), `secondary` (B or Y), `bare` without a controller, and `pinch` for its fingers.

## Visual Studio

The editor writes `Scripts.vcxproj` and `Scripts.slnx` into the project folder. It overwrites them, so do not change them by hand; new files in `assets/scripts` are added by themselves. **Code > Open in Visual Studio** opens the project.

- Building in Visual Studio works too: the editor notices the new version.
- For breakpoints, use Debug > Attach to Process in Visual Studio and choose the editor. Starting with F5 opens a second editor with this project. With a debugger, a crash stops in Visual Studio, not in the Console.
- Everything that is compiled goes to `obj/scripts` and can be deleted.

## Finished games

Build as usual; the scripts are compiled for the chosen system first.

- **Windows**: they are the file `Scripts.dll` next to the game.
- **Web and Quest**: they become part of the player. This needs the source folder of the editor and the tools of `python players.py`, and takes about a minute. Use only standard C++ and the engine there, nothing of Windows. `#ifdef _WIN32` keeps the rest apart.

## Good to know

- While the scripts do not compile, their components do nothing, but keep all values.
- When something is saved while the game runs, the new version is used after Stop.
- A crash is caught and the game stopped. A loop without end is not: it stops the editor too. Save before trying something risky.
- A script that writes to memory that is not its own can damage more than itself. When the editor behaves oddly after a crash, start it again.
- `static` variables start over whenever the scripts are compiled.
- C++ scripts can do everything a program can. Run projects from other people only if you trust them.
