// Finding a way through four dimensions: around walls, also by going past them along W.
#pragma once
#include "Components.h"

struct PathOptions {
    float radius = 0.4f, height = 1.8f, step = 0.4f, cell = 0.75f;     // step: how high it can climb at once; cell: how closely it looks, smaller finds narrower gaps and takes longer
    bool fly = false, alongW = true;                                   // fly: through the air, without ground below
    int most = 6000;                                                   // places to look at before it gives up
    std::vector<const GameObject*> ignore; const Collider* as = nullptr;       // as: goes through what this one passes through
};
struct Path { std::vector<Vec4> points; bool complete = false; int looked = 0; };       // points: from the start to the end, corners only. Not complete: it ends at the closest place that can be reached
// What physics moves does not count as an obstacle. Points are as high above the ground as `from` is.
Path FindPath(const Scene& scene, const Vec4& from, const Vec4& to, const PathOptions& options = {});

// Walks or flies its object to another one or to a place, and finds the way there.
struct Navigator : Component {
    enum { Walk, Fly };
    std::string target; float speed = 3, stop = 1.5f, notice = 0; int movement = Walk; bool alongW = true, turn = true;        // stop: how close is close enough; notice: only follows targets nearer than this, 0: always
    float radius = 0.4f, height = 1.8f, step = 0.4f, cell = 0.75f;
    // runtime
    void GoTo(const Vec4& place); void GoTo(GameObject& o); void Stop();       // take the place of `target`
    bool IsGoing() const { return going; } FORMERLY("IsGoing") bool Going() const { return going; } const Path& Way() const { return path; } Vec4 Goal() const { return goal; }
    const char* TypeName() const override; void Reflect(Visitor& v) override; void Start(Scene& s) override; void Update(Scene& s, float dt) override;
private:
    enum { ByName, Place, Object, Nowhere } aim = ByName; uint64_t object = 0; Vec4 place, goal, sought, last; Path path; size_t next = 0; int tries = 0; float wait = 0, stuck = 0, hop = 0; bool going = false, arrived = false, told = false, moved = false;
    bool Aim(Scene& s); void Move(Scene& s, const Vec4& speed4, float dt, const Vec4& up);
};
