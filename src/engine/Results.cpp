#include "Results.h"
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <set>
#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#endif
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
// A page cannot write files. It keeps the text in the browser and offers it as a download, see platforms/web/index.html.
EM_JS(int, PageAdd, (const char* name, const char* line), { return window.gameResults && window.gameResults.add(UTF8ToString(name), UTF8ToString(line)) ? 1 : 0; });
EM_JS(int, PageHas, (const char* name), { return window.gameResults && window.gameResults.has(UTF8ToString(name)) ? 1 : 0; });
#endif
namespace fs = std::filesystem;
static std::string s_folder, s_fallback; static std::set<std::string> s_made;

void Results::SetFolder(const std::string& folder, const std::string& fallback) { s_folder = folder; s_fallback = fallback; s_made.clear(); }
std::string Results::DocumentsFolder(const std::string& title) {
    std::string r;
#ifdef _WIN32
    PWSTR p = nullptr; if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &p))) { r = fs::path(p).generic_u8string() + "/"; for (char c : title) r += strchr("\\/:*?\"<>|", c) ? '_' : c; r += " Results"; } CoTaskMemFree(p);
#endif
    (void)title; return r;
}
std::string Results::Folder() {
#ifdef __EMSCRIPTEN__
    return "this browser";
#else
    return s_folder;
#endif
}
bool Results::GoodName(const std::string& n) {
    const size_t dot = n.rfind('.'); if (dot == std::string::npos || dot == 0 || n.size() > 120 || n[0] == ' ' || n[0] == '.') return false;
    const std::string e = n.substr(dot); if (e != ".csv" && e != ".txt" && e != ".json") return false;
    for (unsigned char c : n) if (c < 128 && !isalnum(c) && !strchr(" -_().", c)) return false; return true;
}
static bool Used(const std::string& n) {
    if (s_made.count(n)) return true;
#ifdef __EMSCRIPTEN__
    return PageHas(n.c_str()) != 0;
#else
    std::error_code ec; for (auto& f : { s_folder, s_fallback }) if (!f.empty() && fs::exists(fs::u8path(f + "/" + n), ec)) return true; return false;
#endif
}
std::string Results::New(const std::string& name) {
    const size_t dot = name.rfind('.'); time_t now = time(nullptr); tm t{}; char stamp[40];
#ifdef _WIN32
    localtime_s(&t, &now);
#else
    localtime_r(&now, &t);
#endif
    strftime(stamp, sizeof stamp, " %Y-%m-%d %H-%M-%S", &t); const std::string first = name.substr(0, dot) + stamp, end = name.substr(dot); std::string r = first + end;
    for (int i = 2; Used(r); i++) r = first + " (" + std::to_string(i) + ")" + end;
    s_made.insert(r); return r;
}
bool Results::Add(const std::string& name, const std::string& line, std::string& error) {
#ifdef __EMSCRIPTEN__
    if (PageAdd(name.c_str(), line.c_str())) return true; error = "the page could not keep the results"; return false;
#else
    const size_t most = 64 << 20;       // a script that never stops writing must not fill the disk
    error = "no folder for results was chosen";
    for (int i = 0; i < 2 && !s_folder.empty(); i++) {
        std::error_code ec; const fs::path p = fs::u8path(s_folder + "/" + name); fs::create_directories(p.parent_path(), ec);
        const auto size = fs::file_size(p, ec); if (!ec && size > most) { error = name + " is too long"; return false; }
        std::ofstream f(p, std::ios::binary | std::ios::app); f << line << "\n"; f.close(); if (f) return true;
        error = "could not write " + s_folder + "/" + name; if (s_fallback.empty()) return false; s_folder = s_fallback; s_fallback.clear();      // stays there, so that a file is never in two places
    }
    return false;
#endif
}
