# Reference

All components with their fields, and all functions for scripts. How to use the editor is explained in the [README](../README.md).

This file is written by the editor itself: `4DSpace.exe --write-reference docs/Reference.md`. The explanations are in `src/editor/Reference.cpp`.

- [Objects and scenes](#objects-and-scenes)
- [Components](#components)
  - Rendering: [Camera](#camera), [FullscreenEffect](#fullscreeneffect), [Light](#light), [MeshRenderer](#meshrenderer), [ParticleSystem](#particlesystem)
  - Physics: [Carvable](#carvable), [Collider](#collider), [Destructible](#destructible), [EndlessSpace](#endlessspace), [Joint](#joint), [Rigidbody](#rigidbody)
  - Animation: [Animator](#animator), [BoneAttachment](#boneattachment), [Humanoid](#humanoid)
  - Sound: [AudioSource](#audiosource)
  - UI: [UIBar](#uibar), [UIButton](#uibutton), [UICanvas](#uicanvas), [UIImage](#uiimage), [UIPanel](#uipanel), [UIRadar](#uiradar), [UISlider](#uislider), [UIText](#uitext), [UIToggle](#uitoggle)
  - Scripts: [BallLauncher](#balllauncher), [Collectible4D](#collectible4d), [FirstPersonController](#firstpersoncontroller), [InputEvents](#inputevents), [Lifetime](#lifetime), [LuaScript](#luascript), [Navigator](#navigator), [Oscillator4D](#oscillator4d), [Rotator4D](#rotator4d), [ScenePortal](#sceneportal), [StartSpot](#startspot), [ThirdPersonController](#thirdpersoncontroller), [VRHand](#vrhand), [VRRoom](#vrroom)
  - Multiplayer: [NetworkObject](#networkobject), [NetworkPlayer](#networkplayer)
- [Script functions](#script-functions)
  - [Functions that you write](#functions-that-you-write)
  - [Vectors](#vectors)
  - [Fields of an object](#fields-of-an-object)
  - [Moving and changing objects](#moving-and-changing-objects)
  - [Animations and humanoids](#animations-and-humanoids)
  - [Sounds](#sounds)
  - [Input](#input)
  - [Scene](#scene)
  - [Physics](#physics)
  - [Gizmos](#gizmos)
  - [Events](#events)
  - [Game](#game)
  - [Materials](#materials)
  - [Program and time](#program-and-time)
  - [Saved games](#saved-games)
  - [Results](#results)
  - [Multiplayer](#multiplayer)
  - [VR](#vr)

## Objects and scenes

### Object

What every object has, even without components.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Tag** | Text | none | What kind of thing it is, such as `Enemy`. Scripts find all objects with a tag. The Camera of the object with the tag `MainCamera` shows the game. |
| **Position** | vec4 | 0, 0, 0, 0 | Where it is, relative to the object above it. |
| **Rotation** | Six angles | all 0 | Six angles in degrees, one for each plane: XY, XZ, YZ, XW, YW, ZW. The last three turn it into the fourth dimension. |
| **Scale** | vec4 | 1, 1, 1, 1 | Size along each axis. |
| **Seen Whole** | On or off | Off | Between two W values the object and everything below it is shown and touched at full size, instead of being cut by the slice. |

### Scene settings

Shown in the Inspector while nothing is selected.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Sky Top** | Color | 0.16, 0.3, 0.62 | Color of the sky above. |
| **Sky Horizon** | Color | 0.74, 0.8, 0.9 | Color of the sky at the horizon. |
| **Ground** | Color | 0.28, 0.27, 0.3 | Color below the horizon, and of the light that comes from there. |
| **Ambient** | Number, 0 to 3 | 0.55 | Strength of the light that reaches everything, shadows too. |
| **Fog Density** | Number, 0 to 0.5 | 0.006 | How quickly distant things fade into the sky. 0: no fog. |
| **Gravity** | vec4 | 0, -9.81, 0, 0 | Acceleration of falling bodies along each axis, W included. |
| **Passthrough** | On or off | Off | In a headset: shows the real room in place of the sky. |
| **Limit W** | On or off | Off | Players and all bodies with a moving Rigidbody stay between Lowest W and Highest W. The W ruler shows both as lines that can be dragged. |
| **Lowest W** | Number | -2 | With Limit W: no further in the kata direction than this. What counts is the middle of an object. |
| **Highest W** | Number | 2 | With Limit W: no further in the ana direction than this. |

### Look of a surface

Materials have these fields. So have MeshRenderer and ParticleSystem, as long as no material is chosen there. The Inspector leaves out those without effect.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Color** | Color | 0.8, 0.8, 0.82 | Color of the surface. A texture is multiplied by it, so use white to see an image as it is. |
| **Texture** | Texture | none | An image of the project. |
| **Normal Map** | Texture | none | An image that makes the surface look bumpy. |
| **Normal Strength** | Number, 0 to 4 | 1 | How strong the bumps are. 0: none. |
| **Mapping** | Choice: Fit Object / World Size | Fit Object | *Fit Object*: the image spans the whole object. *World Size*: it keeps its size in units, however large the object is. |
| **Texture Size** | Number, 0.01 to 1000 | 1 | Size of one repeat of the image: in whole objects with *Fit Object*, in units with *World Size*. |
| **Texture Offset** | vec4 | 0, 0, 0, 0 | Moves the image along the axes of the object. |
| **Pixelated** | On or off | Off | Shows hard pixels instead of smoothing the image. |
| **Pattern** | Choice: None / Checker / Grid | None | Covers the surface with squares or lines, which continue along W. |
| **Pattern Color** | Color | 0.45, 0.45, 0.5 | The second color of the pattern. |
| **Pattern Size** | Number, 0.01 to 100 | 0.5 | Size of one square of the pattern. |
| **Roughness** | Number, 0.02 to 1 | 0.5 | Low values give small, sharp highlights, high values wide and soft ones. |
| **Specular** | Number, 0 to 1 | 0.4 | Strength of the highlights. |
| **Emissive** | Color | 0, 0, 0 | Color of the light that the surface gives off itself. |
| **Emission** | Number, 0 to 20 | 0 | Strength of that light. 0: none. It does not light other objects. |
| **Shader** | Shader | none | A material shader of the project, which computes the look. Its properties appear below it. |
| **Blend** | Choice: Opaque / Cutout / Transparent / Additive | Opaque | *Opaque*. *Cutout*: parts with less than half opacity are missing. *Transparent*: what is behind shines through. *Additive*: it brightens what is behind, for fire and glows. |
| **Opacity** | Number, 0 to 1 | 1 | 1: solid, 0: invisible. Without effect while Blend is *Opaque*. |
| **Depth** | Choice: Normal / Always On Top / Only Behind Others / Invisible, Hides Others | Normal | *Normal*. *Always On Top*: seen through everything. *Only Behind Others*: seen only where something is in front of it. *Invisible, Hides Others*: not seen, but it hides what is behind. |
| **Stencil** | Choice: Off / Write / Write Invisibly / Show Inside / Show Outside | Off | *Write* marks the pixels where the object is seen, *Write Invisibly* does so without showing it. *Show Inside* draws the object only on marked pixels, *Show Outside* only on the others. |
| **Stencil Value** | Whole number, 1 to 255 | 1 | The number that is written or compared. |
| **Render Order** | Whole number, -1000 to 1000 | 0 | Lower numbers are drawn earlier. |

## Components

Add them with **Add Component** in the Inspector. The box next to a component's name switches it off. Scripts reach every field: `self:set("Light", "Intensity", 3)`.

### Camera

*Rendering.* What the player sees. The first active camera of the scene is used. It is also where the player hears from.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Field Of View** | Number, 10 to 150 | 65 | Height of the view in degrees. |
| **Near** | Number, 0.01 to 10 | 0.05 | Things closer than this are not drawn. |
| **Far** | Number, 20 to 5000 | 400 | Things further away than this are not drawn. |
| **Ghost Opacity** | Number, 0 to 1 | 0.35 | How visible the outlines of objects off the slice are. 0: none. |
| **Ghost Range** | Number, 0.1 to 100 | 4 | How far away along W an object still shows its outline. |

### FullscreenEffect

*Rendering.* Runs a fullscreen shader over the finished image. Several run one after another.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Shader** | Shader | none | A fullscreen shader of the project. Its properties appear below it. |

### Light

*Rendering.* Lights the scene. A directional light shines along the object's downward axis (-Y), everywhere alike, as the sun does. A point light shines from its place in all directions, along W too.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Type** | Choice: Directional / Point | Directional | *Directional* or *Point*. |
| **Color** | Color | 1, 0.96, 0.88 | Color of the light. |
| **Intensity** | Number, 0 to 100 | 1.4 | Strength of the light. |
| **Range** | Number, 0.1 to 500 | 8 | A point light ends at this distance. Without effect on a directional light. |

### MeshRenderer

*Rendering.* Shows a 4D shape or 3D model. Without a material it has a look of its own; see [Look of a surface](#look-of-a-surface).

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Mesh** | Mesh | Tesseract | The shape: a built-in one, a model of the project, or `Terrain/` and the name of a terrain that was made with the brushes. |
| **Material** | Material | none | A material of the project, shared by all objects that use it. Empty: the look set here. |
| **Cast Shadow** | On or off | On | Whether it throws shadows. |
| **Outline** | On or off | On | Shows faint lines of the object while it is off the slice. How near it must be is set in the Camera. |

### ParticleSystem

*Rendering.* Many small moving things, such as sparks, smoke or snow. The Particles panel has presets and curves. Without a material it has a look of its own; see [Look of a surface](#look-of-a-surface).

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Play On Start** | On or off | On | Begins with the game. Off: a script starts it with `start_particles`. |
| **Looping** | On or off | On | Goes on without end. |
| **Prewarm** | On or off | Off | With Looping: begins as if it had been running for a while. |
| **Duration** | Number, 0 to 1000 | 3 | Without Looping: for how many seconds particles appear. |
| **Destroy When Finished** | On or off | Off | Without Looping: removes the object when the last particle is gone. |
| **Rate** | Number, 0 to 100000 | 40 | New particles per second. |
| **Burst** | Whole number, 0 to 100000 | 0 | Particles that appear at once at the beginning. |
| **Max Particles** | Whole number, 1 to 100000 | 1000 | No more than this many exist at a time. |
| **Lifetime** | Number, 0.01 to 1000 | 1.5 | Seconds that a particle lives. |
| **Lifetime Variation** | Number, 0 to 1 | 0.3 | How much that differs between particles: 0.3 means up to 30% more or less. |
| **Emit From** | Choice: Point / Ball / Ball Surface / Box | Point | Where they appear: the object's middle, inside a ball, on the surface of a ball, or inside a box. |
| **Area Size** | vec4 | 1, 1, 1, 0 | Size of that ball or box along each axis. |
| **Direction** | vec4 | 0, 1, 0, 0 | Where they fly to, in the axes of the object. |
| **Spread** | Number, 0 to 180 | 25 | How far they may fly off that direction, in degrees. 180: every way. |
| **Spread In W** | Number, 0 to 1 | 0 | How much of that spread goes along W. 0: none. |
| **Speed** | Number | 3 | Units per second at the beginning. |
| **Speed Variation** | Number, 0 to 1 | 0.3 | How much that differs between particles. |
| **Gravity Scale** | Number | 0 | How strongly the gravity of the scene pulls them. 0: not at all. Negative: they rise. |
| **Drag** | Number, 0 to 100 | 0 | How quickly the air slows them down. |
| **Turbulence** | Number, 0 to 1000 | 0 | Strength of a swirling flow that carries them. |
| **Follow Object** | On or off | Off | They move and turn with the object, instead of staying behind. |
| **Look** | Choice: Sprite / 4D Mesh | Sprite | *Sprite*: soft round spots that face the camera. *4D Mesh*: a shape. |
| **Mesh** | Mesh | Tesseract | The shape for *4D Mesh*. |
| **Particle Size** | Number, 0 to 1000 | 0.3 | Size of a particle. |
| **Size Variation** | Number, 0 to 1 | 0.3 | How much that differs between particles. |
| **Size Over Life** | Curve | `0:1; 1:0` | A curve that the size is multiplied by. As text: `time:size` pairs with the time from 0 to 1. |
| **Color Over Life** | Colors | `0:1,0.75,0.35,1; 1:1,0.2,0.1,0` | Colors that the look is multiplied by. As text: `time:red,green,blue,opacity`. |
| **Softness** | Number, 0 to 1 | 1 | *Sprite* only. 0: a sharp disc, 1: fades out towards its rim. |
| **Visible Along W** | Number, 0.001 to 1000 | 2 | *Sprite* only. How far a particle reaches along W; it shrinks towards both ends. |
| **Stretch** | Number, 0 to 10 | 0 | *Sprite* only. Makes fast particles long, like sparks. |
| **Lit** | On or off | Off | *Sprite* only. The lights of the scene shine on them. |
| **Spin** | Number | 0 | Degrees per second, half of them the other way. |
| **Material** | Material | none | A material of the project. Empty: the look set here. |

Different defaults of its look: **Color** 1, 1, 1, **Blend** Additive.

### Carvable

*Physics.* Lets holes be knocked into the object while the game runs, just where it is hit. Nothing has to be baked: the 3D model itself, or a convex shape such as the Tesseract, is cut in all four dimensions, and its Collider with it. Not for figures that move. Parts that nothing holds any more break into a few pieces and fall. A pillar that still stands at any W can hold them, also where you do not see it. Parts that fell, and what still stands, can get holes too. Once there are holes, Raycast meets the surface itself and no longer the Collider, so shots go through openings. It fires the event `carve` with the place of a hole, and `collapse` with the place of what falls. With a NetworkObject all players get the same holes.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Hole Size** | Number, 0.05 to 100 | 1 | How wide a hole is, in units. |
| **W Depth** | Number, 0 to 1000 | 0 | How far a hole goes along W, in units. 0: right through the object, so that it is there at every W. Otherwise at least as far as it is wide, and what is beyond that still stands and holds the rest. |
| **Break Speed** | Number, 0 to 1000 | 8 | A hit at least this fast makes a hole, in units per second. 0: only scripts do. |
| **Debris** | Whole number, 0 to 12 | 4 | Into how many pieces the part that was there breaks. 0: it is just gone. |
| **Force** | Number, 0 to 1000 | 3 | How fast the debris flies. 0: it only falls. |
| **Debris Seconds** | Number, 0 to 3600 | 8 | About how long the debris stays. 0: forever. |
| **Can Fall** | On or off | On | Parts that nothing holds up any more fall. Only for objects without a moving Rigidbody, in a scene with gravity. An object that hovers stands on its lowest part. |
| **Needs To Stand** | Number, 0 to 1 | 0.2 | Which part of its walls and pillars has to be left, at every height, to hold what is above. The W where the most is left counts. With 0.2 a building falls when at some height less than a fifth is left at every W, so one of four equal pillars still holds it, also at a W that you do not see. 0: it only falls when nothing connects it any more. |
| **Fallen Seconds** | Number, 0 to 3600 | 20 | About how long the parts that fell stay. 0: forever. |
| **Inside** | Color | 0.45, 0.42, 0.4 | The color of the walls of the holes. |
| **Most Holes** | Whole number, 1 to 1000 | 64 | After that many holes there are no more. Each one adds to the work of the physics. |

### Collider

*Physics.* Makes an object solid. Without a Rigidbody it stands still.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Shape** | Choice: Hyperbox / Hypersphere / Terrain / Convex (from mesh) / Plane (infinite) | Hyperbox | *Hyperbox*, *Hypersphere*, *Terrain* (the ground mesh or one shaped with the brushes, which never moves), *Convex*: the shape of the object's mesh, or *Plane*: without an end in every direction, along W too. Everything below the plane is solid; turn the object to tilt it or to make a wall. It is not pushed and does not fall. Models may consist of several convex pieces. |
| **Center** | vec4 | 0, 0, 0, 0 | Where its middle is, seen from the object and along its axes, multiplied by its scale. An object with a Rigidbody also has its weight there. Not for *Terrain*. The outline in the Scene view shows where it is. |
| **Size** | vec4 | 1, 1, 1, 1 | Multiplied by the scale of the object. For *Hyperbox* and *Convex*. |
| **Radius** | Number, 0.001 to 1000 | 0.5 | For *Hypersphere*. Multiplied by the largest scale. |
| **Friction** | Number, 0 to 2 | 0.5 | 0: slides like ice. Both objects count; if one has 0, there is none. |
| **Bounciness** | Number, 0 to 1 | 0.1 | 0: stays down, 1: bounces back as fast as it came. The higher value of both objects counts. |
| **Is Trigger** | On or off | Off | Things pass through it, but scripts notice the contact. |
| **Layer** | Text | none | The group it belongs to, with a name of your choice, like `Enemy`. Nothing chosen means `Default`. |
| **Passes Through** | Text | none | Groups that it does not collide with, with commas between them. One of the two colliders is enough. |

### Destructible

*Physics.* Breaks into pieces when it is hit hard, or when a script says so. **Bake Pieces** in the Inspector makes them from its 3D model or tesseract. The cracks run through all four dimensions, so there are other pieces at another W. Scripts on it get `on_break()` before it goes, and it fires the event `break`. With a NetworkObject it breaks for all players.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Pieces** | Prefab | none | The prefab that takes its place. Every object directly below the top of the prefab is a piece. |
| **Health** | Number, 0 to 1e+06 | 100 | What scripts can take away with `object:damage` before it breaks. Hits do not change it. |
| **Break Speed** | Number, 0 to 1000 | 5 | A hit at least this fast breaks it, in units per second. 0: hits never do. |
| **Force** | Number, 0 to 1000 | 4 | How fast the pieces fly away from where it was hit. 0: they only fall. |
| **Collider Seconds** | Number, 0 to 3600 | 4 | After this time the pieces stay where they are and nothing touches them any more, so that they cost no time. Pieces that still fly or fall keep their Collider until they are slow, and kinematic pieces always keep it. 0: never. |
| **Piece Seconds** | Number, 0 to 3600 | 0 | About how long the pieces stay. 0: forever. |

### EndlessSpace

*Physics.* Makes the scene look as if it had no end: everything within Size around this object is seen again beyond every side and corner. A body, such as a player or a ball, that leaves on one side comes back in on the opposite one, with the same speed. Rays go on beyond the edges as well, and tell where the real object is hit. Keep solid objects away from the edges: things touch only what is on their own side.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Size** | vec4 | 40, 0, 40, 0 | How long the space is in each direction, with this object in its middle. 0: no repetition in that direction. A thing longer than that, such as a large flat floor, is not repeated but stays around the viewer. |
| **View Distance** | Number, 10 to 1000 | 100 | How far repetitions are drawn. More costs more time. The scene's Fog Density hides where they end. |

### Joint

*Physics.* Holds its object to another one, or to a place in the scene. At least one of the two needs a Rigidbody. The game starts with everything where you placed it. When it breaks, it is removed and scripts on the object get `on_joint_break()`.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Kind** | Choice: Hinge / Ball / Slider / Fixed / Rope / Spring | Hinge | *Hinge*: turns in one plane, like a door. *Ball*: turns in every direction. *Slider*: moves along one axis. *Fixed*: does not move at all. *Rope*: not further away than its length. *Spring*: pulls and pushes back to its length. |
| **Connected To** | Text | none | Name of the other object. If several have it, the closest one in the Hierarchy counts, so copies of a group find their own parts. Empty: a place in the scene. Do not put the object below the one it is held to. |
| **Anchor** | vec4 | 0, 0, 0, 0 | Where it is held, relative to this object. 0.5 is the side of a box, whatever its scale. |
| **Anchor There** | vec4 | 0, 0, 0, 0 | For *Rope* and *Spring*: where on the other object. Without another object: the place in the scene. |
| **Plane** | Choice: XY / XZ / YZ / XW / YW / ZW | XZ | For *Hinge*: the plane in which it turns, seen from this object. A normal door turns in *XZ*, one through W in *XW* or *ZW*. |
| **Axis** | Choice: X / Y / Z / W | X | For *Slider*: the axis of this object along which it moves. |
| **Min** | Number | 0 | How far it can go back from where it starts, in degrees for a hinge and in units for a slider. The same as Max: no limit. |
| **Max** | Number | 0 | How far it can go forward. A hinge stays between -180 and 180. |
| **Motor Speed** | Number | 0 | How fast a motor turns or moves it, in degrees or units per second. Negative goes back. |
| **Motor Force** | Number, 0 to 1e+06 | 0 | How strong the motor is. 0: there is none. |
| **Length** | Number, 0 to 10000 | 0 | For *Rope* and *Spring*. 0: as far as the two ends are apart at the beginning. |
| **Thickness** | Number, 0 to 100 | 0 | Draws a rope or spring this thick. 0: invisible. |
| **Color** | Color | 0.55, 0.42, 0.28 | Of the drawn rope. |
| **Stiffness** | Number, 0 to 1e+06 | 50 | For *Spring*: how strongly it pulls. A weight stretches it by 9.8 * mass / stiffness. |
| **Damping** | Number, 0 to 100000 | 2 | For *Spring*: how quickly it stops swinging. |
| **Break Force** | Number, 0 to 1e+07 | 0 | It breaks when more than this pulls on it. 0: never. A weight of mass 1 pulls with 9.8. |
| **Collide** | On or off | Off | Whether the two objects still collide with each other. |

### Rigidbody

*Physics.* Lets an object fall, move and turn by physics. With a Collider it also collides; without one, or while that is switched off, it goes through everything, the floor included.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Mass** | Number, 0.001 to 100000 | 1 | Heavier objects are harder to push. |
| **Linear Damping** | Number, 0 to 50 | 0.05 | How quickly movement dies down by itself. |
| **Angular Damping** | Number, 0 to 50 | 0.3 | How quickly turning dies down by itself. |
| **Gravity Scale** | Number, -10 to 10 | 1 | 0: floats, 1: falls normally, negative: rises. |
| **Kinematic** | On or off | Off | Physics does not move it. Scripts and animations do, and it pushes and carries others. |
| **Freeze Rotation** | On or off | Off | Never turns through collisions. |
| **Start Velocity** | vec4 | 0, 0, 0, 0 | Movement at the beginning, in units per second. |
| **Start Spin** | Six angles | all 0 | Turning at the beginning, in degrees per second for each plane. |

### Animator

*Animation.* Plays animations on its object and everything below it. A model clip and an object clip can run at once.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **States** | Text | none | Animation states made in Window > Animation States. They choose what plays: standing, walking, falling... The clips and Repeat below are then not used. Values such as Speed and On Ground come from the nearest object upwards that has a Rigidbody or a Navigator. |
| **Model Clip** | Animation | none | A movement that came with the 3D model, or one of a humanoid. |
| **Object Clip** | Animation | none | An animation made in the Animation panel. |
| **Repeat** | Choice: Once / Loop / Ping-Pong | Loop | *Once*, *Loop*, or *Ping-Pong* for forwards and backwards in turn. |
| **Speed** | Number | 1 | 1: as it was made. Negative: backwards. |
| **Fade** | Number, 0 to 10 | 0.25 | Seconds to change over from one animation to the next. |
| **W Delay** | Number, -10 to 10 | 0 | The far end of the model along W moves this many seconds later. |
| **Relative Position** | On or off | Off | The path of an object clip starts where the object is. |
| **Walk In Place** | On or off | Off | Leaves out the way that a humanoid's clip travels. |
| **Play On Start** | On or off | On | Begins with the game. Off: a script starts it with `play`. |

### BoneAttachment

*Animation.* Moves its object along with a bone of the model above it, such as a hat or a tool. Dragging an object onto a bone in the Hierarchy adds it.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Bone** | Choice: Hips / Spine / Chest / Neck / Head / Left Shoulder / Left Upper Arm / Left Forearm / Left Hand / Right Shoulder / Right Upper Arm / Right Forearm / Right Hand / Left Thigh / Left Shin / Left Foot / Left Toes / Right Thigh / Right Shin / Right Foot / Right Toes | Right Hand | Part of a humanoid's body. |
| **Other Bone** | Text | none | Name of any bone, for models that are no humanoids. It goes before Bone. |

### Humanoid

*Animation.* The figure stands, walks, runs and jumps by itself as its object moves. The model on this object must be a humanoid.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Move By Itself** | On or off | On | Off: only the Animator and scripts move it. Look At and the hands still work. |
| **Standing** | Animation | Humanoid/Idle | Movement while it stands. |
| **Walking** | Animation | Humanoid/Walk | Movement while it walks. Its speed fits the speed of the object. |
| **Running** | Animation | Humanoid/Run | Movement while it runs. |
| **In The Air** | Animation | Humanoid/Jump | Movement while there is no ground below it. |
| **Runs From** | Number, 0 to 1000 | 3 | Speed in units per second from which it runs. |
| **Look At** | Text | none | Name of an object that head and neck turn to. |
| **Left Hand On** | Text | none | Name of an object that the left hand reaches for. |
| **Right Hand On** | Text | none | Name of an object that the right hand reaches for. |
| **Follow** | Number, 0 to 1 | 1 | How far they follow. 1: completely. |

### AudioSource

*Sound.* Plays a sound at its object.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Sound** | Sound | none | A sound of the project. |
| **Group** | Choice: Effects / Music / Voices / Interface | Effects | Each group has a volume of its own, for the settings of a game. |
| **Volume** | Number, 0 to 4 | 1 | 1: as recorded. |
| **Pitch** | Number, 0.05 to 8 | 1 | 2: an octave higher and twice as fast. |
| **Loop** | On or off | Off | Repeats without end. |
| **Play On Start** | On or off | On | Begins with the game. |
| **Play On Collision** | On or off | Off | Plays whenever something starts touching the object. |
| **In The World** | On or off | On | Off: the same in both ears wherever the player is, for music. |
| **Near Distance** | Number, 0.01 to 1000 | 2 | Full volume up to here. |
| **Far Distance** | Number, 0.02 to 10000 | 40 | Silent from here on. All four directions count. |
| **W Muffling** | Number, 0 to 1 | 1 | How dull it sounds from another W position. 0: not at all. |
| **Wall Blocking** | Number, 0 to 1 | 0.8 | How much of it is kept back by solid things between it and the listener. 0: nothing, 1: all. Things that physics moves let it through. |

### UIBar

*UI.* A bar that is more or less full, for health, energy or progress.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Game Value** | Text | none | Name of the value it shows: `health` for `game.health` in scripts. Empty: Amount. |
| **Amount** | Number | 1 | How much there is, without a Game Value or before it is set. |
| **Max** | Number, 0.001 to 1e+06 | 1 | The amount at which it is full. |
| **Text** | Text | none | `{lives}` shows the game's value `lives`, `{time:1}` one with 1 decimal, `\n` starts a new line. |
| **Color** | Color | 0.85, 0.2, 0.2 | Its main color. |
| **Background** | Color | 0.1, 0.1, 0.12 | Color of the empty part. |
| **Upright** | On or off | Off | Fills from the bottom to the top. |
| **Anchor** | Choice: Top left / Top / Top right / Left / Center / Right / Bottom left / Bottom / Bottom right | Center | Which place of the screen, or of the UI object above it, it keeps to. Its own matching side is put there. |
| **X** | Number | 0 | Distance from there to the right. The screen is always 1080 high, whatever its size in pixels. |
| **Y** | Number | 0 | Distance from there downwards. Negative values go up, which the lower anchors need. |
| **Width** | Number, 0 to 4000 | 400 | 0: as wide as the screen or the UI object above it, with X as margin. |
| **Height** | Number, 0 to 4000 | 36 | 0: as high as the screen or the UI object above it, with Y as margin. |
| **Opacity** | Number, 0 to 1 | 1 | 1: solid, 0: invisible. What is below it in the Hierarchy stays visible. |
| **At Object** | On or off | Off | Puts it where its object is in the scene, in place of the anchor, for example a bar above an enemy. It fades as the object leaves along W. Not shown in a headset. |

### UIButton

*UI.* Something to click. While a button, slider or switch is visible, the player stands still and a pointer appears. Arrow keys and Enter, gamepads and VR sticks work too.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Text** | Text | Button | `{lives}` shows the game's value `lives`, `{time:1}` one with 1 decimal, `\n` starts a new line. |
| **Event** | Text | none | Fired when it is used; scripts listen with `event("name"):connect(function)`. Scripts on the same object can have a function `on_click()`, or `on_change(value)` for sliders and switches, instead. |
| **Open Scene** | Scene | none | A scene to go to. It is part of builds then. |
| **Font Size** | Number, 4 to 400 | 36 | Height of a line. |
| **Color** | Color | 0.33, 0.25, 0.62 | Its main color. |
| **Text Color** | Color | 1, 1, 1 | Color of the text. |
| **Anchor** | Choice: Top left / Top / Top right / Left / Center / Right / Bottom left / Bottom / Bottom right | Center | Which place of the screen, or of the UI object above it, it keeps to. Its own matching side is put there. |
| **X** | Number | 0 | Distance from there to the right. The screen is always 1080 high, whatever its size in pixels. |
| **Y** | Number | 0 | Distance from there downwards. Negative values go up, which the lower anchors need. |
| **Width** | Number, 0 to 4000 | 320 | 0: as wide as the screen or the UI object above it, with X as margin. |
| **Height** | Number, 0 to 4000 | 64 | 0: as high as the screen or the UI object above it, with Y as margin. |
| **Opacity** | Number, 0 to 1 | 1 | 1: solid, 0: invisible. What is below it in the Hierarchy stays visible. |
| **At Object** | On or off | Off | Puts it where its object is in the scene, in place of the anchor, for example a bar above an enemy. It fades as the object leaves along W. Not shown in a headset. |

### UICanvas

*UI.* A surface in the scene for signs, screens and menus that float in the world. The interface below it in the Hierarchy is shown on it. The player points at it with the middle of the screen or with a VR controller, and can walk meanwhile.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Width** | Number, 10 to 8000 | 1000 | How wide it is, in units of the interface. |
| **Height** | Number, 10 to 8000 | 600 | How high it is, in units of the interface. |
| **Units Per Meter** | Number, 10 to 10000 | 400 | How many of these units are one meter. Fewer make it larger in the scene. The scale of the object counts too. |
| **Opacity** | Number, 0 to 1 | 1 | How solid it looks, from 0 to 1. |
| **Face Player** | On or off | Off | It turns to whoever looks at it, for name tags and hints. |
| **On Top** | On or off | Off | It is also seen and clicked through walls. |
| **Clickable** | On or off | On | Whether its buttons, sliders and switches react. |
| **Reach** | Number, 0 to 1000 | 6 | From how far away it can be clicked. |
| **Visible Along W** | Number, 0.01 to 1000 | 2 | How far along W it can still be seen. It fades in the second half of that distance. |

### UIImage

*UI.* An image of the project on the screen.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Texture** | Texture | none | The image. PNG files may be transparent. |
| **Color** | Color | 1, 1, 1 | The image is multiplied by it. White: as it is. |
| **Keep Shape** | On or off | On | Fits the image into its area without distorting it. |
| **Anchor** | Choice: Top left / Top / Top right / Left / Center / Right / Bottom left / Bottom / Bottom right | Center | Which place of the screen, or of the UI object above it, it keeps to. Its own matching side is put there. |
| **X** | Number | 0 | Distance from there to the right. The screen is always 1080 high, whatever its size in pixels. |
| **Y** | Number | 0 | Distance from there downwards. Negative values go up, which the lower anchors need. |
| **Width** | Number, 0 to 4000 | 256 | 0: as wide as the screen or the UI object above it, with X as margin. |
| **Height** | Number, 0 to 4000 | 256 | 0: as high as the screen or the UI object above it, with Y as margin. |
| **Opacity** | Number, 0 to 1 | 1 | 1: solid, 0: invisible. What is below it in the Hierarchy stays visible. |
| **At Object** | On or off | Off | Puts it where its object is in the scene, in place of the anchor, for example a bar above an enemy. It fades as the object leaves along W. Not shown in a headset. |

### UIPanel

*UI.* A colored area, for windows and frames. Objects below it in the Hierarchy are placed inside of it. See [Interface](../README.md#menus-and-other-interface).

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Color** | Color | 0.06, 0.07, 0.1 | Its main color. |
| **Rounding** | Number, 0 to 500 | 16 | How round its corners are. |
| **Anchor** | Choice: Top left / Top / Top right / Left / Center / Right / Bottom left / Bottom / Bottom right | Center | Which place of the screen, or of the UI object above it, it keeps to. Its own matching side is put there. |
| **X** | Number | 0 | Distance from there to the right. The screen is always 1080 high, whatever its size in pixels. |
| **Y** | Number | 0 | Distance from there downwards. Negative values go up, which the lower anchors need. |
| **Width** | Number, 0 to 4000 | 600 | 0: as wide as the screen or the UI object above it, with X as margin. |
| **Height** | Number, 0 to 4000 | 400 | 0: as high as the screen or the UI object above it, with Y as margin. |
| **Opacity** | Number, 0 to 1 | 0.85 | 1: solid, 0: invisible. What is below it in the Hierarchy stays visible. |
| **At Object** | On or off | Off | Puts it where its object is in the scene, in place of the anchor, for example a bar above an enemy. It fades as the object leaves along W. Not shown in a headset. |

### UIRadar

*UI.* A map of what is near the player along W: kata on the left, ana on the right, ahead at the top. The line in the middle is the slice you see; what touches it has a white edge. Each thing is as wide as it reaches along W, so gaps in a wall show where to pass. It shows objects with a Collider.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Range W** | Number, 0.5 to 1000 | 6 | How far it shows along W. |
| **Range Ahead** | Number, 0.5 to 1000 | 12 | How far it shows ahead and behind. |
| **Range Sides** | Number, 0.1 to 1000 | 5 | Things further away than this to the left, right, up or down are left out, and paler the further they are. |
| **Only Layers** | Text | none | Shows only colliders on these layers, with commas between them. Empty: all. |
| **Names** | On or off | Off | Writes the names of the objects next to them. |
| **Color** | Color | 0.05, 0.06, 0.1 | Its main color. |
| **Anchor** | Choice: Top left / Top / Top right / Left / Center / Right / Bottom left / Bottom / Bottom right | Bottom right | Which place of the screen, or of the UI object above it, it keeps to. Its own matching side is put there. |
| **X** | Number | -30 | Distance from there to the right. The screen is always 1080 high, whatever its size in pixels. |
| **Y** | Number | -30 | Distance from there downwards. Negative values go up, which the lower anchors need. |
| **Width** | Number, 0 to 4000 | 380 | 0: as wide as the screen or the UI object above it, with X as margin. |
| **Height** | Number, 0 to 4000 | 300 | 0: as high as the screen or the UI object above it, with Y as margin. |
| **Opacity** | Number, 0 to 1 | 0.9 | 1: solid, 0: invisible. What is below it in the Hierarchy stays visible. |
| **At Object** | On or off | Off | Puts it where its object is in the scene, in place of the anchor, for example a bar above an enemy. It fades as the object leaves along W. Not shown in a headset. |

### UISlider

*UI.* Changes a number. The one named `volume` is the loudness of the game, without any script, and `music_volume`, `effects_volume`, `voices_volume` and `interface_volume` those of the groups of sounds.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Game Value** | Text | volume | Name of the value it changes: `volume` for `game.volume` in scripts. |
| **Start** | Number | 1 | The value at the beginning, unless a script has set one. |
| **Min** | Number | 0 | The value at its left end. |
| **Max** | Number | 1 | The value at its right end. |
| **Event** | Text | none | Fired when it is used; scripts listen with `event("name"):connect(function)`. Scripts on the same object can have a function `on_click()`, or `on_change(value)` for sliders and switches, instead. |
| **Color** | Color | 0.55, 0.42, 0.95 | Its main color. |
| **Anchor** | Choice: Top left / Top / Top right / Left / Center / Right / Bottom left / Bottom / Bottom right | Center | Which place of the screen, or of the UI object above it, it keeps to. Its own matching side is put there. |
| **X** | Number | 0 | Distance from there to the right. The screen is always 1080 high, whatever its size in pixels. |
| **Y** | Number | 0 | Distance from there downwards. Negative values go up, which the lower anchors need. |
| **Width** | Number, 0 to 4000 | 400 | 0: as wide as the screen or the UI object above it, with X as margin. |
| **Height** | Number, 0 to 4000 | 48 | 0: as high as the screen or the UI object above it, with Y as margin. |
| **Opacity** | Number, 0 to 1 | 1 | 1: solid, 0: invisible. What is below it in the Hierarchy stays visible. |
| **At Object** | On or off | Off | Puts it where its object is in the scene, in place of the anchor, for example a bar above an enemy. It fades as the object leaves along W. Not shown in a headset. |

### UIText

*UI.* Text on the screen. Long lines are broken at its width.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Text** | Text | Text | `{lives}` shows the game's value `lives`, `{time:1}` one with 1 decimal, `\n` starts a new line. |
| **Font Size** | Number, 4 to 400 | 40 | Height of a line. |
| **Color** | Color | 1, 1, 1 | Its main color. |
| **Align** | Choice: Left / Center / Right | Left | Where each line is within the width. |
| **Shadow** | On or off | On | A dark copy behind it, so that it can be read on every background. |
| **Anchor** | Choice: Top left / Top / Top right / Left / Center / Right / Bottom left / Bottom / Bottom right | Center | Which place of the screen, or of the UI object above it, it keeps to. Its own matching side is put there. |
| **X** | Number | 0 | Distance from there to the right. The screen is always 1080 high, whatever its size in pixels. |
| **Y** | Number | 0 | Distance from there downwards. Negative values go up, which the lower anchors need. |
| **Width** | Number, 0 to 4000 | 600 | 0: as wide as the screen or the UI object above it, with X as margin. |
| **Height** | Number, 0 to 4000 | 64 | 0: as high as the screen or the UI object above it, with Y as margin. |
| **Opacity** | Number, 0 to 1 | 1 | 1: solid, 0: invisible. What is below it in the Hierarchy stays visible. |
| **At Object** | On or off | Off | Puts it where its object is in the scene, in place of the anchor, for example a bar above an enemy. It fades as the object leaves along W. Not shown in a headset. |

### UIToggle

*UI.* A switch that is on or off.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Text** | Text | Switch | `{lives}` shows the game's value `lives`, `{time:1}` one with 1 decimal, `\n` starts a new line. |
| **Game Value** | Text | option | Name of the value it changes: 1 for on, 0 for off. |
| **Start** | On or off | Off | Whether it is on at the beginning. |
| **Event** | Text | none | Fired when it is used; scripts listen with `event("name"):connect(function)`. Scripts on the same object can have a function `on_click()`, or `on_change(value)` for sliders and switches, instead. |
| **Font Size** | Number, 4 to 400 | 36 | Height of a line. |
| **Color** | Color | 0.55, 0.42, 0.95 | Its main color. |
| **Anchor** | Choice: Top left / Top / Top right / Left / Center / Right / Bottom left / Bottom / Bottom right | Center | Which place of the screen, or of the UI object above it, it keeps to. Its own matching side is put there. |
| **X** | Number | 0 | Distance from there to the right. The screen is always 1080 high, whatever its size in pixels. |
| **Y** | Number | 0 | Distance from there downwards. Negative values go up, which the lower anchors need. |
| **Width** | Number, 0 to 4000 | 400 | 0: as wide as the screen or the UI object above it, with X as margin. |
| **Height** | Number, 0 to 4000 | 64 | 0: as high as the screen or the UI object above it, with Y as margin. |
| **Opacity** | Number, 0 to 1 | 1 | 1: solid, 0: invisible. What is below it in the Hierarchy stays visible. |
| **At Object** | On or off | Off | Puts it where its object is in the scene, in place of the anchor, for example a bar above an enemy. It fades as the object leaves along W. Not shown in a headset. |

### BallLauncher

*Scripts.* Throws balls with the action *Throw*. Put it on the player or its camera.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Speed** | Number, 0 to 200 | 16 | Units per second at the start. |
| **Radius** | Number, 0.05 to 5 | 0.25 | Size of the balls. |
| **Lifetime** | Number, 0.1 to 600 | 12 | Seconds until a ball vanishes. |

### Collectible4D

*Scripts.* The player collects the object by touching it and gets one point. Needs a Collider that is a trigger, and a kinematic Rigidbody. It has no fields.

### FirstPersonController

*Scripts.* A player seen through their own eyes. Collider, body and camera are added when they are missing. Which keys do what is set in Window > Input. Bumping into things moves them along W, not the player.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Speed** | Number, 0 to 100 | 6 | Walking speed in units per second. |
| **Sprint** | Number, 1 to 10 | 1.8 | How many times faster running is. |
| **Jump** | Number, 0 to 100 | 6.5 | Speed upwards at the start of a jump. |
| **Step Height** | Number, 0 to 3 | 0.5 | Ledges up to this height are climbed by walking against them, also those along W, which cannot be seen. 0: none. |
| **Mouse Sensitivity** | Number, 0.01 to 2 | 0.12 | Degrees that the view turns for each pixel of mouse movement. |
| **W Per X** | Number, -10 to 10 | 0.1 | How far the player drifts along W for each unit moved along X. |
| **W Per Y** | Number, -10 to 10 | 0.1 | The same for each unit moved up or down. |
| **W Per Z** | Number, -10 to 10 | 0.1 | The same for each unit moved along Z. |
| **VR Turn Step** | Number, 0 to 90 | 30 | Degrees that one push of the VR stick turns. 0: turns smoothly. |
| **Move Along W** | On or off | On | Off: the player's keys neither move nor turn into W. |
| **Show Help** | On or off | On | Shows the controls, the W position and the score on the screen. |

### InputEvents

*Scripts.* Calls an event or a function when an action of Window > Input begins, goes on or ends. Leave a name empty to ignore that moment.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Action** | Action | Jump | The action to listen to. |
| **Calls** | Choice: Event for Everyone / Event of This Object / Function in Its Scripts | Event for Everyone | *Event for Everyone*: scripts hear it with `event("name")`. *Event of This Object*: with `object:event("name")`. *Function in Its Scripts*: that function is called in the scripts of this object. |
| **On Start** | Text | none | Name that is called when it is pressed. |
| **On Progress** | Text | none | Name that is called in every frame while it lasts. |
| **On Complete** | Text | none | Name that is called when the Hold time of the action is over. |
| **On Cancel** | Text | none | Name that is called when it is let go. |

### Lifetime

*Scripts.* Removes its object after a while.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Seconds** | Number, 0 to 3600 | 10 | How long it stays. |

### LuaScript

*Scripts.* Runs a script on its object. See [Script functions](#script-functions).

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Script** | Script | none | A script of the project. The values of its `properties` table appear below it. |

### Navigator

*Scripts.* Walks or flies its object to a target and finds the way there, also past walls along W. It works with a Rigidbody (turn on Freeze Rotation) or without one. Things that physics can push do not count as obstacles. On arrival, scripts on the object get `on_arrive()`; without a way `on_no_path()`, and it goes as close as it can.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Target** | Text | none | Name of the object to go to. It follows when that moves. Scripts can use `object:go_to` instead. |
| **Speed** | Number, 0 to 1000 | 3 | Units per second. |
| **Stop Distance** | Number, 0 to 1000 | 1.5 | How close is close enough. |
| **Notice Distance** | Number, 0 to 10000 | 0 | Goes only to targets nearer than this. 0: always. |
| **Movement** | Choice: Walk / Fly | Walk | *Walk* on the ground, or *Fly*. |
| **Along W** | On or off | On | Whether it may leave its slice. Without it, a wall that is endless in your slice stops it. |
| **Turn** | On or off | On | Turns its forward side (Z) to where it goes. |
| **Radius** | Number, 0.01 to 100 | 0.4 | Half its width, for finding ways. Somewhat more than the Collider keeps it off the corners. |
| **Height** | Number, 0.02 to 100 | 1.8 | Its height, for finding ways. The middle of the object may be anywhere above the ground. |
| **Step Height** | Number, 0 to 10 | 0.4 | How high it can climb at once. |
| **Cell Size** | Number, 0.1 to 20 | 0.75 | How closely it looks. Smaller finds narrower gaps but takes longer. |

### Oscillator4D

*Scripts.* Moves its object to and fro. With a kinematic Rigidbody it carries what stands on it, such as a lift.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Offset** | vec4 | 0, 0, 0, 4 | How far away the other end is. |
| **Period** | Number, 0.1 to 600 | 6 | Seconds for the way there and back. |
| **Phase** | Number, 0 to 1 | 0 | Where on that way it begins. 0.5: at the other end. |

### Rotator4D

*Scripts.* Turns its object all the time.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Speed** | Six angles | all 0 | Degrees per second in each plane. |

### ScenePortal

*Scripts.* Loads another scene when the player touches its Collider, which should be a trigger.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Target Scene** | Scene | none | The scene to load. It has to be part of the build. |

### StartSpot

*Scripts.* Where the player appears when the scene starts, looking the way of the arrow. Another player of the scene is switched off then, and so are its other cameras. In a multiplayer game the second spot is for the second player, and so on. Each gets the prefab of their own spot. A spot without one, and players beyond the last spot, take the first that is chosen.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Player** | Prefab | none | The prefab of the player. Its middle comes to the place of the spot, and **End** moves the spot so that the player stands on the floor. |
| **Seen by Others** | Choice: Where It Is / Between W Values / Around the Player | Where It Is | At which W the other players see the one who starts here. Where It Is: at the W of the player, cut by their slice as everything is. Between W Values: only those whose own W is from `From W` to `To W`, wherever the player is along W. Around the Player: the same range, but it goes along with the W of the player. Within the range they see the whole figure; outside of it they see nothing, not even the name, and cannot touch or hit it. Players always see themselves. |
| **From W** | Number | -1 | Where that range begins. Used only if the player is not seen where it is. |
| **To W** | Number | 1 | Where that range ends. |

### ThirdPersonController

*Scripts.* A player seen from behind. The camera follows and keeps clear of walls. Missing parts are added, also a simple character.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Speed** | Number, 0 to 100 | 6 | Walking speed in units per second. |
| **Sprint** | Number, 1 to 10 | 1.8 | How many times faster running is. |
| **Jump** | Number, 0 to 100 | 6.5 | Speed upwards at the start of a jump. |
| **Step Height** | Number, 0 to 3 | 0.5 | Ledges up to this height are climbed by walking against them, also those along W, which cannot be seen. 0: none. |
| **Mouse Sensitivity** | Number, 0.01 to 2 | 0.12 | Degrees that the view turns for each pixel of mouse movement. |
| **W Per X** | Number, -10 to 10 | 0.1 | How far the player drifts along W for each unit moved along X. |
| **W Per Y** | Number, -10 to 10 | 0.1 | The same for each unit moved up or down. |
| **W Per Z** | Number, -10 to 10 | 0.1 | The same for each unit moved along Z. |
| **VR Turn Step** | Number, 0 to 90 | 30 | Degrees that one push of the VR stick turns. 0: turns smoothly. |
| **Move Along W** | On or off | On | Off: the player's keys neither move nor turn into W. |
| **Show Help** | On or off | On | Shows the controls, the W position and the score on the screen. |
| **Camera Distance** | Number, 0.5 to 100 | 5 | How far behind the character the camera is. |
| **Camera Height** | Number, -10 to 20 | 1 | Height of the point that the camera looks at, above the middle of the character. |
| **Shoulder Offset** | Number, -10 to 10 | 0 | Moves that point sideways: positive to the right. |
| **Turn Speed** | Number, 10 to 5000 | 720 | Degrees per second that the character turns towards where it walks. |
| **Face Camera** | On or off | Off | The character always looks where the camera looks. |
| **Turn Model Around** | On or off | Off | For 3D models that walk backwards. Figures with a human skeleton are recognised and need no change; others may have their front on the other side. |

### VRHand

*Scripts.* Follows a VR controller or bare hand, and picks up and throws bodies. A first person player in a headset gets two of them by itself.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Hand** | Choice: Left / Right | Right | *Left* or *Right*. |
| **Can Grab** | On or off | On | Whether it picks things up with the grip button, a fist or a pinch. |
| **Reach** | Number, 0.01 to 2 | 0.16 | How near a body must be to be picked up. |
| **Show Fingers** | On or off | On | Shows a bare hand with its fingers as the headset sees it. |

### VRRoom

*Scripts.* Makes the player's real room part of the scene: things rest on its floor and tables. The room must have been scanned with the headset.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Look** | Choice: Invisible / Hides What Is Behind / Material | Hides What Is Behind | *Invisible*. *Hides What Is Behind*: real furniture covers what is behind it. *Material*: walls and furniture get a material. |
| **Material** | Material | none | The material for that. |
| **Solid** | On or off | On | Things collide with the room. |
| **Size Along W** | Number, 0.1 to 1000 | 8 | How far the room reaches along W. |
| **Move Along W** | Number, 0 to 50 | 1.5 | Speed along W while there is no player controller. 0: not possible. |
| **Add Hands** | On or off | On | Adds two hands when the scene has none. |
| **Test Room Without Headset** | On or off | On | Shows an example room when no headset is in use. |

### NetworkObject

*Multiplayer.* Everybody in a multiplayer game sees the object at the same place. Only for objects without a parent.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Moved By** | Choice: The Host / Whoever Touches It | Whoever Touches It | *The Host*, or *Whoever Touches It* for balls and crates that players push. |

### NetworkPlayer

*Multiplayer.* On the player: how the others see it. Everybody gets a player of their own.

| Field | Value | Default | Meaning |
|---|---|---|---|
| **Shape For Others** | Mesh | none | A mesh or model. Empty: the player's own character, or a simple figure. |
| **Shape Size** | vec4 | 1, 1, 1, 1 | Size of that mesh or model. |
| **Player Color** | On or off | On | Gives every player a color of their own, instead of the color and material of the character. Without a Network Player, characters look as their prefab does. |
| **Show Name** | On or off | On | Shows the name above the player. |
| **Solid** | On or off | On | Others bump into the player. |

## Script functions

Scripts are written in Lua. `self` is the object that the script is on; `object` below stands for it or any other object. The Script panel has examples under **Reference**; a click inserts them.
The usual Lua functions and `math`, `string`, `table`, `coroutine` and `utf8` are there too. Files and the system are out of reach.

### Functions that you write

| Code | What it does |
|---|---|
| `function awake()` | Runs once, as soon as the object is there, also if the script is switched off. Every `awake` runs before the first `start`, and copies made by `scene.spawn_prefab` run it at once. |
| `function on_enable()` | Each time the script begins to run: after `awake`, and when it or its object was switched on again. |
| `function on_disable()` | Each time it stops: switched off, removed or destroyed, or the scene ends. |
| `function start()` | Runs once, before the first `update`. |
| `function update(dt)` | Runs in every frame. `dt` is the time since the last one, in seconds. |
| `function on_collision(other)` | `other` started touching this object. Both need a Collider. |
| `function on_collision_end(other)` | `other` stopped touching it. |
| `function on_trigger(other)` | The same as `on_collision` when one of the two Colliders is a trigger. Without this function `on_collision` is called for triggers as well. |
| `function on_trigger_end(other)` | `other` left the trigger. Without this function `on_collision_end` is called. |
| `function on_input(e)` | Called for every action and phase. `e` is described under [Input](#input). |
| `function on_animation_end(clip)` | An animation that plays once is over. `clip` is its name. |
| `function on_state(state, before)` | The animation states went on to `state`. Also called on the parent that moves the object. |
| `function on_arrive()` | The Navigator of this object has reached its target. |
| `function on_no_path()` | The Navigator found no way. It goes as close as it can and looks again from time to time. |
| `function on_break()` | This object has a Destructible and breaks. It is gone right afterwards. |
| `function on_joint_break()` | A Joint of this object broke. |
| `properties = { speed = 45 }` | Not a function: values that appear in the Inspector. Numbers, texts, true or false, vec4, and prefabs. Read them with `properties.speed`. |
| `properties = { bullet = prefab("Hyperball") }` | A field for a prefab: drag one onto it in the Inspector. The name in the brackets is what it starts with; `prefab()` starts empty. Use it with `scene.spawn_prefab(properties.bullet, self.position)`. |

### Vectors

| Code | What it does |
|---|---|
| `vec4(x, y, z, w)` | Four numbers; missing ones are 0. `+ -`, `*` with a number or vec4, `/` with a number. Fields `x`, `y`, `z`, `w`. |
| `v.length` | Its length. |
| `v:normalized()` | The same direction with length 1. |
| `v:dot(other)` | Dot product. |
| `v:as_up(), v:as_forward()` | The rotation of something whose top, or front, points this way: `scene.spawn_prefab("Sparks", hit.point, hit.normal:as_up())`. |

### Fields of an object

| Code | What it does |
|---|---|
| `object.name` | Its name. Can be set. |
| `object.tag` | Its tag, or an empty text. Can be set. |
| `object.layer` | The collision layer of its Collider. Can be set. Needs a Collider. |
| `object.active` | Off: the object and everything below it is gone until it is switched on again. Can be set. |
| `object.position` | Place in the world, a vec4. Set it as a whole: changing only `object.position.x` has no effect. |
| `object.local_position` | Place relative to the object above it. Can be set. |
| `object.rotation` | How it is turned in the world: six angles in degrees, `{ XY = 0, XW = 45 }`. Missing ones are 0. Can be set. |
| `object.local_rotation` | The same relative to the object above it. Can be set. |
| `object.scale` | Size along each axis, relative to the object above it. Set a vec4, or one number for all. |
| `object.right, object.up, object.forward, object.ana` | Directions of its axes in the world. `ana` is +W. Setting `up` or `forward` turns the object so that its top or its front points that way: `self.forward = target.position - self.position`. `forward` keeps it upright. |
| `object.local_right, object.local_up, object.local_forward, object.local_ana` | The same relative to the object above it. `local_up` and `local_forward` can be set. |
| `object.parent` | The object above it, or nil. Set it to put the object below another one; nil moves it to the top. It stays where it is in the world. |
| `object.velocity` | Movement in units per second. Can be set. Needs a Rigidbody. |
| `object.spin` | How fast it turns, in degrees per second for each plane of the world: `{ XZ = 90 }`. Missing ones are 0. Can be set. Needs a Rigidbody. |
| `object.grounded` | Whether it stands on something. Read only. Needs a Rigidbody. |
| `object.color` | `vec4(red, green, blue, 1)`, each from 0 to 1. Setting it changes only this object. Needs a MeshRenderer or ParticleSystem. |
| `object.material` | Name of its material. Can be set; `""` for its own look. |
| `object.mesh` | Name of its mesh or model. Can be set. Needs a MeshRenderer. |
| `object.visible` | Whether it is drawn; it still collides. Can be set. Needs a MeshRenderer. |
| `object.mine` | In multiplayer: whether this machine moves it. Always true alone. Read only. |

### Moving and changing objects

| Code | What it does |
|---|---|
| `object:set_parent(other, keep_place)` | Puts the object below `other`, or with nil at the top of the scene. It stays where it is in the world, with its rotation and size. With `keep_place` false its local position, rotation and scale stay the same instead and count from the new parent, so that it jumps there. Gives the object back. |
| `object:move(offset)` | Moves it by a vec4. Multiply by `dt` for a steady speed. |
| `object:rotate(plane, degrees)` | Turns it in the plane `"XY"`, `"XZ"`, `"YZ"`, `"XW"`, `"YW"` or `"ZW"`. |
| `object:push(impulse)` | Gives it a kick, a vec4. Heavier objects react less. Needs a Rigidbody. |
| `object:distance_to(other)` | Distance between both, in 4D. |
| `object:see_whole(from, to)` | Shows it at full size between two W values. `object:see_whole(nil)` ends that. |
| `object:destroy()` | Removes it at the end of the frame. |
| `object:exists()` | False once it was destroyed. Use it for objects that you keep in a variable. |
| `object:get(component, field)` | Reads a field: `self:get("Light", "Intensity")`. Names are those of this page; `"Enabled"` works for every component. Also reads properties of scripts and shaders. A reference to an object or component gives that object, or nil. |
| `object:set(component, field, value)` | Changes a field. For a choice, give its name as text. A reference takes an object, or nil. |
| `object:has_tag(tag)` | Whether it has that tag. Capital and small letters are the same. |
| `object:has(component)` | Whether it has that component. |
| `object:add(component)` | Adds a component. Returns its name. |
| `object:remove(component)` | Removes a component. It stops at once and is gone at the end of the frame. Returns whether there was one. |
| `object:components()` | List of the names of its components. When it has two of a kind, the second one is called `Collider 2`; that name works wherever a component is asked for. |
| `object:find_child(name)` | The first object with that name anywhere below it, or nil. |
| `object:children()` | List of the objects directly below it. |
| `object:send(function, ...)` | Calls a function by its name in all scripts of the object. |
| `object:event(name)` | An event that belongs to the object. See [Events](#events). |
| `object:touching()` | List of the objects that touch it now. Needs a Collider. |
| `object:is_touching(other)` | Whether both touch now, triggers included. Both need a Collider. |
| `object:emit(count)` | Sends out particles at once. Needs a ParticleSystem, as the next two do. |
| `object:start_particles()` | Starts its particles from the beginning. |
| `object:stop_particles()` | No new particles; the last ones live on to their end. |

### Animations and humanoids

| Code | What it does |
|---|---|
| `object:play_animation(clip, options)` | Plays an animation of the model or project. Options: `fade` in seconds, `speed`, `loop` (`true`, `false` or `"pingpong"`), `restart`. A number instead of options is the fade. Adds an Animator when it is missing. |
| `object:stop_animation(clip)` | Everything stays as it is at that moment. Without a name: all animations. |
| `object:is_playing_animation(clip)` | Whether it plays. Without a name: whether any does. |
| `object:animation_time(clip)` | Where that animation is and how long it is, in seconds, or nil if it was not started. Without a name: the newest one. |
| `object:seek_animation(clip, seconds)` | Jumps to a moment of an animation that was started with `play_animation`. It also shows that moment when the animation is stopped. Returns whether it was there. |
| `object:animations()` | List of the names of all animations that it can play. |
| `object:look(target)` | Head and neck of a humanoid turn to an object or place. Call it in `update` to follow something. nil lets go. |
| `object:reach(hand, target)` | `"Left Hand"` or `"Right Hand"` reaches for an object or place. nil lets go. |
| `object:bone(part)` | Where a part of the body is now, such as `"Head"`, or nil. |
| `object:attach(figure, bone, jump)` | Moves along with a bone of a model from now on: `sword:attach(player, "Right Hand")`. The bone is a part of the body or the name of any bone. Its body stops falling and its collider lets things through. With `false` at the end it keeps its distance instead of jumping to the bone. |
| `object:detach()` | Lets go of the bone. It stays where it is, without a parent, and falls and collides as before. Returns whether it was attached. |
| `object:animation_state()` | Name of the present animation state, or `nil`. These four also work on a parent of the object with the Animator, such as the player. |
| `object:set_animation_state(name, fade)` | Goes to this state at once, whatever the rules say. After that the ways of that state count again. |
| `object:animation_value(name)` | A value of the animation states, also the measured ones: `Speed`, `Climb`, `Speed W`, `On Ground` and `Time`. |
| `object:set_animation_value(name, value)` | Changes a value that you added to the states: a number, or `true` and `false` for a switch. A trigger needs no value; it is forgotten after 0.3 seconds if no way asks for it. |

### Sounds

| Code | What it does |
|---|---|
| `sound.play(name, options)` | Plays a sound and returns it. Options: `volume`, `pitch`, `loop`, `fade` in seconds, `group` (`"effects"`, `"music"`, `"voices"` or `"interface"`), `at` (a place or object), `near`, `far`, `muffling`, `walls`. Without `at` it is the same in both ears. |
| `sound.stop_all(fade)` | Stops all sounds of the scene. |
| `sound.volume(value)` | Sets the volume of everything. Returns what it is now. |
| `sound.volume(group, value)` | Sets the volume of one group: `"effects"`, `"music"`, `"voices"` or `"interface"`. Returns what it is now. |
| `sound.list()` | List of the names of all sounds. |
| `object:play_sound(name, options)` | Plays a sound that moves with the object. Without a name: the one of its AudioSource. Options as above, without `at`. |
| `object:stop_sound(fade)` | Stops all sounds of the object. |
| `playing:stop(fade)` | Stops a sound that `play` returned. |
| `playing:is_playing()` | Whether it still plays. |
| `playing.volume, playing.pitch, playing.position, playing.group, playing.walls` | Can be read and changed while it plays. |
| `playing.time` | Where it is, in seconds. Read only. |

### Input

| Code | What it does |
|---|---|
| `input.down(name)` | True while an action or key is held. |
| `input.pressed(name)` | True only in the frame in which it begins. |
| `input.value(action)` | Returns two numbers. The first is -1 to 1 for keys and sticks, so multiply it by `dt`. The second is how far mouse and wheel went in this frame. |
| `input.on(action, phase, function)` | Calls the function with `e` in the phase `"start"`, `"progress"`, `"complete"` or `"cancel"`. Returns a connection. |
| `input.on(action, { start = f, cancel = g })` | The same for several phases at once. Returns a table with a connection for each. |
| `input.mouse()` | Mouse movement in this frame: two numbers, in pixels. |
| `input.label(action)` | What to press, as text for the screen. It fits the device used last. |
| `input.bindings(action)` | List of its bindings as texts. |
| `input.bind(action, list)` | Changes them: `{ "E", "-Q", "Shift+Wheel", "PadRightX*0.5" }`. A minus goes the other way, `Shift+` counts only while Shift is held, `*0.5` is half as strong. Built games remember it. |
| `input.any(also_axes)` | The key or button that was just pressed, or nil. `input.any(true)` also reports wheel and sticks. |
| `input.w_mode(mode, step)` | How players move along W: `"glide"`, `"steps"` or `"off"`, and how far a step goes. Returns both. |

`e` has `action`, `phase`, `value` (0 to 1 for a trigger, -1 to 1 for a stick), `time` in seconds, `progress` (0 to 1 of the Hold time), `device` (`keyboard`, `mouse`, `gamepad` or `vr`) and, for gamepads, `controller` (`Xbox`, `PlayStation`, `Switch` or `other`).

Actions: `Move Right`, `Move Forward`, `Move W`, `Look Right`, `Look Up`, `Turn Into W`, `Jump`, `Run`, `Throw`, `Straighten`, and those added in Window > Input.

Keys: `A`, `B`, `C`, `D`, `E`, `F`, `G`, `H`, `I`, `J`, `K`, `L`, `M`, `N`, `O`, `P`, `Q`, `R`, `S`, `T`, `U`, `V`, `W`, `X`, `Y`, `Z`, `0`, `1`, `2`, `3`, `4`, `5`, `6`, `7`, `8`, `9`, `F1`, `F2`, `F3`, `F4`, `F5`, `F6`, `F7`, `F8`, `F9`, `F10`, `F11`, `F12`, `Space`, `Shift`, `Ctrl`, `Alt`, `Enter`, `Tab`, `Backspace`, `Insert`, `Delete`, `Home`, `End`, `PageUp`, `PageDown`, `Up`, `Down`, `Left`, `Right`, `Comma`, `Period`, `MouseLeft`, `MouseRight`, `MouseMiddle`, `MouseBack`, `MouseForward`, `WheelUp`, `WheelDown`, `PadA`, `PadB`, `PadX`, `PadY`, `PadLB`, `PadRB`, `PadLT`, `PadRT`, `PadBack`, `PadStart`, `PadLS`, `PadRS`, `PadUp`, `PadDown`, `PadLeft`, `PadRight`, `VRA`, `VRB`, `VRX`, `VRY`, `VRLeftStick`, `VRRightStick`, `VRLeftTrigger`, `VRRightTrigger`, `VRLeftGrip`, `VRRightGrip`.

Sticks and wheels, for `input.bind`: `MouseX`, `MouseY`, `Wheel`, `PadLeftX`, `PadLeftY`, `PadRightX`, `PadRightY`, `PadLeftTrigger`, `PadRightTrigger`, `VRLeftX`, `VRLeftY`, `VRRightX`, `VRRightY`.

Letters go by position on the keyboard: `W` is the key labelled Z on AZERTY.

### Scene

| Code | What it does |
|---|---|
| `scene.find(name)` | The first object with that name, or nil. |
| `scene.find_all(name)` | List of all objects with that name. |
| `scene.find_with_tag(tag)` | The first object with that tag, or nil. An active one goes before one that is switched off. |
| `scene.find_all_with_tag(tag)` | List of all objects with that tag. |
| `scene.find_with_component(type)` | The first object with that component, such as `"Rigidbody"`, or nil. An active one goes before one that is switched off. |
| `scene.find_all_with_component(type)` | List of all objects with that component. Capital and small letters are the same. |
| `main_camera` | The object whose Camera shows the game, in every script: `main_camera.forward`. It is the one with the tag `MainCamera`, or without that the first active Camera; nil if there is none. |
| `scene.spawn{ mesh = "24-Cell", position = vec4(0, 5, 0, 0) }` | Creates an object and returns it. Also: `name`, `scale`, `color`, `material`, `script`, `solid` (adds a Collider), `physics` (adds Collider and Rigidbody). Without `mesh` it is a Tesseract. |
| `scene.spawn_prefab(prefab, position, rotation)` | Creates a copy and returns it. `prefab` is the name of a prefab, or an object: then the copy is like that object is now, with everything below it, and is switched on. `rotation` can be left out; it is six angles like `{ XZ = 90 }`, or an object that is turned the same way. |
| `scene.load(name)` | Switches to another scene. It has to be part of the build. |
| `scene.name()` | Name of the scene. |
| `scene.time()` | Seconds since the scene started. |
| `scene.get(setting)` | Reads one of the [Scene settings](#scene-settings): `scene.get("Gravity")`. |
| `scene.set(setting, value)` | Changes one until the scene ends: `scene.set("Fog Density", 0.05)`, `scene.set("Passthrough", true)`. |
| `scene.label(text, at, color)` | Shows a text at an object or place for this frame, also with the way there when it is elsewhere along W. Call it in `update`. White without a color. |

### Physics

| Code | What it does |
|---|---|
| `physics.raycast(from, direction, distance, options)` | The first thing along a line, or nil: a table with `object`, `point`, `normal` and `distance`. The distance is 1000 if left out. Options: `ignore` (an object or a list, with everything below them), `triggers`, `radius` for a ball instead of a point. |
| `physics.raycast_all(from, direction, distance, options)` | List of everything along the line, nearest first. |
| `physics.overlap_sphere(center, radius, options)` | List of the objects inside or touching a hypersphere. Options: `ignore`, `triggers`. |
| `physics.overlap_box(center, size, options)` | The same for a box, given by its edge lengths. Also `rotation = { XW = 45 }`. |
| `physics.path(from, to, options)` | Finds a way between two objects or places: a list of places from start to end, and whether it leads all the way. Options: `radius`, `height`, `step`, `cell`, `fly`, `along_w`, `ignore`. |
| `physics.layers_collide(a, b, on)` | Whether two collision layers collide with each other. With `on`, changes that until the game ends. |
| `object:shatter(place, force)` | Breaks an object with a Destructible now. The pieces fly away from `place`, or from its middle, with `force` or its own Force. |
| `object:carve(place, direction, size)` | Makes a hole in an object with a Carvable. With `direction`, such as that of a shot, it is made where the line through `place` first meets what is left of the surface. Without, around `place`. `size`: how wide, or its own Hole Size. |
| `object:damage(amount, place)` | Takes away health of a Destructible and returns what is left. At 0 it breaks, from `place` if you give one. |
| `object:go_to(place)` | Sends an object with a Navigator to a place, or after another object. |
| `object:stop_going()` | It stays where it is until the next `go_to`. |
| `object:is_going()` | Whether it is on its way. |

### Gizmos

| Code | What it does |
|---|---|
| `gizmos.raycast(from, direction, distance, options, seconds)` | The same as `physics.raycast`, and shows it in the editor: green up to what was hit, with a cross and the direction of the surface, or red if nothing was. Lines stay for `seconds`, or for one frame if that is left out. Finished games show no gizmos. |
| `gizmos.line(from, to, color, seconds)` | A line between two places. The color is a vec4 and yellow if left out. |
| `gizmos.ray(from, direction, color, seconds)` | An arrow, as long as the direction. |
| `gizmos.point(place, color, seconds)` | A small cross. |
| `gizmos.sphere(center, radius, color, seconds)` | The outline of a ball. |
| `gizmos.clear()` | Takes all of them away, also those that would stay for a while. |

### Events

| Code | What it does |
|---|---|
| `event(name)` | An event that every script of the scene reaches by its name. Without a name: a new one, to pass around in variables. |
| `e:connect(function)` | Calls the function each time the event fires, until this script's object is gone. Returns a connection. |
| `e:once(function)` | The same for the first time only. |
| `e:fire(...)` | Calls all connected functions with these values. `e(...)` does the same. Returns how many ran. |
| `e.name, e.listeners` | Its name, and how many functions are connected. |
| `connection:disconnect()` | Stops listening. |

### Game

| Code | What it does |
|---|---|
| `game.score` | The score. Any other name works too, for numbers: `game.keys = 2`. Kept when the scene changes. |
| `hud(text)` | Shows a line of text on the screen for this frame. Call it in `update`. |
| `after(seconds, function)` | Calls a function once, later. |
| `ui.is_open()` | True while there is something to click. Actions such as `Jump` are off then, single keys such as `Tab` are not. |
| `ui.is_pointing()` | True while the player points at something to click on a UICanvas. A click is for that then: `if input.pressed("MouseLeft") and not ui.is_pointing() then shoot() end`. |
| `ui.focus(object)` | Chooses a button for those who use keys or a gamepad. |
| `log(...)` | Writes to the Console. `print(...)` does the same. |

### Materials

| Code | What it does |
|---|---|
| `materials.set(name, field, value)` | Changes a material for all objects that use it: `materials.set("Lava", "Emission", 5)`. The fields are those of [Look of a surface](#look-of-a-surface) and the properties of its shader. It lasts until the game ends; the file stays as it is. |
| `materials.get(name, field)` | Reads a field. |
| `materials.list()` | List of the names of all materials. |

### Program and time

| Code | What it does |
|---|---|
| `app.quit()` | Ends the game after this frame. In the editor it stops playing, and a page shows its start again. |
| `app.pause(on)` | Everything stands still until `app.pause(false)`: bodies, animations, particles, players, timers and sounds. Scripts and the interface go on, with `dt` 0, so a script can end the pause. Returns whether the game is paused. A game with others never pauses. |
| `app.speed(factor)` | Slow motion or fast forward: 0.5 is half as fast, 1 is normal, 10 the most. Sounds keep their speed. Returns what it is now. Loading a scene goes back to 1 and ends a pause. |
| `app.time()` | Seconds since the scene started, also while the game is paused or slowed down. For menus that move. |
| `app.fullscreen(on)` | Fills the whole screen or goes back to a window. Returns whether it does. Only in built games for Windows and the web; browsers allow it only right after a click or key. |
| `app.size(width, height)` | Size of the picture in pixels: two numbers. With numbers it changes the window of a built game for Windows, which leaves fullscreen. |

### Saved games

| Code | What it does |
|---|---|
| `saves.write(name, value)` | Keeps a value after the game is closed: a number, text, true or false, vec4, or a table with those. `saves.write("Slot 1", { level = scene.name(), place = self.position })`. Replaces the old one. Returns true, or false and the reason. |
| `saves.read(name)` | That value, or nil if there is none. When the file is damaged: nil and the reason. |
| `saves.list()` | List of the names of all saved games. |
| `saves.delete(name)` | Deletes one. Returns whether there was one. |

### Results

| Code | What it does |
|---|---|
| `results.new(name)` | Name for a new file, with date and time added. The name ends in `.csv`, `.txt` or `.json`. |
| `results.add(file, line)` | Writes one line. Returns true, or false and the reason. |
| `results.folder()` | Folder in which the files are. |

### Multiplayer

| Code | What it does |
|---|---|
| `net.is_active()` | Whether this is a game with others. |
| `net.is_host()` | True on the machine that hosts, and when playing alone. |
| `net.host(port, name)` | Lets others join. Returns true, or false and the reason. The port is 7777 if left out. |
| `net.join(address, name)` | Joins a game: `net.join("192.168.1.5")`. Returns true, or false and the reason. |
| `net.leave()` | Ends that. |
| `net.state()` | `"alone"`, `"hosting"`, `"joining"`, `"joined"` or `"failed"`, and the reason if there is one. |
| `net.me()` | Your number as a player. 1 when alone. |
| `net.players()` | List of everyone: `id`, `name`, `ping` in seconds, `object`. |
| `net.player(id)` | The object of a player. Without a number: your own. |
| `net.send(name, ...)` | Sends a message to everyone, yourself included. Numbers, texts, true or false, vec4, tables and shared objects can go along. |
| `net.send_to(id, name, ...)` | Sends it to one player. |
| `net.on(name, function)` | Calls `function(from, ...)` when such a message arrives. `from` is the number of the sender. Returns a connection. |
| `net.set(name, value)` | A value that everyone has, also those who join later. nil removes it. |
| `net.get(name, default)` | That value, or the default if there is none. |
| `net.on_change(name, function)` | Calls `function(value)` when it changes. Returns a connection. |
| `net.share(object)` | Gives an object made by a script to everyone. Do it on one machine only. Not for objects with a parent. |
| `net.take(object)` | Makes this machine the one that moves it. Returns whether that worked. |
| `net.owner(object)` | Number of the player whose machine moves it. |
| `event("player_joined"), event("player_left")` | Fire with the number of the player. |

### VR

| Code | What it does |
|---|---|
| `vr.is_active()` | Whether the game is shown in a headset. |
| `vr.head()` | Place, forward and up of the head: three vec4. nil when it is not tracked. |
| `vr.hand(hand)` | The same for `"left"` or `"right"`. Without a name: right, in all functions with a hand. |
| `vr.aim(hand)` | The same, held for pointing at things. |
| `vr.trigger(hand)` | How far the trigger is pressed, 0 to 1. |
| `vr.grip(hand)` | How far the grip button is pressed, 0 to 1. |
| `vr.stick(hand)` | Where the stick points: two numbers, -1 to 1. |
| `vr.button(name)` | True while held: `a`, `b`, `x`, `y`, `left_stick`, `right_stick`, `menu`. |
| `vr.vibrate(hand, strength, seconds)` | Shakes a controller. Strength 0 to 1; 0.5 for 0.1 seconds if left out. |
| `vr.is_bare(hand)` | Whether the headset sees this hand without a controller. |
| `vr.pinch(hand, finger)` | How firmly the thumb touches `index`, `middle`, `ring` or `little`, 0 to 1. With a controller, `index` is the trigger. |
| `vr.finger(hand, part)` | Place, forward and up of `thumb`, `index`, `middle`, `ring`, `little`, `palm` or `wrist` of a bare hand, or nil. |
| `vr.passthrough()` | Whether the player sees their real room behind the scene. |
| `vr.room()` | List of what the scan of the real room contains: `label`, `position`, `size`. Empty without a scan. |
| `vr.scan_room()` | Asks the player to scan the room. |

### Names of meshes

For `object.mesh` and `scene.spawn`: `Tesseract`, `Hypersphere`, `Spherinder`, `Cubinder`, `Duocylinder`, `Duoprism 3x6`, `Hypercone`, `Spheritorus`, `Tiger`, `5-Cell`, `16-Cell`, `24-Cell`, `120-Cell`, `600-Cell`, `Terrain`, and the models of the project.
