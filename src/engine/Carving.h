// Holes that are knocked into an object while the game runs. Nothing has to be made beforehand: the surface of the model itself is cut, in all four dimensions.
#pragma once
#include "Scene.h"
#include <memory>
#include <set>

struct Carvable : Component {
    float size = 1, breakSpeed = 8;             // size: how wide a hole is, in units. breakSpeed: something that hits at least this fast makes one; 0: only scripts do
    int debris = 4; float force = 3, debrisSeconds = 8;       // debris: into how many pieces the cut out part breaks. debrisSeconds: 0: they stay
    Vec4 inside{ 0.45f, 0.42f, 0.4f, 1 };       // the color of the broken surfaces
    int most = 64;                              // more holes than that are not made
    Carvable(); ~Carvable();
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
    void Start(Scene& s) override;
    void Update(Scene& s, float dt) override;
    void OnCollision(Scene& s, GameObject& other) override;

    // Makes a hole. The work is done beside the game, so it appears a moment later; then the object fires the event "carve" with the place.
    // With a direction, such as that of a shot, it is made where the line through `at` first meets the surface, and nothing happens if it passes through an opening.
    // In a game with others everyone gets it when the object has a NetworkObject.
    void Carve(Scene& s, const Vec4& at, const Vec4& direction = {}, float width = -1);
    int Holes() const { return holes; }
    void Finish(Scene& s);                      // waits until all holes are there
    static std::string Problem(const GameObject& o);      // why an object cannot have holes; empty if it can
private:
    struct Work; std::shared_ptr<Work> work; std::set<uint32_t> known; int holes = 0; uint32_t made = 0; bool told = false, caughtUp = false;
    bool Prepare(); void CatchUp(Scene& s); void Add(Scene& s, const Vec4& at, const Vec4& direction, float width, uint32_t seed, bool quiet); void Receive(Scene& s, const Json& a, bool quiet); void Show(Scene& s);
};
