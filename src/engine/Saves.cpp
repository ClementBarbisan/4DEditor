#include "Saves.h"
#include "Actions.h"
#include "Scene.h"
#include <algorithm>
#include <cstring>
#include <filesystem>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <cstdlib>
#include <sstream>
EM_JS(int, PageSave, (const char* name, const char* text), { try { localStorage.setItem("4dspace save " + location.pathname + " " + UTF8ToString(name), UTF8ToString(text)); return 1; } catch (e) { return 0; } });
EM_JS(char*, PageLoad, (const char* name), { var s = null; try { s = localStorage.getItem("4dspace save " + location.pathname + " " + UTF8ToString(name)); } catch (e) {} return s === null ? 0 : stringToNewUTF8(s); });
EM_JS(void, PageDelete, (const char* name), { try { localStorage.removeItem("4dspace save " + location.pathname + " " + UTF8ToString(name)); } catch (e) {} });
EM_JS(char*, PageSaves, (), { var r = [], p = "4dspace save " + location.pathname + " "; try { for (var i = 0; i < localStorage.length; i++) { var k = localStorage.key(i); if (k.indexOf(p) == 0) r.push(k.slice(p.length)); } } catch (e) {} return stringToNewUTF8(r.join("\n")); });
#endif
namespace fs = std::filesystem;
static std::string s_folder;

void Saves::SetFolder(const std::string& f) { s_folder = f; }
std::string Saves::GameFolder(const std::string& title) { const std::string f = Actions::UserFile(title); return f.empty() ? "" : f.substr(0, f.rfind('/')) + "/Saves"; }
bool Saves::GoodName(const std::string& n) {
    if (n.empty() || n.size() > 100 || n[0] == ' ' || n.back() == ' ') return false; for (unsigned char c : n) if (c < 32 || c == 127 || (c < 128 && !isalnum(c) && !strchr(" -_", c))) return false;
    for (const char* bad : { "con", "prn", "aux", "nul" }) if (!_stricmp(n.c_str(), bad)) return false; return !(n.size() == 4 && isdigit((unsigned char)n[3]) && (!_stricmp(n.substr(0, 3).c_str(), "com") || !_stricmp(n.substr(0, 3).c_str(), "lpt")));       // names that Windows keeps for itself
}
static bool Fits(const std::string& name, std::string& error) { if (Saves::GoodName(name)) return true; error = "'" + name + "' cannot be the name of a saved game. Use letters, digits, spaces, - and _"; return false; }
#ifdef __EMSCRIPTEN__
std::string Saves::Folder() { return "this browser"; }
static bool Keep(const std::string& n, const std::string& t, std::string& e) { if (PageSave(n.c_str(), t.c_str())) return true; e = "the browser could not keep the saved game"; return false; }
static bool Get(const std::string& n, std::string& t) { char* s = PageLoad(n.c_str()); if (!s) return false; t = s; free(s); return true; }
bool Saves::Delete(const std::string& n) { std::string t; if (!GoodName(n) || !Get(n, t)) return false; PageDelete(n.c_str()); return true; }
std::vector<std::string> Saves::List() { char* s = PageSaves(); std::istringstream in(s); free(s); std::vector<std::string> r; for (std::string l; std::getline(in, l);) if (GoodName(l)) r.push_back(l); std::sort(r.begin(), r.end()); return r; }
#else
std::string Saves::Folder() { return s_folder; }
static fs::path FileOf(const std::string& n) { return fs::u8path(s_folder + "/" + n + ".json"); }
static bool Keep(const std::string& n, const std::string& t, std::string& e) {
    if (s_folder.empty()) { e = "no folder for saved games was chosen"; return false; }
    std::error_code ec; fs::create_directories(fs::u8path(s_folder), ec); const fs::path part = fs::u8path(s_folder + "/" + n + ".tmp");      // written beside the old one first, so that a crash or a full disk leaves that alone
    if (WriteTextFile(part.u8string(), t)) { fs::rename(part, FileOf(n), ec); if (!ec) return true; } std::error_code ignored; fs::remove(part, ignored); e = "could not write in " + s_folder; return false;
}
static bool Get(const std::string& n, std::string& t) { std::error_code ec; return !s_folder.empty() && fs::is_regular_file(FileOf(n), ec) && ReadTextFile(FileOf(n).u8string(), t); }
bool Saves::Delete(const std::string& n) { std::error_code ec; return GoodName(n) && !s_folder.empty() && fs::remove(FileOf(n), ec) && !ec; }
std::vector<std::string> Saves::List() {
    std::vector<std::string> r; std::error_code ec; if (!s_folder.empty()) for (fs::directory_iterator it(fs::u8path(s_folder), ec), end; !ec && it != end; it.increment(ec)) if (it->path().extension() == ".json") if (std::string n = it->path().stem().u8string(); GoodName(n)) r.push_back(n);
    std::sort(r.begin(), r.end()); return r;
}
#endif
bool Saves::Write(const std::string& name, const Json& value, std::string& error) {
    if (!Fits(name, error)) return false; Json j = Json::MakeObject(); j.Set("saved", value); const std::string text = j.Dump(); if (text.size() > (16u << 20)) { error = "this is too much for one saved game"; return false; } return Keep(name, text, error);
}
bool Saves::Read(const std::string& name, Json& value, std::string& error) {
    if (!Fits(name, error)) return false; std::string text, e; Json j; if (!Get(name, text)) return false; const Json* v = nullptr; if (Json::Parse(text, j, e)) v = j.Find("saved"); if (!v) { error = "the saved game '" + name + "' is damaged"; return false; } value = *v; return true;
}
