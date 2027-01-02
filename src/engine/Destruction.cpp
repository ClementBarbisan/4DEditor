#include "Destruction.h"
#include "Animation.h"
#include "Assets.h"
#include "Components.h"
#include "Convex4D.h"
#include "Log.h"
#include "Model.h"
#include "Net.h"
#include "Script.h"
#include <functional>
#include <map>

REGISTER_COMPONENT(Destructible, "Physics");
void Destructible::Reflect(Visitor& v) {
    v.PrefabRef("Pieces", pieces); v.Float("Health", health, 1, 0, 1e6f); v.Float("Break Speed", breakSpeed, 0.1f, 0, 1000); v.Float("Force", force, 0.1f, 0, 1000); v.Float("Collider Seconds", colliderSeconds, 0.1f, 0, 3600); v.Float("Piece Seconds", pieceSeconds, 0.1f, 0, 3600);
}
static const char* const kMessage = "4d/break";
void Destructible::Start(Scene& s) {
    broken = false; std::string text, error; if (Json j; !pieces.empty() && Assets::SafeName(pieces) && ReadTextFile(Assets::Root() + "/prefabs/" + pieces + ".prefab4d", text) && Json::Parse(text, j, error)) { std::function<void(const Json&)> prepare = [&](const Json& x) { if (auto* m = x.Find("Mesh"); m && GetMesh(m->str)) { auto* shape = const_cast<Mesh4D*>(GetMesh(m->str)); if (PrepareMesh && !shape->loaded) shape->loaded = PrepareMesh(*shape); GetConvexSet(m->str); GetConvexShape(m->str); } for (auto& v : x.arr) prepare(v); for (auto& v : x.obj) if (v.second.type == Json::Array || v.second.type == Json::Object) prepare(v.second); }; prepare(j); }      // now, not in the moment when it breaks
    Net::On(s, kMessage, this, [this, &s](int, const Json& a) {
        if (!s.net || broken || a.arr.size() < 6 || a.arr[0].StringOr("") != std::to_string(s.net->NetIdOf(*owner))) return;
        Vec4 at; for (int i = 0; i < 4; i++) at[i] = (float)a.arr[i + 1].FloatOr(0); Shatter(s, at, (float)a.arr[5].FloatOr(0)); });
}
Vec4 Destructible::Middle() const { auto* r = owner->Get<MeshRenderer>(); const Mesh4D* m = r ? GetMesh(r->mesh) : nullptr; return m && m->hasMass ? owner->World().Point(m->centroid) : owner->WorldPosition(); }

void Destructible::OnCollision(Scene& s, GameObject& other) {
    if (broken || breakSpeed <= 0 || s.impact.speed < breakSpeed) return; if (auto* c = other.Get<Collider>(); c && c->isTrigger) return; if (auto* c = owner->Get<Collider>(); c && c->isTrigger) return;
    const auto hit = s.impact; Break(s, hit.point);
    if (auto* b = other.Get<Rigidbody>(); b && !b->IsHeld() && broken) b->velocity += hit.direction * (hit.speed * 0.5f);      // it was stopped by something that is gone now
}
bool Destructible::Holds(const GameObject& o) {
    auto* d = o.parent ? o.parent->Get<Destructible>() : nullptr; if (!d || !d->enabled || d->broken || d->pieces.empty()) return false; auto* r = o.Get<MeshRenderer>();
    return r && r->mesh.size() > d->pieces.size() && r->mesh[d->pieces.size()] == '/' && r->mesh.compare(0, d->pieces.size(), d->pieces) == 0;
}
void Destructible::Break(Scene& s) { Break(s, Middle()); }
void Destructible::Break(Scene& s, const Vec4& at, float strength) {
    if (broken) return; const float f = strength < 0 ? force : strength;
    if (s.net && s.net->state == NetSession::Running) if (const uint64_t id = s.net->NetIdOf(*owner)) { Json a = Json::MakeArray(); a.arr.push_back(Json(std::to_string(id))); for (int i = 0; i < 4; i++) a.arr.push_back(Json((double)at[i])); a.arr.push_back(Json((double)f)); Net::Send(s, kMessage, a); if (broken) return; }
    Shatter(s, at, f);
}
void Destructible::Damage(Scene& s, float amount) { Damage(s, amount, Middle()); }
void Destructible::Damage(Scene& s, float amount, const Vec4& at) { if (broken) return; health = std::max(0.0f, health - amount); if (health <= 0) Break(s, at); }

// Turns a piece into scenery: it stays where it is, and everything goes through it. One that still flies or falls gets more time, so that it does not hang in the air.
static void Settle(Scene& s, uint64_t id) {
    auto* o = s.Find(id); auto* b = o ? o->Get<Rigidbody>() : nullptr; if (!b || !b->enabled || b->IsHeld()) return;     // a kinematic piece is meant to stand there, as a wall does
    if (!b->IsResting() && Length(b->velocity) > 0.7f) { s.After(0.25f, nullptr, [&s, id] { Settle(s, id); }); return; }
    b->velocity = {}; b->angular = {}; b->enabled = false; std::function<void(GameObject&)> off = [&](GameObject& x) { for (auto& c : x.components) if (auto* k = dynamic_cast<Collider*>(c.get())) k->enabled = false; for (auto& c : x.children) off(*c); }; off(*o);
}
void Destructible::Shatter(Scene& s, const Vec4& at, float strength) {
    if (broken) return; broken = true; GameObject& o = *owner;
    Scripts::Send(s, o, "on_break", Json::MakeArray()); s.Fire(o, "break");
    GameObject* made = pieces.empty() ? nullptr : s.SpawnPrefab(pieces, o.WorldPosition(), o.WorldRotation());
    if (!made) { if (pieces.empty()) LOG_WARN("'%s' broke, but has no pieces. Select it and press Bake Pieces in the Inspector.", o.name.c_str()); s.Destroy(o); return; }
    made->active = true; made->whole = o.whole; made->wholeFrom = o.wholeFrom; made->wholeTo = o.wholeTo;
    // What the object wears now, by the number of the material.
    std::map<int, MeshRenderer*> looks; std::function<void(GameObject&)> collect = [&](GameObject& g) { if (auto* r = g.Get<MeshRenderer>()) { const size_t h = r->mesh.find('#'); looks.emplace(h == std::string::npos ? 0 : atoi(r->mesh.c_str() + h + 1) - 1, r); } for (auto& c : g.children) collect(*c); }; collect(o);
    const Affine4 world = o.World(); const Mat4 turned = o.WorldRotation(); const Vec4 scale = o.WorldScale(); auto* body = o.Get<Rigidbody>(); auto* shell = o.Get<Collider>(); auto* shown = o.Get<MeshRenderer>(); auto* a = o.Get<Animator>(); const Model* figure = shown ? Models::Find(shown->mesh) : nullptr;
    const float size = std::max({ std::fabs(scale.x), std::fabs(scale.y), std::fabs(scale.z), 1e-3f }); int n = 0;
    for (auto& piece : made->children) {
        GameObject& g = *piece; n++; auto* r = g.Get<MeshRenderer>(); const Model* m = r ? Models::Find(r->mesh) : nullptr; Affine4 bent;
        // A figure breaks in the pose that it has: every piece goes with one bone.
        if (m && m->bone >= 0 && a && figure && figure->Moves() && m->bone < (int)a->bones.size() && m->bone < (int)figure->skeleton.bones.size()) bent = a->bones[m->bone] * Inverse(figure->skeleton.place * figure->skeleton.Places(figure->skeleton.Rest())[m->bone]);
        const Vec4 local = g.transform.position; const Mat4 own = g.transform.rotation; const Vec4 grown = g.transform.scale;
        g.SetWorldScale({ grown.x * scale.x, grown.y * scale.y, grown.z * scale.z, grown.w * scale.w }); g.SetWorldRotation(Orthonormalize(turned * Orthonormalize(bent.m) * own)); g.SetWorldPosition(world.Point(bent.Point(local)));
        std::function<void(GameObject&)> dress = [&](GameObject& x) {
            if (auto* to = x.Get<MeshRenderer>()) if (const Model* own = Models::Find(to->mesh)) {
                const size_t h = to->mesh.find('#'); const int k = h == std::string::npos ? 0 : atoi(to->mesh.c_str() + h + 1) - 1;
                if (auto f = looks.find(k); f != looks.end() && k + 1 < (int)own->materials.size()) {     // the last one is the inside
                    static_cast<Drawable&>(*to) = static_cast<const Drawable&>(*f->second); to->castShadow = f->second->castShadow; to->outline = f->second->outline;
                    if (own->uvs.empty() && (!to->Look().texture.empty() || !to->Look().normalMap.empty())) { to->MakeUnique(); for (int i = 0; i < 4; i++) to->textureOffset[i] -= own->pivot[i] * (to->mapping == Surface::FitObject ? 1 : scale[i]) * to->textureSize; }      // the picture goes on where it was
                }
            }
            for (auto& c : x.children) dress(*c); }; dress(g);
        if (auto* c = g.Get<Collider>(); c && shell) { c->friction = shell->friction; c->bounciness = shell->bounciness; c->layer = shell->layer; c->passes = shell->passes; }
        if (auto* b = g.Get<Rigidbody>(); b && !b->kinematic) {       // a kinematic one stays standing
            const Mesh4D* shape = r ? GetMesh(r->mesh) : nullptr; const Vec4 middle = shape && shape->hasMass ? g.World().Point(shape->centroid) : g.WorldPosition(), away = middle - at; const float far = Length(away);
            Vec4 v = far > 1e-4f ? away * (strength / far / (1 + 2 * far / size)) : Vec4(); if (body) v += body->velocity; b->startVelocity = b->velocity = v; b->startSpin = {}; b->canRest = true;
            for (int i = 0; i < 3; i++) b->startSpin.a[i == 0 ? XY : i == 1 ? XZ : YZ] = strength * 25 / (1 + 2 * far / size) * std::sin(n * 12.9898f + i * 78.233f);      // the same on every machine
        }
        if (colliderSeconds > 0) s.After(colliderSeconds, nullptr, [&s, id = g.id] { Settle(s, id); });
        if (pieceSeconds > 0) s.After(pieceSeconds * (0.8f + 0.4f * std::fabs(std::sin(n * 4.1f))), nullptr, [&s, id = g.id] { if (auto* x = s.Find(id)) s.Destroy(*x); });
    }
    s.Destroy(o);
}
