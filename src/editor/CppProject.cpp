#include "CppProject.h"
#include "Platform.h"
#include "../engine/Scene.h"
#include <algorithm>
#include <filesystem>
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
    static const std::set<std::string> words = { "alignas", "alignof", "auto", "bool", "break", "case", "catch", "char", "class", "const", "constexpr", "continue", "decltype", "default", "delete", "do", "double", "else", "enum", "explicit", "export", "extern", "false", "float", "for", "friend", "goto", "if", "inline", "int", "long", "main", "mutable", "namespace", "new", "noexcept", "nullptr", "operator", "private", "protected", "public", "register", "return", "short", "signed", "sizeof", "static", "struct", "switch", "template", "this", "throw", "true", "try", "typedef", "typename", "union", "unsigned", "using", "virtual", "void", "volatile", "while", "Behaviour", "Scene", "Component", "GameObject", "Library" };
    if (n.empty() || n.size() > 60 || isdigit((unsigned char)n[0]) || words.count(n)) return false; for (unsigned char c : n) if (c > 127 || (!isalnum(c) && c != '_')) return false; return true;
}
std::string CppProject::Template(const std::string& n) {
    return "#include \"4DSpace.h\"\n\nstruct " + n + " : Behaviour {\n    float speed = 90;\n\n    // The values that the Inspector shows and scenes keep.\n    void Reflect(Visitor& v) override {\n        v.Float(\"Speed\", speed);\n    }\n\n    // Once, when the game starts or the object appears.\n    void Start(Scene& scene) override {\n    }\n\n    // Every frame. dt: the seconds since the last one.\n    void Update(Scene& scene, float dt) override {\n        Rotate(XW, speed * dt);\n    }\n\n    // Something touches this object. It needs a Collider.\n    void OnCollision(Scene& scene, GameObject& other) override {\n    }\n};\nSCRIPT(" + n + ")\n";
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
    t += "  <ItemDefinitionGroup>\n    <ClCompile>\n      <LanguageStandard>stdcpp17</LanguageStandard><WarningLevel>Level3</WarningLevel><MultiProcessorCompilation>true</MultiProcessorCompilation><DebugInformationFormat>ProgramDatabase</DebugInformationFormat>\n      <AdditionalIncludeDirectories>$(Sdk);assets\\scripts</AdditionalIncludeDirectories>\n      <AdditionalOptions>/utf-8 %(AdditionalOptions)</AdditionalOptions>\n";
    t += std::string("      <PreprocessorDefinitions>NOMINMAX;_CRT_SECURE_NO_WARNINGS;") + (kConfig[0] == 'D' ? "_DEBUG" : "NDEBUG") + ";%(PreprocessorDefinitions)</PreprocessorDefinitions>\n      <RuntimeLibrary>" + (kConfig[0] == 'D' ? "MultiThreadedDebug" : "MultiThreaded") + "</RuntimeLibrary>\n";
    t += "      <!-- In the editor a debugger can follow every line; games get the fast version. -->\n      <Optimization Condition=\"'$(ForGame)'==''\">Disabled</Optimization>\n      <Optimization Condition=\"'$(ForGame)'!=''\">MaxSpeed</Optimization>\n      <PrecompiledHeader>Use</PrecompiledHeader><PrecompiledHeaderFile>4DSpace.h</PrecompiledHeaderFile><ForcedIncludeFiles>4DSpace.h</ForcedIncludeFiles>\n    </ClCompile>\n";
    t += "    <Link><SubSystem>Windows</SubSystem><AdditionalDependencies>$(Sdk)\\4DSpace.lib;%(AdditionalDependencies)</AdditionalDependencies><DelayLoadDLLs>4DSpace.exe</DelayLoadDLLs><ProgramDatabaseFile>$(Symbols)</ProgramDatabaseFile><GenerateDebugInformation>true</GenerateDebugInformation><AdditionalOptions>/ignore:4199 %(AdditionalOptions)</AdditionalOptions></Link>\n  </ItemDefinitionGroup>\n  <ItemGroup>\n";
    t += "    <ClCompile Include=\"$(Sdk)\\Library.cpp\"><PrecompiledHeader>Create</PrecompiledHeader></ClCompile>\n"; for (auto& f : Files(root)) t += "    <ClCompile Include=\"assets\\scripts\\" + Xml(f) + "\"><ObjectFileName>$(IntDir)%(RelativeDir)</ObjectFileName></ClCompile>\n"; for (auto& f : List(root, ".h")) t += "    <ClInclude Include=\"assets\\scripts\\" + Xml(f) + "\" />\n";
    t += "    <None Include=\"$(Sdk)\\4DSpace.h\" />\n  </ItemGroup>\n  <Import Project=\"$(VCTargetsPath)\\Microsoft.Cpp.targets\" />\n</Project>\n";
    return put("Scripts.vcxproj", t) && put("Scripts.slnx", std::string("<Solution>\n  <Configurations>\n    <BuildType Name=\"") + kConfig + "\" />\n    <Platform Name=\"x64\" />\n  </Configurations>\n  <Project Path=\"Scripts.vcxproj\" Id=\"7b0c2f0e-4d4d-4d4d-9a11-4d5face00002\" />\n</Solution>\n");
}
bool CppProject::Steps(const std::string& root, bool game, Code::Builder::Steps& steps, std::string& error) {
    if (!Write(root, error)) return false; const std::string build = Code::FindMsBuild(error); if (build.empty()) return false;
    std::error_code ec; for (fs::directory_iterator it(P(Library(root, game)).parent_path() / "parts", ec), end; !ec && it != end; it.increment(ec)) if (it->path().extension() == ".pdb" && it->path().filename().string().rfind("Scripts_", 0) == 0) { std::error_code used; fs::remove(it->path(), used); }
    // Another version of the editor: everything has to be compiled again, whatever the compiler thinks of its precompiled header.
    std::string engine, before; std::vector<fs::path> sdk; for (fs::recursive_directory_iterator it(P(Sdk()), ec), end; !ec && it != end; it.increment(ec)) if (it->is_regular_file()) sdk.push_back(it->path()); std::sort(sdk.begin(), sdk.end());
    for (auto& f : sdk) engine += U8(f) + " " + std::to_string(fs::last_write_time(f, ec).time_since_epoch().count()) + "\n"; const std::string stamp = Library(root, game) + ".engine"; const bool again = !ReadTextFile(stamp, before) || before != engine; if (again) WriteTextFile(stamp, engine);
    steps.push_back({ "Compiling the C++ scripts", "\"" + build + "\" \"" + root + "/Scripts.vcxproj\" /m /nologo /nr:false /v:minimal /p:Platform=x64 /p:Configuration=" + kConfig + (game ? " /p:ForGame=Game" : "") + (again ? " /t:Rebuild" : "") }); return true;
}
bool CppProject::PlayerSteps(const std::string& home, const std::string& root, bool quest, bool vulkan, Code::Builder::Steps& steps, std::string& player, std::string& error) {
    if (!Code::HasSource(home)) { error = "C++ scripts in games for the web and the Quest need the editor's source folder, which contains players.py. Games for Windows and Lua scripts do not."; return false; }
    const std::string out = Work(root) + "/players"; player = out + (quest ? vulkan ? "/lib4dspace_vulkan.so" : "/lib4dspace.so" : "/player.js"); std::error_code ec; fs::create_directories(P(out), ec); fs::remove(P(player), ec);
    steps.push_back({ quest ? "Compiling the C++ scripts for the Quest" : "Compiling the C++ scripts for the web", std::string("cmd /c python players.py ") + (quest ? vulkan ? "quest-vulkan" : "quest-gl" : "web") + " --scripts \"" + root + "/assets/scripts\" --out \"" + out + "\"" }); return true;
}
