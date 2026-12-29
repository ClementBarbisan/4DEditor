# C++ scripts

A C++ script is a component. It is a file in `assets/scripts`, and each file can hold several. How to make one is in the [README](../README.md#scripts-in-c). All fields of the other components are in the [Reference](Reference.md).

- [The parts of a script](#the-parts-of-a-script)
- [Fields](#fields)
- [The object and its place](#the-object-and-its-place)
- [Other objects and components](#other-objects-and-components)
- [Input](#input)
- [Events, messages and timers](#events-messages-and-timers)
- [Physics](#physics)
- [Interface, sounds and scenes](#interface-sounds-and-scenes)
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

`SCRIPT(Coin)` makes it a component with that name. `owner` is the object it is on.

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
| `v.TextureRef("Image", s)` | An image. Also `SceneRef`, `SoundRef`, `MaterialRef`, `MeshRef` and `ScriptRef` |

When a field gets another name, the values that scenes have under the old one are lost.

## The object and its place

| Code | What it does |
|---|---|
| `Position()`, `SetPosition(p)`, `Move(by)` | Its place in the scene |
| `Rotate(XW, degrees)` | Turns it in one of the planes `XY`, `XZ`, `YZ`, `XW`, `YW` and `ZW` |
| `Right()`, `Up()`, `Forward()`, `Ana()` | Where its own axes point |
| `owner->transform` | `position`, `rotation` and `scale`, relative to the object above it |
| `owner->name`, `owner->active`, `owner->parent`, `owner->children` | The rest of it |

`Vec4` has `x`, `y`, `z` and `w`, `+ - *`, and `Length(v)`, `Normalize(v)` and `Dot(a, b)`.

## Other objects and components

```cpp
#include "4DSpace.h"

struct Turret : Behaviour {
    void Start(Scene& scene) override {
        if (auto* light = Get<Light>()) light->intensity = 5;               // on this object; null if there is none
        GameObject* ball = scene.Create("Ball");                            // a new object
        ball->transform.position = Position() + Up() * 2;
        ball->Add<MeshRenderer>()->mesh = "Hypersphere";
        ball->Add<Collider>()->shape = Collider::Hypersphere;
        ball->Add<Rigidbody>()->startVelocity = Forward() * 8;
        ball_ = ball->id;
    }
    void Update(Scene& scene, float dt) override {
        GameObject* ball = scene.Find(ball_);                               // null when it no longer exists
        if (ball && Length(ball->World().t - Position()) > 50) scene.Destroy(*ball);
        if (GameObject* player = scene.Find("Player")) scene.hud.push_back("Player at " + std::to_string(player->World().t.w));
    }
    uint64_t ball_ = 0;
};
SCRIPT(Turret)
```

Keep the `id` of an object from one frame to the next, not a pointer: objects can disappear. `scene.SpawnPrefab("Enemy", place)` makes a copy of a prefab.

## Input

Use the actions of Window > Input, so that players can change the keys and gamepads work:

```cpp
#include "4DSpace.h"

struct Hop : Behaviour {
    void Update(Scene& scene, float dt) override {
        if (!scene.Playing()) return;                                       // a menu is open, or the game does not have the keys
        if (Actions::Pressed("Jump")) Move(Vec4(0, 1, 0, 0));
        if (Input::Down(Key::R)) Rotate(ZW, 90 * dt);
    }
};
SCRIPT(Hop)
```

`Actions::Value("Move Forward").held` is -1 to 1.

## Events, messages and timers

C++ and Lua scripts use the same events, so they can be mixed.

```cpp
#include "4DSpace.h"

struct Alarm : Behaviour {
    void Start(Scene& scene) override {
        scene.On("door_opened", this, [this, &scene](const Json& a) {       // event("door_opened"):fire(3, "east") in Lua
            LOG_INFO("Door %.0f, %s", NumberAt(a, 0), TextAt(a, 1).c_str());
            scene.Fire("alarm", Arguments(Position(), 5));                  // event("alarm"):connect(function(place, n) ... end)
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
        if (Raycast(scene, Position(), Forward(), 10, hit, 0, { { owner } }) && hit.object)        // not itself
            if (auto* body = hit.object->Get<Rigidbody>()) body->velocity += Forward() * dt;
    }
};
SCRIPT(Pusher)
```

## Interface, sounds and scenes

| Code | What it does |
|---|---|
| `scene.hud.push_back("text")` | A line of text for this frame |
| `object->Get<UIText>()->text = "Hello"` | Changes a part of the [interface](../README.md#menus-and-other-interface) |
| `Get<AudioSource>()->Play(scene)` | Plays the sound of an AudioSource |
| `scene.LoadScene("Level 2")` | Goes to another scene |
| `LOG_INFO("%d", n)`, `LOG_ERROR(...)` | Writes to the Console |

The headers of the engine list everything else. In Visual Studio, F12 on a name leads there.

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
