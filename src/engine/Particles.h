// Particles: many small moving things, such as sparks, smoke or snow. They move in all four dimensions, and each is a small
// 4D ball drawn as a flat picture facing the camera, or any 4D mesh.
#pragma once
#include "Components.h"

struct Particle { Vec4 pos, velocity; float age = 0, life = 1, size = 1, random = 0; };   // in the scene, or relative to the object

struct ParticleSystem : Component, Drawable {
    // Emission
    bool playOnStart = true, looping = true, prewarm = false, destroyWhenFinished = false;
    float duration = 3, rate = 40; int burst = 0, maxParticles = 1000;
    float lifetime = 1.5f, lifetimeVariation = 0.3f;
    enum { Point, Ball, Surface4, Box }; int shape = Point; Vec4 shapeSize{ 1, 1, 1, 0 };
    // Movement
    Vec4 direction{ 0, 1, 0, 0 }; float spread = 25, spreadW = 0, speed = 3, speedVariation = 0.3f, gravity = 0, drag = 0, turbulence = 0; bool followObject = false;
    // Appearance
    enum { Sprite, Mesh }; int look = Sprite; std::string mesh = "Tesseract";
    float size = 0.3f, sizeVariation = 0.3f, softness = 1, thickness = 2, stretch = 0, spin = 0; bool lit = false;
    std::vector<ParticleKey> sizeOverLife{ { 0, Vec4(1, 0, 0, 0) }, { 1, Vec4(0, 0, 0, 0) } }, colorOverLife{ { 0, Vec4(1, 0.75f, 0.35f, 1) }, { 1, Vec4(1, 0.2f, 0.1f, 0) } };

    ParticleSystem() { blend = Additive; color = { 1, 1, 1, 1 }; }
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
    void Start(Scene& s) override { Restart(s.env, playOnStart); }
    void Update(Scene& s, float dt) override;

    // Running state, not saved
    std::vector<Particle> particles; bool emitting = false; float time = 0;
    void Restart(const Environment& env, bool emit);
    void Simulate(const Environment& env, float dt);
    void Emit(int count, float dt = 0);        // spread over the last dt seconds
    bool IsFinished() const { return !emitting && particles.empty(); } FORMERLY("IsFinished") bool Finished() const { return IsFinished(); }
    Vec4 PositionOf(const Particle& p) const;  // in the scene
    Vec4 VelocityOf(const Particle& p) const;
    Mat4 RotationOf(const Particle& p) const;
    float SizeOf(const Particle& p) const; Vec4 ColorOf(const Particle& p) const;
    float Reach() const;                       // no particle is further from the object than this
private:
    uint32_t seed = 0; float carry = 0; Vec4 lastOrigin; bool hasOrigin = false;
    float Random();                            // 0 to 1
    Vec4 RandomDirection();
};

namespace ParticlePresets { extern const char* const names[]; extern const int count; void Apply(ParticleSystem& p, int preset); }
