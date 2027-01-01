// Work on objects of a scene that needs no window: copies in the clipboard, the way down to the floor, and one change for several objects.
#pragma once
#include "../engine/Json.h"
#include "../engine/Scene.h"
struct Collider;
#include <string>
#include <vector>

namespace ObjectTools {
std::string Copy(const std::vector<GameObject*>& objects, const std::string& sceneFile);          // as text, which other scenes and other editors understand
bool IsCopy(const std::string& text);
// parent: null for the top of the scene. Objects stay where they were in the scene, also below another parent.
std::vector<GameObject*> Paste(Scene& scene, const std::string& text, const std::string& sceneFile, GameObject* parent);
uint64_t ParentOf(const std::string& text, const std::string& sceneFile);       // where the copied objects were, 0 if that was another scene

// How far the object, with everything below it, is above what is under it. Negative if it is sunk in a little. False if there is no collider below.
bool FloorBelow(const Scene& scene, const GameObject& o, float& gap);
// The points of the object and of everything below it, as steps from its position. With them, the place where it touches a surface without sinking in.
std::vector<Vec4> Outline(const GameObject& o);
Vec4 PlaceOn(const std::vector<Vec4>& outline, const Vec4& point, const Vec4& normal);

// A box or ball around the meshes of the object and of everything below it, `margin` larger on every side. False if there are none, or if the shape is another one.
bool FitCollider(const GameObject& o, Collider& c, float margin);
const GameObject* SolidBelow(const GameObject& o);                     // the first object below it that other things bump into, or null

// One component as text, for the clipboard. References to objects are only kept within the same scene.
std::string CopyComponent(Component& c, const std::string& sceneFile);
std::string CopiedType(const std::string& text);                       // the type of the component in the text, empty if there is none
Component* PasteComponent(GameObject& o, const std::string& text, const std::string& sceneFile);       // as a new one; null if there is no such type
bool PasteValues(Component& c, const std::string& text, const std::string& sceneFile);                 // into one of the same type

Json FieldsOf(Component& c);
bool Patch(const Json& before, const Json& after, Json& other);        // makes the same change to `other`; of vectors only the numbers that changed
void Change(Component& c, const Json& before, const Json& after);
bool Matches(const GameObject& o, const std::string& search);          // "wall tag:Enemy component:Collider": part of its name, its tag and a component, whichever are given. c: is short for component:
Component* Like(GameObject& o, const GameObject& model, const Component& c);    // the same component of another object: the second Collider for the second Collider
}
// The Scale row of the Inspector, for one or more objects. With the lock on, all four axes keep their proportions, each object its own.
bool ScaleField(const std::vector<Vec4*>& scales, bool& lock, bool differs);
// Draws fields as the Inspector does, in the current window. Returns whether one was changed. For tests.
bool DrawFields(const std::function<void(Visitor&)>& reflect);
