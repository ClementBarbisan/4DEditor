#include "Behaviours.h"
#include "../engine/Input.h"
#include "../engine/Log.h"
#include "../engine/Physics4D.h"
#include "../engine/VR.h"
#include <cstdio>

REGISTER_COMPONENT(Rotator4D, "Scripts");
REGISTER_COMPONENT(Oscillator4D, "Scripts");
REGISTER_COMPONENT(FirstPersonController, "Scripts");
REGISTER_COMPONENT(ThirdPersonController, "Scripts");
REGISTER_COMPONENT(BallLauncher, "Scripts");
REGISTER_COMPONENT(VRHand, "Scripts");
REGISTER_COMPONENT(VRRoom, "Scripts");
REGISTER_COMPONENT(Lifetime, "Scripts");
REGISTER_COMPONENT(Collectible4D, "Scripts");
REGISTER_COMPONENT(ScenePortal, "Scripts");

void Rotator4D::Update(Scene&, float dt) {
    Mat4 step;
    for (int p = 0; p < 6; p++) if (speed.a[p] != 0) step = step * RotatePlane(p, speed.a[p] * kDeg * dt);
    owner->transform.rotation = Orthonormalize(owner->transform.rotation * step);
}

void Oscillator4D::Start(Scene&) { origin = owner->World().t; }
void Oscillator4D::Update(Scene& s, float dt) {
    Vec4 target = origin + offset * (0.5f - 0.5f * std::cos((s.time / period + phase) * 2 * kPi));
    auto* rb = owner->Get<Rigidbody>();
    if (rb && rb->kinematic && dt > 0) rb->velocity = (target - owner->World().t) / dt;  // moved by physics, so riders are carried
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
    auto* body = s.Create("Character", &o);
    auto part = [&](const char* name, const char* mesh, Vec4 pos, Vec4 scale, Vec4 color) { auto* p = s.Create(name, body); p->transform.position = pos; p->transform.scale = scale; auto* m = p->Add<MeshRenderer>(); m->mesh = mesh; m->color = color; };
    part("Body", "Hypersphere", { 0, 0, 0, 0 }, { 0.8f, 1, 0.8f, 0.8f }, { 0.25f, 0.55f, 0.95f, 1 });
    part("Head", "Hypersphere", { 0, 0.62f, 0, 0 }, Vec4(1, 1, 1, 1) * 0.56f, { 0.98f, 0.82f, 0.65f, 1 });
    part("Left Eye", "Hypersphere", { -0.11f, 0.68f, 0.23f, 0 }, Vec4(1, 1, 1, 1) * 0.11f, { 0.08f, 0.08f, 0.12f, 1 });
    part("Right Eye", "Hypersphere", { 0.11f, 0.68f, 0.23f, 0 }, Vec4(1, 1, 1, 1) * 0.11f, { 0.08f, 0.08f, 0.12f, 1 });
    part("Backpack", "Tesseract", { 0, 0.08f, -0.4f, 0 }, { 0.46f, 0.5f, 0.24f, 0.46f }, { 0.95f, 0.55f, 0.25f, 1 });
}

void PlayerController::ReflectShared(Visitor& v) {
    v.Float("Speed", speed, 0.05f, 0, 100); v.Float("Sprint", sprint, 0.01f, 1, 10); v.Float("Jump", jump, 0.05f, 0, 100);
    v.Float("Mouse Sensitivity", sensitivity, 0.005f, 0.01f, 2); v.Float("W Per X", wPerMove.x, 0.005f, -10, 10); v.Float("W Per Y", wPerMove.y, 0.005f, -10, 10); v.Float("W Per Z", wPerMove.z, 0.005f, -10, 10); v.Float("VR Turn Step", vrTurn, 1, 0, 90); v.Bool("Show Help", showHelp);
}
GameObject* PlayerController::CameraObject() const { for (auto& c : owner->children) if (c->Get<Camera>() && !c->destroyed) return c.get(); return nullptr; }
void PlayerController::Start(Scene& s) { CompletePlayer(s, *owner); if (auto* c = CameraObject(); c && VR::Active() && !owner->Get<ThirdPersonController>()) AddHands(s, *c); last = owner->World().t; drift = owed = 0; spawn = owner->World().t; heading = spawnRotation = owner->WorldRotation(); }
void AddHands(Scene& s, GameObject& camera) {
    bool has = false; s.ForEach([&](GameObject& c) { has |= c.Get<VRHand>() != nullptr; }); if (has) return;
    for (int h = 0; h < 2; h++) {
        auto* o = s.Create(h ? "Right Hand" : "Left Hand", &camera); o->Add<VRHand>()->hand = h;
        auto part = [&](const char* name, const char* mesh, Vec4 pos, Vec4 scale, Vec4 color) { auto* p = s.Create(name, o); p->transform.position = pos; p->transform.scale = scale; auto* m = p->Add<MeshRenderer>(); m->mesh = mesh; m->color = color; m->roughness = 0.4f; };
        Vec4 skin = h ? Vec4(1, 0.6f, 0.3f, 1) : Vec4(0.35f, 0.7f, 1, 1); part("Palm", "Hypersphere", {}, { 0.08f, 0.05f, 0.11f, 0.09f }, skin); part("Finger", "Hypersphere", { h ? -0.015f : 0.015f, 0.005f, 0.075f, 0 }, { 0.022f, 0.022f, 0.09f, 0.04f }, skin);
    }
}
void PlayerController::Update(Scene& s, float dt) {
    auto* rb = owner->Get<Rigidbody>();
    if (!rb) return;
    Vec4 pos = owner->World().t, wish;
    if (pos.y < -25) {
        owner->SetWorldPosition(spawn); owner->SetWorldRotation(spawnRotation); heading = spawnRotation;
        rb->velocity = {}; pitch = 0; last = spawn; drift = owed = 0;
        LOG_INFO("Player fell out of the world and was respawned");
        return;
    }
    const bool vr = VR::Active();
    if (s.gameInput && vr) {                    // the head looks around by itself; the stick turns the body, in steps by default because that is easier on the stomach
        auto& k = Input::GetSticks(); float step = 0; pitch = 0;
        if (vrTurn <= 0) step = k.turn * 120 * dt; else if (std::fabs(k.turn) < 0.3f) turned = false; else if (!turned && std::fabs(k.turn) > 0.6f) { turned = true; step = k.turn > 0 ? vrTurn : -vrTurn; }
        heading = Orthonormalize(heading * RotatePlane(XZ, -step * kDeg) * RotatePlane(ZW, -k.turnW * 60 * dt * kDeg)); Turned(step);
    }
    if (s.gameInput) {
        float dx, dy; Input::MouseDelta(dx, dy);
        if (Input::Down(Key::MouseRight)) heading = heading * RotatePlane(ZW, -dx * sensitivity * kDeg);   // turn the view itself into the fourth dimension
        else {
            heading = heading * RotatePlane(XZ, -dx * sensitivity * kDeg);   // local z towards local x: look right
            pitch = std::clamp(pitch - dy * sensitivity, -88.0f, 88.0f); Turned(dx * sensitivity);
        }
        heading = Orthonormalize(heading);
        auto axis = [](Key plus, Key minus) { return (float)Input::Down(plus) - (float)Input::Down(minus); };
        wish = { axis(Key::D, Key::A), 0, axis(Key::W, Key::S), axis(Key::E, Key::Q) };
        if (vr) { auto& k = Input::GetSticks(); wish += Vec4(k.right, 0, k.forward, k.ana); wish = RotatePlane(XZ, -VR::HeadYaw() * kDeg) * wish; }   // forward is where the head looks
        if (Input::Down(Key::R)) {              // ease back to a view without any W in it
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
    if (Dot(wish, wish) > 1) wish = Normalize(wish);
    Vec4 v = heading * wish * (speed * (s.gameInput && Input::Down(Key::Shift) ? sprint : 1.0f));
    // Every metre along X, Y or Z also moves the player along W, so that walking back leads back in W as well.
    Vec4 moved = pos - last; moved.w = 0; last = pos; rb->velocity.w -= drift;
    if (Length(moved) > 3) owed = 0; else owed += Dot(moved, wPerMove) - drift * dt;      // (a jump that long was a teleport)
    float grip = 1 - std::exp(-dt * (rb->grounded ? 14.0f : 4.0f));
    for (int i : { 0, 2, 3 }) rb->velocity[i] += (v[i] - rb->velocity[i]) * grip;
    if (s.gameInput && rb->grounded && Input::Pressed(Key::Space)) { rb->velocity.y = jump; rb->grounded = false; }
    { Vec4 u = rb->velocity; u.w = 0; drift = Dot(u, wPerMove) + owed * 10; rb->velocity.w += drift; }
    Place(s, dt, wish);

    if (!showHelp) return;
    bool throws = owner->Get<BallLauncher>() != nullptr; for (auto& c : owner->children) throws |= c->Get<BallLauncher>() != nullptr;
    char line[160];
    snprintf(line, sizeof line, "W %+.2f     Gems %d", pos.w, s.score);
    s.hud.push_back(line);
    if (vr && (VR::Get().hands[0].bare || VR::Get().hands[1].bare)) { s.hud.push_back("Pinch with the left index finger and move the hand: walk   Right middle finger: turn, up and down: kata/ana (W axis)   Right ring finger: jump   Fist or pinch: pick up" + std::string(throws ? "   Right index finger: throw" : "")); return; }
    if (vr) { s.hud.push_back("Left stick: move (press: run)   Right stick: turn, up and down: kata/ana (W axis)   A: jump   B: straighten   Hold X and turn: into W   Grip: pick up" + std::string(throws ? "   Right trigger: throw" : "")); return; }
    s.hud.push_back(Input::Label(Key::W) + Input::Label(Key::A) + Input::Label(Key::S) + Input::Label(Key::D) + " move   " +
                    Input::Label(Key::Q) + "/" + Input::Label(Key::E) + " kata/ana (W axis)   Space jump   " + (throws ? "Left mouse throw   " : "") + "Hold right mouse to turn into W   " +
                    Input::Label(Key::R) + " straighten");
}
void FirstPersonController::Place(Scene&, float, const Vec4&) {
    owner->SetWorldRotation(heading);
    if (auto* c = CameraObject()) c->transform.rotation = RotatePlane(YZ, -pitch * kDeg);
}
void ThirdPersonController::Reflect(Visitor& v) {
    ReflectShared(v); v.Float("Camera Distance", distance, 0.05f, 0.5f, 100); v.Float("Camera Height", height, 0.02f, -10, 20); v.Float("Shoulder Offset", shoulder, 0.02f, -10, 10);
    v.Float("Turn Speed", turnSpeed, 5, 10, 5000); v.Bool("Face Camera", faceCamera);
}
void ThirdPersonController::Start(Scene& s) { PlayerController::Start(s); pitch = -14; facing = 0; reach = distance; }
void ThirdPersonController::Place(Scene& s, float dt, const Vec4& wish) {
    // The character turns towards where it walks, but only within the visible slice: it always keeps the camera's
    // ana direction, so that moving through W never turns part of it out of sight.
    float want = facing; if (faceCamera) want = 0; else if (wish.x != 0 || wish.z != 0) want = std::atan2(wish.x, wish.z) / kDeg;
    float d = std::remainder(want - facing, 360.0f), most = turnSpeed * dt; facing = std::remainder(facing + std::clamp(d, -most, most), 360.0f);
    owner->SetWorldRotation(heading * RotatePlane(XZ, -facing * kDeg));
    auto* camera = CameraObject(); if (!camera) return;
    Mat4 view = heading * RotatePlane(YZ, -pitch * kDeg); QueryFilter f; f.ignore = { owner };
    auto clear = [&](const Vec4& from, const Vec4& dir, float length) { RayHit h; return length > 0 && Raycast(s, from, dir, length, h, 0.2f, f) ? h.distance : length; };
    Vec4 pivot = owner->World().t, up = heading.Col(1) * (height < 0 ? -1.0f : 1.0f), side = heading.Col(0) * (shoulder < 0 ? -1.0f : 1.0f);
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
    const bool grip = s.gameInput && canGrab && (pinch || own.squeeze > (squeezed ? 0.35f : 0.6f)), pressed = grip && !squeezed; squeezed = grip;
    GameObject* o = held ? s.Find(held) : nullptr; auto* b = o ? o->Get<Rigidbody>() : nullptr; auto* c = o ? o->Get<Collider>() : nullptr; if (!b || !c) held = 0;
    if ((pressed || (bare && own.finger < 0)) && !held) {
        GameObject* player = owner; while (player->parent) player = player->parent;
        QueryFilter f; f.ignore = { player }; float best = 1e9f; o = nullptr;
        for (auto* x : OverlapSphere(s, at, bare ? reach * 0.4f : reach, f)) if (auto* rb = x->Get<Rigidbody>(); rb && !rb->kinematic) if (float d = Length(x->World().t - at); d < best) { best = d; o = x; }
        own.inReach = o != nullptr;
        if (o && pressed) {
            held = o->id; b = o->Get<Rigidbody>(); c = o->Get<Collider>(); wasTrigger = c->isTrigger; wasGravity = b->gravityScale; c->isTrigger = true; b->gravityScale = 0;   // in the hand it does not push the player away
            Mat4 back = Transpose(p.rot); offset = back * (o->World().t - p.pos); turn = back * o->WorldRotation(); for (auto& r : recent) r = b->velocity; VR::Vibrate(hand, 0.4f, 0.05f);
        }
    }
    own.holding = held != 0; if (!held) return;
    Vec4 v = (p.pos + p.rot * offset - o->World().t) / dt; float speed = Length(v); if (speed > 40) v = v * (40 / speed);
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
            if (vr.roomState == VR::RoomEmpty && s.gameInput && Input::Pressed(Key::R)) vr.scanRoom = true;
        }
    }
    if (!player && s.gameInput && moveW > 0) { float w = (Input::Down(Key::E) ? 1.0f : 0.0f) - (Input::Down(Key::Q) ? 1.0f : 0.0f) + Input::GetSticks().ana; if (w) root->SetWorldPosition(root->World().t + rig.basis.Col(3) * (std::clamp(w, -1.0f, 1.0f) * moveW * dt)); }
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
        auto& p = list[i]; Vec4 size = p.size, centre = p.pose.pos; size.w = sizeW; if (size.z < 0.01f) { size.z = 0.2f; centre += p.pose.rot.Col(2) * 0.1f; }     // walls get their thickness on the far side
        o->SetWorldRotation(now2.basis * p.pose.rot); o->SetWorldPosition(now2.pos + now2.basis * centre); o->transform.scale = { size.x / grown.x, size.y / grown.y, size.z / grown.z, size.w / grown.w };
    }
}
void BallLauncher::Update(Scene& s, float) {
    if (!s.gameInput || !Input::Pressed(Key::MouseLeft)) return;
    Affine4 w = owner->World(); Mat4 r = owner->WorldRotation();
    static const Vec4 palette[] = { { 1, 0.45f, 0.2f, 1 }, { 0.2f, 0.75f, 1, 1 }, { 1, 0.85f, 0.25f, 1 }, { 0.55f, 0.95f, 0.45f, 1 } };
    auto* o = s.Create("Hyperball");
    Vec4 dir = r.Col(2), from = w.t; const bool third = owner->parent && owner->parent->Get<ThirdPersonController>();
    if (auto p = third ? VR::HeadInScene(s) : VR::HandInScene(s, 1, true); VR::Active() && p.tracked) { w.t = from = p.pos; dir = p.rot.Col(2); }
    if (GameObject* p = owner->parent; p && p->Get<ThirdPersonController>()) {      // from the character, towards what the crosshair shows
        QueryFilter f; f.ignore = { p }; RayHit h; Vec4 aim = Raycast(s, w.t, dir, 200, h, 0, f) ? h.point : w.t + dir * 60;
        from = p->World().t + p->WorldRotation().Col(1) * 0.4f; if (Dot(aim - from, dir) > 1) dir = Normalize(aim - from);
    }
    o->transform.position = from + dir * (VR::Active() && !third ? radius + 0.12f : 1.0f); if (VR::Active()) VR::Vibrate(1, 0.5f, 0.06f);
    o->transform.scale = Vec4(1, 1, 1, 1) * (radius * 2);
    auto* m = o->Add<MeshRenderer>(); m->mesh = "Hypersphere"; m->color = palette[fired++ % 4]; m->roughness = 0.25f;
    auto* c = o->Add<Collider>(); c->shape = Collider::Hypersphere; c->bounciness = 0.5f;
    auto* rb = o->Add<Rigidbody>(); rb->mass = 0.6f; rb->startVelocity = dir * speed;
    o->Add<Lifetime>()->seconds = lifetime;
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

void ScenePortal::OnCollision(Scene& s, GameObject& other) {
    if (!other.Get<PlayerController>()) return;
    if (target.empty()) LOG_WARN("Portal '%s' has no target scene", owner->name.c_str());
    else s.LoadScene(target);
}
