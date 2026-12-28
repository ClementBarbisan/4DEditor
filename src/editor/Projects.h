// A project is a folder that contains a folder "assets". The editor itself lives somewhere else: its "home" has the
// folders platforms/ (what games consist of) and samples/ (the example project).
#pragma once
#include <string>
#include <vector>

namespace Projects {
bool Exists(const std::string& folder);
bool Create(const std::string& folder, bool samples, const std::string& home, std::string& error);   // the folder may exist, but may not be a project yet
std::vector<std::string> Recent(const std::string& home);                                            // the last opened one first
void Remember(const std::string& home, const std::string& folder); void Forget(const std::string& home, const std::string& folder);
std::string NameOf(const std::string& folder); std::string Clean(const std::string& path);           // absolute, with forward slashes
}

// The window with the known projects and the form for a new one. The editor starts with it when there is no project.
struct ProjectWindow {
    std::string home, chosen;                  // chosen: the project to open
    void Open(bool creating); void Popup();    // inside of the editor
    void Screen();                             // fills the whole window
private:
    char name[128] = "My Game", location[512] = ""; bool samples = false, open = false, creating = false, listed = false; std::string error, missing; std::vector<std::string> recent;
    void Contents(); void Pick(const std::string& folder); void Reset();
};
