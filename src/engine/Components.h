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
    std::shared_ptr<Mesh4D> carved; std::shared_ptr<struct ConvexSet> carvedSet;      // what is left of it, and how it collides, once there are holes in it, see Carving.h
    const Mesh4D* Shape() const { return carved ? carved.get() : posed ? posed.get() : GetMesh(mesh); }
};

struct FullscreenEffect : Component {          // runs a fullscreen shader over the finished image; several run one after another
    std::string shader; std::vector<ScriptProperty> properties;
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
};

struct Collider : Component {
    enum { Hyperbox, Hypersphere, Terrain, Convex, Plane };   // Convex: exactly the shape of the object's mesh. Plane: endless, and solid on the whole side below it
    int shape = Hyperbox;
    Vec4 center;               // where its middle is, in the axes of the object and multiplied by its scale. Not for Terrain
    Vec4 Middle() const;       // the same place in the world
    Vec4 size{ 1, 1, 1, 1 };   // box edge lengths, multiplied by the object's scale
    float radius = 0.5f;       // multiplied by the largest scale axis
    float friction = 0.5f, bounciness = 0.1f;
    bool isTrigger = false;
    std::string layer, passes; // names: the group it belongs to (none: "Default"), and the groups that it does not collide with, with commas between them
    bool Passes(const Collider& o) const;      // one of the two ignores the other
    static bool Listed(const std::string& list, const std::string& layer);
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
    Vec4 velocity; Bivec angular; bool grounded = false;      // angular: in radians per second; Spin and SetSpin are the same in degrees
    Angles6 Spin() const; void SetSpin(const Angles6& degrees); void Push(const Vec4& impulse);       // Push: a kick, heavier bodies react less
    bool keepsW = false;       // a player: what it bumps into moves along W, not the player itself, who would see another slice of the world
    bool remote = false;       // another machine moves it, see Net.h
    // Rubble: once it has lain still for a while it costs nothing, until something moves near it, or a script gives it a speed or another place.
    bool canRest = false; float still = 0; Vec4 restsAt; Mat4 restsTurned; bool IsResting() const { return canRest && still >= 0.5f; }
    uint64_t leaves = 0; float leaving = 0;     // debris passes through the object that it came from for that many seconds
    bool IsHeld() const { return kinematic || remote; }     // physics does not move it
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
    void Start(Scene&) override;
};

// Holds its object to another one, or to a place in the scene. Its object needs a Rigidbody, or the other one does.
// In four dimensions things turn in planes: a hinge leaves one of the six planes free, a ball joint all of them.
struct Joint : Component {
    enum { Hinge, Ball, Slider, Fixed, Rope, Spring };
    int kind = Hinge; std::string to;          // name of the other object, the closest one with it; empty: the scene itself
    Vec4 anchor, anchorThere;                  // where it is held, relative to each object. anchorThere is for ropes and springs; the others start as they are placed
    int plane = XZ, axis = 0;                  // of this object: the one in which a hinge turns, along which a slider moves
    float min = 0, max = 0;                    // degrees or units from where it starts; equal: no limit
    float motorSpeed = 0, motorForce = 0;      // degrees or units per second; a force of 0: no motor
    float length = 0, stiffness = 50, damping = 2;     // ropes and springs; a length of 0: as far as they are apart at the start
    float breakForce = 0;                      // 0: never breaks
    bool collide = false; float thickness = 0; Vec4 color{ 0.55f, 0.42f, 0.28f, 1 };       // collide: the two objects still collide. thickness: draws a rope or spring
    // runtime
    bool ready = false, broken = false; uint64_t other = 0; Vec4 there; Mat4 rest; float span = 0, at = 0, force = 0, warm[10] = {}, warmStep = 0; std::string built;      // at: how far it has turned or moved
    bool Ends(const Scene& s, Vec4& a, Vec4& b) const;     // where it holds the other object and this one; false if there is no such object
    const char* TypeName() const override; void Reflect(Visitor& v) override;
};

struct Camera : Component {
    float fov = 65, nearPlane = 0.05f, farPlane = 400;
    float ghostOpacity = 0.35f, ghostRange = 4;   // faint outlines of what lies off the slice
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
    Camera4 View() const;
};
// A space without an end: what is within Size around its object is seen again beyond every side and corner, and a body that leaves on one side comes back in on the
// opposite one. Nothing jumps in the picture, because what is ahead looks just like what was left.
struct EndlessSpace : Component {
    Vec4 size{ 40, 0, 40, 0 };                 // 0: that direction goes on as usual
    float viewDistance = 100;                  // how far the repetitions are drawn
    bool Repeats(int axis) const { return size[axis] >= 1; } Vec4 Cell(const Vec4& p) const;      // in which repetition a place is, as whole numbers; 0 is the real one
    Vec4 Offset(const Vec4& cell) const;       // how far that repetition is away
    bool Larger(const Vec4& extent) const;     // such a thing, a terrain for example, is not repeated but stays around the viewer
    static EndlessSpace* Of(const Scene& s);   // the first one that is on, or null
    const char* TypeName() const override; void Reflect(Visitor& v) override; void Update(Scene& s, float dt) override;
};
Camera* FindGameCamera(const Scene& scene);    // the active one whose object has the tag MainCamera, or else the first active one

struct Light : Component {
    enum { Directional, Point };
    int type = Directional;    // a directional light shines along the object's -Y axis
    Vec4 color{ 1, 0.96f, 0.88f, 1 };
    float intensity = 1.4f, range = 8;
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
};
