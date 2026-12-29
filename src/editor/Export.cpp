#include "Export.h"
#include "Platform.h"
#include "../engine/Image.h"
#include "../engine/Scene.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <sstream>
#include <process.h>
#include <atomic>
#include <chrono>
#include <thread>
namespace fs = std::filesystem;
static fs::path P(const std::string& s) { return fs::u8path(s); }
static std::string U8(const fs::path& p) { return p.generic_u8string(); }

static std::string Base64(const std::string& s) {
    static const char* k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; std::string r; r.reserve(s.size() * 4 / 3 + 4);
    for (size_t i = 0; i < s.size(); i += 3) { uint32_t v = (uint8_t)s[i] << 16 | (i + 1 < s.size() ? (uint8_t)s[i + 1] << 8 : 0) | (i + 2 < s.size() ? (uint8_t)s[i + 2] : 0); r += k[v >> 18]; r += k[v >> 12 & 63]; r += i + 1 < s.size() ? k[v >> 6 & 63] : '='; r += i + 2 < s.size() ? k[v & 63] : '='; }
    return r;
}
static std::string Escape(const std::string& s) { std::string r; for (char c : s) if (c == '&') r += "&amp;"; else if (c == '<') r += "&lt;"; else if (c == '>') r += "&gt;"; else if (c == '"') r += "&quot;"; else r += c; return r; }
static bool Replace(std::string& s, const std::string& what, const std::string& with) { size_t p = s.find(what); if (p == std::string::npos) return false; for (; p != std::string::npos; p = s.find(what, p + with.size())) s.replace(p, what.size(), with); return true; }

// A name that no other export uses, also not one that runs at the same time in another editor.
static fs::path TempPath(const char* ending) {
    static int count = 0; std::error_code ec; return fs::temp_directory_path(ec) / ("4dspace_" + std::to_string(_getpid()) + "_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_" + std::to_string(count++) + ending);
}
bool ToPng(const std::string& image, int maxSize, std::string& png) {
    std::error_code ec; fs::path t = TempPath(".png"); Image im;
    bool ok = LoadImageFile(image, im, maxSize) && SavePngFile(U8(t), im) && ReadTextFile(U8(t), png); fs::remove(t, ec); return ok;
}

bool ExportWeb(const std::string& platforms, const std::string& folder, const std::string& name, const GameFiles& files, std::string& error, const std::string& own) {
    std::string page, player; if (!ReadTextFile(platforms + "/web/index.html", page) || !ReadTextFile(own.empty() ? platforms + "/web/player.js" : own, player)) { error = "the web player is missing from platforms/web. Build it with: python players.py web"; return false; }
    Replace(page, "@TITLE@", Escape(name)); std::string data = "window.GAME_FILES = {\n"; for (auto& f : files) data += Json(f.first).Dump() + ": \"" + Base64(f.second) + "\",\n"; data += "};\n";
    std::error_code ec; fs::create_directories(P(folder), ec);
    if (!WriteTextFile(folder + "/index.html", page) || !WriteTextFile(folder + "/player.js", player) || !WriteTextFile(folder + "/game.js", data)) { error = "could not write to " + folder; return false; } return true;
}

// ---------------------------------------------------------------- Quest
namespace {
struct Tools { std::string aapt2, zipalign, apksigner, platform, adb, java; };
std::string Newest(const fs::path& dir, const char* inside) {       // the highest version folder that has the file
    std::error_code ec; std::vector<std::pair<std::vector<int>, std::string>> found;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) if (fs::exists(it->path() / inside, ec)) { std::vector<int> v; std::string n = it->path().filename().u8string(), digits; for (char c : n + ".") if (isdigit((unsigned char)c)) digits += c; else if (!digits.empty()) { v.push_back(atoi(digits.c_str())); digits.clear(); } found.push_back({ v, U8(it->path() / inside) }); }
    return found.empty() ? "" : std::max_element(found.begin(), found.end())->second;
}
std::vector<fs::path> UnityFolders() { std::vector<fs::path> r; std::error_code ec; for (fs::directory_iterator it("C:/Program Files/Unity/Hub/Editor", ec), end; !ec && it != end; it.increment(ec)) r.push_back(it->path() / "Editor/Data/PlaybackEngines/AndroidPlayer"); return r; }
bool FindTools(Tools& t, std::string& error) {
    std::error_code ec; std::vector<fs::path> sdks, javas; auto env = [](const char* n) { char* v = nullptr; size_t k = 0; _dupenv_s(&v, &k, n); std::string s = v ? v : ""; free(v); return s; };
    for (const char* n : { "ANDROID_HOME", "ANDROID_SDK_ROOT" }) if (auto v = env(n); !v.empty()) sdks.push_back(P(v)); sdks.push_back(P(env("LOCALAPPDATA")) / "Android/Sdk"); if (auto v = env("JAVA_HOME"); !v.empty()) javas.push_back(P(v)); javas.push_back("C:/Program Files/Android/Android Studio/jbr");
    for (auto& u : UnityFolders()) { sdks.push_back(u / "SDK"); javas.push_back(u / "OpenJDK"); }
    for (auto& s : sdks) if (t.aapt2.empty()) { t.aapt2 = Newest(s / "build-tools", "aapt2.exe"); t.zipalign = Newest(s / "build-tools", "zipalign.exe"); t.apksigner = Newest(s / "build-tools", "lib/apksigner.jar"); t.platform = Newest(s / "platforms", "android.jar"); t.adb = U8(s / "platform-tools/adb.exe"); if (t.zipalign.empty() || t.apksigner.empty() || t.platform.empty()) t.aapt2.clear(); }
    for (auto& j : javas) if (t.java.empty() && fs::exists(j / "bin/java.exe", ec) && fs::exists(j / "bin/keytool.exe", ec)) t.java = U8(j / "bin");
    if (t.aapt2.empty()) error = "the Android SDK was not found. Install Android Studio, or set ANDROID_HOME to the SDK's folder."; else if (t.java.empty()) error = "Java was not found. Install Android Studio, or set JAVA_HOME."; return error.empty();
}
std::string Q(const std::string& s) { return "\"" + s + "\""; }
bool Run(const std::string& command, const std::string& what, std::string& error) { std::string out; if (Platform::RunTool(command, out) == 0) return true; while (!out.empty() && isspace((unsigned char)out.back())) out.pop_back(); error = what + " failed: " + (out.size() > 600 ? out.substr(out.size() - 600) : out); return false; }
// Android identifies apps by this; it may only hold a few characters.
std::string PackageOf(const std::string& name) { std::string r; unsigned hash = 2166136261u; bool plain = true; for (unsigned char c : name) { hash = (hash ^ c) * 16777619u; if (isalnum(c) && c < 128) r += (char)tolower(c); else plain = false; } if (r.empty() || !isalpha((unsigned char)r[0])) r = "game" + r; if (!plain) r += "_" + std::to_string(hash % 100000); return "com.fourdspace." + r; }

// Files are added to the APK as a plain, uncompressed zip.
struct Zip {
    std::string data, directory; int count = 0;
    static uint32_t Crc(const std::string& s) { static uint32_t t[256]; if (!t[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1; t[i] = c; } uint32_t c = ~0u; for (unsigned char b : s) c = t[(c ^ b) & 255] ^ c >> 8; return ~c; }
    static void Put(std::string& s, uint32_t v, int bytes) { for (int i = 0; i < bytes; i++) s += (char)(v >> i * 8 & 255); }
    void Raw(const std::string& name, const std::string& bytes, uint32_t crc, uint32_t size, int method) {
        std::string h; Put(h, 20, 2); Put(h, 0x800, 2); Put(h, method, 2); Put(h, 0, 2); Put(h, 0x21, 2); Put(h, crc, 4); Put(h, (uint32_t)bytes.size(), 4); Put(h, size, 4); Put(h, (uint32_t)name.size(), 2); Put(h, 0, 2); uint32_t at = (uint32_t)data.size();
        data += "PK\3\4" + h + name + bytes; directory += "PK\1\2"; Put(directory, 20, 2); directory += h; Put(directory, 0, 2); Put(directory, 0, 2); Put(directory, 0, 2); Put(directory, 0, 4); Put(directory, at, 4); directory += name; count++;
    }
    void Add(const std::string& name, const std::string& bytes) { Raw(name, bytes, Crc(bytes), (uint32_t)bytes.size(), 0); }
    std::string Finish() { std::string r = data + directory + "PK\5\6"; Put(r, 0, 4); Put(r, count, 2); Put(r, count, 2); Put(r, (uint32_t)directory.size(), 4); Put(r, (uint32_t)data.size(), 4); Put(r, 0, 2); return r; }
    bool Read(const std::string& zip) {      // takes over every entry
        auto get = [&](size_t p, int n) { uint32_t v = 0; for (int i = 0; i < n && p + i < zip.size(); i++) v |= (uint32_t)(uint8_t)zip[p + i] << i * 8; return v; }; size_t e = zip.rfind("PK\5\6"); if (e == std::string::npos) return false; size_t p = get(e + 16, 4); int n = get(e + 10, 2);
        for (int i = 0; i < n; i++) { if (get(p, 4) != 0x02014b50) return false; int method = get(p + 10, 2), nl = get(p + 28, 2); uint32_t crc = get(p + 16, 4), packed = get(p + 20, 4), size = get(p + 24, 4), at = get(p + 42, 4); std::string name = zip.substr(p + 46, nl); size_t body = at + 30 + get(at + 26, 2) + get(at + 28, 2); if (body + packed > zip.size()) return false; Raw(name, zip.substr(body, packed), crc, size, method); p += 46 + nl + get(p + 30, 2) + get(p + 32, 2); }
        return true;
    }
};
}
static std::string FindGlslc() {
    std::error_code ec; std::vector<std::string> found; auto env = [](const char* n) { char* v = nullptr; size_t k = 0; _dupenv_s(&v, &k, n); std::string s = v ? v : ""; free(v); return s; };
    if (auto v = env("VULKAN_SDK"); !v.empty() && fs::exists(P(v) / "Bin/glslc.exe", ec)) return U8(P(v) / "Bin/glslc.exe"); const char* in = "shader-tools/windows-x86_64/glslc.exe"; if (auto v = env("ANDROID_NDK_ROOT"); !v.empty() && fs::exists(P(v) / in, ec)) return U8(P(v) / in);
    if (auto n = Newest(P(env("LOCALAPPDATA")) / "Android/Sdk/ndk", in); !n.empty()) return n; for (auto& u : UnityFolders()) if (fs::exists(u / "NDK" / in, ec)) return U8(u / "NDK" / in); return "";
}
bool ToSpirv(Json& shaders, std::string& error) {
    const std::string tool = FindGlslc(); if (tool.empty()) { error = "the shader compiler for Vulkan (glslc) was not found. Install the Vulkan SDK or the Android NDK, or choose other graphics."; return false; }
    for (auto& k : shaders.obj) if (k.first == "ps") k.second.Set("white", "#version 450\nlayout(location = 0) out vec4 c; void main() { c = vec4(1.0); }\n");
    struct Job { Json* json; std::string file, name, result, error; }; std::vector<Job> jobs; std::error_code ec; fs::path work = TempPath("_spv"); fs::create_directories(work, ec); struct Cleanup { fs::path p; ~Cleanup() { std::error_code e; fs::remove_all(p, e); } } cleanup{ work };
    for (auto& k : shaders.obj) for (auto& m : k.second.obj) { Job j{ &m.second, U8(work / (std::to_string(jobs.size()) + (k.first == "vs" ? ".vert" : ".frag"))), m.first, "", "" }; if (!WriteTextFile(j.file, m.second.str)) { error = "could not write to " + U8(work); return false; } jobs.push_back(j); }
    std::atomic<size_t> next{ 0 }; std::vector<std::thread> threads; for (unsigned t = 0; t < std::clamp(std::thread::hardware_concurrency() / 2, 1u, 6u); t++) threads.emplace_back([&] { for (size_t i; (i = next++) < jobs.size();) { auto& j = jobs[i]; std::string out; if (Platform::RunTool(Q(tool) + " -O --target-env=vulkan1.1 -o " + Q(j.file + ".spv") + " " + Q(j.file), out) != 0) j.error = out.substr(0, 600); else if (!ReadTextFile(j.file + ".spv", j.result) || j.result.size() < 20) j.error = "no result"; } });
    for (auto& t : threads) t.join();
    for (auto& j : jobs) {
        if (!j.error.empty()) { error = "the shader '" + j.name + "' could not be compiled for Vulkan: " + j.error; return false; }
        // In front of the code: the places of the textures it reads.
        std::string list; const std::string& g = j.json->str; for (size_t p = 0; (p = g.find("binding = ", p)) != std::string::npos; p += 10) { int b = atoi(g.c_str() + p + 10); if (b >= 3) list += (list.empty() ? "" : ",") + std::to_string(b); } *j.json = Json(list + ":" + Base64(j.result));
    }
    return true;
}
bool ExportQuest(const std::string& platforms, const std::string& folder, const std::string& name, const GameFiles& files, bool vulkan, std::string& apk, std::string& error, const std::string& own) {
    Tools t; if (!FindTools(t, error)) return false; std::string manifest, player, loader, dir = platforms + "/quest"; std::error_code ec;
    if (!ReadTextFile(dir + "/AndroidManifest.xml", manifest) || !ReadTextFile(own.empty() ? dir + (vulkan ? "/lib4dspace_vulkan.so" : "/lib4dspace.so") : own, player) || !ReadTextFile(dir + "/libopenxr_loader.so", loader)) { error = "the Quest player is missing from platforms/quest. Build it with: python players.py quest"; return false; }
    fs::create_directories(P(folder), ec); fs::path work = TempPath("_apk"); fs::create_directories(work, ec); struct Cleanup { fs::path p; ~Cleanup() { std::error_code e; fs::remove_all(p, e); } } cleanup{ work };
    Replace(manifest, "@PACKAGE@", PackageOf(name)); std::string label = Escape(name); if (!label.empty() && (label[0] == '@' || label[0] == '?')) label = "\\" + label; Replace(manifest, "@TITLE@", label);
    // Only games that use the real room ask for it.
    std::string features; auto uses = [&](std::initializer_list<const char*> words) { for (auto& f : files) for (auto* x : words) if (f.second.find(x) != std::string::npos) return true; return false; };
    if (uses({ "\"Passthrough\": true", "\"Passthrough\":true" })) features += "  <uses-feature android:name=\"com.oculus.feature.PASSTHROUGH\" android:required=\"false\" />\n";
    if (uses({ "\"VRRoom\"", "vr.room", "vr.scan_room" })) features += "  <uses-permission android:name=\"com.oculus.permission.USE_ANCHOR_API\" />\n  <uses-permission android:name=\"com.oculus.permission.USE_SCENE\" />\n";
    if (uses({ "\"NetworkObject\"", "\"NetworkPlayer\"", "net.", "\"join\"" })) features += "  <uses-permission android:name=\"android.permission.INTERNET\" />\n";
    Replace(manifest, "@FEATURES@", features);
    std::string w = U8(work); apk = folder + "/" + name + ".apk"; if (!WriteTextFile(w + "/AndroidManifest.xml", manifest)) { error = "could not write to " + w; return false; }
    if (!Run(Q(t.aapt2) + " link -o " + Q(w + "/base.apk") + " -I " + Q(t.platform) + " --manifest " + Q(w + "/AndroidManifest.xml") + " --min-sdk-version 29 --target-sdk-version 32", "Packing", error)) return false;
    std::string base, list; Zip zip; if (!ReadTextFile(w + "/base.apk", base) || !zip.Read(base)) { error = "the package could not be read back"; return false; }
    zip.Add("lib/arm64-v8a/lib4dspace.so", player); zip.Add("lib/arm64-v8a/libopenxr_loader.so", loader); for (auto& f : files) { zip.Add("assets/game/" + f.first, f.second); list += f.first + "\n"; } zip.Add("assets/files.txt", list);
    if (!WriteTextFile(w + "/full.apk", zip.Finish()) || !Run(Q(t.zipalign) + " -f -p 4 " + Q(w + "/full.apk") + " " + Q(w + "/ready.apk"), "Aligning", error)) { if (error.empty()) error = "could not write to " + w; return false; }
    // A key for testing, with the password that Android uses for such keys. Stores need one of your own.
    std::string key = dir + "/debug.keystore"; if (!fs::exists(P(key), ec) && !Run(Q(t.java + "/keytool.exe") + " -genkeypair -keystore " + Q(key) + " -storepass android -keypass android -alias debug -keyalg RSA -keysize 2048 -validity 10000 -dname CN=Debug", "Making a key", error)) return false;
    fs::remove(P(apk), ec); return Run(Q(t.java + "/java.exe") + " -jar " + Q(t.apksigner) + " sign --ks " + Q(key) + " --ks-pass pass:android --ks-key-alias debug --v4-signing-enabled false --out " + Q(apk) + " " + Q(w + "/ready.apk"), "Signing", error);
}
bool InstallOnQuest(const std::string& apk, const std::string& name, std::string& error) {
    Tools t; if (!FindTools(t, error)) return false; std::string out, line, serial, maker; bool locked = false; if (Platform::RunTool(Q(t.adb) + " devices", out) != 0) { error = "the connection program adb could not be started"; return false; }
    for (std::istringstream in(out); std::getline(in, line);) {      // phones may be connected as well: only a headset gets the game
        size_t tab = line.find('\t'); if (tab == std::string::npos) continue; if (line.find("unauthorized", tab) != std::string::npos) locked = true; if (line.compare(tab + 1, 6, "device")) continue;
        if (Platform::RunTool(Q(t.adb) + " -s " + line.substr(0, tab) + " shell getprop ro.product.manufacturer", maker) == 0 && (maker.rfind("Oculus", 0) == 0 || maker.rfind("Meta", 0) == 0)) { serial = line.substr(0, tab); break; }
    }
    if (serial.empty()) { error = locked ? "allow USB debugging in the headset, then try again." : "no Quest is connected. Turn on developer mode, connect it with a USB cable and allow USB debugging in the headset."; return false; } const std::string to = Q(t.adb) + " -s " + serial;
    return Run(to + " install -r " + Q(apk), "Installing", error) && Run(to + " shell am start -n " + PackageOf(name) + "/android.app.NativeActivity", "Starting", error);
}
