// Files that scenes refer to by name: <root>/scripts, prefabs, materials and textures.
#pragma once
#include <string>
#include <vector>

namespace Assets {
void SetRoot(const std::string& folder);       // the project's assets folder, or the folder of a built game
const std::string& Root();
bool SafeName(const std::string& name);        // names come from scene files, so they must not leave their folder
std::vector<std::string> List(const std::string& folder, const std::vector<std::string>& extensions, bool keepExtension);   // sorted, relative to the folder
bool IsImage(const std::string& path);         // by extension
}
