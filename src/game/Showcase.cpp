// The third sample scene: materials, shaders, particles, stencil, events and the third person controller. Its images,
// materials, shaders and scripts are written into the project the first time, so they can be opened and changed.
#include "Behaviours.h"
#include "../engine/Image.h"
#include "../engine/Material.h"
#include "../engine/Particles.h"
#include "../engine/Script.h"
#include <cmath>
#include <filesystem>

namespace {
const char* const kHologram = R"(// Glowing lines that wander through all four dimensions, brighter at the rim.
property color tint = (0.25, 0.85, 1);
property float density = 6 range(1, 20);
property float speed = 1 range(0, 5);

void surface(inout SurfaceInfo s)
{
    float wave = frac((s.world.y + s.world.w) * density - time * speed);
    float hit = smoothstep(0.55, 0.95, wave) + pow(1 - s.facing, 2);
    s.color = 0;
    s.emission = tint.rgb * hit * 1.5;
    s.opacity = saturate(0.15 + hit * 0.7);
}
)";
const char* const kVignette = R"(// Darkens the corners and outlines what is marked with Stencil Value 2.
property float strength = 0.35 range(0, 1);
property color outline = (1, 0.85, 0.3);

float3 fullscreen(ScreenInfo s)
{
    float2 px = 2 / gScreen.xy; bool edge = false;
    for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++)
        edge = edge || (ScreenStencil(s.uv + px * float2(x, y)) == 2) != (s.stencil == 2);
    float3 c = edge ? outline.rgb : s.color;
    return c * (1 - strength * dot(s.uv - 0.5, s.uv - 0.5) * 2);
}
)";
const char* const kLava = R"({"kind": "material", "nodes": [
{"id": 1, "type": "Position", "x": 0, "y": 0}, {"id": 2, "type": "Rotate 4D", "x": 210, "y": 0, "plane": 3}, {"id": 3, "type": "Time", "x": 0, "y": 130, "inputs": [[15, 0, 0, 0]]},
{"id": 4, "type": "Noise", "x": 420, "y": 0, "inputs": [[0, 0, 0, 0], [3, 0, 0, 0], [1, 0, 0, 0]]}, {"id": 5, "type": "Color", "x": 420, "y": 200, "value": [0.12, 0.03, 0.02, 1], "exposed": true, "name": "rock"},
{"id": 6, "type": "Color", "x": 420, "y": 370, "value": [1, 0.35, 0.05, 1], "exposed": true, "name": "glow"}, {"id": 7, "type": "Mix", "x": 640, "y": 60}, {"id": 8, "type": "Material Output", "x": 860, "y": 60}],
"links": [[1, 0, 2, 0], [3, 0, 2, 1], [2, 0, 4, 0], [5, 0, 7, 0], [6, 0, 7, 1], [4, 0, 7, 2], [7, 0, 8, 0], [7, 0, 8, 1]]})";
const char* const kButton = R"(-- Fires its own event "pressed" when somebody steps on it or leaves. Door.lua listens to it.
local down = false

function update(dt)
    local someone = false
    for _, object in ipairs(physics.overlap_box(self.position + vec4(0, 0.5, 0, 0), vec4(1.6, 1, 1.6, 1.6), { ignore = self })) do
        if object:has("Rigidbody") then someone = true end
    end
    if someone ~= down then
        down = someone
        self.color = down and vec4(0.4, 1, 0.5, 1) or vec4(1, 0.4, 0.3, 1)
        self:event("pressed"):fire(down)
    end
end
)";
const char* const kDoor = R"(-- Slides up while its button is pressed.
properties = {
    button = "Button",
    height = 3.2,
    speed = 4,
}

local closed, target

function start()
    closed = self.position
    target = closed
    scene.find(properties.button):event("pressed"):connect(function(down)
        target = closed + vec4(0, down and properties.height or 0, 0, 0)
    end)
end

function update(dt)
    local way = target - self.position
    local step = properties.speed * dt
    self.position = way.length <= step and target or self.position + way:normalized() * step
end
)";
const char* const kWatcher = R"(-- Lights up while it can see the player: nothing may be in the way, in any of the four dimensions.
properties = { range = 14 }

local player

function start()
    player = scene.find("Player")
end

function update(dt)
    local way = player.position - self.position
    local hit = physics.raycast(self.position, way:normalized(), properties.range, { ignore = self })
    local seen = hit ~= nil and hit.object == player
    self.color = seen and vec4(1, 0.25, 0.2, 1) or vec4(0.35, 0.4, 0.5, 1)
    self:set("MeshRenderer", "Emission", seen and 1.5 or 0)
end
)";
void WriteMissing(const std::string& path, const std::string& text) { std::error_code ec; if (!std::filesystem::exists(std::filesystem::u8path(path), ec)) WriteTextFile(path, text); }

float TileHeight(float x, float y) {          // 4 x 4 tiles with round edges and dark joints
    float u = std::fabs(x * 4 - std::floor(x * 4) - 0.5f) * 2, v = std::fabs(y * 4 - std::floor(y * 4) - 0.5f) * 2, m = std::max(u, v); return m > 0.94f ? 0 : m > 0.8f ? 1 - (m - 0.8f) / 0.14f * (m - 0.8f) / 0.14f : 1;
}
void WriteTiles(const std::string& folder) {
    const int n = 256; Image color, bump; color.width = color.height = bump.width = bump.height = n; color.rgba.resize(n * n * 4); bump.rgba.resize(n * n * 4);
    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
        float u = (x + 0.5f) / n, v = (y + 0.5f) / n, h = TileHeight(u, v), e = 1.0f / n; int id = (x * 4 / n) * 7 + (y * 4 / n) * 13; float shade = 0.82f + 0.18f * (id % 5) / 4; bool blue = (x * 4 / n + y * 4 / n) % 2 == 0;
        float r = blue ? 0.16f : 0.92f, g = blue ? 0.42f : 0.88f, b = blue ? 0.62f : 0.78f; if (h <= 0) r = g = b = 0.3f; else { r *= shade; g *= shade; b *= shade; }
        float dx = (TileHeight(u - e, v) - TileHeight(u + e, v)) * 1.2f, dy = (TileHeight(u, v + e) - TileHeight(u, v - e)) * 1.2f, l = std::sqrt(dx * dx + dy * dy + 1); uint8_t* c = &color.rgba[(size_t)(y * n + x) * 4]; uint8_t* m = &bump.rgba[(size_t)(y * n + x) * 4];
        auto byte = [](float f) { return (uint8_t)std::lround(std::clamp(f, 0.0f, 1.0f) * 255); }; c[0] = byte(r); c[1] = byte(g); c[2] = byte(b); m[0] = byte(dx / l * 0.5f + 0.5f); m[1] = byte(dy / l * 0.5f + 0.5f); m[2] = byte(1 / l * 0.5f + 0.5f); c[3] = m[3] = 255;
    }
    std::error_code ec; for (auto& f : { std::make_pair("Tiles.png", &color), std::make_pair("Tiles Normal.png", &bump) }) if (!std::filesystem::exists(std::filesystem::u8path(folder + "/" + f.first), ec)) SavePngFile(folder + "/" + f.first, *f.second);
}
GameObject* Thing(Scene& s, const char* name, const char* mesh, Vec4 pos, Vec4 scale, const char* material, GameObject* parent = nullptr) { auto* o = s.Create(name, parent); o->transform.position = pos; o->transform.scale = scale; auto* m = o->Add<MeshRenderer>(); m->mesh = mesh; if (*material) m->material = material; return o; }
void Script(GameObject* o, const char* file) { auto* l = o->Add<LuaScript>(); l->script = file; l->SyncProperties(); }
void Solid(GameObject* o) { o->Add<Collider>()->shape = Collider::For(o->Get<MeshRenderer>()->mesh); }
void Turn(GameObject* o) { o->Add<Rotator4D>()->speed = { { 0, 18, 0, 22, 10, 0 } }; }
}

void WriteShowcaseAssets(const std::string& assets) {
    WriteTiles(assets + "/textures"); WriteMissing(assets + "/shaders/Hologram.hlsl", kHologram); WriteMissing(assets + "/shaders/Vignette.hlsl", kVignette); WriteMissing(assets + "/shaders/Lava.graph4d", kLava);
    WriteMissing(assets + "/scripts/Button.lua", kButton); WriteMissing(assets + "/scripts/Door.lua", kDoor); WriteMissing(assets + "/scripts/Watcher.lua", kWatcher);
    auto material = [&](const char* name, auto set) { Surface s; set(s); WriteMissing(assets + "/materials/" + name + ".mat4d", Materials::Text(s)); };
    material("Tiles", [](Surface& s) { s.color = { 1, 1, 1, 1 }; s.texture = "Tiles.png"; s.normalMap = "Tiles Normal.png"; s.roughness = 0.35f; });
    material("Hologram", [](Surface& s) { s.shader = "Hologram"; s.blend = Surface::Additive; });
    material("Lava", [](Surface& s) { s.shader = "Lava"; s.roughness = 0.8f; });
    material("Glass", [](Surface& s) { s.color = { 0.55f, 0.85f, 1, 1 }; s.blend = Surface::Transparent; s.opacity = 0.35f; s.roughness = 0.08f; s.specular = 1; });
    material("Magic Window", [](Surface& s) { s.stencil = Surface::StencilWriteInvisible; s.stencilValue = 1; });
    material("Behind The Window", [](Surface& s) { s.color = { 0.95f, 0.5f, 0.85f, 1 }; s.stencil = Surface::StencilInside; s.stencilValue = 1; s.roughness = 0.3f; });
    material("Outlined", [](Surface& s) { s.color = { 0.3f, 0.75f, 0.45f, 1 }; s.stencil = Surface::StencilWrite; s.stencilValue = 2; });
}
void BuildShowcaseScene(Scene& s) {
    s.Clear(); s.name = "Showcase"; s.env.skyTop = { 0.07f, 0.10f, 0.22f, 1 }; s.env.skyHorizon = { 0.42f, 0.45f, 0.62f, 1 }; s.env.ground = { 0.10f, 0.10f, 0.14f, 1 };
    auto* sun = s.Create("Sun"); sun->transform.position = { 0, 12, 0, 0 }; sun->transform.rotation = RotatePlane(XY, -35 * kDeg) * RotatePlane(YZ, -40 * kDeg); sun->Add<Light>()->intensity = 1.8f;
    auto* player = s.Create("Player"); player->transform.position = { 0, 1, -9, 0 }; player->Add<ThirdPersonController>(); CompletePlayer(s, *player);
    { auto* o = Thing(s, "Floor", "Tesseract", { 0, -0.5f, 0, 0 }, { 30, 1, 26, 20 }, ""); auto* m = o->Get<MeshRenderer>(); m->color = { 0.30f, 0.32f, 0.38f, 1 }; m->color2 = { 0.25f, 0.27f, 0.33f, 1 }; m->pattern = 1; m->patternSize = 2; m->roughness = 0.6f; o->Add<Collider>(); }

    // One pedestal per material.
    auto* gallery = s.Create("Materials"); struct { const char *name, *mesh, *material; } list[] = { { "Tiled Tesseract", "Tesseract", "Tiles" }, { "Tiled Hypersphere", "Hypersphere", "Tiles" }, { "Hologram", "120-Cell", "Hologram" }, { "Lava", "Hypersphere", "Lava" }, { "Glass", "Duocylinder", "Glass" }, { "Outlined", "24-Cell", "Outlined" } };
    for (int i = 0; i < 6; i++) {
        const float x = (i - 2.5f) * 3.4f; auto* p = Thing(s, "Pedestal", "Tesseract", { x, 0.4f, 3, 0 }, { 1.6f, 0.8f, 1.6f, 1.6f }, "", gallery); p->Get<MeshRenderer>()->color = { 0.7f, 0.7f, 0.75f, 1 }; p->Add<Collider>();
        auto* o = Thing(s, list[i].name, list[i].mesh, { x, 2.1f, 3, 0 }, Vec4(1, 1, 1, 1) * 1.7f, list[i].material, gallery); Turn(o); Solid(o);
    }
    // Stencil: the shape is only visible through the frame.
    auto* window = s.Create("Window"); window->transform.position = { -11, 0, -2, 0 }; const Vec4 wood(0.45f, 0.3f, 0.2f, 1);
    for (int i = 0; i < 4; i++) { const bool post = i < 2; const float side = i % 2 ? 1.0f : -1.0f; auto* o = Thing(s, post ? "Post" : "Beam", "Tesseract", post ? Vec4(side * 1.5f, 1.8f, 0, 0) : Vec4(0, 1.8f + side * 1.5f, 0, 0), post ? Vec4(0.2f, 3.2f, 0.2f, 3) : Vec4(3.2f, 0.2f, 0.2f, 3), "", window); o->Get<MeshRenderer>()->color = wood; o->Add<Collider>(); }
    Thing(s, "Magic Window", "Tesseract", { 0, 1.8f, 0, 0 }, { 2.8f, 2.8f, 0.05f, 3 }, "Magic Window", window); Turn(Thing(s, "Hidden Shape", "600-Cell", { 0, 1.8f, 2.2f, 0 }, Vec4(1, 1, 1, 1) * 2.6f, "Behind The Window", window));

    auto particles = [&](const char* name, int preset, Vec4 pos) { auto* o = s.Create(name); o->transform.position = pos; ParticlePresets::Apply(*o->Add<ParticleSystem>(), preset); return o; };
    auto* fire = particles("Fire", 0, { 9, 0.3f, -3, 0 }); { auto* l = fire->Add<Light>(); l->type = Light::Point; l->color = { 1, 0.5f, 0.2f, 1 }; l->intensity = 5; l->range = 7; } particles("Tumbling Tesseracts", 7, { 12, 0.2f, 1, 0 });

    // Events: the button tells the door, without either knowing the other's script. The room is closed along W too.
    auto* room = s.Create("Room"); room->transform.position = { 0, 0, 9, 0 }; const Vec4 wall(0.5f, 0.52f, 0.62f, 1);
    struct { const char* name; Vec4 pos, size; } walls[] = { { "Left", { -2.5f, 1.6f, 0, 0 }, { 0.3f, 3.2f, 4.7f, 6 } }, { "Right", { 2.5f, 1.6f, 0, 0 }, { 0.3f, 3.2f, 4.7f, 6 } }, { "Back", { 0, 1.6f, 2.2f, 0 }, { 4.7f, 3.2f, 0.3f, 6 } }, { "Front Left", { -1.7f, 1.6f, -2.2f, 0 }, { 1.4f, 3.2f, 0.3f, 6 } }, { "Front Right", { 1.7f, 1.6f, -2.2f, 0 }, { 1.4f, 3.2f, 0.3f, 6 } }, { "Ana", { 0, 1.6f, 0, 3 }, { 5.3f, 3.2f, 4.7f, 0.3f } }, { "Kata", { 0, 1.6f, 0, -3 }, { 5.3f, 3.2f, 4.7f, 0.3f } } };
    for (auto& w : walls) { auto* o = Thing(s, w.name, "Tesseract", w.pos, w.size, "", room); o->Get<MeshRenderer>()->color = wall; o->Add<Collider>(); }
    auto* door = Thing(s, "Door", "Tesseract", { 0, 1.6f, -2.2f, 0 }, { 2, 3.2f, 0.2f, 6 }, "Tiles", room); door->Add<Collider>(); door->Add<Rigidbody>()->kinematic = true; Script(door, "Door.lua"); particles("Magic", 6, { 0, 1.5f, 9, 0 });
    auto* button = Thing(s, "Button", "Tesseract", { 4, 0.05f, -4, 0 }, { 1.6f, 0.1f, 1.6f, 1.6f }, ""); button->Get<MeshRenderer>()->color = { 1, 0.4f, 0.3f, 1 }; button->Add<Collider>(); Script(button, "Button.lua");
    { auto* crate = Thing(s, "Crate", "Tesseract", { 5.5f, 0.5f, -6.5f, 0 }, { 1, 1, 1, 1 }, "Tiles"); crate->Add<Collider>(); crate->Add<Rigidbody>(); }
    auto* watcher = Thing(s, "Watcher", "16-Cell", { -5, 2.6f, -4, 0 }, Vec4(1, 1, 1, 1), ""); watcher->Get<MeshRenderer>()->emissive = { 1, 0.2f, 0.1f, 1 }; Script(watcher, "Watcher.lua"); Solid(watcher);
    auto* portal = Thing(s, "Portal", "Spheritorus", { -4.5f, 1.4f, -10, 0 }, Vec4(1, 1, 1, 1) * 2.6f, ""); portal->transform.rotation = RotatePlane(YZ, 90 * kDeg); { auto* m = portal->Get<MeshRenderer>(); m->color = m->emissive = { 0.35f, 0.75f, 1, 1 }; m->emission = 0.7f; auto* c = portal->Add<Collider>(); c->shape = Collider::Hypersphere; c->radius = 0.3f; c->isTrigger = true; } portal->Add<ScenePortal>()->target = "Sample";
    { auto* e = s.Create("Screen Effect")->Add<FullscreenEffect>(); e->shader = "Vignette"; }
}
