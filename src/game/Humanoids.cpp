// The humanoid example: figures that share their movements, look at the player, hold something and reach for things.
#include "Behaviours.h"
#include "../engine/Assets.h"
#include "../engine/Animation.h"
#include "../engine/Components.h"
#include "../engine/Humanoid.h"
#include "../engine/Physics4D.h"
#include "../engine/Script.h"

static const char* kHost = R"(-- Waves and looks at you when you come near
properties = { near = 5 }

function update(dt)
    local player = scene.find("Player")
    local close = player and self:distance_to(player) < properties.near
    self:look(close and player:bone("Head") or nil)
    if close and not greeted then self:play_animation("Humanoid/Wave", { loop = true, fade = 0.3 }) end
    if not close and greeted then self:play_animation("Humanoid/Idle", { loop = true, fade = 0.3 }) end
    greeted = close
end
)";
static const char* kCatcher = R"(-- Reaches for the ball as long as it is close enough, with the nearer hand
function update(dt)
    local ball = scene.find("Glowing Ball")
    for _, hand in ipairs{ "Left Hand", "Right Hand" } do
        local other = hand == "Left Hand" and "Right Hand" or "Left Hand"
        local mine, theirs = self:bone(hand), self:bone(other)
        local near = (ball.position - self:bone("Chest")).length < 1.3
        self:reach(hand, near and (ball.position - mine).length <= (ball.position - theirs).length + 0.1 and ball or nil)
    end
    self:look(ball)
end
)";
void WriteHumanoidScripts(const std::string& folder) {
    const std::pair<const char*, const char*> all[] = { { "Host.lua", kHost }, { "Catcher.lua", kCatcher } };
    for (auto& s : all) if (std::string old; !ReadTextFile(folder + "/" + s.first, old)) WriteTextFile(folder + "/" + s.first, s.second);
}

void BuildHumanoidScene(Scene& s, const std::string& model) {
    s.name = "Humanoids"; const float w = 8;
    auto* sun = s.Create("Sun"); sun->transform.position = { 0, 12, 0, 0 }; sun->transform.rotation = RotatePlane(XZ, 35 * kDeg) * RotatePlane(YZ, -50 * kDeg); sun->Add<Light>()->intensity = 2.2f;
    auto block = [&](const char* name, Vec4 pos, Vec4 scale, Vec4 color) { auto* o = s.Create(name); o->transform.position = pos; o->transform.scale = scale; auto* r = o->Add<MeshRenderer>(); r->mesh = "Tesseract"; r->color = color; o->Add<Collider>()->shape = Collider::Hyperbox; return o; };
    auto* floor = block("Floor", { 0, -0.5f, 4, 0 }, { 26, 1, 26, w }, { 0.78f, 0.8f, 0.84f, 1 }); floor->Get<MeshRenderer>()->pattern = 1;
    auto* player = s.Create("Player"); player->transform.position = { 0, 0.55f, -4, 0 }; auto* control = player->Add<ThirdPersonController>(); control->wPerMove = {}; control->height = 0.9f; control->distance = 3.8f; AddFigure(s, *player, model, 1.6f); CompletePlayer(s, *player);
    const float size = 1.7f; auto figure = [&](const char* name, Vec4 pos, float yaw, Vec4 color) {
        auto* o = Models::Place(s, model, nullptr, false); auto* m = Models::Find(model); if (!o || !m) return s.Create(name); o->name = name; const float k = size / (m->high.y - m->low.y); o->transform.scale = Vec4(1, 1, 1, 1) * k; pos.y -= m->low.y * k; o->transform.position = pos; o->transform.rotation = RotatePlane(XZ, yaw * kDeg);
        o->Get<MeshRenderer>()->color = color; for (GameObject* part = o; part; part = part == o && !o->children.empty() ? o->children[0].get() : nullptr) if (auto* r = part->Get<MeshRenderer>()) r->outline = false; if (auto* a = o->Get<Animator>()) a->modelClip.clear(); auto* c = o->Add<Collider>(); c->shape = Collider::Hyperbox; c->size = { 0.45f, 1, 0.35f, 1 }; return o;
    };
    auto script = [](GameObject* o, const char* file) { auto* l = o->Add<LuaScript>(); l->script = file; l->SyncProperties(); };
    script(figure("Host", { 2.6f, 0, 1, 0 }, 0, { 0.45f, 0.72f, 0.95f, 1 }), "Host.lua");
    // A dancer with a lantern in the right hand. It hangs on the bone, so it goes wherever the hand goes.
    auto* dancer = figure("Dancer", { -3.2f, 0, 3, 0 }, 0, { 0.93f, 0.5f, 0.6f, 1 }); dancer->Get<Animator>()->modelClip = "Humanoid/Dance"; if (dancer->Get<MeshRenderer>()) { const Model* m = Models::Find(model); const auto places = m->skeleton.Places(m->skeleton.Rest()); const Vec4 hand = (m->skeleton.place * places[m->skeleton.human[Human::RightHand]]).t; auto* lantern = s.Create("Lantern", dancer); lantern->transform.position = hand + Vec4(-0.06f, -0.07f, 0, 0); lantern->transform.scale = Vec4(1, 1, 1, 1) * 0.09f; auto* r = lantern->Add<MeshRenderer>(); r->mesh = "24-Cell"; r->color = r->emissive = { 1, 0.75f, 0.3f, 1 }; r->emission = 1.5f; lantern->Add<BoneAttachment>()->bone = Human::RightHand; auto* l = lantern->Add<Light>(); l->type = Light::Point; l->color = { 1, 0.75f, 0.35f, 1 }; l->intensity = 1.5f; l->range = 4; }
    // One that reaches for a ball which circles around it
    auto* catcher = figure("Catcher", { 0.2f, 0, 6, 0 }, 0, { 0.6f, 0.85f, 0.5f, 1 }); script(catcher, "Catcher.lua");
    auto* ball = s.Create("Glowing Ball"); ball->transform.position = { -0.7f, 1.3f, 5.5f, 0 }; ball->transform.scale = Vec4(1, 1, 1, 1) * 0.2f; auto* b = ball->Add<MeshRenderer>(); b->mesh = "Hypersphere"; b->color = b->emissive = { 1, 0.9f, 0.3f, 1 }; b->emission = 0.8f; auto* o = ball->Add<Oscillator4D>(); o->offset = { 1.7f, 0.35f, 0, 0 }; o->period = 6;
    // Sitting on a box, and one that walks between two places: it only gets moved, and its legs follow by themselves.
    block("Seat", { 5.6f, 0.21f, 4.3f, 0 }, { 0.8f, 0.42f, 0.6f, 2 }, { 0.6f, 0.45f, 0.35f, 1 }); auto* sitting = figure("Sitting", { 5.6f, 0, 4.2f, 0 }, 0, { 0.8f, 0.7f, 0.95f, 1 }); sitting->Get<Animator>()->modelClip = "Humanoid/Sit"; sitting->Get<Collider>()->enabled = false; sitting->Get<Humanoid>()->automatic = false;
    AnimationClip walk; walk.length = 12; AnimationClip::Track place{ "", "Transform", "Position", 4 }, turn{ "", "Transform", "Rotation", 6 }; auto* walker = figure("Walking", { -5, 0, 9, 0 }, 90, { 0.95f, 0.8f, 0.4f, 1 }); const float y = walker->transform.position.y;
    auto key = [&](AnimationClip::Track& t, float at, std::initializer_list<float> v) { AnimationClip::Key k; k.t = at; k.ease = AnimationClip::Linear; int i = 0; for (float x : v) k.v[i++] = x; t.keys.push_back(k); };
    key(place, 0, { -5, y, 9, 0 }); key(place, 5.5f, { 5, y, 9, 0 }); key(place, 6, { 5, y, 9, 0 }); key(place, 11.5f, { -5, y, 9, 0 }); key(place, 12, { -5, y, 9, 0 });
    for (auto& t : { std::pair<float, float>{ 0.0f, 90.0f }, { 5.5f, 90.0f }, { 6.0f, 270.0f }, { 11.5f, 270.0f }, { 12.0f, 450.0f } }) key(turn, t.first, { 0, t.second, 0, 0, 0, 0 }); walk.tracks = { place, turn }; Animations::Create("Stroll", walk); walker->Get<Animator>()->objectClip = "Stroll";
}
