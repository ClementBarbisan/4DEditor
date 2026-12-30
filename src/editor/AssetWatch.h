// Notices files that were copied into the project with Explorer or another program and that the engine cannot use as they are.
#pragma once
#include <map>
#include <set>
#include <string>
#include <vector>

class AssetWatch {
public:
    enum Kind { Model, Sound, Elsewhere };      // a 3D model, a sound to convert, or a file that is outside of the folder for its kind
    struct Item { std::string path; Kind kind; bool early = false; };      // early: it was there before the project had a record, so it may have been imported by hand
    ~AssetWatch() { Close(); }
    void Open(const std::string& assets, const std::string& record);       // record: the file that remembers what was converted, so that it happens once
    void Close();
    std::vector<Item> Look();                   // about once a second. Empty until nothing has changed for one call: then the copying is over
    bool Begin(const std::string& path);        // before converting. A file that crashes the editor is not tried again at the next start. False: it is still being written
    void Done(const std::string& path, const std::string& made);       // made: what it became. Empty: it failed, and is tried again once something changes next to it
private:
    struct Known { double size = 0; std::string hash, made; };
    std::string assets, record, last; void* change = nullptr; bool opened = false, settled = false, first = true, fresh = false;       // fresh: there was no record yet
    std::map<std::string, Known> known;                // by the place below assets
    std::map<std::string, std::string> seen;           // files that need nothing, as they were then
    std::set<std::string> before;                      // what was elsewhere already when the project was opened. The user may want it there
    std::map<std::string, std::string> state; void Save() const; std::string Short(const std::string& path) const;
};
