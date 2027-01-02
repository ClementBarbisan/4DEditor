// The built-in code editor for Lua scripts: tabs, syntax colours, live error checking and a reference.
#include "Editor.h"
#include "AssetFiles.h"
#include "../engine/Assets.h"
#include "../engine/CustomShader.h"
#include "../engine/Log.h"
#include "../engine/ShaderGraph.h"
#include "../engine/Script.h"
#include "CppProject.h"
#include "Icons.h"
#include "Platform.h"
#include "imgui_internal.h"
#include <cstring>
#include <filesystem>

namespace fs = std::filesystem;

struct Editor::OpenScript {
    struct Token { int begin, end; ImU32 color; };
    std::string name, text, saved;
    ScriptInfo info; double checkAt = 0;             // 0: checked already
    int cursor = 0, setCursor = -1, column = 0, line = 0;
    bool focus = false, select = true, open = true, indexed = false, warned = false;
    fs::file_time_type time;
    std::vector<Token> tokens; std::vector<int> lines;
    bool Modified() const { return text != saved; }
    void Index();
};

namespace {
// The panel edits scripts and shaders; the ending tells which one a file is.
bool IsShader(const std::string& name) { return Shaders::IsGraph(name) || (name.size() > 5 && name.compare(name.size() - 5, 5, ".hlsl") == 0); }
std::string FileOf(const std::string& name) { return (IsShader(name) ? Assets::Root() + "/shaders/" : Scripts::Folder() + "/") + name; }
fs::path PathOf(const std::string& name) { return fs::u8path(FileOf(name)); }
std::vector<std::string> AllFiles() { auto r = Scripts::List(); for (auto& n : Shaders::List()) r.push_back(Shaders::FileName(n)); return r; }   // graphs included

const char* const kKeywords[] = { "and", "break", "do", "else", "elseif", "end", "false", "for", "function", "goto", "if", "in", "local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while" };
const char* const kEngine[] = { "self", "scene", "input", "physics", "event", "sound", "ui", "game", "vec4", "hud", "after", "log", "print", "properties", "math", "string", "table", "awake", "on_enable", "on_disable", "start", "update", "on_collision", "on_collision_end", "on_trigger", "on_trigger_end", "on_animation_end", "on_state", "on_input", "on_arrive", "on_no_path", "on_joint_break" };
const char* const kHlslWords[] = { "bool", "break", "color", "const", "continue", "do", "else", "false", "float", "float2", "float3", "float3x3", "float4", "float4x4", "for", "if", "in", "inout", "int", "int2", "int3", "int4", "out", "property", "range", "return", "static", "struct", "texture", "Texture2D", "true", "uint", "vector", "void", "while" };
const char* const kHlslEngine[] = { "SurfaceInfo", "ScreenInfo", "surface", "fullscreen", "time", "Noise", "Fbm", "Hash", "SampleSurface", "ScreenColor", "ScreenDepth", "ScreenStencil", "ScreenWorld", "ScreenRay", "ToLinear", "ToScreen", "SkyColor", "gScreen", "gCamPos" };
template <size_t N> bool In(const char* const (&list)[N], const std::string& w) { for (auto* k : list) if (w == k) return true; return false; }

struct Hint { const char* group; const char* code; const char* help; };
const Hint kShaderReference[] = {
    { "Properties", "property float amount = 0.5 range(0, 1);\n", "A number that appears in the Inspector. The range is optional. Scripts change it with self:set(\"MeshRenderer\", \"amount\", 0.8)." },
    { "Properties", "property color tint = (1, 0.5, 0.2);\n", "A color. Other types: vector, with four numbers, and bool, with true or false." },
    { "Properties", "property texture image;\n", "An image from the project. Up to four per shader." },
    { "Material shaders", "void surface(inout SurfaceInfo s)\n{\n}\n", "Runs for every visible point of a surface. It starts with the look set in the material and may change it." },
    { "Material shaders", "s.color", "Surface color as linear light, a float3. Lighting is added afterwards." },
    { "Material shaders", "s.emission", "Light the surface gives off, a float3. Values above 1 are fine." },
    { "Material shaders", "s.roughness", "Also: s.specular, and s.unlit, which shows the color without lighting when it is 1." },
    { "Material shaders", "s.opacity", "0 to 1. Needs Blend set to Cutout, Transparent or Additive in the material." },
    { "Material shaders", "s.world", "4D position in the scene, a float4. s.position is the same in the object's own axes." },
    { "Material shaders", "s.normal", "4D direction of the surface in the scene. May be changed to fake bumps. s.localNormal is in the object's axes." },
    { "Material shaders", "s.facing", "1 where the surface faces the camera, 0 at its rim. s.distance is the distance to the camera." },
    { "Material shaders", "SampleSurface(image, s, 1)", "Wraps an image around the shape; the number is the size of one repeat. Returns a float4." },
    { "Fullscreen shaders", "float3 fullscreen(ScreenInfo s)\n{\n    return s.color;\n}\n", "Runs for every pixel of the finished image and returns its new color." },
    { "Fullscreen shaders", "s.uv", "Place in the image, from (0, 0) at the top left to (1, 1)." },
    { "Fullscreen shaders", "s.depth", "Distance along the view. The sky is at the far plane of the camera." },
    { "Fullscreen shaders", "s.stencil", "The Stencil Value written by the material that is visible here, or 0." },
    { "Fullscreen shaders", "ScreenColor(s.uv)", "The image at another place. Also: ScreenDepth, ScreenStencil, and ScreenWorld for the 4D position seen there." },
    { "Fullscreen shaders", "1 / gScreen.xy", "Size of one pixel, to look at neighbours: ScreenColor(s.uv + float2(1, 0) / gScreen.xy)." },
    { "Both", "time", "Seconds. Runs with the game, and always in the editor." },
    { "Both", "Noise(p)", "Smooth random value from 0 to 1 at a float4 position. Fbm(p) has finer detail." },
    { "Both", "lerp(a, b, k)", "Mixes two values. All other HLSL functions work as well: sin, frac, saturate, smoothstep, dot, length..." },
};
const Hint kReference[] = {
    { "Events", "function awake()\nend\n", "Runs once as soon as the object is there, before the start of any script, also if this script is switched off." },
    { "Events", "function on_enable()\nend\n", "Runs each time the script or its object is switched on, the first time right after awake." },
    { "Events", "function on_disable()\nend\n", "Runs each time the script or its object is switched off or destroyed, and when the scene ends." },
    { "Events", "function start()\nend\n", "Runs once when the game starts." },
    { "Events", "function update(dt)\nend\n", "Runs every frame. dt is the time since the last frame, in seconds." },
    { "Events", "function on_collision(other)\nend\n", "Something started touching this object. Both need a Collider." },
    { "Events", "function on_collision_end(other)\nend\n", "Something stopped touching this object." },
    { "Events", "function on_trigger(other)\nend\n", "Something went into a trigger. Without this function on_collision is called." },
    { "Events", "function on_trigger_end(other)\nend\n", "Something left the trigger." },
    { "Interface", "function on_click()\nend\n", "The UIButton on this object was clicked." },
    { "Interface", "function on_change(value)\nend\n", "The UISlider or UIToggle on this object was changed." },
    { "Interface", "self:set(\"UIText\", \"Text\", \"Hello\")", "Changes a field of a UI component. Texts can also show values by themselves: Lives: {lives}" },
    { "Interface", "scene.find(\"Window\").active = true", "Shows or hides a part of the interface with everything in it." },
    { "Interface", "if ui.is_open() then\nend\n", "True while there is something to click, such as a menu." },
    { "This object", "self.position", "World position, a vec4. Assign a whole vec4: self.position = vec4(0, 1, 0, 0). Changing only .x of it has no effect." },
    { "This object", "self:move(vec4(0, 1, 0, 0) * dt)", "Moves relative to where it is now." },
    { "This object", "self:rotate(\"XW\", 45 * dt)", "Turns by an angle in degrees, in the plane XY, XZ, YZ, XW, YW or ZW." },
    { "This object", "self.scale", "Size along each axis, a vec4. A single number works too: self.scale = 2." },
    { "This object", "self.rotation", "How it is turned in the world, six angles in degrees: self.rotation = { XY = 0, XW = 45 }." },
    { "This object", "self.color", "Colour as vec4(red, green, blue, 1), each from 0 to 1. Needs a MeshRenderer." },
    { "This object", "self.material = \"Bricks\"", "Shows a material from the project. Setting self.color afterwards changes only this object." },
    { "This object", "self:set(\"MeshRenderer\", \"Texture Offset\", vec4(scene.time(), 0, 0, 0))", "Slides the image along the object. Other objects with the same material stay as they are." },
    { "This object", "self.velocity", "Speed as a vec4. Needs a Rigidbody." },
    { "This object", "self:push(vec4(0, 5, 0, 0))", "Gives the object a kick; heavier objects react less. Needs a Rigidbody." },
    { "This object", "self.grounded", "True while standing on something. Needs a Rigidbody." },
    { "This object", "self.forward", "Direction it faces. Also: right, up, and ana (its +W direction)." },
    { "This object", "self.name", "Also: active, visible, mesh, parent, local_position, local_rotation, local_forward, local_right, local_up." },
    { "This object", "self:see_whole(-2, 2)", "Shows the object at full size between two W values, and lets it be touched there. self:see_whole(nil) turns that off." },
    { "Humanoids", "self:play_animation(\"Humanoid/Wave\", { loop = false })", "Every humanoid knows Humanoid/Idle, Walk, Run, Jump, Wave, Cheer, Dance, Sit and Arms Out, and the movements of other humanoids: self:play_animation(\"Robot/Kick\")." },
    { "Humanoids", "self:look(scene.find(\"Player\"))", "Head and neck turn to an object or a place. Call it in update to follow something. self:look(nil) lets go." },
    { "Humanoids", "self:reach(\"Right Hand\", other)", "The arm bends until the hand is at an object or a place, as far as it can. self:reach(\"Right Hand\", nil) lets go." },
    { "Humanoids", "self:bone(\"Head\")", "Where a part of the body is now, as a vec4. To make something move along with it, use a BoneAttachment component." },
    { "This object", "self:distance_to(other)", "4D distance between two objects." },
    { "This object", "self:destroy()", "Removes the object at the end of the frame." },
    { "This object", "self:get(\"Light\", \"Intensity\")", "Reads any Inspector field of any component." },
    { "This object", "self:set(\"Light\", \"Intensity\", 5)", "Changes any Inspector field of any component." },
    { "This object", "self:has(\"Rigidbody\")", "Whether it has a component. self:add(\"Rigidbody\") adds one." },
    { "This object", "self:find_child(\"Name\")", "Finds an object below this one. self:children() lists the direct ones." },
    { "This object", "other:send(\"open\", 1)", "Calls the function open(1) in the scripts of another object." },
    { "Physics", "local hit = physics.raycast(self.position, self.forward, 20)\nif hit then\n    log(hit.object.name, hit.point, hit.normal, hit.distance)\nend\n", "The first collider along a line, or nil. The number is the reach. Whatever the line starts inside is not hit, so a ray may start in the object itself." },
    { "Physics", "local hit = gizmos.raycast(self.position, self.forward, 20, { ignore = self }, 1)", "The same as physics.raycast, and shows the ray in the editor for 1 second. Also gizmos.line, ray, point, sphere and clear." },
    { "Physics", "physics.raycast(from, direction, 20, { ignore = self, triggers = true, radius = 0.2 })", "Options: ignore an object or a list of objects with all their children, also hit triggers, or sweep a ball instead of a point." },
    { "Physics", "for _, hit in ipairs(physics.raycast_all(from, direction, 20)) do\nend\n", "Everything along a line, nearest first." },
    { "Physics", "for _, object in ipairs(physics.overlap_sphere(self.position, 3, { ignore = self })) do\nend\n", "The objects with a collider inside or touching a hypersphere. Options: ignore, triggers." },
    { "Physics", "physics.overlap_box(center, vec4(2, 2, 2, 2), { rotation = { XW = 45 } })", "The same for a box, given by its edge lengths. Options: rotation, ignore, triggers." },
    { "Physics", "physics.raycast(self.position, self.forward, 20, { layers = \"Enemy, Wall\" })", "Hits only these collision layers. not_layers leaves some out. Both work for overlaps too." },
    { "Physics", "self:set(\"Collider\", \"Passes Through\", \"Player\")", "Lets it pass through colliders on this layer. The layer of a collider is its field Layer." },
    { "Physics", "local way, complete = physics.path(self, scene.find(\"Player\"))", "A way around walls, also along W: a list of places. complete is false if there is none to the end. Options: radius, height, step, cell, fly, along_w, ignore." },
    { "Physics", "self:go_to(scene.find(\"Player\"))", "Needs a Navigator. Also takes a place. self:stop_going() ends it, on_arrive() tells when it is there." },
    { "Physics", "physics.layers_collide(\"Player\", \"Ghost\", false)", "Two layers no longer collide, until the game ends. Without the last argument it only tells. The project's table is in Window > Collision Layers." },
    { "Physics", "local rope = self:add(\"Joint\")\nself:set(rope, \"Kind\", \"Rope\")\nself:set(rope, \"Connected To\", \"Hook\")\n", "Ties this object to another one. self:remove(rope) lets go. Other kinds: Hinge, Ball, Slider, Fixed, Spring." },
    { "Physics", "self:set(\"Joint\", \"Motor Speed\", -90)", "Turns a hinge the other way, if its Motor Force is above 0." },
    { "Physics", "self:is_touching(other)", "Whether the colliders of two objects touch right now, triggers included." },
    { "Physics", "self:touching()", "The list of all objects that touch this one right now." },
    { "Script events", "local opened = event(\"door_opened\")", "An event that every script in the scene reaches by its name. Keep it in a variable, or pass it to other scripts." },
    { "Script events", "opened:connect(function(door)\nend)", "Runs the function each time the event fires, until this script's object is destroyed. :once() runs it only the first time." },
    { "Script events", "opened:fire(self)", "Runs all connected functions, in any script, with these values. opened(self) does the same." },
    { "Script events", "scene.find(\"Door\"):event(\"opened\"):connect(function()\nend)", "An event that belongs to one object. The door fires its own with self:event(\"opened\"):fire()." },
    { "Script events", "local connection = opened:connect(on_open)\nconnection:disconnect()", "Stops listening." },
    { "Scene", "scene.find(\"Player\")", "The first object with that name, or nil. scene.find_all returns a list." },
    { "Scene", "scene.spawn{ mesh = \"24-Cell\", position = vec4(0, 5, 0, 0), physics = true }", "Creates an object. Also: name, scale, color, material, solid, script. mesh can be one of your 3D models." },
    { "Scene", "scene.find_with_tag(\"Enemy\")", "The first object with a tag; scene.find_all_with_tag gives a list of all. Tags are chosen at the top of the Inspector." },
    { "Scene", "scene.find_with_component(\"Rigidbody\")", "The first object with a component; scene.find_all_with_component gives a list of all." },
    { "Scene", "main_camera.forward", "main_camera is the object whose Camera shows the game, in every script." },
    { "Scene", "scene.spawn_prefab(\"Name\", vec4(0, 1, 0, 0))", "Creates a copy of a prefab from the project, or of an object if you give one instead of the name." },
    { "Scene", "scene.load(\"Islands\")", "Switches to another scene. Include it in the build. In a game with others, everyone goes there." },
    { "Scene", "scene.time()", "Seconds since the scene started." },
    { "Scene", "scene.set(\"Gravity\", vec4(0, -2, 0, 0))", "Changes a setting of the scene: Gravity, Fog Density, Ambient, Sky Top, Sky Horizon, Ground, Passthrough, Limit W, Lowest W or Highest W. scene.get reads it." },
    { "Scene", "scene.label(\"Here\", self)", "Shows a text at an object or place for this frame. A color can follow." },
    { "Scene", "materials.set(\"Name\", \"Emission\", 5)", "Changes a material for all objects that use it, until the game ends. materials.get reads a field." },
    { "Program", "app.pause(true)", "The game stands still; scripts and the interface go on with dt 0. app.pause(false) ends it, app.pause() tells whether it is paused." },
    { "Program", "app.speed(0.3)", "Slow motion. 1 is normal." },
    { "Program", "app.quit()", "Ends the game. In the editor it stops playing." },
    { "Program", "app.fullscreen(not app.fullscreen())", "Fills the screen or goes back to a window, in built games. app.size(1280, 720) changes the window." },
    { "Program", "saves.write(\"Slot 1\", { level = scene.name(), score = game.score, place = self.position })", "Keeps values after the game is closed. Returns false and the reason if that failed." },
    { "Program", "local saved = saves.read(\"Slot 1\")\nif saved then\n    game.score = saved.score\nend\n", "Reads them again, or nil. saves.list() names all, saves.delete(\"Slot 1\") removes one." },
    { "Results", "local file = results.new(\"Scores.csv\")\nresults.add(file, \"name,score\")\n", "Text files for people to read later: .csv, .txt or .json. new adds the date and time to the name, so that nothing is overwritten. add writes one line." },
    { "Results", "results.folder()", "Where the files are: Results in the project, or next to a built game. A game on the web offers them as a download." },
    { "Input", "input.down(\"Space\")", "True while an action or a key is held. Actions are the names in Window > Input, such as Jump. Keys: letters, 0 to 9, F1 to F12, Space, Shift, Ctrl, Enter, Up, MouseLeft, MouseMiddle, WheelUp, PadA, PadLB, VRX and so on. Letters go by position (W is Z on AZERTY)." },
    { "Input", "input.pressed(\"Jump\")", "True only in the frame in which the action or key begins." },
    { "Input", "input.on(\"Jump\", {\n    start = function(e) end,\n    progress = function(e) end,\n    cancel = function(e) end,\n})", "Calls functions when an action starts, in every frame while it lasts, and when it is let go. complete = ... runs when the Hold time of Window > Input is over. e.value, e.time (seconds), e.progress (0 to 1 of the Hold time), e.device (keyboard, mouse, gamepad, vr), e.controller (Xbox, PlayStation, Switch, other)." },
    { "Input", "local c = input.on(\"Jump\", \"start\", function(e) end)", "One phase only: start, progress, complete or cancel. c:disconnect() ends it." },
    { "Input", "function on_input(e)\n    if e.action == \"Jump\" and e.phase == \"start\" then end\nend\n", "Called for every action and phase." },
    { "Input", "local held, moved = input.value(\"Move W\")", "For actions that go two ways. held: -1 to 1 for keys and sticks, multiply it by dt. moved: how far mouse and wheel went in this frame; a notch of the wheel or 100 pixels are 1." },
    { "Input", "input.label(\"Jump\")", "What to press, for texts on the screen. It fits the device that was used last." },
    { "Input", "input.bind(\"Move W\", { \"E\", \"-Q\", \"Shift+Wheel\" })", "Changes the bindings. A minus goes the other way, Shift+ means only while Shift is held, *0.5 is half as strong. Built games remember it; the editor forgets it on Stop." },
    { "Input", "input.bindings(\"Jump\")", "The bindings as a table of texts." },
    { "Input", "local key = input.any()", "The key or button that was just pressed, or nil. input.any(true) also reports the wheel and sticks. For a menu that changes controls." },
    { "Input", "input.w_mode(\"steps\", 0.5)", "How the player moves along W: glide, steps or off, and how far a step goes. Without arguments it returns both." },
    { "Multiplayer", "if self.mine then\nend", "Whether this machine moves the object. Everyone runs every script, but only the owner's changes of place, rotation and size reach the others. Always true when playing alone, and for objects that are not shared." },
    { "Multiplayer", "if net.is_host() then\nend", "True on one machine only: the one that hosts. Also true when playing alone. Good for spawning enemies or counting down." },
    { "Multiplayer", "net.send(\"open\", 3)", "Sends a message to everyone, yourself included. Numbers, texts, booleans, vec4, tables and shared objects can go along. net.send_to(player, name, ...) reaches only one player." },
    { "Multiplayer", "net.on(\"open\", function(from, value)\nend)", "Runs the function when such a message arrives. from is the number of the player who sent it." },
    { "Multiplayer", "net.set(\"door open\", true)", "A value that everyone shares. Unlike messages, players who join later get it too. nil removes it." },
    { "Multiplayer", "net.get(\"door open\", false)", "The shared value, or the second one if it was never set." },
    { "Multiplayer", "net.on_change(\"door open\", function(value)\nend)", "Runs when the shared value changes, on every machine." },
    { "Multiplayer", "net.share(scene.spawn{ mesh = \"24-Cell\", position = vec4(0, 5, 0, 0), physics = true })", "Gives an object made by a script to everyone. Do it on one machine only, for example inside if net.is_host()." },
    { "Multiplayer", "net.take(other)", "Makes this machine the owner of a shared object. net.owner(other) is the number of the present one." },
    { "Multiplayer", "for _, p in ipairs(net.players()) do\n    hud(p.id .. \" \" .. p.name)\nend", "Everyone in the game: id, name, ping in seconds and object. net.me() is your own number, net.player(2) the object of player 2." },
    { "Multiplayer", "event(\"player_joined\"):connect(function(id)\nend)", "Fires when somebody joins; player_left when somebody leaves." },
    { "Multiplayer", "local ok, problem = net.host()", "Lets others join over the network. net.join(\"192.168.1.5\") joins such a game, net.leave() ends it, net.state() is alone, hosting, joining, joined or failed. Built games have buttons for this in their menu." },
    { "VR", "vr.is_active()", "True while the game is shown in a headset." },
    { "VR", "local pos, forward, up = vr.head()", "Where the player's head is and which way it looks. nil when it is not tracked." },
    { "VR", "local pos, forward, up = vr.hand(\"left\")", "The same for a hand. vr.aim(\"right\") gives the pose for pointing at things." },
    { "VR", "vr.trigger(\"right\")", "How far the trigger is pressed, 0 to 1. vr.grip(\"right\") does the same for the grip button." },
    { "VR", "local x, y = vr.stick(\"left\")", "Where a stick points, -1 to 1." },
    { "VR", "vr.button(\"a\")", "True while held: a, b, x, y, left_stick, right_stick, menu." },
    { "VR", "vr.is_bare(\"right\")", "True while the headset sees this hand without a controller." },
    { "VR", "vr.pinch(\"right\", \"index\")", "How firmly the thumb touches a finger, 0 to 1: index, middle, ring or little. With a controller, index is the trigger." },
    { "VR", "local pos, forward, up = vr.finger(\"right\", \"index\")", "Where a fingertip of a bare hand is, or nil: thumb, index, middle, ring, little. Also: palm, wrist." },
    { "VR", "vr.passthrough()", "True while the player sees their real room behind the scene." },
    { "VR", "for i, part in ipairs(vr.room()) do ... end", "What the scan of the real room contains: part.label (FLOOR, WALL_FACE, TABLE, ...), part.position and part.size. Empty without a scan." },
    { "VR", "vr.scan_room()", "Asks the player to scan the room with the headset." },
    { "VR", "vr.vibrate(\"right\", 0.5, 0.1)", "Shakes a controller: strength 0 to 1, then seconds." },
    { "This object", "self:start_particles()", "Starts the object's Particle System again. self:stop_particles() lets the last ones fade away." },
    { "Events", "function on_animation_end(clip)\nend\n", "An animation that plays once has reached its end. clip is its name." },
    { "Events", "function on_state(state, before)\nend\n", "The animation states went on to another state." },
    { "Events", "self:set_animation_value(\"Jump\")", "Sets off a trigger of the animation states. For numbers and switches, add the value: self:set_animation_value(\"Angry\", true)." },
    { "Events", "if self:animation_state() == \"Attack\" then\nend\n", "The present animation state. self:set_animation_state(\"Attack\") goes there at once." },
    { "Events", "function on_arrive()\nend\n", "The Navigator of this object has reached its target. on_no_path() is called when there is no way." },
    { "Events", "function on_joint_break()\nend\n", "A Joint of this object broke." },
    { "This object", "self:play_animation(\"Walk\", 0.3)", "Plays an animation of the 3D model or of the project, here fading in for 0.3 seconds. Calling it again while it plays changes nothing." },
    { "This object", "self:play_animation(\"Open\", { loop = false, speed = 2, restart = true })", "The same with options: fade, speed (negative plays backwards), loop (true, false or \"pingpong\"), restart." },
    { "This object", "self:stop_animation()", "Everything stays as it is at that moment. With a name: only that animation." },
    { "This object", "self:is_playing_animation(\"Walk\")", "Whether this animation plays now; without a name: any." },
    { "This object", "self:animations()", "The names of all animations that this object can play." },
    { "Sounds", "sound.play(\"Bell\")", "Plays a sound of the project, the same in both ears. Options: volume, pitch, loop, fade (seconds), group (effects, music, voices or interface), at (a place or an object), near, far, muffling, walls." },
    { "Sounds", "sound.play(\"Bell\", { at = vec4(0, 1, 0, 0), volume = 0.8, pitch = 1.2 })", "Plays it at a place in the world: quieter with distance in all four directions, muffled along W, and blocked by walls." },
    { "Sounds", "self:play_sound(\"Bell\")", "Plays a sound that moves with the object. Without a name: the sound of its AudioSource. Takes the same options." },
    { "Sounds", "self:stop_sound(0.5)", "Stops all sounds of the object, here fading out for half a second." },
    { "Sounds", "local music = sound.play(\"Music\", { loop = true })\nmusic.volume = 0.5\nmusic:stop(2)", "What play returns can be changed later: volume, pitch, position. music.time is where it is, music:is_playing() whether it still plays." },
    { "Sounds", "sound.volume(\"music\", 0.5)", "The volume of one group: effects, music, voices or interface. Without a number: what it is now." },
    { "Sounds", "sound.volume(0.5)", "The volume of everything; without a number: what it is now. sound.stop_all() stops every sound, sound.list() names them." },
    { "This object", "self:remove(\"Light\")", "Removes a component. self:components() lists them; a second one of a kind is called \"Light 2\"." },
    { "This object", "self.parent = other", "Puts the object below another one; nil moves it to the top. It stays where it is." },
    { "This object", "self:attach(scene.find(\"Player\"), \"Right Hand\")", "Moves along with a bone of a model. self:detach() lets go." },
    { "This object", "self.spin = { XZ = 90 }", "How fast its Rigidbody turns, in degrees per second for each plane." },
    { "This object", "self:seek_animation(\"Open\", 1.5)", "Jumps to a moment of an animation. local now, length = self:animation_time(\"Open\") tells where it is." },
    { "This object", "self:emit(20)", "Sends out this many particles at once." },
    { "This object", "self:set(\"MeshRenderer\", \"speed\", 3)", "Also changes a property of the object's shader, by its name in the shader. self:get reads it." },
    { "Input", "local x, y = input.mouse()", "Mouse movement in this frame." },
    { "Game", "game.score = game.score + 1", "The score. Any other name works too, for numbers: game.keys = 2. Kept when the scene changes." },
    { "Game", "hud(\"Hello\")", "Shows a line of text on screen for this frame." },
    { "Game", "after(2, function() end)", "Runs a function once, after a number of seconds." },
    { "Game", "log(self.position)", "Writes to the Console." },
    { "Vectors", "vec4(x, y, z, w)", "Supports + - * /, .length, :normalized() and :dot(v)." },
    { "Vectors", "scene.spawn_prefab(\"Sparks\", hit.point, hit.normal:as_up())", "as_up() is the rotation whose top points that way, as_forward() the one whose front does. For an object that is there: self.up = normal, self.forward = direction." },
};

struct EditContext { Editor* editor; std::string* text; int* cursor; int* setCursor; };
int OnEdit(ImGuiInputTextCallbackData* d) {
    auto& c = *(EditContext*)d->UserData;
    if (d->EventFlag == ImGuiInputTextFlags_CallbackResize) { c.text->resize(d->BufTextLen); d->Buf = c.text->data(); return 0; }
    if (d->EventFlag == ImGuiInputTextFlags_CallbackEdit && d->CursorPos > 0) {
        int p = d->CursorPos; char last = d->Buf[p - 1];
        if (last == '\t' && ImGui::IsKeyPressed(ImGuiKey_Tab)) { d->DeleteChars(p - 1, 1); d->InsertChars(p - 1, "    "); }
        else if (last == '\n' && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))) {
            int b = p - 1; while (b > 0 && d->Buf[b - 1] != '\n') b--;             // keep the indentation of the line above
            std::string line(d->Buf + b, d->Buf + p - 1), indent = line.substr(0, std::min(line.find_first_not_of(" \t"), line.size()));
            size_t e = line.find_last_not_of(" \t\r"); std::string t = e == std::string::npos ? "" : line.substr(indent.size(), e + 1 - indent.size());
            auto ends = [&](const char* w) { size_t n = strlen(w); return t.size() >= n && t.compare(t.size() - n, n, w) == 0 && (t.size() == n || !isalnum((unsigned char)t[t.size() - n - 1])); };
            bool function = t.find("function") != std::string::npos && !t.empty() && t.back() == ')' && t.find(" end") == std::string::npos;
            if (ends("then") || ends("do") || ends("else") || ends("repeat") || (!t.empty() && t.back() == '{') || function) indent += "    ";
            if (!indent.empty()) d->InsertChars(p, indent.c_str());
        }
    }
    if (*c.setCursor >= 0) { d->CursorPos = d->SelectionStart = d->SelectionEnd = std::min(*c.setCursor, d->BufTextLen); *c.setCursor = -1; }
    *c.cursor = d->CursorPos;
    return 0;
}
}

// Splits the text into lines and coloured tokens.
void Editor::OpenScript::Index() {
    indexed = true; tokens.clear(); lines = { 0 };
    const std::string& s = text; int n = (int)s.size(); bool hlsl = IsShader(name);
    for (int i = 0; i < n; i++) if (s[i] == '\n') lines.push_back(i + 1);
    const ImU32 comment = IM_COL32(106, 150, 100, 255), string = IM_COL32(222, 160, 120, 255), number = IM_COL32(180, 210, 160, 255), keyword = IM_COL32(200, 140, 235, 255), engine = IM_COL32(110, 190, 240, 255), plain = IM_COL32(220, 223, 230, 255), call = IM_COL32(225, 215, 150, 255);
    auto word = [&](int i) { return isalnum((unsigned char)s[i]) || s[i] == '_'; };
    auto longBracket = [&](int i) {                  // end of [[...]] or [==[...]==] starting at i, or -1
        int k = i + 1, eq = 0; while (k < n && s[k] == '=') { k++; eq++; }
        if (k >= n || s[i] != '[' || s[k] != '[') return -1;
        size_t e = s.find("]" + std::string(eq, '=') + "]", k); return e == std::string::npos ? n : (int)e + eq + 2;
    };
    for (int i = 0; i < n;) {
        int b = i; ImU32 col = plain;
        if (hlsl && s[i] == '/' && i + 1 < n && (s[i + 1] == '/' || s[i + 1] == '*')) { i = (int)(s[i + 1] == '/' ? std::min(s.find('\n', i), (size_t)n) : std::min(s.find("*/", i + 2), (size_t)n - 2) + 2); col = comment; }
        else if (hlsl && s[i] == '#') { i = (int)std::min(s.find('\n', i), (size_t)n); col = string; }
        else if (!hlsl && s[i] == '-' && i + 1 < n && s[i + 1] == '-') {
            int e = i + 2 < n ? longBracket(i + 2) : -1;
            i = e >= 0 ? e : (int)std::min(s.find('\n', i), (size_t)n); col = comment;
        } else if (s[i] == '"' || s[i] == '\'') {
            char q = s[i++]; while (i < n && s[i] != q && s[i] != '\n') i += s[i] == '\\' && i + 1 < n ? 2 : 1;
            if (i < n && s[i] == q) i++;
            i = std::min(i, n); col = string;
        } else if (!hlsl && s[i] == '[' && longBracket(i) >= 0) { i = longBracket(i); col = string; }
        else if (isdigit((unsigned char)s[i])) { while (i < n && (word(i) || s[i] == '.')) i++; col = number; }
        else if (word(i)) {
            while (i < n && word(i)) i++;
            std::string w = s.substr(b, i - b); bool member = b > 0 && (s[b - 1] == '.' || s[b - 1] == ':');
            int k = i; while (k < n && s[k] == ' ') k++;
            col = member ? (k < n && s[k] == '(' ? call : plain) : (hlsl ? In(kHlslWords, w) : In(kKeywords, w)) ? keyword : (hlsl ? In(kHlslEngine, w) : In(kEngine, w)) ? engine : k < n && s[k] == '(' ? call : plain;
        } else { while (i < n && !word(i) && !strchr("-\"'[/#", s[i])) i++; if (i == b) i++; }
        tokens.push_back({ b, i, col });
    }
}

ScriptInfo Editor::CheckCode(const std::string& name, const std::string& text) {
    if (!IsShader(name)) return Scripts::Check(text, name);
    ScriptInfo i; i.ok = renderer->CheckShader(name.substr(0, name.size() - 5), Shaders::Parse(text), i.error, i.line); return i;
}

Editor::Editor() = default;
Editor::~Editor() = default;

bool Editor::AnyScriptModified() const { if (AnyGraphModified()) return true; for (auto& s : scripts) if (s->Modified()) return true; return false; }
bool Editor::SaveAllScripts() { bool ok = true; for (auto& s : scripts) if (s->Modified()) ok &= SaveScript(*s); return SaveAllGraphs() && ok; }

void Editor::RenameOpenScripts(const Rename& r) {
    auto now = [&](std::string& n) { const std::string full = Assets::Root() + (IsShader(n) ? "/shaders/" : "/scripts/"); if (!n.empty()) n = r.MapPath(full + n).substr(full.size()); }; for (auto& s : scripts) { if (const std::string old = s->name; now(s->name), s->name != old) s->select = true; } now(activeScript);
}
void Editor::CloseDeletedScripts(const std::string& path) { scripts.erase(std::remove_if(scripts.begin(), scripts.end(), [&](auto& s) { return AssetFiles::Within(FileOf(s->name), path); }), scripts.end()); }
void Editor::ReadUnsaved(Recovered& r) const { for (auto& s : scripts) if (s->Modified()) r.scripts.push_back({ s->name, s->text }); for (auto& g : UnsavedGraphs()) r.graphs.push_back(g); }
void Editor::OpenUnsaved(const Recovered& r) { for (auto& [n, text] : r.scripts) { OpenScriptFile(n); for (auto& s : scripts) if (s->name == n) { s->text = text; s->indexed = false; s->info = CheckCode(n, text); } } for (auto& g : r.graphs) OpenUnsavedGraph(g.first, g.second); }
void Editor::OpenScriptFile(const std::string& name, int line) {
    if (Shaders::IsGraph(name)) { OpenGraphFile(name.substr(0, name.size() - 8)); return; }
    OpenScript* s = nullptr; for (auto& o : scripts) if (o->name == name) s = o.get();
    if (!s) {
        auto n = std::make_unique<OpenScript>(); n->name = name; std::error_code ec;
        if (!ReadTextFile(FileOf(name), n->text)) { LOG_ERROR("Could not open script %s", name.c_str()); return; }
        n->text.erase(std::remove(n->text.begin(), n->text.end(), '\r'), n->text.end());
        n->saved = n->text; n->time = fs::last_write_time(PathOf(name), ec); n->info = CheckCode(name, n->text);
        scripts.push_back(std::move(n)); s = scripts.back().get();
    }
    s->select = true; focusTab = "Script"; focusDelay = 2;   // after the click that asked for it has been handled
    if (line > 0) {
        if (!s->indexed) s->Index();
        s->setCursor = s->lines[std::min(line, (int)s->lines.size()) - 1]; s->focus = true;
    }
}

bool Editor::SaveScript(OpenScript& s) {
    std::error_code ec;
    if (!WriteTextFile(FileOf(s.name), s.text)) { LOG_ERROR("Could not write script %s", s.name.c_str()); return false; }
    s.saved = s.text; s.time = fs::last_write_time(PathOf(s.name), ec); s.info = CheckCode(s.name, s.text); s.checkAt = 0; s.warned = false;
    ReloadScript(s.name);
    return true;
}

// While the game runs, objects using a changed script start it afresh.
void Editor::ReloadScript(const std::string& name) {
    if (IsShader(name)) { if (Shaders::Refresh()) thumbnails.clear(); return; }
    if (play == Play::Stopped) return;
    int n = 0;
    scene.ForEach([&](GameObject& o) { for (auto& c : o.components) if (auto* l = dynamic_cast<LuaScript*>(c.get())) if (l->script == name) { l->Restart(); n++; } });
    if (n) LOG_INFO("Reloaded %s on %d object%s", name.c_str(), n, n == 1 ? "" : "s");
}

void Editor::AttachScript(GameObject& o, const std::string& name) {
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".cpp") == 0) { AttachCppScript(o, FileOf(name)); return; }
    auto* c = o.Add<LuaScript>(); c->script = name; c->SyncProperties(); Changed(); }

// Opens the script named in an error such as "Spin.lua:12: ...".
bool Editor::OpenScriptFromMessage(const std::string& m, bool dryRun) {
    std::string best; int line = 0; size_t at = std::string::npos;
    for (auto& n : AllFiles()) {
        size_t p = m.find(n + ":");
        if (p == std::string::npos || !isdigit((unsigned char)m[std::min(p + n.size() + 1, m.size() - 1)])) continue;
        if (p < at || (p == at && n.size() > best.size())) { at = p; best = n; line = atoi(m.c_str() + p + n.size() + 1); }
    }
    if (best.empty()) return false;
    if (!dryRun) OpenScriptFile(best, line);
    return true;
}

void Editor::NewScriptDialog() {
    if (openNewScript) { ImGui::OpenPopup("###New Script"); openNewScript = false; }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    const bool cpp5 = newKind == 5; bool graph = newKind > 2 && !cpp5; std::string ending = cpp5 ? ".cpp" : graph ? ".graph4d" : newKind ? ".hlsl" : ".lua";
    if (!ImGui::BeginPopupModal(newKind ? cpp5 ? "New C++ Script###New Script" : graph ? "New Shader Graph###New Script" : newKind == 1 ? "New Material Shader###New Script" : "New Fullscreen Shader###New Script" : "New Script###New Script", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 18);
    bool enter = ImGui::InputText("Name", newScriptName, sizeof newScriptName, ImGuiInputTextFlags_EnterReturnsTrue);
    std::string name = newScriptName; if (name.size() > ending.size() && name.substr(name.size() - ending.size()) == ending) name.resize(name.size() - ending.size());
    bool valid = !name.empty() && name[0] != '.' && name[0] != ' ' && name.back() != ' ' && name.back() != '.';
    for (char c : name) valid &= !strchr("<>:\"/\\|?*", c) && (unsigned char)c >= 32;
    std::error_code ec; bool exists = valid && (fs::exists(PathOf(name + ending), ec) || (newKind && !cpp5 && (fs::exists(PathOf(name + ".hlsl"), ec) || fs::exists(PathOf(name + ".graph4d"), ec))));
    if (cpp5) { valid = CppProject::GoodName(name); exists |= valid && fs::exists(PathOf(name + ".h"), ec); for (auto& t : ComponentTypes()) exists |= valid && !_stricmp(t.name.c_str(), name.c_str()); }
    GameObject* target = newKind && !cpp5 ? nullptr : Primary();
    if (target) ImGui::Checkbox(("Attach to '" + target->name + "'").c_str(), &attachNewScript);
    if (exists) ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), cpp5 ? "A script or component with this name already exists." : "A file with this name already exists.");
    else if (!valid && !name.empty()) ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), cpp5 ? "Use letters, digits and _ only, and no word of C++ or the engine, such as class or Input." : "Names cannot contain < > : \" / \\ | ? *");
    ImGui::BeginDisabled(!valid || exists); bool create = ImGui::Button("Create"); ImGui::EndDisabled();
    ImGui::SameLine(); bool close = ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape);
    if ((create || enter) && valid && !exists) {
        name += ending; close = true;
        if (cpp5) CreateCppScript(name.substr(0, name.size() - 4), attachNewScript ? target : nullptr);
        else if (WriteTextFile(FileOf(name), newKind == 0 ? std::string(Scripts::kTemplate) : graph ? ShaderGraph::New(newKind == 4).Save() : newKind == 1 ? Shaders::kSurfaceTemplate : Shaders::kFullscreenTemplate)) {
            Shaders::Refresh();
            if (target && attachNewScript) AttachScript(*target, name);
            OpenScriptFile(name);
        } else LOG_ERROR("Could not create script %s", name.c_str());
    }
    if (close) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void Editor::ScriptPanel() {
    if (auto* sv = ImGui::FindWindowByName("Scene")) if (sv->DockId) ImGui::SetNextWindowDockID(sv->DockId, ImGuiCond_FirstUseEver);
    // Files changed by another program are picked up, unless they also have edits here.
    static double nextLook = 0; double now = ImGui::GetTime();
    if (now > nextLook) {
        nextLook = now + 1;
        for (auto& s : scripts) {
            std::error_code ec; auto t = fs::last_write_time(PathOf(s->name), ec); std::string text;
            if (ec || t == s->time) continue;
            if (s->Modified()) { if (!s->warned) LOG_WARN("%s was changed outside the editor. Saving here will replace that version.", s->name.c_str()); s->warned = true; s->time = t; continue; }
            if (!ReadTextFile(FileOf(s->name), text)) continue;
            text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
            s->text = s->saved = text; s->time = t; s->indexed = false; s->info = CheckCode(s->name, text); ReloadScript(s->name);
            ImGui::ClearActiveID();
        }
    }
    bool visible = ImGui::Begin("Script");
    scriptFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    if (!visible) { ImGui::End(); return; }

    if (ImGui::Button(ICON_ADD " New")) OpenNewScript(false);
    ImGui::SameLine();
    if (ImGui::Button(ICON_FOLDER " Open")) ImGui::OpenPopup("open");
    if (ImGui::BeginPopup("open")) {
        auto list = AllFiles(); if (list.empty()) ImGui::TextDisabled("There are no scripts yet");
        for (auto& n : list) if (ImGui::MenuItem(n.c_str())) OpenScriptFile(n);
        ImGui::EndPopup();
    }
    OpenScript* cur = nullptr; for (auto& s : scripts) if (s->name == activeScript) cur = s.get();
    ImGui::SameLine(); ImGui::BeginDisabled(!cur || !cur->Modified());
    if (ImGui::Button(ICON_SAVE " Save")) SaveScript(*cur);
    ImGui::SetItemTooltip("Ctrl+S. While the game runs, saving restarts this script right away."); ImGui::EndDisabled();
    GameObject* target = Primary(); bool attached = false;
    if (target && cur) for (auto& c : target->components) if (auto* l = dynamic_cast<LuaScript*>(c.get())) attached |= l->script == cur->name;
    if (!cur || !IsShader(cur->name)) {
    ImGui::SameLine(); ImGui::BeginDisabled(!cur || !target || attached);
    if (ImGui::Button((attached ? "Attached to " + target->name : target ? "Attach to " + target->name : std::string("Attach to selection")).c_str())) AttachScript(*target, cur->name);
    ImGui::EndDisabled();
    }
    ImGui::SameLine(); ImGui::Checkbox("Reference", &showReference);

    if (scripts.empty()) {
        ImGui::Spacing(); ImGui::TextWrapped("Scripts give objects behaviour. Create one, attach it to an object, and press Play. No rebuild is needed.");
        activeScript.clear(); ImGui::End(); return;
    }
    if (scriptFocused && cur && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S) && cur->Modified()) SaveScript(*cur);

    if (ImGui::BeginTabBar("files", ImGuiTabBarFlags_FittingPolicyScroll)) {
        for (auto& p : scripts) {
            OpenScript& s = *p; ImGui::PushID(s.name.c_str());
            ImGuiTabItemFlags f = (s.Modified() ? ImGuiTabItemFlags_UnsavedDocument : 0) | (s.select ? ImGuiTabItemFlags_SetSelected : 0); s.select = false;
            if (ImGui::BeginTabItem(s.name.c_str(), &s.open, f)) { activeScript = s.name; CodeEditor(s); ImGui::EndTabItem(); }
            ImGui::PopID();
        }
        ImGui::EndTabBar();
    }
    for (auto& s : scripts) if (!s->open && s->Modified() && closingScript.empty()) { closingScript = s->name; ImGui::OpenPopup("Close script"); }
    if (ImGui::BeginPopupModal("Close script", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        OpenScript* s = nullptr; for (auto& o : scripts) if (o->name == closingScript) s = o.get();
        ImGui::Text("Save changes to %s first?", closingScript.c_str()); bool done = !s;
        if (ImGui::Button("Save") && s) done = SaveScript(*s);
        ImGui::SameLine(); if (ImGui::Button("Don't Save") && s) { s->text = s->saved; done = true; }
        ImGui::SameLine(); if (ImGui::Button("Cancel") && s) { s->open = true; done = true; }
        if (done) { closingScript.clear(); ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    } else closingScript.clear();
    scripts.erase(std::remove_if(scripts.begin(), scripts.end(), [](auto& s) { return !s->open && !s->Modified(); }), scripts.end());
    ImGui::End();
}

void Editor::CodeEditor(OpenScript& s) {
    float em = ImGui::GetFontSize(), footer = ImGui::GetFrameHeightWithSpacing(), side = showReference ? em * 19 : 0;
    ImVec2 avail = ImGui::GetContentRegionAvail(); if (avail.x < em * 40) side = 0;
    ImFont* code = ImGui::GetIO().Fonts->Fonts.Size > 1 ? ImGui::GetIO().Fonts->Fonts[1] : nullptr;
    ImGui::PushFont(code, 0);
    float fs_ = ImGui::GetFontSize(), digits = ImGui::CalcTextSize("0000").x + 14;
    ImVec2 size(std::max(avail.x - side - digits - (side > 0 ? 8 : 0), 50.0f), std::max(avail.y - footer, 50.0f)), corner = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(ImVec2(corner.x + digits, corner.y));

    if (s.focus) { ImGui::SetKeyboardFocusHere(); s.focus = false; }
    EditContext ctx{ this, &s.text, &s.cursor, &s.setCursor };
    ImGuiID id = ImGui::GetID("##code");
    ImGui::PushStyleColor(ImGuiCol_InputTextCursor, IM_COL32_WHITE); ImGui::PushStyleColor(ImGuiCol_Text, 0);   // the coloured text is drawn below
    bool changed = ImGui::InputTextMultiline("##code", s.text.data(), s.text.capacity() + 1, size,
        ImGuiInputTextFlags_AllowTabInput | ImGuiInputTextFlags_CallbackResize | ImGuiInputTextFlags_CallbackEdit | ImGuiInputTextFlags_CallbackAlways, OnEdit, &ctx);
    ImGui::PopStyleColor(2);
    if (changed) { s.indexed = false; s.checkAt = ImGui::GetTime() + 0.4; }
    if (!s.indexed) s.Index();
    if (s.checkAt > 0 && ImGui::GetTime() > s.checkAt) { s.checkAt = 0; s.info = CheckCode(s.name, s.text); }

    ImGuiWindow* child = nullptr; for (auto* w : GImGui->Windows) if (w->ChildId == id && w->WasActive) child = w;
    if (child) {
        ImGuiInputTextState* st = ImGui::GetInputTextState(id); bool active = st && ImGui::GetActiveID() == id;
        ImVec2 at(child->Pos.x + ImGui::GetStyle().FramePadding.x - (active ? st->Scroll.x : 0), child->Pos.y + ImGui::GetStyle().FramePadding.y - child->Scroll.y);
        int n = (int)s.lines.size(), first = std::clamp((int)((child->Pos.y - at.y) / fs_) - 1, 0, n - 1), last = std::min(n, first + (int)(child->Size.y / fs_) + 3);
        ImDrawList* dl = child->DrawList; ImRect clip = child->InnerClipRect;
        dl->PushClipRect(clip.Min, clip.Max, true);
        ImDrawList* gutter = ImGui::GetWindowDrawList();
        gutter->PushClipRect(corner, ImVec2(corner.x + digits, corner.y + size.y), true);
        int cursorLine = (int)(std::upper_bound(s.lines.begin(), s.lines.end(), s.cursor) - s.lines.begin()) - 1;
        s.line = cursorLine + 1; s.column = s.cursor - s.lines[cursorLine] + 1;
        size_t t = std::lower_bound(s.tokens.begin(), s.tokens.end(), s.lines[first], [](auto& k, int p) { return k.end <= p; }) - s.tokens.begin();
        for (int l = first; l < last; l++) {
            float y = at.y + l * fs_, x = at.x; char num[16]; snprintf(num, sizeof num, "%d", l + 1);
            bool bad = !s.info.ok && s.info.line == l + 1;
            gutter->AddText(ImVec2(corner.x + digits - 10 - ImGui::CalcTextSize(num).x, y), bad ? IM_COL32(255, 110, 100, 255) : l == cursorLine ? IM_COL32(200, 203, 215, 255) : IM_COL32(100, 104, 120, 255), num);
            if (bad) dl->AddRectFilled(ImVec2(clip.Min.x, y), ImVec2(clip.Max.x, y + fs_), IM_COL32(220, 60, 50, 60));
            int begin = s.lines[l], end = l + 1 < n ? s.lines[l + 1] - 1 : (int)s.text.size();
            while (t < s.tokens.size() && s.tokens[t].end <= begin) t++;
            for (size_t k = t; k < s.tokens.size() && s.tokens[k].begin < end; k++) {
                const char *a = s.text.data() + std::max(begin, s.tokens[k].begin), *b = s.text.data() + std::min(end, s.tokens[k].end);
                if (a >= b) continue;
                dl->AddText(ImVec2(x, y), s.tokens[k].color, a, b); x += ImGui::GetFont()->CalcTextSizeA(fs_, FLT_MAX, 0, a, b).x;   // unlike ImGui::CalcTextSize, not rounded
            }
        }
        gutter->PopClipRect(); dl->PopClipRect();
    }
    ImGui::PopFont();

    if (side > 0) {
        ImGui::SetCursorScreenPos(ImVec2(corner.x + avail.x - side, corner.y));
        ImGui::BeginChild("reference", ImVec2(side, size.y), ImGuiChildFlags_Borders);
        ImGui::SetNextItemWidth(-FLT_MIN); ImGui::InputTextWithHint("##find", "Search the reference", referenceFilter, sizeof referenceFilter);
        const char* group = "";
        const Hint* list = IsShader(s.name) ? kShaderReference : kReference; size_t count = IsShader(s.name) ? std::size(kShaderReference) : std::size(kReference);
        for (size_t entry = 0; entry < count; entry++) {
            const Hint& r = list[entry];
            if (referenceFilter[0] && !ImStristr(r.code, nullptr, referenceFilter, nullptr) && !ImStristr(r.help, nullptr, referenceFilter, nullptr)) continue;
            if (strcmp(group, r.group)) { group = r.group; ImGui::SeparatorText(group); }
            std::string shown(r.code, strcspn(r.code, "\n"));
            ImGui::PushFont(code, 0); bool insert = ImGui::Selectable(shown.c_str()); ImGui::PopFont();
            if (ImGui::BeginItemTooltip()) { ImGui::PushTextWrapPos(em * 24); ImGui::TextUnformatted(r.help); ImGui::TextDisabled("Click to insert"); ImGui::PopTextWrapPos(); ImGui::EndTooltip(); }
            if (insert) {
                int p = std::min(s.cursor, (int)s.text.size()); s.text.insert(p, r.code);
                s.setCursor = p + (int)strlen(r.code); s.cursor = s.setCursor; s.focus = true; s.indexed = false; s.checkAt = ImGui::GetTime() + 0.1;
            }
        }
        ImGui::EndChild();
    }

    ImGui::SetCursorScreenPos(ImVec2(corner.x, corner.y + size.y + ImGui::GetStyle().ItemSpacing.y));
    ImGui::AlignTextToFramePadding();
    if (!s.info.ok) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.45f, 0.4f, 1));
        if (ImGui::Selectable((ICON_ERROR "  " + s.info.error).c_str(), false, 0, ImVec2(avail.x - em * 11, 0)) && s.info.line > 0) { s.setCursor = s.lines[std::min(s.info.line, (int)s.lines.size()) - 1]; s.focus = true; }
        ImGui::PopStyleColor(); ImGui::SetItemTooltip("Click to go to line %d", s.info.line);
    } else ImGui::TextDisabled("No errors found");
    ImGui::SameLine(avail.x - em * 9); ImGui::TextDisabled("Line %d, column %d", s.line, s.column);
}
