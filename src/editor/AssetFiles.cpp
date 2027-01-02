#include "AssetFiles.h"
#include "CppProject.h"
#include "../engine/Assets.h"
#include "../engine/Json.h"
#include "../engine/Scene.h"
#include <algorithm>
#include <filesystem>
#include <windows.h>

namespace fs = std::filesystem;
namespace {
std::string Low(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
std::string U8(const fs::path& p) { return p.generic_u8string(); }
bool Exists(const fs::path& p) { std::error_code ec; return fs::exists(p, ec); }
std::string TopOf(const std::string& path) { const std::string rel = U8(fs::u8path(path).lexically_relative(fs::u8path(Assets::Root()))); return rel.empty() || rel[0] == '.' ? "" : rel.substr(0, rel.find('/')); }

// All names of a kind that must differ across the whole project are looked for everywhere.
bool Taken(const fs::path& folder, const std::string& stem, const std::string& ending) {
    if (Exists(folder / fs::u8path(stem + ending))) return true; const std::string e = Low(ending);
    if (e == ".hlsl" || e == ".graph4d") return Exists(folder / fs::u8path(stem + (e == ".hlsl" ? ".graph4d" : ".hlsl")));
    if (e != ".scene4d" && e != ".cpp") return false; std::error_code ec;
    for (fs::recursive_directory_iterator it(fs::u8path(Assets::Root()), ec), end; !ec && it != end; it.increment(ec)) if (Low(it->path().extension().u8string()) == e && Low(it->path().stem().u8string()) == Low(stem)) return true; return false;
}
std::string Free(const fs::path& folder, const std::string& stem, const std::string& ending) {
    if (!Taken(folder, stem, ending)) return stem; const bool code = Low(ending) == ".cpp" || Low(ending) == ".h"; std::string base = stem; const size_t last = base.find_last_not_of("0123456789");
    if (last != std::string::npos && last + 1 < base.size() && (code || base[last] == ' ')) base.resize(code ? last + 1 : last);       // after "Wall 2" comes "Wall 3"
    if (base.empty()) base = stem; for (int i = 2;; i++) { const std::string n = base + (code ? "" : " ") + std::to_string(i); if (!Taken(folder, n, ending)) return n; }
}
bool Word(char c) { return isalnum((unsigned char)c) || c == '_' || (unsigned char)c > 127; }
void ReplaceWord(std::string& t, const std::string& from, const std::string& to) {
    for (size_t p = 0; (p = t.find(from, p)) != std::string::npos;) if ((p && Word(t[p - 1])) || (p + from.size() < t.size() && Word(t[p + from.size()]))) p += from.size(); else { t.replace(p, from.size(), to); p += to.size(); }
}
}

bool AssetFiles::Within(const std::string& p, const std::string& f) { return p.size() >= f.size() && Low(p.substr(0, f.size())) == Low(f) && (p.size() == f.size() || p[f.size()] == '/'); }
std::string AssetFiles::FolderFor(const std::string& file) {
    static const std::pair<const char*, const char*> ends[] = { { ".lua", "scripts" }, { ".cpp", "scripts" }, { ".h", "scripts" }, { ".hlsl", "shaders" }, { ".graph4d", "shaders" }, { ".mat4d", "materials" }, { ".model4d", "models" }, { ".wav", "sounds" }, { ".anim4d", "animations" }, { ".states4d", "animations" }, { ".terrain4d", "terrains" }, { ".prefab4d", "prefabs" }, { ".scene4d", "scenes" } };
    const std::string e = Low(fs::u8path(file).extension().u8string()); for (auto& x : ends) if (e == x.first) return x.second; return Assets::IsImage(file) ? "textures" : "";
}
std::string AssetFiles::CopyInto(const std::string& file, const std::string& folder, std::string& error) {
    std::error_code ec; const fs::path from = fs::u8path(file), dir = fs::u8path(folder); const std::string ending = Low(from.extension().u8string()), old = from.stem().u8string(); std::string text;
    if (!fs::is_regular_file(from, ec)) { error = "The file is gone."; return ""; } const bool scene = ending == ".scene4d", code = ending == ".cpp";
    if (code) {
        const auto types = CppProject::TypesIn(U8(from)); if (Taken(dir, old, ending) && (types.size() != 1 || types[0] != old)) { error = "A C++ script with this name exists, and this one does not hold just one class of that name, so it cannot get another name by itself."; return ""; }
    }
    const std::string name = Free(dir, old, ending); const fs::path to = dir / fs::u8path(name + ending); fs::create_directories(dir, ec);
    const bool words = code || (ending == ".h" && name != old); if ((scene || words) && !ReadTextFile(file, text)) { error = "It could not be read."; return ""; }
    if (scene) { Json j; std::string e; if (!Json::Parse(text, j, e) || !j.Find("objects")) { error = "It is not a valid scene."; return ""; } for (auto& [k, v] : j.obj) if (k == "name") v = Json(name); text = j.Dump(); }
    if (words && name != old) ReplaceWord(text, old, name);
    if (scene || words) { if (!WriteTextFile(U8(to), text)) { error = "Could not write " + U8(to); return ""; } return U8(to); }
    if (!fs::copy_file(from, to, ec)) { error = "Windows could not copy it: " + ec.message(); return ""; } const DWORD a = GetFileAttributesW(to.c_str()); if (a != INVALID_FILE_ATTRIBUTES && a & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(to.c_str(), a & ~FILE_ATTRIBUTE_READONLY); return U8(to);
}
std::string AssetFiles::Duplicate(const std::string& path, std::string& error) {
    std::error_code ec; const fs::path from = fs::u8path(path), dir = from.parent_path(); if (!fs::is_directory(from, ec)) {
        const std::string ending = Low(from.extension().u8string()); fs::path cpp = from, h = from; cpp.replace_extension(".cpp"); h.replace_extension(".h"); if ((ending != ".cpp" && ending != ".h") || !Exists(cpp) || !Exists(h)) return CopyInto(path, U8(dir), error);
        const std::string made = CopyInto(U8(cpp), U8(dir), error); if (made.empty()) return ""; fs::path other = fs::u8path(made); const std::string old = from.stem().u8string(), name = other.stem().u8string(); other.replace_extension(".h"); std::string text;        // a class in two files
        if (!ReadTextFile(U8(h), text)) { error = "It could not be read."; return ""; } ReplaceWord(text, old, name); if (!Exists(other) && !WriteTextFile(U8(other), text)) { error = "Could not write " + U8(other); return ""; } return made;
    } if (TopOf(path) == U8(from.filename())) { error = "The editor finds its files in this folder, and it needs only one."; return ""; }
    for (fs::recursive_directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) if (const std::string e = Low(it->path().extension().u8string()); e == ".scene4d" || e == ".cpp") { error = "It holds scenes or C++ scripts, whose names must differ in the whole project. Duplicate those one by one."; return ""; }
    const fs::path to = dir / fs::u8path(Free(dir, from.filename().u8string(), "")); fs::copy(from, to, fs::copy_options::recursive, ec); if (ec) { error = "Windows could not copy everything: " + ec.message(); return ""; } return U8(to);
}
std::string AssetFiles::NewFolder(const std::string& in, std::string& error) {
    std::error_code ec; const fs::path dir = fs::u8path(in), to = dir / fs::u8path(Free(dir, "New Folder", "")); if (!fs::create_directory(to, ec)) { error = "Windows could not create the folder: " + ec.message(); return ""; } return U8(to);
}
std::vector<std::string> AssetFiles::Destinations(const std::string& path) {
    std::vector<std::string> r; const std::string top = TopOf(path); if (top.empty()) return r; std::error_code ec; const fs::path base = fs::u8path(Assets::Root() + "/" + top); if (!fs::is_directory(base, ec) || Low(U8(base)) == Low(path)) return r;
    const std::string here = U8(fs::u8path(path).parent_path()); auto add = [&](const std::string& f) { if (Low(f) != Low(here) && !Within(f, path)) r.push_back(f); }; add(U8(base));
    for (fs::recursive_directory_iterator it(base, ec), end; !ec && it != end; it.increment(ec)) if (it->is_directory(ec)) add(U8(it->path())); std::sort(r.begin(), r.end()); return r;
}
