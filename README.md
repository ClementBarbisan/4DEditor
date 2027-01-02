# 4DSpace

A small engine and editor for worlds with **four spatial dimensions** (X, Y, Z and W), written in C++17.
The editor runs on Windows with Direct3D 11. Games can be built for Windows (Direct3D 11 or Vulkan), web browsers (WebGL 2) and Meta Quest (OpenGL ES or Vulkan).
You see a 3D cross-section of the 4D world. Moving along W, or turning into it, changes which cross-section you see.

## Build and run

Requires Windows 10 or 11 and Visual Studio with the "Desktop development with C++" workload.

- Open `4DSpace.slnx` and press F5, or
- run `.\build.bat` and start `bin\Release\4DSpace.exe`.

The editor is one program that needs nothing but Windows. The build puts `samples` (the example scenes) and `platforms` (what web, Quest and Vulkan games are made from) next to it.
To use it on another PC, copy the folder `bin\Release`; the `.pdb` and `.ilk` files are not needed.

This repository holds the editor. The prebuilt web and Quest players in `platforms/` are part of it; `build.bat` makes the Vulkan one.

- **[Reference](docs/Reference.md)**: all components with their fields, and all functions for scripts
- **[C++ scripts](docs/Cpp.md)**: the same in C++, with examples

## Projects

A project is a folder with your scenes, scripts and other files in `assets`. It can be anywhere, and is best kept in a repository of its own.

- The editor opens the last project. Without one it asks for a name and a place and makes a new one, empty or with the example scenes.
- **File > New Project** and **File > Open Project** switch to another one. If you choose a folder without a project, the editor offers to make one there.
- From the command line: `4DSpace.exe --project C:\Games\Mine` opens that project and makes it if it does not exist, with the examples if you add `--samples`.

A folder `assets` next to the editor is a project too, but git leaves it out.

## Editor

| Panel | Purpose |
|---|---|
| Scene | Fly around, pick objects, move/rotate/scale with a 4-axis gizmo. An arrow changes one axis, the small square between two arrows changes both (XY, XZ, YZ, XW, YW or ZW), and the white square in the middle moves along the screen or scales everything. The strip below it is the **W ruler**: drag the marker or the scale to move the visible slice, drag a bar to move its object along W. |
| Game | What the game camera sees. Press Play, then click the view to take control. Esc releases the mouse. **Stats** in its corner shows or hides the frame rate, the slowest frame of the last half second, and the time per frame of the processor (scripts, physics, drawing, the editor) and of the graphics card. *Editor* is what a finished game does not have. The rate cannot be higher than that of your screen. Objects outside of the picture or completely behind others are not drawn; *Behind others* tells how many the latter are. |
| Script | Write Lua scripts and HLSL shaders, with error checking as you type and a clickable reference. |
| Shader Graph | Build shaders by connecting nodes. |
| Animation | A timeline of keys for any object, and a preview of the animations of 3D models. |
| Particles | Also under **Window > Particle Editor**. Shape the selected particle system: presets, curves and colors over life. |
| Hierarchy | Object tree. Drag to reparent, right-click for more. Click selects one object, **Shift+click** everything from the last one clicked to this one, **Ctrl+click** adds or removes one, and **Ctrl+Shift+click** adds a range. Up and Down move the selection, with Shift they extend it, and Ctrl+A selects all rows. **Ctrl+C**, **Ctrl+X** and **Ctrl+V** also work between scenes and between two editors; pasted objects keep their place in the scene. **F2** renames, and **End** drops the selected objects onto the next Collider below them. |
| Inspector | Edit every component. Rotations have six angles, one per plane. With several objects selected, a change is made to all of them; names in yellow show where they differ. Drag a number, or its name, left or right to change it (Shift: faster, Alt: finer); double-click or Ctrl+click a number to type. The lock next to *Scale* keeps the proportions: all four axes then change together. Click a file in the Project panel to see that instead: its size and what it holds, buttons to open or place it, and for a model how it continues along W. *Back to* or a click on an object brings the object back. **Add Component** opens a list with a search: type a part of the name or a kind such as *physics*, choose with Up and Down, and press Enter. |
| 4D Preview | The selected object's full 4D shape, turning through W. Click a file in the Project panel to see that instead: models with their animations, prefabs, scenes, materials, shaders, images, sounds and the text of scripts. Selecting an object brings it back. |
| Project | Scenes, prefabs, models, materials, textures, shaders and scripts in `assets/`. Drag prefabs and models into the Scene view: they follow the mouse and stand on the first surface with a Collider, a floor as well as a wall, or 7 units in front of the camera if there is none (with *Snap* they move in steps, **Ctrl** switches that). Drag materials and scripts onto objects. Drop files or whole folders from Explorer to import them: images, sounds, 3D models, scripts, shaders, materials, prefabs, scenes and animations are copied into the folder of their kind, so the original is no longer needed. A right-click duplicates (**Ctrl+D**), moves or deletes (**Del**) a file and makes new folders, and files can be dragged onto a folder. Moving keeps everything that uses the file up to date. Deleting shows what still uses it and puts it into the recycle bin. **F2** or a right-click renames a file or a folder, and everything that uses it follows. Scripts can mean anything by a name in quotes, so the window lists those lines and you tick the ones to change. |
| Console | Messages and errors. Double-click an error of a script or of the C++ code to open the line it came from. |

Scene view: click it, then move with the **arrow keys**: Up/Down forward and back, Left/Right sideways, Page Up/Page Down up and down, Ctrl+Up/Down along W, Shift faster. *Speed* above the view sets how fast. Or hold the right mouse button and use the WASD keys to fly, Q/E for down/up, Z/C to move along W, Alt + mouse to turn into W.
Shift + wheel nudges the slice along W. On the **W ruler** every object has a bar that shows how far it reaches along W, bright while it is in the slice. Dragging one moves all selected objects; Ctrl switches snapping. Dragging an end resizes the object along W while the other end stays; Alt moves both ends, and with the lock at *Scale* all axes keep their proportions. For an object that is **Seen Whole** the ends change *from W* and *to W* instead. To give several objects one bar, select them, right-click one of their bars and choose **Merge Lanes**: the bar then selects, moves and resizes all of them as if they were one. **Split Lane** and **Take Out** undo that. The wheel zooms, Shift + wheel scrolls, and the upper edge changes the height. Shift+click adds an object to the selection, Ctrl+click adds or removes it. Tools are on Q W E R, F focuses. Letter keys go by position, so on AZERTY
use the keys in the same places; the hints on screen show the labels of your own keyboard.

View modes: **3D Slice** (what an inhabitant sees), **4D Projection** (wireframes with perspective along W), or both.
Ghost outlines show nearby objects outside the slice: blue towards -W (kata), orange towards +W (ana).

### Shortcuts

| Keys | |
|---|---|
| Ctrl+S, Ctrl+Shift+S, Ctrl+N | Save, save as, new scene |
| Ctrl+Z, Ctrl+Y | Undo, redo |
| Ctrl+P | Play and stop. Esc gives the mouse back while playing |
| Ctrl+Shift+P | Play from here: the player starts where the Scene view is, on the ground below its camera. **Here** in the toolbar does the same |
| Ctrl+B, Ctrl+Shift+B | Build a game, rebuild the editor |
| Q, W, E, R, T, F | Select, move, rotate, scale, shape a terrain, focus. Ctrl while dragging turns snapping on or off |
| Ctrl+C, Ctrl+X, Ctrl+V, Ctrl+D, Del | Copy, cut, paste, duplicate, delete |
| F2, End, Ctrl+A | Rename, drop to the floor, select all in the Hierarchy |
| Ctrl+Shift+F | Align with view: puts the selected object, such as a camera, where the Scene view is, looking the same way |

Shortcuts for objects wait while you type, or while the Script panel has the keys.

### Components

- **Copy and paste**: right-click the title of a component in the Inspector. **Paste Values** changes one of the same kind, **Paste as New Component** adds another. **Add Component** offers the copied one, too. With several objects selected, all of them get it.
- **Fit to Mesh** on a box or ball Collider sets its Center and Size around the object and everything below it. *margin* makes it larger on all sides, which is useful for triggers.
- A trigger with a solid Collider somewhere below it still stops things there. The Inspector says so, and **Show It** selects that object.

### Unsaved work

Changes to a scene, scripts and shader graphs that are not saved are also kept in `Recovery` in the project, a few seconds after each change and whenever you press Play. If the editor crashes or a script never ends,
the next start offers them: **Recover** opens them, and nothing is written to your files until you save. **Later** asks again next time, **Delete** goes on with what was saved last.

### Tags

Choose a **Tag** for an object at the top of the Inspector, or add a new one there. Scripts find objects by it with `scene.find_with_tag("Enemy")` and `scene.find_all_with_tag("Enemy")`, and `tag:Enemy` in the search above the Hierarchy lists them. The Camera with the tag `MainCamera` shows the game, and every script reaches it as `main_camera` in Lua and `mainCamera` in C++. Without that tag it is the first active Camera.

### Finding objects

The search above the Hierarchy finds objects by a part of their name, by tag and by component:

| Search | Finds |
|---|---|
| `wall` | Names that contain "wall" |
| `component:Rigidbody` or `c:Rigidbody` | Objects with that component. The beginning is enough: `c:rigid` |
| `c:hunter` | Also Lua scripts, by the name of their file |
| `tag:Enemy` | Objects with that tag |
| `wall c:Collider tag:Enemy` | All of it together |

The button beside it lists the components in the scene with how many objects have each. Click one to see them, and the same button again to see everything.

In scripts, `scene.find_with_component("Rigidbody")` and `scene.find_all_with_component("Rigidbody")` do it, in C++ `scene.FindWith<Rigidbody>()` and `scene.FindAllWith<Rigidbody>()`.

### Prefabs and their copies

Right-click an object and choose **Save as Prefab**, then drag the prefab from the Project panel into scenes. Copies are blue in the Hierarchy and follow the prefab. The Inspector shows for each one:

- **Changes**: what is different here, such as `Arm: Light/Intensity`. Each one can be taken back by itself. What is different stays when the prefab changes; everything else follows.
- **Apply...**: puts differences of this copy into the prefab. Tick the ones that you want; the others stay changes of this copy only. An object that was added or deleted goes together with everything below it. All other copies follow, also in scenes that are closed (they catch up when they are opened or built). Undo does not take this back, since the prefab is a file of its own.
- **Revert**: makes this copy like the prefab again.
- **Unpack**: makes it an ordinary object that looks the same but no longer follows the prefab. Also in the right-click menu of the Hierarchy, for all selected objects at once. If the prefab holds other prefabs, those stay copies of their own; **Unpack Completely** turns them into ordinary objects too.

**Open a prefab** to edit it by itself: double-click it in the Project panel, or press **Open** in the Inspector of a copy. Scene view, Hierarchy and Inspector then show what is in the prefab, with some light added so that you see it. **Ctrl+S** saves it, and all copies follow, except where they differ.
The path above the Scene view leads back. A prefab inside of it can be opened from there as well. Undo works for each of them separately, and Play goes back to the scene first. **New > Prefab** in the Project panel starts with an empty one.

The name and place of a copy are always its own. Prefabs can contain copies of other prefabs. Copies made before this feature are ordinary objects. Moving a part below another part is not passed on to copies.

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

Two doors in `Sample.scene4d`, violet and orange, open into worlds that exist only behind them: a night with a grid floor, and embers. Walk in and you are there. Both have a place along W: move ana or kata and the opening shrinks until it is gone, and inside
other shapes appear. They are made with stencils, see below.

`Multiplayer.scene4d` is an arena for several players with a ball and two goals, crates, a lift, and a gate that needs somebody on its switch. **File > Load Multiplayer Scene** builds it again.

`Humanoids.scene4d` has a figure to walk around with, one that waves and looks at you, a dancer with a lantern in the hand, one that reaches for a ball, and one whose legs move by themselves while
an animation carries it along. **File > Load Humanoid Scene** builds it again.

`Animations.scene4d` has a figure that waves when you come near (`Greeter.lua`), one that walks around on a path made with keys, one whose wave travels along W, and a shape that
drifts through the fourth dimension while its color changes.

`Sounds.scene4d` has music, balls that sound when they bounce, bells that ring when you come close (`Bell.lua`), and a hum on the right that is hidden at W = 4:
it is dull at first and becomes clear as you move towards it along W.

`MixedReality.scene4d` puts 4D shapes into your own room, see *Mixed reality*. Without a headset it shows a made-up room.

## Player controllers

Add a `FirstPersonController` or `ThirdPersonController`; collider, body and camera are added when they are missing. Walking and jumping also drift the player along W:
**W Per X**, **W Per Y** and **W Per Z** say how far for each metre moved along that axis (0.1 by default). Set them to 0 to move along W only with the keys. To keep everyone within some part of W, tick **Limit W** in the scene settings (click empty space in the Hierarchy) and set **Lowest W** and **Highest W**, or drag the two red lines on the W ruler: players and bodies with a moving Rigidbody stop there. Somebody who walks back from the limit sees the same places as on the way out.

A player with a *Convex* or *Hyperbox* Collider touches walls, triggers and other players only with the slice of it that is seen. Bullets and other loose bodies meet all of it, because someone at another W may see that part. **Move Along W** off keeps one player from moving or turning into W by itself.
**Step Height** is how high a ledge may be that players climb by walking against it, 0.5 by default. That counts along W as well, where a floor may end without your seeing it. Higher ledges need a jump.
Bumping into something never changes the W of the player, only that of the object. What lies along W still stops a player who moves that way, and a moving wall that nothing can push still takes the player along.

**Start spots.** Make a prefab of your player (drag it from the Hierarchy into the Project panel) and choose *Create > Player > Start Spot*. Drag the prefab onto the **Player** field of the spot. The player appears there when the scene starts and looks the way of the arrow.
A player that is still in the scene is switched off then, and so are other cameras. **End** drops the spot so that the player stands on the floor. In a multiplayer game give each player a spot of their own: the first in the Hierarchy is for the first player. Each player gets the prefab of their own spot, so they can be different characters. A spot without a prefab, and players beyond the last spot, take the first one that is chosen.

**Players that are seen at different W.** With *Seen by Others* each Start Spot says at which W the other players see the one who starts there. For example *Between W Values* with 0 to 2 on the first spot and 3 to 5 on the second: the first player is seen only by those whose own W is from 0 to 2, the second only from 3 to 5. *Around the Player* counts the range from where the player is along W, so it moves with them: with 1 to 3 one is seen from there, but not by somebody at the same W. Who does not see a player cannot hit them either. Players beyond the last spot are seen as usual.

## Input

**Window > Input** holds the controls of the project. They are kept in `assets/input.json` and go into every built game.

**Moving along W** chooses how players change W:

- **Glide while held**, **One step per press** or **Off**. *Step* is how far one press, one notch of the mouse wheel or 100 pixels of mouse movement go; *Speed* compares gliding to walking.
- With what: two keys, the mouse wheel, the mouse with its right or middle button held, a gamepad, a VR stick. Tick as many as you like. The same goes for turning the view into W.
- **Walking and jumping also change W** switches the drift of all players on or off.

**Actions** are what games ask for: *Jump*, *Move W*, *Throw* and your own. Each has any number of bindings.
Press **+** and then a key, button or stick, or choose from the list. Click a binding to change, reverse, weaken or remove it, or to make it count only while another key is held.
Orange ones are used by two actions. While *Shift + wheel* is in use, a plain *wheel* binding pauses.

Players can change the controls too: Esc, then **Controls** (on the web: the button on the page). Their choices are kept on their computer or in their browser. On the Quest the project's controls are used.

**Controllers:** Xbox-compatible, PlayStation, Switch and other gamepads work on Windows and in browsers, VR controllers in the headset. Texts name the buttons of the one in use: *Cross*, *R1*, *Pad B*. Start pauses on Windows.
Bindings go by place: `PadA` is always the lowest of the four buttons. Under **Controllers** in the same window you see what each one does. If buttons are mixed up, **Set Up Buttons...** asks for one after the other; that is kept for all games on the computer or in the browser.
A Switch Pro controller has to be connected by Bluetooth. Quest games listen to the VR controllers and hands only.

### Events: start, progress and cancel

Every action goes through phases, the same for keys, mouse, gamepads and VR:

| Phase | When |
|---|---|
| `start` | It is pressed, or a stick leaves the middle |
| `progress` | In every frame after that |
| `cancel` | It is let go, or the game loses the controls: Esc in the editor, another window. After a pause it comes when the game goes on |
| `complete` | Only with a **Hold** time in Window > Input: it was held that long. Nothing follows; `cancel` then means that it was let go too early |

- **Without code:** add the component **InputEvents** to an object, choose the action and write a name for each phase. It fires that event for everyone or for this object, or calls that function in the object's scripts.
- **In Lua:** connect functions, or write `on_input(e)` to hear about all actions.
- **In C++:** override `void OnInput(Scene&, const InputEvent&)` in a component.

```lua
function start()
    input.on("Throw", {
        start    = function(e) log("charging with " .. e.device) end,       -- keyboard, mouse, gamepad or vr
        progress = function(e) self.scale = vec4(1, 1, 1, 1) * (1 + e.time) end,
        cancel   = function(e) log("let go after " .. e.time) end,
    })
    event("jumped"):connect(function(e) log(e.value) end)                    -- from an InputEvents component
end
```

`e` has `action`, `phase`, `value` (a trigger goes from 0 to 1, a stick from -1 to 1), `time` in seconds, `progress` (0 to 1 of the Hold time), `device` and, for gamepads, `controller` (`Xbox`, `PlayStation`, `Switch`, `other`).
The Input window shows the phase of every action while you try it out.

```lua
if input.pressed("Jump") then log("up") end          -- an action or a key
local held, moved = input.value("Move W")            -- held: -1 to 1, times dt; moved: wheel and mouse in this frame
hud("Press " .. input.label("Jump"))                 -- fits the keyboard or gamepad in use
input.bind("Move W", { "E", "-Q", "Shift+Wheel" })   -- a minus goes the other way
input.w_mode("steps", 0.5)                           -- glide, steps or off
```

## Materials, shaders and particles

- **Materials** are files in `assets/materials`, shared by every object that uses them. They hold color, texture, normal map, blending (opaque, cutout, transparent, additive), stencil and a shader.
- **Shaders** are HLSL files or node graphs in `assets/shaders`. A material shader has a function `surface`, a fullscreen shader has `fullscreen`. Their properties appear in the Inspector. Use a fullscreen one with a `FullscreenEffect`.
- **Stencil**: one material writes a value where it is visible, others show only inside or outside of that area. Fullscreen shaders can read the value too. See the next section.
- **Particle System** has eight presets to start from, curves for size and color over life, and a preview in the scene. Particles move in all four dimensions.

### Endless spaces

**Create > Endless Space** makes a scene look as if it had no end. Everything within **Size** around the object is seen again beyond every side and corner, and who walks out on one side comes back in on the opposite one. Nothing jumps in the picture. With the object selected, the Scene view shows the edges.

- **Size** 0 leaves a direction as it is: usually that is Y. With a Size in W, the scene repeats along the fourth dimension as well.
- Players and everything else with a Rigidbody cross the edges with their speed. Joined bodies go together. Kinematic ones stay where your script puts them.
- Raycasts go on beyond the edges. `object` and `point` are those of the real thing, so holes, sparks and damage work as usual; `distance` is how far away it looks.
- A floor larger than Size, such as a terrain, is not repeated but stays around the viewer. It has to be flat as far as one can see, or its hills would jump when somebody crosses an edge. A Size that is a whole number keeps grid patterns in line.
- Keep solid objects away from the edges: things touch only what is on their own side. Overlap queries, paths, sounds and point lights do not reach across either.
- **View Distance** is how far repetitions are drawn. Each shape is cut once and then only drawn again for every repetition, so they cost little; it is more when the view is turned into W. Raise **Fog Density** of the scene so that nobody sees where they end. Outlines of things off the slice are shown up to 25 units away.
- A barrier is only a thin see-through box without a Collider at an edge. One per direction is enough, since it is repeated too.

### Stencils: windows into other worlds

A stencil is a number that is noted for each pixel of the picture, 0 at first. One object writes a number where you see it. Others are drawn only where that number stands.

1. Make a material for the **window**, set **Stencil** to *Write Invisibly* and **Stencil Value** to 1. Put it on a thin box. The box itself is not seen, it only marks its pixels.
2. Make a material for the things **behind** the window, with **Stencil** on *Show Inside* and the same value, 1. Give it to every object that belongs to the hidden world. They are seen through the window only.
3. *Show Outside* does the reverse: such an object vanishes where the window is, which makes holes in walls. *Write* marks its pixels and is seen as well.

- Each world needs a value of its own, from 1 to 255. Doors with the same value show each other's worlds.
- Give the hidden world a sky and a floor too, or the normal scene shows between its objects. Turn off **Cast Shadow** on its objects, or their shadows fall on the normal world.
- The window is an object like any other, so it is cut along W as well. Its size along W, and for the sample doors **reach** in the script, say from where the world can be seen.
- A stencil changes only what is seen. Hidden objects still collide and make sounds, unless a script switches them off.
- **To walk in**, the whole picture has to be marked once you are inside. The sample doors have a child *Everywhere* for that: a box around the hidden world with the window's material. `StencilDoor.lua` switches it on when the camera passes the doorway, together with the walls and solid things of that world.

To make your own door, copy *Door To The Night* and change what is below *World*. For a second one in the same scene, change the value in its materials too.

### Seen whole along W

An object is normally cut by your slice: away from its W it shrinks and vanishes. Tick **Seen Whole** below its Transform and set **from W** and **to W**: while you are between these two, you see the object as it is at its middle, complete.
Outside of them it is cut as usual. **Here** sets the range around where you look. Colliders do the same, so what you see is what you touch. In scripts: `self:see_whole(-2, 2)`, and `self:see_whole(nil)` to end it.

## Layers, joints and finding the way

**Layers**: give colliders a *Layer* such as `Enemy`, and list in *Passes Through* what they should not collide with. Rays and overlaps of scripts can ask for certain layers only.

Choose the **Layer** of an object at the top of the Inspector. **Window > Collision Layers**, also reached with **Which Layers Collide...** in that list, has a table for the whole project: uncheck a pair, and those two layers pass through each other, for example `Enemy` with `Enemy`. It is kept in `assets/layers.json` and is part of built games.
*Passes Through* of a single collider comes on top of that. Scripts can change the table while the game runs with `physics.layers_collide("Player", "Ghost", false)`.

**Joints**: add a **Joint** to an object with a Rigidbody and name the object it is *Connected To*. **Create > Joined Objects** has a door, a weight on a rope and a chain to start from. A hinge turns in one of the six planes:
in *XZ* it is a normal door, in *XW* one that swings out of the world you see. A slider along W is a lift into another slice. Motors, limits and a breaking force are in the Inspector. The Scene view shows the joints of the selected objects in green.

**Finding the way**: add a **Navigator** and name its *Target*. It walks around walls, and past them along W where they end there. Turn off *Along W* for characters that should stay in their slice. The Scene view shows the way of the selected object in yellow.
Searching where there is no way takes longest, up to about 0.2 seconds on a fast computer and more on a Quest or in a browser, so it happens less and less often. A larger *Cell Size* makes it faster.

**W Radar**: **Create > UI > W Radar** shows the player what lies along W: kata on the left, ana on the right, ahead at the top.

## Copying files into the project with Windows

You can also copy files into the `assets` folder of the project with Explorer or save them there from another program. The editor converts them about two seconds after the copying ends, or at its next start if it was closed. It waits while a game is playing. The Console says what became of each file.

- **3D models** (`.fbx`, `.glb`, `.gltf`, `.obj`, `.stl`) become 4D models in `assets/models`, with the settings that the import window used last: at first *Body*, 0.6 thick. Double-click the model to change them.
- **Files with animations only** teach them to a humanoid of the project, and all humanoids can use them. If it is not clear which model should get them, a window asks.
- **Sounds** become WAV files in `assets/sounds`.
- Images, scripts, materials and other files that the editor can use as they are move into the folder for their kind if you put them somewhere else, for example `assets/Pics/a.png` to `assets/textures/Pics`. Images next to a 3D model stay there, since they belong to it.

The originals of models and sounds stay where they are, and builds do not include them. `imported.json` next to `assets` remembers what was converted. When you replace an original with another version, that becomes a new model and the first one stays.

## Terrains

**Create > Terrain to Shape** puts a ground into the scene that you shape with brushes: *Flat*, *Flat, Fine Detail*, *Hills*, or one that the project already has. Press **T**, or the last of the tools in the toolbar, and hold the left mouse button on the ground in the Scene view.

- **Raise** and **Lower** (Shift swaps them), **Smooth** (Ctrl does it with every brush), **Flatten** to the height where you started, **Roughen** for small bumps.
- **Size** (Ctrl and the mouse wheel) is how far the brush reaches along X and Z, **Strength** how quickly it works.
- The ground has a height at every W too. **Along W** is how far the brush reaches there: move the view along W with Shift and the mouse wheel, and another landscape lies there. **Every W** shapes all of them alike.
- Terrains are files in `assets/terrains`. Objects that show the same one change together; **Make Its Own** gives the selected object a copy. The built-in *Terrain* is a formula: **Make It Editable** turns it into a file with the same hills.
- The Collider is exactly the ground that you see. Scale the object to make it wider or higher, but it cannot be rotated. Undo works for every stroke, and built games contain the terrains.

## 3D models

Drop an `.fbx`, `.glb`, `.gltf`, `.obj` or `.stl` file onto the window, or use **Import 3D Model** in the Project panel. A 3D model has no size along W, so you choose how it continues there:

| Along W | What you see when you move through W |
|---|---|
| Body | It keeps its size and place while its limbs get thinner, until they disappear. Thin ones, such as hands, go first. Walls, buildings and other models without bones also get narrower from the sides towards their upright middle, so that they vanish bit by bit. This is the usual choice. |
| Rounded | The whole model shrinks towards its middle, slowly, then quickly, as a hypersphere does. |
| Tapered | The whole model shrinks towards its middle, evenly to a point. |
| Straight | It stays the same, then vanishes at once, as a tesseract does. |

- **Thickness** is the size along W; the longest side of the model becomes 1. **Twist** turns the model on the way from one end to the other.
- Materials, colors and base color pictures come along. Each material becomes an object of its own under the model. Bones and animations of `.fbx`, `.glb` and `.gltf` files come along too, see *Animations*. Normal maps, shape keys (morph targets) and compressed (Draco, Meshopt) files do not.
- Large models are simplified to **Most triangles**. Collisions use up to **Collision parts** convex pieces, so holes and hollows stay open.
- Only Straight models stand firmly when they can fall. The others are round along W too, and roll over in that direction.
- The result is a file in `assets/models`. Double-click it to change its way along W later. Models from before *Body* existed keep the way that they have. In scripts: `scene.spawn{ mesh = "chair" }`.
- FBX files can be binary or text, from version 7.0 on (2011). Pictures may be inside the file or next to it.
- Other formats, such as `.blend` or `.dae`: open them in Blender and export FBX or glTF (`.glb`).

### Things that break

Right-click an object with a 3D model or a tesseract in the Hierarchy and choose **Make Destructible...**. *Bake* cuts it into closed pieces and puts them into a prefab, each with its own Collider and Rigidbody. The cracks run through all four dimensions: a piece also ends somewhere along W, there are other pieces at another W, and they fly and tumble in 4D; *Pattern* gives other cracks. The 4D Preview shows them, with a slider that moves them apart. The object gets a **Destructible** component:

- *Break Speed*: a hit at least this fast breaks it. 0: hits never do.
- *Health*: what scripts can take away, with `self:damage(30)`. At 0 it breaks. `self:shatter()` breaks it at once.
- *Force*: how fast the pieces fly away from the place of the hit. *Collider Seconds*: when they stop colliding and stay where they are, so that they cost no time; 0: never. Kinematic pieces keep their Collider. *Piece Seconds*: when they vanish; 0: never.

The pieces look like the object does at that moment, fit together without gaps, and a figure breaks about in the pose it has, since each piece follows one bone. The prefab is an ordinary one, so you can open it and change pieces, for example make some kinematic so that they stay standing; baking again replaces it. All objects with the same model share its pieces, while each tesseract gets its own. Every piece has one convex collider, so hollows inside a piece are filled for collisions. Models without thickness, such as a single sheet, break into sheets. In a multiplayer game add a NetworkObject, so that it breaks for everyone; each machine then moves the pieces by itself. Falling pieces cost time, so more than 40 can be too much for a headset or a browser. Pieces that have come to lie still cost next to nothing until something moves near them. Models with many triangles also make large files and take longer to bake: a figure with 1500 needs 2 MB, a building with 9600 needs 17 MB and some seconds.

You can also right-click a model in the Project panel and choose **Break into Pieces...**. It makes all objects with that model in the open scene destructible. If there is none, you also get the prefab *Model Breakable*: put that one into scenes, not *Model Pieces*, which is only what remains afterwards. An object breaks only if it has a Destructible: a plain model that you add to a scene later needs *Make Destructible...* too, or a Destructible from **Add Component** with the prefab chosen in *Pieces*. If you did put the pieces themselves into the scene and gave them a Destructible, they hold together until they break, and **Use the Whole Model** in the Inspector puts the model in their place. Only collisions and scripts break things: a ray does not. For a shot, call `hit.object:damage(25, hit.point)` in Lua, or `if (auto* d = hit.object->Get<Destructible>()) d->Damage(scene, 25, hit.point);` in C++.

**Holes in a model, while the game runs:** add a **Carvable** to an object with a 3D model or a convex shape, and a Collider. Nothing has to be baked. Where something fast hits it, or where a script says `object:carve(place, direction, size)` (C++: `Carve`), a rough hole is cut into the model and into its Collider, in all four dimensions, and what was there flies out as debris. It goes right through W, so it is there at every W; with **W Depth** it ends after some units, and the wall is whole beyond that. Use a Destructible for things that break as a whole, and a Carvable for walls and buildings that are shot to pieces bit by bit. Once too little is left to hold a part, it breaks into a few pieces and falls: **Needs To Stand** says how much, by default a fifth of the walls and pillars at some height. Everything counts in 4D: pillars that still stand at another W hold the building, even if you cannot see them. It stands on what is below it: a wall that it only touches at its side, or at its end along W, does not hold it, unless nothing at all is below. To bring down something large, shoot all around its lowest floor. **Can Fall** switches this off. Parts that fell can be shot at as well. The Collider of a model is made of a few large parts, which also fill doorways and rooms. A Carvable prepares one in the background that follows the walls closely, which takes a few seconds for a large model, and then uses that one, so that one can look, shoot and walk through. An object with a moving Rigidbody gets it with its first hole. Built for the web, it keeps the large parts and only gets the hole. With a NetworkObject all players see the same holes.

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

Scripts use `self:play_animation("Walk")`, `self:play_animation("Open", { loop = false, speed = 2, fade = 0.3 })`, `self:stop_animation()`, `self:is_playing_animation()`, and get
`function on_animation_end(clip)` when an animation that plays once is over. Clips are files in `assets/animations`.

### Animation states

States choose which animation plays, without a script. Select an object with an Animator, open **Window > Animation States** and press **New**. For a humanoid you get standing, walking, running and falling, ready to use; for other models a state for each of their animations.

- **States** are boxes, each with one animation. Right-click the background to add one. The green one is where it starts. Double-click a box to rename the state. **Animation** lists the clips of all your models with a human skeleton, such as `Death/Death` for the clip *Death* of the model *Death*, also when nothing is selected.
- **Ways** are arrows. Drag from the dot of one box to another. The way is taken when all of its rules are true, such as *Speed above 0.5*. *Wait For* 100 % waits until the animation is over, for example after a hit. *Fade* is how long the two are blended.
- **Any State** has ways that can be taken from everywhere.
- **Values** are what rules look at. *Speed*, *Climb*, *Speed W*, *On Ground* and *Time* are measured. *Speed* leaves out moving along W, which is *Speed W*. Add your own numbers, switches and triggers, and set them in a script: `self:set_animation_value("Jump")`.
- *Times* multiplies the speed of an animation with a value, so that feet go as fast as the ground.

While the game runs, the panel shows the present state of the selected object, and you can change its values there. An animation that a script starts with `play` goes first; the states go on when it is over.
In multiplayer, every device works out the states of all figures from how they move. Your own values are not sent to the others. A state plays one animation; mixing several by a value, such as leaning while running, is not possible yet.

## Humanoids

A humanoid is a model whose bones are known to be the parts of a human body. All humanoids share their movements, however they are built and whatever their bones are called.

**Start without a model**: **Create > Humanoid > Mannequin** makes a plain figure. The same menu puts a figure into a third person player.

**Your own model**
- *With bones* (`.fbx`, `.glb`, `.gltf`): the bones are recognized by their names, as Mixamo, Unreal, VRM, Rigify, 3ds Max Biped, Maya Advanced Skeleton and many others write them. If not, double-click the model in the Project panel, press **Humanoid...** and choose them in the list.
- *Without bones*: press **Humanoid...** there as well. The joints are guessed; drag the dots that are off, also from the side, and press **Make Humanoid**. The figure has to stand upright with its arms held away from the body.
- **Try** in the same window shows a movement on the figure right away.

**Movements** can be chosen wherever an animation is chosen:

| Name | Comes from |
|---|---|
| `Walk` | The model itself |
| `Humanoid/Walk` | The editor: Idle, Walk, Run, Jump, Wave, Cheer, Dance, Sit, Arms Out |
| `Robot/Walk` | The model `Robot`, if it is a humanoid too |

**Animations from a file**: drop an `.fbx`, `.glb` or `.gltf` file onto the editor. If it holds only animations, a window asks which model should get them. If it holds a model as well, that brings its animations along; tick **Only the animations** to give them to another one instead. Drop several files at once and press **Add All** for a whole set.

- Between humanoids the figures may be built differently. Files from Mixamo can be used as they are.
- Animals and machines need a model with the same bone names, such as the one the animations were made for.
- **Add Movements from File** in the Humanoid window does the same for the figure shown there.

| Component | What it does |
|---|---|
| Humanoid | The figure stands, walks, runs and jumps by itself as its object moves, in steps that fit the speed. Moving along W it stands still, since nobody sees a way for its legs to go. **Look At**, **Left Hand On** and **Right Hand On** take the name of an object to follow. |
| Bone Attachment | For an object below the figure, such as a hat or a tool: it moves along with a bone. Place it while the figure rests. |

```lua
self:play_animation("Humanoid/Wave", { loop = false })
self:look(scene.find("Player"))                     -- call it in update to follow; nil lets go
self:reach("Right Hand", vec4(1, 1.2, 0, 0))
local head = self:bone("Head")                      -- where it is now
```

Fingers and faces are not moved, and feet do not adapt to slopes. What is behind a figure is not looked at.

### Attaching things to bones

Open a rigged model in the Hierarchy: its bones are listed below it. Drag an object, a model or a prefab onto a bone, and it follows that bone in every movement; it is then listed below the bone.
Objects from the scene stay where they are, new ones start at the bone. Right-click a bone to create something on it, or the attached object for **Move to Its Bone** and **Detach from Bone**.
Clicking a bone shows the skeleton in the Scene view. This works for every model with bones, not only for humanoids. Attached bodies stop falling, and their colliders become triggers so that they do not push the figure.
In the editor the figure rests; things move along once the game plays.

## Sounds

Drop a `.wav`, `.mp3`, `.m4a`, `.aac`, `.wma` or `.flac` file onto the window, or press **Import Sound** in the Project panel. It is turned into a WAV file in `assets/sounds`
that plays on every platform; sounds longer than 10 seconds are stored in a quarter of the space. Double-click a sound to listen to it.

An **AudioSource** plays a sound at its object. **Create > Sound** makes an object with one.

| AudioSource field | Meaning |
|---|---|
| Group | Effects, Music, Voices or Interface. Each has a volume of its own. |
| Volume, Pitch, Loop | Can be changed while it plays, also by animations. |
| Play On Start, Play On Collision | When it begins. Scripts can start it at any time. |
| In The World | Off: the same in both ears wherever the player is, for music. |
| Near, Far Distance | Full volume up to the first, silent from the second. All four directions count. |
| W Muffling | Sounds from another W position are dull, like through a wall. 0 turns that off. |
| Wall Blocking | How much solid things between the sound and you keep back: 0 nothing, 1 all. What comes through is dull. |

You hear with the ears of the game camera, or of the headset in VR. W has no left or right side, until you turn into W. Loops end with their object; sounds that play once finish.

Everything with a Collider blocks sounds, apart from triggers, things that physics moves, and the sound's own object. Sound goes in a straight line through all four directions, so a wall that ends along W can be passed by there,
and a door that opens lets it out. Sounds that are not *In The World* are never blocked.

Scripts: `sound.play("Bell")`, `sound.play("Bell", { at = vec4(0, 1, 0, 0), volume = 0.8, pitch = 1.2 })`, `self:play_sound("Bell")` moves with the object,
`self:play_sound()` plays its AudioSource, `self:stop_sound(0.5)`. `play` returns the sound: `music.volume = 0.5`, `music:stop(2)`. `sound.volume(0.5)` changes everything,
`sound.volume("music", 0.5)` one group.

In a browser sound begins when the player presses Play, because browsers do not allow it earlier.

## Multiplayer

One game is the **host**, others **join** it, up to 16 players. Every game runs the whole scene; each shared object is moved by one of them and the others follow it.

| Component | Put it on | What it does |
|---|---|---|
| Network Player | The player | Everybody gets a player of their own. The others see it with the shape, size, color and name set here. |
| Network Object | Things that move | Everybody sees the same movement. **Moved By** *The Host*, or *Whoever Touches It* for balls and crates. |

**Test in the editor**: press **1 Player** in the toolbar and choose up to four. Press Play, and the Game panel shows one view per player, connected as real games are. Click a view to control that player.
**Delay** adds the time that messages take over the internet. **Let other devices join** opens the game to a phone, a headset or another PC in your network.

**In a built game**: Esc opens the menu with **Host** and **Join**. A web page has the fields below its Play button, or takes `?join=192.168.1.20&name=Ana` in its address. **Join at start** in the Build window connects by itself, which is the way for a Quest.
From the command line: `Name.exe --host`, `Name.exe --join 192.168.1.20 --name Ana`.

```lua
net.on("cheer", function(from, text) print(net.player(from).name .. ": " .. text) end)
net.send("cheer", "Well done!")          -- to everybody, yourself included
if net.is_host() then net.set("score", 3) end   -- a value everybody has, also those who come later
net.on_change("score", function(value) print(value) end)
if self.mine then self:move(vec4(0, 1, 0, 0) * dt) end    -- move shared objects only where they belong
```

- **Animation states** of players and Network Objects are sent along, with their numbers and switches: set `Death` where the player belongs, and everybody sees it, also those who join later. Switching off the Collider of a player counts for everybody, too. Clips that a script starts with `play` are not sent; send a message with `net.send` and play them on every machine.
- What hangs on the bones of a player, such as a weapon in the hand, is seen by the others as it is now: also what was picked up, changed or put away while playing. They get only its looks; its scripts run on your machine alone. If one of your scripts already puts something on the same bone of the other figures, that stays.
- All machines need a game built with the same version of the editor.
- The host's PC must accept connections on port 7777; Windows asks the first time. Over the internet, forward that port in the router or use a VPN.
- Messages are not encrypted and nobody has to log in, so play with people you know.
- A browser can join, not host. A page opened with `https` cannot join, because browsers allow only encrypted connections there.
- In VR, the others see your body, not your hands. Names are not shown in the headset.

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

function awake() end               -- once, before the start of any script, even if this one is switched off
function on_enable() end           -- each time it is switched on. on_disable() is the opposite
function start() end               -- once, before the first update

function update(dt)                -- every frame
    self:rotate("XW", properties.speed * dt)
    if input.down("Space") then self:move(vec4(0, 0, 0, 2) * dt) end
end

function on_collision(other)       -- needs a Collider on both objects
    game.score = game.score + 1
end
```

**Window > Script Order** decides which scripts go first: lower numbers run earlier, and everything that is not listed has 0. It is kept in `assets/order.json` and is part of built games.

Rest the mouse on the name of a field in the Inspector for a tip. For your own values it is the comment that you wrote next to them: behind the value or right above it, in `properties`, next to the variable of a C++ script, or behind a `property` of a shader. Fields of the engine show what the [reference](docs/Reference.md) says.

Press Play to run it; open scripts are saved first. Saving with Ctrl+S while the game runs restarts that script on its objects right away.
Tick **Reference** in the Script panel for everything scripts can do, and click an entry to insert it.

- `properties = { bullet = prefab("Hyperball") }` shows a field for a prefab: drag one onto it from the Project panel. `scene.spawn_prefab(properties.bullet, self.position)` makes a copy of it, and `scene.spawn_prefab(object, position)` one of any object of the scene.
- `self.position` gives a copy. Write `self.position = vec4(1, 2, 3, 4)`, because `self.position.x = 1` has no effect.
- `self.position` and `self.rotation` are the place in the scene, `self.local_position` and `self.local_rotation` the one relative to the object above it. `self.forward`, `self.right`, `self.up` and `self.ana` are where its axes point in the scene, and `self.local_forward` and so on relative to the object above it.
- `self:get("Light", "Intensity")` and `self:set(...)` reach any field you see in the Inspector.
- A script with an error stops and reports the file and line. A script stuck in an endless loop is stopped too.
- `gizmos.raycast` is `physics.raycast` with lines that show in the editor where the ray went and what it hit. `gizmos.line`, `ray`, `point` and `sphere` draw whatever else you want to see. **Gizmos** above the Scene view hides them, and finished games never show them. It also shows the colliders of the selected objects; **Colliders** next to it shows all of them, green, or orange for triggers.
- `physics.raycast`, `physics.overlap_sphere`, `physics.overlap_box` and `self:touching()` test the world around an object.
- `event("name")` is an event every script can reach; `object:event("name")` belongs to one object. `:connect(f)` listens, `:fire(...)` calls everyone.
- Scripts have no access to files or the system, except for saved games and results (below).
- Scripts are plain files in `assets/scripts`, so another text editor works as well.

### Pausing, saving and quitting

```lua
-- on the menu's object, which is always active; "Window" below it holds the buttons
function update(dt)                              -- goes on while the game is paused, with dt 0
    if input.pressed("Tab") then
        app.pause(not app.pause())
        self:find_child("Window").active = app.pause()
    end
end

function save() saves.write("Slot 1", { level = scene.name(), score = game.score }) end
function load()
    local saved = saves.read("Slot 1")           -- nil if there is none
    if saved then game.score = saved.score; scene.load(saved.level) end
end
function quit() app.quit() end                   -- a button calls these with scene.find("Menu"):send("quit")
```

- `app.pause` holds bodies, animations, particles, players, timers and sounds. Scripts and the interface go on. `app.speed(0.3)` is slow motion. A game with others ignores both.
- `app.fullscreen(true)` and `app.size(1280, 720)` change the window of a built game.
- Saved games hold numbers, texts, true or false, vec4 and tables of them. The editor keeps them in `Saves` in the project, games for Windows in `%LOCALAPPDATA%/4DSpace Games/<title>/Saves`, the web in the browser, and the Quest with the app.
- `app.quit()` closes the game. In the editor it stops playing. A web page cannot close itself and shows its start again.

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

## Scripts in C++

The same can be written in C++, which is faster for heavy work and reaches everything the engine has. It needs Visual Studio with "Desktop development with C++".

1. **Add Component > New C++ Script**, or the same in the Create menu. Its two files, `Name.h` with the class and `Name.cpp` with its functions, go to `assets/scripts` and open in Visual Studio. Other scripts use it with `#include "Name.h"`. A short script can also be a single `.cpp`, as below.
2. Save it. The editor compiles it in the background and uses it at once, also while you go on working. The scene stays as it is.
3. Mistakes appear in the Console; a double-click opens the line. Until they are fixed, the last version that worked stays in use.

```cpp
#include "4DSpace.h"

struct Door : Behaviour {
    float speed = 90;
    void Reflect(Visitor& v) override { v.Float("Speed", speed); }              // shown in the Inspector and saved
    void Update(Scene& scene, float dt) override { Rotate(XW, speed * dt); }
};
SCRIPT(Door)
```

When a C++ script crashes while you play in the editor, the game stops and the Console names the line; the editor goes on. For breakpoints, attach Visual Studio with Debug > Attach to Process. Finished games for Windows, the web and the Quest contain C++ scripts too. **[docs/Cpp.md](docs/Cpp.md)** explains everything else.

## Menus and other interface

Everything on the screen is an object with a component of the group UI. **Create > UI** has text, images, panels, buttons, bars, sliders and switches, and some that are ready to use: a health bar, a score, a bar above an object and a menu.

- While the game is stopped, the **Game** tab shows the interface. Click a part to select it, drag it to move it, and drag its corner to change its size. Alt moves in small steps.
- The **Anchor** says which corner or side it keeps to, so it fits every screen. The screen is always 1080 units high. Objects below another one in the Hierarchy are placed inside of it.
- Texts show values of the game: `Lives: {lives}`. A bar shows one through its **Game Value**. Scripts change them: `game.lives = 3`.
- A button fires its **Event**, calls `on_click()` in the scripts on its object, and can open a scene by itself. Sliders and switches change a value of the game; a slider for `volume` changes the loudness without a script, one for `music_volume`, `effects_volume`, `voices_volume` or `interface_volume` that of one group.
- While there is something to click, the player stands still and a pointer appears. Arrow keys and Enter, gamepads and VR sticks work as well. In VR the interface floats in front of the player: point at it with a controller and pull the trigger, or use the stick and A.
- To open or close a menu, switch its object on or off: `scene.find("Window").active = true`. The ready-made menu does so with Tab, the Back button of a gamepad, or Y in VR.

**Interface in the world**: **Create > UI > In the world > Canvas** makes a surface that stands in the scene, for signs, screens and menus. Everything of the interface can be placed below it in the Hierarchy; a click in the Scene view selects the canvas, a second one the part under the pointer.

- *Width* and *Height* are its size in units of the interface, *Units Per Meter* says how large that is in the scene.
- The player uses it with the middle of the screen and a click, in VR with a controller and its trigger, and can walk meanwhile. *Reach* says from how far away. A wall in between blocks it, unless *On Top* is ticked.
- *Face Player* turns it to whoever looks, for name tags. *Visible Along W* is how far along W it can still be seen; it fades towards the end.
- A click on a canvas is also a click for your scripts. `ui.is_pointing()` tells them apart: `if input.pressed("MouseLeft") and not ui.is_pointing() then shoot() end`.
- The simple bar above an object, *At Object*, needs no canvas. In VR it appears in the scene as well.

```lua
-- on a button
function on_click()
  game.lives = (game.lives or 3) - 1
  if game.lives == 0 then scene.find("Game Over").active = true end
end
```

## Changing the C++ code from the editor

When the editor runs from its source folder, the **Code** menu leads to its C++ code:

- **Code > FirstPersonController** (or any other behaviour) opens it in Visual Studio at the right line. Right-clicking a component's title in the Inspector does the same. A Visual Studio that has the project open is used again.
- **Rebuild and Restart** (Ctrl+Shift+B) compiles while you go on working, then saves the scene and scripts and starts the editor again in the same scene. With errors the editor stays as it is and the Console lists them.
- **Rebuild Web and Quest Players** is needed before games for those platforms use the change. It needs the same tools as `players.py`.

## Extending the engine in C++

For the components of a game, [C++ scripts](#scripts-in-c) are easier. To add one to the engine itself, for all projects: write it in `src/game`. Declare one in `Behaviours.h`:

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
- `Humanoid`: which bone is what, movements that fit every body, reaching and looking. `src/editor/Rigging.cpp` finds joints and gives bones to models without them.
- `Net`, `NetLink`: multiplayer, over plain sockets and WebSockets.
- `Script`: the Lua 5.4 runtime and what scripts can reach. `CppScripts`: loads the library that the C++ scripts of a project become, `src/editor/CppProject.cpp` compiles it.
- `UI`: the interface of games.
- `Scene`: objects, components, JSON saving. `src/editor`: the editor. `third_party`: Dear ImGui and Lua (both MIT), OpenXR and Vulkan headers (Apache 2.0).

## Limits

- The Convex collider is exact for every convex shape. Rings and imported models are divided into convex parts, which come close to the real shape.
- Fast objects do not pass through walls, but may pass a trigger without it noticing. Terrain cannot be rotated. An infinite plane (**Create > Infinite Plane**, or *Plane* as the **Shape** of a Collider) can, and nothing is too fast for it; it is only a Collider, so it is invisible.
- Shadows come from the directional light only, and only from objects in the visible slice.
- The editor itself always uses Direct3D 11. Vulkan and the others are for built games.
- Quest builds have been checked as files and with a simulated headset on a PC, not yet on a real Quest. That includes hand tracking, passthrough and room scanning.
- Animated models are drawn in their new shape, but their collider keeps the shape at rest. Moving models are worked out on the processor, so many detailed ones at once cost speed.
- Sounds have no echo or Doppler effect. Every sound in `assets/sounds` goes into a build, so remove the ones you do not need, above all for the web.
- No debugger with breakpoints for Lua scripts. C++ scripts are compiled with Visual Studio, so they can only be changed on Windows. In games for the web and the Quest they also need the source folder and the tools of `players.py`.

## Tests

`4DSpace.exe --selftest [math|mesh|physics|convex|rest|query|player|input|vr|shader|graph|anim|sound|glsl|particles|script|inspector|scene|human|whole|doors|ui|cpp|steps|control|joints|paths|prefabs|spots|break|terrain|layers|states|net|net2|net3|hits1..hits4|models1..models3]` runs the checks. The `hits` groups throw every shape at every other one, at thin walls and onto terrain. Redirect the output to a file to read it.
`--selftest sounddevice` opens the real sound output and plays silence. Automated runs make no sound; `--sound out.wav` writes down what they would have played.
Automated runs use the project given with `--project`, the one that the scene belongs to, or the one next to the editor.
For automated screenshots: `4DSpace.exe --shot out.png --frames 60 [--play] [--select Name] [--tool sculpt] [--input "10:m 700 300;12:d;14:u"]`.
To rebuild and restart: `4DSpace.exe --rebuild`; `--code FirstPersonController` opens a component's C++ code in Visual Studio, `--tab Input` the controls.
To open the Humanoid window: `4DSpace.exe --rig Mannequin=Walk`, to open a prefab: `--prefab Name`.
To import a model from the command line: `4DSpace.exe --import chair.glb`; `--drop chair.glb` opens the import window instead.
To try multiplayer: `4DSpace.exe scene.scene4d --play --players 3 [--control 2] [--delay 80]`. `--host-here` hosts for this PC only, without a question from the firewall.
`--write-sample samples` makes the example scenes anew.
To build from the command line: `4DSpace.exe --frames 5 --build folder/Name --platform windows|web|quest [--graphics vulkan]`.
