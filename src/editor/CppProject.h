// The C++ scripts of a project as a Visual Studio project of their own: <project>/Scripts.vcxproj, written by the editor and compiled into obj/scripts.
#pragma once
#include "Code.h"
#include <string>
#include <vector>

namespace CppProject {
std::vector<std::string> Files(const std::string& root);        // .cpp files below assets/scripts, relative to it
bool GoodName(const std::string& name);                         // for a script: also a name that C++ allows
std::string Header(const std::string& name); std::string Source(const std::string& name);       // a new script: Name.h and Name.cpp
std::vector<std::string> TypesIn(const std::string& file);      // the components that a file registers with SCRIPT
std::string State(const std::string& root);                     // changes whenever compiling again could give something else
// Lets scripts include each other: #include "Player.h" works for every Player.cpp that has no Player.h of its own. Fails if two include each other that way.
bool WriteHeaders(const std::string& root, std::string& error);
bool Write(const std::string& root, std::string& error);        // the project files; they stay as they are if nothing changed
std::string Library(const std::string& root, bool game);        // where the result is; game: optimized, for a finished game
bool Steps(const std::string& root, bool game, Code::Builder::Steps& steps, std::string& error);        // compiles for Windows
bool PlayerSteps(const std::string& home, const std::string& root, bool quest, bool vulkan, Code::Builder::Steps& steps, std::string& player, std::string& error);     // a web or Quest player that contains the scripts; player: where it will be
std::string Work(const std::string& root);                      // the folder for everything made from the scripts
}
