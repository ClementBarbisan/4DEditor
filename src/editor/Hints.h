// What the Inspector says about a field while the mouse rests on its name: the comment that is written next to the variable in a script, or the text of the reference.
#pragma once
#include <map>
#include <string>
#include <vector>

struct Component;
namespace Hints {
using Map = std::map<std::string, std::string>;               // from the name of a field to what is written about it
// For a C++ script. A comment counts behind a variable, in the lines right above it, or in the same places of its line in Reflect.
Map InCpp(const std::string& type, const std::vector<std::string>& files);
Map InLua(const std::string& text);                           // for the values in `properties`
Map InShader(const std::string& text);
std::string For(Component& c, const std::string& field);      // reads the files of the project again when they have changed
std::string ForObject(const std::string& field); std::string ForScene(const std::string& field); std::string ForLook(const std::string& field);
}
