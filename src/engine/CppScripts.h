// C++ scripts of a project. On Windows they are a library that the editor compiles from <assets>/scripts/*.cpp and loads while it runs;
// built games find it as Scripts.dll. On the web and the Quest they are part of the program. See src/4DSpace.h for what scripts can use.
#pragma once
#include <functional>
#include <string>
#include <vector>

namespace CppScripts {
bool Load(const std::string& library, std::string& error);     // no component of an older one may exist any more
void Unload(); bool Loaded();
const std::vector<std::string>& Types();                        // the components of the library
bool Guarded(const std::function<void()>& f, std::string& problem);    // false when a script crashed; `problem` then says how and where. With a debugger, that one gets the crash.
}
