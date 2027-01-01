#include "Net.h"
#include "../game/Behaviours.h"
#include "Animation.h"
#include "Assets.h"
#include "Humanoid.h"
#include "Log.h"
#include "Physics4D.h"
#include "Script.h"
#include "VR.h"
#include <algorithm>
#include <cmath>
#include <cstring>

REGISTER_COMPONENT(NetworkObject, "Multiplayer");
REGISTER_COMPONENT(NetworkPlayer, "Multiplayer");
void NetworkObject::Reflect(Visitor& v) { static const char* const names[] = { "The Host", "Whoever Touches It" }; v.Enum("Moved By", mover, names, 2); }
void NetworkPlayer::Reflect(Visitor& v) { v.MeshRef("Shape For Others", mesh); v.Vector("Shape Size", size); v.Bool("Player Color", colored); v.Bool("Show Name", showName); v.Bool("Solid", solid); }

namespace {
constexpr double kRate = 1 / 20.0; constexpr uint64_t kPlayer = 1ull << 48; constexpr size_t kMostShared = 4096;
enum Kind : uint8_t { Hello = 1, Welcome, Refused, Joined, Left, SceneIs, Ready, States, Spawn, Gone, Owner, Event, Value, Ping, Pong, AskScene, Moves, Holds };

// Messages are bytes, little endian. A reader never goes past the end and never returns numbers that are not finite.
struct Writer {
    std::string b; Writer(Kind k) { U8(k); }
    void U8(int v) { b += (char)v; } template <class T> void Raw(T v) { char c[sizeof v]; memcpy(c, &v, sizeof v); b.append(c, sizeof v); }
    void U64(uint64_t v) { Raw(v); } void I32(int v) { Raw((int32_t)v); } void F(float v) { Raw(v); } void D(double v) { Raw(v); }
    void Str(const std::string& s) { I32((int)s.size()); b += s; } void V(const Vec4& v) { for (int i = 0; i < 4; i++) F(v[i]); }
    void R(const Mat4& m) { for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) Raw((int16_t)std::lround(std::clamp(m.Col(c)[r], -1.0f, 1.0f) * 32767)); }
};
struct Reader {
    const std::string& b; size_t at = 1; bool ok = true; Reader(const std::string& s) : b(s) {}
    template <class T> T Raw() { T v{}; if (!ok || b.size() - at < sizeof v) { ok = false; return v; } memcpy(&v, b.data() + at, sizeof v); at += sizeof v; return v; }
    int U8() { return Raw<uint8_t>(); } uint64_t U64() { return Raw<uint64_t>(); } int I32() { return Raw<int32_t>(); }
    float F() { float v = Raw<float>(); if (!(std::fabs(v) < 1e7f)) { ok = false; v = 0; } return v; } double D() { double v = Raw<double>(); if (!(std::fabs(v) < 1e12)) { ok = false; v = 0; } return v; }
    std::string Str(size_t most = NetLink::kMaxMessage) { const int n = I32(); if (!ok || n < 0 || (size_t)n > most || b.size() - at < (size_t)n) { ok = false; return ""; } std::string s = b.substr(at, n); at += n; return s; }
    Vec4 V() { Vec4 v; for (int i = 0; i < 4; i++) v[i] = F(); return v; }
    Mat4 R() { Mat4 m; for (int c = 0; c < 4; c++) { Vec4 v; for (int r = 0; r < 4; r++) v[r] = Raw<int16_t>() / 32767.0f; m.SetCol(c, v); } for (int c = 0; c < 4; c++) if (!(Length(m.Col(c)) > 0.5f)) return Mat4(); return Orthonormalize(m); }
};
std::string CleanName(std::string n) { std::string r; for (char c : n) if ((unsigned char)c >= 32 && c != 127) r += c; if (r.size() > 32) { r.resize(32); while (!r.empty() && ((unsigned char)r.back() & 0xC0) == 0x80) r.pop_back(); if (!r.empty() && (unsigned char)r.back() >= 0xC0) r.pop_back(); } return r; }
bool GoodName(const std::string& n) { return !n.empty() && n.size() <= 64; }
bool Dynamic(const GameObject& o) { auto* b = o.Get<Rigidbody>(); return b && b->enabled && !b->kinematic; }
}

Vec4 Net::ColorOf(int p) { static const Vec4 c[] = { { 0.25f, 0.55f, 0.95f, 1 }, { 1, 0.45f, 0.25f, 1 }, { 0.35f, 0.85f, 0.4f, 1 }, { 1, 0.8f, 0.25f, 1 }, { 0.75f, 0.45f, 1, 1 }, { 0.25f, 0.85f, 0.85f, 1 }, { 1, 0.45f, 0.7f, 1 }, { 0.85f, 0.85f, 0.9f, 1 } }; return c[(unsigned)(p - 1) % 8]; }
bool Net::Uses(const Scene& s) { bool r = s.net != nullptr; s.ForEach([&](GameObject& o) { r = r || o.Get<NetworkObject>() || o.Get<NetworkPlayer>(); if (auto* p = r || s.begun ? nullptr : o.Get<StartSpot>(); p && !p->player.empty()) { std::string t; r = Assets::SafeName(p->player) && ReadTextFile(Assets::Root() + "/prefabs/" + p->player + ".prefab4d", t) && t.find("\"NetworkPlayer\"") != std::string::npos; } }); return r; }
GameObject* Net::LocalPlayer(const Scene& s) {
    GameObject *marked = nullptr, *driven = nullptr; s.ForEach([&](GameObject& o) { if (!o.IsActiveInHierarchy()) return; if (!marked && o.Get<NetworkPlayer>()) marked = &o; if (!driven && o.Get<PlayerController>()) driven = &o; });
    return marked ? marked : driven;
}
bool Net::Host(Scene& s, int port, const std::string& name, std::string& error) {
    if (s.net && s.net->state != NetSession::Ended) { error = "a game is already running with others; leave it first"; return false; }
    auto n = NetSession::Host(name); if (port && !n->OpenDoor(std::abs(port), port < 0, error)) return false; s.net = n; LOG_INFO("Hosting on port %d", std::abs(port)); return true;
}
bool Net::Join(Scene& s, const std::string& address, const std::string& name, std::string& error) {
    if (s.net && s.net->state != NetSession::Ended) { error = "a game is already running with others; leave it first"; return false; }
    std::string host; int port = NetSession::kPort; if (!NetLinks::SplitAddress(address, host, port)) { error = "'" + address + "' is not an address. It looks like 192.168.1.5"; return false; }
    s.net = NetSession::Join(NetLinks::Connect(host, port), name); LOG_INFO("Joining %s, port %d", host.c_str(), port); return true;
}
void Net::Leave(Scene& s) { if (s.net) s.net->Leave(); }
void Net::Share(Scene& s, GameObject& o) { if (s.net) s.net->Share(s, o); }

// ---------------------------------------------------------------- the session

std::shared_ptr<NetSession> NetSession::Host(const std::string& name) { auto n = std::make_shared<NetSession>(); n->myName = CleanName(name).empty() ? "Player 1" : CleanName(name); n->players.push_back({ 1, n->myName, 0 }); return n; }
std::shared_ptr<NetSession> NetSession::Join(std::unique_ptr<NetLink> link, const std::string& name) {
    auto n = std::make_shared<NetSession>(); n->me = 0; n->state = Joining; n->myName = CleanName(name); Peer p; p.link = std::move(link); p.id = 1; n->peers.push_back(std::move(p)); return n;
}
NetSession::~NetSession() = default;
bool NetSession::OpenDoor(int p, bool here, std::string& why) { door = NetLinks::Listen(p, here, why); if (door) port = p; return door != nullptr; }
void NetSession::Add(std::unique_ptr<NetLink> link) { Peer p; p.link = std::move(link); p.heard = now; peers.push_back(std::move(p)); }
void NetSession::End(const std::string& why) { if (state == Ended) return; state = Ended; error = why; for (auto& p : peers) p.link->Close(); door.reset(); }
void NetSession::Leave() { End(""); }
void NetSession::Out(Peer& p, const std::string& m) { sentBytes += m.size(); p.link->Send(m); }
void NetSession::All(const std::string& m, int except, bool sceneOnly) { for (auto& p : peers) if (p.id && p.id != except && (!sceneOnly || !IsHost() || p.scene == generation)) Out(p, m); }

uint64_t NetSession::NetIdOf(const GameObject& o) const { auto i = byObject.find(o.id); return i == byObject.end() ? 0 : i->second; }
GameObject* NetSession::ByNetId(Scene& s, uint64_t id) const { auto i = shared.find(id); return i == shared.end() ? nullptr : s.Find(i->second.object); }
int NetSession::OwnerOf(const GameObject& o) const { for (auto* p = &o; p; p = p->parent) if (auto i = shared.find(NetIdOf(*p)); i != shared.end()) return i->second.owner; return o.id == self && self ? me : 0; }
bool NetSession::Mine(const GameObject& o) const { const int w = OwnerOf(o); return state == Ended || w == me || w == 0; }
GameObject* NetSession::PlayerObject(Scene& s, int id) const { return id == me ? s.Find(self) : ByNetId(s, kPlayer | (uint64_t)id); }
void NetSession::Fire(Scene& s, const char* event, int id) { Json a = Json::MakeArray(); a.arr.push_back(id); Scripts::Fire(s, std::string("scene/") + event, a); }

NetSession::Pose NetSession::PoseOf(Scene& s, const GameObject& o, bool player) const {
    Pose p; p.pos = o.WorldPosition(); p.rot = Orthonormalize(o.WorldRotation()); p.scale = o.transform.scale; p.active = o.active; if (!player) return p; if (auto* c = o.Get<Collider>()) p.solid = c->enabled;
    p.look = p.rot; p.lookPos = p.pos + p.rot.Col(1) * 0.6f; if (auto h = VR::HeadInScene(s); VR::IsActive() && h.tracked) { p.lookPos = h.pos; p.look = Orthonormalize(h.rot); }
    else for (auto& c : o.children) if (c->Get<Camera>() && !c->destroyed && !o.Get<ThirdPersonController>()) { p.lookPos = c->WorldPosition(); p.look = Orthonormalize(c->WorldRotation()); break; }
    return p;
}
static bool Same(const Mat4& a, const Mat4& b) { for (int c = 0; c < 4; c++) if (Length(a.Col(c) - b.Col(c)) > 0.002f) return false; return true; }

static Animator* Figure(GameObject& o) { if (auto* a = o.Get<Animator>(); a && !a->states.empty()) return a; for (auto& c : o.children) if (!c->destroyed) if (auto* a = Figure(*c)) return a; return nullptr; }

// What the owner sent, `delay` ago: between two states, or the last one.
bool NetSession::At(Shared& x, double t, Pose& p) const {
    if (x.samples.empty()) return false; while (x.samples.size() > 1 && x.samples[1].time <= t) x.samples.pop_front();
    auto& a = x.samples[0]; p = a.p; if (x.samples.size() < 2 || t <= a.time) return true; auto& b = x.samples[1]; const float f = (float)std::clamp((t - a.time) / std::max(b.time - a.time, 1e-6), 0.0, 1.0);
    if (Length(b.p.pos - a.p.pos) > 3 || !a.p.active) return true;         // put somewhere else rather than moved
    auto mix = [&](const Mat4& m, const Mat4& n) { Mat4 r; for (int c = 0; c < 4; c++) r.SetCol(c, Lerp(m.Col(c), n.Col(c), f)); for (int c = 0; c < 4; c++) if (Length(r.Col(c)) < 0.2f) return f < 0.5f ? m : n; return Orthonormalize(r); };
    p.pos = Lerp(a.p.pos, b.p.pos, f); p.scale = Lerp(a.p.scale, b.p.scale, f); p.lookPos = Lerp(a.p.lookPos, b.p.lookPos, f); p.rot = mix(a.p.rot, b.p.rot); p.look = mix(a.p.look, b.p.look); return true;
}

// ---------------------------------------------------------------- objects

void NetSession::Forget(Scene& s, uint64_t id, bool destroy) {
    auto i = shared.find(id); if (i == shared.end()) return; if (destroy) if (auto* o = s.Find(i->second.object)) s.Destroy(*o);
    byObject.erase(i->second.object); shared.erase(i); told.erase(id);
}
void NetSession::Register(Scene& s) {
    s.ForEach([&](GameObject& o) {              // those that are in the scene file have the same number on every machine
        if (!s.FromFile(o.id) || o.destroyed || byObject.count(o.id) || !o.Get<NetworkObject>()) return; if (gone.count(o.id)) { s.Destroy(o); return; }
        if (shared.count(o.id)) return; auto& x = shared[o.id]; x.object = o.id; x.owner = 1; byObject[o.id] = o.id;
    });
    std::vector<uint64_t> lost; for (auto& [id, x] : shared) if (!(id & kPlayer)) if (auto* o = s.Find(x.object); !o || o->destroyed) lost.push_back(id);
    for (uint64_t id : lost) { Forget(s, id, false); gone.insert(id); Writer w(Gone); w.I32(generation); w.U64(id); All(w.b, 0, true); }        // destroyed here: destroyed everywhere
}
std::string NetSession::Spawned(Scene& s, uint64_t id) const {
    auto& x = shared.at(id); auto* o = s.Find(x.object); Json j = Scene::SaveObject(*o); Writer w(Spawn); w.I32(generation); w.U64(id); w.I32(x.owner);
    const Pose p = PoseOf(s, *o, false); w.V(p.pos); w.R(p.rot); w.Str(j.Dump()); return w.b;
}
void NetSession::Share(Scene& s, GameObject& o) {
    if (state != Running || byObject.count(o.id) || o.destroyed || shared.size() >= kMostShared) return;
    const uint64_t id = (uint64_t)me << 32 | ++counter; auto& x = shared[id]; x.object = o.id; x.owner = me; x.made = true; byObject[o.id] = id; All(Spawned(s, id), 0, true);
}
GameObject* NetSession::Receive(Scene& s, uint64_t id, int owner, const std::string& json) {
    Json j; std::string e; if (shared.count(id) || gone.count(id) || shared.size() >= kMostShared || json.size() > 1 << 20 || !Json::Parse(json, j, e)) return nullptr;
    // Only what is in the scene file has the same number on every machine, so only that can be referred to.
    auto* o = s.Instantiate({ { &j, nullptr } }, [&](uint64_t other) { return s.FromFile(other); })[0]; auto& x = shared[id]; x.object = o->id; x.owner = owner; x.made = true; byObject[o->id] = id; return o;
}
bool NetSession::Take(Scene& s, GameObject& o) {
    if (state != Running) return state == Ended; const uint64_t id = NetIdOf(o); auto i = shared.find(id); if (i == shared.end() || (id & kPlayer)) return false; auto& x = i->second; if (x.owner == me) return true;
    if (now - x.taken < 0.4) return false;          // somebody else just did: no tug of war
    Vec4 v; if (x.samples.size() > 1) { auto &a = x.samples[0], &b = x.samples[1]; if (b.time > a.time) v = (b.p.pos - a.p.pos) / (float)(b.time - a.time); if (Length(v) > 40) v = {}; }
    x.owner = me; x.taken = now; x.samples.clear(); x.everSent = false; if (auto* b = o.Get<Rigidbody>()) { b->remote = false; b->velocity = v; }
    (void)s; Writer w(Owner); w.I32(generation); w.U64(id); w.I32(me); All(w.b, 0, true); return true;
}
void NetworkObject::OnCollision(Scene& s, GameObject& other) {      // a thing that I threw or pushed hits it
    auto& n = s.net; if (!n || n->state != NetSession::Running || mover != Touch || !Dynamic(*owner) || n->Mine(*owner)) return; auto* b = other.Get<Rigidbody>();
    if (n->OwnerOf(other) == n->me && b && Length(b->velocity) > 0.5f) n->Take(s, *owner);
}
void NetSession::Touches(Scene& s) {                // what my player leans against
    if (now - lastTouch < 0.15 || players.size() < 2) return; lastTouch = now; auto* p = s.Find(self); if (!p || !p->Get<Collider>() || !p->Get<Collider>()->enabled) return;
    for (auto* o : Touching(s, *p)) if (auto* n = o->Get<NetworkObject>(); n && n->mover == NetworkObject::Touch && Dynamic(*o)) if (auto i = shared.find(NetIdOf(*o)); i != shared.end() && i->second.owner != me) {
        Vec4 d = o->WorldPosition() - p->WorldPosition(); auto* b = p->Get<Rigidbody>(); if (b && Dot(b->velocity, d) > 0.2f * Length(d)) Take(s, *o);       // walking into it, not just next to it
    }
}

// Everyone starts at the same place in the scene file. With several start spots each player gets one; otherwise the second player moves to the first free place beside the first, and so on.
void NetSession::Place(Scene& s) {
    placed = true; auto* p = Net::LocalPlayer(s); self = p ? p->id : 0; cast = StartSpot::Cast(s); spots.clear(); for (auto* x : StartSpot::In(s)) spots.push_back(x->owner->id); if (!p || me <= 1) return; const auto places = StartSpot::In(s);
    if (me <= (int)places.size()) { if (RoleOf(me) != RoleOf(0)) if (auto* own = places[me - 1]->Make(s, RoleOf(me), p)) { self = own->id; return; } places[me - 1]->Put(*p); return; }
    const Affine4 w = p->World(); const Mat4 r = p->WorldRotation(); int free = std::max(1, (int)spots.size()); QueryFilter f; f.ignore = { p };
    s.ForEach([&](GameObject& o) { if (o.Get<Rigidbody>() || o.Get<NetworkObject>()) f.ignore.push_back(&o); });      // these may already be elsewhere for the others
    RayHit h; const bool ground = Raycast(s, w.t, -Axis(1), 4, h, 0, f); const float height = h.distance;
    for (int ring = 1; ring <= 6; ring++) for (int i = 0; i < 8; i++) {
        static const int order[] = { 0, 4, 2, 6, 1, 3, 5, 7 }; const float a = order[i] * kPi / 4; const Vec4 at = w.t + (r.Col(0) * std::cos(a) - r.Col(2) * std::sin(a)) * (1.5f * ring);
        if (!OverlapSphere(s, at + Axis(1) * 0.1f, 0.45f, f).empty()) continue; if (ground && (!Raycast(s, at, -Axis(1), 5, h, 0, f) || std::fabs(h.distance - height) > 0.6f)) continue; RayHit wall; if (Raycast(s, w.t, at - w.t, Length(at - w.t), wall, 0.2f, f)) continue;
        if (++free == me) { p->SetWorldPosition(at); return; }
    }
}

// Another player, as seen here. It is made from the prefab of that player's start spot, or from this machine's own player if they are the same, without what makes that one listen to the keyboard.
GameObject* NetSession::Avatar(Scene& s, int id) {
    auto* p = s.Find(self); Scene other; if (RoleOf(id) != RoleOf(me)) if (auto* o = other.SpawnPrefab(RoleOf(id), {})) { if (o->Get<PlayerController>()) CompletePlayer(other, *o); p = o; }
    auto* look = p ? p->Get<NetworkPlayer>() : nullptr; NetworkPlayer plain; if (!look) look = &plain; const Vec4 color = Net::ColorOf(id);
    auto* o = s.Create("Player " + std::to_string(id)); bool visible = false;
    if (!look->mesh.empty()) { auto* v = s.Create("Shape", o); v->transform.scale = look->size; auto* m = v->Add<MeshRenderer>(); m->mesh = look->mesh; m->color = color; visible = true; if (FigureOf(*v)) { v->Add<Animator>()->playOnStart = false; v->Add<Humanoid>(); } }
    else if (p) {
        std::function<bool(const GameObject&, GameObject&)> copy = [&](const GameObject& from, GameObject& to) {
            bool any = false; auto keep = [&](const GameObject& c) { for (auto& x : c.components) if (auto* m = dynamic_cast<MeshRenderer*>(x.get()); m && m->enabled) { auto* n = to.Add<MeshRenderer>(); *n = *m; n->owner = &to; n->posed.reset(); any = true; } if (any) { if (auto* a = c.Get<Animator>()) { auto* n = to.Add<Animator>(); *n = *a; n->owner = &to; n->started = false; n->bones.clear(); n->body = n->object = {}; n->run = {}; } if (auto* a = c.Get<Humanoid>()) { auto* n = to.Add<Humanoid>(); *n = *a; n->owner = &to; n->started = false; } } if (auto* a = c.Get<BoneAttachment>()) { auto* n = to.Add<BoneAttachment>(); *n = *a; n->owner = &to; n->started = false; } }; keep(from);
            for (auto& c : from.children) if (!c->destroyed && c->active && !c->Get<Camera>()) { auto* k = s.Create(c->name, &to); k->transform = c->transform; any |= copy(*c, *k); } return any;
        };
        visible = copy(*p, *o);
    }
    // Without a Network Player that asks for it, a character of the project keeps its own colors. The built-in one looks the same for everybody, so it gets them.
    if (look == &plain) { plain.colored = false; for (auto& c : o->children) plain.colored |= c->name == "Character"; }
    if (!visible) { o->children.clear(); AddCharacter(s, *o, color); } else if (look->colored) { bool first = true; s.ForEach([&](GameObject& c) { if (first && (&c == o || c.IsDescendantOf(o))) if (auto* m = c.Get<MeshRenderer>()) { m->color = color; m->material.clear(); first = false; } }); }
    if (auto* c = p ? p->Get<Collider>() : nullptr; c && look->solid) { auto* n = o->Add<Collider>(); *n = *c; n->owner = o; n->started = false; auto* b = o->Add<Rigidbody>(); b->kinematic = b->remote = true; }
    if (p) o->transform.scale = p->transform.scale; auto& x = shared[kPlayer | (uint64_t)id]; x.object = o->id; x.owner = id; byObject[o->id] = kPlayer | (uint64_t)id;
    const std::function<void(GameObject&)> carried = [&](GameObject& g) { for (auto& c : g.children) if (c->Get<BoneAttachment>()) x.held.push_back(c->id); else carried(*c); }; carried(*o); return o;
}

// ---------------------------------------------------------------- what the players carry

// Only what one sees of an object and of what is below it: nothing of it runs at the others, whoever sent it.
static void OnlyLooks(Json& o, int depth = 0) {
    for (size_t i = 0; i < o.obj.size();) {
        auto& [key, v] = o.obj[i]; bool keep = key == "id" || key == "name" || key == "position" || key == "rotation" || key == "scale";
        if (key == "components") { keep = true; v.arr.erase(std::remove_if(v.arr.begin(), v.arr.end(), [](const Json& c) { auto *t = c.Find("type"), *on = c.Find("enabled"); return !t || t->str != "MeshRenderer" || (on && !on->BoolOr(true)); }), v.arr.end()); }
        if (key == "children" && depth < 8) { keep = true; v.arr.erase(std::remove_if(v.arr.begin(), v.arr.end(), [](const Json& c) { auto* on = c.Find("active"); return c.type != Json::Object || (on && !on->BoolOr(true)); }), v.arr.end()); for (auto& c : v.arr) OnlyLooks(c, depth + 1); }
        if (keep) i++; else o.obj.erase(o.obj.begin() + i);
    }
}
// What hangs on the bones of this machine's player. The others make the same figure from a prefab, which knows nothing of what was picked up or put away since.
void NetSession::Hold(Scene& s, bool tell) {
    auto* p = s.Find(self); if (!p || p->destroyed) return; std::vector<GameObject*> all;
    const std::function<void(GameObject&)> look = [&](GameObject& g) { for (auto& c : g.children) { if (c->destroyed || !c->active) continue; auto* b = c->Get<BoneAttachment>(); if (!b || !b->enabled) look(*c); else if (b->ready && !NetIdOf(*c)) all.push_back(c.get()); } }; look(*p);      // what has a NetworkObject is shown by that
    std::map<uint64_t, Affine4> now2; for (auto* o : all) { auto i = homes.find(o->id); now2[o->id] = i != homes.end() ? i->second : o->Get<BoneAttachment>()->home; } homes = std::move(now2); if (!tell) return;        // as it was at first: scripts may turn it with every frame
    std::string sign = "#"; for (auto* o : all) { auto* b = o->Get<BoneAttachment>(); sign += std::to_string(o->id) + "/" + std::to_string(b->bone) + "/" + b->other + ";"; } if (sign == holding) return; holding = sign;
    Json list = Json::MakeArray(); size_t size = 0; for (auto* o : all) {
        auto* b = o->Get<BoneAttachment>(); Json one = Json::MakeObject(), home = Json::MakeArray(), body = Scene::SaveObject(*o); OnlyLooks(body); const Affine4& h = homes[o->id]; for (int c = 0; c < 5; c++) for (int i = 0; i < 4; i++) home.arr.push_back((double)(c < 4 ? h.m.Col(c)[i] : h.t[i]));
        one.Set("bone", (double)b->bone); one.Set("other", b->other); one.Set("home", std::move(home)); one.Set("object", std::move(body)); const size_t n = one.Dump().size(); if (list.arr.size() >= 16 || size + n > 100000) { LOG_WARN("The other players cannot see '%s' on a bone of your player: it has too many parts", o->name.c_str()); continue; } size += n; list.arr.push_back(std::move(one));
    }
    holds[me] = list.Dump(); Writer w(Holds); w.U8(me); w.I32(generation); w.Str(holds[me]); All(w.b, 0, true);
}
void NetSession::Show(Scene& s, Shared& x, GameObject& figure, const std::string& text) {
    const bool first = x.shown.empty(); x.shown = text; Json list; std::string e; if (!Json::Parse(text, list, e) || list.type != Json::Array) return;
    GameObject* body = nullptr; const std::function<void(GameObject&)> find = [&](GameObject& g) { if (!body && !g.destroyed && BonesOf(g)) body = &g; for (auto& c : g.children) if (!body) find(*c); }; find(figure); if (!body) return;
    auto name = [](const Json& j) { auto* n = j.Find("name"); return n ? n->StringOr("") : std::string(); }; auto bone = [](const Json& j) { auto* b = j.Find("bone"); return std::clamp((int)(b ? b->FloatOr(0) : 0), 0, Human::Count - 1); };
    if (first) {            // the prefab has the same things: they stay as they are
        size_t same = 0, n = 0; for (auto& j : list.arr) { auto* o = n < x.held.size() ? s.Find(x.held[n]) : nullptr; auto *b = o && !o->destroyed ? o->Get<BoneAttachment>() : nullptr; auto *data = j.Find("object"), *other = j.Find("other"); n++; same += b && data && name(*data) == o->name && bone(j) == b->bone && (other ? other->StringOr("") : "") == b->other; }
        if (same == list.arr.size() && same == x.held.size()) return;
    }
    for (uint64_t id : x.held) if (auto* o = s.Find(id)) s.Destroy(*o); x.held.clear(); std::vector<GameObject*> theirs; for (auto& c : body->children) if (!c->destroyed && c->Get<BoneAttachment>()) theirs.push_back(c.get());
    for (auto& j : list.arr) {
        if (x.held.size() >= 16) break; auto *data = j.Find("object"), *home = j.Find("home"), *other = j.Find("other"); if (!data || data->type != Json::Object || !home || home->arr.size() != 20) continue; const int at = bone(j);
        bool taken = false; for (auto* o : theirs) taken |= o->Get<BoneAttachment>()->bone == at; if (taken) continue;        // a script of the project takes care of that hand
        Affine4 h; bool good = true; for (int i = 0; i < 20; i++) { const double v = home->arr[i].num; good &= std::fabs(v) < 1e5; if (i < 16) h.m[i % 4][i / 4] = (float)v; else h.t[i - 16] = (float)v; } if (!good) continue;
        Json looks = *data; OnlyLooks(looks); auto* o = s.Instantiate(looks, body); if (!o) continue; auto* b = o->Add<BoneAttachment>(); b->bone = at; b->other = other ? other->StringOr("") : ""; b->home = h; b->started = b->ready = true; x.held.push_back(o->id);
    }
}

// ---------------------------------------------------------------- scenes

void NetSession::Loaded(Scene& s) {                 // the scene on this machine was replaced
    loads = s.loads; shared.clear(); byObject.clear(); gone.clear(); clocks.clear(); told.clear(); holds.clear(); homes.clear(); holding.clear(); self = 0; placed = false; lastTouch = now; mySelf = {};
    if (IsHost()) { generation++; Writer w(SceneIs); w.I32(generation); w.Str(s.file); for (auto& p : peers) if (p.id) Out(p, w.b); }
    else if (asked >= 0 && s.file == wanted) { generation = asked; asked = -1; Writer w(Ready); w.I32(generation); All(w.b); }
}
void NetSession::Snapshot(Scene& s, Peer& p) {
    for (uint64_t id : gone) if (!(id >> 32)) { Writer w(Gone); w.I32(generation); w.U64(id); Out(p, w.b); }
    for (auto& [id, x] : shared) { if (id & kPlayer) continue; if (x.made && s.Find(x.object)) Out(p, Spawned(s, id)); else if (x.owner != 1) { Writer w(Owner); w.I32(generation); w.U64(id); w.I32(x.owner); Out(p, w.b); } }
    // Where everything is now, whoever moves it.
    std::map<int, std::vector<uint64_t>> by; for (auto& [id, x] : shared) if (x.owner != p.id) by[x.owner].push_back(id); by[1].push_back(kPlayer | 1);
    for (auto& [who, ids] : by) for (uint64_t id : ids) {
        const bool player = id & kPlayer; auto* o = id == (kPlayer | 1) ? s.Find(self) : ByNetId(s, id); if (!o) continue; Pose q = PoseOf(s, *o, player && who == 1); if (auto i = shared.find(id); i != shared.end() && who != 1 && !i->second.samples.empty()) q = i->second.samples.back().p;
        Writer w(States); w.U8(who); w.I32(generation); w.D(who == 1 ? now : clocks.count(who) ? now - clocks[who].offset : now); w.I32(1); w.U64(id); w.U8((q.active ? 1 : 0) | 2 | (player ? 4 : 0) | (q.solid ? 0 : 8)); w.V(q.pos); w.R(q.rot); w.V(q.scale); if (player) { w.V(q.lookPos); w.R(q.look); } Out(p, w.b);
        if (auto t = told.find(id); t != told.end() && !t->second.last.empty()) { Writer m(Moves); m.U8(who); m.I32(generation); m.U64(id); m.Str(t->second.last); Out(p, m.b); }
    }
    for (auto& [who, text] : holds) if (who != p.id) { Writer m(Holds); m.U8(who); m.I32(generation); m.Str(text); Out(p, m.b); }
}
bool NetSession::Redirect(Scene&, const std::string& scene) {      // only the host changes the scene, for everyone
    if (IsHost() || state != Running) return false; Writer w(AskScene); w.Str(scene); All(w.b); return true;
}

// ---------------------------------------------------------------- messages

void NetSession::Send(Scene& s, const std::string& name, const Json& args, int to) {
    const bool here = to == 0 || to == me; if (state == Running && to != me) { Writer w(Event); w.U8(me); w.U8(to); w.I32(generation); w.Str(name); w.Str(args.Dump()); if (IsHost() && to) { for (auto& p : peers) if (p.id == to && p.scene == generation) Out(p, w.b); } else All(w.b, 0, true); }
    if (here) { Json a = Json::MakeArray(); a.arr.push_back(me); for (auto& x : args.arr) a.arr.push_back(x); Scripts::Fire(s, "net/" + name, a); }
}
void NetSession::Set(Scene& s, const std::string& name, const Json& value) {
    if (auto i = values.find(name); (i == values.end() ? value.type == Json::Null : i->second.Dump() == value.Dump())) return; if (value.type == Json::Null) values.erase(name); else if (values.size() < 4096 || values.count(name)) values[name] = value;
    if (state == Running) { Writer w(Value); w.Str(name); w.Str(value.Dump()); All(w.b); } Json a = Json::MakeArray(); a.arr.push_back(value); Scripts::Fire(s, "value/" + name, a);
}
void NetSession::Drop(Scene& s, size_t n, std::string why) {        // (a copy: the text may belong to the link that goes away)
    const int id = peers[n].id; peers[n].link->Close(); peers.erase(peers.begin() + n); if (!id) return; auto who = Find(id); LOG_INFO("%s left%s%s", who ? who->name.c_str() : "A player", why.empty() ? "" : ": ", why.c_str());
    players.erase(std::remove_if(players.begin(), players.end(), [&](auto& p) { return p.id == id; }), players.end()); clocks.erase(id); holds.erase(id); Forget(s, kPlayer | (uint64_t)id, true);
    for (auto& [k, x] : shared) if (x.owner == id) { x.owner = 1; x.taken = now; x.samples.clear(); x.everSent = false; if (auto* o = s.Find(x.object)) if (auto* b = o->Get<Rigidbody>()) b->remote = false; Writer w(Owner); w.I32(generation); w.U64(k); w.I32(1); All(w.b, 0, true); }
    Writer w(Left); w.U8(id); All(w.b); Fire(s, "player_left", id);
}
void NetSession::Handle(Scene& s, Peer& from, const std::string& m) {
    if (m.empty()) return; receivedBytes += m.size(); from.heard = now; const Kind kind = (Kind)(uint8_t)m[0]; Reader r(m); auto bad = [&] { from.link->error = "it sent something that is not understood"; from.link->Close(); };
    if (IsHost() && !from.id) {                     // somebody new
        const std::string magic = r.Str(8); const int version = r.I32(); std::string name = CleanName(r.Str(256)); auto refuse = [&](const char* why) { Writer w(Refused); w.Str(why); Out(from, w.b); from.link->error = why; };
        if (kind != Hello || !r.ok || magic != "4DSpace") { bad(); return; } if (version != kVersion) { refuse("the games are not the same version"); return; }
        int id = 2; while (Find(id)) id++; if (id > kMaxPlayers) { refuse("the game is full"); return; } from.id = id; if (name.empty()) name = "Player " + std::to_string(id);
        Writer w(Welcome); w.U8(id); w.I32(generation); w.Str(s.file); w.I32((int)players.size()); for (auto& p : players) { w.U8(p.id); w.Str(p.name); } w.I32((int)values.size()); for (auto& [k, v] : values) { w.Str(k); w.Str(v.Dump()); } w.Str(name); Out(from, w.b);
        players.push_back({ id, name, 0 }); std::sort(players.begin(), players.end(), [](auto& a, auto& b) { return a.id < b.id; }); Writer j(Joined); j.U8(id); j.Str(name); All(j.b, id); LOG_INFO("%s joined", name.c_str()); Fire(s, "player_joined", id); return;
    }
    const bool relay = IsHost();
    switch (kind) {
    case Welcome: {
        if (relay || state != Joining) return bad(); me = r.U8(); asked = r.I32(); wanted = r.Str(256); int n = r.I32(); for (int i = 0; i < n && r.ok; i++) { const int id = r.U8(); const std::string name = CleanName(r.Str(256)); players.push_back({ id, name, 0 }); }
        n = r.I32(); for (int i = 0; i < n && r.ok; i++) { const std::string k = r.Str(256), v = r.Str(); Json j; std::string e; if (r.ok && Json::Parse(v, j, e)) values[k] = j; } myName = CleanName(r.Str(256)); if (!r.ok || me < 2 || me > kMaxPlayers || !Assets::SafeName(wanted)) return bad();
        players.push_back({ me, myName, 0 }); std::sort(players.begin(), players.end(), [](auto& a, auto& b) { return a.id < b.id; }); state = Running; s.nextScene = wanted; waiting = now; LOG_INFO("Joined as player %d", me); break;
    }
    case Refused: if (!relay) End(r.Str(256)); break;
    case Joined: { if (relay) return bad(); const int id = r.U8(); const std::string name = CleanName(r.Str(256)); if (!r.ok || Find(id)) return; players.push_back({ id, name, 0 }); std::sort(players.begin(), players.end(), [](auto& a, auto& b) { return a.id < b.id; }); Fire(s, "player_joined", id); break; }
    case Left: { if (relay) return bad(); const int id = r.U8(); players.erase(std::remove_if(players.begin(), players.end(), [&](auto& p) { return p.id == id; }), players.end()); clocks.erase(id); holds.erase(id); Forget(s, kPlayer | (uint64_t)id, true); Fire(s, "player_left", id); break; }
    case SceneIs: { if (relay) return bad(); const int g = r.I32(); const std::string n = r.Str(256); if (!r.ok || !Assets::SafeName(n)) return bad(); asked = g; wanted = n; waiting = now; s.nextScene = n; generation = -1; break; }
    case AskScene: { const std::string n = r.Str(256); if (relay && r.ok && Assets::SafeName(n)) s.LoadScene(n); break; }
    case Ready: { const int g = r.I32(); if (relay && g == generation) { from.scene = g; Snapshot(s, from); } break; }
    case Ping: { Writer w(Pong); w.D(r.D()); if (!relay) { const int n = r.U8(); for (int i = 0; i < n && r.ok; i++) { const int id = r.U8(); const float p = r.F(); for (auto& x : players) if (x.id == id) x.ping = p; } } Out(from, w.b); break; }
    case Pong: { const double t = r.D(); if (relay && r.ok) for (auto& p : players) if (p.id == from.id) p.ping = (float)std::clamp(now - t, 0.0, 10.0); break; }
    case Value: { const std::string k = r.Str(256), v = r.Str(1 << 17); Json j; std::string e; if (!r.ok || !GoodName(k) || !Json::Parse(v, j, e)) return bad(); auto old = values.find(k); const bool same = old == values.end() ? j.type == Json::Null : old->second.Dump() == j.Dump(); if (j.type == Json::Null) values.erase(k); else if (values.size() < 4096 || values.count(k)) values[k] = j; if (relay) All(m, 0);      // the sender too: the host's order counts
        if (same) break; Json a = Json::MakeArray(); a.arr.push_back(j); Scripts::Fire(s, "value/" + k, a); break; }
    case Event: {
        const int who = relay ? from.id : (uint8_t)r.U8(); if (relay) r.U8(); const int to = r.U8(), g = r.I32(); const std::string n = r.Str(256), text = r.Str(1 << 17); Json j; std::string e; if (!r.ok || !Json::Parse(text, j, e) || j.type != Json::Array) return bad(); if (g != generation) return;
        if (relay) { std::string copy = m; copy[1] = (char)from.id; if (to == 0) All(copy, from.id, true); else if (to != 1) { for (auto& p : peers) if (p.id == to && p.scene == generation) Out(p, copy); return; } }
        Json a = Json::MakeArray(); a.arr.push_back(who); for (auto& x : j.arr) a.arr.push_back(x); Scripts::Fire(s, "net/" + n, a); break;
    }
    case Spawn: {
        const int g = r.I32(); const uint64_t id = r.U64(); int owner = r.I32(); Pose p; p.pos = r.V(); p.rot = r.R(); const std::string json = r.Str(1 << 20); if (!r.ok) return bad(); if (g != generation) return; if (relay && ((id >> 32) != (uint64_t)from.id || owner != from.id)) return bad(); if ((id & kPlayer) || !(id >> 32)) return bad();
        if (auto* o = Receive(s, id, owner, json)) { o->SetWorldPosition(p.pos); o->SetWorldRotation(p.rot); if (auto* b = o->Get<Rigidbody>()) b->remote = true; if (relay) All(m, from.id, true); } break;
    }
    case Gone: { const int g = r.I32(); const uint64_t id = r.U64(); if (!r.ok || (id & kPlayer)) return bad(); if (g != generation || !shared.count(id)) return; Forget(s, id, true); gone.insert(id); if (relay) All(m, from.id, true); break; }
    case Owner: {
        const int g = r.I32(); const uint64_t id = r.U64(); int owner = r.I32(); if (!r.ok || (id & kPlayer)) return bad(); if (relay) owner = from.id; if (g != generation) return; auto i = shared.find(id); if (i == shared.end()) return; auto& x = i->second;
        if (relay && x.owner != owner && now - x.taken < 0.4) { Writer w(Owner); w.I32(generation); w.U64(id); w.I32(x.owner); Out(from, w.b); return; }     // too late: another player was first
        if (x.owner != owner) { x.owner = owner; x.taken = now; x.everSent = false; x.samples.clear(); if (auto* o = s.Find(x.object)) { x.samples.push_back({ -1e9, PoseOf(s, *o, false) }); if (auto* b = o->Get<Rigidbody>()) { b->remote = owner != me; b->velocity = {}; b->angular = {}; } } } if (relay) { Writer w(Owner); w.I32(generation); w.U64(id); w.I32(owner); All(w.b, from.id, true); } break;
    }
    case States: {
        int who = r.U8(); if (relay) who = from.id; const int g = r.I32(); const double t = r.D(); const int n = r.I32(); if (!r.ok || n < 0 || n > (int)kMostShared + 1) return bad(); if (g != generation || who == me) return;
        auto& c = clocks[who]; const double offset = now - t; c.Heard(offset, now);
        for (int i = 0; i < n; i++) {
            const uint64_t id = r.U64(); const int flags = r.U8(); Pose p; p.active = flags & 1; p.solid = !(flags & 8); p.pos = r.V(); p.rot = r.R(); if (flags & 2) p.scale = r.V(); if (flags & 4) { p.lookPos = r.V(); p.look = r.R(); } if (!r.ok) return bad();
            if ((id & kPlayer) && id != (kPlayer | (uint64_t)who)) return bad(); auto f = shared.find(id); if (f == shared.end()) { if (!(id & kPlayer) || !Find(who) || !placed) continue; Avatar(s, who); f = shared.find(id); } auto& x = f->second; if (x.owner != who) continue;
            if (!(flags & 2) && !x.samples.empty()) p.scale = x.samples.back().p.scale; else if (!(flags & 2)) if (auto* o = s.Find(x.object)) p.scale = o->transform.scale;
            if (!x.samples.empty() && t - x.samples.back().time > 3 * kRate) { Sample still = x.samples.back(); still.time = t - kRate; x.samples.push_back(still); }      // it stood still in between
            if (x.samples.empty() || t > x.samples.back().time) x.samples.push_back({ t, p }); if (x.samples.size() > 100) x.samples.pop_front();
        }
        if (relay) { std::string copy = m; copy[1] = (char)who; All(copy, from.id, true); } break;
    }
    case Moves: {
        int who = r.U8(); if (relay) who = from.id; const int g = r.I32(); const uint64_t id = r.U64(); const std::string t = r.Str(1 << 14); if (!r.ok || ((id & kPlayer) && id != (kPlayer | (uint64_t)who))) return bad(); if (g != generation || who == me || !Find(who)) return;
        if (!(id & kPlayer)) if (auto i = shared.find(id); i == shared.end() || i->second.owner != who) return; auto& x = told[id]; x.last = t; x.next.push_back({ now + delay, t }); if (x.next.size() > 16) x.next.pop_front(); if (relay) { std::string copy = m; copy[1] = (char)who; All(copy, from.id, true); } break;
    }
    case Holds: {
        int who = r.U8(); if (relay) who = from.id; const int g = r.I32(); const std::string t = r.Str(1 << 17); if (!r.ok) return bad(); if (g != generation || who == me || !Find(who)) return;
        holds[who] = t; if (relay) { std::string copy = m; copy[1] = (char)who; All(copy, from.id, true); } break;
    }
    default: bad();
    }
}

// ---------------------------------------------------------------- every frame

void NetSession::Begin(Scene& s, float dt) {
    if (state == Ended) { Release(s); return; } now += dt; if (loads < 0 && IsHost()) { loads = s.loads; generation = 1; } if (loads != s.loads) { if (loads < 0) loads = s.loads; else Loaded(s); }
    while (door) { auto l = door->Accept(); if (!l) break; if (peers.size() < 32) Add(std::move(l)); }
    for (size_t i = 0; i < peers.size();) {
        auto& p = peers[i]; const auto was = p.link->Poll(); if (!IsHost() && was == NetLink::Open && p.scene < 0) { p.scene = 0; Writer w(Hello); w.Str("4DSpace"); w.I32(kVersion); w.Str(myName); Out(p, w.b); }
        std::string m; while (state != Ended && p.link->Receive(m)) Handle(s, p, m); if (state == Ended) return; auto then = p.link->Poll();
        if (then == NetLink::Open && now - p.heard > (p.id || !IsHost() ? 15 : 5) && !(!IsHost() && state == Joining && now < 15)) { p.link->error = "no answer for a long time"; p.link->Close(); then = NetLink::Closed; }
        if (then == NetLink::Closed) { if (!IsHost()) { const bool joined = state == Running; End(p.link->error.empty() ? "the host has left" : p.link->error); LOG_WARN("%s: %s", joined ? "The game with others ended" : "Could not join", error.c_str()); Release(s); return; } Drop(s, i, p.link->error); continue; }
        if (IsHost() && p.id && now - p.pinged > 1) { p.pinged = now; Writer w(Ping); w.D(now); w.U8((int)players.size()); for (auto& x : players) { w.U8(x.id); w.F(x.ping); } Out(p, w.b); }
        i++;
    }
    if (state == Running && asked >= 0 && now - waiting > 5) { End("this game has no scene named '" + wanted + "'"); LOG_ERROR("Could not follow the host: %s", error.c_str()); return; }
    if (state == Running && !placed && (IsHost() || generation > 0)) Place(s);
}
void NetSession::Release(Scene& s) {        // alone again: this machine moves everything
    for (auto& x : shared) if (auto* o = s.Find(x.second.object)) { if (x.first & kPlayer) s.Destroy(*o); else { if (x.second.led) if (auto* a = Figure(*o)) a->run.led = false; if (auto* b = o->Get<Rigidbody>()) b->remote = false; } } shared.clear(); byObject.clear(); told.clear(); peers.clear(); if (players.size() > 1) players.resize(1);
}
void NetSession::Apply(Scene& s) {
    const GameObject* eye = s.MainCamera(); if (!eye) eye = s.Find(self); const float eyeW = eye ? eye->WorldPosition().w : 0;
    std::vector<uint64_t> lost; for (auto& [id, x] : shared) {
        auto* o = s.Find(x.object); if (!o || o->destroyed) { if (id & kPlayer) lost.push_back(id); continue; } auto* b = o->Get<Rigidbody>(); const bool mine = x.owner == me; if (b) b->remote = !mine; if (mine) { if (x.led) { x.led = false; if (auto* a = Figure(*o)) a->run.led = false; } continue; }
        if (auto t = told.find(id); t != told.end()) for (auto& next = t->second.next; !next.empty() && next.front().first <= now; next.pop_front()) if (auto* a = Figure(*o)) { a->Follow(next.front().second); x.led = true; }
        Pose p; auto c = clocks.find(x.owner); if (b) { b->velocity = {}; b->angular = {}; } if (!At(x, now - (c == clocks.end() ? 0 : c->second.offset) - delay, p)) continue; o->active = p.active; o->SetWorldPosition(p.pos); o->SetWorldRotation(p.rot); o->transform.scale = p.scale;
        if (!(id & kPlayer)) continue; if (auto h = holds.find(x.owner); h != holds.end() && h->second != x.shown) Show(s, x, *o, h->second);
        // The start spot may say at which W this player is seen.
        if (auto* at = x.owner > 0 && x.owner <= (int)spots.size() ? s.Find(spots[x.owner - 1]) : nullptr) if (auto* spot = at->Get<StartSpot>()) { p.active &= spot->Shows(eyeW, p.pos.w, o->wholeFrom, o->wholeTo); o->whole = spot->seenBy != StartSpot::WhereItIs; o->active = p.active; }
        if (auto* k = o->Get<Collider>()) k->enabled = p.solid; for (auto& k : o->children) if (k->name == "Look") { k->SetWorldPosition(p.lookPos - p.look.Col(1) * 0.02f); k->SetWorldRotation(p.look); }
        auto* mine2 = s.Find(self); auto* look = mine2 ? mine2->Get<NetworkPlayer>() : nullptr; if (auto* who = Find(x.owner); who && p.active && (!look || look->showName)) s.labels.push_back({ p.lookPos + p.rot.Col(1) * 0.55f + Axis(3) * o->WholeShift(eyeW), who->name, Net::ColorOf(x.owner) });
    }
    for (uint64_t id : lost) Forget(s, id, false);
}
void NetSession::End(Scene& s, float) {
    if (state != Running || !placed) return; Register(s); Touches(s); Apply(s); Hold(s, false); if (players.size() < 2 || now - lastSend < kRate * 0.99) return; lastSend = now; Hold(s, true);
    Writer w(States); w.U8(me); w.I32(generation); w.D(now); const size_t at = w.b.size(); w.I32(0); int n = 0;
    auto put = [&](uint64_t id, const Pose& p, Shared& x, bool player) {
        if (x.everSent && p.active == x.sent.active && p.solid == x.sent.solid && Length(p.pos - x.sent.pos) < 0.001f && Same(p.rot, x.sent.rot) && Length(p.scale - x.sent.scale) < 0.0005f && (!player || (Length(p.lookPos - x.sent.lookPos) < 0.001f && Same(p.look, x.sent.look)))) return;
        const bool scale = !x.everSent || Length(p.scale - x.sent.scale) >= 0.0005f; w.U64(id); w.U8((p.active ? 1 : 0) | (scale ? 2 : 0) | (player ? 4 : 0) | (p.solid ? 0 : 8)); w.V(p.pos); w.R(p.rot); if (scale) w.V(p.scale); if (player) { w.V(p.lookPos); w.R(p.look); } x.sent = p; x.everSent = true; n++;
    };
    if (auto* p = s.Find(self); p && !p->destroyed) put(kPlayer | (uint64_t)me, PoseOf(s, *p, true), mySelf, true);
    for (auto& [id, x] : shared) if (x.owner == me && !(id & kPlayer)) if (auto* o = s.Find(x.object)) put(id, PoseOf(s, *o, false), x, false);
    if (n) { const int32_t count = n; memcpy(&w.b[at], &count, 4); All(w.b, 0, true); }
    auto tell = [&](uint64_t id, GameObject& o) { auto* a = Figure(o); if (!a) return; const std::string t = a->Told(); auto& x = told[id]; x.next.clear(); if (t.empty() || t == x.last) return; x.last = t; Writer m(Moves); m.U8(me); m.I32(generation); m.U64(id); m.Str(t); All(m.b, 0, true); };
    if (auto* p = s.Find(self); p && !p->destroyed) tell(kPlayer | (uint64_t)me, *p); for (auto& [id, x] : shared) if (x.owner == me && !(id & kPlayer)) if (auto* o = s.Find(x.object); o && !o->destroyed) tell(id, *o);
}

// For C++ scripts.
static bool Together(const Scene& s) { return s.net && s.net->state == NetSession::Running; }
bool Net::IsHost(const Scene& s) { return !Together(s) || s.net->IsHost(); }
int Net::Me(const Scene& s) { return Together(s) ? s.net->me : 1; }
bool Net::IsMine(const Scene& s, const GameObject& o) { return !Together(s) || s.net->Mine(o); }
int Net::Owner(const Scene& s, const GameObject& o) { const int w = Together(s) ? s.net->OwnerOf(o) : 0; return w ? w : Me(s); }
GameObject* Net::Player(const Scene& s, int id) { return Together(s) ? s.net->PlayerObject(const_cast<Scene&>(s), id) : id == 1 ? LocalPlayer(s) : nullptr; }
static bool GoodMessage(const std::string& name, const Json& j) { if (name.empty() || name.size() > 64) LOG_ERROR("Net: the name of a message or value has 1 to 64 letters"); else if (j.Dump().size() > 60000) LOG_ERROR("Net: '%s' is too much for one message", name.c_str()); else return true; return false; }
void Net::Send(Scene& s, const std::string& name, const Json& arguments, int to) {
    if (!GoodMessage(name, arguments)) return; Json a = arguments; if (a.type != Json::Array) { a = Json::MakeArray(); a.arr.push_back(arguments); }
    if (Together(s)) { const auto net = s.net; net->Send(s, name, a, to); } else if (to <= 1) { a.arr.insert(a.arr.begin(), Json(1)); Scripts::Fire(s, "net/" + name, a); }
}
void Net::On(Scene& s, const std::string& name, Component* who, std::function<void(int, const Json&)> call) {
    s.Hear("net/" + name, who, [call = std::move(call)](const Json& all) { Json a = all; int from = 1; if (!a.arr.empty()) { from = (int)a.arr[0].FloatOr(1); a.arr.erase(a.arr.begin()); } call(from, a); });
}
void Net::Set(Scene& s, const std::string& name, const Json& value) { if (!GoodMessage(name, value)) return; if (!s.net) s.net = NetSession::Host(""); const auto net = s.net; net->Set(s, name, value); }
Json Net::Get(const Scene& s, const std::string& name) { if (s.net) if (auto i = s.net->Values().find(name); i != s.net->Values().end()) return i->second; return Json(); }
void Net::OnChange(Scene& s, const std::string& name, Component* who, std::function<void(const Json&)> call) { s.Hear("value/" + name, who, [call = std::move(call)](const Json& a) { call(a.arr.empty() ? Json() : a.arr[0]); }); }
