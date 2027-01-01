#include "CppProject.h"
#include "Platform.h"
#include "../engine/Scene.h"
#include <algorithm>
#include <filesystem>
#include <map>
#include <functional>
#include <set>
namespace fs = std::filesystem;
static fs::path P(const std::string& s) { return fs::u8path(s); }
static std::string U8(const fs::path& p) { return p.generic_u8string(); }
#ifdef _DEBUG
static const char* const kConfig = "Debug";
#else
static const char* const kConfig = "Release";
#endif

static std::vector<std::string> List(const std::string& root, const char* ending) {
    std::vector<std::string> r; std::error_code ec; const fs::path dir = P(root) / "assets/scripts"; for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) if (it->path().extension() == ending) r.push_back(U8(it->path().lexically_relative(dir)));
    std::sort(r.begin(), r.end()); return r;
}
static std::string Sdk() { return U8(P(Platform::ExePath()).parent_path() / "sdk"); }
static std::string Xml(const std::string& s) { std::string r; for (char c : s) if (c == '&') r += "&amp;"; else if (c == '<') r += "&lt;"; else if (c == '>') r += "&gt;"; else if (c == '"') r += "&quot;"; else if (c == '%') r += "%25"; else if (c == '$') r += "%24"; else if (c == ';') r += "%3B"; else r += c; return r; }

std::vector<std::string> CppProject::Files(const std::string& root) { return List(root, ".cpp"); }
std::string CppProject::Work(const std::string& root) { return root + "/obj/scripts"; }
std::string CppProject::Library(const std::string& root, bool game) { return Work(root) + "/" + kConfig + (game ? "Game" : "") + "/Scripts.dll"; }
bool CppProject::GoodName(const std::string& n) {
    static const std::set<std::string> words = { "alignas", "alignof", "auto", "bool", "break", "case", "catch", "char", "class", "const", "constexpr", "continue", "decltype", "default", "delete", "do", "double", "else", "enum", "explicit", "export", "extern", "false", "float", "for", "friend", "goto", "if", "inline", "int", "long", "main", "mutable", "namespace", "new", "noexcept", "nullptr", "operator", "private", "protected", "public", "register", "return", "short", "signed", "sizeof", "static", "struct", "switch", "template", "this", "throw", "true", "try", "typedef", "typename", "union", "unsigned", "using", "virtual", "void", "volatile", "while", "Behaviour", "Scene", "Component", "GameObject", "Library",
        // names of the engine that a class would hide
        "Hips", "Spine", "Chest", "Neck", "Head", "Palm", "Wrist", "Dot", "Length", "Normalize", "Cross", "Diagonal", "Transpose", "Inverse", "Raycast", "Touching", "Arguments", "Key", "Device", "Plane", "Input", "Actions", "UI", "VR", "Audio", "Net", "App", "Physics", "Layers", "Saves", "Results", "Json", "Visitor", "Prefab", "Gizmos", "RotateTowards", "Ref", "RefBase", "References" };
    if (n.empty() || n.size() > 60 || isdigit((unsigned char)n[0]) || words.count(n)) return false; for (unsigned char c : n) if (c > 127 || (!isalnum(c) && c != '_')) return false; return true;
}
std::string CppProject::Header(const std::string& n) {
    return "#pragma once\n#include \"4DSpace.h\"\n\nstruct " + n + " : Behaviour {\n    float speed = 90;            // degrees per second. The Inspector shows this comment as a tip\n\n    void Reflect(Visitor& v) override;\n    void Start(Scene& scene) override;\n    void Update(Scene& scene, float dt) override;\n    void OnCollision(Scene& scene, GameObject& other) override;\n};\n";
}
std::string CppProject::Source(const std::string& n) {
    return "#include \"" + n + ".h\"\n\nSCRIPT(" + n + ")\n\n// The values that the Inspector shows and scenes keep.\nvoid " + n + "::Reflect(Visitor& v) {\n    v.Float(\"Speed\", speed);\n}\n\n// Once, when the game starts or the object appears.\nvoid " + n + "::Start(Scene& scene) {\n}\n\n// Every frame. dt: the seconds since the last one.\nvoid " + n
        + "::Update(Scene& scene, float dt) {\n    Rotate(XW, speed * dt);\n}\n\n// Something touches this object. It needs a Collider.\nvoid " + n + "::OnCollision(Scene& scene, GameObject& other) {\n}\n";
}
std::vector<std::string> CppProject::TypesIn(const std::string& file) {
    std::string t; std::vector<std::string> r; if (!ReadTextFile(file, t)) return r;
    for (size_t p = 0; (p = t.find("SCRIPT(", p)) != std::string::npos; p += 7) { const size_t line = p ? t.rfind('\n', p - 1) : std::string::npos, from = line == std::string::npos ? 0 : line + 1; if (t.find_first_not_of(" \t", from) != p) continue; const size_t e = t.find(')', p); if (e == std::string::npos) break; std::string n = t.substr(p + 7, e - p - 7); while (!n.empty() && n.back() == ' ') n.pop_back(); while (!n.empty() && n[0] == ' ') n.erase(0, 1); if (GoodName(n)) r.push_back(n); }
    return r;
}
std::string CppProject::State(const std::string& root) {
    std::string r; std::error_code ec; auto add = [&](const fs::path& p) { r += U8(p) + " " + std::to_string(fs::file_size(p, ec)) + " " + std::to_string(fs::last_write_time(p, ec).time_since_epoch().count()) + "\n"; };
    add(P(Platform::ExePath())); for (const char* e : { ".cpp", ".h" }) for (auto& f : List(root, e)) add(P(root) / "assets/scripts" / P(f)); return r;
}
// Such a header holds the script itself, without registering it a second time.
static std::string Stem(const std::string& file) { return file.substr(0, file.size() - 4); }
bool CppProject::WriteHeaders(const std::string& root, std::string& error) {
    const std::vector<std::string> own = List(root, ".h"); std::set<std::string> made; std::map<std::string, std::vector<std::string>> uses; std::error_code ec; const fs::path scripts = P(root) / "assets/scripts", dir = P(Work(root)) / "headers";
    auto same = [](const std::string& a, const std::string& b) { return _stricmp(a.c_str(), b.c_str()) == 0; }; auto has = [&](const std::vector<std::string>& list, const std::string& f) { return std::any_of(list.begin(), list.end(), [&](auto& x) { return same(x, f); }); };
    const auto files = Files(root); for (auto& f : files) if (!has(own, Stem(f) + ".h")) made.insert(Stem(f));
    for (auto& f : files) {
        std::string t; ReadTextFile(U8(scripts / P(f)), t);
        for (size_t p = 0; p < t.size();) {
            const size_t e = std::min(t.find('\n', p), t.size()); std::string l = t.substr(p, e - p); p = e + 1; const size_t h = l.find_first_not_of(" \t"); if (h == std::string::npos || l[h] != '#') continue; const size_t w = l.find_first_not_of(" \t", h + 1); if (w == std::string::npos || l.compare(w, 7, "include")) continue;
            const size_t a = l.find('"'), b = a == std::string::npos ? a : l.find('"', a + 1); if (b == std::string::npos) continue; const std::string name = l.substr(a + 1, b - a - 1);
            for (auto& m : made) if (same(m + ".h", name) || same(m + ".h", U8((P(f).parent_path() / P(name)).lexically_normal()))) uses[Stem(f)].push_back(m);
        }
    }
    // Neither of two that need each other can come first.
    std::set<std::string> done; std::vector<std::string> way; std::function<bool(const std::string&)> visit = [&](const std::string& s) {
        if (auto i = std::find(way.begin(), way.end(), s); i != way.end()) { if (way.end() - i == 1) error = s + ".cpp includes " + s + ".h, but there is no such file in assets/scripts. Remove that line, or put the class into " + s + ".h."; else { error.clear(); for (; i != way.end(); ++i) error += *i + ".cpp includes "; error += s + ".cpp again, and none of them can come first. Remove one of these lines and use an event or a message there, or give one of them a header of its own."; } return false; }
        if (done.count(s)) return true; way.push_back(s); for (auto& u : uses[s]) if (!visit(u)) return false; way.pop_back(); done.insert(s); return true; };
    for (auto& f : files) if (!visit(Stem(f))) return false;
    for (auto& m : made) {
        std::string up = "../../../"; for (char c : m) if (c == '/') up += "../"; const fs::path to = dir / P(m + ".h"); std::string old; fs::create_directories(to.parent_path(), ec);
        const std::string text = "// Written by the 4DSpace editor, so that other scripts can use " + m + ".cpp. A header of your own with this name in assets/scripts takes its place.\n#pragma once\n#include \"4DSpace.h\"\n#pragma push_macro(\"SCRIPT\")\n#undef SCRIPT\n#define SCRIPT(T)\n#include \"" + up + "assets/scripts/" + m + ".cpp\"\n#pragma pop_macro(\"SCRIPT\")\n";
        if ((!ReadTextFile(U8(to), old) || old != text) && !WriteTextFile(U8(to), text)) { error = "could not write " + U8(to); return false; }
    }
    std::vector<fs::path> gone; for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) if (it->path().extension() == ".h" && !made.count(Stem(U8(it->path().lexically_relative(dir)) + "  "))) gone.push_back(it->path()); for (auto& g : gone) fs::remove(g, ec);
    return true;
}
bool CppProject::Write(const std::string& root, std::string& error) {
    auto put = [&](const std::string& name, std::string text) {
        for (size_t p = 0; (p = text.find('\n', p)) != std::string::npos; p += 2) text.replace(p, 1, "\r\n"); std::string old; const std::string file = root + "/" + name;
        if ((ReadTextFile(file, old) && old == text) || WriteTextFile(file, text)) return true; error = "could not write " + file; return false;
    };
    std::error_code ec; if (!fs::exists(P(Sdk()) / "4DSpace.lib", ec)) { error = "the folder \"sdk\" is missing next to the editor, so C++ scripts cannot be compiled."; return false; }
    std::string t = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<!-- The C++ scripts of this project. Written by the 4DSpace editor, which overwrites changes made here. -->\n<Project DefaultTargets=\"Build\" xmlns=\"http://schemas.microsoft.com/developer/msbuild/2003\">\n  <ItemGroup Label=\"ProjectConfigurations\">\n";
    t += std::string("    <ProjectConfiguration Include=\"") + kConfig + "|x64\"><Configuration>" + kConfig + "</Configuration><Platform>x64</Platform></ProjectConfiguration>\n  </ItemGroup>\n";
    t += "  <PropertyGroup Label=\"Globals\"><ProjectGuid>{7B0C2F0E-4D4D-4D4D-9A11-4D5FACE00002}</ProjectGuid><WindowsTargetPlatformVersion>10.0</WindowsTargetPlatformVersion></PropertyGroup>\n  <Import Project=\"$(VCTargetsPath)\\Microsoft.Cpp.Default.props\" />\n";
    t += std::string("  <PropertyGroup Label=\"Configuration\"><ConfigurationType>DynamicLibrary</ConfigurationType><PlatformToolset>$(DefaultPlatformToolset)</PlatformToolset><CharacterSet>Unicode</CharacterSet><UseDebugLibraries>") + (kConfig[0] == 'D' ? "true" : "false") + "</UseDebugLibraries></PropertyGroup>\n  <Import Project=\"$(VCTargetsPath)\\Microsoft.Cpp.props\" />\n";
    t += "  <PropertyGroup>\n    <Sdk>" + Xml(Sdk()) + "</Sdk>\n    <OutDir>$(ProjectDir)obj\\scripts\\$(Configuration)$(ForGame)\\</OutDir>\n    <IntDir>$(OutDir)parts\\</IntDir>\n    <TargetName>Scripts</TargetName>\n    <LinkIncremental>false</LinkIncremental>\n";
    // A debugger keeps the symbols of a loaded library open, so every library gets a file of its own.
    t += "    <Symbols>$(IntDir)Scripts_$([System.DateTime]::Now.ToString(\"HHmmssfff\")).pdb</Symbols>\n    <LocalDebuggerCommand>" + Xml(Platform::ExePath()) + "</LocalDebuggerCommand>\n    <LocalDebuggerCommandArguments>--project &quot;$(ProjectDir).&quot;</LocalDebuggerCommandArguments>\n    <DebuggerFlavor>WindowsLocalDebugger</DebuggerFlavor>\n  </PropertyGroup>\n";
    t += "  <ItemDefinitionGroup>\n    <ClCompile>\n      <LanguageStandard>stdcpp17</LanguageStandard><WarningLevel>Level3</WarningLevel><MultiProcessorCompilation>true</MultiProcessorCompilation><DebugInformationFormat>ProgramDatabase</DebugInformationFormat>\n      <AdditionalIncludeDirectories>$(Sdk);assets\\scripts;obj\\scripts\\headers</AdditionalIncludeDirectories>\n      <AdditionalOptions>/utf-8 %(AdditionalOptions)</AdditionalOptions>\n";
    t += std::string("      <PreprocessorDefinitions>NOMINMAX;_CRT_SECURE_NO_WARNINGS;") + (kConfig[0] == 'D' ? "_DEBUG" : "NDEBUG") + ";%(PreprocessorDefinitions)</PreprocessorDefinitions>\n      <RuntimeLibrary>" + (kConfig[0] == 'D' ? "MultiThreadedDebug" : "MultiThreaded") + "</RuntimeLibrary>\n";
    t += "      <!-- In the editor a debugger can follow every line; games get the fast version. -->\n      <Optimization Condition=\"'$(ForGame)'==''\">Disabled</Optimization>\n      <Optimization Condition=\"'$(ForGame)'!=''\">MaxSpeed</Optimization>\n      <PrecompiledHeader>Use</PrecompiledHeader><PrecompiledHeaderFile>4DSpace.h</PrecompiledHeaderFile><ForcedIncludeFiles>4DSpace.h</ForcedIncludeFiles>\n    </ClCompile>\n";
    t += "    <Link><SubSystem>Windows</SubSystem><AdditionalDependencies>$(Sdk)\\4DSpace.lib;%(AdditionalDependencies)</AdditionalDependencies><DelayLoadDLLs>4DSpace.exe</DelayLoadDLLs><ProgramDatabaseFile>$(Symbols)</ProgramDatabaseFile><GenerateDebugInformation>true</GenerateDebugInformation><AdditionalOptions>/ignore:4199 %(AdditionalOptions)</AdditionalOptions></Link>\n  </ItemDefinitionGroup>\n  <ItemGroup>\n";
    t += "    <ClCompile Include=\"$(Sdk)\\Library.cpp\"><PrecompiledHeader>Create</PrecompiledHeader></ClCompile>\n"; for (auto& f : Files(root)) t += "    <ClCompile Include=\"assets\\scripts\\" + Xml(f) + "\"><ObjectFileName>$(IntDir)%(RelativeDir)</ObjectFileName></ClCompile>\n"; for (auto& f : List(root, ".h")) t += "    <ClInclude Include=\"assets\\scripts\\" + Xml(f) + "\" />\n";
    t += "    <None Include=\"$(Sdk)\\4DSpace.h\" />\n  </ItemGroup>\n  <Import Project=\"$(VCTargetsPath)\\Microsoft.Cpp.targets\" />\n</Project>\n";
    return put("Scripts.vcxproj", t) && put("Scripts.slnx", std::string("<Solution>\n  <Configurations>\n    <BuildType Name=\"") + kConfig + "\" />\n    <Platform Name=\"x64\" />\n  </Configurations>\n  <Project Path=\"Scripts.vcxproj\" Id=\"7b0c2f0e-4d4d-4d4d-9a11-4d5face00002\" />\n</Solution>\n");
}
bool CppProject::Steps(const std::string& root, bool game, Code::Builder::Steps& steps, std::string& error) {
    if (!Write(root, error) || !WriteHeaders(root, error)) return false; const std::string build = Code::FindMsBuild(error); if (build.empty()) return false;
    std::error_code ec; for (fs::directory_iterator it(P(Library(root, game)).parent_path() / "parts", ec), end; !ec && it != end; it.increment(ec)) if (it->path().extension() == ".pdb" && it->path().filename().string().rfind("Scripts_", 0) == 0) { std::error_code used; fs::remove(it->path(), used); }
    // Another version of the editor: everything has to be compiled again, whatever the compiler thinks of its precompiled header.
    std::string engine, before; std::vector<fs::path> sdk; for (fs::recursive_directory_iterator it(P(Sdk()), ec), end; !ec && it != end; it.increment(ec)) if (it->is_regular_file()) sdk.push_back(it->path()); std::sort(sdk.begin(), sdk.end());
    for (auto& f : sdk) engine += U8(f) + " " + std::to_string(fs::last_write_time(f, ec).time_since_epoch().count()) + "\n"; const std::string stamp = Library(root, game) + ".engine"; const bool again = !ReadTextFile(stamp, before) || before != engine; if (again) WriteTextFile(stamp, engine);
    steps.push_back({ "Compiling the C++ scripts", "\"" + build + "\" \"" + root + "/Scripts.vcxproj\" /m /nologo /nr:false /v:minimal /p:Platform=x64 /p:Configuration=" + kConfig + (game ? " /p:ForGame=Game" : "") + (again ? " /t:Rebuild" : "") }); return true;
}
bool CppProject::PlayerSteps(const std::string& home, const std::string& root, bool quest, bool vulkan, Code::Builder::Steps& steps, std::string& player, std::string& error) {
    if (!Code::HasSource(home)) { error = "C++ scripts in games for the web and the Quest need the editor's source folder, which contains players.py. Games for Windows and Lua scripts do not."; return false; }
    if (!WriteHeaders(root, error)) return false; const std::string out = Work(root) + "/players"; player = out + (quest ? vulkan ? "/lib4dspace_vulkan.so" : "/lib4dspace.so" : "/player.js"); std::error_code ec; fs::create_directories(P(out), ec); fs::remove(P(player), ec);
    steps.push_back({ quest ? "Compiling the C++ scripts for the Quest" : "Compiling the C++ scripts for the web", std::string("cmd /c python players.py ") + (quest ? vulkan ? "quest-vulkan" : "quest-gl" : "web") + " --scripts \"" + root + "/assets/scripts\" --headers \"" + Work(root) + "/headers\" --out \"" + out + "\"" }); return true;
}
