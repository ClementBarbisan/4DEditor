// Copies of a prefab that follow it. Everything works on saved objects (JSON), and only the editor uses it: scenes hold complete objects, so games need none of this.
// The topmost object of a copy has "prefab": its name, "changed": what is different here on purpose, and "without": parts that were deleted here.
// Every object of the copy has "part": the id that it has in the prefab, and its own "changed". Objects without a part were added to the copy.
#pragma once
#include "Json.h"
#include <string>
#include <vector>

namespace Prefabs {
const Json* Find(const std::string& name);                      // the prefab as saved objects have it, or null. It is kept until Forget
void Forget();                                                  // reads files again
std::vector<std::string> List();
void Link(Json& object, const std::string& name);               // `object` is the contents of the prefab: makes it a copy
void Unpack(Json& object, bool completely);                     // `object` is a copy: makes it an ordinary object that looks the same. Prefabs inside the prefab become copies of their own, unless completely
void Mark(Json& sceneOrObject);                                 // writes down what differs from the prefabs
bool Sync(Json& sceneOrObject);                                 // brings everything else up to date; returns whether something changed
struct Change { uint64_t part; std::string object, what; };     // what: "Collider/Radius", "position", "+Light", "-Light", "+object", "-object"
std::vector<Change> Changes(const Json& object);                // of a marked copy. What was added or deleted together counts once
void Revert(Json& object, const Change* only = nullptr);        // of a marked copy; all of them without `only`. Call Sync for the whole scene afterwards
bool Write(const std::string& name, Json& object, std::string& error);         // makes the prefab like this copy, or a new one. Other prefabs that contain it follow
bool Apply(Json& object, const std::vector<Change>& only, std::string& error); // puts just these changes of a marked copy into its prefab; the copy keeps the others as its own
bool Replace(const std::string& name, Json contents, std::string& error);      // the contents themselves, as the prefab editor has them: every object keeps its id, so that copies know their parts again
bool Contains(const std::string& outer, const std::string& name);              // also when both are the same, or through others
}
