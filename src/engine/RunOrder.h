// Which scripts go first, for the whole project. It is kept in <assets>/order.json. Lower numbers go first; everything without a number has 0.
// Counts for Awake, OnEnable, Start, OnInput, Update and OnDisable. With equal numbers the order of the Hierarchy and the Inspector decides.
#pragma once
#include <string>
#include <utility>
#include <vector>

struct Component;
namespace RunOrder {
struct Table {
    std::vector<std::pair<std::string, int>> steps;              // "Player" for C++ and built-in components, "Gun.lua" for Lua
    const int* Find(const std::string& name) const; void Set(const std::string& name, int number); void Remove(const std::string& name);
    std::string Save() const; bool Load(const std::string& text, std::string& error);
};
constexpr int kMost = 10000;
const Table& Project(); void LoadProject(); bool SaveProject(const Table& t);
std::string NameOf(const Component& c);                          // what it is called in the table
int Of(Component& c);
void Sort(std::vector<Component*>& all);
}
