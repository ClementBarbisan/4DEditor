#include "AssetWatch.h"
#include "AssetFiles.h"
#include "ModelImport.h"
#include "SoundImport.h"
#include "../engine/Json.h"
#include "../engine/Scene.h"
#include "../engine/Sound.h"
#include <algorithm>
#include <filesystem>
#include <windows.h>

namespace fs = std::filesystem;
static std::string HashOf(const std::string& path) {
    std::string t; if (!ReadTextFile(path, t)) return ""; unsigned long long h = 14695981039346656037ull; for (unsigned char c : t) { h ^= c; h *= 1099511628211ull; } char b[20]; snprintf(b, sizeof b, "%016llx", h); return b;
}
static bool IsWritten(const std::string& path) {      // Explorer and other programs keep a file open while they write it
    HANDLE f = CreateFileW(fs::u8path(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); if (f == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_SHARING_VIOLATION; CloseHandle(f); return false;
}
std::string AssetWatch::Short(const std::string& path) const { return path.size() > assets.size() ? path.substr(assets.size() + 1) : path; }

void AssetWatch::Close() { if (change) FindCloseChangeNotification(change); change = nullptr; }
void AssetWatch::Open(const std::string& a, const std::string& r) {
    Close(); assets = a; record = r; known.clear(); seen.clear(); before.clear(); state.clear(); last.clear(); settled = false; first = opened = true;
    HANDLE h = FindFirstChangeNotificationW(fs::u8path(assets).c_str(), TRUE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE); change = h == INVALID_HANDLE_VALUE ? nullptr : h;
    std::string text, error; Json j; fresh = !ReadTextFile(record, text); if (!fresh && Json::Parse(text, j, error)) for (auto& [name, v] : j.obj) { Known k; if (auto* x = v.Find("size")) k.size = x->num; if (auto* x = v.Find("hash")) k.hash = x->str; if (auto* x = v.Find("made")) k.made = x->str; known[name] = k; }
}
void AssetWatch::Save() const {
    Json j = Json::MakeObject(); for (auto& [name, k] : known) { Json v = Json::MakeObject(); v.Set("made", k.made); v.Set("size", k.size); v.Set("hash", k.hash); j.Set(name, v); } WriteTextFile(record, j.Dump());
}
std::vector<AssetWatch::Item> AssetWatch::Look() {
    if (!opened) return {}; bool changed = !change; while (change && WaitForSingleObject(change, 0) == WAIT_OBJECT_0) { changed = true; if (!FindNextChangeNotification(change)) { Close(); break; } } if (settled && !changed) return {};
    std::vector<Item> found; std::map<std::string, int> beside; std::map<std::string, std::string> now; std::string all; std::error_code ec; static const std::set<std::string> folders{ "scripts", "shaders", "materials", "models", "sounds", "animations", "prefabs", "scenes", "textures", "terrains" };
    std::set<std::string> withModels; for (fs::recursive_directory_iterator it(fs::u8path(assets), fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e; const std::string path = it->path().generic_u8string(), name = Short(path); if (it->is_directory(e)) { if (it->path().filename().u8string()[0] == '.') it.disable_recursion_pending(); continue; }
        const std::string s = std::to_string(it->file_size(e)) + "/" + std::to_string(it->last_write_time(e).time_since_epoch().count()), dir = it->path().parent_path().generic_u8string(); all += name + s + "\n"; now[name] = s; beside[dir]++;
        const size_t cut = name.find('/'); const bool apart = cut == std::string::npos || !folders.count(name.substr(0, cut)); const std::string kind = AssetFiles::FolderFor(path);
        if (IsModelFile(path)) { found.push_back({ path, Model }); withModels.insert(dir); } else if (IsSoundFile(path) && kind.empty()) found.push_back({ path, Sound }); else if (kind == "sounds" && !apart) found.push_back({ path, Sound }); else if (apart && !kind.empty() && kind != "scenes") found.push_back({ path, Elsewhere });
    }
    if (ec) return {}; const bool same = all == last; last = all; settled = same; if (!same) return {};
    const bool early = first && fresh; if (first) { for (auto& i : found) if (i.kind == Elsewhere) before.insert(i.path); first = false; }
    bool dirty = early; std::vector<Item> r; for (auto& i : found) {
        const std::string name = Short(i.path), dir = fs::u8path(i.path).parent_path().generic_u8string(), look = now[name] + "/" + std::to_string(beside[dir]);
        if (i.kind == Elsewhere) { if (!before.count(i.path) && !(AssetFiles::FolderFor(i.path) == "textures" && withModels.count(dir)) && seen[name] != look) { state[name] = look; r.push_back(i); } continue; }      // images next to a model came with it
        if (auto s = seen.find(name); s != seen.end() && s->second == look) continue; const double size = (double)fs::file_size(fs::u8path(i.path), ec); auto k = known.find(name);
        if (AssetFiles::FolderFor(i.path) == "sounds" && k == known.end()) { std::string bytes, why; SoundClip c; if (!ReadTextFile(i.path, bytes) || Sounds::ReadWav(bytes, c, why)) { seen[name] = look; continue; } }       // the engine plays it as it is
        const std::string hash = HashOf(i.path);
        if (k == known.end()) for (auto o = known.begin(); o != known.end(); ++o) if (!now.count(o->first) && o->second.size == size && o->second.hash == hash) { known[name] = o->second; known.erase(o); k = known.find(name); dirty = true; break; }      // it was moved or renamed
        if (k != known.end() && k->second.size == size && k->second.hash == hash) { seen[name] = look; continue; } state[name] = look; i.early = early; r.push_back(i);
    }
    for (auto k = known.begin(); k != known.end();) if (!now.count(k->first)) { k = known.erase(k); dirty = true; } else ++k; if (dirty) Save();
    std::stable_sort(r.begin(), r.end(), [](auto& a, auto& b) { return a.kind < b.kind; }); return r;
}
bool AssetWatch::Begin(const std::string& path) {
    std::error_code ec; if (IsWritten(path)) { settled = false; return false; } if (!fs::is_regular_file(fs::u8path(path), ec)) return false; Known k; k.size = (double)fs::file_size(fs::u8path(path), ec); k.hash = HashOf(path); known[Short(path)] = k; Save(); return true;
}
void AssetWatch::Done(const std::string& path, const std::string& made) {
    const std::string name = Short(path); seen[name] = state[name]; settled = false; if (made.empty() && !known.erase(name)) return; if (!made.empty()) known[name].made = made; Save();
}
