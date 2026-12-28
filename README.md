# 4DSpace

A small engine and editor for worlds with **four spatial dimensions** (X, Y, Z and W), written in C++17.
The editor runs on Windows with Direct3D 11. Games can be built for Windows (Direct3D 11 or Vulkan), web browsers (WebGL 2) and Meta Quest (OpenGL ES or Vulkan).
You see a 3D cross-section of the 4D world. Moving along W, or turning into it, changes which cross-section you see.

## Build and run

Requires Windows 10 or 11 and Visual Studio with the "Desktop development with C++" workload.

- Open `4DSpace.slnx` and press F5, or
- run `.\build.bat` and start `bin\Release\4DSpace.exe`.

This repository holds the editor. The prebuilt web and Quest players in `platforms/` are part of it; `build.bat` makes the Vulkan one.

## Projects

A project is a folder with your scenes, scripts and other files in `assets`. It can be anywhere, and is best kept in a repository of its own.

- The editor opens the last project. Without one it asks for a name and a place and makes a new one, empty or with the example scenes.
- **File > New Project** and **File > Open Project** switch to another one. If you choose a folder without a project, the editor offers to make one there.
- From the command line: `4DSpace.exe --project C:\Games\Mine` opens that project and makes it if it does not exist, with the examples if you add `--samples`.

A folder `assets` next to the editor is a project too, but git leaves it out.

## Editor

| Panel | Purpose |
|---|---|
| Scene | Fly around, pick objects, move/rotate/scale with a 4-axis gizmo. The strip below it is the **W ruler**: drag it to move the visible slice. |
| Game | What the game camera sees. Press Play, then click the view to take control. Esc releases the mouse. |
| Script | Write Lua scripts and HLSL shaders, with error checking as you type and a clickable reference. |
| Shader Graph | Build shaders by connecting nodes. |
| Animation | A timeline of keys for any object, and a preview of the animations of 3D models. |
| Particles | Also under **Window > Particle Editor**. Shape the selected particle system: presets, curves and colors over life. |
| Hierarchy | Object tree. Drag to reparent, right-click for more. |
| Inspector | Edit every component. Rotations have six angles, one per plane. |
| 4D Preview | The selected object's full 4D shape, turning through W. |
| Project | Scenes, prefabs, models, materials, textures, shaders and scripts in `assets/`. Drag prefabs and models into the scene, and materials and scripts onto objects. Drop image files and 3D models from Explorer to import them. |
| Console | Messages and errors. Double-click a script error to open the line it came from. |

Scene view: hold the right mouse button and use the WASD keys to fly, Q/E for down/up, Z/C to move along W, Alt + mouse to turn into W.
Shift + wheel nudges the slice along W. Tools are on Q W E R, F focuses. Letter keys go by position, so on AZERTY
use the keys in the same places; the hints on screen show the labels of your own keyboard.

View modes: **3D Slice** (what an inhabitant sees), **4D Projection** (wireframes with perspective along W), or both.
Ghost outlines show nearby objects outside the slice: blue towards -W (kata), orange towards +W (ana).

## Sample scenes

They are in every project made **with the example scenes**; the originals are in `samples`.

`Sample.scene4d` has a tesseract rotating through W, eight pedestals with 4D shapes, a crate pyramid,
a ramp, a lift that drifts along W, and four gems. The purple ring is a portal to `Islands.scene4d`, floating platforms at
different W positions. A group of shapes tumbles onto the floor with exact colliders. `Beacon.lua` greets you when you come close
and `Fountain.lua` throws shapes into the air: both are small examples to read and change. The brick vault is sealed on every side in 3D. To get its gem,
move ana (+W) past the vault's thickness, walk to where the inside is, and move back.

The orange ring leads to `Showcase.scene4d`, which uses the third person controller and shows materials with textures, a written shader (`Hologram`),
a shader graph (`Lava`), a fullscreen effect that outlines an object (`Vignette`), a window that reveals a hidden shape (stencil), particles, a button that opens a door
through an event, and a watcher that looks for you with a raycast. **File > Load Showcase Scene** builds it again.

`Animations.scene4d` has a figure that waves when you come near (`Greeter.lua`), one that walks around on a path made with keys, one whose wave travels along W, and a shape that
drifts through the fourth dimension while its color changes.

`Sounds.scene4d` has music, balls that sound when they bounce, bells that ring when you come close (`Bell.lua`), and a hum on the right that is hidden at W = 4:
it is dull at first and becomes clear as you move towards it along W.

`MixedReality.scene4d` puts 4D shapes into your own room, see *Mixed reality*. Without a headset it shows a made-up room.

## Player controllers

Add a `FirstPersonController` or `ThirdPersonController`; collider, body and camera are added when they are missing. Walking and jumping also drift the player along W:
**W Per X**, **W Per Y** and **W Per Z** say how far for each metre moved along that axis (0.1 by default). Set them to 0 to move along W only with the keys.

## Materials, shaders and particles

- **Materials** are files in `assets/materials`, shared by every object that uses them. They hold color, texture, normal map, blending (opaque, cutout, transparent, additive), stencil and a shader.
- **Shaders** are HLSL files or node graphs in `assets/shaders`. A material shader has a function `surface`, a fullscreen shader has `fullscreen`. Their properties appear in the Inspector. Use a fullscreen one with a `FullscreenEffect`.
- **Stencil**: one material writes a value where it is visible, others show only inside or outside of that area. Fullscreen shaders can read the value too.
- **Particle System** has eight presets to start from, curves for size and color over life, and a preview in the scene. Particles move in all four dimensions.

## 3D models

Drop a `.glb`, `.gltf`, `.obj` or `.stl` file onto the window, or use **Import 3D Model** in the Project panel. A 3D model has no size along W, so you choose how it continues there:

| Along W | What you see when you move through W |
|---|---|
| Rounded | It shrinks slowly, then quickly, as a hypersphere does. |
| Tapered | It shrinks evenly to a point. |
| Straight | It stays the same, then vanishes at once, as a tesseract does. |

- **Thickness** is the size along W; the longest side of the model becomes 1. **Twist** turns the model on the way from one end to the other.
- Materials, colors and base color pictures come along. Each material becomes an object of its own under the model. Animations of `.glb` and `.gltf` files come along too, see *Animations*. Normal maps, shape keys (morph targets) and compressed (Draco, Meshopt) files do not.
- Large models are simplified to **Most triangles**. Collisions use up to **Collision parts** convex pieces, so holes and hollows stay open.
- Only Straight models stand firmly when they can fall. The others are round along W too, and roll over in that direction.
- The result is a file in `assets/models`. Double-click it to change its way along W later. In scripts: `scene.spawn{ mesh = "chair" }`.
- Other formats, such as FBX: open them in Blender and export glTF (`.glb`).

## Animations

An **Animator** plays animations for its object and everything below it. There are two kinds, and both can run at once:

- **Model Clip**: the movements that came with a 3D model. Placing such a model adds an Animator that plays the first one.
- **Object Clip**: made in the editor, for any object. Position in all four dimensions, the six rotations, scale, colors, lights, and any number or switch of a component or script can change.

To make one, select an object, open the **Animation** panel, and press **New**. While **Record** is on, drag the ruler to a moment and move the object, or change
any value in the Inspector: each change becomes a key. Double-click a row to add a key, drag keys to move them, right-click to remove them. Below the timeline you
set the value of a key and how it goes on: Smooth, Linear or Step. What the panel shows is only a preview: the scene itself keeps its own values.

| Animator field | Meaning |
|---|---|
| Repeat, Speed | Once, Loop or Ping-Pong. A negative speed plays backwards. |
| Fade | Seconds to change over from one animation to the next. |
| W Delay | The movement of a model travels along W: its far end moves this many seconds later. |
| Relative Position | The path starts where the object is, so several objects can share it. |

Scripts use `self:play("Walk")`, `self:play("Open", { loop = false, speed = 2, fade = 0.3 })`, `self:stop_animation()`, `self:is_playing()`, and get
`function on_animation_end(clip)` when an animation that plays once is over. Clips are files in `assets/animations`.

## Sounds

Drop a `.wav`, `.mp3`, `.m4a`, `.aac`, `.wma` or `.flac` file onto the window, or press **Import Sound** in the Project panel. It is turned into a WAV file in `assets/sounds`
that plays on every platform; sounds longer than 10 seconds are stored in a quarter of the space. Double-click a sound to listen to it.

An **AudioSource** plays a sound at its object. **Create > Sound** makes an object with one.

| AudioSource field | Meaning |
|---|---|
| Volume, Pitch, Loop | Can be changed while it plays, also by animations. |
| Play On Start, Play On Collision | When it begins. Scripts can start it at any time. |
| In The World | Off: the same in both ears wherever the player is, for music. |
| Near, Far Distance | Full volume up to the first, silent from the second. All four directions count. |
| W Muffling | Sounds from another W position are dull, like through a wall. 0 turns that off. |

You hear with the ears of the game camera, or of the headset in VR. W has no left or right side, until you turn into W. Loops end with their object; sounds that play once finish.

Scripts: `sound.play("Bell")`, `sound.play("Bell", { at = vec4(0, 1, 0, 0), volume = 0.8, pitch = 1.2 })`, `self:play_sound("Bell")` moves with the object,
`self:play_sound()` plays its AudioSource, `self:stop_sound(0.5)`. `play` returns the sound: `music.volume = 0.5`, `music:stop(2)`. `sound.volume(0.5)` changes everything.

In a browser sound begins when the player presses Play, because browsers do not allow it earlier.

## Building a game

**File > Build Game** (Ctrl+B). Tick the scenes to include, choose the one that starts, and enter a name. Pick a **Platform**:

| Platform | Result | Needs |
|---|---|---|
| Windows | A folder with `Name.exe`. Graphics: Direct3D 11 or Vulkan. | For Vulkan: `glslc`, see below. |
| Web browser | `index.html`, `player.js` and `game.js`, for browsers with WebGL 2. Upload all three to any web server. | Nothing |
| Meta Quest (standalone) | `Name.apk`. Graphics: OpenGL ES or Vulkan. **Build and Run** installs it on a headset connected by USB, with developer mode on. | Android SDK and Java, both part of Android Studio. For Vulkan also `glslc`. |

`glslc` turns shaders into the form Vulkan needs. It comes with the Vulkan SDK and the Android NDK, also the one Unity installs, and is found there by itself.
APK files are signed with the test key in `platforms/quest`. That is fine for your own headset; a store needs your own key.

A Windows build has `Name.exe`, `game.json`, and folders with what the scenes use. `game.json` holds the title, window size, full screen setting and start scene. Keep everything together. The game is
meant to run on 64-bit Windows 10/11 PCs without installing anything.

The build stops with an explanation if a scene has no camera, if two scenes share a name, if a script in use has an error, or if a portal leads to a scene
that is not included. Your choices are kept in `build_settings.json`.

After changing the engine's C++ code, rebuild the programs that games are made from: `build.bat` makes the two for Windows, `python players.py web` and
`python players.py quest` the others. They need Emscripten and the Android NDK; those of an installed Unity are used if there are any.

## VR

- **On a PC**: connect a Quest with Link or Air Link (or use another OpenXR headset), make its software the active OpenXR runtime, switch on **VR** next to Play and press Play. Tick **Start in VR** for a built Windows game.
- **On the headset itself**: build for Meta Quest.
- Left stick moves, right stick turns and, up and down, moves along W. A jumps, B straightens the view, holding X turns into W, grip picks things up.
- Put the controllers down to use your **bare hands**. Pinch means thumb and finger together:

| Hand | Gesture | Does |
|---|---|---|
| Left | Index pinch and move | Walk |
| Left | Middle pinch | X: turn into W |
| Left | Ring pinch | Menu |
| Right | Index pinch | Trigger: throw |
| Right | Middle pinch and drag | Turn; up and down moves along W |
| Right | Ring pinch | A: jump, go on |
| Right | Little finger pinch | B: straighten the view |
| Both | Fist or pinch near an object | Pick it up |

- Scripts reach the headset, controllers and hands through `vr`, see the Reference.
- `--vrsim "20:hyaw 30"` plays in a simulated headset, to test without one. `rbare 1` shows a bare right hand, `rpinch 1` pinches, `rfinger 3` chooses the little finger, `noroom 1` has no room scan.

### Mixed reality

- **Passthrough** in the scene settings shows the real room instead of the sky. Click an empty place in the scene to find them.
- Add a `VRRoom` component to an object to get the walls, floor and furniture from the headset's room scan as solid 4D objects. **Hides What Is Behind** makes real tables cover virtual things. **Solid** lets things lie on them.
- If the room was never scanned, scripts can start the scan with `vr.scan_room()`; `MixedReality.scene4d` offers it with the B button. Physics waits until the scan is known.
- Materials have the depth setting **Invisible, Hides Others** for the same effect with your own shapes.
- The room scan uses the headset's boxes and flat walls, not a detailed copy of the room. On a PC with Link, passthrough and room scanning must be allowed in the beta settings of the Link app.
- A Quest build asks for these permissions only when its scenes or scripts use them.

## Switching scenes

- Without code: give an object a `ScenePortal`, a `Collider` with Is Trigger on, and pick the Target Scene.
- From Lua: `scene.load("Islands")`. From C++: `s.LoadScene("Islands");`. Both use the scene's file name without extension. The switch happens after the current frame.

`s.score` and `s.globals` (a map of names to numbers) survive a switch; everything else in the new scene starts fresh.
The build warns when a Lua script loads a scene by a fixed name that is not included. It cannot check computed names or C++ code.
Pressing Play in the editor follows portals too, and Stop returns to the scene you were editing.

## Writing scripts in the editor

Select an object, choose **Add Component > New Lua Script**, and give it a name. The Script panel opens with a template:

```lua
properties = { speed = 45 }        -- shown in the Inspector

function start() end               -- once, when the game starts

function update(dt)                -- every frame
    self:rotate("XW", properties.speed * dt)
    if input.down("Space") then self:move(vec4(0, 0, 0, 2) * dt) end
end

function on_collision(other)       -- needs a Collider on both objects
    game.score = game.score + 1
end
```

Press Play to run it; open scripts are saved first. Saving with Ctrl+S while the game runs restarts that script on its objects right away.
Tick **Reference** in the Script panel for everything scripts can do, and click an entry to insert it.

- `self.position` gives a copy. Write `self.position = vec4(1, 2, 3, 4)`, because `self.position.x = 1` has no effect.
- `self:get("Light", "Intensity")` and `self:set(...)` reach any field you see in the Inspector.
- A script with an error stops and reports the file and line. A script stuck in an endless loop is stopped too.
- `physics.raycast`, `physics.overlap_sphere`, `physics.overlap_box` and `self:touching()` test the world around an object.
- `event("name")` is an event every script can reach; `object:event("name")` belongs to one object. `:connect(f)` listens, `:fire(...)` calls everyone.
- Scripts have no access to files or the system, except for results (below).
- Scripts are plain files in `assets/scripts`, so another text editor works as well.

### Saving results

A script can write text files for people to read later, such as the scores of an experiment:

```lua
local file = results.new("Scores.csv")          -- "Scores 2026-12-28 17-45-03.csv", so nothing is overwritten
results.add(file, "name,score")                 -- adds one line; false and a reason if it could not be written
```

Names end in `.csv`, `.txt` or `.json` and cannot contain folders. `results.folder()` tells where the files are:

| Where the game runs | Folder |
|---|---|
| Editor | `Results` in the project |
| Windows | `Results` next to the game, or `Name Results` in Documents if that place is protected |
| Web | Kept in the player's browser. Press Esc: **Save results** downloads the files, **Delete results** removes them. |
| Quest | `Android/data/<package>/files/Results` on the headset, to copy over USB |

## Writing components in C++

For heavy work, or to extend the engine: add a component in `src/game`. Declare one in `Behaviours.h`:

```cpp
struct Bobber : Component {
    float height = 1;
    const char* TypeName() const override;
    void Reflect(Visitor& v) override { v.Float("Height", height); }   // inspector, saving and undo
    void Update(Scene& s, float dt) override { owner->transform.position.w = height * std::sin(s.time); }
};
```

Add `REGISTER_COMPONENT(Bobber, "Scripts");` to `Behaviours.cpp`, rebuild, and it appears under Add Component.

## How it works

- `Mesh4D`: the surface of a 4D object is three-dimensional, so meshes are made of tetrahedra.
- `Renderer`, `Shaders.h`: a geometry shader intersects every tetrahedron with the camera's hyperplane. Lighting uses 4D normals.
- `RendererGL`, `RendererVK`: the same picture for the web, Quest and Vulkan. Here the processor cuts the meshes, because these systems lack geometry shaders or run them slowly.
- `Glsl`: turns compiled HLSL into GLSL, so one shader works everywhere.
- `src/vr`: OpenXR. `src/player`: the programs that built games consist of.
- `Physics4D`: rigid bodies with six-component (bivector) spin, separating axis tests for hyperboxes, friction in three tangent directions.
- `Convex4D`: exact convex collisions (GJK and an expanding polytope in 4D). Shapes with holes consist of several convex parts. Mass and spin follow from the real shape.
- `Model`: 4D models made from 3D ones. `src/editor/ModelImport.cpp` reads the files.
- `Script`: the Lua 5.4 runtime and what scripts can reach.
- `Scene`: objects, components, JSON saving. `src/editor`: the editor. `third_party`: Dear ImGui and Lua (both MIT), OpenXR and Vulkan headers (Apache 2.0).

## Limits

- The Convex collider is exact for every convex shape. Rings and imported models are divided into convex parts, which come close to the real shape.
- Fast objects do not pass through walls, but may pass a trigger without it noticing. Terrain cannot be rotated.
- Shadows come from the directional light only, and only from objects in the visible slice.
- The editor itself always uses Direct3D 11. Vulkan and the others are for built games.
- Quest builds have been checked as files and with a simulated headset on a PC, not yet on a real Quest. That includes hand tracking, passthrough and room scanning.
- Animated models are drawn in their new shape, but their collider keeps the shape at rest. Moving models are worked out on the processor, so many detailed ones at once cost speed.
- Sounds have no echo or Doppler effect. Every sound in `assets/sounds` goes into a build, so remove the ones you do not need, above all for the web.
- No script debugger with breakpoints. C++ components need a rebuild.

## Tests

`4DSpace.exe --selftest [math|mesh|physics|convex|rest|query|player|vr|shader|graph|anim|sound|glsl|particles|script|scene|hits1..hits4|models1..models3]` runs the checks. The `hits` groups throw every shape at every other one, at thin walls and onto terrain. Redirect the output to a file to read it.
`--selftest sounddevice` opens the real sound output and plays silence. Automated runs make no sound; `--sound out.wav` writes down what they would have played.
Automated runs use the project given with `--project`, the one that the scene belongs to, or the one next to the editor.
For automated screenshots: `4DSpace.exe --shot out.png --frames 60 [--play] [--select Name] [--input "10:m 700 300;12:d;14:u"]`.
To import a model from the command line: `4DSpace.exe --import chair.glb`; `--drop chair.glb` opens the import window instead.
To build from the command line: `4DSpace.exe --frames 5 --build folder/Name --platform windows|web|quest [--graphics vulkan]`.
