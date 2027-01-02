#include "RunOrder.h"
#include "Assets.h"
#include "Json.h"
#include "Log.h"
#include "Scene.h"
#include "Script.h"
#include <algorithm>
#include <cmath>

namespace {
RunOrder::Table s_table; int s_version = 1; bool s_used = false;
bool Same(const std::string& a, const std::string& b) { return !_stricmp(a.c_str(), b.c_str()); }
std::string File() { return Assets::Root() + "/order.json"; }
void Use(RunOrder::Table t) { s_table = std::move(t); s_version++; s_used = std::any_of(s_table.steps.begin(), s_table.steps.end(), [](auto& s) { return s.second != 0; }); }
}
namespace RunOrder {
const int* Table::Find(const std::string& n) const { for (auto& s : steps) if (Same(s.first, n)) return &s.second; return nullptr; }
void Table::Set(const std::string& n, int number) { number = std::clamp(number, -kMost, kMost); for (auto& s : steps) if (Same(s.first, n)) { s.second = number; return; } steps.push_back({ n, number }); }
void Table::Remove(const std::string& n) { steps.erase(std::remove_if(steps.begin(), steps.end(), [&](auto& s) { return Same(s.first, n); }), steps.end()); }
std::string Table::Save() const { Json j = Json::MakeObject(), o = Json::MakeObject(); for (auto& s : steps) o.Set(s.first, (double)s.second); j.Set("order", std::move(o)); return j.Dump(); }
bool Table::Load(const std::string& text, std::string& error) {
    Json j; if (!Json::Parse(text, j, error)) return false; Table t;
    if (auto* o = j.Find("order")) for (auto& [name, v] : o->obj) if (!name.empty() && v.type == Json::Number && std::isfinite(v.num)) t.Set(name, (int)std::clamp(v.num, (double)-kMost, (double)kMost));
    *this = std::move(t); return true;
}
const Table& Project() { return s_table; }
void LoadProject() { Table t; std::string text, e; if (ReadTextFile(File(), text) && !t.Load(text, e)) LOG_ERROR("order.json is damaged, so scripts run in the usual order: %s", e.c_str()); Use(std::move(t)); }
bool SaveProject(const Table& t) { Use(t); if (WriteTextFile(File(), t.Save())) return true; LOG_ERROR("Could not save %s", File().c_str()); return false; }
std::string NameOf(const Component& c) { if (auto* l = dynamic_cast<const LuaScript*>(&c)) return l->script; return c.TypeName(); }
int Of(Component& c) { if (c.orderSeen != s_version) { auto* n = s_table.Find(NameOf(c)); c.order = n ? *n : 0; c.orderSeen = s_version; } return c.order; }
void Sort(std::vector<Component*>& all) { if (s_used) std::stable_sort(all.begin(), all.end(), [](Component* a, Component* b) { return Of(*a) < Of(*b); }); }
}
