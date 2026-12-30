#include "Code.h"
#include "Platform.h"
#include "../engine/Scene.h"
#include <windows.h>
#include <comdef.h>
#include <comutil.h>
#include <wrl/client.h>
#include <algorithm>
#include <filesystem>
#pragma comment(lib, "comsuppw.lib")
#pragma comment(lib, "oleaut32.lib")
namespace fs = std::filesystem; using Microsoft::WRL::ComPtr;

namespace {
fs::path P(const std::string& s) { return fs::u8path(s); }
std::string U8(const fs::path& p) { return p.generic_u8string(); }
std::string Trim(std::string s) { while (!s.empty() && isspace((unsigned char)s.back())) s.pop_back(); size_t i = 0; while (i < s.size() && isspace((unsigned char)s[i])) i++; return s.substr(i); }
std::string VsWhere(const std::string& what) {
    char* v = nullptr; size_t n = 0; _dupenv_s(&v, &n, "ProgramFiles(x86)"); const std::string dir = v ? v : "C:/Program Files (x86)"; free(v); std::string out;
    if (Platform::RunTool("\"" + dir + "/Microsoft Visual Studio/Installer/vswhere.exe\" -latest -utf8 " + what, out)) return ""; out = Trim(out); return out.substr(0, out.find_first_of("\r\n"));
}

// ---- Visual Studio is controlled from outside through its automation objects, which are found in Windows' table of running objects.
HRESULT Call(IDispatch* d, const wchar_t* name, WORD how, std::vector<_variant_t> args, _variant_t& out) {
    if (!d) return E_POINTER; std::reverse(args.begin(), args.end()); HRESULT hr = E_FAIL;
    for (int i = 0; i < 20; i++) {              // it refuses calls while it is busy
        DISPID id; LPOLESTR n = const_cast<LPOLESTR>(name); hr = d->GetIDsOfNames(IID_NULL, &n, 1, LOCALE_USER_DEFAULT, &id);
        if (SUCCEEDED(hr)) { DISPPARAMS p{}; p.rgvarg = args.data(); p.cArgs = (UINT)args.size(); out.Clear(); hr = d->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, how, &p, &out, nullptr, nullptr); }
        if (hr != RPC_E_CALL_REJECTED && hr != RPC_E_SERVERCALL_RETRYLATER) break; Sleep(100);
    }
    return hr;
}
ComPtr<IDispatch> Member(IDispatch* d, const wchar_t* name) { _variant_t v; ComPtr<IDispatch> r; if (SUCCEEDED(Call(d, name, DISPATCH_PROPERTYGET, {}, v)) && v.vt == VT_DISPATCH) r = v.pdispVal; return r; }
bool SamePath(const wchar_t* a, const fs::path& b) { std::error_code ec; return a && *a && fs::equivalent(fs::path(a), b, ec); }
bool HasProject(IDispatch* studio, const fs::path& home, const std::string& name) {
    auto solution = Member(studio, L"Solution"); _variant_t v; if (SUCCEEDED(Call(solution.Get(), L"FullName", DISPATCH_PROPERTYGET, {}, v)) && v.vt == VT_BSTR && SamePath(v.bstrVal, home / P(name + ".slnx"))) return true;
    auto projects = Member(solution.Get(), L"Projects"); if (FAILED(Call(projects.Get(), L"Count", DISPATCH_PROPERTYGET, {}, v)) || v.vt != VT_I4) return false; const long n = v.lVal;
    for (long i = 1; i <= n && i <= 100; i++) { _variant_t p, f; if (SUCCEEDED(Call(projects.Get(), L"Item", DISPATCH_METHOD | DISPATCH_PROPERTYGET, { _variant_t(i) }, p)) && p.vt == VT_DISPATCH && SUCCEEDED(Call(p.pdispVal, L"FullName", DISPATCH_PROPERTYGET, {}, f)) && f.vt == VT_BSTR && SamePath(f.bstrVal, home / P(name + ".vcxproj"))) return true; }
    return false;
}
ComPtr<IDispatch> FindStudio(const fs::path& home, const std::string& project) {
    ComPtr<IRunningObjectTable> table; ComPtr<IEnumMoniker> all; ComPtr<IBindCtx> ctx; if (FAILED(GetRunningObjectTable(0, &table)) || FAILED(table->EnumRunning(&all)) || FAILED(CreateBindCtx(0, &ctx))) return nullptr;
    for (ComPtr<IMoniker> m; all->Next(1, m.ReleaseAndGetAddressOf(), nullptr) == S_OK;) {
        LPOLESTR name = nullptr; if (FAILED(m->GetDisplayName(ctx.Get(), nullptr, &name))) continue; const bool studio = !wcsncmp(name, L"!VisualStudio.DTE.", 18); CoTaskMemFree(name); if (!studio) continue;
        ComPtr<IUnknown> u; ComPtr<IDispatch> d; if (SUCCEEDED(table->GetObject(m.Get(), &u)) && SUCCEEDED(u.As(&d)) && HasProject(d.Get(), home, project)) return d;
    }
    return nullptr;
}
bool Show(IDispatch* studio, const Code::Place& p) {
    AllowSetForegroundWindow(ASFW_ANY); _variant_t v; bool ok = true;
    if (!p.file.empty()) {
        auto items = Member(studio, L"ItemOperations"); fs::path f = P(p.file); f.make_preferred(); ok = SUCCEEDED(Call(items.Get(), L"OpenFile", DISPATCH_METHOD, { _variant_t(f.c_str()) }, v));
        if (ok && p.line > 0) { auto doc = Member(studio, L"ActiveDocument"); auto sel = Member(doc.Get(), L"Selection"); Call(sel.Get(), L"GotoLine", DISPATCH_METHOD, { _variant_t((long)p.line), _variant_t(false) }, v); }
    }
    auto window = Member(studio, L"MainWindow"); Call(window.Get(), L"Activate", DISPATCH_METHOD, {}, v); return ok;
}
struct { std::string home, project; Code::Place place; ULONGLONG until = 0, next = 0; } waiting;

std::vector<fs::path> Sources(const std::string& home) {
    std::vector<fs::path> r; std::error_code ec; for (const char* d : { "src/game", "src/engine" }) for (fs::recursive_directory_iterator it(P(home) / d, ec), end; !ec && it != end; it.increment(ec)) if (auto x = it->path().extension(); x == ".cpp" || x == ".h") r.push_back(it->path());
    std::sort(r.begin(), r.end()); return r;
}
Code::Place Search(const std::vector<fs::path>& files, const std::string& what, bool wholeWord, std::string* lineText = nullptr) {
    for (auto& f : files) {
        std::string t; if (!ReadTextFile(U8(f), t)) continue;
        for (size_t p = 0; (p = t.find(what, p)) != std::string::npos; p += what.size()) {
            const char next = p + what.size() < t.size() ? t[p + what.size()] : 0, before = p ? t[p - 1] : 0; if (wholeWord && (next == ';' || isalnum((unsigned char)next) || next == '_' || isalnum((unsigned char)before))) continue;
            if (lineText) { const size_t a = t.rfind('\n', p) + 1; *lineText = t.substr(a, t.find('\n', p) - a); } return { U8(f), 1 + (int)std::count(t.begin(), t.begin() + p, '\n') };
        }
    }
    return {};
}
std::string FromConsole(const std::string& s) {        // tools write in the console's character set
    if (s.empty() || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), (int)s.size(), nullptr, 0)) return s; std::wstring w(MultiByteToWideChar(CP_OEMCP, 0, s.data(), (int)s.size(), nullptr, 0), 0); MultiByteToWideChar(CP_OEMCP, 0, s.data(), (int)s.size(), w.data(), (int)w.size()); return fs::path(w).u8string();
}
}

bool Code::HasSource(const std::string& home) { std::error_code ec; return fs::exists(P(home) / "4DSpace.vcxproj", ec) && fs::is_directory(P(home) / "src", ec); }
Code::Place Code::Find(const std::string& home, const std::string& type, bool declaration) {
    const auto files = Sources(home); std::string t = type, line; Place first;
    for (int depth = 0; depth < 5 && !t.empty(); depth++) {
        Place d = Search(files, "struct " + t, true, &line); if (declaration) return d; if (!first.line) first = d;
        for (const char* method : { "::Update(", "::Reflect(" }) if (Place p = Search(files, "void " + t + method, false); p.line) return p;       // the code that runs every frame says most about it
        const size_t c = line.find("struct " + t + " : "); if (!d.line || c == std::string::npos) break; const size_t a = c + t.size() + 10; t = Trim(line.substr(a, line.find_first_of(" {,", a) - a)); if (t == "Component" || t == "Drawable") break;      // written in the class that it extends
    }
    return first;
}
bool Code::Open(const std::string& home, const Place& place, std::string& error, const std::string& project) {
    if (auto s = FindStudio(P(home), project)) { if (Show(s.Get(), place)) return true; error = "Visual Studio is busy, for example with a dialog. Try again."; return false; }
    if (waiting.until > GetTickCount64() && waiting.home == home && waiting.project == project) { waiting.place = place; return true; }       // it is still starting
    const std::string studio = VsWhere("-property productPath"); if (studio.empty()) { error = "Visual Studio was not found. Install it with \"Desktop development with C++\"."; return false; }
    fs::path solution = P(home) / P(project + ".slnx"); std::error_code ec; if (!fs::exists(solution, ec)) solution = P(home) / P(project + ".vcxproj"); solution.make_preferred();
    std::wstring line = L"\"" + P(studio).wstring() + L"\" \"" + solution.wstring() + L"\""; STARTUPINFOW si{ sizeof si }; PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { error = "Visual Studio could not be started."; return false; } CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    waiting = { home, project, place, GetTickCount64() + 900000, 0 };      // the first start may ask some questions first
    return true;
}
void Code::Tick() {
    const ULONGLONG now = GetTickCount64(); if (!waiting.until || now < waiting.next) return; waiting.next = now + 1000; if (now > waiting.until) { waiting.until = 0; return; }
    if (auto s = FindStudio(P(waiting.home), waiting.project); s && Show(s.Get(), waiting.place)) waiting.until = 0;
}
Code::Place Code::FindScript(const std::string& folder, const std::string& type, bool declaration) {
    std::vector<fs::path> files; std::error_code ec; for (fs::recursive_directory_iterator it(P(folder), ec), end; !ec && it != end; it.increment(ec)) if (auto x = it->path().extension(); x == ".cpp" || x == ".h") files.push_back(it->path());
    std::sort(files.begin(), files.end()); if (type.empty()) return {}; if (!declaration) if (const Place p = Search(files, "void " + type + "::", false); p.line) return p; const Place p = Search(files, "struct " + type, true); return p.line ? p : Search(files, "class " + type, true);
}
Code::Place Code::FromMessage(const std::string& home, const std::string& m, const char* folder) {
    const size_t a = m.find(folder), b = m.find('(', a); std::error_code ec; if (a == std::string::npos || b == std::string::npos || m.find('\n', a) < b) return {};
    const std::string f = m.substr(a, b - a); if (f.find("..") != std::string::npos || !fs::exists(P(home + "/" + f), ec)) return {}; return { home + "/" + f, atoi(m.c_str() + b + 1) };
}
std::vector<std::string> Code::Errors(const std::string& log, const std::string& home) {
    std::vector<std::string> r; const std::string root = home + "/";
    for (size_t p = 0; p < log.size();) {
        const size_t e = std::min(log.find('\n', p), log.size()); std::string l = Trim(log.substr(p, e - p)); p = e + 1; const size_t at = std::min(std::min(l.find("error "), l.find("Error:")), l.find("error: ")); if (at == std::string::npos || (l.find(": error ") == std::string::npos && l.find(": fatal error ") == std::string::npos && l.find(": error: ") == std::string::npos && l.find(": fatal error: ") == std::string::npos && l.rfind("error", 0) != 0)) continue;
        if (l.back() == ']') if (const size_t q = l.rfind(" ["); q != std::string::npos) l.resize(q); const size_t end = std::min(l.find(": "), l.size()); for (size_t i = 0; i < end; i++) if (l[i] == '\\') l[i] = '/';
        if (l.size() > root.size() && !_strnicmp(l.c_str(), root.c_str(), root.size())) l.erase(0, root.size()); if (std::find(r.begin(), r.end(), l) == r.end()) r.push_back(l);
    }
    return r;
}

// ---------------------------------------------------------------- building
std::string Code::NewProgram(const std::string& home) { return home + "/obj/next/4DSpace.exe"; }
std::string Code::FindMsBuild(std::string& error) {
    static std::string found; std::error_code ec; if (!found.empty() && fs::exists(P(found), ec)) return found;
    found = VsWhere("-products * -requires Microsoft.Component.MSBuild -find MSBuild\\**\\Bin\\MSBuild.exe"); if (found.empty()) error = "the C++ compiler was not found. Install Visual Studio with \"Desktop development with C++\", or wait if it is being updated."; return found;
}
bool Code::Builder::Run(const std::string& folder, const std::string& where, Steps s, std::string& error) {
    if (process) { error = "It is being built already."; return false; } home = folder; work = where; kind = Scripts; steps = std::move(s); at = 0; all.clear(); begun = GetTickCount64(); return Next(error);
}
bool Code::Builder::Start(const std::string& h, Kind k, std::string& error) {
    if (process) { error = "It is being built already."; return false; } if (!HasSource(h)) { error = "The source code is not here."; return false; } home = h; work = h + "/obj/next"; kind = k; steps.clear(); at = 0; all.clear(); begun = GetTickCount64();
#ifdef _DEBUG
    const std::string config = "Debug";
#else
    const std::string config = "Release";
#endif
    if (kind == Editor) {
        const std::string build = FindMsBuild(error); if (build.empty()) return false;
        const std::string rest = " /m /nologo /nr:false /v:minimal /p:Platform=x64 /p:Configuration=" + config; std::error_code ec; fs::remove(P(NewProgram(home)), ec);
        steps = { { "Building the editor", "\"" + build + "\" \"" + home + "/4DSpace.vcxproj\"" + rest + " /p:NoCompanions=true \"/p:OutDir=" + home + "/obj/next/\"" }, { "Building the Vulkan player", "\"" + build + "\" \"" + home + "/VulkanPlayer.vcxproj\"" + rest } };
    } else steps = { { "Building the web player", "cmd /c python players.py web" }, { "Building the Quest player", "cmd /c python players.py quest" } };
    return Next(error);
}
bool Code::Builder::Next(std::string& error) {
    std::error_code ec; fs::create_directories(P(work), ec); file = work + "/build.log"; doing = steps[at].first;
    SECURITY_ATTRIBUTES sa{ sizeof sa, nullptr, TRUE }; HANDLE out = CreateFileW(P(file).c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, &sa, CREATE_ALWAYS, 0, nullptr); if (out == INVALID_HANDLE_VALUE) { error = "Could not write to " + file; return false; }
    HANDLE none = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ, &sa, OPEN_EXISTING, 0, nullptr); STARTUPINFOW si{ sizeof si }; si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = si.hStdError = out; si.hStdInput = none; PROCESS_INFORMATION pi{};
    std::wstring line = P(steps[at].second).wstring(); HANDLE j = CreateJobObjectW(nullptr, nullptr);
    const BOOL ok = CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS, nullptr, P(home).c_str(), &si, &pi); CloseHandle(out); if (none != INVALID_HANDLE_VALUE) CloseHandle(none);
    if (!ok) { if (j) CloseHandle(j); error = "Could not start: " + steps[at].second; return false; } if (j) AssignProcessToJobObject(j, pi.hProcess); ResumeThread(pi.hThread); CloseHandle(pi.hThread); process = pi.hProcess; job = j; return true;
}
bool Code::Builder::Poll(bool& ok, std::string& log) {
    if (!process || WaitForSingleObject(process, 0) != WAIT_OBJECT_0) return false; DWORD code = 1; GetExitCodeProcess(process, &code); CloseHandle(process); process = nullptr; if (job) CloseHandle(job); job = nullptr;
    std::string text; ReadTextFile(file, text); all += FromConsole(text); ok = code == 0; if (ok && ++at < steps.size()) { std::string e; if (Next(e)) return false; all += "\nerror : " + e + "\n"; ok = false; } log = std::move(all); all.clear(); return true;
}
void Code::Builder::Stop() { if (!process) return; if (job) { TerminateJobObject(job, 1); CloseHandle(job); job = nullptr; } else TerminateProcess(process, 1); CloseHandle(process); process = nullptr; }
double Code::Builder::Seconds() const { return (GetTickCount64() - begun) / 1000.0; }

static fs::path OldProgram() { fs::path p = P(Platform::ExePath()); p.replace_extension(".old.exe"); return p; }
void Code::RemoveOld() { std::error_code ec; fs::remove(OldProgram(), ec); }
bool Code::SwapIn(const std::string& program, std::string& error) {
    const fs::path mine = P(Platform::ExePath()), old = OldProgram(), next = P(program); std::error_code ec; if (!fs::exists(next, ec)) { error = "the new program is missing"; return false; }
    fs::remove(old, ec); fs::rename(mine, old, ec); if (ec) { error = "the old program could not be moved away"; return false; }       // a running program can be renamed, but not overwritten
    fs::copy_file(next, mine, ec); if (ec) { std::error_code back; fs::remove(mine, back); fs::rename(old, mine, back); error = "the new program could not be put in place"; return false; }
    fs::path a = next, b = mine; a.replace_extension(".pdb"); b.replace_extension(".pdb"); fs::copy_file(a, b, fs::copy_options::overwrite_existing, ec); fs::copy(next.parent_path() / "sdk", mine.parent_path() / "sdk", fs::copy_options::overwrite_existing | fs::copy_options::recursive, ec); return true;       // for debugging and for C++ scripts, so it may fail
}
