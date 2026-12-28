// The "Mixed Reality" scene: 4D shapes in the player's own living room, for bare hands, passthrough and the scan of the room.
#include "Behaviours.h"
#include "../engine/Particles.h"

void BuildMixedRealityScene(Scene& s) {
    s.Clear(); s.name = "Mixed Reality"; s.env.passthrough = true; s.env.skyTop = { 0.30f, 0.33f, 0.40f, 1 }; s.env.skyHorizon = { 0.62f, 0.64f, 0.68f, 1 }; s.env.ground = { 0.35f, 0.32f, 0.30f, 1 }; s.env.ambient = 0.9f;
    auto* sun = s.Create("Lamp"); sun->transform.position = { 0, 5, 0, 0 }; sun->transform.rotation = RotatePlane(XY, -30 * kDeg) * RotatePlane(YZ, -60 * kDeg); sun->Add<Light>()->intensity = 1.6f;
    // The headset starts at the camera. Nothing moves it, so the scene stays where the room is.
    auto* camera = s.Create("Headset"); camera->transform.position = { 0, 1.6f, 0, 0 }; { auto* c = camera->Add<Camera>(); c->ghostOpacity = 0.25f; c->ghostRange = 0.6f; } { auto* b = camera->Add<BallLauncher>(); b->speed = 4; b->radius = 0.05f; b->lifetime = 20; }
    s.Create("Real Room")->Add<VRRoom>();
    auto shape = [&](const char* mesh, Vec4 at, float size, Vec4 color, bool body) {
        auto* o = s.Create(mesh); o->transform.position = at; o->transform.scale = Vec4(1, 1, 1, 1) * size; auto* m = o->Add<MeshRenderer>(); m->mesh = mesh; m->color = color; m->roughness = 0.35f; auto* c = o->Add<Collider>(); c->shape = Collider::For(mesh); c->bounciness = 0.3f;
        if (body) { auto* r = o->Add<Rigidbody>(); r->mass = 0.4f; } return o;
    };
    // On the table, or on the floor when there is none. The last three wait further along W.
    const struct { const char* mesh; float x, z, w; Vec4 color; } list[] = {
        { "Tesseract", -0.35f, 1.6f, 0, { 0.2f, 0.55f, 0.95f, 1 } }, { "24-Cell", -0.1f, 1.8f, 0, { 0.95f, 0.8f, 0.3f, 1 } }, { "Duocylinder", 0.15f, 1.6f, 0, { 0.9f, 0.4f, 0.35f, 1 } }, { "Spheritorus", 0.45f, 1.75f, 0, { 0.6f, 0.45f, 0.95f, 1 } },
        { "5-Cell", -0.25f, 1.65f, 0.5f, { 0.95f, 0.5f, 0.2f, 1 } }, { "16-Cell", 0.1f, 1.7f, 0.5f, { 0.3f, 0.85f, 0.6f, 1 } }, { "Hypercone", 0.4f, 1.65f, -0.5f, { 0.95f, 0.45f, 0.75f, 1 } } };
    for (auto& i : list) shape(i.mesh, { i.x, 1.0f, i.z, i.w }, 0.18f, i.color, true);
    auto* star = shape("120-Cell", { 0.9f, 1.5f, 1.5f, 0 }, 0.35f, { 0.55f, 0.85f, 1, 1 }, false); star->Add<Rotator4D>()->speed = { { 0, 20, 0, 25, 12, 0 } };
}
