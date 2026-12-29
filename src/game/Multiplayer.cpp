// A small arena for several players: a ball and two goals, crates to push, a gate with a switch and a lift.
#include "Behaviours.h"
#include "../engine/Net.h"
#include "../engine/Script.h"

namespace {
const char* const kBallGame = R"(-- A ball game for everyone in the arena. This script runs on every machine, so it says who does what.
properties = {
    goal = 11,          -- how far along Z the goals are
}
local ball

function start()
    ball = scene.find("Ball")
    net.on("goal", function(from, team)         -- runs on every machine
        print("Goal for " .. team)
        sound.play("Bell")
    end)
end

function update()
    hud("Blue " .. net.get("blue", 0) .. " : " .. net.get("orange", 0) .. " Orange      Players: " .. #net.players())

    -- Only one machine counts, otherwise every goal would count once per player.
    if net.is_host() and math.abs(ball.position.z) > properties.goal then
        local team = ball.position.z > 0 and "blue" or "orange"
        net.set(team, net.get(team, 0) + 1)     -- everyone gets the new score, also those who join later
        net.send("goal", team)
        net.take(ball)                          -- whoever touched it last was moving it
        ball.position, ball.velocity = vec4(0, 3, 0, 0), vec4()
    end
end
)";
const char* const kGate = R"(-- A gate for everyone. The host moves it, and the others see it move because it has a NetworkObject.
local closed

function start()
    closed = self.position
end

function update(dt)
    if not self.mine then return end            -- on the other machines it follows by itself
    local open = net.get("gate open", false)
    local want = closed + vec4(0, open and 3.2 or 0, 0, 0)
    self.position = self.position + (want - self.position) * math.min(1, dt * 4)
end
)";
const char* const kSwitch = R"(-- Stepping on it opens or closes the gate. Each machine notices only its own player.
function on_collision(other)
    if other.name == "Player" then
        net.set("gate open", not net.get("gate open", false))
    end
end

function update()
    self.color = net.get("gate open", false) and vec4(0.3, 1, 0.4, 1) or vec4(1, 0.3, 0.25, 1)
end
)";
void WriteMissing(const std::string& file, const std::string& text) { std::string old; if (!ReadTextFile(file, old)) WriteTextFile(file, text); }
}
void WriteMultiplayerScripts(const std::string& folder) { WriteMissing(folder + "/BallGame.lua", kBallGame); WriteMissing(folder + "/Gate.lua", kGate); WriteMissing(folder + "/GateSwitch.lua", kSwitch); }

void BuildMultiplayerScene(Scene& s) {
    s.name = "Multiplayer"; const float w = 6;
    auto* sun = s.Create("Sun"); sun->transform.position = { 0, 12, 0, 0 }; sun->transform.rotation = RotatePlane(XY, -30 * kDeg) * RotatePlane(YZ, -45 * kDeg); sun->Add<Light>()->intensity = 2.2f;
    auto block = [&](const char* name, Vec4 pos, Vec4 scale, Vec4 color, GameObject* parent = nullptr) { auto* o = s.Create(name, parent); o->transform.position = pos; o->transform.scale = scale; auto* m = o->Add<MeshRenderer>(); m->color = color; m->roughness = 0.7f; o->Add<Collider>(); return o; };
    auto* p = s.Create("Player"); p->transform.position = { 0, 0.6f, -7, 0 }; p->Add<FirstPersonController>()->wPerMove = {}; p->Add<NetworkPlayer>(); CompletePlayer(s, *p); for (auto& c : p->children) if (c->Get<Camera>()) c->Add<BallLauncher>();
    auto* arena = s.Create("Arena"); auto* floor = block("Floor", { 0, -0.5f, 0, 0 }, { 22, 1, 28, w }, { 0.75f, 0.77f, 0.82f, 1 }, arena); floor->Get<MeshRenderer>()->pattern = 1; floor->Get<MeshRenderer>()->color2 = { 0.62f, 0.64f, 0.7f, 1 };
    const Vec4 wall(0.45f, 0.48f, 0.58f, 1); for (float x : { -1.0f, 1.0f }) block("Wall", { x * 11.25f, 1.5f, 0, 0 }, { 0.5f, 3, 29, w }, wall, arena); for (float z : { -1.0f, 1.0f }) { block("Wall", { 0, 1.5f, z * 14.25f, 0 }, { 23, 3, 0.5f, w }, wall, arena); block("Edge", { 0, 5, 0, z * (w / 2 + 0.25f) }, { 23, 12, 29, 0.5f }, wall, arena); }
    for (float z : { -1.0f, 1.0f }) { const Vec4 c = z < 0 ? Vec4(0.25f, 0.5f, 1, 1) : Vec4(1, 0.5f, 0.2f, 1); for (float x : { -1.0f, 1.0f }) block("Goal Wall", { x * 7, 1.5f, z * 11, 0 }, { 8, 3, 0.4f, w }, c, arena); block("Goal Bar", { 0, 2.75f, z * 11, 0 }, { 6, 0.5f, 0.4f, w }, c, arena); }

    auto shared = [](GameObject* o, float mass) { o->Add<Rigidbody>()->mass = mass; o->Add<NetworkObject>(); return o; };
    auto* ball = s.Create("Ball"); ball->transform.position = { 0, 2, 0, 0 }; ball->transform.scale = Vec4(1, 1, 1, 1) * 1.4f; auto* m = ball->Add<MeshRenderer>(); m->mesh = "Hypersphere"; m->color = { 1, 0.95f, 0.85f, 1 }; m->pattern = 1; m->color2 = { 0.9f, 0.3f, 0.35f, 1 }; auto* c = ball->Add<Collider>(); c->shape = Collider::Hypersphere; c->bounciness = 0.7f; shared(ball, 0.8f);
    const Vec4 crate(0.85f, 0.6f, 0.3f, 1); for (int i = 0; i < 3; i++) shared(block("Crate", { -8.0f + i * 1.05f, 0.5f, 4, 0 }, { 1, 1, 1, 2 }, crate), 1); for (int i = 0; i < 2; i++) shared(block("Crate", { -7.5f + i * 1.05f, 1.5f, 4, 0 }, { 1, 1, 1, 2 }, crate), 1);
    // A small room behind a gate, with a lift up to its roof.
    for (float x : { -1.0f, 1.0f }) block("Room Wall", { 8 + x * 2.35f, 1.5f, 3.5f, 0 }, { 0.3f, 3, 5, w }, wall, arena); block("Room Wall", { 8, 1.5f, 6, 0 }, { 5, 3, 0.3f, w }, wall, arena); block("Room Roof", { 8, 3.1f, 3.5f, 0 }, { 5, 0.2f, 5.3f, w }, wall, arena);
    auto* gate = block("Gate", { 8, 1.5f, 1, 0 }, { 4.4f, 3, 0.25f, w }, { 0.35f, 0.75f, 0.9f, 1 }); gate->Add<Rigidbody>()->kinematic = true; gate->Add<NetworkObject>()->mover = NetworkObject::Host; gate->Add<LuaScript>()->script = "Gate.lua";
    auto* button = block("Gate Switch", { 5, 0.08f, -1, 0 }, { 1.2f, 0.16f, 1.2f, w }, { 1, 0.3f, 0.25f, 1 }); button->Get<MeshRenderer>()->emission = 0.4f; button->Get<MeshRenderer>()->emissive = { 1, 1, 1, 1 }; button->Get<Collider>()->isTrigger = true; button->Add<LuaScript>()->script = "GateSwitch.lua";
    auto* lift = block("Lift", { 4, 0.1f, 4, 0 }, { 2.4f, 0.2f, 2.4f, w }, { 0.7f, 0.5f, 0.95f, 1 }); lift->Add<Rigidbody>()->kinematic = true; auto* o = lift->Add<Oscillator4D>(); o->offset = { 0, 3, 0, 0 }; o->period = 8; lift->Add<NetworkObject>()->mover = NetworkObject::Host;
    s.Create("Ball Game")->Add<LuaScript>()->script = "BallGame.lua"; for (auto& r : s.roots) for (auto& k : r->components) if (auto* l = dynamic_cast<LuaScript*>(k.get())) l->SyncProperties();
}
