#include "Layers.h"
#include "Assets.h"
#include "Json.h"
#include "Log.h"
#include "Scene.h"
#include <algorithm>

namespace {
Layers::Table s_project, s_current;
const char* Full(const std::string& n) { return n.empty() ? "Default" : n.c_str(); }
bool Same(const std::string& a, const std::string& b) { return !_stricmp(Full(a), Full(b)); }
bool Pair(const std::pair<std::string, std::string>& p, const std::string& a, const std::string& b) { return (Same(p.first, a) && Same(p.second, b)) || (Same(p.first, b) && Same(p.second, a)); }
std::string File() { return Assets::Root() + "/layers.json"; }
}
namespace Layers {
bool Table::Collide(const std::string& a, const std::string& b) const { return std::none_of(apart.begin(), apart.end(), [&](auto& p) { return Pair(p, a, b); }); }
void Table::Set(const std::string& a, const std::string& b, bool collide) { apart.erase(std::remove_if(apart.begin(), apart.end(), [&](auto& p) { return Pair(p, a, b); }), apart.end()); if (!collide) apart.push_back({ Full(a), Full(b) }); }
bool Table::Has(const std::string& n) const { return Same(n, "") || std::any_of(names.begin(), names.end(), [&](auto& x) { return Same(x, n); }); }
void Table::Add(const std::string& n) { if (!Has(n)) names.push_back(n); }
void Table::Remove(const std::string& n) { names.erase(std::remove_if(names.begin(), names.end(), [&](auto& x) { return Same(x, n); }), names.end()); apart.erase(std::remove_if(apart.begin(), apart.end(), [&](auto& p) { return Same(p.first, n) || Same(p.second, n); }), apart.end()); }
std::string Table::Save() const {
    Json j = Json::MakeObject(), a = Json::MakeArray(), b = Json::MakeArray(); for (auto& n : names) a.arr.push_back(n);
    for (auto& p : apart) { Json x = Json::MakeArray(); x.arr.push_back(p.first); x.arr.push_back(p.second); b.arr.push_back(std::move(x)); } j.Set("layers", std::move(a)); j.Set("apart", std::move(b)); return j.Dump();
}
bool Table::Load(const std::string& text, std::string& error) {
    Json j; if (!Json::Parse(text, j, error)) return false; Table t; if (auto* a = j.Find("layers")) for (auto& n : a->arr) if (n.type == Json::String && !n.str.empty()) t.Add(n.str);
    if (auto* b = j.Find("apart")) for (auto& p : b->arr) if (p.arr.size() == 2 && p.arr[0].type == Json::String && p.arr[1].type == Json::String) t.Set(p.arr[0].str, p.arr[1].str, false); *this = std::move(t); return true;
}
const Table& Project() { return s_project; }
const Table& Current() { return s_current; }
void LoadProject() { Table t; std::string text, e; if (ReadTextFile(File(), text) && !t.Load(text, e)) LOG_ERROR("layers.json is damaged, so all layers collide: %s", e.c_str()); s_project = s_current = std::move(t); }
bool SaveProject(const Table& t) { s_project = s_current = t; if (WriteTextFile(File(), t.Save())) return true; LOG_ERROR("Could not save %s", File().c_str()); return false; }
void Set(const std::string& a, const std::string& b, bool collide) { s_current.Set(a, b, collide); }
void Restore() { s_current = s_project; }
}
