// Saved games: values that a game keeps after it was closed, each under a name. Scripts choose only the name; the folder is decided here.
// On the web they stay in the browser.
#pragma once
#include "Json.h"

namespace Saves {
void SetFolder(const std::string& folder);
std::string GameFolder(const std::string& title);                                  // Windows: in the user's profile, next to the chosen controls
std::string Folder();
bool GoodName(const std::string& name);                                            // letters, digits, space, - and _
bool Write(const std::string& name, const Json& value, std::string& error);        // takes the place of the old one, which is kept if this fails
bool Read(const std::string& name, Json& value, std::string& error);               // false without an error: there is none
bool Delete(const std::string& name);                                              // whether there was one
std::vector<std::string> List();                                                   // sorted
}
