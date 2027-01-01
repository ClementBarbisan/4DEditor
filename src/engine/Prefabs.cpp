#include "Prefabs.h"
#include "Assets.h"
#include "Log.h"
#include "Scene.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
namespace fs = std::filesystem;

namespace {
Json* Get(Json& j, const char* key) { for (auto& kv : j.obj) if (kv.first == key) return &kv.second; return nullptr; }
void Put(Json& j, const char* key, Json v) { if (auto* f = Get(j, key)) *f = std::move(v); else j.Set(key, std::move(v)); }
void Drop(Json& j, const char* key) { j.obj.erase(std::remove_if(j.obj.begin(), j.obj.end(), [&](auto& kv) { return kv.first == key; }), j.obj.end()); }
uint64_t Id(const Json& j, const char* key) { auto* f = j.Find(key); return f && f->num >= 1 ? (uint64_t)f->num : 0; }
std::string Text(const Json& j, const char* key) { auto* f = j.Find(key); return f ? f->StringOr("") : ""; }
std::string NameOf(const Json& j) { return Text(j, "prefab"); }
std::vector<Json>& Kids(Json& j) { auto* k = Get(j, "children"); if (!k) { j.Set("children", Json::MakeArray()); k = Get(j, "children"); } return k->arr; }
const std::vector<Json>& Kids(const Json& j) { static const std::vector<Json> none; auto* k = j.Find("children"); return k ? k->arr : none; }

bool Same(const Json& a, const Json& b, bool angles = false) {
    if (a.type != b.type) return false; if (a.arr.size() != b.arr.size() || a.obj.size() != b.obj.size()) return false;
    if (a.type == Json::Number) return std::fabs(a.num - b.num) <= (angles ? 0.02 : 1e-5 * std::max({ 1.0, std::fabs(a.num), std::fabs(b.num) })); if (a.type == Json::Bool) return a.num == b.num; if (a.type == Json::String) return a.str == b.str;
    for (size_t i = 0; i < a.arr.size(); i++) if (!Same(a.arr[i], b.arr[i], angles)) return false; for (auto& kv : a.obj) { auto* o = b.Find(kv.first.c_str()); if (!o || !Same(kv.second, *o)) return false; } return true;
}

// Fields of an object that follow the prefab. The topmost one has its own name and place.
const char* const kFields[] = { "name", "tag", "active", "position", "rotation", "scale", "seenWhole" };
bool Follows(const char* field, bool top) { return !top || (strcmp(field, "name") && strcmp(field, "position") && strcmp(field, "rotation")); }
bool SameField(const char* f, const Json* a, const Json* b) { return a && b ? Same(*a, *b, !strcmp(f, "rotation")) : a == b; }

// Components go by type, a second one of a kind is "Collider 2".
using Named = std::vector<std::pair<std::string, const Json*>>;
Named Components(const Json& o) { Named r; std::map<std::string, int> n; if (auto* c = o.Find("components")) for (auto& x : c->arr) { const std::string t = Text(x, "type"); const int i = ++n[t]; r.push_back({ i > 1 ? t + " " + std::to_string(i) : t, &x }); } return r; }
const Json* Of(const Named& n, const std::string& name) { for (auto& x : n) if (x.first == name) return x.second; return nullptr; }
// The values of a script are a list of names and values.
const Json* ValueOf(const Json& list, const std::string& name) { for (auto& x : list.arr) if (Text(x, "name") == name) return x.Find("value"); return nullptr; }

void DifferentFields(const std::string& at, const Json& mine, const Json& theirs, std::vector<std::string>& out) {
    for (auto& [k, v] : mine.obj) {
        if (k == "type") continue; auto* o = theirs.Find(k.c_str());
        if (k == "Properties" && o) { for (auto& x : v.arr) { const std::string n = Text(x, "name"); auto *a = x.Find("value"), *b = ValueOf(*o, n); if (a && (!b || !Same(*a, *b))) out.push_back(at + "/" + n); } continue; }
        if (!o || !Same(v, *o)) out.push_back(at + "/" + k);
    }
}
std::set<std::string> Marks(const Json& o, const char* key = "changed") { std::set<std::string> r; if (auto* c = o.Find(key)) for (auto& x : c->arr) r.insert(x.type == Json::Number ? std::to_string((uint64_t)x.num) : x.str); return r; }

void EachPart(const Json& o, const std::function<void(const Json&)>& f) { f(o); for (auto& c : Kids(o)) if (NameOf(c).empty() || Id(c, "part")) EachPart(c, f); }      // a prefab with other ones inside it counts as one thing
const Json* PartOf(const Json& top, uint64_t id) { const Json* r = nullptr; EachPart(top, [&](const Json& o) { if (!r && Id(o, "id") == id) r = &o; }); return r; }

// References inside a prefab use its own ids. While the objects of a copy are put together they are written as "p12"; Resolve then finds the object of the copy.
Json Waiting(const Json& o) { Json r = Json::MakeObject(); if (auto* c = o.Find("components")) r.Set("components", *c); References::Each(r, false, [](Json& ref) { if (References::Id(ref)) ref = Json("p" + ref.str); }); return r; }

// The objects of a copy: everything below its top, except copies of other prefabs that were added.
template <class J> void EachOf(J& top, const std::function<void(J&, bool)>& f) { std::function<void(J&, bool)> go = [&](J& o, bool first) { if (!first && !NameOf(o).empty()) return; f(o, first); for (auto& c : Kids(o)) go(c, false); }; go(top, true); }
void Copies(Json& j, const std::function<void(Json&)>& f) { if (auto* o = Get(j, "objects")) { for (auto& x : o->arr) Copies(x, f); return; } if (!NameOf(j).empty()) f(j); for (auto& c : Kids(j)) Copies(c, f); }

std::map<uint64_t, uint64_t> PartsOf(Json& top, const Json& p, bool back) {       // which part each object of the copy is, or the other way round
    std::map<uint64_t, uint64_t> r; std::set<uint64_t> seen; EachOf<Json>(top, [&](Json& o, bool first) { uint64_t part = Id(o, "part"); if (first && !PartOf(p, part)) part = Id(p, "id"); if (part && seen.insert(part).second) { if (back) r[part] = Id(o, "id"); else r[Id(o, "id")] = part; } }); return r;
}
void Resolve(Json& top, const Json& p) {
    if (!References::Any(top)) return; const auto ids = PartsOf(top, p, true);
    EachOf<Json>(top, [&](Json& o, bool) { References::Each(o, false, [&](Json& ref) { if (ref.str.compare(0, 1, "p")) return; auto i = ids.find(strtoull(ref.str.c_str() + 1, nullptr, 10)); ref = Json(i == ids.end() ? "" : std::to_string(i->second)); }); });
}

void MarkCopy(Json& top) {
    const Json* p = Prefabs::Find(NameOf(top)); if (!p) return; std::set<uint64_t> seen; const bool refs = References::Any(top); const auto parts = refs ? PartsOf(top, *p, false) : std::map<uint64_t, uint64_t>();
    EachOf<Json>(top, [&](Json& o, bool first) {
        const uint64_t part = Id(o, "part"); const Json* t = part ? PartOf(*p, part) : nullptr; if (t && !seen.insert(part).second) t = nullptr;
        if (!t) { if (part && !first) { Drop(o, "part"); Drop(o, "changed"); } if (!first) return; t = p; }      // copied inside the copy, or no longer in the prefab: an object of its own
        std::vector<std::string> d; for (const char* f : kFields) if (Follows(f, first) && !SameField(f, o.Find(f), t->Find(f))) d.push_back(f);
        Json own; if (refs) { own = Json::MakeObject(); if (auto* c = o.Find("components")) own.Set("components", *c); References::Each(own, false, [&](Json& ref) { if (const uint64_t id = References::Id(ref)) { auto i = parts.find(id); ref = Json(i == parts.end() ? "outside " + ref.str : std::to_string(i->second)); } }); }
        const Named mine = Components(refs ? own : o), theirs = Components(*t); for (auto& [n, c] : mine) { if (auto* x = Of(theirs, n)) DifferentFields(n, *c, *x, d); else d.push_back("+" + n); } for (auto& [n, c] : theirs) if (!Of(mine, n)) d.push_back("-" + n);
        Json list = Json::MakeArray(); for (auto& x : d) list.arr.push_back(x); Drop(o, "changed"); o.Set("changed", std::move(list));
    });
    Json without = Json::MakeArray(); EachPart(*p, [&](const Json& o) { if (&o != p && !seen.count(Id(o, "id"))) without.arr.push_back((double)Id(o, "id")); }); Drop(top, "without"); top.Set("without", std::move(without));
}

uint64_t Highest(const Json& j) { uint64_t r = Id(j, "id"); if (auto* o = j.Find("objects")) for (auto& x : o->arr) r = std::max(r, Highest(x)); for (auto& c : Kids(j)) r = std::max(r, Highest(c)); return r; }
Json Clone(const Json& o, uint64_t& next, const std::set<std::string>& without) {     // of a part, for a copy that does not have it yet
    Json r = o; Drop(r, "prefab"); Drop(r, "changed"); Drop(r, "without"); Put(r, "part", (double)Id(o, "id")); Put(r, "id", (double)++next); r.Set("changed", Json::MakeArray()); References::Each(r, false, [](Json& ref) { if (References::Id(ref)) ref = Json("p" + ref.str); });
    auto& kids = Kids(r); kids.clear(); for (auto& c : Kids(o)) if (!without.count(std::to_string(Id(c, "id")))) kids.push_back(Clone(c, next, without)); return r;
}
void SyncCopy(Json& top, uint64_t& next) {
    const Json* p = Prefabs::Find(NameOf(top)); if (!p || !top.Find("changed")) return; const auto without = Marks(top, "without"); std::set<uint64_t> here;       // unmarked: nobody knows what was meant, so it stays
    EachOf<Json>(top, [&](Json& o, bool first) {
        const uint64_t part = Id(o, "part"); const Json* t = part ? PartOf(*p, part) : nullptr; if (first && !t) { t = p; Put(o, "part", (double)Id(*p, "id")); } if (!t || !here.insert(Id(*t, "id")).second) return; const auto mine = Marks(o);
        for (const char* f : kFields) if (Follows(f, first) && !mine.count(f)) { if (auto* v = t->Find(f)) { if (!SameField(f, o.Find(f), v)) Put(o, f, *v); } else Drop(o, f); }
        const Json from = Waiting(*t); const Named own = Components(o), theirs = Components(from); Json list = Json::MakeArray();
        for (auto& [n, c] : theirs) {
            if (mine.count("-" + n)) continue; const Json* x = Of(own, n); if (!x) { list.arr.push_back(*c); continue; } Json m = *c;      // the prefab's, with what is different here
            for (auto& [k, v] : x->obj) { if (k == "Properties") { if (auto* to = Get(m, "Properties")) for (auto& q : v.arr) { const std::string name = Text(q, "name"); if (!mine.count(n + "/" + name)) continue; bool found = false; for (auto& y : to->arr) if (Text(y, "name") == name) { y = q; found = true; } if (!found) to->arr.push_back(q); } } else if (mine.count(n + "/" + k)) Put(m, k.c_str(), v); }
            list.arr.push_back(std::move(m));
        }
        for (auto& [n, c] : own) if (mine.count("+" + n) || (mine.count("-" + n) == 0 && !Of(theirs, n) && std::any_of(mine.begin(), mine.end(), [&, name = n](auto& m) { return m.rfind(name + "/", 0) == 0; }))) list.arr.push_back(*c);        // added here, or gone from the prefab but changed here
        if (auto* old = Get(o, "components"); !old || !Same(*old, list)) Put(o, "components", std::move(list));
    });
    // Parts that the prefab lost go, unless something was added or changed here. New ones come.
    std::function<bool(const Json&)> touched = [&](const Json& o) { if (!Id(o, "part") || !NameOf(o).empty() || !Marks(o).empty()) return true; for (auto& c : Kids(o)) if (touched(c)) return true; return false; };
    std::function<void(Json&, bool)> prune = [&](Json& o, bool first) {
        if (!first && !NameOf(o).empty()) return; auto& k = Kids(o); k.erase(std::remove_if(k.begin(), k.end(), [&](const Json& c) { const uint64_t part = Id(c, "part"); return part && NameOf(c).empty() && !PartOf(*p, part) && !touched(c); }), k.end());
        for (auto& c : k) { const uint64_t part = Id(c, "part"); if (part && NameOf(c).empty() && !PartOf(*p, part)) { Drop(c, "part"); Drop(c, "changed"); } prune(c, false); }
    }; prune(top, true);
    EachOf<Json>(top, [&](Json& o, bool) { const Json* t = PartOf(*p, Id(o, "part")); if (t) for (auto& c : Kids(*t)) if (const uint64_t id = Id(c, "id"); !here.count(id) && !without.count(std::to_string(id))) { Kids(o).push_back(Clone(c, next, without)); EachPart(c, [&](const Json& q) { here.insert(Id(q, "id")); }); } });
    Resolve(top, *p);
}

std::map<std::string, Json> s_known;
std::string FileOf(const std::string& n) { return Assets::Root() + "/prefabs/" + n + ".prefab4d"; }
// As the editor writes it today: with every field, and an id for each object.
bool Complete(Json& j) {
    std::set<uint64_t> ids; bool good = true; uint64_t next = Highest(j); std::map<uint64_t, Json> notes; std::function<void(Json&)> number = [&](Json& o) { uint64_t id = Id(o, "id"); if (!id || !ids.insert(id).second) { Put(o, "id", (double)(id = ++next)); ids.insert(id); good = false; } Json n = Json::MakeObject(); for (const char* k : { "changed", "without" }) if (auto* f = o.Find(k)) n.Set(k, *f); if (!n.obj.empty()) notes[id] = n; for (auto& c : Kids(o)) number(c); }; number(j);
    Json scene = Json::MakeObject(), list = Json::MakeArray(); list.arr.push_back(j); scene.Set("objects", std::move(list)); Scene s; s.Load(scene); if (s.roots.empty()) return false; j = Scene::SaveObject(*s.roots[0]);
    std::function<void(Json&)> back = [&](Json& o) { if (auto i = notes.find(Id(o, "id")); i != notes.end()) for (auto& [k, v] : i->second.obj) o.Set(k, v); for (auto& c : Kids(o)) back(c); }; back(j); return true;       // what a scene does not keep
}
bool Save(const std::string& name, const Json& j, std::string& error) { std::error_code ec; const fs::path part = fs::u8path(FileOf(name) + ".tmp"); fs::create_directories(part.parent_path(), ec); if (WriteTextFile(part.u8string(), j.Dump())) { fs::rename(part, fs::u8path(FileOf(name)), ec); if (!ec) return true; } fs::remove(part, ec); error = "Could not write " + FileOf(name); return false; }
}

const Json* Prefabs::Find(const std::string& name) {
    if (name.empty() || !Assets::SafeName(name)) return nullptr; if (auto i = s_known.find(name); i != s_known.end()) return i->second.type == Json::Object ? &i->second : nullptr;
    std::string text, error; Json j; Json& r = s_known[name]; if (ReadTextFile(FileOf(name), text) && Json::Parse(text, j, error) && j.type == Json::Object && Complete(j)) r = std::move(j); return r.type == Json::Object ? &r : nullptr;
}
void Prefabs::Forget() { s_known.clear(); }
std::vector<std::string> Prefabs::List() { std::vector<std::string> r; std::error_code ec; const fs::path base = fs::u8path(Assets::Root() + "/prefabs"); for (fs::recursive_directory_iterator it(base, ec), end; !ec && it != end; it.increment(ec)) if (it->path().extension() == ".prefab4d") r.push_back(it->path().lexically_relative(base).replace_extension().generic_u8string()); std::sort(r.begin(), r.end()); return r; }

void Prefabs::Link(Json& object, const std::string& name) {
    std::function<void(Json&)> go = [&](Json& o) { Put(o, "part", (double)Id(o, "id")); Drop(o, "prefab"); Drop(o, "without"); Drop(o, "changed"); o.Set("changed", Json::MakeArray()); for (auto& c : Kids(o)) go(c); }; go(object); Put(object, "prefab", name); object.Set("without", Json::MakeArray());
}
void Prefabs::Unpack(Json& object, bool completely) {
    const Json* known = Find(NameOf(object)); const Json file = known && !completely ? *known : Json();
    std::function<void(Json&, bool, bool)> go = [&](Json& o, bool top, bool inside) {      // inside: below a copy that is a part of the prefab
        if (!top && !completely && !NameOf(o).empty()) return;           // was added here, and is a copy already
        const uint64_t part = Id(o, "part"); const Json* t = !top && part ? PartOf(file, part) : nullptr; for (const char* k : { "part", "prefab", "changed", "without" }) Drop(o, k);
        if (t) { const std::string name = NameOf(*t); inside |= !name.empty(); if (inside && Id(*t, "part")) o.Set("part", (double)Id(*t, "part")); if (!name.empty()) o.Set("prefab", name); } for (auto& c : Kids(o)) go(c, false, inside);
    };
    go(object, true, false); Mark(object);
}
void Prefabs::Mark(Json& j) { Copies(j, MarkCopy); }
bool Prefabs::Sync(Json& j) { int n = 0; Copies(j, [&](Json&) { n++; }); if (!n) return false; const std::string before = j.Dump(); uint64_t next = Highest(j); Copies(j, [&](Json& o) { SyncCopy(o, next); }); return j.Dump() != before; }

std::vector<Prefabs::Change> Prefabs::Changes(const Json& top) {
    std::vector<Change> r; const Json* p = Find(NameOf(top));
    std::function<void(const Json&, bool)> look = [&](const Json& o, bool first) {
        const uint64_t part = Id(o, "part"); const std::string n = Text(o, "name"); if (!first && (!part || !NameOf(o).empty())) { r.push_back({ Id(o, "id"), n, "+object" }); return; }       // with everything below it
        if (auto* c = o.Find("changed")) for (auto& x : c->arr) r.push_back({ part, n, x.str }); for (auto& c : Kids(o)) look(c, false); }; look(top, true);
    if (auto* w = top.Find("without"); w && p) {
        std::set<uint64_t> below; for (auto& x : w->arr) if (auto* o = PartOf(*p, (uint64_t)x.num)) EachPart(*o, [&](const Json& q) { if (&q != o) below.insert(Id(q, "id")); });
        for (auto& x : w->arr) if (auto* o = PartOf(*p, (uint64_t)x.num); o && !below.count((uint64_t)x.num)) r.push_back({ (uint64_t)x.num, Text(*o, "name"), "-object" });
    }
    return r;
}
void Prefabs::Revert(Json& top, const Change* only) {
    if (!Find(NameOf(top))) return;
    if (!only || only->what == "+object") { std::function<void(Json&)> go = [&](Json& o) { auto& k = Kids(o); k.erase(std::remove_if(k.begin(), k.end(), [&](const Json& c) { return (!Id(c, "part") || !NameOf(c).empty()) && (!only || Id(c, "id") == only->part); }), k.end()); for (auto& c : k) if (NameOf(c).empty()) go(c); }; go(top); }
    EachOf<Json>(top, [&](Json& o, bool) { if (auto* c = Get(o, "changed")) { if (!only) c->arr.clear(); else if (Id(o, "part") == only->part) c->arr.erase(std::remove_if(c->arr.begin(), c->arr.end(), [&](const Json& x) { return x.str == only->what; }), c->arr.end()); } });
    if (auto* w = Get(top, "without")) { if (!only) w->arr.clear(); else if (only->what == "-object") { std::set<uint64_t> back; if (auto* o = PartOf(*Find(NameOf(top)), only->part)) EachPart(*o, [&](const Json& q) { back.insert(Id(q, "id")); }); w->arr.erase(std::remove_if(w->arr.begin(), w->arr.end(), [&](const Json& x) { return back.count((uint64_t)x.num) > 0; }), w->arr.end()); } }
}

bool Prefabs::Contains(const std::string& outer, const std::string& name) {
    std::set<std::string> been; std::function<bool(const std::string&)> holds = [&](const std::string& q) { if (q == name) return true; if (!been.insert(q).second) return false; const Json* p = Find(q); bool r = false; std::function<void(const Json&)> look = [&](const Json& x) { if (!NameOf(x).empty()) r = r || holds(NameOf(x)); for (auto& y : Kids(x)) look(y); }; if (p) look(*p); return r; }; return holds(outer);
}
static bool HoldsItself(const Json& o, const std::string& name) { for (auto& c : Kids(o)) if ((!NameOf(c).empty() && Prefabs::Contains(NameOf(c), name)) || HoldsItself(c, name)) return true; return false; }
// Prefabs that contain this one, and those that contain them, follow.
static bool Pass(const std::string& name, std::string& error) {
    std::set<std::string> done{ name }; std::vector<std::string> todo{ name };
    while (!todo.empty()) { const std::string changed = todo.back(); todo.pop_back(); for (auto& n : Prefabs::List()) if (!done.count(n)) { const Json* p = Prefabs::Find(n); if (!p) continue; bool has = false; Json j = *p; Copies(j, [&](Json& o) { has |= NameOf(o) == changed; }); if (has && Prefabs::Sync(j)) { if (!Save(n, j, error)) return false; done.insert(n); todo.push_back(n); s_known.erase(n); } } }
    return true;
}
bool Prefabs::Replace(const std::string& name, Json contents, std::string& error) {
    if (!Assets::SafeName(name)) { error = "'" + name + "' cannot be the name of a prefab"; return false; } if (HoldsItself(contents, name)) { error = "The prefab '" + name + "' cannot contain itself"; return false; }
    if (auto* old = Find(name)) if (auto* f = old->Find("position")) Put(contents, "position", *f); for (const char* k : { "part", "prefab", "changed", "without" }) Drop(contents, k); Mark(contents); if (!Save(name, contents, error)) return false; Forget(); return Pass(name, error);
}
bool Prefabs::Write(const std::string& name, Json& copy, std::string& error) {
    if (!Assets::SafeName(name)) { error = "'" + name + "' cannot be the name of a prefab"; return false; } const Json* old = NameOf(copy) == name ? Find(name) : nullptr; Json before; if (old) before = *old; uint64_t next = old ? Highest(before) : 0;
    if (HoldsItself(copy, name)) { error = "The prefab '" + name + "' cannot contain itself"; return false; }
    Mark(copy); std::set<uint64_t> used; Json file; std::map<uint64_t, uint64_t> parts; bool outside = false;      // parts: which number each object has in the file
    std::function<Json(Json&, bool)> make = [&](Json& o, bool top) {       // gives new objects a number in the prefab, and writes it into the copy as well
        const std::string other = top ? "" : NameOf(o); uint64_t part = other.empty() ? Id(o, "part") : 0; if (!old || (part && (!PartOf(before, part) || used.count(part)))) part = 0; if (!part && top && old) part = Id(before, "id"); if (!part) part = ++next; used.insert(part); parts.emplace(Id(o, "id"), part);
        Json r = o; Kids(r).clear(); Drop(r, "part"); Drop(r, "prefab"); Drop(r, "changed"); Drop(r, "without"); Put(r, "id", (double)part);
        if (!other.empty()) { std::function<Json(Json&, bool)> keep = [&](Json& x, bool first) { Json y = x; Put(y, "id", (double)(first ? part : ++next)); parts.emplace(Id(x, "id"), Id(y, "id")); auto& k = Kids(y); k.clear(); for (auto& c : Kids(x)) k.push_back(keep(c, false)); Put(x, "part", Id(y, "id") + 0.0); return y; }; r = keep(o, true); Drop(o, "prefab"); Drop(o, "without"); std::function<void(Json&)> clear = [&](Json& x) { Drop(x, "prefab"); Put(x, "changed", Json::MakeArray()); for (auto& c : Kids(x)) clear(c); }; clear(o); return r; }
        if (const Json* t = old ? PartOf(before, part) : nullptr; t && !top) for (const char* k : { "part", "prefab", "changed", "without" }) if (auto* f = t->Find(k)) r.Set(k, *f);       // it is a copy of yet another prefab in there
        if (top && old) for (const char* k : { "name", "position", "rotation" }) if (auto* f = before.Find(k)) Put(r, k, *f);       // where this copy stands is its own affair
        Put(o, "part", (double)part); Put(o, "changed", Json::MakeArray()); for (auto& c : Kids(o)) Kids(r).push_back(make(c, false)); return r;
    };
    file = make(copy, true); References::Each(file, true, [&](Json& ref) { const uint64_t id = References::Id(ref); if (!id) return; auto i = parts.find(id); outside |= i == parts.end(); ref = Json(i == parts.end() ? "" : std::to_string(i->second)); });
    Put(copy, "prefab", name); Put(copy, "without", Json::MakeArray()); Mark(file); if (!Save(name, file, error)) return false; Forget();
    if (outside) { Mark(copy); LOG_INFO("The prefab '%s' has references to objects that are not part of it. They stay on this copy only.", name.c_str()); }
    return Pass(name, error);
}
bool Prefabs::Apply(Json& copy, const std::vector<Change>& only, std::string& error) {
    const std::string name = NameOf(copy); if (!Find(name)) { error = "The prefab '" + name + "' is missing"; return false; }
    // The prefab becomes like a copy that has nothing but these changes.
    Json some = copy; for (auto& c : Changes(copy)) if (std::none_of(only.begin(), only.end(), [&](const Change& x) { return x.part == c.part && x.what == c.what; })) Revert(some, &c);
    std::set<uint64_t> had; std::function<void(const Json&)> all = [&](const Json& o) { had.insert(Id(o, "id")); for (auto& c : Kids(o)) all(c); }; all(some); Sync(some); if (!Write(name, some, error)) return false;
    // Objects that went into the prefab are parts of it now, here as well.
    std::map<uint64_t, const Json*> now; std::function<void(const Json&)> list = [&](const Json& o) { if (had.count(Id(o, "id"))) now[Id(o, "id")] = &o; for (auto& c : Kids(o)) list(c); }; list(some);
    std::function<void(Json&, bool)> follow = [&](Json& o, bool first) {
        if (auto i = now.find(Id(o, "id")); i != now.end()) { if (!first && !NameOf(o).empty() && NameOf(*i->second).empty()) { const Json made = *i->second; o = made; return; } if (const uint64_t part = Id(*i->second, "part")) Put(o, "part", (double)part); }
        for (auto& c : Kids(o)) follow(c, false); }; follow(copy, true); Mark(copy); return true;
}
