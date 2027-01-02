#include "Behaviours.h"
#include "../engine/Actions.h"
#include "../engine/Humanoid.h"
#include "../engine/Log.h"
#include "../engine/Net.h"
#include "../engine/Physics4D.h"
#include "../engine/Script.h"
#include "../engine/VR.h"
#include <cstdio>

REGISTER_COMPONENT(Rotator4D, "Scripts");
REGISTER_COMPONENT(Oscillator4D, "Scripts");
REGISTER_COMPONENT(FirstPersonController, "Scripts");
REGISTER_COMPONENT(ThirdPersonController, "Scripts");
REGISTER_COMPONENT(BallLauncher, "Scripts");
REGISTER_COMPONENT(InputEvents, "Scripts");

void InputEvents::Reflect(Visitor& v) {
    static const char* const kinds[] = { "Event for Everyone", "Event of This Object", "Function in Its Scripts" };
    v.ActionRef("Action", action); v.Enum("Calls", call, kinds, 3); v.Text("On Start", start); v.Text("On Progress", progress); v.Text("On Complete", complete); v.Text("On Cancel", cancel);
}
void InputEvents::Start(Scene&) { if (!Actions::Exists(action)) LOG_WARN("InputEvents on '%s': there is no action '%s' in Window > Input", owner->name.c_str(), action.c_str()); }
void InputEvents::OnInput(Scene& s, const InputEvent& e) {
    if (e.action != action) return; const std::string& n = e.phase == InputEvent::Start ? start : e.phase == InputEvent::Progress ? progress : e.phase == InputEvent::Complete ? complete : cancel; if (n.empty()) return;
    Json a = Json::MakeArray(); a.arr.push_back(e.Table()); if (call == 2) Scripts::Send(s, *owner, n, a); else Scripts::Fire(s, (call ? std::to_string(owner->id) : "scene") + "/" + n, a);
}
REGISTER_COMPONENT(VRHand, "Scripts");
REGISTER_COMPONENT(VRRoom, "Scripts");
REGISTER_COMPONENT(Lifetime, "Scripts");
REGISTER_COMPONENT(Collectible4D, "Scripts");
REGISTER_COMPONENT(ScenePortal, "Scripts");
REGISTER_COMPONENT(StartSpot, "Scripts");

void Rotator4D::Update(Scene&, float dt) {
    Mat4 step;
    for (int p = 0; p < 6; p++) if (speed.a[p] != 0) step = step * RotatePlane(p, speed.a[p] * kDeg * dt);
    owner->transform.rotation = Orthonormalize(owner->transform.rotation * step);
}

void Oscillator4D::Start(Scene&) { origin = owner->WorldPosition(); }
void Oscillator4D::Update(Scene& s, float dt) {
    Vec4 target = origin + offset * (0.5f - 0.5f * std::cos((s.time / period + phase) * 2 * kPi));
    auto* rb = owner->Get<Rigidbody>();
    if (rb && rb->kinematic && dt > 0) rb->velocity = (target - owner->WorldPosition()) / dt;  // moved by physics, so riders are carried
    else owner->SetWorldPosition(target);
}

// ---------------------------------------------------------------- players

void CompletePlayer(Scene& s, GameObject& o) {
    if (!o.Get<Collider>()) { auto* c = o.Add<Collider>(); c->shape = Collider::Hypersphere; c->friction = c->bounciness = 0; }
    if (!o.Get<Rigidbody>()) { auto* b = o.Add<Rigidbody>(); b->mass = 5; b->freezeRotation = true; b->linearDamping = 0; }
    bool camera = false, visible = o.Get<MeshRenderer>() != nullptr;
    s.ForEach([&](GameObject& c) { if (!c.IsDescendantOf(&o)) return; camera |= c.Get<Camera>() != nullptr; visible |= c.Get<MeshRenderer>() != nullptr; });
    if (!camera) { auto* c = s.Create("Player Camera", &o); c->transform.position = { 0, 0.9f, 0, 0 }; c->Add<Camera>(); }
    if (visible || !o.Get<ThirdPersonController>()) return;
    AddCharacter(s, o, { 0.25f, 0.55f, 0.95f, 1 }, false);
}
void AddCharacter(Scene& s, GameObject& o, const Vec4& color, bool looks) {
    auto* body = s.Create("Character", &o); GameObject* head = body; float up = 0;
    if (looks) { head = s.Create("Look", &o); head->transform.position = { 0, 0.9f, 0, 0 }; up = -0.62f; }        // it is where the player's eyes are, and turns with them
    auto part = [&](const char* name, const char* mesh, Vec4 pos, Vec4 scale, Vec4 c, GameObject* parent) { auto* p = s.Create(name, parent); p->transform.position = pos; p->transform.scale = scale; auto* m = p->Add<MeshRenderer>(); m->mesh = mesh; m->color = c; };
    part("Body", "Hypersphere", { 0, looks ? 0.1f : 0, 0, 0 }, { 0.8f, looks ? 1.2f : 1, 0.8f, 0.8f }, color, body);
    part("Head", "Hypersphere", { 0, 0.62f + up, 0, 0 }, Vec4(1, 1, 1, 1) * 0.56f, { 0.98f, 0.82f, 0.65f, 1 }, head);
    part("Left Eye", "Hypersphere", { -0.11f, 0.68f + up, 0.23f, 0 }, Vec4(1, 1, 1, 1) * 0.11f, { 0.08f, 0.08f, 0.12f, 1 }, head);
    part("Right Eye", "Hypersphere", { 0.11f, 0.68f + up, 0.23f, 0 }, Vec4(1, 1, 1, 1) * 0.11f, { 0.08f, 0.08f, 0.12f, 1 }, head);
    part("Backpack", "Tesseract", { 0, 0.08f, -0.4f, 0 }, { 0.46f, 0.5f, 0.24f, 0.46f }, { 0.95f, 0.55f, 0.25f, 1 }, body);
}

void PlayerController::ReflectShared(Visitor& v) {
    v.Float("Speed", speed, 0.05f, 0, 100); v.Float("Sprint", sprint, 0.01f, 1, 10); v.Float("Jump", jump, 0.05f, 0, 100); v.Float("Step Height", stepHeight, 0.01f, 0, 3);
    v.Float("Mouse Sensitivity", sensitivity, 0.005f, 0.01f, 2); v.Float("W Per X", wPerMove.x, 0.005f, -10, 10); v.Float("W Per Y", wPerMove.y, 0.005f, -10, 10); v.Float("W Per Z", wPerMove.z, 0.005f, -10, 10); v.Float("VR Turn Step", vrTurn, 1, 0, 90); v.Bool("Move Along W", alongW); v.Bool("Show Help", showHelp);
}
GameObject* PlayerController::CameraObject() const { for (auto& c : owner->children) if (c->Get<Camera>() && !c->destroyed) return c.get(); return nullptr; }
void PlayerController::Start(Scene& s) { CompletePlayer(s, *owner); if (auto* c = CameraObject(); c && VR::IsActive() && !owner->Get<ThirdPersonController>()) AddHands(s, *c); Arrive(); }
void PlayerController::Arrive() { last = before = owner->WorldPosition(); wanted = {}; pitch = 0; climb = hangs = 0; drift = owed = beyond = 0; own = walked = {}; slide = slid = {}; spawn = owner->WorldPosition(); heading = spawnRotation = owner->WorldRotation(); }
void AddHands(Scene& s, GameObject& camera) {
    bool has = false; s.ForEach([&](GameObject& c) { has |= c.Get<VRHand>() != nullptr; }); if (has) return;
    for (int h = 0; h < 2; h++) {
        auto* o = s.Create(h ? "Right Hand" : "Left Hand", &camera); o->Add<VRHand>()->hand = h;
        auto part = [&](const char* name, const char* mesh, Vec4 pos, Vec4 scale, Vec4 color) { auto* p = s.Create(name, o); p->transform.position = pos; p->transform.scale = scale; auto* m = p->Add<MeshRenderer>(); m->mesh = mesh; m->color = color; m->roughness = 0.4f; };
        Vec4 skin = h ? Vec4(1, 0.6f, 0.3f, 1) : Vec4(0.35f, 0.7f, 1, 1); part("Palm", "Hypersphere", {}, { 0.08f, 0.05f, 0.11f, 0.09f }, skin); part("Finger", "Hypersphere", { h ? -0.015f : 0.015f, 0.005f, 0.075f, 0 }, { 0.022f, 0.022f, 0.09f, 0.04f }, skin);
    }
}
// Lifts the player onto a ledge that stops it. In the slice that is a step of a stair, along W the edge of a floor that starts somewhere else.
void PlayerController::StepUp(const Scene& s, Rigidbody& rb, const Vec4& went, float dt) {
    climb -= dt; hangs = !rb.grounded && std::fabs(rb.velocity.y) < 0.5f ? hangs + dt : 0; auto* c = owner->Get<Collider>(); if (stepHeight <= 0 || dt <= 0 || !c || !c->enabled || c->isTrigger || (!rb.grounded && climb <= 0 && hangs < 0.1f)       /* a round or tapering body can rest on the edge */) return;
    const Vec4 pos = c->Middle(); const Affine4 world = owner->World(); const Mesh4D* mesh = nullptr; if (c->shape == Collider::Convex) if (auto* r = owner->Get<MeshRenderer>()) mesh = r->Shape();
    auto extent = [&](const Vec4& n) {           // how far the collider goes in this direction
        float e = 0; if (mesh) { Settle(*mesh); for (auto& v : mesh->verts) e = std::max(e, Dot(world.m * v.p, n)); return e; } if (c->shape == Collider::Hyperbox) { for (int i = 0; i < 4; i++) e += std::fabs(Dot(world.m.Col(i), n)) * c->size[i] * 0.5f; return e; }
        for (int i = 0; i < 4; i++) e = std::max(e, Length(world.m.Col(i))); return e * c->radius; };
    for (const Vec4& want : { wanted, Vec4(0, 0, 0, wanted.w) }) {
        const float fast = Length(want); if (fast < 0.3f || Dot(went, want) > 0.5f * fast * fast * dt) continue; const Vec4 ahead = want * (1 / fast); const float foot = pos.y - extent(-Axis(1)), reach = extent(ahead) + 0.12f;
        QueryFilter f; f.ignore = { owner }; f.as = c; RayHit hit, wall; Vec4 from = pos + ahead * reach; from.y = foot + stepHeight + 0.02f; if (!Raycast(s, from, -Axis(1), stepHeight, hit, 0, f) || hit.normal.y < 0.7f) continue;
        if (auto* b = hit.object->Get<Rigidbody>(); b && b->enabled && !b->IsHeld()) continue; const float step = hit.point.y - foot; RayHit under; if (Raycast(s, pos, -Axis(1), pos.y - foot + 0.2f, under, 0, f) && hit.point.y < under.point.y + 0.02f) continue;       /* the floor it is on: the collider of a model is a little smaller than the model */ if (step < 0.02f || Raycast(s, pos + Axis(1) * step, ahead, reach, wall, 0.1f, f)) continue;        // what can be pushed is pushed
        rb.velocity.y = std::max(rb.velocity.y, std::clamp(step * 12, 1.0f, 4.0f)); climb = 0.25f; return;
    }
}
void PlayerController::MoveTo(const Vec4& position, const Mat4& rotation) {
    owner->SetWorldPosition(position); owner->SetWorldRotation(rotation); if (auto* b = owner->Get<Rigidbody>()) b->velocity = {};
    if (started) Arrive();
}
void PlayerController::Update(Scene& s, float dt) {
    auto* rb = owner->Get<Rigidbody>();
    if (!rb) return;
    Vec4 pos = owner->WorldPosition(), wish;
    if (pos.y < -25) {
        owner->SetWorldPosition(spawn); owner->SetWorldRotation(spawnRotation); heading = spawnRotation;
        rb->velocity = {}; pitch = 0; last = before = spawn; wanted = {}; drift = owed = beyond = 0; own = walked = {}; slide = slid = {};
        LOG_INFO("Player fell out of the world and was respawned");
        return;
    }
    const bool vr = VR::IsActive();
    if (s.IsPlaying() && vr) {                    // the head looks around by itself; the stick turns the body, in steps by default because that is easier on the stomach
        const float turn = Actions::Value(Actions::kLookRight, Device::VR).held; float step = 0; pitch = 0;
        if (vrTurn <= 0) step = turn * 120 * dt; else if (std::fabs(turn) < 0.3f) turned = false; else if (!turned && std::fabs(turn) > 0.6f) { turned = true; step = turn > 0 ? vrTurn : -vrTurn; }
        heading = heading * RotatePlane(XZ, -step * kDeg); Turned(step);
    }
    if (s.IsPlaying()) {
        // Movements of the mouse count in units of 100 pixels; sticks turn as long as they are held.
        const Actions::Amount intoW = alongW ? Actions::Value(Actions::kTurnW) : Actions::Amount(); const float per = 100 * sensitivity, stick = 150 * dt;
        heading = heading * RotatePlane(ZW, -(intoW.moved * per + intoW.held * 60 * dt) * kDeg);   // turn the view itself into the fourth dimension
        float right = 0, up = 0; for (Device d : { Device::Desk, Device::Pad }) { const auto r = Actions::Value(Actions::kLookRight, d), u = Actions::Value(Actions::kLookUp, d); right += r.moved * per + r.held * stick; up += (intoW.moved ? 0 : u.moved) * per + u.held * stick; }      // looking up and down rests while the mouse turns into W
        heading = Orthonormalize(heading * RotatePlane(XZ, -right * kDeg)); pitch = std::clamp(pitch + up, -88.0f, 88.0f); Turned(right);   // local z towards local x: look right
        wish = { Actions::Value(Actions::kMoveRight).held, 0, Actions::Value(Actions::kMoveForward).held, 0 }; if (vr) wish = RotatePlane(XZ, -VR::HeadYaw() * kDeg) * wish;   // forward is where the head looks
        if (alongW) { float steps; wMove.Read(wish.w, steps); slide += heading.Col(3) * (steps * Actions::Current().w.step); if (const float l = Length(slide); l > 50) slide = slide * (50 / l); }
        if (Actions::Down(Actions::kStraighten)) {              // ease back to a view without any W in it
            const Mat4& r = heading;
            Vec4 f = r.Col(2), ana = Lerp(r.Col(3), Axis(3), std::min(1.0f, dt * 6));
            f.w *= 1 - std::min(1.0f, dt * 6); f.y = 0; f = Normalize(f);
            ana -= Axis(1) * ana.y; ana = Normalize(ana - f * Dot(ana, f));
            if (Length(f) > 0.5f && Length(ana) > 0.5f) {
                Mat4 n; n.SetCol(1, Axis(1)); n.SetCol(2, f); n.SetCol(3, ana); n.SetCol(0, Normalize(-Cross(Axis(1), f, ana)));
                if (Dot(n.Col(0), r.Col(0)) < 0) n.SetCol(0, -n.Col(0));
                heading = n;
            }
        }
    }
    const auto& style = Actions::Current().w; const float faster = std::max(style.speed, 1e-3f); wish.w /= faster; if (Dot(wish, wish) > 1) wish = Normalize(wish); wish.w *= faster;
    Vec4 v = heading * wish * (speed * (s.IsPlaying() && Actions::Down(Actions::kRun) ? sprint : 1.0f)); const Vec4 perMove = style.drift ? wPerMove : Vec4();
    // Every metre along X, Y or Z also moves the player along W, so that walking back leads back in W as well.
    Vec4 moved = pos - last; moved.w = 0; last = pos; rb->keepsW = true;
    for (int i : { 0, 2 }) {                    // no further than walking leads: a collision may push the player back
        walked[i] += own[i] * dt; const float went = std::clamp(moved[i], std::min(walked[i], 0.0f), std::max(walked[i], 0.0f)), room = std::fabs(own[i]) * 0.05f; moved[i] = went; walked[i] = std::clamp(walked[i] - went, -room, room);
    }
    // At the limit of the scene along W it stays, but how far the way would have led beyond is remembered: who walks back sees the same places as before.
    const auto& env = s.env; const int over = !env.limitW ? 0 : pos.w >= env.KeepW(1e9f) - 5e-3f ? 1 : pos.w <= env.KeepW(-1e9f) + 5e-3f ? -1 : 0; if (over * beyond <= 0) beyond = 0;
    { Vec4 had = slid; had.w += drift; if (over * had.w > 0 && over * rb->velocity.w < 1e-4f) had.w = rb->velocity.w; rb->velocity -= had; } slide -= slid * dt; if (Length(slide) < 1e-4f) slide = {};
    if (Length(moved) > 3) owed = beyond = 0; else owed += Dot(moved, perMove) - drift * dt;      // (a jump that long was a teleport)
    float grip = 1 - std::exp(-dt * (rb->grounded ? 14.0f : 4.0f));
    for (int i : { 0, 2, 3 }) { rb->velocity[i] += (v[i] - rb->velocity[i]) * grip; own[i] += (v[i] - own[i]) * grip; }
    if (s.IsPlaying() && rb->grounded && Actions::Pressed(Actions::kJump)) { rb->velocity.y = jump; rb->grounded = false; }
    { Vec4 u = rb->velocity; u.w = 0; for (int i : { 0, 2 }) u[i] = std::clamp(u[i], std::min(own[i], 0.0f), std::max(own[i], 0.0f)); const float rate = Dot(u, perMove); drift = rate + owed * 10; if (over) { const float at = beyond + owed + rate * dt; owed = at - rate * dt; drift = rate + owed * 10; beyond = 0; if (at * over > 0) { beyond = at; owed = -rate * dt; drift = 0; } else if (drift * over > 0) drift = 0; } rb->velocity.w += drift; slid = slide * 10; if (const float l = Length(slid); l > 25) slid = slid * (25 / l); rb->velocity += slid; }
    StepUp(s, *rb, pos - before, dt); before = pos; wanted = Vec4(own.x, 0, own.z, own.w + drift) + slid; if (over * wanted.w > 0) wanted.w = 0;
    Place(s, dt, wish);

    if (!showHelp) return;
    bool throws = owner->Get<BallLauncher>() != nullptr; for (auto& c : owner->children) throws |= c->Get<BallLauncher>() != nullptr;
    char line[160];
    snprintf(line, sizeof line, "W %+.2f     Gems %d", pos.w, s.score);
    s.hud.push_back(line);
    auto help = [&](Device d) {                 // names the buttons that are set now
        std::string t; auto add = [&](const std::string& keys, const char* what) { if (!keys.empty()) t += (t.empty() ? "" : "   ") + keys + " " + what; }; auto hint = [&](const char* a) { return Actions::Hint(a, d); };
        std::string f = hint(Actions::kMoveForward), r = hint(Actions::kMoveRight); if (f.size() == 3 && r.size() == 3 && f[1] == '/' && r[1] == '/') add({ f[2], r[0], f[0], r[2] }, "move"); else add(f + (f.empty() || r.empty() ? "" : ", ") + r, "move");
        if (alongW && style.mode != Actions::WStyle::Off) add(hint(Actions::kMoveW), style.mode == Actions::WStyle::Steps ? "one step kata/ana (W axis)" : "kata/ana (W axis)"); add(hint(Actions::kJump), "jump"); if (throws) add(hint(Actions::kThrow), "throw");
        if (alongW) { add(hint(Actions::kTurnW), "turn into W"); add(hint(Actions::kStraighten), "straighten"); } return t;
    };
    bool usual = alongW && style.mode == Actions::WStyle::Glide; for (auto& a : Actions::Defaults().actions) if (auto* c = Actions::Current().Find(a.name)) { std::string was, is; for (auto& b : a.bindings) if (b.On() == Device::VR) was += Text(b) + " "; for (auto& b : c->bindings) if (b.On() == Device::VR) is += Text(b) + " "; usual &= was == is; }
    if (vr && !usual) { s.hud.push_back(help(Device::VR)); return; }
    if (vr && (VR::Get().hands[0].bare || VR::Get().hands[1].bare)) { s.hud.push_back("Pinch with the left index finger and move the hand: walk   Right middle finger: turn, up and down: kata/ana (W axis)   Right ring finger: jump   Fist or pinch: pick up" + std::string(throws ? "   Right index finger: throw" : "")); return; }
    if (vr) { s.hud.push_back("Left stick: move (press: run)   Right stick: turn, up and down: kata/ana (W axis)   A: jump   B: straighten   Hold X and turn: into W   Grip: pick up" + std::string(throws ? "   Right trigger: throw" : "")); return; }
    s.hud.push_back(help(Input::LastUsed() == Device::Pad ? Device::Pad : Device::Desk));
}
void FirstPersonController::Place(Scene&, float, const Vec4&) {
    owner->SetWorldRotation(heading);
    if (auto* c = CameraObject()) c->transform.rotation = RotatePlane(YZ, -pitch * kDeg);
}
void ThirdPersonController::Reflect(Visitor& v) {
    ReflectShared(v); v.Float("Camera Distance", distance, 0.05f, 0.5f, 100); v.Float("Camera Height", height, 0.02f, -10, 20); v.Float("Shoulder Offset", shoulder, 0.02f, -10, 10);
    v.Float("Turn Speed", turnSpeed, 5, 10, 5000); v.Bool("Face Camera", faceCamera); v.Bool("Turn Model Around", turnAround);
}
void ThirdPersonController::Arrive() { PlayerController::Arrive(); pitch = -14; facing = 0; reach = distance; back = FacesBack(*owner) != turnAround; if (back) heading = spawnRotation = Orthonormalize(heading * RotatePlane(XZ, kPi)); }     // the character stays as it stands in the scene, and the camera goes behind it
void ThirdPersonController::Place(Scene& s, float dt, const Vec4& wish) {
    // The character turns towards where it walks, but only within the visible slice: it always keeps the camera's
    // ana direction, so that moving through W never turns part of it out of sight.
    float want = facing; if (faceCamera) want = 0; else if (wish.x != 0 || wish.z != 0) want = std::atan2(wish.x, wish.z) / kDeg;
    float d = std::remainder(want - facing, 360.0f), most = turnSpeed * dt; facing = std::remainder(facing + std::clamp(d, -most, most), 360.0f);
    owner->SetWorldRotation(heading * RotatePlane(XZ, (back ? 180 - facing : -facing) * kDeg));
    auto* camera = CameraObject(); if (!camera) return;
    Mat4 view = heading * RotatePlane(YZ, -pitch * kDeg); QueryFilter f; f.ignore = { owner };
    auto clear = [&](const Vec4& from, const Vec4& dir, float length) { RayHit h; return length > 0 && Raycast(s, from, dir, length, h, 0.2f, f) ? h.distance : length; };
    Vec4 pivot = owner->WorldPosition(), up = heading.Col(1) * (height < 0 ? -1.0f : 1.0f), side = heading.Col(0) * (shoulder < 0 ? -1.0f : 1.0f);
    pivot += up * clear(pivot, up, std::fabs(height)); pivot += side * clear(pivot, side, std::fabs(shoulder));
    float room = clear(pivot, -view.Col(2), distance);
    reach = room < reach ? room : reach + (room - reach) * (1 - std::exp(-dt * 6));   // in at once, out again gently
    camera->SetWorldPosition(pivot - view.Col(2) * reach); camera->SetWorldRotation(view);
}

void VRHand::Reflect(Visitor& v) { static const char* const names[] = { "Left", "Right" }; v.Enum("Hand", hand, names, 2); v.Bool("Can Grab", canGrab); v.Float("Reach", reach, 0.005f, 0.01f, 2); v.Bool("Show Fingers", fingers); }
// A bare hand: one stretched ball per bone. What else the hand consists of is hidden meanwhile.
void VRHand::ShowFingers(Scene& s, bool on) {
    static const int ends[][2] = { { 1, 2 }, { 2, 3 }, { 3, 4 }, { 4, 5 }, { 1, 7 }, { 7, 8 }, { 8, 9 }, { 9, 10 }, { 1, 12 }, { 12, 13 }, { 13, 14 }, { 14, 15 }, { 1, 17 }, { 17, 18 }, { 18, 19 }, { 19, 20 }, { 1, 22 }, { 22, 23 }, { 23, 24 }, { 24, 25 } };
    if (on && bones.empty()) {
        Vec4 color = hand ? Vec4(1, 0.6f, 0.3f, 1) : Vec4(0.35f, 0.7f, 1, 1); for (auto& c : owner->children) if (auto* m = c->Get<MeshRenderer>()) { color = m->Look().color; break; }
        for (size_t i = 0; i < std::size(ends); i++) { auto* b = s.Create("Bone", owner); auto* m = b->Add<MeshRenderer>(); m->mesh = "600-Cell"; m->color = color; m->roughness = 0.5f; m->outline = false; bones.push_back(b->id); }
    }
    for (auto& c : owner->children) { bool bone = std::find(bones.begin(), bones.end(), c->id) != bones.end(); if (!bones.empty()) c->active = bone == on; }
    if (!on) return; auto& h = VR::Get().hands[hand]; const VR::Rig rig = VR::RigOf(s);
    for (size_t i = 0; i < bones.size(); i++) if (auto* b = s.Find(bones[i])) {
        const int p = ends[i][0], q = ends[i][1]; const Vec4 a = h.joints[p].pos, e = h.joints[q].pos, d = e - a; const float l = Length(d); if (l < 1e-4f) { b->active = false; continue; }
        Vec4 f = d / l, u = h.joints[q].rot.Col(1); u = u - f * Dot(u, f); u.w = 0; if (Dot(u, u) < 1e-4f) u = h.joints[q].rot.Col(0) - f * Dot(h.joints[q].rot.Col(0), f); u = Normalize(u); Mat4 r; r.SetCol(1, u); r.SetCol(2, f); r.SetCol(0, Vec4(u.y * f.z - u.z * f.y, u.z * f.x - u.x * f.z, u.x * f.y - u.y * f.x, 0));
        b->SetWorldPosition(rig.pos + rig.basis * ((a + e) * 0.5f)); b->SetWorldRotation(rig.basis * r); const float w = std::clamp((h.radius[p] + h.radius[q]) * 1.15f, 0.01f, 0.06f); b->transform.scale = { p == VR::Wrist ? w * 1.25f : w, w, (l + w * 0.8f), 0.05f };
    }
}
void VRHand::Update(Scene& s, float dt) {
    auto p = VR::HandInScene(s, hand); auto& own = VR::Get().hands[hand]; if (!p.tracked || dt <= 0) return; const bool bare = own.bare;
    owner->SetWorldPosition(p.pos); owner->SetWorldRotation(p.rot); if (fingers) ShowFingers(s, bare);
    // Bare hands pick things up with a fist or, when something is between the fingers, with a pinch.
    const bool pinch = bare && own.finger >= 0 && (own.inReach || held); const Vec4 at = bare ? VR::InScene(VR::RigOf(s), { true, own.finger >= 0 || own.squeeze < 0.5f ? VR::PinchPoint(own) : own.grip.pos, {} }).pos : p.pos;
    const bool grip = s.IsPlaying() && canGrab && (pinch || own.squeeze > (squeezed ? 0.35f : 0.6f)), pressed = grip && !squeezed; squeezed = grip;
    GameObject* o = held ? s.Find(held) : nullptr; auto* b = o ? o->Get<Rigidbody>() : nullptr; auto* c = o ? o->Get<Collider>() : nullptr; if (!b || !c) held = 0;
    if ((pressed || (bare && own.finger < 0)) && !held) {
        GameObject* player = owner; while (player->parent) player = player->parent;
        QueryFilter f; f.ignore = { player }; float best = 1e9f; o = nullptr;
        for (auto* x : OverlapSphere(s, at, bare ? reach * 0.4f : reach, f)) if (auto* rb = x->Get<Rigidbody>(); rb && !rb->kinematic) if (float d = Length(x->WorldPosition() - at); d < best) { best = d; o = x; }
        own.inReach = o != nullptr;
        if (o && pressed) {
            if (s.net) s.net->Take(s, *o); held = o->id; b = o->Get<Rigidbody>(); c = o->Get<Collider>(); wasTrigger = c->isTrigger; wasGravity = b->gravityScale; c->isTrigger = true; b->gravityScale = 0;   // in the hand it does not push the player away
            Mat4 back = Transpose(p.rot); offset = back * (o->WorldPosition() - p.pos); turn = back * o->WorldRotation(); for (auto& r : recent) r = b->velocity; VR::Vibrate(hand, 0.4f, 0.05f);
        }
    }
    own.holding = held != 0; if (!held) return;
    if (const Vec4 there = p.pos + p.rot * offset; Length(there - o->WorldPosition()) > 3) o->SetWorldPosition(there);      // the player was put somewhere else
    Vec4 v = (p.pos + p.rot * offset - o->WorldPosition()) / dt; float speed = Length(v); if (speed > 40) v = v * (40 / speed);
    b->velocity = recent[next++ % 4] = v; b->angular = {}; o->SetWorldRotation(p.rot * turn);
    if (!grip) { c->isTrigger = wasTrigger; b->gravityScale = wasGravity; held = 0; own.holding = false; b->velocity = (recent[0] + recent[1] + recent[2] + recent[3]) * 0.25f; }   // the hand's speed over the last moments
}
void VRRoom::Reflect(Visitor& v) {
    static const char* const looks[] = { "Invisible", "Hides What Is Behind", "Material" }; v.Enum("Look", look, looks, 3); if (!v.Interactive() || look == Visible) v.MaterialRef("Material", material);
    v.Bool("Solid", solid); v.Float("Size Along W", sizeW, 0.1f, 0.1f, 1000); v.Float("Move Along W", moveW, 0.05f, 0, 50); v.Bool("Add Hands", hands); v.Bool("Test Room Without Headset", testRoom);
}
void VRRoom::Update(Scene& s, float dt) {
    auto& vr = VR::Get(); const VR::Rig rig = VR::RigOf(s); if (!rig.valid) return; auto* camera = FindGameCamera(s); GameObject* root = camera->owner; while (root->parent) root = root->parent; const bool player = root->Get<PlayerController>() != nullptr;
    if (vr.active) {
        vr.wantRoom = true; if (hands) AddHands(s, *camera->owner);
        if (vr.roomState == VR::RoomEmpty || vr.roomState == VR::RoomDenied) {
            s.hud.push_back(vr.roomState == VR::RoomDenied ? "The game may not see the scan of your room. Allow it in the headset's settings." : vr.hands[1].bare ? "Your room is not scanned yet. Pinch with the right little finger to scan it." : "Your room is not scanned yet. Press B to scan it.");
            if (vr.roomState == VR::RoomEmpty && s.IsPlaying() && Input::Pressed(Key::R)) vr.scanRoom = true;
        }
    }
    if (!player && s.IsPlaying() && moveW > 0) { float glide, steps; wMove.Read(glide, steps); if (glide || steps) root->SetWorldPosition(root->WorldPosition() + rig.basis.Col(3) * (glide * moveW * dt + steps * Actions::Current().w.step)); }
    const bool scan = vr.active && !vr.room.empty(); static const std::vector<VR::RoomPart> none, floor = [] { VR::RoomPart p = VR::TestRoom()[0]; p.pose.pos.x = p.pose.pos.z = 0; p.size.x = p.size.y = 40; return std::vector<VR::RoomPart>{ p }; }();
    auto& list = scan ? vr.room : vr.active ? floor : testRoom ? VR::TestRoom() : none;     // in a headset without a scan: at least a floor
    if (vr.active && !scan && (vr.roomState < VR::RoomReady || vr.roomState == VR::RoomDenied) && (waited += dt) < 20) s.hold = true;      // nothing falls before the tables are there
    const bool plain = !(look != HidesOthers || vr.passthrough);      // without the real room behind the scene, its parts are drawn
    const int now = (scan ? vr.roomVersion + 1 : 0) * 2 + (plain ? 1 : 0) + (vr.active ? 1000000 : 0);
    if (version != now || parts.size() != list.size()) {
        for (auto id : parts) if (auto* o = s.Find(id)) s.Destroy(*o); parts.clear(); version = now;
        for (auto& p : list) {
            if (p.label == "WINDOW_FRAME" || p.label == "DOOR_FRAME" || p.label == "WALL_ART") { parts.push_back(0); continue; }      // they lie in a wall
            std::string name = p.label == "WALL_FACE" || p.label == "INVISIBLE_WALL_FACE" ? "WALL" : p.label; for (size_t i = 0; i < name.size(); i++) name[i] = name[i] == '_' ? ' ' : i ? (char)tolower(name[i]) : name[i];
            auto* o = s.Create(name, owner); parts.push_back(o->id); if (solid) { auto* c = o->Add<Collider>(); c->bounciness = 0.3f; } if (look == Hidden) continue;
            auto* m = o->Add<MeshRenderer>(); m->mesh = "Tesseract"; m->castShadow = m->outline = false; if (plain) { m->color = p.size.z > 0.01f ? Vec4(0.5f, 0.42f, 0.34f, 1) : name == "Floor" ? Vec4(0.4f, 0.33f, 0.28f, 1) : Vec4(0.6f, 0.6f, 0.58f, 1); m->specular = 0.1f; } else if (look == HidesOthers) { m->depth = Surface::HidesOnly; m->renderOrder = -1000; } else m->material = material;
        }
    }
    const Affine4 at = owner->World(); Vec4 grown; for (int i = 0; i < 4; i++) grown[i] = std::max(Length(at.m.Col(i)), 1e-6f);
    const VR::Rig now2 = VR::RigOf(s);
    for (size_t i = 0; i < parts.size(); i++) if (auto* o = parts[i] ? s.Find(parts[i]) : nullptr) {
        auto& p = list[i]; Vec4 size = p.size, center = p.pose.pos; size.w = sizeW; if (size.z < 0.01f) { size.z = 0.2f; center += p.pose.rot.Col(2) * 0.1f; }     // walls get their thickness on the far side
        o->SetWorldRotation(now2.basis * p.pose.rot); o->SetWorldPosition(now2.pos + now2.basis * center); o->transform.scale = { size.x / grown.x, size.y / grown.y, size.z / grown.z, size.w / grown.w };
    }
}
void BallLauncher::Update(Scene& s, float) {
    if (!s.IsPlaying() || !Actions::Pressed(Actions::kThrow)) return;
    Affine4 w = owner->World(); Mat4 r = owner->WorldRotation();
    static const Vec4 palette[] = { { 1, 0.45f, 0.2f, 1 }, { 0.2f, 0.75f, 1, 1 }, { 1, 0.85f, 0.25f, 1 }, { 0.55f, 0.95f, 0.45f, 1 } };
    auto* o = s.Create("Hyperball");
    Vec4 dir = r.Col(2), from = w.t; const bool third = owner->parent && owner->parent->Get<ThirdPersonController>();
    if (auto p = third ? VR::HeadInScene(s) : VR::HandInScene(s, 1, true); VR::IsActive() && p.tracked) { w.t = from = p.pos; dir = p.rot.Col(2); }
    if (GameObject* p = owner->parent; p && p->Get<ThirdPersonController>()) {      // from the character, towards what the crosshair shows
        QueryFilter f; f.ignore = { p }; RayHit h; Vec4 aim = Raycast(s, w.t, dir, 200, h, 0, f) ? w.t + dir * h.distance : w.t + dir * 60;
        from = p->WorldPosition() + p->Up() * 0.4f; if (Dot(aim - from, dir) > 1) dir = Normalize(aim - from);
    }
    o->transform.position = from + dir * (VR::IsActive() && !third ? radius + 0.12f : 1.0f); if (VR::IsActive()) VR::Vibrate(1, 0.5f, 0.06f);
    o->transform.scale = Vec4(1, 1, 1, 1) * (radius * 2);
    auto* m = o->Add<MeshRenderer>(); m->mesh = "Hypersphere"; m->color = palette[fired++ % 4]; m->roughness = 0.25f;
    auto* c = o->Add<Collider>(); c->shape = Collider::Hypersphere; c->bounciness = 0.5f;
    auto* rb = o->Add<Rigidbody>(); rb->mass = 0.6f; rb->startVelocity = dir * speed;
    o->Add<Lifetime>()->seconds = lifetime; rb->velocity = rb->startVelocity; if (s.net) { o->Add<NetworkObject>(); Net::Share(s, *o); }     // the others see it too
}

static std::string CollectedKey(const Scene& s, const GameObject& o) { return "collected/" + s.name + "/" + o.name; }
void Collectible4D::Start(Scene& s) { if (s.globals.count(CollectedKey(s, *owner))) s.Destroy(*owner); }
void Collectible4D::OnCollision(Scene& s, GameObject& other) {
    if (!other.Get<PlayerController>()) return;
    s.score++;
    s.globals[CollectedKey(s, *owner)] = 1;
    s.Destroy(*owner);
    LOG_INFO("Collected '%s' (%d so far)", owner->name.c_str(), s.score);
}

void StartSpot::Reflect(Visitor& v) {
    static const char* const kSeen[] = { "Where It Is", "Between W Values", "Around the Player" };
    v.PrefabRef("Player", player); v.Enum("Seen by Others", seenBy, kSeen, 3); v.Float("From W", fromW); v.Float("To W", toW);
}
bool StartSpot::Shows(float viewerW, float playerW, float& from, float& to) const {
    from = to = 0; if (seenBy == WhereItIs) return true; const float at = seenBy == BetweenW ? playerW : 0; from = std::min(fromW, toW) - at; to = std::max(fromW, toW) - at; const float w = viewerW - playerW; return w >= from && w <= to;
}
std::vector<StartSpot*> StartSpot::In(const Scene& s) { std::vector<StartSpot*> r; s.ForEach([&](GameObject& o) { if (auto* p = o.Get<StartSpot>(); p && p->enabled && !o.destroyed && o.IsActiveInHierarchy()) r.push_back(p); }); return r; }
void StartSpot::Put(GameObject& who) const { Put(who, owner->WorldPosition(), owner->WorldRotation()); }
void StartSpot::Put(GameObject& who, const Vec4& at, const Mat4& facing) {
    Mat4 r = facing; if (auto* t = who.Get<ThirdPersonController>(); t && FacesBack(who) != t->turnAround) r = Orthonormalize(r * RotatePlane(XZ, kPi));      // the front of its model points backwards
    if (auto* c = who.Get<PlayerController>()) c->MoveTo(at, r); else { who.SetWorldPosition(at); who.SetWorldRotation(r); }
}
std::vector<std::string> StartSpot::Cast(const Scene& s) {
    std::vector<std::string> r{ "" }; for (auto* p : In(s)) { r.push_back(p->player); if (r[0].empty()) r[0] = p->player; }
    if (r[0].empty()) return {}; for (auto& x : r) if (x.empty()) x = r[0]; return r;
}
GameObject* StartSpot::Make(Scene& s, const std::string& prefab, GameObject* instead) const {
    GameObject& at = *owner; auto* made = s.SpawnPrefab(prefab, at.WorldPosition(), at.WorldRotation()); if (!made) return nullptr; if (instead) { instead->active = false; s.Destroy(*instead); } made->active = true; Put(*made);
    bool plays = false, sees = false; s.ForEach([&](GameObject& o) { if (&o != made && !o.IsDescendantOf(made)) return; plays |= o.Get<PlayerController>() != nullptr; sees |= o.Get<Camera>() != nullptr; });
    // Only one player and one camera can be in charge.
    s.ForEach([&](GameObject& o) {
        if (&o == made || o.IsDescendantOf(made) || !o.IsActiveInHierarchy()) return;
        if (plays && o.Get<PlayerController>()) { o.active = false; LOG_INFO("Switched off '%s', since the player comes from the start spot '%s'", o.name.c_str(), at.name.c_str()); return; }
        if (auto* c = o.Get<Camera>(); c && c->enabled && (plays || sees)) c->enabled = false;
    });
    return made;
}
void StartSpot::Begin(Scene& s) {               // as the first player; NetSession::Place changes that for the others, whose number is known only then
    StartSpot* spot = nullptr; const auto all = In(s); if (all.empty()) return; for (auto* p : all) if (!spot && !p->player.empty()) spot = p;
    if (!spot) { LOG_WARN("The start spot '%s' has no player: choose a prefab for it", all[0]->owner->name.c_str()); return; }
    spot->Make(s, spot->player);
}

void ScenePortal::OnCollision(Scene& s, GameObject& other) {
    if (!other.Get<PlayerController>()) return;
    if (target.empty()) LOG_WARN("Portal '%s' has no target scene", owner->name.c_str());
    else s.LoadScene(target);
}
