// Built-in engine components.
#pragma once
#include "Material.h"
#include "Mesh4D.h"
#include "Scene.h"

struct Drawable : Surface {                    // the Surface part is used when no material is set
    std::string material;
    const Surface& Look() const;               // what is drawn: the material, or its own surface
    void MakeUnique();                         // copies the material into this object, so it can change alone
    virtual ~Drawable() = default;
};

struct MeshRenderer : Component, Drawable {
    std::string mesh = "Tesseract";
    bool castShadow = true, outline = true;    // outline: shown faintly while off the slice
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
    std::shared_ptr<Mesh4D> posed; const Mesh4D* posedFrom = nullptr; uint64_t posedKey = 0;    // the shape of this moment while an Animator moves the model, see PoseModels
    const Mesh4D* Shape() const { return posed ? posed.get() : GetMesh(mesh); }
};

struct FullscreenEffect : Component {          // runs a fullscreen shader over the finished image; several run one after another
    std::string shader; std::vector<ScriptProperty> properties;
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
};

struct Collider : Component {
    enum { Hyperbox, Hypersphere, Terrain, Convex };   // Convex: exactly the shape of the object's mesh
    int shape = Hyperbox;
    Vec4 size{ 1, 1, 1, 1 };   // box edge lengths, multiplied by the object's scale
    float radius = 0.5f;       // multiplied by the largest scale axis
    float friction = 0.5f, bounciness = 0.1f;
    bool isTrigger = false;
    static int For(const std::string& mesh);   // the shape that fits a mesh best
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
};

struct Rigidbody : Component {
    float mass = 1, linearDamping = 0.05f, angularDamping = 0.3f, gravityScale = 1;
    bool kinematic = false, freezeRotation = false;
    Vec4 startVelocity;
    Angles6 startSpin;         // degrees per second in each plane
    // runtime
    Vec4 velocity; Bivec angular; bool grounded = false;
    bool keepsW = false;       // a player: what it bumps into moves along W, not the player itself, who would see another slice of the world
    bool remote = false;       // another machine moves it, see Net.h
    bool Held() const { return kinematic || remote; }     // physics does not move it
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
    void Start(Scene&) override;
};

struct Camera : Component {
    float fov = 65, nearPlane = 0.05f, farPlane = 400;
    float ghostOpacity = 0.35f, ghostRange = 4;   // faint outlines of what lies off the slice
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
    Camera4 View() const;
};
Camera* FindGameCamera(const Scene& scene);    // the first active one

struct Light : Component {
    enum { Directional, Point };
    int type = Directional;    // a directional light shines along the object's -Y axis
    Vec4 color{ 1, 0.96f, 0.88f, 1 };
    float intensity = 1.4f, range = 8;
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
};
