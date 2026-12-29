// Builds the first two sample scenes that are saved to assets/scenes.
#include "Behaviours.h"
#include "../engine/Script.h"
#include <filesystem>
#include <string>

namespace {
GameObject* Shape(Scene& s, const char* name, const char* mesh, Vec4 pos, Vec4 scale, Vec4 color, GameObject* parent = nullptr) {
    auto* o = s.Create(name, parent);
    o->transform.position = pos; o->transform.scale = scale;
    auto* m = o->Add<MeshRenderer>(); m->mesh = mesh; m->color = color;
    return o;
}
GameObject* Block(Scene& s, const char* name, Vec4 pos, Vec4 scale, Vec4 color, GameObject* parent = nullptr) {
    auto* o = Shape(s, name, "Tesseract", pos, scale, color, parent);
    o->Add<Collider>();
    return o;
}
void Spin(GameObject* o, float xy, float xz, float yz, float xw, float yw, float zw) { o->Add<Rotator4D>()->speed = { { xy, xz, yz, xw, yw, zw } }; }
void Gem(Scene& s, const char* name, Vec4 pos, GameObject* parent) {
    auto* g = Shape(s, name, "16-Cell", pos, Vec4(1, 1, 1, 1) * 0.7f, { 1, 0.82f, 0.25f, 1 }, parent);
    auto* m = g->Get<MeshRenderer>(); m->emissive = { 1, 0.6f, 0.1f, 1 }; m->emission = 0.5f; m->roughness = 0.2f;
    auto* c = g->Add<Collider>(); c->shape = Collider::Hypersphere; c->radius = 0.7f; c->isTrigger = true;
    g->Add<Rigidbody>()->kinematic = true;
    Spin(g, 0, 60, 0, 40, 0, 0);
    g->Add<Collectible4D>();
}
void Player(Scene& s, Vec4 pos) {
    auto* player = s.Create("Player");
    player->transform.position = pos;
    auto* pc = player->Add<Collider>(); pc->shape = Collider::Hypersphere; pc->friction = 0; pc->bounciness = 0;
    auto* prb = player->Add<Rigidbody>(); prb->mass = 5; prb->freezeRotation = true; prb->linearDamping = 0;
    player->Add<FirstPersonController>();
    auto* cam = s.Create("Main Camera", player);
    cam->transform.position = { 0, 0.9f, 0, 0 };
    cam->Add<Camera>();
    cam->Add<BallLauncher>();
}
void Portal(Scene& s, const char* target, Vec4 pos, Vec4 color) {
    auto* p = Shape(s, "Portal", "Spheritorus", pos, Vec4(1, 1, 1, 1) * 2.6f, color);
    p->transform.rotation = RotatePlane(YZ, 90 * kDeg);   // stand the ring upright
    auto* m = p->Get<MeshRenderer>(); m->emissive = color; m->emission = 0.7f;
    auto* c = p->Add<Collider>(); c->shape = Collider::Hypersphere; c->radius = 0.3f; c->isTrigger = true;
    Spin(p, 0, 45, 0, 0, 0, 0);
    p->Add<ScenePortal>()->target = target;
}
}

static const char* const kBeacon = R"(-- Greets the player. Needs a MeshRenderer.
properties = {
    distance = 3,
    message = "Hello from Lua! Press F to earn a point.",
    near_color = vec4(1, 0.5, 0.2, 1),
}

local home, far_color, player

function start()
    home = self.position
    far_color = self.color
    player = scene.find("Player")
end

function update(dt)
    self:rotate("XW", 60 * dt)
    self:rotate("XZ", 30 * dt)
    self.position = home + vec4(0, 0.2 * math.sin(2 * scene.time()), 0, 0)

    if player and self:distance_to(player) < properties.distance then
        self.color = properties.near_color
        hud(properties.message)
        if input.pressed("F") then
            game.score = game.score + 1
        end
    else
        self.color = far_color
    end
end
)";
static const char* const kFountain = R"(-- Throws random 4D shapes into the air and removes the oldest ones.
properties = {
    interval = 1.5,
    max_shapes = 8,
    speed = 7,
}

local meshes = { "5-Cell", "16-Cell", "24-Cell", "Duocylinder", "Hypercone", "Tesseract" }
local shapes = {}

local function throw()
    local shape = scene.spawn{
        name = "Fountain Shape",
        mesh = meshes[math.random(#meshes)],
        position = self.position + vec4(0, 1.2, 0, 0),
        scale = 0.7,
        color = vec4(math.random(), math.random(), math.random(), 1),
        physics = true,
    }
    shape.velocity = vec4(math.random() * 2 - 1, properties.speed, math.random() * 2 - 1, math.random() - 0.5)

    table.insert(shapes, shape)
    if #shapes > properties.max_shapes then
        table.remove(shapes, 1):destroy()
    end
    after(properties.interval, throw)
end

function start()
    throw()
end
)";
void WriteSampleScripts(const std::string& folder) {
    std::string text;
    if (!ReadTextFile(folder + "/Beacon.lua", text)) WriteTextFile(folder + "/Beacon.lua", kBeacon);
    if (!ReadTextFile(folder + "/Fountain.lua", text)) WriteTextFile(folder + "/Fountain.lua", kFountain);
    std::error_code ec; const std::string assets = std::filesystem::u8path(folder).parent_path().generic_u8string(); for (auto* n : { "/materials", "/shaders" }) std::filesystem::create_directories(std::filesystem::u8path(assets + n), ec);
    WriteStencilDoorAssets(assets);
}

void BuildEmptyScene(Scene& s) {
    s.Clear(); s.name = "Main"; auto* sun = s.Create("Sun"); sun->transform.position = { 0, 10, 0, 0 }; sun->transform.rotation = RotatePlane(XY, -30 * kDeg) * RotatePlane(YZ, -40 * kDeg); sun->Add<Light>()->intensity = 2.2f;
    auto* cam = s.Create("Main Camera"); cam->transform.position = { 0, 2, -8, 0 }; cam->Add<Camera>();
    auto* floor = s.Create("Ground"); floor->transform.position = { 0, -0.5f, 0, 0 }; floor->transform.scale = { 40, 1, 40, 40 }; auto* r = floor->Add<MeshRenderer>(); r->mesh = "Tesseract"; r->color = { 0.55f, 0.6f, 0.68f, 1 }; floor->Add<Collider>();
}
void BuildSampleScene(Scene& s) {
    s.Clear();
    s.name = "Sample";

    auto* sun = s.Create("Sun");
    sun->transform.position = { 0, 12, 0, 0 };
    sun->transform.rotation = RotatePlane(XY, -32 * kDeg) * RotatePlane(YZ, -38 * kDeg);
    sun->Add<Light>()->intensity = 2.2f;

    Player(s, { 0, 0.6f, -11, 0 });

    auto* world = s.Create("World");
    auto* hills = Shape(s, "Hills", "Terrain", { 0, -0.4f, 0, 0 }, { 110, 9, 110, 110 }, { 0.36f, 0.52f, 0.28f, 1 }, world);
    { auto* m = hills->Get<MeshRenderer>(); m->roughness = 0.95f; m->specular = 0.05f; m->pattern = 1; m->color2 = { 0.33f, 0.48f, 0.26f, 1 }; m->patternSize = 2; m->castShadow = false; }
    hills->Add<Collider>()->shape = Collider::Terrain;
    auto* floor = Block(s, "Plaza", { 0, -0.5f, 0, 0 }, { 32, 1, 32, 24 }, { 0.66f, 0.67f, 0.70f, 1 }, world);
    { auto* m = floor->Get<MeshRenderer>(); m->pattern = 1; m->color2 = { 0.52f, 0.54f, 0.59f, 1 }; m->patternSize = 2; m->roughness = 0.7f; m->specular = 0.15f; }

    // Centrepiece: watch its cross-section morph while it turns through W.
    auto* tess = Shape(s, "Rotating Tesseract", "Tesseract", { 0, 3.4f, 3, 0 }, Vec4(1, 1, 1, 1) * 2.6f, { 0.20f, 0.52f, 0.95f, 1 });
    { auto* m = tess->Get<MeshRenderer>(); m->pattern = 2; m->color2 = { 0.8f, 0.92f, 1, 1 }; m->patternSize = 0.65f; m->roughness = 0.3f; }
    Spin(tess, 0, 12, 0, 28, 0, 17); tess->Add<Collider>();

    // One pedestal per shape.
    auto* gallery = s.Create("Shape Gallery");
    struct { const char* mesh; Vec4 color; } shapes[] = {
        { "5-Cell", { 0.95f, 0.38f, 0.32f, 1 } }, { "16-Cell", { 0.98f, 0.62f, 0.22f, 1 } }, { "24-Cell", { 0.95f, 0.85f, 0.30f, 1 } },
        { "120-Cell", { 0.50f, 0.85f, 0.40f, 1 } }, { "600-Cell", { 0.25f, 0.80f, 0.70f, 1 } }, { "Duocylinder", { 0.30f, 0.60f, 0.95f, 1 } },
        { "Spheritorus", { 0.55f, 0.45f, 0.95f, 1 } }, { "Tiger", { 0.90f, 0.42f, 0.80f, 1 } } };
    for (int i = 0; i < 8; i++) {
        float a = (i - 3.5f) * 22 * kDeg;
        Vec4 p(std::sin(a) * 11, 0, 3 + std::cos(a) * 8, 0);
        Block(s, "Pedestal", { p.x, 0.5f, p.z, 0 }, { 1.4f, 1, 1.4f, 1.4f }, { 0.85f, 0.85f, 0.88f, 1 }, gallery);
        auto* o = Shape(s, shapes[i].mesh, shapes[i].mesh, { p.x, 2.2f, p.z, 0 }, Vec4(1, 1, 1, 1) * 1.7f, shapes[i].color, gallery);
        o->Get<MeshRenderer>()->roughness = 0.35f;
        Spin(o, 0, 20, 0, 24, 13, 0); o->Add<Collider>()->shape = Collider::For(shapes[i].mesh);
    }

    // Puzzle: a vault with no door in 3D. It is only 2 units thick along W, so step around it (ana), walk in and step back.
    auto* vault = s.Create("Sealed Vault");
    vault->transform.position = { -9, 0, -4, 0 };
    Vec4 brick(0.72f, 0.36f, 0.30f, 1);
    Block(s, "Wall Left", { -2, 1.5f, 0, 0 }, { 0.3f, 3, 4.3f, 2 }, brick, vault);
    Block(s, "Wall Right", { 2, 1.5f, 0, 0 }, { 0.3f, 3, 4.3f, 2 }, brick, vault);
    Block(s, "Wall Back", { 0, 1.5f, 2, 0 }, { 3.7f, 3, 0.3f, 2 }, brick, vault);
    Block(s, "Wall Front", { 0, 1.5f, -2, 0 }, { 3.7f, 3, 0.3f, 2 }, brick, vault);
    Block(s, "Roof", { 0, 3.15f, 0, 0 }, { 4.3f, 0.3f, 4.3f, 2 }, { 0.5f, 0.25f, 0.22f, 1 }, vault);
    auto* lamp = s.Create("Vault Lamp", vault);
    lamp->transform.position = { 0, 2.5f, 0, 0 };
    { auto* l = lamp->Add<Light>(); l->type = Light::Point; l->color = { 1, 0.75f, 0.4f, 1 }; l->intensity = 6; l->range = 6; }
    Gem(s, "Vault Gem", { 0, 1, 0, 0 }, vault);

    auto* gems = s.Create("Gems");
    Gem(s, "Ana Gem", { 3, 1, -7, 3 }, gems);
    Gem(s, "Kata Gem", { -3, 1, -7, -4 }, gems);
    Gem(s, "Far Ana Gem", { 0, 1, 7, 8 }, gems);

    // Physics: a wall of tesseracts to knock down, and hyperballs rolling down a ramp.
    auto* stack = s.Create("Tesseract Stack");
    for (int y = 0; y < 4; y++) for (int x = 0; x < 4 - y; x++) {
        auto* b = Block(s, "Crate", { 6.5f + (x + y * 0.5f) * 1.04f, 0.5f + y, -4, 0 }, { 1, 1, 1, 1 }, y & 1 ? Vec4(0.95f, 0.65f, 0.3f, 1) : Vec4(0.85f, 0.5f, 0.22f, 1), stack);
        auto* m = b->Get<MeshRenderer>(); m->pattern = 2; m->color2 = { 0.4f, 0.22f, 0.1f, 1 }; m->patternSize = 0.5f;
        b->Get<Collider>()->friction = 0.7f;
        b->Add<Rigidbody>();
    }
    auto* ramp = Block(s, "Ramp", { 11, 1.4f, 2, 0 }, { 3, 0.3f, 7, 3 }, { 0.55f, 0.6f, 0.7f, 1 });
    ramp->transform.rotation = RotatePlane(YZ, 25 * kDeg);
    for (int i = 0; i < 3; i++) {
        auto* b = Shape(s, "Hyperball", "Hypersphere", { 10.2f + i * 0.8f, 4.5f + i, 4, (i - 1) * 0.3f }, Vec4(1, 1, 1, 1) * 0.8f, { 0.3f, 0.85f, 0.75f, 1 });
        auto* c = b->Add<Collider>(); c->shape = Collider::Hypersphere; c->bounciness = 0.4f;
        b->Add<Rigidbody>();
    }

    // Exact convex colliders: each shape lands on its own cells, rims and edges.
    auto* tumble = s.Create("Tumbling Shapes");
    struct { const char* mesh; Vec4 color; } drops[] = { { "5-Cell", { 0.95f, 0.38f, 0.32f, 1 } }, { "24-Cell", { 0.95f, 0.85f, 0.30f, 1 } }, { "Duocylinder", { 0.30f, 0.60f, 0.95f, 1 } },
        { "Hypercone", { 0.95f, 0.60f, 0.25f, 1 } }, { "600-Cell", { 0.25f, 0.80f, 0.70f, 1 } }, { "Duoprism 3x6", { 0.70f, 0.50f, 0.95f, 1 } } };
    for (int i = 0; i < 6; i++) {
        auto* o = Shape(s, drops[i].mesh, drops[i].mesh, { -5.5f + (i % 3) * 1.6f, 2.5f + i * 0.7f, 1.0f + (i / 3) * 1.6f, 0 }, Vec4(1, 1, 1, 1) * 1.3f, drops[i].color, tumble);
        o->transform.rotation = FromAngles({ { 20.0f * i, 15, 30, 0, 0, 0 } });
        o->Get<MeshRenderer>()->roughness = 0.35f;
        o->Add<Collider>()->shape = Collider::Convex;
        o->Add<Rigidbody>();
    }

    // A lift that also drifts through W: ride it and it leaves your slice unless you go along.
    auto* lift = Block(s, "W Lift", { 4, 0.2f, -9, 0 }, { 2, 0.3f, 2, 2 }, { 0.75f, 0.5f, 0.95f, 1 });
    lift->Add<Rigidbody>()->kinematic = true;
    { auto* o = lift->Add<Oscillator4D>(); o->offset = { 0, 2, 0, 5 }; o->period = 12; }

    // Written in Lua: open them from the Project panel or the Inspector.
    auto script = [](GameObject* o, const char* file) { auto* l = o->Add<LuaScript>(); l->script = file; l->SyncProperties(); };
    auto* beacon = Shape(s, "Beacon", "24-Cell", { 2, 1.2f, -7.5f, 0 }, Vec4(1, 1, 1, 1) * 0.8f, { 0.4f, 0.8f, 1, 1 }); beacon->Add<Collider>()->shape = Collider::Convex;
    script(beacon, "Beacon.lua");
    auto* fountain = Shape(s, "Shape Fountain", "Cubinder", { -10, 0.3f, 6, 0 }, { 1.2f, 0.6f, 1.2f, 1.2f }, { 0.45f, 0.48f, 0.58f, 1 });
    fountain->Add<Collider>()->shape = Collider::Convex;
    script(fountain, "Fountain.lua");

    Portal(s, "Islands", { -4.5f, 1.4f, -6.5f, 0 }, { 0.6f, 0.35f, 1, 1 });
    Portal(s, "Showcase", { -4.5f, 1.4f, -10.5f, 0 }, { 1, 0.55f, 0.25f, 1 });
    BuildStencilDoors(s);
}

// Floating platforms that sit at different W: most jumps need a step ana or kata as well.
void BuildIslandsScene(Scene& s) {
    s.Clear();
    s.name = "Islands";
    s.env.skyTop = { 0.10f, 0.10f, 0.32f, 1 }; s.env.skyHorizon = { 0.95f, 0.60f, 0.48f, 1 }; s.env.ground = { 0.20f, 0.14f, 0.28f, 1 };
    auto* sun = s.Create("Sun");
    sun->transform.position = { 0, 12, 0, 0 };
    sun->transform.rotation = RotatePlane(XY, 50 * kDeg) * RotatePlane(YZ, -30 * kDeg);
    { auto* l = sun->Add<Light>(); l->intensity = 1.9f; l->color = { 1, 0.80f, 0.62f, 1 }; }
    Player(s, { 0, 0.6f, -1, 0 });

    auto* islands = s.Create("Islands");
    struct { Vec4 pos, size, color; } list[] = {
        { { 0, -0.5f, 0, 0 },      { 7, 1, 7, 4 }, { 0.62f, 0.62f, 0.72f, 1 } },
        { { 0, -0.5f, 7.5f, 3 },   { 5, 1, 5, 3 }, { 0.45f, 0.65f, 0.90f, 1 } },
        { { 5, 0, 12, 6 },         { 5, 1, 5, 3 }, { 0.50f, 0.80f, 0.65f, 1 } },
        { { 10.5f, 0.5f, 12, 3 },  { 5, 1, 5, 3 }, { 0.92f, 0.72f, 0.40f, 1 } },
        { { 16, 1, 12, 0 },        { 5, 1, 7, 4 }, { 0.88f, 0.48f, 0.62f, 1 } } };
    for (int i = 0; i < 5; i++) {
        auto* o = Block(s, ("Island " + std::to_string(i + 1)).c_str(), list[i].pos, list[i].size, list[i].color, islands);
        auto* m = o->Get<MeshRenderer>(); m->pattern = 1; m->color2 = list[i].color * 0.82f; m->patternSize = 1; m->specular = 0.15f; m->roughness = 0.7f;
    }
    Gem(s, "Island Gem 1", { 5, 1.4f, 12, 6 }, islands);
    Gem(s, "Island Gem 2", { 16, 2.4f, 10, 0 }, islands);
    Portal(s, "Sample", { 16, 2.9f, 14, 0 }, { 0.35f, 0.75f, 1, 1 });
    auto* deco = Shape(s, "Floating 600-Cell", "600-Cell", { -10, 5, 16, 1 }, Vec4(1, 1, 1, 1) * 6, { 0.75f, 0.55f, 0.95f, 1 }); deco->Add<Collider>()->shape = Collider::Convex;
    Spin(deco, 0, 6, 0, 14, 0, 9);
}
