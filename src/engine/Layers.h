// Which collision layers collide with each other, for the whole project. It is kept in <assets>/layers.json. Without that file everything
// collides. A collider can leave out more layers by itself, see Collider::passes. Names are compared without regard to case.
#pragma once
#include <string>
#include <utility>
#include <vector>

namespace Layers {
struct Table {
    std::vector<std::string> names;                              // without "Default", which is always there
    std::vector<std::pair<std::string, std::string>> apart;      // these do not collide
    bool Collide(const std::string& a, const std::string& b) const; void Set(const std::string& a, const std::string& b, bool collide);
    bool Has(const std::string& name) const; void Add(const std::string& name); void Remove(const std::string& name);
    std::string Save() const; bool Load(const std::string& text, std::string& error);
};
const Table& Project(); const Table& Current();                 // Current: with the changes of scripts
void LoadProject(); bool SaveProject(const Table& t);            // SaveProject: also makes it the current one
inline bool Collide(const std::string& a, const std::string& b) { auto& t = Current(); return t.apart.empty() || t.Collide(a, b); }
void Set(const std::string& a, const std::string& b, bool collide); void Restore();      // for scripts, until Restore
}
