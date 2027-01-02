#include "Rename.h"
#include "../engine/Assets.h"
#include "../engine/Json.h"
#include "../engine/Material.h"
#include "../engine/Mesh4D.h"
#include "../engine/Model.h"
#include "../engine/Scene.h"
#include "../engine/Script.h"
#include "../engine/Terrain.h"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>

namespace fs = std::filesystem;
namespace {
std::string Low(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
bool Same(const std::string& a, const std::string& b) { return Low(a) == Low(b); }           // as Windows sees file names
bool Below(const std::string& v, const std::string& folder) { return v.size() > folder.size() && v[folder.size()] == '/' && Same(v.substr(0, folder.size()), folder); }
std::string EndingOf(const std::string& p) { return Low(fs::u8path(p).extension().u8string()); }
Json* Get(Json& o, const char* key) { for (auto& [k, v] : o.obj) if (k == key) return &v; return nullptr; }
bool IsFile(const std::string& p) { std::error_code ec; return fs::exists(fs::u8path(p), ec); }

// Which folder of the project holds what, and how other files write the name.
struct Place { const char* folder; const char* ending; int kind; bool keep; };
const Place kPlaces[] = { { "scripts", ".lua", Rename::Script, true }, { "materials", ".mat4d", Rename::Material, false }, { "textures", "", Rename::Texture, true }, { "shaders", ".hlsl", Rename::Shader, false }, { "shaders", ".graph4d", Rename::Shader, false },
    { "models", ".model4d", Rename::Model, false }, { "sounds", ".wav", Rename::Sound, false }, { "animations", ".anim4d", Rename::Animation, false }, { "animations", ".states4d", Rename::States, false }, { "prefabs", ".prefab4d", Rename::Prefab, false }, { "terrains", ".terrain4d", Rename::Terrain, false } };

// Goes over the fields of a component and changes those that name the asset. Components describe their fields themselves, so this also works for those written in C++ for a project.
struct Names : Visitor {
    Rename& r; Json& j; int places = 0; bool shader = false, script = false;
    Names(Rename& r, Json& j) : r(r), j(j) {}
    void At(const char* n, int kind) { if (Json* f = Get(j, n); f && f->type == Json::String) places += r.Map(kind, f->str); }
    void Float(const char*, float&, float, float, float) override {}
    void Bool(const char*, bool&) override {}
    void Vector(const char*, Vec4&, float) override {}
    void Planes(const char*, Angles6&) override {}
    void Color(const char*, Vec4&) override {}
    void Enum(const char*, int&, const char* const*, int) override {}
    void Text(const char*, std::string&) override {}
    void MeshRef(const char* n, std::string&) override { At(n, Rename::Model); At(n, Rename::Terrain); }
    void SceneRef(const char* n, std::string&) override { At(n, Rename::Scene); }
    void ScriptRef(const char* n, std::string&) override { At(n, Rename::Script); script = true; shader = false; }
    void MaterialRef(const char* n, std::string&) override { At(n, Rename::Material); }
    void TextureRef(const char* n, std::string&) override { At(n, Rename::Texture); }
    void SoundRef(const char* n, std::string&) override { At(n, Rename::Sound); }
    void PrefabRef(const char* n, std::string&) override { At(n, Rename::Prefab); }
    void Linked(const char* n, RefBase&, const char*, RefBase::Finder) override { if (Json* f = Get(j, n); f && f->type == Json::Object) if (Json* p = Get(*f, "prefab"); p && p->type == Json::String) places += r.Map(Rename::Prefab, p->str); }
    void StatesRef(const char* n, std::string&) override { At(n, Rename::States); }
    void ShaderRef(const char* n, std::string&, bool) override { At(n, Rename::Shader); shader = true; script = false; }
    void ClipRef(const char* n, std::string&, bool model) override { if (!model) At(n, Rename::Animation); else if (Json* f = Get(j, n); f && f->type == Json::String) places += r.MapClip(f->str); }
    void Properties(std::vector<ScriptProperty>&) override {
        Json* a = Get(j, "Properties"); if (!a) return;
        const Json* file = script ? Get(j, "Script") : nullptr; const std::vector<ScriptProperty> declared = file && file->type == Json::String ? Scripts::Inspect(file->str).properties : std::vector<ScriptProperty>();
        for (auto& p : a->arr) {
            Json *v = Get(p, "value"), *n = Get(p, "name"); if (!v || v->type != Json::String) continue; if (shader) { places += r.Map(Rename::Texture, v->str); continue; }
            if (!script) continue; if (n && std::any_of(declared.begin(), declared.end(), [&](auto& d) { return d.type == ScriptProperty::Prefab && d.name == n->str; })) { places += r.Map(Rename::Prefab, v->str); continue; }
            std::string copy = v->str; bool hit = r.MapClip(copy); for (int k : r.kinds) hit |= r.Map(k, copy); if (!hit) continue;
            const std::string note = "\"" + v->str + "\" in the value '" + (n ? n->str : "") + "' of a script"; if (std::find(r.notes.begin(), r.notes.end(), note) == r.notes.end()) r.notes.push_back(note);
        }
    }
};

// Whether the quoted text at `at` is probably something else, such as the name of an object.
bool Unlikely(const std::string& line, size_t at) {
    const std::string b = Low(line.substr(at > 22 ? at - 22 : 0, std::min<size_t>(at, 22))); for (const char* w : { "find", "event(", "has(", "log(", "print(", "name", "==", "~=", "hud(", "input.", "bone(", "net." }) if (b.find(w) != std::string::npos) return true; return false;
}
}

// ---------------------------------------------------------------- names

bool Rename::Map(int kind, std::string& v) const {
    if (v.empty() || std::find(kinds.begin(), kinds.end(), kind) == kinds.end()) return false; std::string rest;
    if (kind == Terrain) { if (!Terrains::Is(v)) return false; std::string n = Terrains::NameOf(v); const bool hit = folder ? Below(n, from) : Same(n, from); if (hit) v = Terrains::MeshOf(folder ? to + n.substr(from.size()) : to); return hit; }
    if (kind == Model) if (const size_t at = v.find('#'); at != std::string::npos) { rest = v.substr(at); v.resize(at); }       // "Car#2" is a part of the model Car
    const bool hit = folder ? Below(v, from) : Same(v, from); if (hit) v = folder ? to + v.substr(from.size()) : to; v += rest; return hit;
}
bool Rename::MapClip(std::string& v) const { if (std::find(kinds.begin(), kinds.end(), (int)Model) == kinds.end() || !Below(v, from) || Same(from, "Humanoid")) return false; v = to + v.substr(from.size()); return true; }
std::string Rename::MapPath(const std::string& p) const { return Same(p, path) ? newPath : folder && Below(p, path) ? newPath + p.substr(path.size()) : p; }

// ---------------------------------------------------------------- files that refer to it

int Rename::Patch(Json& o) {
    int n = 0; if (Json* p = Get(o, "prefab"); p && p->type == Json::String) n += Map(Prefab, p->str);
    if (Json* list = Get(o, "components")) for (auto& c : list->arr) {
        Json* t = Get(c, "type"); if (!t) continue; auto made = CreateComponent(t->str); if (!made) { n += std::find(kinds.begin(), kinds.end(), (int)Cpp) != kinds.end() && Same(t->str, from); continue; } const Json before = c; ReadFields(before, [&](Visitor& v) { made->Reflect(v); }); if (Same(t->str, from) && std::find(kinds.begin(), kinds.end(), (int)Cpp) != kinds.end()) n++; Names names(*this, c); made->Reflect(names); n += names.places;
    }
    for (const char* k : { "objects", "children" }) if (Json* list = Get(o, k)) for (auto& c : list->arr) n += Patch(c); return n;
}
std::string Rename::PatchScene(const std::string& text, bool itself) {
    Json j; std::string e; if (!Json::Parse(text, j, e)) return text; Patch(j); if (itself) if (Json* n = Get(j, "name")) n->str = to; return j.Dump();
}
int Rename::PatchFile(const std::string& file, std::string& text) {
    const std::string end = EndingOf(file); int n = 0; auto has = [&](int k) { return std::find(kinds.begin(), kinds.end(), k) != kinds.end(); };
    if (end == ".hlsl") {
        if (!has(Texture)) return 0; std::string out;
        for (size_t b = 0; b < text.size();) {      // property texture image = "Bricks.png";
            const size_t e = std::min(text.find('\n', b), text.size()); std::string l = text.substr(b, e - b); const size_t p = l.find("property"), c = l.find("//"), q = l.find('"'), z = q == std::string::npos ? q : l.find('"', q + 1);
            if (p != std::string::npos && (c == std::string::npos || c > p) && z != std::string::npos && l.find("texture", p) < q) { std::string v = l.substr(q + 1, z - q - 1); if (Map(Texture, v)) { l.replace(q + 1, z - q - 1, v); n++; } }
            out += l; if (e < text.size()) out += '\n'; b = e + 1;
        }
        if (n) text = std::move(out); return n;
    }
    if (std::all_of(from.begin(), from.end(), [](char c) { return (unsigned char)c < 128; }) && Low(text).find(Low(fs::u8path(file).filename() == "build_settings.json" ? name : from)) == std::string::npos) return 0;       // most files, and quickly
    Json j; std::string e; if (!Json::Parse(text, j, e)) return 0;
    if (end == ".scene4d" || end == ".prefab4d") n = Patch(j);
    else if (end == ".mat4d") { Surface s; ReadFields(Json(j), [&](Visitor& v) { s.Reflect(v); }); Names names(*this, j); s.Reflect(names); n = names.places; }
    else if (end == ".model4d") { if (Json* m = Get(j, "materials")) for (auto& k : m->arr) if (Json* t = Get(k, "texture")) n += Map(Texture, t->str); }
    else if (end == ".graph4d") { if (Json* a = Get(j, "nodes")) for (auto& k : a->arr) if (Json *t = Get(k, "text"), *y = Get(k, "type"); t && y && !y->str.compare(0, 7, "Texture")) n += Map(Texture, t->str); }
    else if (end == ".states4d") {
        if (Json* a = Get(j, "states")) for (auto& k : a->arr) if (Json* c = Get(k, "clip")) {
            if (MapClip(c->str)) { n++; continue; } std::string v = c->str; if (!Map(Animation, v)) continue;
            bool own = false; for (auto& m : Models::List()) if (auto* f = Models::Find(m)) own |= f->skeleton.Find(c->str) != nullptr;      // an animation of a model goes before one of the project
            if (own) notes.push_back("\"" + c->str + "\" in " + fs::u8path(file).filename().u8string() + ", which is also an animation of a 3D model"); else { c->str = v; n++; }
        }
    } else if (end == ".json" && fs::u8path(file).filename() == "order.json") {       // see RunOrder.h
        if (Json* o = Get(j, "order")) for (auto& [name, number] : o->obj) n += Map(Script, name);
    } else if (end == ".json") {         // the scenes of a build
        const std::string root = Assets::Root() + "/"; auto put = [&](Json& v) { if (v.type != Json::String) return; const std::string old = root + v.str, now = newPath.empty() ? old : MapPath(old); if (Same(old, path) || (folder && Below(old, path))) n++; v.str = now.substr(root.size()); };
        if (Json* s = Get(j, "scenes")) for (auto& v : s->arr) put(v); if (Json* s = Get(j, "start")) put(*s);
    }
    if (n) text = j.Dump(); return n;
}
std::vector<std::string> Rename::Files() const {
    std::vector<std::string> r; std::error_code ec; static const std::set<std::string> ends = { ".scene4d", ".prefab4d", ".mat4d", ".model4d", ".graph4d", ".states4d", ".hlsl" };
    for (fs::recursive_directory_iterator it(fs::u8path(Assets::Root()), ec), end; !ec && it != end; it.increment(ec)) if (const std::string p = it->path().generic_u8string(); ends.count(EndingOf(p))) r.push_back(p);
    const std::string build = fs::u8path(Assets::Root()).parent_path().generic_u8string() + "/build_settings.json"; if (IsFile(build)) r.push_back(build); if (const std::string order = Assets::Root() + "/order.json"; IsFile(order)) r.push_back(order); std::sort(r.begin(), r.end()); return r;
}

// ---------------------------------------------------------------- looking and renaming

bool Rename::Look(const std::string& file, std::string& error, const Reader& read, Purpose purpose) {
    *this = {}; std::error_code ec; const fs::path p = fs::u8path(file), base = fs::u8path(Assets::Root()); const std::string rel = p.lexically_relative(base).generic_u8string(); path = p.generic_u8string();
    if (!fs::exists(p, ec)) { error = "The file is gone."; return false; } if (rel.empty() || rel[0] == '.') { error = "It is no file of this project."; return false; }
    folder = fs::is_directory(p, ec); ending = folder ? "" : p.extension().u8string(); name = folder ? p.filename().u8string() : p.stem().u8string(); const size_t cut = rel.find('/'); const std::string top = rel.substr(0, cut), end = Low(ending); from = "";
    if (cut == std::string::npos && end != ".scene4d") { error = folder ? "The editor finds its files in this folder, so it stays as it is." : "The editor needs this file as it is."; return false; }
    if (purpose == NewPlace && (end == ".cpp" || end == ".h")) { error = "Other C++ files may include it by its place. Move it in Visual Studio."; return false; }
    if (purpose == NewName && (end == ".cpp" || end == ".h")) { error = "The class in this file has the same name. Rename both in Visual Studio."; return false; }
    if (end == ".scene4d") { kinds = { Scene }; from = name; } else if (end == ".cpp") { kinds = { Cpp }; from = name; } else if (end == ".h") {}
    else for (auto& x : kPlaces) if (Same(top, x.folder) && (folder || (*x.ending ? end == x.ending : Assets::IsImage(path)))) { if (kinds.empty() || kinds.back() != x.kind) kinds.push_back(x.kind); from = rel.substr(cut + 1); if (!folder && !x.keep) from.resize(from.size() - ending.size()); }
    if (end == ".graph4d" && IsFile(path.substr(0, path.size() - ending.size()) + ".hlsl")) kinds.clear();       // the text goes before the graph, so nothing means this one
    to = from; const bool scenes = folder && Same(top, "scenes"); if (kinds.empty() && !scenes) return true;
    for (auto& f : Files()) { if (f == path) continue; std::string text; if (!ReadTextFile(f, text)) continue; if (const int n = PatchFile(f, text)) users.push_back({ fs::u8path(f).filename().u8string(), n }); }
    if (purpose == NewPlace && end == ".scene4d") { users.clear(); return true; }        // others know it by its name alone; the build settings follow by themselves
    if (kinds.empty()) return true;
    // Scripts
    const fs::path dir = fs::u8path(Assets::Root() + "/scripts"); std::vector<std::string> all; for (fs::recursive_directory_iterator it(dir, ec), last; !ec && it != last; it.increment(ec)) if (const std::string f = it->path().generic_u8string(), e = EndingOf(f); e == ".lua" || e == ".cpp" || e == ".h") all.push_back(f);
    std::sort(all.begin(), all.end());
    for (auto& f : all) {
        std::string text; if (!(read && read(f, text)) && !ReadTextFile(f, text)) continue; int line = 0;
        for (size_t b = 0; b < text.size();) {
            const size_t e = std::min(text.find('\n', b), text.size()); std::string l = text.substr(b, e - b); b = e + 1; line++; if (!l.empty() && l.back() == '\r') l.pop_back(); const size_t s = l.find_first_not_of(" \t"); if (s == std::string::npos || !l.compare(s, 2, "--") || !l.compare(s, 2, "//")) continue;
            bool hit = false, likely = false;
            for (size_t i = s; i < l.size(); i++) if (l[i] == '"' || l[i] == '\'') {
                size_t z = i + 1; while (z < l.size() && l[z] != l[i]) z += l[z] == '\\' ? 2 : 1; if (z >= l.size()) break;
                std::string v = l.substr(i + 1, z - i - 1); bool mine = MapClip(v); for (int k : kinds) if (!mine) mine = Map(k, v); if (mine) { hit = true; likely |= !Unlikely(l, i); } i = z;
            }
            if (hit) mentions.push_back({ fs::u8path(f).lexically_relative(dir).generic_u8string(), line, l, "", likely });
        }
    }
    return true;
}
std::string Rename::Problem(const std::string& n) const {
    if (n.empty()) return "It needs a name."; for (char c : n) if (strchr("<>:\"/\\|?*", c) || (unsigned char)c < 32) return "Names cannot contain < > : \" / \\ | ? *"; if (n[0] == '.' || n[0] == ' ' || n.back() == ' ' || n.back() == '.' || n.find("..") != std::string::npos) return "Names cannot start or end with a space or a dot.";
    const std::string l = Low(n.substr(0, n.find('.'))); for (const char* w : { "con", "prn", "aux", "nul" }) if (l == w) return "Windows does not allow this name."; if (l.size() == 4 && (!l.compare(0, 3, "com") || !l.compare(0, 3, "lpt")) && isdigit((unsigned char)l[3])) return "Windows does not allow this name.";
    const bool model = std::find(kinds.begin(), kinds.end(), (int)Model) != kinds.end(); if (model && n.find('#') != std::string::npos) return "Names of 3D models cannot contain #."; const std::string at = Dir() + "/" + n; if (model && !folder && Written(at).find('/') == std::string::npos) for (auto& m : MeshNames()) if (Same(m, n)) return "A shape of the editor has this name."; if (Same(at + ending, path)) return ""; if (folder && (Same(Dir(), path) || Below(Dir(), path))) return "A folder cannot move into itself."; if (!into.empty()) { const size_t base = Assets::Root().size() + 1; auto top = [&](const std::string& f) { return f.size() < base ? "" : f.substr(base, f.find('/', base) - base); }; if (!Below(into, Assets::Root()) || !Same(top(into), top(path))) return "Files of this kind are only found in their own folder."; if (!IsFile(into)) return "The folder is gone."; }
    if (IsFile(at + ending)) return "This name is taken."; const std::string e = Low(ending); if ((e == ".hlsl" && IsFile(at + ".graph4d")) || (e == ".graph4d" && IsFile(at + ".hlsl"))) return "Another shader has this name.";
    if (e == ".scene4d") for (auto& f : Files()) if (!Same(f, path) && EndingOf(f) == e && Same(fs::u8path(f).stem().u8string(), n)) return "Another scene has this name."; return "";
}
std::string Rename::Dir() const { return into.empty() ? path.substr(0, path.size() - name.size() - ending.size() - 1) : into; }
// How other files write the name of something in the same folder of the project: "Walls/Brick". Empty for that folder itself.
std::string Rename::Written(const std::string& f) const { const size_t base = Assets::Root().size() + 1, cut = f.find('/', std::min(base, f.size())); return cut == std::string::npos ? "" : f.substr(cut + 1); }
void Rename::SetTo(const std::string& n) {
    newPath = Dir() + "/" + n + ending; if (kinds.empty() || kinds[0] == Scene) { to = n; return; }
    to = Written(Dir() + "/" + n); if (std::find(kinds.begin(), kinds.end(), (int)Texture) != kinds.end() || std::find(kinds.begin(), kinds.end(), (int)Script) != kinds.end()) to += ending;
}
bool Rename::Apply(const std::string& n, std::string& error) {
    error = Problem(n); if (!error.empty()) return false; if (n == name && (into.empty() || into == path.substr(0, path.size() - name.size() - ending.size() - 1))) { newPath = path; to = from; return true; } SetTo(n);
    // Everything is worked out before the first change on the disk.
    struct Work { std::string before, after; }; std::map<std::string, Work> work;
    for (auto& f : Files()) {
        Work w; if (!ReadTextFile(f, w.before)) { error = "Could not read " + f; newPath.clear(); return false; } w.after = w.before; if (!kinds.empty() || EndingOf(f) == ".json") PatchFile(f, w.after);
        if (f == path && EndingOf(f) == ".scene4d") { Json j; std::string e; if (Json::Parse(w.after, j, e)) if (Json* t = Get(j, "name")) { t->str = n; w.after = j.Dump(); } } if (w.after != w.before) work[f] = std::move(w);
    }
    for (auto& m : mentions) if (m.change) {
        const std::string f = Assets::Root() + "/scripts/" + m.file; auto i = work.find(f); if (i == work.end()) { Work w; if (!ReadTextFile(f, w.before)) continue; w.after = w.before; i = work.emplace(f, std::move(w)).first; } std::string& t = i->second.after;
        size_t b = 0; for (int l = 1; l < m.line && b != std::string::npos; l++) { b = t.find('\n', b); if (b != std::string::npos) b++; } if (b == std::string::npos || t.compare(b, m.before.size(), m.before)) { error = m.file + " was changed meanwhile. Open this window again."; newPath.clear(); return false; }
        std::string l = m.before; for (size_t q = 0; q < l.size(); q++) if (l[q] == '"' || l[q] == '\'') { size_t z = q + 1; while (z < l.size() && l[z] != l[q]) z += l[z] == '\\' ? 2 : 1; if (z >= l.size()) break; std::string v = l.substr(q + 1, z - q - 1); bool mine = MapClip(v); for (int k : kinds) if (!mine) mine = Map(k, v); if (mine) l.replace(q + 1, z - q - 1, v); q += v.size() + 1; }
        t.replace(b, m.before.size(), l); m.after = l;
    }
    std::error_code ec; fs::rename(fs::u8path(path), fs::u8path(newPath), ec); if (ec) { error = "Windows could not rename it: " + ec.message(); newPath.clear(); return false; }
    std::vector<std::string> done; for (auto& [f, w] : work) {
        if (w.after != w.before && WriteTextFile(MapPath(f), w.after)) { done.push_back(f); continue; } if (w.after == w.before) continue;
        for (auto& d : done) WriteTextFile(MapPath(d), work[d].before); fs::remove(fs::u8path(MapPath(f) + ".tmp"), ec); fs::rename(fs::u8path(newPath), fs::u8path(path), ec); error = "Could not write " + MapPath(f) + ". Nothing was changed."; if (ec) error = "Could not write " + MapPath(f) + ", and the old name could not be put back."; newPath.clear(); return false;
    }
    return true;
}
