#include "States.h"
#include "Animation.h"
#include "Assets.h"
#include "Components.h"
#include "Json.h"
#include "Log.h"
#include "Navigation.h"
#include "Physics4D.h"
#include "Script.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
namespace fs = std::filesystem;

StateMachine::State* StateMachine::Find(const std::string& n) { for (auto& s : states) if (s.name == n) return &s; return nullptr; }
const std::vector<StateMachine::Known>& StateMachine::Measured() {
    static const std::vector<Known> r = {
        { "Speed", Number, "How fast the object moves along the ground, in units per second. Moving along W is not walking, see Speed W" }, { "Climb", Number, "How fast it moves up. Negative while it falls" },
        { "Speed W", Number, "How fast it moves along W. Negative towards kata" }, { "On Ground", Switch, "Whether it stands on something. Always on without a Collider" }, { "Time", Number, "Seconds since the present state began" } };
    return r;
}
int StateMachine::KindOf(const std::string& n) const { for (auto& k : Measured()) if (n == k.name) return k.kind; for (auto& v : values) if (v.name == n) return v.kind; return -1; }
void StateMachine::Rename(const std::string& s, const std::string& to) { for (auto& x : states) if (x.name == s) x.name = to; for (auto& w : ways) { if (w.from == s) w.from = to; if (w.to == s) w.to = to; } if (start == s) start = to; }
void StateMachine::Remove(const std::string& s) {
    states.erase(std::remove_if(states.begin(), states.end(), [&](auto& x) { return x.name == s; }), states.end()); ways.erase(std::remove_if(ways.begin(), ways.end(), [&](auto& w) { return w.from == s || w.to == s; }), ways.end()); if (start == s) start = states.empty() ? "" : states[0].name;
}
void StateMachine::RenameValue(const std::string& v, const std::string& to) { for (auto& x : values) if (x.name == v) x.name = to; for (auto& s : states) if (s.speedBy == v) s.speedBy = to; for (auto& w : ways) for (auto& r : w.rules) if (r.value == v) r.value = to; }

static const char* const kKinds[] = { "number", "switch", "trigger" }; static const char* const kTests[] = { "above", "below", "on", "off" }; static const char* const kLoops[] = { "once", "loop", "pingpong" };
template <int N> static int Which(const Json* j, const char* const (&names)[N], int other) { if (j) for (int i = 0; i < N; i++) if (j->str == names[i]) return i; return other; }
std::string StateMachine::Save() const {
    Json j = Json::MakeObject(), v = Json::MakeArray(), s = Json::MakeArray(), w = Json::MakeArray(); j.Set("start", start); j.Set("any", [&] { Json a = Json::MakeArray(); a.arr = { anyX, anyY }; return a; }());
    for (auto& x : values) { Json o = Json::MakeObject(); o.Set("name", x.name); o.Set("kind", kKinds[x.kind]); if (x.kind != Trigger) o.Set("start", x.start); v.arr.push_back(std::move(o)); }
    for (auto& x : states) { Json o = Json::MakeObject(); o.Set("name", x.name); o.Set("clip", x.clip); o.Set("speed", x.speed); if (!x.speedBy.empty()) o.Set("speed_by", x.speedBy); o.Set("repeat", kLoops[x.loop]); Json a = Json::MakeArray(); a.arr = { x.x, x.y }; o.Set("at", std::move(a)); s.arr.push_back(std::move(o)); }
    for (auto& x : ways) {
        Json o = Json::MakeObject(), r = Json::MakeArray(); if (!x.from.empty()) o.Set("from", x.from); o.Set("to", x.to); o.Set("wait", x.wait); o.Set("fade", x.fade);
        for (auto& y : x.rules) { Json q = Json::MakeObject(); q.Set("value", y.value); q.Set("is", kTests[y.test]); if (y.test <= Below) q.Set("number", y.number); r.arr.push_back(std::move(q)); } o.Set("when", std::move(r)); w.arr.push_back(std::move(o));
    }
    j.Set("values", std::move(v)); j.Set("states", std::move(s)); j.Set("ways", std::move(w)); return j.Dump();
}
bool StateMachine::Load(const std::string& text, std::string& error) {
    Json j; if (!Json::Parse(text, j, error)) return false; if (j.type != Json::Object || !j.Find("states")) { error = "this is no list of states"; return false; } StateMachine m;
    auto word = [](const Json& o, const char* k) { auto* f = o.Find(k); return f ? f->StringOr("") : std::string(); }; auto num = [](const Json& o, const char* k, float d) { auto* f = o.Find(k); const float r = f ? f->FloatOr(d) : d; return std::isfinite(r) ? r : d; };
    auto pair = [](const Json* a, float& x, float& y) { if (a && a->arr.size() == 2) { x = a->arr[0].FloatOr(x); y = a->arr[1].FloatOr(y); } }; pair(j.Find("any"), m.anyX, m.anyY);
    if (auto* v = j.Find("values")) for (auto& o : v->arr) if (const std::string n = word(o, "name"); !n.empty() && m.KindOf(n) < 0) m.values.push_back({ n, Which(o.Find("kind"), kKinds, Number), num(o, "start", 0) });
    for (auto& o : j.Find("states")->arr) { State s; s.name = word(o, "name"); if (s.name.empty() || m.Find(s.name)) continue; s.clip = word(o, "clip"); s.speedBy = word(o, "speed_by"); s.speed = num(o, "speed", 1); s.loop = Which(o.Find("repeat"), kLoops, Loop); pair(o.Find("at"), s.x, s.y); m.states.push_back(std::move(s)); }
    if (auto* w = j.Find("ways")) for (auto& o : w->arr) {
        Way x; x.from = word(o, "from"); x.to = word(o, "to"); if (!m.Find(x.to) || (!x.from.empty() && !m.Find(x.from))) continue; x.wait = std::clamp(num(o, "wait", 0), 0.0f, 1.0f); x.fade = std::clamp(num(o, "fade", 0.2f), 0.0f, 10.0f);
        if (auto* r = o.Find("when")) for (auto& q : r->arr) x.rules.push_back({ word(q, "value"), Which(q.Find("is"), kTests, Above), num(q, "number", 0) }); m.ways.push_back(std::move(x));
    }
    m.start = word(j, "start"); if (!m.Find(m.start)) m.start = m.states.empty() ? "" : m.states[0].name; *this = std::move(m); return true;
}

// ---------------------------------------------------------------- files

namespace {
struct Entry { StateMachine machine; bool ok = false; fs::file_time_type time{}; };
std::map<std::string, Entry> all; std::string root;
fs::file_time_type TimeOf(const std::string& n) { std::error_code ec; auto t = fs::last_write_time(fs::u8path(StateMachines::PathOf(n)), ec); return ec ? fs::file_time_type{} : t; }
void Load(const std::string& n, Entry& e) { e.time = TimeOf(n); std::string text, error; e.ok = false; if (!ReadTextFile(StateMachines::PathOf(n), text)) return; if (!(e.ok = e.machine.Load(text, error))) LOG_ERROR("The animation states '%s' could not be read: %s", n.c_str(), error.c_str()); }
}
std::vector<std::string> StateMachines::List() { return Assets::List("animations", { ".states4d" }, false); }
std::string StateMachines::PathOf(const std::string& n) { return Assets::Root() + "/animations/" + n + ".states4d"; }
StateMachine* StateMachines::Find(const std::string& n) {
    if (!Assets::SafeName(n)) return nullptr; if (root != Assets::Root()) { root = Assets::Root(); all.clear(); }
    auto i = all.find(n); if (i == all.end()) { i = all.emplace(n, Entry()).first; Load(n, i->second); } return i->second.ok ? &i->second.machine : nullptr;
}
bool StateMachines::Write(const std::string& n) { auto* m = Find(n); if (!m) return false; if (!WriteTextFile(PathOf(n), m->Save())) { LOG_ERROR("Could not write the animation states '%s'", n.c_str()); return false; } all[n].time = TimeOf(n); return true; }
bool StateMachines::SetText(const std::string& n, const std::string& text) { auto* m = Find(n); std::string e; return m && m->Load(text, e); }
bool StateMachines::Create(const std::string& n, const StateMachine& m) { std::error_code ec; if (!Assets::SafeName(n) || fs::exists(fs::u8path(PathOf(n)), ec)) return false; Find(n); fs::create_directories(fs::u8path(PathOf(n)).parent_path(), ec); all.erase(n); return WriteTextFile(PathOf(n), m.Save()); }
void StateMachines::Forget() { all.clear(); }
void StateMachines::Refresh() { for (auto& e : all) if (TimeOf(e.first) != e.second.time) Load(e.first, e.second); }

// ---------------------------------------------------------------- running, as a part of Animator

static constexpr float kTriggerTime = 0.3f;       // a trigger that nobody asks for is forgotten, so that a jump that was not possible does not happen much later
GameObject* Animator::Mover() const { for (GameObject* o = owner; o; o = o->parent) if (o->Get<Rigidbody>() || o->Get<Navigator>()) return o; return owner; }
static bool Stands(const Scene& s, GameObject& o) {
    auto* rb = o.Get<Rigidbody>(); if (rb && rb->enabled && !rb->kinematic && !rb->remote) return rb->grounded; auto* c = o.Get<Collider>(); if (!c || !c->enabled) return true;
    const Vec4 g = s.env.gravity; if (Dot(g, g) < 1e-6f) return false; const Vec4 down = Normalize(g); const Affine4 w = o.World(); float half = c->shape == Collider::Hypersphere ? c->radius * Length(w.m.Col(0)) : 0; if (c->shape != Collider::Hypersphere) for (int i = 0; i < 4; i++) half += std::fabs(Dot(w.m.Col(i), down)) * c->size[i] * 0.5f;
    QueryFilter f; f.ignore = { &o }; f.as = c; RayHit hit; return Raycast(s, c->Middle(), down, half + 0.15f, hit, 0, f);
}
float Animator::Value(const std::string& n) const { auto i = run.values.find(n); if (i != run.values.end()) return i->second; if (auto* m = StateMachines::Find(states)) for (auto& v : m->values) if (v.name == n) return v.start; return 0; }
bool Animator::SetValue(const std::string& n, float x, std::string& error) {
    auto* m = StateMachines::Find(states); if (!m) { error = "this Animator has no states"; return false; } for (auto& k : StateMachine::Measured()) if (n == k.name) { error = "'" + n + "' is measured and cannot be changed"; return false; }
    const int kind = m->KindOf(n); if (kind < 0) { std::string all; for (auto& v : m->values) all += (all.empty() ? "" : ", ") + v.name; error = "the states '" + states + "' have no value named '" + n + "'; there " + (all.empty() ? "are none yet" : "are: " + all); return false; }
    run.values[n] = kind == StateMachine::Trigger ? x != 0 ? kTriggerTime : 0 : kind == StateMachine::Switch ? float(x != 0) : x; return true;
}
bool Animator::Enter(const std::string& name, float over, std::string& error) {
    auto* m = StateMachines::Find(states); auto* s = m ? m->Find(name) : nullptr; if (!s) { error = m ? "the states '" + states + "' have no state named '" + name + "'" : "this Animator has no states"; return false; }
    const std::string before = run.state; run.state = name; run.time = run.played = 0; run.yielded = false; if (!before.empty() && before != name) run.changes.push_back({ name, before });
    if (s->clip.empty()) { Stop(); return true; } Options o; o.fade = over; o.loop = s->loop; o.speed = s->speed * (s->speedBy.empty() ? 1 : Value(s->speedBy)); const std::string clip = s->clip; if (!Play(clip, o, error)) { LOG_ERROR("Animator on '%s', state '%s': %s", owner->name.c_str(), name.c_str(), error.c_str()); Stop(); return true; }
    for (auto* c : { &body, &object }) if (!c->layers.empty() && c->layers.back().clip != clip) for (auto& l : c->layers) l.playing = false; return true;       // an animation of the model and one of the project do not play together
}
// What another machine has to know to show the same: the state, and the values that scripts set. Triggers are over at once; what matters is where they lead.
std::string Animator::Told() const {
    auto* m = StateMachines::Find(states); if (!m || run.state.empty()) return ""; Json j = Json::MakeObject(), v = Json::MakeObject(); j.Set("state", run.state); for (auto& x : m->values) if (x.kind != StateMachine::Trigger) v.Set(x.name, Value(x.name)); j.Set("values", v); return j.Dump();
}
void Animator::Follow(const std::string& told) {
    Json j; std::string e; auto* m = StateMachines::Find(states); if (!m || !Json::Parse(told, j, e)) return; auto* s = j.Find("state"); if (!s || !m->Find(s->str)) return;       // another character, with other states
    if (auto* v = j.Find("values")) for (auto& [name, x] : v->obj) if (m->KindOf(name) >= 0 && x.type == Json::Number) SetValue(name, (float)x.num, e);
    run.led = true; if (run.state == s->str) return; float over = 0.15f; for (auto& w : m->ways) if (w.to == s->str && (w.from.empty() || w.from == run.state)) { over = w.fade; if (!w.from.empty()) break; } Enter(s->str, run.state.empty() ? 0 : over, e);
}
void Animator::RunStates(Scene& scene, float dt) {
    auto* m = StateMachines::Find(states); if (!m || dt <= 0) return; auto* s = m->Find(run.state); std::string e; if (!s) { if (!Enter(m->start, 0, e)) return; s = m->Find(run.state); if (!s) return; }
    // How it moves
    GameObject* mover = Mover(); const Vec4 at = mover->WorldPosition(), g = scene.env.gravity, up = Dot(g, g) > 1e-6f ? Normalize(g) * -1.0f : Vec4(0, 1, 0, 0); Vec4 v = run.known ? (at - run.last) / dt : Vec4(); if (Length(v) > 100) v = {}; run.last = at; run.known = true;      // a jump through a portal is no run
    run.velocity = Lerp(run.velocity, v, 1 - std::exp(-dt * 15)); const float climb = Dot(run.velocity, up); run.time += dt; run.air = Stands(scene, *mover) ? 0 : run.air + dt;
    { const Vec4 ana = Normalize(mover->World().m.Col(3)), flat = run.velocity - up * climb; run.values["Speed"] = Length(flat - ana * Dot(flat, ana)); } run.values["Climb"] = climb; run.values["Speed W"] = run.velocity.w; run.values["On Ground"] = run.air < 0.08f; run.values["Time"] = run.time;      // one step without ground is no fall
    // What a script plays with Play goes first, until it ends.
    bool other = false; for (auto* c : { &body, &object }) other |= !c->layers.empty() && c->layers.back().playing && c->layers.back().clip != s->clip; if (other) { run.yielded = true; return; }
    if (run.yielded) { const float t = run.time; Enter(run.state, fade, e); run.time = t; s = m->Find(run.state); }
    Layer* l = nullptr; for (auto* c : { &body, &object }) if (!c->layers.empty() && c->layers.back().clip == s->clip) l = &c->layers.back(); if (l) l->speed = s->speed * (s->speedBy.empty() ? 1 : Value(s->speedBy));
    if (run.led) return;
    const float part = l && l->length > 1e-4f ? run.played / l->length : 1; if (l) run.played += dt * std::fabs(speed * l->speed);
    for (auto& w : m->ways) {
        if (w.from.empty() ? w.to == run.state : w.from != run.state) continue; if (part < w.wait - 1e-4f) continue;
        bool all = true; for (auto& r : w.rules) { const float x = Value(r.value); all &= r.test == StateMachine::Above ? x > r.number : r.test == StateMachine::Below ? x < r.number : r.test == StateMachine::On ? x != 0 : x == 0; if (m->KindOf(r.value) < 0) all = false; } if (!all || !m->Find(w.to)) continue;
        for (auto& r : w.rules) if (m->KindOf(r.value) == StateMachine::Trigger) run.values[r.value] = 0; Enter(w.to, w.fade, e); break;
    }
    for (auto& x : m->values) if (x.kind == StateMachine::Trigger) if (auto i = run.values.find(x.name); i != run.values.end()) i->second = std::max(i->second - dt, 0.0f);
}
