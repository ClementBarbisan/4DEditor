#include "Components.h"
#include "Convex4D.h"
#include "CustomShader.h"

REGISTER_COMPONENT(FullscreenEffect, "Rendering");
REGISTER_COMPONENT(MeshRenderer, "Rendering");
REGISTER_COMPONENT(Camera, "Rendering");
REGISTER_COMPONENT(Light, "Rendering");
REGISTER_COMPONENT(Collider, "Physics");
REGISTER_COMPONENT(Rigidbody, "Physics");

void MeshRenderer::Reflect(Visitor& v) {
    v.MeshRef("Mesh", mesh);
    v.MaterialRef("Material", material);
    if (!v.Interactive() || material.empty()) Surface::Reflect(v);
    v.Bool("Cast Shadow", castShadow); v.Bool("Outline", outline);
}
const Surface& Drawable::Look() const {
    if (material.empty()) return *this;
    const Surface* s = Materials::Find(material); return s ? *s : Materials::Missing();
}
void Drawable::MakeUnique() { if (!material.empty()) { static_cast<Surface&>(*this) = Surface(Look()); material.clear(); } }
void FullscreenEffect::Reflect(Visitor& v) {
    v.ShaderRef("Shader", shader, true);
    if (v.Interactive()) Shaders::Sync(properties, shader);
    v.Properties(properties);
}
int Collider::For(const std::string& m) { return m == "Terrain" ? Terrain : m == "Tesseract" ? Hyperbox : m != "Hypersphere" && (GetConvexShape(m) || GetConvexSet(m)) ? Convex : Hypersphere; }
void Collider::Reflect(Visitor& v) {
    static const char* shapes[] = { "Hyperbox", "Hypersphere", "Terrain", "Convex (from mesh)" };
    v.Enum("Shape", shape, shapes, 4);
    v.Vector("Size", size);
    v.Float("Radius", radius, 0.01f, 0.001f, 1000);
    v.Float("Friction", friction, 0.01f, 0, 2);
    v.Float("Bounciness", bounciness, 0.01f, 0, 1);
    v.Bool("Is Trigger", isTrigger);
}
void Rigidbody::Reflect(Visitor& v) {
    v.Float("Mass", mass, 0.05f, 0.001f, 100000);
    v.Float("Linear Damping", linearDamping, 0.01f, 0, 50);
    v.Float("Angular Damping", angularDamping, 0.01f, 0, 50);
    v.Float("Gravity Scale", gravityScale, 0.01f, -10, 10);
    v.Bool("Kinematic", kinematic);
    v.Bool("Freeze Rotation", freezeRotation);
    v.Vector("Start Velocity", startVelocity);
    v.Planes("Start Spin", startSpin);
}
void Rigidbody::Start(Scene&) {
    velocity = startVelocity;
    for (int i = 0; i < 6; i++) angular.b[i] = startSpin.a[i] * kDeg;
}
void Camera::Reflect(Visitor& v) {
    v.Float("Field Of View", fov, 0.5f, 10, 150);
    v.Float("Near", nearPlane, 0.01f, 0.01f, 10);
    v.Float("Far", farPlane, 1, 20, 5000);
    v.Float("Ghost Opacity", ghostOpacity, 0.01f, 0, 1);
    v.Float("Ghost Range", ghostRange, 0.05f, 0.1f, 100);
}
Camera* FindGameCamera(const Scene& scene) {
    Camera* cam = nullptr;
    scene.ForEach([&](GameObject& o) { if (!cam && o.ActiveInHierarchy()) if (auto* c = o.Get<Camera>(); c && c->enabled) cam = c; });
    return cam;
}
Camera4 Camera::View() const {
    Camera4 c;
    c.pos = owner->World().t;
    c.basis = owner->WorldRotation();
    c.fovY = fov * kDeg; c.nearZ = nearPlane; c.farZ = farPlane;
    return c;
}
void Light::Reflect(Visitor& v) {
    static const char* types[] = { "Directional", "Point" };
    v.Enum("Type", type, types, 2);
    v.Color("Color", color);
    v.Float("Intensity", intensity, 0.02f, 0, 100);
    v.Float("Range", range, 0.05f, 0.1f, 500);
}
