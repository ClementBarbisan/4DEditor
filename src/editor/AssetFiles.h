// Copying files of the project, taking in files from elsewhere, and new folders. Works on files only.
#pragma once
#include <string>
#include <vector>

namespace AssetFiles {
std::string FolderFor(const std::string& file);        // which folder of a project holds such files, by the ending: "scripts". Empty for files that the editor does not know
// Copies a file into `folder` and returns where it is now, or nothing. A name that is taken gets a number. Scenes and C++ classes carry their name inside, which follows.
std::string CopyInto(const std::string& file, const std::string& folder, std::string& error);
std::string Duplicate(const std::string& fileOrFolder, std::string& error);       // next to it
std::string NewFolder(const std::string& in, std::string& error);
std::vector<std::string> Destinations(const std::string& fileOrFolder);           // the folders it can move to, where files of its kind are found
bool Within(const std::string& path, const std::string& folder);                  // the folder itself, or something below it
}
