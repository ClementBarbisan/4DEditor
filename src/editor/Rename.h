// Gives an asset or a folder of assets another name or another place, and changes every file of the project that refers to it.
// Works on files only; the editor brings what it has open up to date afterwards.
#pragma once
#include <functional>
#include <string>
#include <utility>
#include <vector>

struct Json;
struct Rename {
    enum Kind { Scene, Script, Material, Texture, Shader, Model, Sound, Animation, States, Prefab, Cpp, Terrain }; enum Purpose { NewName, NewPlace, Removal };
    struct Mention { std::string file; int line = 0; std::string before, after; bool change = true; };     // a line of a script with the name in quotes. Scripts can mean anything by it, so the user decides
    std::string path, name, ending;                 // the file, its name without the ending, and the ending
    bool folder = false; std::vector<int> kinds;    // what refers to it. Empty: nothing does
    std::string into;                               // the folder it moves to; empty: it stays where it is. For NewPlace, set it before Problem and Apply
    std::string from, to;                           // as other files write it, for example "Walls/Brick.png"
    std::vector<std::pair<std::string, int>> users; // files of the project that refer to it, and how often
    std::vector<Mention> mentions; std::vector<std::string> notes;       // notes: values of scripts that could be meant

    using Reader = std::function<bool(const std::string& path, std::string& text)>;                        // for scripts: what is open and not saved comes first
    bool Look(const std::string& file, std::string& error, const Reader& read = nullptr, Purpose purpose = NewName);                  // finds out all of the above, changes nothing
    std::string Problem(const std::string& newName) const;                                                 // why it cannot have this name, or empty
    bool Apply(const std::string& newName, std::string& error);                                            // all or nothing
    // After Apply, for what is in memory:
    std::string newPath;
    bool Map(int kind, std::string& name) const;    // whether it was this one, and its name now
    bool MapClip(std::string& clip) const;          // of a model: "Robot/Walk"
    std::string MapPath(const std::string& path) const;
    int Patch(Json& sceneOrObject);                 // returns how many places changed
    std::string PatchScene(const std::string& text, bool itself);          // itself: this scene is the one that has a new name
    int PatchFile(const std::string& path, std::string& text);             // by its ending

private:
    std::vector<std::string> Files() const; std::string Dir() const; std::string Written(const std::string& file) const; void SetTo(const std::string& newName);
};
