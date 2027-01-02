#include "Animation.h"
#include "Humanoid.h"
#include "Assets.h"
#include "Components.h"
#include "CustomShader.h"
#include "Log.h"
#include "Script.h"
#include <algorithm>
#include <cstring>
#include <filesystem>

namespace fs = std::filesystem;

// ---------------------------------------------------------------- clips

void AnimationClip::Sort(Track& t) { std::stable_sort(t.keys.begin(), t.keys.end(), [](auto& a, auto& b) { return a.t < b.t; }); }
void AnimationClip::Sample(const Track& t, float time, float* v) {
    auto& k = t.keys; if (k.empty()) return; size_t i = 0; while (i < k.size() && k[i].t <= time) i++;
    if (i == 0 || i == k.size()) { memcpy(v, k[i ? i - 1 : 0].v, t.count * sizeof(float)); return; }
    auto &a = k[i - 1], &b = k[i]; const float d = std::max(b.t - a.t, 1e-6f), f = (time - a.t) / d;
    for (int c = 0; c < t.count; c++) {
        if (a.ease == Step) { v[c] = a.v[c]; continue; } if (a.ease == Linear) { v[c] = a.v[c] + (b.v[c] - a.v[c]) * f; continue; }
        // A curve through the keys that is level at the ends and at turning points, so it never goes past a key.
        const float s = (b.v[c] - a.v[c]) / d; auto slope = [&](size_t n) { if (n == 0 || n + 1 >= k.size()) return 0.0f; const float l = (k[n].v[c] - k[n - 1].v[c]) / std::max(k[n].t - k[n - 1].t, 1e-6f), r = (k[n + 1].v[c] - k[n].v[c]) / std::max(k[n + 1].t - k[n].t, 1e-6f); return l * r <= 0 ? 0.0f : 2 * l * r / (l + r); };
        const float p = slope(i - 1), q = slope(i), f2 = f * f, f3 = f2 * f; v[c] = a.v[c] + s * d * (3 * f2 - 2 * f3) + d * (p * (f3 - 2 * f2 + f) + q * (f3 - f2));
    }
}
static const char* const kEases[] = { "smooth", "linear", "step" };
std::string AnimationClip::Save() const {
    Json j = Json::MakeObject(), list = Json::MakeArray(); j.Set("format", "4DSpace animation"); j.Set("version", 1.0); j.Set("length", length);
    for (auto& t : tracks) {
        Json o = Json::MakeObject(), keys = Json::MakeArray(); o.Set("object", t.object); o.Set("component", t.component); o.Set("field", t.field);
        for (auto& k : t.keys) { Json q = Json::MakeObject(), v = Json::MakeArray(); for (int i = 0; i < t.count; i++) v.arr.push_back(Json(k.v[i])); q.Set("time", k.t); q.Set("value", v); q.Set("ease", kEases[k.ease]); keys.arr.push_back(q); }
        o.Set("keys", keys); list.arr.push_back(o);
    }
    j.Set("tracks", list); return j.Dump();
}
bool AnimationClip::Load(const std::string& text, std::string& error) {
    Json j; if (!Json::Parse(text, j, error)) return false; auto str = [](const Json& o, const char* n) { auto* f = o.Find(n); return f ? f->StringOr("") : std::string(); }; auto fail = [&](const char* why) { error = why; return false; };
    if (str(j, "format") != "4DSpace animation") return fail("this is not an animation"); AnimationClip r; if (auto* l = j.Find("length")) r.length = l->FloatOr(2); if (!(r.length > 0 && r.length <= 3600)) return fail("its length is not possible");
    if (auto* list = j.Find("tracks")) for (auto& o : list->arr) {
        Track t; t.object = str(o, "object"); t.component = str(o, "component"); t.field = str(o, "field"); t.count = 0;
        if (auto* keys = o.Find("keys")) for (auto& q : keys->arr) {
            Key k; auto *at = q.Find("time"), *v = q.Find("value"); if (!at || !v || v->arr.empty() || v->arr.size() > 6 || (t.count && t.count != (int)v->arr.size())) return fail("a key is damaged"); t.count = (int)v->arr.size(); k.t = at->FloatOr(0);
            for (int i = 0; i < t.count; i++) k.v[i] = v->arr[i].FloatOr(0); const std::string e = str(q, "ease"); for (int i = 0; i < 3; i++) if (e == kEases[i]) k.ease = i; bool fine = std::isfinite(k.t) && k.t >= 0; for (float x : k.v) fine &= std::isfinite(x); if (!fine) return fail("a key is damaged"); t.keys.push_back(k);
        }
        if (!t.keys.empty()) { Sort(t); r.tracks.push_back(std::move(t)); }
    }
    *this = std::move(r); return true;
}

namespace {
struct Entry { AnimationClip clip; bool ok = false; fs::file_time_type time{}; };
std::map<std::string, Entry> clips; std::string root;
void Load(const std::string& n, Entry& e) {
    std::error_code ec; e.time = fs::last_write_time(fs::u8path(Animations::PathOf(n)), ec); if (ec) e.time = {}; std::string text, error; e.ok = false; if (ec || !ReadTextFile(Animations::PathOf(n), text)) return;
    if (!(e.ok = e.clip.Load(text, error))) LOG_ERROR("The animation '%s' could not be read: %s", n.c_str(), error.c_str());
}
}
std::vector<std::string> Animations::List() { return Assets::List("animations", { ".anim4d" }, false); }
std::string Animations::PathOf(const std::string& n) { return Assets::Root() + "/animations/" + n + ".anim4d"; }
AnimationClip* Animations::Find(const std::string& name) {
    if (!Assets::SafeName(name)) return nullptr; if (root != Assets::Root()) { root = Assets::Root(); clips.clear(); }
    auto i = clips.find(name); if (i == clips.end()) { i = clips.emplace(name, Entry()).first; Load(name, i->second); } return i->second.ok ? &i->second.clip : nullptr;
}
void Animations::Forget() { clips.clear(); }
bool Animations::Write(const std::string& name) {
    auto* c = Find(name); if (!c) return false; if (!WriteTextFile(PathOf(name), c->Save())) { LOG_ERROR("Could not write the animation '%s'", name.c_str()); return false; }
    std::error_code ec; clips[name].time = fs::last_write_time(fs::u8path(PathOf(name)), ec); return true;
}
bool Animations::SetText(const std::string& name, const std::string& text) { auto* c = Find(name); std::string e; return c && c->Load(text, e); }
bool Animations::Create(const std::string& name, const AnimationClip& c) {
    std::error_code ec; if (!Assets::SafeName(name) || fs::exists(fs::u8path(PathOf(name)), ec)) return false; Find(name); fs::create_directories(fs::u8path(PathOf(name)).parent_path(), ec); clips.erase(name); return WriteTextFile(PathOf(name), c.Save());
}
void Animations::Refresh() { for (auto& e : clips) { std::error_code ec; auto t = fs::last_write_time(fs::u8path(PathOf(e.first)), ec); if (ec) t = {}; if (t != e.second.time) Load(e.first, e.second); } }

// ---------------------------------------------------------------- fields by name

namespace {
struct FieldList : Visitor {                                     // reads all fields, or writes the one that is wanted
    std::vector<AnimatedField>* out = nullptr; const std::string* want = nullptr; const float* values = nullptr; int count = 0; bool found = false; std::string component;
    void Put(const char* n, int kind, int c, float* v, float mn = 0, float mx = 0) {
        if (out) { AnimatedField f; f.component = component; f.name = n; f.kind = kind; f.count = c; memcpy(f.v, v, c * sizeof(float)); f.min = mn; f.max = mx; out->push_back(f); }
        else if (!found && *want == n && c == count) { found = true; for (int i = 0; i < c; i++) v[i] = mn < mx ? std::clamp(values[i], mn, mx) : values[i]; }
    }
    void Float(const char* n, float& v, float, float mn, float mx) override { Put(n, AnimatedField::Number, 1, &v, mn, mx); }
    void Int(const char* n, int& v, int mn, int mx) override { float f = (float)v; Put(n, AnimatedField::Number, 1, &f, (float)mn, (float)mx); v = (int)std::lround(f); }
    void Bool(const char* n, bool& v) override { float f = v; Put(n, AnimatedField::Switch, 1, &f); v = f >= 0.5f; }
    void Vector(const char* n, Vec4& v, float) override { Put(n, AnimatedField::Vector, 4, &v.x); }
    void Planes(const char* n, Angles6& v) override { Put(n, AnimatedField::Angles, 6, v.a); }
    void Color(const char* n, Vec4& v) override { Put(n, AnimatedField::Color, 4, &v.x); }
    void Enum(const char*, int&, const char* const*, int) override {} void Text(const char*, std::string&) override {} void MeshRef(const char*, std::string&) override {}
    void SceneRef(const char*, std::string&) override {} void ScriptRef(const char*, std::string&) override {} void Keys(const char*, std::vector<ParticleKey>&, bool) override {}
    void Properties(std::vector<ScriptProperty>& list) override {
        for (auto& p : list) { const char* n = p.name.c_str(); if (p.type == ScriptProperty::Number) Float(n, p.number, 0, p.min, p.max); else if (p.type == ScriptProperty::Bool) Bool(n, p.flag); else if (p.type == ScriptProperty::Vector) Vector(n, p.vec, 0); else if (p.type == ScriptProperty::Color) Color(n, p.vec); }
    }
};
void Visit(Component& c, FieldList& v) {
    v.component = c.TypeName(); v.Bool("Enabled", c.enabled); if (v.found || dynamic_cast<Animator*>(&c)) return;
    if (auto* d = dynamic_cast<Drawable*>(&c); d && !d->material.empty()) {
        Surface s = d->Look(); Shaders::Sync(s.shaderProperties, s.shader); s.Reflect(v); if (v.found) { d->MakeUnique(); static_cast<Surface&>(*d) = s; return; }      // others may share the material
        FieldList all; std::vector<AnimatedField> look, own; all.component = v.component; all.out = &look; s.Reflect(all); all.out = &own; c.Reflect(all);
        if (!v.out) { c.Reflect(v); return; } for (auto& f : own) if (std::none_of(look.begin(), look.end(), [&](auto& l) { return l.name == f.name; })) v.out->push_back(f); return;
    }
    if (auto* d = dynamic_cast<Drawable*>(&c)) Shaders::Sync(d->shaderProperties, d->shader); else if (auto* e = dynamic_cast<FullscreenEffect*>(&c)) Shaders::Sync(e->properties, e->shader);
    c.Reflect(v); if (v.found) if (auto* l = dynamic_cast<LuaScript*>(&c)) l->ApplyProperties();
}
void VisitTransform(GameObject& o, FieldList& v) {
    v.component = "Transform"; v.Vector("Position", o.transform.position, 0); if (v.found) return;
    Angles6 a = v.out || (v.want && *v.want == "Rotation") ? ToAngles(o.transform.rotation) : Angles6(); v.Planes("Rotation", a); if (v.found) { o.transform.rotation = FromAngles(a); return; } v.Vector("Scale", o.transform.scale, 0);
}
}
std::vector<AnimatedField> FieldsOf(GameObject& o) { std::vector<AnimatedField> r; FieldList v; v.out = &r; VisitTransform(o, v); for (auto& c : o.components) Visit(*c, v); return r; }
bool GetField(GameObject& o, const std::string& component, const std::string& field, AnimatedField& out) {
    std::vector<AnimatedField> r; FieldList v; v.out = &r; if (component == "Transform") VisitTransform(o, v); else for (auto& c : o.components) if (component == c->TypeName()) Visit(*c, v);
    for (auto& f : r) if (f.name == field) { out = f; return true; } return false;
}
bool SetField(GameObject& o, const std::string& component, const std::string& field, const float* values, int count) {
    FieldList v; v.want = &field; v.values = values; v.count = count; if (component == "Transform") VisitTransform(o, v); else for (size_t i = 0; i < o.components.size() && !v.found; i++) if (component == o.components[i]->TypeName()) Visit(*o.components[i], v); return v.found;
}
bool LookHas(Component& c, const std::string& field) { auto* d = dynamic_cast<Drawable*>(&c); if (!d) return false; Surface s = d->Look(); Shaders::Sync(s.shaderProperties, s.shader); std::vector<AnimatedField> r; FieldList v; v.out = &r; s.Reflect(v); return std::any_of(r.begin(), r.end(), [&](auto& f) { return f.name == field; }); }
GameObject* ChildByPath(GameObject& o, const std::string& path) {
    GameObject* at = &o; for (size_t i = 0; i < path.size() && at;) { size_t e = path.find('/', i); if (e == std::string::npos) e = path.size(); const std::string n = path.substr(i, e - i); GameObject* next = nullptr; for (auto& c : at->children) if (!c->destroyed && c->name == n) { next = c.get(); break; } at = next; i = e + 1; } return at;
}

// ---------------------------------------------------------------- playing

REGISTER_COMPONENT(Animator, "Animation");
void Animator::Reflect(Visitor& v) {
    static const char* const loops[] = { "Once", "Loop", "Ping-Pong" };
    v.StatesRef("States", states); const bool all = !v.Interactive() || states.empty(); if (all) { v.ClipRef("Model Clip", modelClip, true); v.ClipRef("Object Clip", objectClip, false); v.Enum("Repeat", loop, loops, 3); } v.Float("Speed", speed, 0.02f); v.Float("Fade", fade, 0.01f, 0, 10);
    v.Float("W Delay", delayW, 0.01f, -10, 10); v.Bool("Relative Position", relative); v.Bool("Walk In Place", inPlace); v.Bool("Play On Start", playOnStart);
}
static void ForModels(const GameObject& o, const std::function<void(const Model&)>& f) {
    if (auto* r = o.Get<MeshRenderer>()) if (r->mesh.find('#') != std::string::npos || std::find(MeshNames().begin(), MeshNames().end(), r->mesh) == MeshNames().end()) if (auto* m = Models::Find(r->mesh); m && m->Moves()) f(*m);
    for (auto& c : o.children) if (!c->destroyed && !c->Get<Animator>()) ForModels(*c, f);
}
std::vector<std::string> Animator::ModelClips() const { std::vector<std::string> r; if (owner) ForModels(*owner, [&](const Model& m) { for (auto& c : m.skeleton.clips) if (std::find(r.begin(), r.end(), c.name) == r.end()) r.push_back(c.name); });
    if (owner) ForModels(*owner, [&](const Model& m) { for (auto& n : Motion::Shared(m)) if (std::find(r.begin(), r.end(), n) == r.end()) r.push_back(n); }); return r;
}
float Animator::ClipTime(const Layer& l, float length) {
    if (!(length > 0)) return 0; if (l.loop == Once) return std::clamp(l.time, 0.0f, length);
    const float span = l.loop == PingPong ? length * 2 : length; float t = std::fmod(l.time, span); if (t < 0) t += span; return t > length ? span - t : t;
}
bool Animator::Play(const std::string& clip, const Options& o, std::string& error) {
    float length = -1; if (owner) ForModels(*owner, [&](const Model& m) { if (auto c = Motion::Find(m, clip)) length = std::max(length, c.length); }); const bool model = length >= 0; if (!model) { auto* c = Animations::Find(clip); if (!c) { error = "there is no animation named '" + clip + "'"; return false; } length = c->length; }
    auto& ch = model ? body : object; const int repeat = o.loop < 0 ? loop : o.loop;
    if (!ch.layers.empty() && ch.layers.back().clip == clip && ch.layers.back().playing && !o.restart) { ch.layers.back().speed = o.speed; ch.layers.back().loop = repeat; return true; }
    Layer l; l.clip = clip; l.length = length; l.speed = o.speed; l.loop = repeat; l.fade = o.fade < 0 ? fade : o.fade; if (o.speed * speed < 0) l.time = length; if (owner) l.start = owner->transform.position;
    if (ch.layers.empty() && model) l.fade = 0; if (ch.layers.size() > 6) ch.layers.erase(ch.layers.begin()); ch.layers.push_back(l); return true;
}
void Animator::Stop(const std::string& clip) { for (auto* c : { &body, &object }) for (auto& l : c->layers) if (clip.empty() || l.clip == clip) l.playing = false; }
bool Animator::IsPlaying(const std::string& clip) const { for (auto* c : { &body, &object }) if (!c->layers.empty() && c->layers.back().playing && (clip.empty() || c->layers.back().clip == clip)) return true; return false; }
static Animator::Layer* Newest(Animator& a, const std::string& clip) { for (auto* c : { &a.body, &a.object }) for (size_t i = c->layers.size(); i-- > 0;) if (clip.empty() || c->layers[i].clip == clip) return &c->layers[i]; return nullptr; }
bool Animator::Seek(const std::string& clip, float t) { auto* l = Newest(*this, clip); if (!l) return false; l->time = std::clamp(t, 0.0f, l->length); if (!object.layers.empty()) ApplyObject(); return true; }
bool Animator::At(const std::string& clip, float& t, float& length) const { auto* l = Newest(const_cast<Animator&>(*this), clip); if (!l) return false; t = ClipTime(*l, l->length); length = l->length; return true; }
void Animator::Start(Scene&) {
    body = object = {}; run = {}; bones.clear(); if (!playOnStart) return; Options o; o.fade = 0;
    if (!states.empty()) { std::string e; auto* m = StateMachines::Find(states); if (!m) LOG_ERROR("Animator on '%s': there are no animation states named '%s'", owner->name.c_str(), states.c_str()); else if (!m->start.empty()) Enter(m->start, 0, e); if (!object.layers.empty()) ApplyObject(); return; }
    for (auto* n : { &modelClip, &objectClip }) if (std::string e; !n->empty() && !Play(*n, o, e)) LOG_ERROR("Animator on '%s': %s", owner->name.c_str(), e.c_str());
    if (!object.layers.empty()) ApplyObject();
}
void Animator::Update(Scene& scene, float dt) {
    if (!states.empty() && !(run.state.empty() && !playOnStart)) RunStates(scene, dt); std::vector<std::string> ended;
    for (auto* c : { &body, &object }) {
        for (auto& l : c->layers) {
            l.age += dt; if (!l.playing) continue; l.time += dt * speed * l.speed;
            if (l.loop != Once) { const float span = std::max(l.length, 1e-3f) * 2; if (std::fabs(l.time) > span * 1000) l.time = std::fmod(l.time, span); }
            else if (const float s = speed * l.speed; (s > 0 && l.time >= l.length) || (s < 0 && l.time <= 0)) { l.time = std::clamp(l.time, 0.0f, l.length); l.playing = false; if (&l == &c->layers.back()) ended.push_back(l.clip); }
        }
        for (size_t i = c->layers.size(); i-- > 1;) if (c->layers[i].age >= c->layers[i].fade) { c->layers.erase(c->layers.begin(), c->layers.begin() + i); break; }      // what is fully covered
    }
    if (!object.layers.empty()) ApplyObject();
    if (!ended.empty()) for (size_t i = 0; i < owner->components.size(); i++) for (auto& n : ended) if (!owner->destroyed && owner->components[i]->enabled) owner->components[i]->OnAnimationEnd(scene, n);
    if (!run.changes.empty()) {       // last, since a script can do anything, also with this Animator
        const auto changes = std::move(run.changes); run.changes.clear(); GameObject *self = owner, *top = Mover();
        for (auto& c : changes) { Json a = Json::MakeArray(); a.arr = { c.first, c.second }; Scripts::Send(scene, *self, "on_state", a); if (top != self && !top->destroyed) Scripts::Send(scene, *top, "on_state", a); if (self->destroyed) break; }
    }
}
void Animator::ApplyObject() {
    struct Value { const AnimationClip::Track* track; float v[6]; }; std::map<std::string, Value> now;
    for (auto& l : object.layers) {
        const AnimationClip* c = Animations::Find(l.clip); if (!c) continue; const float at = ClipTime(l, c->length), part = l.fade > 0 ? std::min(l.age / l.fade, 1.0f) : 1;
        for (auto& t : c->tracks) {
            Value v{ &t }; AnimationClip::Sample(t, at, v.v); const std::string key = t.object + "|" + t.component + "|" + t.field;
            if (relative && t.object.empty() && t.component == "Transform" && t.field == "Position") for (int i = 0; i < 4; i++) v.v[i] += l.start[i] - t.keys[0].v[i];
            if (part < 1) {
                auto n = now.find(key); const float* from = n != now.end() ? n->second.v : nullptr;
                if (!from) { auto b = object.base.find(key); if (b == object.base.end()) { AnimatedField f; GameObject* o = ChildByPath(*owner, t.object); if (!o || !GetField(*o, t.component, t.field, f)) continue; b = object.base.emplace(key, f).first; } from = b->second.v; }
                if (t.component == "Transform" && t.field == "Rotation") {      // angles would take detours; turn straight over
                    Angles6 a, b; memcpy(a.a, from, sizeof a.a); memcpy(b.a, v.v, sizeof b.a); const Mat4 p = FromAngles(a), q = FromAngles(b); Mat4 m; for (int i = 0; i < 4; i++) for (int k = 0; k < 4; k++) m[i][k] = p[i][k] + (q[i][k] - p[i][k]) * part; a = ToAngles(Orthonormalize(m)); memcpy(v.v, a.a, sizeof a.a);
                } else for (int i = 0; i < t.count; i++) v.v[i] = from[i] + (v.v[i] - from[i]) * part;
            }
            now[key] = v;
        }
    }
    if (object.layers.back().age >= object.layers.back().fade) object.base.clear();
    for (auto& n : now) if (GameObject* o = ChildByPath(*owner, n.second.track->object)) SetField(*o, n.second.track->component, n.second.track->field, n.second.v, n.second.track->count);
}
void Animator::Show(const std::string& clip, bool model, float time) {
    auto& c = model ? body : object; c = {}; if (clip.empty()) return; Layer l; l.clip = clip; l.time = time; l.loop = Once; l.playing = false; l.length = time; if (owner) l.start = owner->transform.position; c.layers.push_back(l);
}

void PoseModels(Scene& scene) {
    std::vector<BoneAttachment*> held;
    struct Player { Animator* a; Humanoid* h; GameObject* at; std::map<const Model*, std::vector<std::vector<Affine4>>> joints; uint64_t key = 0; };
    std::function<void(GameObject&, Player*)> visit = [&](GameObject& o, Player* p) {
        Player own; for (auto& c : o.components) if (auto* a = dynamic_cast<Animator*>(c.get())) {
            own = {}; auto* h2 = o.Get<Humanoid>(); if (h2 && (!h2->enabled || !h2->Active())) h2 = nullptr; own.a = a->enabled && (!a->body.layers.empty() || h2) ? a : nullptr; own.h = h2; own.at = &o; p = &own; if (!own.a) { a->bones.clear(); continue; }
            uint64_t h = 1469598103934665603ull; auto mix = [&](const void* d, size_t n) { for (size_t i = 0; i < n; i++) h = (h ^ ((const uint8_t*)d)[i]) * 1099511628211ull; };
            for (auto& l : a->body.layers) { const float v[] = { Animator::ClipTime(l, l.length), l.fade > 0 ? std::min(l.age / l.fade, 1.0f) : 1, a->delayW, a->delayW != 0 ? l.time : 0 }; mix(l.clip.data(), l.clip.size()); mix(v, sizeof v); }
            if (h2) { const Affine4 in = Inverse(o.World()); for (auto* g : { &h2->look, &h2->hands[0], &h2->hands[1] }) { const Vec4 q = in.Point(g->at); mix(&q, sizeof q); mix(&g->part, sizeof g->part); } } mix(&a->inPlace, 1); own.key = h; break;
        }
        if (auto* b = o.Get<BoneAttachment>(); b && b->enabled && b->ready) held.push_back(b);
        if (auto* r = o.Get<MeshRenderer>()) {
            const Model* m = p && p->a && r->enabled && o.IsActiveInHierarchy() ? Models::Find(r->mesh) : nullptr; const ModelRig* rig = m && m->Moves() ? Models::Rig(r->mesh) : nullptr; bool any = false; if (rig) for (auto& l : p->a->body.layers) any |= bool(Motion::Find(*m, l.clip)); any |= rig && p->h && Human::Is(m->skeleton);
            const Mesh4D* rest = any ? Models::Mesh(r->mesh) : nullptr; if (!any) r->posed.reset();
            else if (!r->posed || r->posedFrom != rest || r->posedKey != p->key) {
                auto& joints = p->joints[m]; if (joints.empty()) {
                    const float delay = p->a->delayW; const size_t n = delay != 0 ? rig->stations.size() : 1;
                    for (size_t i = 0; i < n; i++) {
                        auto pose = m->skeleton.Rest(); const float late = delay != 0 ? delay * rig->stations[i].w / rig->thickness : 0; bool first = true;
                        for (auto& l : p->a->body.layers) if (const auto c = Motion::Find(*m, l.clip)) {
                            Animator::Layer at = l; at.time -= late * (l.speed < 0 ? -1 : 1); const float part = l.fade > 0 ? std::min(l.age / l.fade, 1.0f) : 1, t = Animator::ClipTime(at, c.length);
                            if (first || part >= 1) c.Pose(m->skeleton, t, p->a->inPlace, pose); else { Skeleton::Pose next; c.Pose(m->skeleton, t, p->a->inPlace, next); Skeleton::Blend(pose, next, part); } first = false;
                        }
                        if (p->h) p->h->Adjust(m->skeleton, p->at->World(), pose);
                        if (&o == p->at && (n == 1 || std::fabs(rig->stations[i].w) < 1e-3f)) { p->a->bones = m->skeleton.Places(pose); for (auto& b : p->a->bones) b = m->skeleton.place * b; }
                        joints.push_back(m->skeleton.Matrices(pose));
                    }
                }
                if (!r->posed || r->posedFrom != rest) { r->posed = std::make_shared<Mesh4D>(); auto& q = *r->posed; q.name = rest->name; q.verts = rest->verts; q.tets = rest->tets; q.edges = rest->edges; q.closed = rest->closed; q.rest = rest; r->posedFrom = rest; }
                if (!BendOnCard || !rig->Later(joints, *r->posed)) rig->Apply(joints, *r->posed); r->posedKey = p->key;
            }
        }
        for (auto& c : o.children) visit(*c, p);
    };
    for (auto& o : scene.roots) visit(*o, nullptr);
    for (auto* b : held) for (GameObject* f = b->owner->parent; f; f = f->parent) if (auto* a = f->Get<Animator>(); a && !a->bones.empty()) {
        const Model* m = Models::Find(f->Get<MeshRenderer>()->mesh); const int i = b->Find(m->skeleton); if (i < 0) break;
        const Affine4 now = f->World() * (a->bones[i] * Inverse(m->skeleton.place * m->skeleton.Places(m->skeleton.Rest())[i])) * b->home; b->owner->SetWorldPosition(now.t); b->owner->SetWorldRotation(Orthonormalize(now.m)); break;
    }
}
