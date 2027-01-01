#include "Hints.h"
#include "Reference.h"
#include "../engine/Assets.h"
#include "../engine/Components.h"
#include "../engine/CustomShader.h"
#include "../engine/Script.h"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <functional>
#include <regex>
#include <set>

namespace {
namespace fs = std::filesystem;
bool Letter(char c) { return isalnum((unsigned char)c) || c == '_'; }
std::string Trim(const std::string& s) { const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n"); return a == std::string::npos ? "" : s.substr(a, b - a + 1); }

// A file with its comments taken out. Everything else stays at its place, and texts in quotes are blank in `code`.
struct Source {
    std::string text, code; std::vector<size_t> lines; std::map<int, std::string> behind, alone;      // comments by line: behind code, and on lines of their own
    int Line(size_t at) const { return int(std::upper_bound(lines.begin(), lines.end(), at) - lines.begin()) - 1; }
    Source(const std::string& t, bool lua) : text(t), code(t) {
        lines.push_back(0); for (size_t i = 0; i < t.size(); i++) if (t[i] == '\n') lines.push_back(i + 1);
        auto blank = [&](size_t a, size_t b) { for (; a < b; a++) if (code[a] != '\n') code[a] = ' '; }; int tail = -1, tailLine = -1; size_t column = 0;       // a comment behind code can go on below, at the same column
        for (size_t i = 0; i < t.size();) {
            const size_t from = i; size_t to = 0, a = 0, b = 0;
            if (lua && t.compare(i, 4, "--[[") == 0) { b = std::min(t.find("]]", i), t.size()); a = i + 4; to = std::min(b + 2, t.size()); }
            else if (t.compare(i, 2, lua ? "--" : "//") == 0) { a = i + 2; b = to = std::min(t.find('\n', i), t.size()); }
            else if (!lua && t.compare(i, 2, "/*") == 0) { b = std::min(t.find("*/", i + 2), t.size()); a = i + 2; to = std::min(b + 2, t.size()); }
            else if (t[i] == '"' || (t[i] == '\'' && (lua || !i || !Letter(t[i - 1])))) { const char q = t[i++]; while (i < t.size() && t[i] != q && t[i] != '\n') i += t[i] == '\\' ? 2 : 1; i = std::min(i + 1, t.size()); blank(from + 1, i - 1); continue; }
            else { i++; continue; }
            i = to; blank(from, to); const int line = Line(from), last = Line(to ? to - 1 : 0); const bool own = Trim(code.substr(lines[line], from - lines[line])).empty();
            for (int l = line; l <= last; l++) {
                const size_t x = std::max(a, lines[l]), y = std::min(b, l + 1 < (int)lines.size() ? lines[l + 1] : t.size()); std::string s = Trim(x < y ? t.substr(x, y - x) : "");
                s.erase(0, std::min(s.find_first_not_of("/!*<-= \t"), s.size())); if (std::none_of(s.begin(), s.end(), [](unsigned char c) { return isalnum(c) || c > 127; })) s.clear();       // a line of dashes says nothing
                if (!own) { auto& to2 = behind[line]; to2 += (to2.empty() || s.empty() ? "" : " ") + s; tail = line; tailLine = l; column = from - lines[line]; }
                else if (l == line && tail >= 0 && line == tailLine + 1 && from - lines[line] == column) { behind[tail] += (s.empty() ? "" : " ") + s; tailLine = line; }
                else alone[l] = s;
            }
        }
    }
    // What is written about the code on a line.
    std::string At(int line) const {
        std::string above; for (int l = line - 1; alone.count(l); l--) if (auto& s = alone.at(l); !s.empty()) above = s + (above.empty() ? "" : "\n") + above; else if (!above.empty()) above = "\n" + above;
        auto i = behind.find(line); const std::string b = i == behind.end() ? "" : i->second; above = Trim(above); return above.empty() ? b : b.empty() ? above : above + "\n" + b;
    }
    size_t Close(size_t open) const {             // the bracket that belongs to this one
        int depth = 0; for (size_t i = open; i < code.size(); i++) if (strchr("{([", code[i]) && code[i]) depth++; else if (strchr("})]", code[i]) && code[i] && --depth == 0) return i; return std::string::npos;
    }
    size_t Word(const std::string& w, size_t from = 0) const { for (size_t i = code.find(w, from); i != std::string::npos; i = code.find(w, i + 1)) if ((!i || !Letter(code[i - 1])) && (i + w.size() >= code.size() || !Letter(code[i + w.size()]))) return i; return std::string::npos; }
    size_t Skip(size_t i) const { while (i < code.size() && isspace((unsigned char)code[i])) i++; return i; }
};

// The variables between the brackets of a struct, each with its comment.
void Members(const Source& s, size_t open, size_t close, Hints::Map& r) {
    std::vector<std::pair<std::string, size_t>> names; size_t word = 0, length = 0; int angle = 0; bool value = false, function = false;
    auto name = [&] { if (length) names.push_back({ s.code.substr(word, length), word }); length = 0; };
    for (size_t i = open + 1; i < close; i++) {
        const char c = s.code[i];
        if (c == ';') { if (!value) name(); if (!function) for (auto& [n, at] : names) { std::string t = s.At(s.Line(at)); if (t.empty() && names.size() == 1) if (auto b = s.behind.find(s.Line(i)); b != s.behind.end()) t = b->second; if (!t.empty()) r[n] = t; } names.clear(); length = 0; value = function = false; angle = 0; }
        else if (c == '{' || c == '(' || c == '[') {
            const size_t e = s.Close(i); if (e == std::string::npos || e > close) return; if (c == '(' && !value && !angle) function = true; if (c != '(' && !value && !angle && !function) { name(); value = true; }
            i = e; if (c == '{' && !function && Letter(s.code[s.Skip(e + 1)])) { names.clear(); length = 0; value = false; angle = 0; }        // the variable comes after its type
            else if (c == '{' && function && s.code[s.Skip(e + 1)] != ';' && s.code[s.Skip(e + 1)] != ',') { names.clear(); length = 0; value = function = false; angle = 0; }
        }
        else if (c == '<' && !value) angle++; else if (c == '>' && !value) angle = std::max(angle - 1, 0);
        else if (c == ',' && !angle) { if (!value) name(); value = false; length = 0; }
        else if (c == '=' && !angle && !value) { name(); value = true; }
        else if (c == ':' && !value && !angle && s.code[i + 1] != ':' && s.code[i - 1] != ':') { const std::string w = s.code.substr(word, length); if (w == "public" || w == "private" || w == "protected") length = 0; else { name(); value = true; } }
        else if (Letter(c) && !value && !angle) { const size_t a = i; while (i + 1 < close && Letter(s.code[i + 1])) i++; word = a; length = i + 1 - a; }
    }
}
// Calls like v.Float("Speed", speed, 0.1f): the name that the Inspector shows, the variable, and a comment on the line itself.
struct Shown { std::string label, variable, comment; };
void Fields(const Source& s, size_t open, size_t close, std::vector<Shown>& r) {
    for (size_t i = open + 1; i < close; i++) {
        if (s.code[i] != '(') continue; const size_t e = s.Close(i), q = s.Skip(i + 1); if (e == std::string::npos) return; size_t b = i; while (b > open && isspace((unsigned char)s.code[b - 1])) b--; const size_t end = b; while (b > open && Letter(s.code[b - 1])) b--;
        if (b == end || s.code[b - 1] != '.' || q >= e || s.code[q] != '"') continue; const size_t z = s.code.find('"', q + 1); if (z == std::string::npos || z > e) continue; Shown f; f.label = s.text.substr(q + 1, z - q - 1);
        size_t a = s.Skip(z + 1); if (a < e && s.code[a] == ',') for (a++; a < e && s.code[a] != ',';) { if (!Letter(s.code[a])) { a++; continue; } const size_t w = a; while (a < e && Letter(s.code[a])) a++; const std::string n = s.code.substr(w, a - w); if (n != "this" && !isdigit((unsigned char)n[0])) { f.variable = n; break; } }
        f.comment = s.At(s.Line(b)); r.push_back(std::move(f));
    }
}
void ReadType(const std::string& type, const std::vector<Source>& all, Hints::Map& r, std::set<std::string>& seen) {
    if (!seen.insert(type).second || seen.size() > 8) return; Hints::Map members; std::vector<Shown> shown; std::vector<std::string> from;
    for (auto& s : all) {
        for (const char* key : { "struct", "class" }) for (size_t i = s.Word(key); i != std::string::npos; i = s.Word(key, i + 1)) {
            const size_t n = s.Skip(i + strlen(key)); if (s.code.compare(n, type.size(), type) || (n + type.size() < s.code.size() && Letter(s.code[n + type.size()]))) continue; const size_t open = s.code.find_first_of("{;", n); if (open == std::string::npos || s.code[open] == ';') continue; const size_t close = s.Close(open); if (close == std::string::npos) continue;
            for (size_t a = n + type.size(); a < open;) { if (!Letter(s.code[a])) { a++; continue; } const size_t w = a; while (a < open && Letter(s.code[a])) a++; from.push_back(s.code.substr(w, a - w)); }      // what it extends
            Members(s, open, close, members); if (const size_t f = s.Word("Reflect", open); f < close) if (const size_t o = s.code.find_first_of("{;", f); o < close && s.code[o] == '{') if (const size_t e = s.Close(o); e != std::string::npos) Fields(s, o, e, shown);
        }
        for (size_t i = s.Word(type); i != std::string::npos; i = s.Word(type, i + 1)) { size_t a = s.Skip(i + type.size()); if (s.code.compare(a, 2, "::")) continue; a = s.Skip(a + 2); if (s.code.compare(a, 7, "Reflect") || Letter(s.code[std::min(a + 7, s.code.size() - 1)])) continue; const size_t o = s.code.find_first_of("{;", a); if (o == std::string::npos || s.code[o] == ';') continue; if (const size_t e = s.Close(o); e != std::string::npos) Fields(s, o, e, shown); }
    }
    for (auto& f : shown) { auto m = members.find(f.variable); const std::string& t = m != members.end() ? m->second : f.comment; if (!t.empty()) r.emplace(f.label, t); }
    for (auto& b : from) if (b != "public" && b != "private" && b != "Behaviour" && b != "Component" && b != "final") ReadType(b, all, r, seen);
}

// Asked only while the mouse rests on a name. Files are read again when one of them has changed.
const Hints::Map& Cached(const std::string& key, const std::vector<std::string>& files, const std::function<Hints::Map()>& read) {
    struct Entry { std::string state; Hints::Map map; }; static std::map<std::string, Entry> all; std::string state; std::error_code ec;
    for (auto& f : files) { const auto p = fs::u8path(f); state += f + "|" + std::to_string(fs::last_write_time(p, ec).time_since_epoch().count()) + "|" + std::to_string(fs::file_size(p, ec)) + "\n"; }
    auto& e = all[key]; if (e.state != state) { e.state = state; e.map = read(); } return e.map;
}
std::string Look(const Hints::Map& m, const std::string& field) { auto i = m.find(field); return i == m.end() ? "" : i->second; }
std::string Read(const std::string& path) { std::string t; ReadTextFile(path, t); return t; }
std::string Known(const std::string& type, const std::string& field) { std::string t = Reference::Meaning(type, field); t.erase(std::remove_if(t.begin(), t.end(), [](char c) { return c == '*' || c == '`'; }), t.end()); return t; }      // without the marks of Markdown
}

Hints::Map Hints::InCpp(const std::string& type, const std::vector<std::string>& files) { Map r; std::vector<Source> all; for (auto& f : files) if (f.find(type) != std::string::npos || f.find("Reflect") != std::string::npos) all.emplace_back(f, false); std::set<std::string> seen; ReadType(type, all, r, seen); return r; }
Hints::Map Hints::InLua(const std::string& text) {
    Map r; const Source s(text, true); size_t i = s.Word("properties"); for (; i != std::string::npos; i = s.Word("properties", i + 1)) if (const size_t e = s.Skip(i + 10); e < s.code.size() && s.code[e] == '=') { i = s.Skip(e + 1); break; }
    if (i == std::string::npos || i >= s.code.size() || s.code[i] != '{') return r; const size_t close = s.Close(i); if (close == std::string::npos) return r; bool name = true;
    for (i++; i < close; i++) {
        const char c = s.code[i]; if (c == ',' || c == ';') name = true; else if (c == '(' || c == '{' || (c == '[' && !name)) { const size_t e = s.Close(i); if (e == std::string::npos) return r; i = e; }
        else if (name && (Letter(c) || c == '[')) {
            size_t a = i, b = i; if (c == '[') { a = s.code.find('"', i); b = a == std::string::npos ? a : s.code.find('"', a + 1); if (b == std::string::npos || b > close) return r; a++; i = std::min(s.Close(i), close); } else { while (b < close && Letter(s.code[b])) b++; i = b - 1; }
            if (const std::string t = s.At(s.Line(a)); !t.empty()) r[s.text.substr(a, b - a)] = t; name = false;
        }
    }
    return r;
}
Hints::Map Hints::InShader(const std::string& text) {
    Map r; const Source s(text, false); for (size_t i = s.Word("property"); i != std::string::npos; i = s.Word("property", i + 1)) { size_t a = s.Skip(i + 8); while (a < s.code.size() && Letter(s.code[a])) a++; a = s.Skip(a); size_t b = a; while (b < s.code.size() && Letter(s.code[b])) b++; if (const std::string t = s.At(s.Line(i)); b > a && !t.empty()) r[s.code.substr(a, b - a)] = t; }
    return r;
}
std::string Hints::For(Component& c, const std::string& field) {
    const std::string type = c.TypeName(), root = Assets::Root(); auto shader = [&](const std::string& name) { const std::string f = root + "/shaders/" + Shaders::FileName(name); return name.empty() ? "" : Look(Cached(f, { f }, [&] { return InShader(Read(f)); }), field); };
    if (field == "Enabled") return "Switched off, it does nothing."; if (std::string t = Known(type, field); !t.empty()) return t;
    if (auto* l = dynamic_cast<LuaScript*>(&c)) { const std::string f = root + "/scripts/" + l->script; return l->script.empty() ? "" : Look(Cached(f, { f }, [&] { return InLua(Read(f)); }), field); }
    if (auto* d = dynamic_cast<Drawable*>(&c)) { const std::string t = Known("Look", field); return t.empty() ? shader(d->shader) : t; } if (auto* e = dynamic_cast<FullscreenEffect*>(&c)) return shader(e->shader);
    if (!Reference::Meaning(type, "").empty()) return ""; std::vector<std::string> files; std::error_code ec;
    for (fs::recursive_directory_iterator it(fs::u8path(root + "/scripts"), ec), end; !ec && it != end; it.increment(ec)) if (auto x = it->path().extension(); x == ".h" || x == ".cpp") files.push_back(it->path().generic_u8string()); std::sort(files.begin(), files.end());
    return Look(Cached("C++ " + type, files, [&] { std::vector<std::string> all; for (auto& f : files) all.push_back(Read(f)); return InCpp(type, all); }), field);
}
std::string Hints::ForObject(const std::string& field) { return Known("Object", field); }
std::string Hints::ForScene(const std::string& field) { return Known("Scene", field); }
std::string Hints::ForLook(const std::string& field) { return Known("Look", field); }
