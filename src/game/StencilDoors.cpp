// Two doors in the first sample scene. Each leads to a world of its own, and both worlds are in the same empty corner of the plaza:
// their materials show only where a door has written its number into the stencil. StencilDoor.lua lets the player walk in.
#include "Behaviours.h"
#include "../engine/Script.h"
#include <string>

namespace {
const char* const kDoor = R"(-- A door into a world that is only visible through it.
--
-- The door has a place along W, like everything else. As you move ana or kata its opening shrinks, and at the distance "reach" it is closed.
-- Inside, moving that far along W leads out as well.
--
-- Below this object are:
--   Frame        the posts and the beam. They shrink together with the opening.
--   Doorway      fills the opening. Its material is "Write Invisibly": it draws nothing, but writes its Stencil Value on the screen.
--   World        everything behind the door. Its materials are "Show Inside" with the same value, so they show only where the Doorway is.
--   Everywhere   a box around the whole world, written like the Doorway. It is on while the player is inside, and then the world shows everywhere.
--   Walls        colliders of the world, on while the player is inside. From outside the place is empty.
-- Forward (blue axis) points into the world.
properties = {
    value = 1,          -- the Stencil Value of this world, different for each door
    width = 2.6,        -- of the opening
    height = 3.2,
    depth = 8,          -- of the world behind it
    reach = 3,          -- how far the door and its world go along W, to each side
}

local player, frame, doorway, world, everywhere, walls
local inside, before = false, nil

local function show()
    everywhere.active, walls.active = inside, inside
end

function start()
    player = scene.find("Player")
    frame = self:find_child("Frame")
    doorway, world = self:find_child("Doorway"), self:find_child("World")
    everywhere, walls = self:find_child("Everywhere"), self:find_child("Walls")
    game.inside_door = 0
    show()
end

function update(dt)
    local eye = vr.is_active() and vr.head() or player.position
    local way, f = eye - self.position, self.forward
    local deep = way:dot(f)                              -- how far behind the door the player is; negative in front of it
    local side = math.abs(way.x * f.z - way.z * f.x)
    local away = math.abs(way.w) / properties.reach       -- 0 at the W of the door, 1 where it ends
    local open = away < 1 and math.sqrt(1 - away * away) or 0    -- like the slices of a ball
    local was = inside
    if inside then
        inside = away < 1 and deep > 0 and deep < properties.depth + 1 and side < properties.depth / 2 + 1
    elseif before and before <= 0 and deep > 0 then      -- just went through the plane of the door: through the opening?
        inside = side < properties.width / 2 * open and way.y < properties.height * open and deep - before < 1
    end
    before = deep
    if inside ~= was then
        game.inside_door = inside and properties.value or 0
        show()
    end
    doorway.active = open > 0.02 and game.inside_door == 0 and deep <= 0 -- only from the front, and not from within another world
    world.active = doorway.active or inside              -- what nobody can see need not be drawn

    if inside then open = 1 end                          -- from within, the frame fills the hole in the painted sky
    if frame then frame.active = open > 0.02 end
    if frame and frame.active then frame.scale = vec4(open, open, 1, 1) end

    -- Thin, so that it does not stick out behind the frame when seen from the side. Close up it reaches into the world,
    -- so that it still fills the view while the camera passes through its front.
    local thick, size = deep > -0.7 and 0.6 or 0.02, doorway.scale
    local high = properties.height * math.max(open, 0.02)
    doorway.scale = vec4(properties.width * math.max(open, 0.02), high, thick, size.w)
    doorway.position = self.position + vec4(0, high / 2, 0, 0) + f * (thick / 2)
end
)";
const char* const kSky = R"(// A sky painted on the walls and the ceiling of a small room. It depends only on the direction in which you look, so the room seems endless.
property color top = (0.02, 0.02, 0.09);
property color horizon = (0.35, 0.12, 0.45);
property float stars = 1 range(0, 1);
property float clouds = 0.3 range(0, 1);

void surface(inout SurfaceInfo s)
{
    float3 ray = normalize(s.world.xyz - gCamPos.xyz);
    float up = saturate(ray.y);
    float3 c = lerp(horizon.rgb, top.rgb, pow(up, 0.5));
    float cloud = Fbm(float4(ray * 3, time * 0.03 + s.world.w * 0.1));
    c += horizon.rgb * clouds * smoothstep(0.45, 0.8, cloud) * 2;
    float3 cell = floor(ray * 60), at = frac(ray * 60) - 0.5;
    float star = step(0.985, Hash(float4(cell, 1))) * smoothstep(0.3, 0.05, length(at));
    c += star * stars * (0.6 + 0.4 * sin(time * 2 + cell.x * 7 + cell.y * 3));
    s.color = c; s.unlit = 1;
}
)";
const char* const kEmber = R"(// Dark rock with glowing cracks that move slowly.
property color glow = (1, 0.3, 0.05);
property float size = 0.9 range(0.1, 4);

void surface(inout SurfaceInfo s)
{
    float n = Fbm(float4(s.world.xyz * size, s.world.w * size + time * 0.05));
    float crack = 1 - smoothstep(0, 0.045, abs(n - 0.5));
    s.color = lerp(float3(0.05, 0.035, 0.035), float3(0.12, 0.07, 0.06), n);
    s.emission = glow.rgb * crack * (1.6 + 0.5 * sin(time + n * 20));
    s.roughness = 0.9; s.specular = 0.03;
}
)";
void WriteMissing(const std::string& file, const std::string& text) { std::string old; if (!ReadTextFile(file, old)) WriteTextFile(file, text); }

GameObject* Piece(Scene& s, const char* name, const char* mesh, Vec4 pos, Vec4 scale, const char* material, GameObject* parent) {
    auto* o = s.Create(name, parent); o->transform.position = pos; o->transform.scale = scale;
    auto* m = o->Add<MeshRenderer>(); m->mesh = mesh; m->material = material; m->castShadow = false; m->outline = false; return o;      // its shadow would fall on the plaza
}
constexpr float kReach = 3, kWide = kReach * 2, kHalf = 3.7f, kOpen = 1.3f, kHigh = 3.2f, kTop = 6, kStart = 0.25f, kEnd = 7.7f;      // the world in the door's own axes; kWide is along W, as "reach" in the script
GameObject* Door(Scene& s, const char* name, Vec4 pos, float turn, Vec4 color, int value, const std::string& look) {
    auto* door = s.Create(name); door->transform.position = pos; door->transform.rotation = RotatePlane(XZ, turn * kDeg);
    auto* group = s.Create("Frame", door); auto frame = [&](const char* n, Vec4 p, Vec4 size) { auto* o = s.Create(n, group); o->transform.position = p; o->transform.scale = size; auto* m = o->Add<MeshRenderer>(); m->mesh = "Tesseract"; m->color = m->emissive = color; m->emission = 0.6f; m->roughness = 0.4f; o->Add<Collider>(); };
    frame("Post", { -kOpen - 0.15f, kHigh / 2, 0, 0 }, { 0.3f, kHigh, 0.3f, kWide }); frame("Post", { kOpen + 0.15f, kHigh / 2, 0, 0 }, { 0.3f, kHigh, 0.3f, kWide }); frame("Lintel", { 0, kHigh + 0.15f, 0, 0 }, { kOpen * 2 + 0.6f, 0.3f, 0.3f, kWide });
    Piece(s, "Doorway", "Tesseract", { 0, kHigh / 2, 0.01f, 0 }, { kOpen * 2, kHigh, 0.02f, kWide }, (look + " Door").c_str(), door);
    const float middle = (kStart + kEnd) / 2, length = kEnd - kStart, side = (kHalf - kOpen) / 2;
    auto* all = Piece(s, "Everywhere", "Tesseract", { 0, kTop / 2, middle - 0.25f, 0 }, { kHalf * 2 + 1, kTop + 2, length + 1.5f, kWide }, (look + " Door").c_str(), door); all->active = false;

    auto* world = s.Create("World", door);
    const std::string sky = look + " Sky", ground = look + " Ground"; auto wall = [&](const char* n, Vec4 p, Vec4 size, const std::string& m) { auto* o = Piece(s, n, "Tesseract", p, size, m.c_str(), world); o->whole = true; o->wholeFrom = -kReach; o->wholeTo = kReach; };      // ground and sky are the same at every W of this world; what stands in it is not
    wall("Ground", { 0, -0.02f, middle, 0 }, { kHalf * 2, 0.08f, length, 1 }, ground); wall("Sky Above", { 0, kTop, middle, 0 }, { kHalf * 2, 0.1f, length, 1 }, sky); wall("Sky Behind", { 0, kTop / 2, kEnd, 0 }, { kHalf * 2, kTop, 0.1f, 1 }, sky);
    for (float x : { -1.0f, 1.0f }) { wall("Sky Beside", { x * kHalf, kTop / 2, middle, 0 }, { 0.1f, kTop, length, 1 }, sky); wall("Sky Front", { x * (kOpen + side), kTop / 2, kStart, 0 }, { side * 2, kTop, 0.1f, 1 }, sky); }
    wall("Sky Front", { 0, (kTop + kHigh) / 2, kStart, 0 }, { kOpen * 2, kTop - kHigh, 0.1f, 1 }, sky);

    auto* walls = s.Create("Walls", door); walls->active = false;
    auto solid = [&](Vec4 p, Vec4 size) { auto* o = s.Create("Wall", walls); o->transform.position = p; o->transform.scale = size; o->Add<Collider>(); };
    solid({ 0, kTop / 2, kEnd + 0.5f, 0 }, { kHalf * 2 + 2, kTop, 1, kWide }); for (float x : { -1.0f, 1.0f }) { solid({ x * (kHalf + 0.5f), kTop / 2, middle, 0 }, { 1, kTop, length, kWide }); solid({ x * (kOpen + 0.3f + side), kTop / 2, 0.1f, 0 }, { side * 2, kTop, 0.3f, kWide }); }
    auto* script = door->Add<LuaScript>(); script->script = "StencilDoor.lua"; ScriptProperty number; number.name = "value"; number.number = (float)value; script->properties = { number }; script->SyncProperties();
    return world;
}
}

void WriteStencilDoorAssets(const std::string& assets) {
    WriteMissing(assets + "/scripts/StencilDoor.lua", kDoor); WriteMissing(assets + "/shaders/Painted Sky.hlsl", kSky); WriteMissing(assets + "/shaders/Embers.hlsl", kEmber);
    auto material = [&](const std::string& name, int value, bool door, auto set) { Surface m; m.stencil = door ? Surface::StencilWriteInvisible : Surface::StencilInside; m.stencilValue = value; set(m); WriteMissing(assets + "/materials/" + name + ".mat4d", Materials::Text(m)); };
    auto property = [](Surface& m, const char* n, ScriptProperty::Type type, Vec4 v) { ScriptProperty p; p.name = n; p.type = type; if (type == ScriptProperty::Number) p.number = v.x; else p.vec = v; m.shaderProperties.push_back(p); }; const auto color = ScriptProperty::Color, number = ScriptProperty::Number;
    material("Night Door", 1, true, [](Surface&) {}); material("Ember Door", 2, true, [](Surface&) {});
    material("Night Sky", 1, false, [](Surface& m) { m.shader = "Painted Sky"; });
    material("Night Ground", 1, false, [](Surface& m) { m.color = { 0.05f, 0.05f, 0.12f, 1 }; m.color2 = { 0.45f, 0.25f, 0.9f, 1 }; m.pattern = 2; m.patternSize = 1; m.roughness = 0.25f; m.mapping = 1; });
    material("Ember Sky", 2, false, [&](Surface& m) { m.shader = "Painted Sky"; property(m, "top", color, { 0.12f, 0.02f, 0.02f, 1 }); property(m, "horizon", color, { 1, 0.38f, 0.1f, 1 }); property(m, "stars", number, { 0, 0, 0, 0 }); property(m, "clouds", number, { 0.6f, 0, 0, 0 }); });
    material("Ember Ground", 2, false, [](Surface& m) { m.shader = "Embers"; });
}

void BuildStencilDoors(Scene& s) {
    auto thing = [&](GameObject* world, int value, const char* mesh, Vec4 pos, float size, Vec4 color, float glow) {        // without a material the same two fields are set on the object
        auto* o = Piece(s, mesh, mesh, pos, Vec4(1, 1, 1, 1) * size, "", world); auto* m = o->Get<MeshRenderer>(); m->color = m->emissive = color; m->emission = glow; m->roughness = 0.3f; m->stencil = Surface::StencilInside; m->stencilValue = value;
        for (auto& w : world->parent->children) if (w->name == "Walls") { auto* c = s.Create(mesh, w.get()); c->transform.position = pos; auto* b = c->Add<Collider>(); b->shape = Collider::Hypersphere; b->radius = size * 0.45f; }      // solid once inside
        return o;
    };
    auto spin = [](GameObject* o, float speed) { o->Add<Rotator4D>()->speed = { { 0, speed, 0, speed * 1.3f, speed * 0.6f, 0 } }; };
    auto* night = Door(s, "Door To The Night", { 7, 0, -11.3f, 0 }, -90, { 0.55f, 0.35f, 1, 1 }, 1, "Night");
    thing(night, 1, "Hypersphere", { 2, 4.3f, 6.2f, 0 }, 1.5f, { 0.9f, 0.9f, 1, 1 }, 0.8f);
    spin(thing(night, 1, "24-Cell", { 0, 1.7f, 5, 0 }, 1.7f, { 0.3f, 0.8f, 1, 1 }, 0.5f), 20); spin(thing(night, 1, "16-Cell", { -2.4f, 1.2f, 3.4f, 0 }, 1.2f, { 0.9f, 0.4f, 1, 1 }, 0.5f), 28); spin(thing(night, 1, "600-Cell", { 2.4f, 1, 3, 0 }, 1.1f, { 0.4f, 1, 0.8f, 1 }, 0.4f), 24);
    spin(thing(night, 1, "5-Cell", { 1.2f, 2.2f, 6, 1.7f }, 2.2f, { 1, 0.85f, 0.3f, 1 }, 0.5f), 22); spin(thing(night, 1, "Tiger", { -1.4f, 2, 5.4f, -1.7f }, 2.2f, { 1, 0.35f, 0.5f, 1 }, 0.5f), 18);      // only seen by those who move ana or kata
    auto* ember = Door(s, "Door To The Embers", { 11, 0, -7.3f, 0 }, 180, { 1, 0.45f, 0.15f, 1 }, 2, "Ember");
    spin(thing(ember, 2, "Tiger", { 0, 2.2f, 5.2f, 0 }, 2.4f, { 1, 0.5f, 0.15f, 1 }, 0.5f), 18);
    int i = 0; for (Vec4 p : { Vec4(-2.6f, 0.9f, 2.2f, 0), Vec4(2.7f, 1.3f, 3, 0), Vec4(-2.5f, 1.6f, 6.4f, 0), Vec4(2.4f, 0.8f, 6.6f, 0), Vec4(0, 1.4f, 3.4f, 1.6f), Vec4(1.4f, 1.8f, 5, -1.6f), Vec4(-1.5f, 1.1f, 4.4f, -1.9f) }) { auto* o = Piece(s, "Pillar", "Duocylinder", p, { 1.1f, p.y * 2, 1.1f, 1.1f }, "Ember Ground", ember); o->transform.rotation = RotatePlane(XZ, 25.0f * kDeg * ++i); for (auto& w : ember->parent->children) if (w->name == "Walls") { auto* c = s.Create("Pillar", w.get()); c->transform.position = p; c->transform.scale = { 0.9f, p.y * 2, 0.9f, 1.1f }; c->Add<Collider>(); } }
}
