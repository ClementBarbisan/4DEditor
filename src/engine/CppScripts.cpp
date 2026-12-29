#include "CppScripts.h"
#include "Scene.h"
#include <windows.h>
#include <dbghelp.h>
#include <malloc.h>
#include <cstdlib>
#include <filesystem>
#pragma comment(lib, "dbghelp.lib")

// Objects pass between the program and the library, so both have to use the same memory. See Library.cpp.
extern "C" void* FourDSpaceNew(size_t n) { return ::operator new(n, std::nothrow); }
extern "C" void FourDSpaceFree(void* p) { ::operator delete(p); }

namespace {
HMODULE library = nullptr; std::vector<std::string> types; size_t firstType = 0;

// Where in the scripts it happened: the innermost place that belongs to the library.
std::string Where(CONTEXT context) {
    const HANDLE process = GetCurrentProcess(); static bool ready = false; if (!ready) { SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS); ready = SymInitialize(process, nullptr, TRUE); } else SymRefreshModuleList(process); if (!ready) return "";
    STACKFRAME64 f{}; f.AddrPC.Offset = context.Rip; f.AddrStack.Offset = context.Rsp; f.AddrFrame.Offset = context.Rbp; f.AddrPC.Mode = f.AddrStack.Mode = f.AddrFrame.Mode = AddrModeFlat;
    for (int i = 0; i < 64 && StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, GetCurrentThread(), &f, &context, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr) && f.AddrPC.Offset; i++) {
        if (!library || SymGetModuleBase64(process, f.AddrPC.Offset) != (DWORD64)library) continue;
        const DWORD64 at = f.AddrPC.Offset - (i ? 1 : 0);       // callers: the call itself, not the line after it
        IMAGEHLP_LINE64 line{ sizeof line }; DWORD offset = 0; if (!SymGetLineFromAddr64(process, at, &offset, &line)) continue;
        std::string file = line.FileName, name; for (char& c : file) if (c == '\\') c = '/'; const size_t s = file.find("/assets/scripts/"); if (s == std::string::npos) continue;      // a function of the standard library inside of it
        alignas(SYMBOL_INFO) char space[sizeof(SYMBOL_INFO) + 256] = {}; auto* symbol = (SYMBOL_INFO*)space; symbol->SizeOfStruct = sizeof(SYMBOL_INFO); symbol->MaxNameLen = 255; if (SymFromAddr(process, at, nullptr, symbol)) name = std::string(" in ") + symbol->Name;
        return file.substr(s + 1) + "(" + std::to_string(line.LineNumber) + "): error" + name;
    }
    return "";
}
int Crashed(EXCEPTION_POINTERS* e, std::string* problem) {
    if (IsDebuggerPresent()) return EXCEPTION_CONTINUE_SEARCH; const DWORD code = e->ExceptionRecord->ExceptionCode; if (code == EXCEPTION_BREAKPOINT) return EXCEPTION_CONTINUE_SEARCH;
    std::string what = "an error with the code " + std::to_string(code);
    if (code == EXCEPTION_ACCESS_VIOLATION) { const ULONG_PTR at = e->ExceptionRecord->ExceptionInformation[1]; what = at < 65536 ? "it used a pointer that is null" : "it used memory that does not belong to it, such as an object that no longer exists"; }
    else if (code == EXCEPTION_STACK_OVERFLOW) what = "functions call each other without end"; else if (code == EXCEPTION_INT_DIVIDE_BY_ZERO) what = "a division of whole numbers by zero"; else if (code == 0xE06D7363) what = "it threw something that nobody caught";
    const std::string where = code == EXCEPTION_STACK_OVERFLOW ? "" : Where(*e->ContextRecord); *problem = (where.empty() ? "A C++ script crashed" : where) + ": " + what; return EXCEPTION_EXECUTE_HANDLER;
}
// Looks where it was thrown while the calls are still there, and leaves it to the catch below.
int Thrown(EXCEPTION_POINTERS* e, std::string* where) { if (e->ExceptionRecord->ExceptionCode == 0xE06D7363) *where = Where(*e->ContextRecord); return EXCEPTION_CONTINUE_SEARCH; }
void Watched(const std::function<void()>& f, std::string* where) { __try { f(); } __except (Thrown(GetExceptionInformation(), where)) {} }
bool Inner(const std::function<void()>& f, std::string* problem) { std::string where; try { Watched(f, &where); return true; } catch (const std::exception& e) { *problem = (where.empty() ? "A C++ script stopped with an error" : where) + ": " + e.what(); return false; } }
bool Outer(const std::function<void()>& f, std::string* problem) {
    __try { return Inner(f, problem); }
    __except (Crashed(GetExceptionInformation(), problem)) { if (GetExceptionCode() == EXCEPTION_STACK_OVERFLOW) _resetstkoflw(); return false; }
}
}

bool CppScripts::Loaded() { return library != nullptr; }
const std::vector<std::string>& CppScripts::Types() { return types; }
bool CppScripts::Guarded(const std::function<void()>& f, std::string& problem) { return Outer(f, &problem); }
void CppScripts::Unload() {
    if (!library) return; auto& all = ComponentTypes(); all.resize(std::min(firstType, all.size()), {}); types.clear(); FreeLibrary(library); library = nullptr;
}
bool CppScripts::Load(const std::string& path, std::string& error) {
    Unload(); auto& all = ComponentTypes(); firstType = all.size(); auto file = std::filesystem::u8path(path); file.make_preferred(); std::string problem;
    if (!Guarded([&] { library = LoadLibraryW(file.c_str()); }, problem)) { all.resize(firstType, {}); error = problem; return false; }
    if (!library) { const DWORD code = GetLastError(); all.resize(firstType, {}); error = "Windows could not load " + path + " (error " + std::to_string(code) + ")"; return false; }
    auto fail = [&](const std::string& e) { error = e; Unload(); return false; };
    auto* ready = (int (*)())GetProcAddress(library, "FourDSpaceReady"); if (!ready || !Guarded([&] { if (!ready()) problem = "x"; }, problem) || !problem.empty()) return fail("the scripts were compiled for another version of 4DSpace");
    for (size_t i = firstType; i < all.size(); i++) {
        const std::string name = all[i].name; for (size_t k = 0; k < i; k++) if (all[k].name == name) return fail("there are two components named " + name + "; choose another name for the script");
        if (!Guarded([&] { auto c = all[i].create(); WriteFields([&](Visitor& v) { c->Reflect(v); }); }, problem)) return fail(name + " cannot be made. " + problem);
        types.push_back(name);
    }
    return true;
}
