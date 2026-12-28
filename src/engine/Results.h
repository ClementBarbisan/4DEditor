// Text files that a game writes for people to read afterwards, such as the results of an experiment.
// Scripts choose only the name; the folder is decided here, so a scene from elsewhere cannot touch other files.
#pragma once
#include <string>

namespace Results {
void SetFolder(const std::string& folder, const std::string& fallback = "");     // the fallback is used when the folder cannot be written
std::string DocumentsFolder(const std::string& title);                           // Windows: a fallback for games in a protected place
std::string Folder();                                                            // where the files are, for people
bool GoodName(const std::string& name);                                          // "Name.csv", .txt or .json, without folders
std::string New(const std::string& name);                                        // "Name 2026-12-28 17-45-03.csv", a name that is not used yet
bool Add(const std::string& name, const std::string& line, std::string& error);  // adds a line at the end; it is on the disk afterwards
}
