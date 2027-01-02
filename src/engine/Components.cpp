#include "Components.h"
#include "Layers.h"
#include "Convex4D.h"
#include "CustomShader.h"
#include "Terrain.h"
#include <cstring>

REGISTER_COMPONENT(FullscreenEffect, "Rendering");
REGISTER_COMPONENT(MeshRenderer, "Rendering");
REGISTER_COMPONENT(Camera, "Rendering");
REGISTER_COMPONENT(Light, "Rendering");
REGISTER_COMPONENT(Collider, "Physics");
REGISTER_COMPONENT(Rigidbody, "Physics");
REGISTER_COMPONENT(Joint, "Physics");
REGISTER_COMPONENT(EndlessSpace, "Physics");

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
int Collider::For(const std::string& m) { return m == "Terrain" || Terrains::Is(m) ? Terrain : m == "Tesseract" ? Hyperbox : m != "Hypersphere" && (GetConvexShape(m) || GetConvexSet(m)) ? Convex : Hypersphere; }
void Collider::Reflect(Visitor& v) {
    static const char* shapes[] = { "Hyperbox", "Hypersphere", "Terrain", "Convex (from mesh)", "Plane (infinite)" };
    v.Enum("Shape", shape, shapes, 5);
    v.Vector("Center", center, 0.01f);
    v.Vector("Size", size);
    v.Float("Radius", radius, 0.01f, 0.001f, 1000);
    v.Float("Friction", friction, 0.01f, 0, 2);
    v.Float("Bounciness", bounciness, 0.01f, 0, 1);
    v.Bool("Is Trigger", isTrigger);
    v.LayerRef("Layer", layer, false); v.LayerRef("Passes Through", passes, true);
}
Vec4 Collider::Middle() const { const Affine4 w = owner->World(); return shape == Terrain ? w.t : w.Point(center); }
bool Collider::Listed(const std::string& list, const std::string& layer) {
    const char* want = layer.empty() ? "Default" : layer.c_str(); const size_t n = strlen(want);
    for (size_t p = 0; p < list.size();) {
        size_t e = std::min(list.find(',', p), list.size()), a = p, b = e; while (a < b && list[a] == ' ') a++; while (b > a && list[b - 1] == ' ') b--;
        if (b - a == n && !_stricmp(list.substr(a, n).c_str(), want)) return true; p = e + 1;
    }
    return false;
}
bool Collider::Passes(const Collider& o) const { return !Layers::Collide(layer, o.layer) || (!passes.empty() && Listed(passes, o.layer)) || (!o.passes.empty() && Listed(o.passes, layer)); }
void Joint::Reflect(Visitor& v) {
    static const char* const kinds[] = { "Hinge", "Ball", "Slider", "Fixed", "Rope", "Spring" }; static const char* const axes[] = { "X", "Y", "Z", "W" }; const bool all = !v.Interactive(), line = kind == Rope || kind == Spring, moves = kind == Hinge || kind == Slider;
    v.Enum("Kind", kind, kinds, 6); v.ObjectRef("Connected To", to); v.Vector("Anchor", anchor, 0.01f); if (all || line) v.Vector("Anchor There", anchorThere, 0.01f);
    if (all || kind == Hinge) v.Enum("Plane", plane, kPlaneNames, 6); if (all || kind == Slider) v.Enum("Axis", axis, axes, 4);
    if (all || moves) { v.Float("Min", min, 0.5f); v.Float("Max", max, 0.5f); v.Float("Motor Speed", motorSpeed, 0.5f); v.Float("Motor Force", motorForce, 0.5f, 0, 1000000); }
    if (all || line) { v.Float("Length", length, 0.02f, 0, 10000); v.Float("Thickness", thickness, 0.005f, 0, 100); v.Color("Color", color); } if (all || kind == Spring) { v.Float("Stiffness", stiffness, 0.5f, 0, 1000000); v.Float("Damping", damping, 0.05f, 0, 100000); }
    v.Float("Break Force", breakForce, 1, 0, 10000000); v.Bool("Collide", collide);
}
bool Joint::Ends(const Scene& s, Vec4& a, Vec4& b) const {
    b = owner->World().Point(anchor); const GameObject* g = ready ? other ? s.Find(other) : nullptr : s.FindNear(*owner, to); if (!g && (ready ? other != 0 : !to.empty())) return false;
    if (kind == Rope || kind == Spring) a = g ? g->World().Point(anchorThere) : anchorThere; else a = !ready ? b : g ? g->WorldPosition() + g->WorldRotation() * there : there; return true;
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
// Until a new body has started, its start values count.
Angles6 Rigidbody::Spin() const { bool turns = started; for (float b : angular.b) turns |= b != 0; if (!turns) return startSpin; Angles6 a; for (int i = 0; i < 6; i++) a.a[i] = angular.b[i] / kDeg; return a; }
void Rigidbody::SetSpin(const Angles6& d) { for (int i = 0; i < 6; i++) angular.b[i] = d.a[i] * kDeg; if (!started) startSpin = d; }
void Rigidbody::Push(const Vec4& impulse) { if (!started && Dot(velocity, velocity) == 0) velocity = startVelocity; velocity += impulse * (1 / mass); }
void Rigidbody::Start(Scene&) {
    // A script that has just made this body may have set it in motion already: that counts.
    if (Dot(velocity, velocity) == 0) velocity = startVelocity;
    bool turns = false; for (float b : angular.b) turns |= b != 0; if (!turns) for (int i = 0; i < 6; i++) angular.b[i] = startSpin.a[i] * kDeg;
}
void Camera::Reflect(Visitor& v) {
    v.Float("Field Of View", fov, 0.5f, 10, 150);
    v.Float("Near", nearPlane, 0.01f, 0.01f, 10);
    v.Float("Far", farPlane, 1, 20, 5000);
    v.Float("Ghost Opacity", ghostOpacity, 0.01f, 0, 1);
    v.Float("Ghost Range", ghostRange, 0.05f, 0.1f, 100);
}
Camera* FindGameCamera(const Scene& scene) {
    Camera *first = nullptr, *main = nullptr;
    scene.ForEach([&](GameObject& o) { if (main || (first && o.tag.empty()) || !o.IsActiveInHierarchy()) return; if (auto* c = o.Get<Camera>(); c && c->enabled) { if (!first) first = c; if (o.HasTag(kMainCamera)) main = c; } });
    return main ? main : first;
}
void EndlessSpace::Reflect(Visitor& v) { v.Vector("Size", size, 0.5f); v.Float("View Distance", viewDistance, 1, 10, 1000); }
Vec4 EndlessSpace::Cell(const Vec4& p) const { const Vec4 d = p - owner->WorldPosition(); Vec4 c; for (int i = 0; i < 4; i++) if (Repeats(i)) c[i] = std::round(d[i] / size[i]); return c; }
Vec4 EndlessSpace::Offset(const Vec4& cell) const { Vec4 o; for (int i = 0; i < 4; i++) if (Repeats(i)) o[i] = cell[i] * size[i]; return o; }
bool EndlessSpace::Larger(const Vec4& e) const { for (int i = 0; i < 4; i++) if (Repeats(i) && e[i] > size[i] * 1.01f) return true; return false; }
EndlessSpace* EndlessSpace::Of(const Scene& s) { EndlessSpace* r = nullptr; s.ForEach([&](GameObject& o) { if (!r && !o.destroyed) if (auto* e = o.Get<EndlessSpace>(); e && e->enabled && o.IsActiveInHierarchy()) r = e; }); return r; }
void EndlessSpace::Update(Scene& s, float) {
    if (Of(s) != this) return;
    std::vector<GameObject*> bodies; std::vector<Joint*> joints; 
    s.ForEach([&](GameObject& o) {
        if (o.destroyed || !o.IsActiveInHierarchy()) return; if (auto* j = o.Get<Joint>(); j && j->enabled && !j->broken) joints.push_back(j);
        auto* b = o.Get<Rigidbody>(); if (!b || !b->enabled || b->IsHeld()) return; for (auto* p = o.parent; p; p = p->parent) if (p->Get<Rigidbody>()) return; bodies.push_back(&o);
    });
    // What hangs together goes together, and what hangs on the scene itself stays.
    std::map<uint64_t, uint64_t> leads; std::set<uint64_t> fixed; auto lead = [&](uint64_t id) { for (auto f = leads.find(id); f != leads.end() && f->second != id; f = leads.find(id)) id = f->second; return id; };
    for (auto* j : joints) { const uint64_t a = lead(j->owner->id); auto* o = j->other ? s.Find(j->other) : nullptr; auto* b = o ? o->Get<Rigidbody>() : nullptr; if (!b || b->kinematic) fixed.insert(a); else if (const uint64_t c = lead(o->id); c != a) { leads[c] = a; if (fixed.count(c)) fixed.insert(a); } }
    std::map<uint64_t, Vec4> moves;
    auto back = [&](const Vec4& p) {            // a little beyond the edge, so that nothing goes to and fro there
        const Vec4 d = p - owner->WorldPosition(); Vec4 by; for (int i = 0; i < 4; i++) if (Repeats(i) && std::fabs(d[i]) > size[i] / 2 + 0.25f) by[i] = -std::round(d[i] / size[i]) * size[i]; return by; };
    for (auto* o : bodies) {
        const uint64_t id = lead(o->id); if (fixed.count(id)) continue; auto f = moves.find(id); if (f == moves.end()) { auto* first = s.Find(id); f = moves.emplace(id, back((first ? first : o)->WorldPosition())).first; }
        if (Dot(f->second, f->second) > 0) o->Move(f->second);
    }
}
Camera4 Camera::View() const {
    Camera4 c;
    c.pos = owner->WorldPosition();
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
