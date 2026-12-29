// Compiled into the library that a project's C++ scripts become on Windows, never into the engine. It connects the library with the
// program that loads it: the editor, or a game under any name. All functions of the engine are the program's own.
#include "4DSpace.h"
#include <windows.h>
#include <delayimp.h>
#include <new>
#pragma comment(lib, "delayimp.lib")

extern "C" void* FourDSpaceNew(size_t n); extern "C" void FourDSpaceFree(void* p);
void* operator new(size_t n) { if (void* p = FourDSpaceNew(n)) return p; throw std::bad_alloc(); }
void* operator new[](size_t n) { return ::operator new(n); }
void operator delete(void* p) noexcept { if (p) FourDSpaceFree(p); }
void operator delete[](void* p) noexcept { if (p) FourDSpaceFree(p); }
void operator delete(void* p, size_t) noexcept { if (p) FourDSpaceFree(p); }
void operator delete[](void* p, size_t) noexcept { if (p) FourDSpaceFree(p); }

static FARPROC WINAPI Connect(unsigned what, PDelayLoadInfo info) { return what == dliNotePreLoadLibrary && !_stricmp(info->szDll, "4DSpace.exe") ? (FARPROC)GetModuleHandleW(nullptr) : nullptr; }
extern "C" const PfnDliHook __pfnDliNotifyHook2 = Connect;
extern "C" __declspec(dllexport) int FourDSpaceReady() { return SUCCEEDED(__HrLoadAllImportsForDll("4DSpace.exe")); }
