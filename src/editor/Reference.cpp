// Writes docs/Reference.md. Names, values, defaults and limits of the fields come from the components themselves; what they mean
// is written here. The self test fails when a component, field or script function has no explanation, or the file is out of date.
#include "Reference.h"
#include "../engine/Actions.h"
#include "../engine/Components.h"
#include "../engine/Mesh4D.h"
#include "../engine/Script.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace {
struct Help { const char* type; const char* field; const char* text; };      // an empty field: about the component itself
const Help kHelp[] = {
    { "Object", "Position", "Where it is, relative to the object above it." },
    { "Object", "Rotation", "Six angles in degrees, one for each plane: XY, XZ, YZ, XW, YW, ZW. The last three turn it into the fourth dimension." },
    { "Object", "Scale", "Size along each axis." },
    { "Object", "Tag", "What kind of thing it is, such as `Enemy`. Scripts find all objects with a tag. The Camera of the object with the tag `MainCamera` shows the game." },
    { "Object", "Seen Whole", "Between two W values the object and everything below it is shown and touched at full size, instead of being cut by the slice." },

    { "Scene", "Sky Top", "Color of the sky above." },
    { "Scene", "Sky Horizon", "Color of the sky at the horizon." },
    { "Scene", "Ground", "Color below the horizon, and of the light that comes from there." },
    { "Scene", "Ambient", "Strength of the light that reaches everything, shadows too." },
    { "Scene", "Fog Density", "How quickly distant things fade into the sky. 0: no fog." },
    { "Scene", "Gravity", "Acceleration of falling bodies along each axis, W included." },
    { "Scene", "Passthrough", "In a headset: shows the real room in place of the sky." },
    { "Scene", "Limit W", "Players and all bodies with a moving Rigidbody stay between Lowest W and Highest W. The W ruler shows both as lines that can be dragged." },
    { "Scene", "Lowest W", "With Limit W: no further in the kata direction than this. What counts is the middle of an object." },
    { "Scene", "Highest W", "With Limit W: no further in the ana direction than this." },

    { "Look", "Color", "Color of the surface. A texture is multiplied by it, so use white to see an image as it is." },
    { "Look", "Texture", "An image of the project." },
    { "Look", "Normal Map", "An image that makes the surface look bumpy." },
    { "Look", "Normal Strength", "How strong the bumps are. 0: none." },
    { "Look", "Mapping", "*Fit Object*: the image spans the whole object. *World Size*: it keeps its size in units, however large the object is." },
    { "Look", "Texture Size", "Size of one repeat of the image: in whole objects with *Fit Object*, in units with *World Size*." },
    { "Look", "Texture Offset", "Moves the image along the axes of the object." },
    { "Look", "Pixelated", "Shows hard pixels instead of smoothing the image." },
    { "Look", "Pattern", "Covers the surface with squares or lines, which continue along W." },
    { "Look", "Pattern Color", "The second color of the pattern." },
    { "Look", "Pattern Size", "Size of one square of the pattern." },
    { "Look", "Roughness", "Low values give small, sharp highlights, high values wide and soft ones." },
    { "Look", "Specular", "Strength of the highlights." },
    { "Look", "Emissive", "Color of the light that the surface gives off itself." },
    { "Look", "Emission", "Strength of that light. 0: none. It does not light other objects." },
    { "Look", "Shader", "A material shader of the project, which computes the look. Its properties appear below it." },
    { "Look", "Blend", "*Opaque*. *Cutout*: parts with less than half opacity are missing. *Transparent*: what is behind shines through. *Additive*: it brightens what is behind, for fire and glows." },
    { "Look", "Opacity", "1: solid, 0: invisible. Without effect while Blend is *Opaque*." },
    { "Look", "Depth", "*Normal*. *Always On Top*: seen through everything. *Only Behind Others*: seen only where something is in front of it. *Invisible, Hides Others*: not seen, but it hides what is behind." },
    { "Look", "Stencil", "*Write* marks the pixels where the object is seen, *Write Invisibly* does so without showing it. *Show Inside* draws the object only on marked pixels, *Show Outside* only on the others." },
    { "Look", "Stencil Value", "The number that is written or compared." },
    { "Look", "Render Order", "Lower numbers are drawn earlier." },

    { "MeshRenderer", "", "Shows a 4D shape or 3D model. Without a material it has a look of its own; see [Look of a surface](#look-of-a-surface)." },
    { "MeshRenderer", "Mesh", "The shape: a built-in one, a model of the project, or `Terrain/` and the name of a terrain that was made with the brushes." },
    { "MeshRenderer", "Material", "A material of the project, shared by all objects that use it. Empty: the look set here." },
    { "MeshRenderer", "Cast Shadow", "Whether it throws shadows." },
    { "MeshRenderer", "Outline", "Shows faint lines of the object while it is off the slice. How near it must be is set in the Camera." },
    { "Camera", "", "What the player sees. The first active camera of the scene is used. It is also where the player hears from." },
    { "Camera", "Field Of View", "Height of the view in degrees." },
    { "Camera", "Near", "Things closer than this are not drawn." },
    { "Camera", "Far", "Things further away than this are not drawn." },
    { "Camera", "Ghost Opacity", "How visible the outlines of objects off the slice are. 0: none." },
    { "Camera", "Ghost Range", "How far away along W an object still shows its outline." },
    { "Light", "", "Lights the scene. A directional light shines along the object's downward axis (-Y), everywhere alike, as the sun does. A point light shines from its place in all directions, along W too." },
    { "Light", "Type", "*Directional* or *Point*." },
    { "Light", "Color", "Color of the light." },
    { "Light", "Intensity", "Strength of the light." },
    { "Light", "Range", "A point light ends at this distance. Without effect on a directional light." },
    { "FullscreenEffect", "", "Runs a fullscreen shader over the finished image. Several run one after another." },
    { "FullscreenEffect", "Shader", "A fullscreen shader of the project. Its properties appear below it." },
    { "ParticleSystem", "", "Many small moving things, such as sparks, smoke or snow. The Particles panel has presets and curves. Without a material it has a look of its own; see [Look of a surface](#look-of-a-surface)." },
    { "ParticleSystem", "Play On Start", "Begins with the game. Off: a script starts it with `start_particles`." },
    { "ParticleSystem", "Looping", "Goes on without end." },
    { "ParticleSystem", "Prewarm", "With Looping: begins as if it had been running for a while." },
    { "ParticleSystem", "Duration", "Without Looping: for how many seconds particles appear." },
    { "ParticleSystem", "Destroy When Finished", "Without Looping: removes the object when the last particle is gone." },
    { "ParticleSystem", "Rate", "New particles per second." },
    { "ParticleSystem", "Burst", "Particles that appear at once at the beginning." },
    { "ParticleSystem", "Max Particles", "No more than this many exist at a time." },
    { "ParticleSystem", "Lifetime", "Seconds that a particle lives." },
    { "ParticleSystem", "Lifetime Variation", "How much that differs between particles: 0.3 means up to 30% more or less." },
    { "ParticleSystem", "Emit From", "Where they appear: the object's middle, inside a ball, on the surface of a ball, or inside a box." },
    { "ParticleSystem", "Area Size", "Size of that ball or box along each axis." },
    { "ParticleSystem", "Direction", "Where they fly to, in the axes of the object." },
    { "ParticleSystem", "Spread", "How far they may fly off that direction, in degrees. 180: every way." },
    { "ParticleSystem", "Spread In W", "How much of that spread goes along W. 0: none." },
    { "ParticleSystem", "Speed", "Units per second at the beginning." },
    { "ParticleSystem", "Speed Variation", "How much that differs between particles." },
    { "ParticleSystem", "Gravity Scale", "How strongly the gravity of the scene pulls them. 0: not at all. Negative: they rise." },
    { "ParticleSystem", "Drag", "How quickly the air slows them down." },
    { "ParticleSystem", "Turbulence", "Strength of a swirling flow that carries them." },
    { "ParticleSystem", "Follow Object", "They move and turn with the object, instead of staying behind." },
    { "ParticleSystem", "Look", "*Sprite*: soft round spots that face the camera. *4D Mesh*: a shape." },
    { "ParticleSystem", "Mesh", "The shape for *4D Mesh*." },
    { "ParticleSystem", "Particle Size", "Size of a particle." },
    { "ParticleSystem", "Size Variation", "How much that differs between particles." },
    { "ParticleSystem", "Size Over Life", "A curve that the size is multiplied by. As text: `time:size` pairs with the time from 0 to 1." },
    { "ParticleSystem", "Color Over Life", "Colors that the look is multiplied by. As text: `time:red,green,blue,opacity`." },
    { "ParticleSystem", "Softness", "*Sprite* only. 0: a sharp disc, 1: fades out towards its rim." },
    { "ParticleSystem", "Visible Along W", "*Sprite* only. How far a particle reaches along W; it shrinks towards both ends." },
    { "ParticleSystem", "Stretch", "*Sprite* only. Makes fast particles long, like sparks." },
    { "ParticleSystem", "Lit", "*Sprite* only. The lights of the scene shine on them." },
    { "ParticleSystem", "Spin", "Degrees per second, half of them the other way." },
    { "ParticleSystem", "Material", "A material of the project. Empty: the look set here." },

    { "Collider", "", "Makes an object solid. Without a Rigidbody it stands still." },
    { "Collider", "Shape", "*Hyperbox*, *Hypersphere*, *Terrain* (the ground mesh or one shaped with the brushes, which never moves), *Convex*: the shape of the object's mesh, or *Plane*: without an end in every direction, along W too. Everything below the plane is solid; turn the object to tilt it or to make a wall. It is not pushed and does not fall. Models may consist of several convex pieces." },
    { "Collider", "Center", "Where its middle is, seen from the object and along its axes, multiplied by its scale. An object with a Rigidbody also has its weight there. Not for *Terrain*. The outline in the Scene view shows where it is." },
    { "Collider", "Size", "Multiplied by the scale of the object. For *Hyperbox* and *Convex*." },
    { "Collider", "Radius", "For *Hypersphere*. Multiplied by the largest scale." },
    { "Collider", "Friction", "0: slides like ice. Both objects count; if one has 0, there is none." },
    { "Collider", "Bounciness", "0: stays down, 1: bounces back as fast as it came. The higher value of both objects counts." },
    { "Collider", "Is Trigger", "Things pass through it, but scripts notice the contact." },
    { "Collider", "Layer", "The group it belongs to, with a name of your choice, like `Enemy`. Nothing chosen means `Default`." },
    { "Collider", "Passes Through", "Groups that it does not collide with, with commas between them. One of the two colliders is enough." },
    { "Rigidbody", "", "Lets an object fall, move and turn by physics. With a Collider it also collides; without one, or while that is switched off, it goes through everything, the floor included." },
    { "Rigidbody", "Mass", "Heavier objects are harder to push." },
    { "Rigidbody", "Linear Damping", "How quickly movement dies down by itself." },
    { "Rigidbody", "Angular Damping", "How quickly turning dies down by itself." },
    { "Rigidbody", "Gravity Scale", "0: floats, 1: falls normally, negative: rises." },
    { "Rigidbody", "Kinematic", "Physics does not move it. Scripts and animations do, and it pushes and carries others." },
    { "Rigidbody", "Freeze Rotation", "Never turns through collisions." },
    { "Rigidbody", "Start Velocity", "Movement at the beginning, in units per second." },
    { "Rigidbody", "Start Spin", "Turning at the beginning, in degrees per second for each plane." },
    { "Joint", "", "Holds its object to another one, or to a place in the scene. At least one of the two needs a Rigidbody. The game starts with everything where you placed it. When it breaks, it is removed and scripts on the object get `on_joint_break()`." },
    { "Joint", "Kind", "*Hinge*: turns in one plane, like a door. *Ball*: turns in every direction. *Slider*: moves along one axis. *Fixed*: does not move at all. *Rope*: not further away than its length. *Spring*: pulls and pushes back to its length." },
    { "Joint", "Connected To", "Name of the other object. If several have it, the closest one in the Hierarchy counts, so copies of a group find their own parts. Empty: a place in the scene. Do not put the object below the one it is held to." },
    { "Joint", "Anchor", "Where it is held, relative to this object. 0.5 is the side of a box, whatever its scale." },
    { "Joint", "Anchor There", "For *Rope* and *Spring*: where on the other object. Without another object: the place in the scene." },
    { "Joint", "Plane", "For *Hinge*: the plane in which it turns, seen from this object. A normal door turns in *XZ*, one through W in *XW* or *ZW*." },
    { "Joint", "Axis", "For *Slider*: the axis of this object along which it moves." },
    { "Joint", "Min", "How far it can go back from where it starts, in degrees for a hinge and in units for a slider. The same as Max: no limit." },
    { "Joint", "Max", "How far it can go forward. A hinge stays between -180 and 180." },
    { "Joint", "Motor Speed", "How fast a motor turns or moves it, in degrees or units per second. Negative goes back." },
    { "Joint", "Motor Force", "How strong the motor is. 0: there is none." },
    { "Joint", "Length", "For *Rope* and *Spring*. 0: as far as the two ends are apart at the beginning." },
    { "Joint", "Thickness", "Draws a rope or spring this thick. 0: invisible." },
    { "Joint", "Color", "Of the drawn rope." },
    { "Joint", "Stiffness", "For *Spring*: how strongly it pulls. A weight stretches it by 9.8 * mass / stiffness." },
    { "Joint", "Damping", "For *Spring*: how quickly it stops swinging." },
    { "Joint", "Break Force", "It breaks when more than this pulls on it. 0: never. A weight of mass 1 pulls with 9.8." },
    { "Joint", "Collide", "Whether the two objects still collide with each other." },

    { "Animator", "", "Plays animations on its object and everything below it. A model clip and an object clip can run at once." },
    { "Animator", "States", "Animation states made in Window > Animation States. They choose what plays: standing, walking, falling... The clips and Repeat below are then not used. Values such as Speed and On Ground come from the nearest object upwards that has a Rigidbody or a Navigator." },
    { "Animator", "Model Clip", "A movement that came with the 3D model, or one of a humanoid." },
    { "Animator", "Object Clip", "An animation made in the Animation panel." },
    { "Animator", "Repeat", "*Once*, *Loop*, or *Ping-Pong* for forwards and backwards in turn." },
    { "Animator", "Speed", "1: as it was made. Negative: backwards." },
    { "Animator", "Fade", "Seconds to change over from one animation to the next." },
    { "Animator", "W Delay", "The far end of the model along W moves this many seconds later." },
    { "Animator", "Relative Position", "The path of an object clip starts where the object is." },
    { "Animator", "Walk In Place", "Leaves out the way that a humanoid's clip travels." },
    { "Animator", "Play On Start", "Begins with the game. Off: a script starts it with `play`." },
    { "Humanoid", "", "The figure stands, walks, runs and jumps by itself as its object moves. The model on this object must be a humanoid." },
    { "Humanoid", "Move By Itself", "Off: only the Animator and scripts move it. Look At and the hands still work." },
    { "Humanoid", "Standing", "Movement while it stands." },
    { "Humanoid", "Walking", "Movement while it walks. Its speed fits the speed of the object." },
    { "Humanoid", "Running", "Movement while it runs." },
    { "Humanoid", "In The Air", "Movement while there is no ground below it." },
    { "Humanoid", "Runs From", "Speed in units per second from which it runs." },
    { "Humanoid", "Look At", "Name of an object that head and neck turn to." },
    { "Humanoid", "Left Hand On", "Name of an object that the left hand reaches for." },
    { "Humanoid", "Right Hand On", "Name of an object that the right hand reaches for." },
    { "Humanoid", "Follow", "How far they follow. 1: completely." },
    { "UI", "Anchor", "Which place of the screen, or of the UI object above it, it keeps to. Its own matching side is put there." },
    { "UI", "X", "Distance from there to the right. The screen is always 1080 high, whatever its size in pixels." },
    { "UI", "Y", "Distance from there downwards. Negative values go up, which the lower anchors need." },
    { "UI", "Width", "0: as wide as the screen or the UI object above it, with X as margin." },
    { "UI", "Height", "0: as high as the screen or the UI object above it, with Y as margin." },
    { "UI", "Opacity", "1: solid, 0: invisible. What is below it in the Hierarchy stays visible." },
    { "UI", "At Object", "Puts it where its object is in the scene, in place of the anchor, for example a bar above an enemy. It fades as the object leaves along W. Not shown in a headset." },
    { "UI", "Text", "`{lives}` shows the game's value `lives`, `{time:1}` one with 1 decimal, `\\n` starts a new line." },
    { "UI", "Font Size", "Height of a line." },
    { "UI", "Color", "Its main color." },
    { "UI", "Event", "Fired when it is used; scripts listen with `event(\"name\"):connect(function)`. Scripts on the same object can have a function `on_click()`, or `on_change(value)` for sliders and switches, instead." },
    { "UICanvas", "", "A surface in the scene for signs, screens and menus that float in the world. The interface below it in the Hierarchy is shown on it. The player points at it with the middle of the screen or with a VR controller, and can walk meanwhile." },
    { "UICanvas", "Width", "How wide it is, in units of the interface." },
    { "UICanvas", "Height", "How high it is, in units of the interface." },
    { "UICanvas", "Units Per Meter", "How many of these units are one meter. Fewer make it larger in the scene. The scale of the object counts too." },
    { "UICanvas", "Opacity", "How solid it looks, from 0 to 1." },
    { "UICanvas", "Face Player", "It turns to whoever looks at it, for name tags and hints." },
    { "UICanvas", "On Top", "It is also seen and clicked through walls." },
    { "UICanvas", "Clickable", "Whether its buttons, sliders and switches react." },
    { "UICanvas", "Reach", "From how far away it can be clicked." },
    { "UICanvas", "Visible Along W", "How far along W it can still be seen. It fades in the second half of that distance." },
    { "UIPanel", "", "A colored area, for windows and frames. Objects below it in the Hierarchy are placed inside of it. See [Interface](../README.md#menus-and-other-interface)." },
    { "UIPanel", "Rounding", "How round its corners are." },
    { "UIText", "", "Text on the screen. Long lines are broken at its width." },
    { "UIText", "Align", "Where each line is within the width." },
    { "UIText", "Shadow", "A dark copy behind it, so that it can be read on every background." },
    { "UIImage", "", "An image of the project on the screen." },
    { "UIImage", "Texture", "The image. PNG files may be transparent." },
    { "UIImage", "Color", "The image is multiplied by it. White: as it is." },
    { "UIImage", "Keep Shape", "Fits the image into its area without distorting it." },
    { "UIBar", "", "A bar that is more or less full, for health, energy or progress." },
    { "UIBar", "Game Value", "Name of the value it shows: `health` for `game.health` in scripts. Empty: Amount." },
    { "UIBar", "Amount", "How much there is, without a Game Value or before it is set." },
    { "UIBar", "Max", "The amount at which it is full." },
    { "UIBar", "Background", "Color of the empty part." },
    { "UIBar", "Upright", "Fills from the bottom to the top." },
    { "UIButton", "", "Something to click. While a button, slider or switch is visible, the player stands still and a pointer appears. Arrow keys and Enter, gamepads and VR sticks work too." },
    { "UIButton", "Open Scene", "A scene to go to. It is part of builds then." },
    { "UIButton", "Text Color", "Color of the text." },
    { "UISlider", "", "Changes a number. The one named `volume` is the loudness of the game, without any script, and `music_volume`, `effects_volume`, `voices_volume` and `interface_volume` those of the groups of sounds." },
    { "UISlider", "Game Value", "Name of the value it changes: `volume` for `game.volume` in scripts." },
    { "UISlider", "Start", "The value at the beginning, unless a script has set one." },
    { "UISlider", "Min", "The value at its left end." },
    { "UISlider", "Max", "The value at its right end." },
    { "UIToggle", "", "A switch that is on or off." },
    { "UIToggle", "Game Value", "Name of the value it changes: 1 for on, 0 for off." },
    { "UIToggle", "Start", "Whether it is on at the beginning." },
    { "UIRadar", "", "A map of what is near the player along W: kata on the left, ana on the right, ahead at the top. The line in the middle is the slice you see; what touches it has a white edge. Each thing is as wide as it reaches along W, so gaps in a wall show where to pass. It shows objects with a Collider." },
    { "UIRadar", "Range W", "How far it shows along W." },
    { "UIRadar", "Range Ahead", "How far it shows ahead and behind." },
    { "UIRadar", "Range Sides", "Things further away than this to the left, right, up or down are left out, and paler the further they are." },
    { "UIRadar", "Only Layers", "Shows only colliders on these layers, with commas between them. Empty: all." },
    { "UIRadar", "Names", "Writes the names of the objects next to them." },
    { "BoneAttachment", "", "Moves its object along with a bone of the model above it, such as a hat or a tool. Dragging an object onto a bone in the Hierarchy adds it." },
    { "BoneAttachment", "Bone", "Part of a humanoid's body." },
    { "BoneAttachment", "Other Bone", "Name of any bone, for models that are no humanoids. It goes before Bone." },
    { "AudioSource", "", "Plays a sound at its object." },
    { "AudioSource", "Sound", "A sound of the project." },
    { "AudioSource", "Group", "Each group has a volume of its own, for the settings of a game." },
    { "AudioSource", "Volume", "1: as recorded." },
    { "AudioSource", "Pitch", "2: an octave higher and twice as fast." },
    { "AudioSource", "Loop", "Repeats without end." },
    { "AudioSource", "Play On Start", "Begins with the game." },
    { "AudioSource", "Play On Collision", "Plays whenever something starts touching the object." },
    { "AudioSource", "In The World", "Off: the same in both ears wherever the player is, for music." },
    { "AudioSource", "Near Distance", "Full volume up to here." },
    { "AudioSource", "Far Distance", "Silent from here on. All four directions count." },
    { "AudioSource", "W Muffling", "How dull it sounds from another W position. 0: not at all." },
    { "AudioSource", "Wall Blocking", "How much of it is kept back by solid things between it and the listener. 0: nothing, 1: all. Things that physics moves let it through." },
    { "NetworkObject", "", "Everybody in a multiplayer game sees the object at the same place. Only for objects without a parent." },
    { "NetworkObject", "Moved By", "*The Host*, or *Whoever Touches It* for balls and crates that players push." },
    { "NetworkPlayer", "", "On the player: how the others see it. Everybody gets a player of their own." },
    { "NetworkPlayer", "Shape For Others", "A mesh or model. Empty: the player's own character, or a simple figure." },
    { "NetworkPlayer", "Shape Size", "Size of that mesh or model." },
    { "NetworkPlayer", "Player Color", "Gives every player a color of their own, instead of the color and material of the character. Without a Network Player, characters look as their prefab does." },
    { "NetworkPlayer", "Show Name", "Shows the name above the player." },
    { "NetworkPlayer", "Solid", "Others bump into the player." },

    { "LuaScript", "", "Runs a script on its object. See [Script functions](#script-functions)." },
    { "LuaScript", "Script", "A script of the project. The values of its `properties` table appear below it." },
    { "FirstPersonController", "", "A player seen through their own eyes. Collider, body and camera are added when they are missing. Which keys do what is set in Window > Input. Bumping into things moves them along W, not the player." },
    { "FirstPersonController", "Speed", "Walking speed in units per second." },
    { "FirstPersonController", "Sprint", "How many times faster running is." },
    { "FirstPersonController", "Jump", "Speed upwards at the start of a jump." },
    { "FirstPersonController", "Step Height", "Ledges up to this height are climbed by walking against them, also those along W, which cannot be seen. 0: none." },
    { "FirstPersonController", "Mouse Sensitivity", "Degrees that the view turns for each pixel of mouse movement." },
    { "FirstPersonController", "W Per X", "How far the player drifts along W for each unit moved along X." },
    { "FirstPersonController", "W Per Y", "The same for each unit moved up or down." },
    { "FirstPersonController", "W Per Z", "The same for each unit moved along Z." },
    { "FirstPersonController", "VR Turn Step", "Degrees that one push of the VR stick turns. 0: turns smoothly." },
    { "FirstPersonController", "Move Along W", "Off: the player's keys neither move nor turn into W." },
    { "FirstPersonController", "Show Help", "Shows the controls, the W position and the score on the screen." },
    { "ThirdPersonController", "", "A player seen from behind. The camera follows and keeps clear of walls. Missing parts are added, also a simple character." },
    { "ThirdPersonController", "Camera Distance", "How far behind the character the camera is." },
    { "ThirdPersonController", "Camera Height", "Height of the point that the camera looks at, above the middle of the character." },
    { "ThirdPersonController", "Shoulder Offset", "Moves that point sideways: positive to the right." },
    { "ThirdPersonController", "Turn Speed", "Degrees per second that the character turns towards where it walks." },
    { "ThirdPersonController", "Face Camera", "The character always looks where the camera looks." },
    { "ThirdPersonController", "Turn Model Around", "For 3D models that walk backwards. Figures with a human skeleton are recognised and need no change; others may have their front on the other side." },
    { "Navigator", "", "Walks or flies its object to a target and finds the way there, also past walls along W. It works with a Rigidbody (turn on Freeze Rotation) or without one. Things that physics can push do not count as obstacles. On arrival, scripts on the object get `on_arrive()`; without a way `on_no_path()`, and it goes as close as it can." },
    { "Navigator", "Target", "Name of the object to go to. It follows when that moves. Scripts can use `object:go_to` instead." },
    { "Navigator", "Speed", "Units per second." },
    { "Navigator", "Stop Distance", "How close is close enough." },
    { "Navigator", "Notice Distance", "Goes only to targets nearer than this. 0: always." },
    { "Navigator", "Movement", "*Walk* on the ground, or *Fly*." },
    { "Navigator", "Along W", "Whether it may leave its slice. Without it, a wall that is endless in your slice stops it." },
    { "Navigator", "Turn", "Turns its forward side (Z) to where it goes." },
    { "Navigator", "Radius", "Half its width, for finding ways. Somewhat more than the Collider keeps it off the corners." },
    { "Navigator", "Height", "Its height, for finding ways. The middle of the object may be anywhere above the ground." },
    { "Navigator", "Step Height", "How high it can climb at once." },
    { "Navigator", "Cell Size", "How closely it looks. Smaller finds narrower gaps but takes longer." },
    { "InputEvents", "", "Calls an event or a function when an action of Window > Input begins, goes on or ends. Leave a name empty to ignore that moment." },
    { "InputEvents", "Action", "The action to listen to." },
    { "InputEvents", "Calls", "*Event for Everyone*: scripts hear it with `event(\"name\")`. *Event of This Object*: with `object:event(\"name\")`. *Function in Its Scripts*: that function is called in the scripts of this object." },
    { "InputEvents", "On Start", "Name that is called when it is pressed." },
    { "InputEvents", "On Progress", "Name that is called in every frame while it lasts." },
    { "InputEvents", "On Complete", "Name that is called when the Hold time of the action is over." },
    { "InputEvents", "On Cancel", "Name that is called when it is let go." },
    { "BallLauncher", "", "Throws balls with the action *Throw*. Put it on the player or its camera." },
    { "BallLauncher", "Speed", "Units per second at the start." },
    { "BallLauncher", "Radius", "Size of the balls." },
    { "BallLauncher", "Lifetime", "Seconds until a ball vanishes." },
    { "Rotator4D", "", "Turns its object all the time." },
    { "Rotator4D", "Speed", "Degrees per second in each plane." },
    { "Oscillator4D", "", "Moves its object to and fro. With a kinematic Rigidbody it carries what stands on it, such as a lift." },
    { "Oscillator4D", "Offset", "How far away the other end is." },
    { "Oscillator4D", "Period", "Seconds for the way there and back." },
    { "Oscillator4D", "Phase", "Where on that way it begins. 0.5: at the other end." },
    { "Lifetime", "", "Removes its object after a while." },
    { "Lifetime", "Seconds", "How long it stays." },
    { "Collectible4D", "", "The player collects the object by touching it and gets one point. Needs a Collider that is a trigger, and a kinematic Rigidbody. It has no fields." },
    { "Destructible", "", "Breaks into pieces when it is hit hard, or when a script says so. **Bake Pieces** in the Inspector makes them from its 3D model or tesseract. The cracks run through all four dimensions, so there are other pieces at another W. Scripts on it get `on_break()` before it goes, and it fires the event `break`. With a NetworkObject it breaks for all players." },
    { "Destructible", "Pieces", "The prefab that takes its place. Every object directly below the top of the prefab is a piece." },
    { "Destructible", "Health", "What scripts can take away with `object:damage` before it breaks. Hits do not change it." },
    { "Destructible", "Break Speed", "A hit at least this fast breaks it, in units per second. 0: hits never do." },
    { "Destructible", "Force", "How fast the pieces fly away from where it was hit. 0: they only fall." },
    { "Destructible", "Collider Seconds", "After this time the pieces stay where they are and nothing touches them any more, so that they cost no time. Pieces that still fly or fall keep their Collider until they are slow, and kinematic pieces always keep it. 0: never." },
    { "Destructible", "Piece Seconds", "About how long the pieces stay. 0: forever." },
    { "Carvable", "", "Lets holes be knocked into the object while the game runs, just where it is hit. Nothing has to be baked: the 3D model itself, or a convex shape such as the Tesseract, is cut in all four dimensions, and its Collider with it. Not for figures that move. Parts that nothing holds any more break into a few pieces and fall. A pillar that still stands at any W can hold them, also where you do not see it. Parts that fell, and what still stands, can get holes too. Once there are holes, Raycast meets the surface itself and no longer the Collider, so shots go through openings. It fires the event `carve` with the place of a hole, and `collapse` with the place of what falls. With a NetworkObject all players get the same holes." },
    { "Carvable", "Hole Size", "How wide a hole is, in units." },
    { "Carvable", "W Depth", "How far a hole goes along W, in units. 0: right through the object, so that it is there at every W. Otherwise at least as far as it is wide, and what is beyond that still stands and holds the rest." },
    { "Carvable", "Break Speed", "A hit at least this fast makes a hole, in units per second. 0: only scripts do." },
    { "Carvable", "Debris", "Into how many pieces the part that was there breaks. 0: it is just gone." },
    { "Carvable", "Force", "How fast the debris flies. 0: it only falls." },
    { "Carvable", "Debris Seconds", "About how long the debris stays. 0: forever." },
    { "Carvable", "Can Fall", "Parts that nothing holds up any more fall. Only for objects without a moving Rigidbody, in a scene with gravity. An object that hovers stands on its lowest part." },
    { "Carvable", "Needs To Stand", "Which part of its walls and pillars has to be left, at every height, to hold what is above. The W where the most is left counts. With 0.2 a building falls when at some height less than a fifth is left at every W, so one of four equal pillars still holds it, also at a W that you do not see. 0: it only falls when nothing connects it any more." },
    { "Carvable", "Fallen Seconds", "About how long the parts that fell stay. 0: forever." },
    { "Carvable", "Inside", "The color of the walls of the holes." },
    { "Carvable", "Most Holes", "After that many holes there are no more. Each one adds to the work of the physics." },
    { "ScenePortal", "", "Loads another scene when the player touches its Collider, which should be a trigger." },
    { "ScenePortal", "Target Scene", "The scene to load. It has to be part of the build." },
    { "EndlessSpace", "", "Makes the scene look as if it had no end: everything within Size around this object is seen again beyond every side and corner. A body, such as a player or a ball, that leaves on one side comes back in on the opposite one, with the same speed. Rays go on beyond the edges as well, and tell where the real object is hit. Keep solid objects away from the edges: things touch only what is on their own side." },
    { "EndlessSpace", "Size", "How long the space is in each direction, with this object in its middle. 0: no repetition in that direction. A thing longer than that, such as a large flat floor, is not repeated but stays around the viewer." },
    { "EndlessSpace", "View Distance", "How far repetitions are drawn. More costs more time. The scene's Fog Density hides where they end." },
    { "StartSpot", "", "Where the player appears when the scene starts, looking the way of the arrow. Another player of the scene is switched off then, and so are its other cameras. In a multiplayer game the second spot is for the second player, and so on. Each gets the prefab of their own spot. A spot without one, and players beyond the last spot, take the first that is chosen." },
    { "StartSpot", "Player", "The prefab of the player. Its middle comes to the place of the spot, and **End** moves the spot so that the player stands on the floor." },
    { "StartSpot", "Seen by Others", "At which W the other players see the one who starts here. Where It Is: at the W of the player, cut by their slice as everything is. Between W Values: only those whose own W is from `From W` to `To W`, wherever the player is along W. Around the Player: the same range, but it goes along with the W of the player. Within the range they see the whole figure; outside of it they see nothing, not even the name, and cannot touch or hit it. Players always see themselves." },
    { "StartSpot", "From W", "Where that range begins. Used only if the player is not seen where it is." },
    { "StartSpot", "To W", "Where that range ends." },
    { "VRHand", "", "Follows a VR controller or bare hand, and picks up and throws bodies. A first person player in a headset gets two of them by itself." },
    { "VRHand", "Hand", "*Left* or *Right*." },
    { "VRHand", "Can Grab", "Whether it picks things up with the grip button, a fist or a pinch." },
    { "VRHand", "Reach", "How near a body must be to be picked up." },
    { "VRHand", "Show Fingers", "Shows a bare hand with its fingers as the headset sees it." },
    { "VRRoom", "", "Makes the player's real room part of the scene: things rest on its floor and tables. The room must have been scanned with the headset." },
    { "VRRoom", "Look", "*Invisible*. *Hides What Is Behind*: real furniture covers what is behind it. *Material*: walls and furniture get a material." },
    { "VRRoom", "Material", "The material for that." },
    { "VRRoom", "Solid", "Things collide with the room." },
    { "VRRoom", "Size Along W", "How far the room reaches along W." },
    { "VRRoom", "Move Along W", "Speed along W while there is no player controller. 0: not possible." },
    { "VRRoom", "Add Hands", "Adds two hands when the scene has none." },
    { "VRRoom", "Test Room Without Headset", "Shows an example room when no headset is in use." },
};

struct Call { const char* group; const char* code; const char* text; };
const Call kCalls[] = {
    { "Functions that you write", "function awake()", "Runs once, as soon as the object is there, also if the script is switched off. Every `awake` runs before the first `start`, and copies made by `scene.spawn_prefab` run it at once." },
    { "Functions that you write", "function on_enable()", "Each time the script begins to run: after `awake`, and when it or its object was switched on again." },
    { "Functions that you write", "function on_disable()", "Each time it stops: switched off, removed or destroyed, or the scene ends." },
    { "Functions that you write", "function start()", "Runs once, before the first `update`." },
    { "Functions that you write", "function update(dt)", "Runs in every frame. `dt` is the time since the last one, in seconds." },
    { "Functions that you write", "function on_collision(other)", "`other` started touching this object. Both need a Collider." },
    { "Functions that you write", "function on_collision_end(other)", "`other` stopped touching it." },
    { "Functions that you write", "function on_trigger(other)", "The same as `on_collision` when one of the two Colliders is a trigger. Without this function `on_collision` is called for triggers as well." },
    { "Functions that you write", "function on_trigger_end(other)", "`other` left the trigger. Without this function `on_collision_end` is called." },
    { "Functions that you write", "function on_input(e)", "Called for every action and phase. `e` is described under [Input](#input)." },
    { "Functions that you write", "function on_animation_end(clip)", "An animation that plays once is over. `clip` is its name." },
    { "Functions that you write", "function on_state(state, before)", "The animation states went on to `state`. Also called on the parent that moves the object." },
    { "Functions that you write", "function on_arrive()", "The Navigator of this object has reached its target." },
    { "Functions that you write", "function on_no_path()", "The Navigator found no way. It goes as close as it can and looks again from time to time." },
    { "Functions that you write", "function on_break()", "This object has a Destructible and breaks. It is gone right afterwards." },
    { "Functions that you write", "function on_joint_break()", "A Joint of this object broke." },
    { "Functions that you write", "properties = { speed = 45 }", "Not a function: values that appear in the Inspector. Numbers, texts, true or false, vec4, and prefabs. Read them with `properties.speed`." },
    { "Functions that you write", "properties = { bullet = prefab(\"Hyperball\") }", "A field for a prefab: drag one onto it in the Inspector. The name in the brackets is what it starts with; `prefab()` starts empty. Use it with `scene.spawn_prefab(properties.bullet, self.position)`." },

    { "Vectors", "vec4(x, y, z, w)", "Four numbers; missing ones are 0. `+ -`, `*` with a number or vec4, `/` with a number. Fields `x`, `y`, `z`, `w`." },
    { "Vectors", "v.length", "Its length." },
    { "Vectors", "v:normalized()", "The same direction with length 1." },
    { "Vectors", "v:dot(other)", "Dot product." },
    { "Vectors", "v:as_up(), v:as_forward()", "The rotation of something whose top, or front, points this way: `scene.spawn_prefab(\"Sparks\", hit.point, hit.normal:as_up())`." },

    { "Fields of an object", "object.name", "Its name. Can be set." },
    { "Fields of an object", "object.tag", "Its tag, or an empty text. Can be set." },
    { "Fields of an object", "object.layer", "The collision layer of its Collider. Can be set. Needs a Collider." },
    { "Fields of an object", "object.active", "Off: the object and everything below it is gone until it is switched on again. Can be set." },
    { "Fields of an object", "object.position", "Place in the world, a vec4. Set it as a whole: changing only `object.position.x` has no effect." },
    { "Fields of an object", "object.local_position", "Place relative to the object above it. Can be set." },
    { "Fields of an object", "object.rotation", "How it is turned in the world: six angles in degrees, `{ XY = 0, XW = 45 }`. Missing ones are 0. Can be set." },
    { "Fields of an object", "object.local_rotation", "The same relative to the object above it. Can be set." },
    { "Fields of an object", "object.scale", "Size along each axis, relative to the object above it. Set a vec4, or one number for all." },
    { "Fields of an object", "object.right, object.up, object.forward, object.ana", "Directions of its axes in the world. `ana` is +W. Setting `up` or `forward` turns the object so that its top or its front points that way: `self.forward = target.position - self.position`. `forward` keeps it upright." },
    { "Fields of an object", "object.local_right, object.local_up, object.local_forward, object.local_ana", "The same relative to the object above it. `local_up` and `local_forward` can be set." },
    { "Fields of an object", "object.parent", "The object above it, or nil. Set it to put the object below another one; nil moves it to the top. It stays where it is in the world." },
    { "Fields of an object", "object.velocity", "Movement in units per second. Can be set. Needs a Rigidbody." },
    { "Fields of an object", "object.spin", "How fast it turns, in degrees per second for each plane of the world: `{ XZ = 90 }`. Missing ones are 0. Can be set. Needs a Rigidbody." },
    { "Fields of an object", "object.grounded", "Whether it stands on something. Read only. Needs a Rigidbody." },
    { "Fields of an object", "object.color", "`vec4(red, green, blue, 1)`, each from 0 to 1. Setting it changes only this object. Needs a MeshRenderer or ParticleSystem." },
    { "Fields of an object", "object.material", "Name of its material. Can be set; `\"\"` for its own look." },
    { "Fields of an object", "object.mesh", "Name of its mesh or model. Can be set. Needs a MeshRenderer." },
    { "Fields of an object", "object.visible", "Whether it is drawn; it still collides. Can be set. Needs a MeshRenderer." },
    { "Fields of an object", "object.mine", "In multiplayer: whether this machine moves it. Always true alone. Read only." },

    { "Moving and changing objects", "object:set_parent(other, keep_place)", "Puts the object below `other`, or with nil at the top of the scene. It stays where it is in the world, with its rotation and size. With `keep_place` false its local position, rotation and scale stay the same instead and count from the new parent, so that it jumps there. Gives the object back." },
    { "Moving and changing objects", "object:move(offset)", "Moves it by a vec4. Multiply by `dt` for a steady speed." },
    { "Moving and changing objects", "object:rotate(plane, degrees)", "Turns it in the plane `\"XY\"`, `\"XZ\"`, `\"YZ\"`, `\"XW\"`, `\"YW\"` or `\"ZW\"`." },
    { "Moving and changing objects", "object:push(impulse)", "Gives it a kick, a vec4. Heavier objects react less. Needs a Rigidbody." },
    { "Moving and changing objects", "object:distance_to(other)", "Distance between both, in 4D." },
    { "Moving and changing objects", "object:see_whole(from, to)", "Shows it at full size between two W values. `object:see_whole(nil)` ends that." },
    { "Moving and changing objects", "object:destroy()", "Removes it at the end of the frame." },
    { "Moving and changing objects", "object:exists()", "False once it was destroyed. Use it for objects that you keep in a variable." },
    { "Moving and changing objects", "object:get(component, field)", "Reads a field: `self:get(\"Light\", \"Intensity\")`. Names are those of this page; `\"Enabled\"` works for every component. Also reads properties of scripts and shaders. A reference to an object or component gives that object, or nil." },
    { "Moving and changing objects", "object:set(component, field, value)", "Changes a field. For a choice, give its name as text. A reference takes an object, or nil." },
    { "Moving and changing objects", "object:has_tag(tag)", "Whether it has that tag. Capital and small letters are the same." },
    { "Moving and changing objects", "object:has(component)", "Whether it has that component." },
    { "Moving and changing objects", "object:add(component)", "Adds a component. Returns its name." },
    { "Moving and changing objects", "object:remove(component)", "Removes a component. It stops at once and is gone at the end of the frame. Returns whether there was one." },
    { "Moving and changing objects", "object:components()", "List of the names of its components. When it has two of a kind, the second one is called `Collider 2`; that name works wherever a component is asked for." },
    { "Moving and changing objects", "object:find_child(name)", "The first object with that name anywhere below it, or nil." },
    { "Moving and changing objects", "object:children()", "List of the objects directly below it." },
    { "Moving and changing objects", "object:send(function, ...)", "Calls a function by its name in all scripts of the object." },
    { "Moving and changing objects", "object:event(name)", "An event that belongs to the object. See [Events](#events)." },
    { "Moving and changing objects", "object:touching()", "List of the objects that touch it now. Needs a Collider." },
    { "Moving and changing objects", "object:is_touching(other)", "Whether both touch now, triggers included. Both need a Collider." },
    { "Moving and changing objects", "object:emit(count)", "Sends out particles at once. Needs a ParticleSystem, as the next two do." },
    { "Moving and changing objects", "object:start_particles()", "Starts its particles from the beginning." },
    { "Moving and changing objects", "object:stop_particles()", "No new particles; the last ones live on to their end." },

    { "Animations and humanoids", "object:play_animation(clip, options)", "Plays an animation of the model or project. Options: `fade` in seconds, `speed`, `loop` (`true`, `false` or `\"pingpong\"`), `restart`. A number instead of options is the fade. Adds an Animator when it is missing." },
    { "Animations and humanoids", "object:stop_animation(clip)", "Everything stays as it is at that moment. Without a name: all animations." },
    { "Animations and humanoids", "object:is_playing_animation(clip)", "Whether it plays. Without a name: whether any does." },
    { "Animations and humanoids", "object:animation_time(clip)", "Where that animation is and how long it is, in seconds, or nil if it was not started. Without a name: the newest one." },
    { "Animations and humanoids", "object:seek_animation(clip, seconds)", "Jumps to a moment of an animation that was started with `play_animation`. It also shows that moment when the animation is stopped. Returns whether it was there." },
    { "Animations and humanoids", "object:animations()", "List of the names of all animations that it can play." },
    { "Animations and humanoids", "object:look(target)", "Head and neck of a humanoid turn to an object or place. Call it in `update` to follow something. nil lets go." },
    { "Animations and humanoids", "object:reach(hand, target)", "`\"Left Hand\"` or `\"Right Hand\"` reaches for an object or place. nil lets go." },
    { "Animations and humanoids", "object:bone(part)", "Where a part of the body is now, such as `\"Head\"`, or nil." },
    { "Animations and humanoids", "object:attach(figure, bone, jump)", "Moves along with a bone of a model from now on: `sword:attach(player, \"Right Hand\")`. The bone is a part of the body or the name of any bone. Its body stops falling and its collider lets things through. With `false` at the end it keeps its distance instead of jumping to the bone." },
    { "Animations and humanoids", "object:detach()", "Lets go of the bone. It stays where it is, without a parent, and falls and collides as before. Returns whether it was attached." },
    { "Animations and humanoids", "object:animation_state()", "Name of the present animation state, or `nil`. These four also work on a parent of the object with the Animator, such as the player." },
    { "Animations and humanoids", "object:set_animation_state(name, fade)", "Goes to this state at once, whatever the rules say. After that the ways of that state count again." },
    { "Animations and humanoids", "object:animation_value(name)", "A value of the animation states, also the measured ones: `Speed`, `Climb`, `Speed W`, `On Ground` and `Time`." },
    { "Animations and humanoids", "object:set_animation_value(name, value)", "Changes a value that you added to the states: a number, or `true` and `false` for a switch. A trigger needs no value; it is forgotten after 0.3 seconds if no way asks for it." },

    { "Sounds", "sound.play(name, options)", "Plays a sound and returns it. Options: `volume`, `pitch`, `loop`, `fade` in seconds, `group` (`\"effects\"`, `\"music\"`, `\"voices\"` or `\"interface\"`), `at` (a place or object), `near`, `far`, `muffling`, `walls`. Without `at` it is the same in both ears." },
    { "Sounds", "sound.stop_all(fade)", "Stops all sounds of the scene." },
    { "Sounds", "sound.volume(value)", "Sets the volume of everything. Returns what it is now." },
    { "Sounds", "sound.volume(group, value)", "Sets the volume of one group: `\"effects\"`, `\"music\"`, `\"voices\"` or `\"interface\"`. Returns what it is now." },
    { "Sounds", "sound.list()", "List of the names of all sounds." },
    { "Sounds", "object:play_sound(name, options)", "Plays a sound that moves with the object. Without a name: the one of its AudioSource. Options as above, without `at`." },
    { "Sounds", "object:stop_sound(fade)", "Stops all sounds of the object." },
    { "Sounds", "playing:stop(fade)", "Stops a sound that `play` returned." },
    { "Sounds", "playing:is_playing()", "Whether it still plays." },
    { "Sounds", "playing.volume, playing.pitch, playing.position, playing.group, playing.walls", "Can be read and changed while it plays." },
    { "Sounds", "playing.time", "Where it is, in seconds. Read only." },

    { "Input", "input.down(name)", "True while an action or key is held." },
    { "Input", "input.pressed(name)", "True only in the frame in which it begins." },
    { "Input", "input.value(action)", "Returns two numbers. The first is -1 to 1 for keys and sticks, so multiply it by `dt`. The second is how far mouse and wheel went in this frame." },
    { "Input", "input.on(action, phase, function)", "Calls the function with `e` in the phase `\"start\"`, `\"progress\"`, `\"complete\"` or `\"cancel\"`. Returns a connection." },
    { "Input", "input.on(action, { start = f, cancel = g })", "The same for several phases at once. Returns a table with a connection for each." },
    { "Input", "input.mouse()", "Mouse movement in this frame: two numbers, in pixels." },
    { "Input", "input.label(action)", "What to press, as text for the screen. It fits the device used last." },
    { "Input", "input.bindings(action)", "List of its bindings as texts." },
    { "Input", "input.bind(action, list)", "Changes them: `{ \"E\", \"-Q\", \"Shift+Wheel\", \"PadRightX*0.5\" }`. A minus goes the other way, `Shift+` counts only while Shift is held, `*0.5` is half as strong. Built games remember it." },
    { "Input", "input.any(also_axes)", "The key or button that was just pressed, or nil. `input.any(true)` also reports wheel and sticks." },
    { "Input", "input.w_mode(mode, step)", "How players move along W: `\"glide\"`, `\"steps\"` or `\"off\"`, and how far a step goes. Returns both." },

    { "Scene", "scene.find(name)", "The first object with that name, or nil." },
    { "Scene", "scene.find_all(name)", "List of all objects with that name." },
    { "Scene", "scene.find_with_tag(tag)", "The first object with that tag, or nil. An active one goes before one that is switched off." },
    { "Scene", "scene.find_all_with_tag(tag)", "List of all objects with that tag." },
    { "Scene", "scene.find_with_component(type)", "The first object with that component, such as `\"Rigidbody\"`, or nil. An active one goes before one that is switched off." },
    { "Scene", "scene.find_all_with_component(type)", "List of all objects with that component. Capital and small letters are the same." },
    { "Scene", "main_camera", "The object whose Camera shows the game, in every script: `main_camera.forward`. It is the one with the tag `MainCamera`, or without that the first active Camera; nil if there is none." },
    { "Scene", "scene.spawn{ mesh = \"24-Cell\", position = vec4(0, 5, 0, 0) }", "Creates an object and returns it. Also: `name`, `scale`, `color`, `material`, `script`, `solid` (adds a Collider), `physics` (adds Collider and Rigidbody). Without `mesh` it is a Tesseract." },
    { "Scene", "scene.spawn_prefab(prefab, position, rotation)", "Creates a copy and returns it. `prefab` is the name of a prefab, or an object: then the copy is like that object is now, with everything below it, and is switched on. `rotation` can be left out; it is six angles like `{ XZ = 90 }`, or an object that is turned the same way." },
    { "Scene", "scene.load(name)", "Switches to another scene. It has to be part of the build." },
    { "Scene", "scene.name()", "Name of the scene." },
    { "Scene", "scene.time()", "Seconds since the scene started." },
    { "Scene", "scene.get(setting)", "Reads one of the [Scene settings](#scene-settings): `scene.get(\"Gravity\")`." },
    { "Scene", "scene.set(setting, value)", "Changes one until the scene ends: `scene.set(\"Fog Density\", 0.05)`, `scene.set(\"Passthrough\", true)`." },
    { "Scene", "scene.label(text, at, color)", "Shows a text at an object or place for this frame, also with the way there when it is elsewhere along W. Call it in `update`. White without a color." },

    { "Physics", "physics.raycast(from, direction, distance, options)", "The first thing along a line, or nil: a table with `object`, `point`, `normal` and `distance`. The distance is 1000 if left out. Options: `ignore` (an object or a list, with everything below them), `triggers`, `radius` for a ball instead of a point." },
    { "Physics", "physics.raycast_all(from, direction, distance, options)", "List of everything along the line, nearest first." },
    { "Physics", "physics.overlap_sphere(center, radius, options)", "List of the objects inside or touching a hypersphere. Options: `ignore`, `triggers`." },
    { "Physics", "physics.overlap_box(center, size, options)", "The same for a box, given by its edge lengths. Also `rotation = { XW = 45 }`." },
    { "Physics", "physics.path(from, to, options)", "Finds a way between two objects or places: a list of places from start to end, and whether it leads all the way. Options: `radius`, `height`, `step`, `cell`, `fly`, `along_w`, `ignore`." },
    { "Physics", "physics.layers_collide(a, b, on)", "Whether two collision layers collide with each other. With `on`, changes that until the game ends." },
    { "Physics", "object:shatter(place, force)", "Breaks an object with a Destructible now. The pieces fly away from `place`, or from its middle, with `force` or its own Force." },
    { "Physics", "object:carve(place, direction, size)", "Makes a hole in an object with a Carvable. With `direction`, such as that of a shot, it is made where the line through `place` first meets what is left of the surface. Without, around `place`. `size`: how wide, or its own Hole Size." },
    { "Physics", "object:damage(amount, place)", "Takes away health of a Destructible and returns what is left. At 0 it breaks, from `place` if you give one." },
    { "Physics", "object:go_to(place)", "Sends an object with a Navigator to a place, or after another object." },
    { "Physics", "object:stop_going()", "It stays where it is until the next `go_to`." },
    { "Physics", "object:is_going()", "Whether it is on its way." },
    { "Gizmos", "gizmos.raycast(from, direction, distance, options, seconds)", "The same as `physics.raycast`, and shows it in the editor: green up to what was hit, with a cross and the direction of the surface, or red if nothing was. Lines stay for `seconds`, or for one frame if that is left out. Finished games show no gizmos." },
    { "Gizmos", "gizmos.line(from, to, color, seconds)", "A line between two places. The color is a vec4 and yellow if left out." },
    { "Gizmos", "gizmos.ray(from, direction, color, seconds)", "An arrow, as long as the direction." },
    { "Gizmos", "gizmos.point(place, color, seconds)", "A small cross." },
    { "Gizmos", "gizmos.sphere(center, radius, color, seconds)", "The outline of a ball." },
    { "Gizmos", "gizmos.clear()", "Takes all of them away, also those that would stay for a while." },

    { "Events", "event(name)", "An event that every script of the scene reaches by its name. Without a name: a new one, to pass around in variables." },
    { "Events", "e:connect(function)", "Calls the function each time the event fires, until this script's object is gone. Returns a connection." },
    { "Events", "e:once(function)", "The same for the first time only." },
    { "Events", "e:fire(...)", "Calls all connected functions with these values. `e(...)` does the same. Returns how many ran." },
    { "Events", "e.name, e.listeners", "Its name, and how many functions are connected." },
    { "Events", "connection:disconnect()", "Stops listening." },

    { "Game", "game.score", "The score. Any other name works too, for numbers: `game.keys = 2`. Kept when the scene changes." },
    { "Game", "hud(text)", "Shows a line of text on the screen for this frame. Call it in `update`." },
    { "Game", "after(seconds, function)", "Calls a function once, later." },
    { "Game", "ui.is_open()", "True while there is something to click. Actions such as `Jump` are off then, single keys such as `Tab` are not." },
    { "Game", "ui.is_pointing()", "True while the player points at something to click on a UICanvas. A click is for that then: `if input.pressed(\"MouseLeft\") and not ui.is_pointing() then shoot() end`." },
    { "Game", "ui.focus(object)", "Chooses a button for those who use keys or a gamepad." },
    { "Game", "log(...)", "Writes to the Console. `print(...)` does the same." },

    { "Materials", "materials.set(name, field, value)", "Changes a material for all objects that use it: `materials.set(\"Lava\", \"Emission\", 5)`. The fields are those of [Look of a surface](#look-of-a-surface) and the properties of its shader. It lasts until the game ends; the file stays as it is." },
    { "Materials", "materials.get(name, field)", "Reads a field." },
    { "Materials", "materials.list()", "List of the names of all materials." },

    { "Program and time", "app.quit()", "Ends the game after this frame. In the editor it stops playing, and a page shows its start again." },
    { "Program and time", "app.pause(on)", "Everything stands still until `app.pause(false)`: bodies, animations, particles, players, timers and sounds. Scripts and the interface go on, with `dt` 0, so a script can end the pause. Returns whether the game is paused. A game with others never pauses." },
    { "Program and time", "app.speed(factor)", "Slow motion or fast forward: 0.5 is half as fast, 1 is normal, 10 the most. Sounds keep their speed. Returns what it is now. Loading a scene goes back to 1 and ends a pause." },
    { "Program and time", "app.time()", "Seconds since the scene started, also while the game is paused or slowed down. For menus that move." },
    { "Program and time", "app.fullscreen(on)", "Fills the whole screen or goes back to a window. Returns whether it does. Only in built games for Windows and the web; browsers allow it only right after a click or key." },
    { "Program and time", "app.size(width, height)", "Size of the picture in pixels: two numbers. With numbers it changes the window of a built game for Windows, which leaves fullscreen." },

    { "Saved games", "saves.write(name, value)", "Keeps a value after the game is closed: a number, text, true or false, vec4, or a table with those. `saves.write(\"Slot 1\", { level = scene.name(), place = self.position })`. Replaces the old one. Returns true, or false and the reason." },
    { "Saved games", "saves.read(name)", "That value, or nil if there is none. When the file is damaged: nil and the reason." },
    { "Saved games", "saves.list()", "List of the names of all saved games." },
    { "Saved games", "saves.delete(name)", "Deletes one. Returns whether there was one." },

    { "Results", "results.new(name)", "Name for a new file, with date and time added. The name ends in `.csv`, `.txt` or `.json`." },
    { "Results", "results.add(file, line)", "Writes one line. Returns true, or false and the reason." },
    { "Results", "results.folder()", "Folder in which the files are." },

    { "Multiplayer", "net.is_active()", "Whether this is a game with others." },
    { "Multiplayer", "net.is_host()", "True on the machine that hosts, and when playing alone." },
    { "Multiplayer", "net.host(port, name)", "Lets others join. Returns true, or false and the reason. The port is 7777 if left out." },
    { "Multiplayer", "net.join(address, name)", "Joins a game: `net.join(\"192.168.1.5\")`. Returns true, or false and the reason." },
    { "Multiplayer", "net.leave()", "Ends that." },
    { "Multiplayer", "net.state()", "`\"alone\"`, `\"hosting\"`, `\"joining\"`, `\"joined\"` or `\"failed\"`, and the reason if there is one." },
    { "Multiplayer", "net.me()", "Your number as a player. 1 when alone." },
    { "Multiplayer", "net.players()", "List of everyone: `id`, `name`, `ping` in seconds, `object`." },
    { "Multiplayer", "net.player(id)", "The object of a player. Without a number: your own." },
    { "Multiplayer", "net.send(name, ...)", "Sends a message to everyone, yourself included. Numbers, texts, true or false, vec4, tables and shared objects can go along." },
    { "Multiplayer", "net.send_to(id, name, ...)", "Sends it to one player." },
    { "Multiplayer", "net.on(name, function)", "Calls `function(from, ...)` when such a message arrives. `from` is the number of the sender. Returns a connection." },
    { "Multiplayer", "net.set(name, value)", "A value that everyone has, also those who join later. nil removes it." },
    { "Multiplayer", "net.get(name, default)", "That value, or the default if there is none." },
    { "Multiplayer", "net.on_change(name, function)", "Calls `function(value)` when it changes. Returns a connection." },
    { "Multiplayer", "net.share(object)", "Gives an object made by a script to everyone. Do it on one machine only. Not for objects with a parent." },
    { "Multiplayer", "net.take(object)", "Makes this machine the one that moves it. Returns whether that worked." },
    { "Multiplayer", "net.owner(object)", "Number of the player whose machine moves it." },
    { "Multiplayer", "event(\"player_joined\"), event(\"player_left\")", "Fire with the number of the player." },

    { "VR", "vr.is_active()", "Whether the game is shown in a headset." },
    { "VR", "vr.head()", "Place, forward and up of the head: three vec4. nil when it is not tracked." },
    { "VR", "vr.hand(hand)", "The same for `\"left\"` or `\"right\"`. Without a name: right, in all functions with a hand." },
    { "VR", "vr.aim(hand)", "The same, held for pointing at things." },
    { "VR", "vr.trigger(hand)", "How far the trigger is pressed, 0 to 1." },
    { "VR", "vr.grip(hand)", "How far the grip button is pressed, 0 to 1." },
    { "VR", "vr.stick(hand)", "Where the stick points: two numbers, -1 to 1." },
    { "VR", "vr.button(name)", "True while held: `a`, `b`, `x`, `y`, `left_stick`, `right_stick`, `menu`." },
    { "VR", "vr.vibrate(hand, strength, seconds)", "Shakes a controller. Strength 0 to 1; 0.5 for 0.1 seconds if left out." },
    { "VR", "vr.is_bare(hand)", "Whether the headset sees this hand without a controller." },
    { "VR", "vr.pinch(hand, finger)", "How firmly the thumb touches `index`, `middle`, `ring` or `little`, 0 to 1. With a controller, `index` is the trigger." },
    { "VR", "vr.finger(hand, part)", "Place, forward and up of `thumb`, `index`, `middle`, `ring`, `little`, `palm` or `wrist` of a bare hand, or nil." },
    { "VR", "vr.passthrough()", "Whether the player sees their real room behind the scene." },
    { "VR", "vr.room()", "List of what the scan of the real room contains: `label`, `position`, `size`. Empty without a scan." },
    { "VR", "vr.scan_room()", "Asks the player to scan the room." },
};

struct Field { std::string name, kind, value; };
std::string Number(double v) { char b[32]; snprintf(b, sizeof b, "%g", v); return b; }
struct FieldReader : Visitor {
    std::vector<Field> all;
    void Put(const char* n, std::string kind, std::string value) { all.push_back({ n, std::move(kind), std::move(value) }); }
    static std::string Limits(const char* what, double a, double b) { return a < b ? std::string(what) + ", " + Number(a) + " to " + Number(b) : what; }
    static std::string List(const float* v, int n) { std::string r; for (int i = 0; i < n; i++) r += (i ? ", " : "") + Number(v[i]); return r; }
    void Named(const char* n, const char* kind, const std::string& v) { Put(n, kind, v.empty() ? "none" : v); }
    void Float(const char* n, float& v, float, float a, float b) override { Put(n, Limits("Number", a, b), Number(v)); }
    void Int(const char* n, int& v, int a, int b) override { Put(n, Limits("Whole number", a, b), Number(v)); }
    void Bool(const char* n, bool& v) override { Put(n, "On or off", v ? "On" : "Off"); }
    void Vector(const char* n, Vec4& v, float) override { Put(n, "vec4", List(&v.x, 4)); }
    void Planes(const char* n, Angles6& v) override { bool any = false; for (float f : v.a) any |= f != 0; Put(n, "Six angles", any ? List(v.a, 6) : "all 0"); }
    void Color(const char* n, Vec4& v) override { Put(n, "Color", List(&v.x, 3)); }
    void Enum(const char* n, int& v, const char* const* names, int count) override { std::string k = "Choice: "; for (int i = 0; i < count; i++) k += (i ? " / " : "") + std::string(names[i]); Put(n, k, names[v]); }
    void Text(const char* n, std::string& v) override { Named(n, "Text", v); }
    void Keys(const char* n, std::vector<ParticleKey>& v, bool color) override { Put(n, color ? "Colors" : "Curve", "`" + ParticleKeys::Text(v, color) + "`"); }
    void MeshRef(const char* n, std::string& v) override { Named(n, "Mesh", v); }
    void SceneRef(const char* n, std::string& v) override { Named(n, "Scene", v); }
    void ScriptRef(const char* n, std::string& v) override { Named(n, "Script", v); }
    void MaterialRef(const char* n, std::string& v) override { Named(n, "Material", v); }
    void TextureRef(const char* n, std::string& v) override { Named(n, "Texture", v); }
    void SoundRef(const char* n, std::string& v) override { Named(n, "Sound", v); }
    void PrefabRef(const char* n, std::string& v) override { Named(n, "Prefab", v); }
    void ActionRef(const char* n, std::string& v) override { Named(n, "Action", v); }
    void ClipRef(const char* n, std::string& v, bool) override { Named(n, "Animation", v); }
    void ShaderRef(const char* n, std::string& v, bool) override { Named(n, "Shader", v); }
    void Properties(std::vector<ScriptProperty>&) override {}
};
const char* Find(const std::string& type, const std::string& field) {
    for (auto& h : kHelp) if (type == h.type && field == h.field) return h.text;
    return type == "ThirdPersonController" && !field.empty() ? Find("FirstPersonController", field) : type != "UI" && type.compare(0, 2, "UI") == 0 && !field.empty() ? Find("UI", field) : nullptr;
}
bool Mentions(const std::string& code, const std::string& name) {       // as a whole word
    for (size_t at = code.find(name); at != std::string::npos; at = code.find(name, at + 1)) {
        const unsigned char next = at + name.size() < code.size() ? (unsigned char)code[at + name.size()] : ' '; if ((!at || !isalnum((unsigned char)code[at - 1])) && !isalnum(next) && next != '_') return true;
    }
    return false;
}
std::string Cell(std::string t) { for (size_t i = 0; i < t.size(); i++) if (t[i] == '|') t.insert(i++, "\\"); return t; }

struct Writer {
    std::string out; std::vector<std::string> missing;
    void Table(const std::string& type, const std::vector<Field>& fields) {
        if (fields.empty()) return; out += "| Field | Value | Default | Meaning |\n|---|---|---|---|\n";
        for (auto& f : fields) { const char* t = Find(type, f.name); if (!t) missing.push_back(type + " > " + f.name); out += "| **" + f.name + "** | " + Cell(f.kind) + " | " + Cell(f.value) + " | " + Cell(t ? t : "") + " |\n"; }
        out += "\n";
    }
};

Writer Write() {
    Writer w;
    w.out = "# Reference\n\nAll components with their fields, and all functions for scripts. How to use the editor is explained in the [README](../README.md).\n\n"
        "This file is written by the editor itself: `4DSpace.exe --write-reference docs/Reference.md`. The explanations are in `src/editor/Reference.cpp`.\n\n"
        "- [Objects and scenes](#objects-and-scenes)\n- [Components](#components)\n";
    std::vector<std::string> groups; for (auto& t : ComponentTypes()) if (std::find(groups.begin(), groups.end(), t.category) == groups.end()) groups.push_back(t.category);
    const std::vector<std::string> usual = { "Rendering", "Physics", "Animation", "Sound", "UI", "Scripts", "Multiplayer" };      // the order of registration depends on the linker
    auto rank = [&](const std::string& g) { return std::find(usual.begin(), usual.end(), g) - usual.begin(); }; std::sort(groups.begin(), groups.end(), [&](auto& a, auto& b) { return rank(a) != rank(b) ? rank(a) < rank(b) : a < b; });
    auto in = [&](const std::string& g) { std::vector<const ComponentType*> r; for (auto& t : ComponentTypes()) if (t.category == g) r.push_back(&t); std::sort(r.begin(), r.end(), [](auto* a, auto* b) { return a->name < b->name; }); return r; };
    auto anchor = [](std::string t) { for (auto& c : t) c = c == ' ' ? '-' : (char)tolower((unsigned char)c); return t; };
    for (auto& g : groups) { w.out += "  - " + g + ": "; bool first = true; for (auto* t : in(g)) { w.out += (first ? "[" : ", [") + t->name + "](#" + anchor(t->name) + ")"; first = false; } w.out += "\n"; }
    w.out += "- [Script functions](#script-functions)\n"; std::vector<std::string> parts; for (auto& c : kCalls) if (parts.empty() || parts.back() != c.group) parts.push_back(c.group);
    for (auto& p : parts) w.out += "  - [" + p + "](#" + anchor(p) + ")\n";

    w.out += "\n## Objects and scenes\n\n### Object\n\nWhat every object has, even without components.\n\n"; { FieldReader r; Vec4 zero, one(1, 1, 1, 1); Angles6 none; bool off = false; std::string tag; r.Text("Tag", tag); r.Vector("Position", zero, 0); r.Planes("Rotation", none); r.Vector("Scale", one, 0); r.Bool("Seen Whole", off); w.Table("Object", r.all); }
    w.out += "### Scene settings\n\nShown in the Inspector while nothing is selected.\n\n"; { FieldReader r; Environment e; e.Reflect(r); w.Table("Scene", r.all); }

    FieldReader look; { Surface s; s.Reflect(look); }
    w.out += "### Look of a surface\n\nMaterials have these fields. So have MeshRenderer and ParticleSystem, as long as no material is chosen there. The Inspector leaves out those without effect.\n\n"; w.Table("Look", look.all);

    w.out += "## Components\n\nAdd them with **Add Component** in the Inspector. The box next to a component's name switches it off. Scripts reach every field: `self:set(\"Light\", \"Intensity\", 3)`.\n\n";
    for (auto& g : groups) for (auto* t : in(g)) {
        const char* about = Find(t->name, ""); if (!about) w.missing.push_back(t->name); w.out += "### " + t->name + "\n\n*" + g + ".* " + (about ? about : "") + "\n\n";
        auto c = t->create(); FieldReader r; c->Reflect(r); std::vector<Field> own; std::string other;
        for (auto& f : r.all) {
            const Field* same = nullptr; if (dynamic_cast<Drawable*>(c.get())) for (auto& l : look.all) if (l.name == f.name) same = &l;
            if (!same) own.push_back(f); else if (same->value != f.value) other += (other.empty() ? "" : ", ") + ("**" + f.name + "** " + f.value);
        }
        w.Table(t->name, own); if (!other.empty()) w.out += "Different defaults of its look: " + other + ".\n\n";
    }

    w.out += "## Script functions\n\nScripts are written in Lua. `self` is the object that the script is on; `object` below stands for it or any other object. The Script panel has examples under **Reference**; a click inserts them.\n"
        "The usual Lua functions and `math`, `string`, `table`, `coroutine` and `utf8` are there too. Files and the system are out of reach.\n";
    for (auto& p : parts) {
        w.out += "\n### " + p + "\n\n| Code | What it does |\n|---|---|\n"; for (auto& c : kCalls) if (p == c.group) w.out += "| `" + Cell(c.code) + "` | " + Cell(c.text) + " |\n";
        if (p != "Input") continue;
        w.out += "\n`e` has `action`, `phase`, `value` (0 to 1 for a trigger, -1 to 1 for a stick), `time` in seconds, `progress` (0 to 1 of the Hold time), `device` (`keyboard`, `mouse`, `gamepad` or `vr`) and, for gamepads, `controller` (`Xbox`, `PlayStation`, `Switch` or `other`).\n\nActions: ";
        for (size_t i = 0; i < Actions::Defaults().actions.size(); i++) w.out += (i ? ", `" : "`") + Actions::Defaults().actions[i].name + "`"; w.out += ", and those added in Window > Input.\n\nKeys: ";
        for (int i = 0; i < (int)Key::Count; i++) w.out += (i ? ", `" : "`") + std::string(Input::Name((Key)i)) + "`"; w.out += ".\n\nSticks and wheels, for `input.bind`: ";
        for (int i = 0; i < (int)Analog::Count; i++) w.out += (i ? ", `" : "`") + std::string(Input::Name((Analog)i)) + "`"; w.out += ".\n\nLetters go by position on the keyboard: `W` is the key labelled Z on AZERTY.\n";
    }
    w.out += "\n### Names of meshes\n\nFor `object.mesh` and `scene.spawn`: "; for (size_t i = 0; i < MeshNames().size(); i++) w.out += (i ? ", `" : "`") + MeshNames()[i] + "`"; w.out += ", and the models of the project.\n";

    for (auto& n : Scripts::Names()) { bool found = false; for (auto& c : kCalls) found |= Mentions(c.code, n) || Mentions(c.text, n); if (!found) w.missing.push_back(n); }
    for (auto& h : kHelp) if (*h.field && w.out.find("| **" + std::string(h.field) + "** |") == std::string::npos) w.missing.push_back(std::string(h.type) + " has no field " + h.field);
    return w;
}
}

std::string Reference::Meaning(const std::string& type, const std::string& field) { const char* t = Find(type, field); return t ? t : ""; }
std::string Reference::Text() { return Write().out; }
std::vector<std::string> Reference::Missing() { return Write().missing; }
