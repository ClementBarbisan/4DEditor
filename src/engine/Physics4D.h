// 4D rigid body simulation: hyperspheres, oriented hyperboxes, convex shapes and the terrain heightfield.
#pragma once
#include <functional>
#include "Components.h"
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

// Questions about the colliders of a scene as they are now. Colliders of disabled or destroyed objects are left out.
struct QueryFilter {
    std::vector<const GameObject*> ignore;     // together with everything below them
    bool triggers = false;                     // also report trigger colliders
    std::string layers, notLayers;             // names of collision layers with commas between them: only these, all but these
    const Collider* as = nullptr;              // leaves out what this one passes through
};
struct RayHit { GameObject* object = nullptr; Vec4 point, normal; float distance = 0; };
// Hits along a line, nearest first, at most one per object. With a radius, a ball is swept instead of a point.
// Colliders that already contain the start are not hit, so a ray may start inside the object that sends it.
std::vector<RayHit> RaycastAll(const Scene& scene, const Vec4& from, const Vec4& dir, float maxDistance, float radius = 0, const QueryFilter& filter = {});
bool Raycast(const Scene& scene, const Vec4& from, const Vec4& dir, float maxDistance, RayHit& hit, float radius = 0, const QueryFilter& filter = {});
// Only the ground of one object with a terrain, with or without a Collider.
bool RaycastTerrain(const GameObject& o, const Vec4& from, const Vec4& dir, float maxDistance, RayHit& hit);
std::vector<GameObject*> OverlapSphere(const Scene& scene, const Vec4& center, float radius, const QueryFilter& filter = {});
std::vector<GameObject*> OverlapBox(const Scene& scene, const Vec4& center, const Vec4& size, const Mat4& rotation, const QueryFilter& filter = {});
// Objects whose collider touches this one, triggers included. A gap of up to a centimetre counts as touching.
std::vector<GameObject*> Touching(const Scene& scene, const GameObject& o);
bool AreTouching(const Scene& scene, const GameObject& a, const GameObject& b);

// The solid things of a scene as they are now, for many questions in a row, such as those of the search for a way.
class CollisionSpace {
public:
    CollisionSpace(const Scene& scene, const QueryFilter& filter = {}, bool moving = false);       // moving: also what physics moves
    ~CollisionSpace();
    void Around(const Vec4& center, float reach);          // the next questions are about places within reach of this one only, which is much faster
    bool Clear(const Vec4& p, float radius) const;         // whether a ball fits there
    bool Free(const Vec4& from, const Vec4& to, float radius) const;       // whether it can move there in a straight line
    // Whether something is between two places. What contains one of them does not count, nor the two objects with everything below them. `inside`: asks for this place instead of `to`.
    bool Blocked(const Vec4& from, const Vec4& to, const GameObject* a = nullptr, const GameObject* b = nullptr, const Vec4* inside = nullptr) const;
    bool Below(const Vec4& from, const Vec4& down, float distance, RayHit& hit) const;
private:
    struct Data; std::unique_ptr<Data> d;
};

struct ContactMemory;
class Physics4D {
public:
    void Reset() { accumulator = 0; touching.clear(); triggers.clear(); places.clear(); memory.reset(); }
    void Update(Scene& scene, float dt);       // advances in fixed steps and reports new collisions
    void Step(Scene& scene, float h);
    int bodyCount = 0, contactCount = 0;
private:
    float accumulator = 0;
    // Where objects that physics does not move were last time. The difference is the speed with which a script moves them, so that they push and carry.
    struct Place { Vec4 pos; Mat4 rot; Vec4 vel; Bivec ang; bool seen = true; }; std::unordered_map<uint64_t, Place> places;
    void Follow(Scene& scene, float dt); void Remember(Scene& scene);
    std::set<std::pair<uint64_t, uint64_t>> touching, triggers; Vec4 lastGravity; std::shared_ptr<ContactMemory> memory;
};
