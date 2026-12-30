#include "Particles.h"
#include "CustomShader.h"
#include <algorithm>
#include <cmath>

REGISTER_COMPONENT(ParticleSystem, "Rendering");

void ParticleSystem::Reflect(Visitor& v) {
    static const char* shapes[] = { "Point", "Ball", "Ball Surface", "Box" }; static const char* looks[] = { "Sprite", "4D Mesh" };
    bool all = !v.Interactive();
    v.Bool("Play On Start", playOnStart); v.Bool("Looping", looping);
    if (all || looping) v.Bool("Prewarm", prewarm);
    if (all || !looping) { v.Float("Duration", duration, 0.05f, 0, 1000); v.Bool("Destroy When Finished", destroyWhenFinished); }
    v.Float("Rate", rate, 0.5f, 0, 100000); v.Int("Burst", burst, 0, 100000); v.Int("Max Particles", maxParticles, 1, 100000);
    v.Float("Lifetime", lifetime, 0.02f, 0.01f, 1000); v.Float("Lifetime Variation", lifetimeVariation, 0.005f, 0, 1);
    v.Enum("Emit From", shape, shapes, 4); if (all || shape != Point) v.Vector("Area Size", shapeSize);
    v.Vector("Direction", direction); v.Float("Spread", spread, 0.5f, 0, 180); v.Float("Spread In W", spreadW, 0.005f, 0, 1);
    v.Float("Speed", speed, 0.02f); v.Float("Speed Variation", speedVariation, 0.005f, 0, 1);
    v.Float("Gravity Scale", gravity, 0.01f); v.Float("Drag", drag, 0.01f, 0, 100); v.Float("Turbulence", turbulence, 0.02f, 0, 1000); v.Bool("Follow Object", followObject);
    v.Enum("Look", look, looks, 2); if (all || look == Mesh) v.MeshRef("Mesh", mesh);
    v.Float("Particle Size", size, 0.005f, 0, 1000); v.Float("Size Variation", sizeVariation, 0.005f, 0, 1);
    v.Keys("Size Over Life", sizeOverLife, false); v.Keys("Color Over Life", colorOverLife, true);
    if (all || look == Sprite) { v.Float("Softness", softness, 0.005f, 0, 1); v.Float("Visible Along W", thickness, 0.01f, 0.001f, 1000); v.Float("Stretch", stretch, 0.002f, 0, 10); v.Bool("Lit", lit); }
    v.Float("Spin", spin, 1);
    v.MaterialRef("Material", material); if (all || material.empty()) Surface::Reflect(v);
}

float ParticleSystem::Random() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return (seed >> 8) / 16777216.0f; }
Vec4 ParticleSystem::RandomDirection() {         // even over the 4D sphere: normally distributed coordinates
    for (;;) {
        auto pair = [&](float& a, float& b) { float r = std::sqrt(-2 * std::log(1 - Random())), t = 2 * 3.14159265f * Random(); a = r * std::cos(t); b = r * std::sin(t); };
        Vec4 v; pair(v.x, v.y); pair(v.z, v.w); if (Dot(v, v) > 1e-6f) return Normalize(v);
    }
}
void ParticleSystem::Restart(const Environment& env, bool emit) {
    particles.clear(); time = carry = 0; emitting = emit; hasOrigin = false; seed = 0x9E3779B9u ^ (uint32_t)((owner ? owner->id : 1) * 2654435761u); if (!seed) seed = 1;
    if (!emit) return;
    if (burst > 0) Emit(burst);
    if (looping && prewarm) { float total = std::min(lifetime * (1 + lifetimeVariation), 60.0f), step = std::max(total / 200, 1 / 60.0f); for (float t = 0; t < total; t += step) Simulate(env, step); }
}
void ParticleSystem::Emit(int count, float dt) {
    if (!seed) seed = 1;
    Affine4 world = owner ? owner->World() : Affine4(); Vec4 origin = world.t, before = hasOrigin ? lastOrigin : origin;
    Mat4 turn = owner && !followObject ? owner->WorldRotation() : Mat4();
    Vec4 dir = Dot(direction, direction) > 1e-8f ? Normalize(direction) : Vec4(0, 1, 0, 0);
    count = std::min(count, std::max(0, maxParticles - (int)particles.size()));
    for (int i = 0; i < count; i++) {
        Particle p; p.random = Random(); p.life = std::max(lifetime * (1 + (Random() * 2 - 1) * lifetimeVariation), 0.01f); p.size = size * std::max(1 + (Random() * 2 - 1) * sizeVariation, 0.0f);
        Vec4 at, half = shapeSize * 0.5f;
        if (shape == Box) at = { (Random() * 2 - 1) * half.x, (Random() * 2 - 1) * half.y, (Random() * 2 - 1) * half.z, (Random() * 2 - 1) * half.w };
        else if (shape != Point) {
            // Only the directions in which the area has a size count, so that a flat ball is filled evenly as well.
            Vec4 r = RandomDirection(); int n = 0; for (int k = 0; k < 4; k++) { if (std::fabs(half[k]) < 1e-6f) r[k] = 0; else n++; }
            if (n) { r = Normalize(r); if (shape == Ball) r = r * std::pow(Random(), 1.0f / n); for (int k = 0; k < 4; k++) at[k] = r[k] * half[k]; }
        }
        // A cone around the direction: the angle is even over its cap, close enough for all angles.
        Vec4 side = RandomDirection(); side = side - dir * Dot(side, dir); side = Dot(side, side) > 1e-8f ? Normalize(side) : Vec4(); float angle = spread * kDeg * std::cbrt(Random());
        Vec4 v = dir * std::cos(angle) + side * std::sin(angle); v.w = dir.w + (v.w - dir.w) * spreadW; if (Dot(v, v) > 1e-8f) v = Normalize(v);
        p.velocity = v * (speed * (1 + (Random() * 2 - 1) * speedVariation));
        float ago = dt * Random();
        if (followObject) p.pos = at; else { p.velocity = turn * p.velocity; p.pos = (before + (origin - before) * (1 - (dt > 0 ? ago / dt : 0))) + turn * at; }
        p.pos += p.velocity * ago; p.age = ago; if (p.age < p.life) particles.push_back(p);
    }
}
void ParticleSystem::Simulate(const Environment& env, float dt) {
    dt = std::clamp(dt, 0.0f, 0.1f); time += dt;
    Vec4 pull = env.gravity * (gravity * dt); if (followObject && owner) pull = Transpose(owner->WorldRotation()) * pull; float keep = std::exp(-drag * dt);
    for (auto& p : particles) {
        p.age += dt; p.velocity = p.velocity * keep + pull;
        if (turbulence > 0) {                     // a smoothly changing flow
            Vec4 q = p.pos * 1.7f; float t = time * 0.8f; float f = turbulence * dt;
            p.velocity += Vec4(std::sin(q.y + t) + std::cos(q.z * 1.3f - t), std::sin(q.z + t * 1.1f) + std::cos(q.x * 1.2f + t), std::sin(q.x - t) + std::cos(q.y * 1.4f + t), (std::sin(q.x * 0.9f + t) + std::cos(q.y - t * 1.2f)) * spreadW) * f;
        }
        p.pos += p.velocity * dt;
    }
    particles.erase(std::remove_if(particles.begin(), particles.end(), [](auto& p) { return p.age >= p.life; }), particles.end());
    if (!looping && time >= duration) emitting = false;
    if (emitting) { carry += rate * dt; int n = (int)std::min(carry, 1e6f); carry -= n; Emit(n, dt); }
    if (owner) { lastOrigin = owner->WorldPosition(); hasOrigin = true; }
}
void ParticleSystem::Update(Scene& s, float dt) { Simulate(s.env, dt); if (destroyWhenFinished && !looping && IsFinished() && time >= duration) s.Destroy(*owner); }

Vec4 ParticleSystem::PositionOf(const Particle& p) const { if (!followObject || !owner) return p.pos; Affine4 w = owner->World(); return owner->WorldRotation() * p.pos + w.t; }
Vec4 ParticleSystem::VelocityOf(const Particle& p) const { return followObject && owner ? owner->WorldRotation() * p.velocity : p.velocity; }
Mat4 ParticleSystem::RotationOf(const Particle& p) const {
    float a = p.random * 6.2831853f, t = p.age * spin * kDeg * (p.random > 0.5f ? 1 : -1);
    Mat4 r = RotatePlane(XY, a + t) * RotatePlane(ZW, a * 3 + t * 0.7f) * RotatePlane(XZ, a * 5); return followObject && owner ? owner->WorldRotation() * r : r;
}
float ParticleSystem::SizeOf(const Particle& p) const { return p.size * std::max(ParticleKeys::At(sizeOverLife, p.age / p.life).x, 0.0f); }
Vec4 ParticleSystem::ColorOf(const Particle& p) const { return ParticleKeys::At(colorOverLife, p.age / p.life); }
float ParticleSystem::Reach() const {
    Vec4 o = owner ? owner->WorldPosition() : Vec4(); float r = 0; for (auto& p : particles) r = std::max(r, Length(PositionOf(p) - o) + p.size); return r;
}

const char* const ParticlePresets::names[] = { "Fire", "Smoke", "Sparks", "Fountain", "Snow", "4D Burst", "Magic", "Tumbling Tesseracts" };
const int ParticlePresets::count = 8;
void ParticlePresets::Apply(ParticleSystem& p, int preset) {
    ParticleSystem d; auto keys = [](std::initializer_list<ParticleKey> k) { return std::vector<ParticleKey>(k); }; auto num = [](float t, float v) { return ParticleKey{ t, Vec4(v, 0, 0, 0) }; };
    auto col = [](float t, float r, float g, float b, float a) { return ParticleKey{ t, Vec4(r, g, b, a) }; };
    switch (preset) {
    case 0: d.blend = Surface::Transparent; d.rate = 70; d.lifetime = 0.9f; d.shape = d.Ball; d.shapeSize = { .5f, .1f, .5f, .3f }; d.speed = 1.8f; d.spread = 12; d.size = 0.75f; d.turbulence = 2; d.sizeOverLife = keys({ num(0, .5f), num(.25f, 1), num(1, .1f) }); d.colorOverLife = keys({ col(0, .3f, .45f, 1, 0), col(.12f, 1, .7f, .25f, .8f), col(.5f, 1, .3f, .05f, .5f), col(1, .4f, .05f, .02f, 0) }); break;
    case 1: d.blend = Surface::Transparent; d.lit = true; d.rate = 14; d.lifetime = 4; d.speed = 0.9f; d.spread = 14; d.size = 1.3f; d.turbulence = 0.4f; d.sizeOverLife = keys({ num(0, .3f), num(1, 1) }); d.colorOverLife = keys({ col(0, .5f, .5f, .52f, 0), col(.15f, .5f, .5f, .52f, .55f), col(1, .75f, .75f, .78f, 0) }); break;
    case 2: d.rate = 60; d.lifetime = 0.9f; d.speed = 5; d.speedVariation = .5f; d.spread = 60; d.gravity = 1; d.size = 0.07f; d.stretch = 0.12f; d.softness = .5f; d.sizeOverLife = keys({ num(0, 1), num(1, .3f) }); d.colorOverLife = keys({ col(0, 1, .95f, .7f, 1), col(.6f, 1, .5f, .1f, 1), col(1, 1, .15f, 0, 0) }); break;
    case 3: d.blend = Surface::Transparent; d.lit = true; d.rate = 160; d.lifetime = 1.7f; d.speed = 7.5f; d.speedVariation = .1f; d.spread = 9; d.gravity = 1; d.size = 0.14f; d.softness = .3f; d.sizeOverLife = keys({ num(0, .6f), num(1, 1) }); d.colorOverLife = keys({ col(0, .55f, .8f, 1, .9f), col(1, .8f, .95f, 1, .2f) }); break;
    case 4: d.blend = Surface::Transparent; d.shape = d.Box; d.shapeSize = { 14, .5f, 14, 4 }; d.prewarm = true; d.rate = 160; d.maxParticles = 2000; d.lifetime = 6; d.direction = { 0, -1, 0, 0 }; d.speed = 1.2f; d.spread = 15; d.spreadW = .3f; d.turbulence = .6f; d.drag = .3f; d.size = .09f; d.sizeOverLife = keys({ num(0, 1), num(1, 1) }); d.colorOverLife = keys({ col(0, 1, 1, 1, 0), col(.08f, 1, 1, 1, .95f), col(.85f, 1, 1, 1, .95f), col(1, 1, 1, 1, 0) }); break;
    case 5: d.blend = Surface::Transparent; d.looping = false; d.duration = 0.05f; d.rate = 0; d.burst = 500; d.lifetime = 1.6f; d.speed = 4; d.speedVariation = .15f; d.spread = 180; d.spreadW = 1; d.drag = 1; d.size = .16f; d.thickness = 1.2f; d.colorOverLife = keys({ col(0, 1, 1, 1, 1), col(.3f, .5f, .7f, 1, 1), col(1, .5f, .1f, 1, 0) }); break;
    case 6: d.blend = Surface::Transparent; d.shape = d.Surface4; d.shapeSize = { 2, 2, 2, 1 }; d.rate = 50; d.lifetime = 2; d.speed = .3f; d.spread = 180; d.spreadW = .5f; d.turbulence = 1.2f; d.size = .18f; d.sizeOverLife = keys({ num(0, 0), num(.3f, 1), num(1, 0) }); d.colorOverLife = keys({ col(0, .4f, .9f, 1, 1), col(.5f, .7f, .4f, 1, 1), col(1, 1, .3f, .8f, 0) }); break;
    case 7: d.look = d.Mesh; d.blend = Surface::Opaque; d.rate = 12; d.maxParticles = 200; d.lifetime = 2.5f; d.speed = 6; d.spread = 18; d.spreadW = .15f; d.gravity = 1; d.size = .45f; d.spin = 160; d.sizeOverLife = keys({ num(0, 0), num(.1f, 1), num(.85f, 1), num(1, 0) }); d.colorOverLife = keys({ col(0, 1, .55f, .3f, 1), col(1, .5f, .4f, 1, 1) }); break;
    }
    // The preset sets everything except which object this is and whether it plays by itself.
    auto* owner = p.owner; bool on = p.enabled, started = p.started, play = p.playOnStart; std::string shader = p.shader; auto values = p.shaderProperties; auto texture = p.texture;
    p = d; p.owner = owner; p.enabled = on; p.started = started; p.playOnStart = play; p.shader = shader; p.shaderProperties = values; p.texture = texture;
}
