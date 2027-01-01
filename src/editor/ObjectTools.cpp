#include "ObjectTools.h"
#include "../game/Behaviours.h"
#include "../engine/Components.h"
#include "../engine/Mesh4D.h"
#include "../engine/Physics4D.h"
#include "../engine/Script.h"
#include <algorithm>
#include <cmath>
#include <cstring>

static const char* const kFormat = "4DSpace objects";
static Vec4 Stretch(const Mat4& m) { Vec4 r; for (int i = 0; i < 4; i++) r[i] = std::max(Length(m.Col(i)), 1e-6f); return r; }
static Json List(const Vec4& v) { Json j = Json::MakeArray(); for (int i = 0; i < 4; i++) j.arr.push_back((double)v[i]); return j; }
static Vec4 Vector(const Json* j, Vec4 r) { if (j && j->arr.size() == 4) for (int i = 0; i < 4; i++) r[i] = (float)j->arr[i].num; return r; }
static bool Read(const std::string& text, Json& j) { std::string e; if (text.compare(0, 1, "{") || !Json::Parse(text, j, e)) return false; auto* f = j.Find("format"); auto* o = j.Find("objects"); return f && f->str == kFormat && o && o->type == Json::Array; }

std::string ObjectTools::Copy(const std::vector<GameObject*>& objects, const std::string& file) {
    Json j = Json::MakeObject(), list = Json::MakeArray(); j.Set("format", std::string(kFormat)); j.Set("scene", file);
    for (auto* o : objects) {
        Json one = Json::MakeObject(), turn = Json::MakeArray(); const Affine4 w = o->World(); const Mat4 r = o->WorldRotation(); for (int c = 0; c < 4; c++) for (int i = 0; i < 4; i++) turn.arr.push_back((double)r[i][c]);
        one.Set("parent", (double)(o->parent ? o->parent->id : 0)); one.Set("at", List(w.t)); one.Set("turn", std::move(turn)); one.Set("size", List(Stretch(w.m))); one.Set("object", Scene::SaveObject(*o)); list.arr.push_back(std::move(one));
    }
    j.Set("objects", std::move(list)); return j.Dump();
}
bool ObjectTools::IsCopy(const std::string& text) { return text.compare(0, 1, "{") == 0 && text.find(kFormat) != std::string::npos; }
uint64_t ObjectTools::ParentOf(const std::string& text, const std::string& file) { Json j; if (!Read(text, j) || j.Find("objects")->arr.empty()) return 0; auto *s = j.Find("scene"), *p = j.Find("objects")->arr[0].Find("parent"); return s && s->str == file && p ? (uint64_t)p->num : 0; }
std::vector<GameObject*> ObjectTools::Paste(Scene& scene, const std::string& text, const std::string& file, GameObject* parent) {
    std::vector<GameObject*> r; Json j; if (!Read(text, j)) return r; auto* s = j.Find("scene"); const bool here = s && s->str == file; std::vector<std::pair<const Json*, GameObject*>> all; for (auto& one : j.Find("objects")->arr) if (auto* data = one.Find("object"); data && data->type == Json::Object) all.push_back({ data, parent });
    const auto made = scene.Instantiate(all, [&](uint64_t id) { return here && scene.Find(id); }); size_t n = 0;
    for (auto& one : j.Find("objects")->arr) {
        auto *data = one.Find("object"), *from = one.Find("parent"), *turn = one.Find("turn"); if (!data || data->type != Json::Object) continue; auto* o = made[n++]; r.push_back(o); if (o->prefab.empty()) o->part = 0;
        if (here && from && (uint64_t)from->num == (parent ? parent->id : 0)) continue;        // the same place as before: nothing to work out
        const Vec4 size = Vector(one.Find("size"), o->transform.scale), above = parent ? Stretch(parent->World().m) : Vec4(1, 1, 1, 1); for (int i = 0; i < 4; i++) o->transform.scale[i] = size[i] / above[i];
        for (int i = 0; i < 4; i++) if (data->Find("scale") && Vector(data->Find("scale"), size)[i] < 0) o->transform.scale[i] *= -1;       // mirrored
        if (turn && turn->arr.size() == 16) { Mat4 m; for (int c = 0; c < 4; c++) for (int i = 0; i < 4; i++) m[i][c] = (float)turn->arr[c * 4 + i].num; o->SetWorldRotation(Orthonormalize(m)); } o->SetWorldPosition(Vector(one.Find("at"), o->transform.position));
    }
    return r;
}

static std::vector<Vec4> PointsOf(const GameObject& o) {
    std::vector<Vec4> points; const std::function<void(const GameObject&)> add = [&](const GameObject& g) {
        if (!g.active || g.destroyed) return; const Affine4 w = g.World(); if (auto* r = g.Get<MeshRenderer>(); r && r->enabled) if (auto* m = GetMesh(r->mesh)) for (auto& v : m->verts) points.push_back(w.Point(v.p));
        if (auto* c = g.Get<Collider>(); c && c->enabled && !c->isTrigger) {
            if (c->shape == Collider::Hyperbox) for (int k = 0; k < 16; k++) { Vec4 p; for (int i = 0; i < 4; i++) p[i] = c->size[i] * (k >> i & 1 ? 0.5f : -0.5f); points.push_back(w.Point(p + c->center)); }
            if (c->shape == Collider::Hypersphere) { const Vec4 s = Stretch(w.m); points.push_back(c->Middle() - Axis(1) * (c->radius * std::max({ s.x, s.y, s.z, s.w }))); }
        }
        for (auto& c : g.children) add(*c); };
    add(o); if (auto* spot = o.Get<StartSpot>(); spot && !spot->player.empty()) {       // the player will stand there
        Scene test; if (auto* p = test.SpawnPrefab(spot->player, o.WorldPosition(), o.WorldRotation())) { p->active = true; if (p->Get<PlayerController>()) CompletePlayer(test, *p); add(*p); }
    }
    if (points.empty()) points.push_back(o.WorldPosition());
    return points;
}
std::vector<Vec4> ObjectTools::Outline(const GameObject& o) { auto r = PointsOf(o); const Vec4 at = o.WorldPosition(); for (auto& p : r) p = p - at; return r; }
Vec4 ObjectTools::PlaceOn(const std::vector<Vec4>& outline, const Vec4& point, const Vec4& normal) { float low = outline.empty() ? 0 : 1e30f; for (auto& p : outline) low = std::min(low, Dot(p, normal)); return point - normal * low; }

bool ObjectTools::FloorBelow(const Scene& scene, const GameObject& o, float& gap) {
    std::vector<Vec4> points = PointsOf(o);
    Vec4 low = points[0], high = low; for (auto& p : points) for (int i = 0; i < 4; i++) { low[i] = std::min(low[i], p[i]); high[i] = std::max(high[i], p[i]); }
    // The lowest points count most; some of the others are for uneven ground. The middle is for things that are narrower than this object.
    std::sort(points.begin(), points.end(), [](const Vec4& a, const Vec4& b) { return a.y < b.y; }); std::vector<Vec4> ask; const size_t n = points.size(), first = std::min<size_t>(n, 160), step = std::max<size_t>(1, (n - first) / 80); for (size_t i = 0; i < n; i += i < first ? 1 : step) ask.push_back(points[i]);
    { Vec4 c = (low + high) * 0.5f; c.y = low.y; ask.push_back(c); } bool found = false; QueryFilter f; f.ignore = { &o }; f.as = o.Get<Collider>();
    for (auto& p : ask) { Vec4 from = p; from.y = high.y + 1e-3f; RayHit h; if (!Raycast(scene, from, -Axis(1), 10000, h, 0, f)) continue; const float g = p.y - (from.y - h.distance); if (!found || g < gap) gap = g; found = true; } return found;
}

// ---------------------------------------------------------------- several objects

static bool Equal(const Json& a, const Json& b) { return a.type == b.type && a.Dump() == b.Dump(); }
static Json* Get(Json& o, const std::string& key) { for (auto& [k, v] : o.obj) if (k == key) return &v; return nullptr; }
bool ObjectTools::FitCollider(const GameObject& o, Collider& c, float margin) {
    if (c.shape != Collider::Hyperbox && c.shape != Collider::Hypersphere) return false; const Affine4 w = o.World(), in = Inverse(w); const Vec4 size = Stretch(w.m); for (int i = 0; i < 4; i++) if (size[i] < 1e-5f) return false;
    std::vector<Vec4> points; const std::function<void(const GameObject&)> add = [&](const GameObject& g) {
        if (!g.active || g.destroyed) return; if (auto* r = g.Get<MeshRenderer>(); r && r->enabled) if (auto* m = GetMesh(r->mesh)) { const Affine4 to = in * g.World(); for (auto& v : m->verts) points.push_back(to.Point(v.p)); } for (auto& k : g.children) add(*k); };
    for (auto& k : o.children) add(*k); if (auto* r = o.Get<MeshRenderer>(); r && r->enabled) if (auto* m = GetMesh(r->mesh)) for (auto& v : m->verts) points.push_back(v.p); if (points.empty()) return false;
    Vec4 low = points[0], high = low; for (auto& p : points) for (int i = 0; i < 4; i++) { low[i] = std::min(low[i], p[i]); high[i] = std::max(high[i], p[i]); } const Vec4 middle = (low + high) / 2;
    if (c.shape == Collider::Hyperbox) { for (int i = 0; i < 4; i++) c.size[i] = std::max(high[i] - low[i] + 2 * margin / size[i], 0.001f); }
    else { float far2 = 0; for (auto& p : points) { Vec4 d = p - middle; for (int i = 0; i < 4; i++) d[i] *= size[i]; far2 = std::max(far2, Dot(d, d)); } c.radius = std::max((std::sqrt(far2) + margin) / std::max({ size.x, size.y, size.z, size.w }), 0.001f); }
    c.center = middle; return true;
}
const GameObject* ObjectTools::SolidBelow(const GameObject& o) {
    for (auto& k : o.children) { if (!k->active || k->destroyed) continue; if (auto* c = k->Get<Collider>(); c && c->enabled && !c->isTrigger) return k.get(); if (auto* r = SolidBelow(*k)) return r; } return nullptr;
}

static const char* const kComponent = "4DSpace component";
static bool ReadComponent(const std::string& text, const std::string& file, Json& j) {
    std::string e; if (text.compare(0, 1, "{") || text.find(kComponent) == std::string::npos || !Json::Parse(text, j, e)) return false; auto *f = j.Find("format"), *t = j.Find("type"), *c = j.Find("fields"), *s = j.Find("scene"); if (!f || f->StringOr("") != kComponent || !t || t->type != Json::String || !c || c->type != Json::Object) return false;
    if (!s || s->StringOr("") != file) for (auto& [key, v] : Get(j, "fields")->obj) if (v.type == Json::Object) if (Json* ref = Get(v, "ref"); ref && ref->type == Json::String) ref->str.clear(); return true;       // other objects have those numbers there
}
std::string ObjectTools::CopyComponent(Component& c, const std::string& file) { if (auto* lua = dynamic_cast<LuaScript*>(&c)) lua->SyncProperties(); Json j = Json::MakeObject(); j.Set("format", kComponent); j.Set("scene", file); j.Set("type", c.TypeName()); j.Set("fields", FieldsOf(c)); return j.Dump(); }
std::string ObjectTools::CopiedType(const std::string& text) { Json j; return ReadComponent(text, "", j) ? j.Find("type")->str : ""; }
bool ObjectTools::PasteValues(Component& c, const std::string& text, const std::string& file) { Json j; if (!ReadComponent(text, file, j) || j.Find("type")->str != c.TypeName()) return false; Change(c, Json::MakeObject(), *j.Find("fields")); return true; }
Component* ObjectTools::PasteComponent(GameObject& o, const std::string& text, const std::string& file) { Json j; if (!ReadComponent(text, file, j)) return nullptr; auto* c = o.Add(j.Find("type")->str); if (c) PasteValues(*c, text, file); return c; }

Json ObjectTools::FieldsOf(Component& c) { Json j = WriteFields([&](Visitor& v) { c.Reflect(v); }); j.Set("enabled", c.enabled); return j; }
bool ObjectTools::Patch(const Json& before, const Json& after, Json& other) {
    bool any = false;
    for (auto& [key, now] : after.obj) {
        const Json* was = before.Find(key.c_str()); if (was && Equal(*was, now)) continue; Json* to = Get(other, key); if (!to) { other.Set(key, now); any = true; continue; }
        const bool lists = was && now.type == Json::Array && was->type == Json::Array && to->type == Json::Array;
        if (lists && !now.arr.empty() && now.arr[0].type == Json::Object) {              // values of a script or shader, by name
            for (auto& p : now.arr) { auto name = [](const Json& x) { auto* n = x.Find("name"); return n ? n->str : std::string(); }; const Json* old = nullptr; for (auto& x : was->arr) if (name(x) == name(p)) old = &x; if (!old || Equal(*old, p)) continue; for (auto& x : to->arr) if (name(x) == name(p)) any |= Patch(*old, p, x); }
        } else if (lists && now.arr.size() == was->arr.size() && now.arr.size() == to->arr.size()) { for (size_t i = 0; i < now.arr.size(); i++) if (!Equal(now.arr[i], was->arr[i])) { to->arr[i] = now.arr[i]; any = true; } }
        else { *to = now; any = true; }
    }
    return any;
}
void ObjectTools::Change(Component& c, const Json& before, const Json& after) {
    auto* lua = dynamic_cast<LuaScript*>(&c); const std::string script = lua ? lua->script : ""; if (lua) lua->SyncProperties(); Json j = FieldsOf(c); if (!Patch(before, after, j)) return;
    ReadFields(j, [&](Visitor& v) { c.Reflect(v); }); if (auto* e = j.Find("enabled")) c.enabled = e->BoolOr(true); if (!lua) return; if (lua->script != script) { lua->SyncProperties(); lua->Restart(); } else lua->ApplyProperties();
}
Component* ObjectTools::Like(GameObject& o, const GameObject& model, const Component& c) {
    int n = 0; const std::string type = c.TypeName(); for (auto& x : model.components) { if (x.get() == &c) break; n += type == x->TypeName(); } for (auto& x : o.components) if (type == x->TypeName() && !n--) return x.get(); return nullptr;
}

bool ObjectTools::Matches(const GameObject& o, const std::string& search) {
    auto small = [](std::string t) { for (char& c : t) if (c >= 'A' && c <= 'Z') c += 32; return t; }; auto trim = [](const std::string& t) { const size_t a = t.find_first_not_of(' '); return a == std::string::npos ? std::string() : t.substr(a, t.find_last_not_of(' ') - a + 1); };
    const std::string text = small(search); static const char* const kinds[] = { "tag:", "component:", "c:" };
    // Each part goes on until the next one starts, since names and tags may contain spaces.
    auto kindAt = [&](size_t i) { if (!i || text[i - 1] == ' ') for (int k = 0; k < 3; k++) if (!text.compare(i, strlen(kinds[k]), kinds[k])) return k; return -1; };
    for (size_t i = 0; i < text.size();) {
        const int kind = kindAt(i); if (kind >= 0) i += strlen(kinds[kind]); size_t end = i + (kind < 0); while (end < text.size() && kindAt(end) < 0) end++; const std::string part = trim(text.substr(i, end - i)); i = std::max(end, i); if (part.empty()) continue;
        if (kind < 0) { if (small(o.name).find(part) == std::string::npos) return false; continue; } if (kind == 0) { if (small(o.tag).find(part) == std::string::npos) return false; continue; }
        bool whole = false, found = false; for (auto& t : ComponentTypes()) whole |= small(t.name) == part;       // a full name means that one only, not others that contain it
        for (auto& c : o.components) { const std::string type = small(c->TypeName()); found |= whole ? type == part : type.find(part) != std::string::npos; if (auto* l = dynamic_cast<LuaScript*>(c.get()); l && !whole) found |= small(l->script).find(part) != std::string::npos; } if (!found) return false;
    }
    return true;
}
