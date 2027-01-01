// Things that break. The pieces are made beforehand in the editor, see src/editor/ModelBreak.h; here one object only takes the place of the other.
#pragma once
#include "Scene.h"
#include <string>

struct Destructible : Component {
    std::string pieces;                         // a prefab: every object directly below its top is a piece
    float health = 100, breakSpeed = 5;         // breakSpeed: a hit at least this fast breaks it at once, in units per second; 0: hits do nothing
    float force = 4, pieceSeconds = 0;          // force: how fast pieces fly away from the place of the hit. pieceSeconds: 0: they stay
    float colliderSeconds = 4;                  // after that pieces stay where they are and touch nothing any more, which costs no time. 0: never
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
    void Start(Scene& s) override;
    void OnCollision(Scene& s, GameObject& other) override;

    // Breaks it now. Without a place, from its middle; with a negative force, with its own. In a game with others it breaks for everyone when it has a NetworkObject.
    // Before it goes, scripts on it get on_break(), and it fires the event "break".
    void Break(Scene& s); void Break(Scene& s, const Vec4& at, float force = -1);
    void Damage(Scene& s, float amount); void Damage(Scene& s, float amount, const Vec4& at);       // breaks it when nothing of its health is left
    bool IsBroken() const { return broken; }
    // Whether an object is one of the pieces that are put together below an object that has not broken yet. They do not move, and hits go to the whole.
    static bool Holds(const GameObject& piece);
private:
    bool broken = false; void Shatter(Scene& s, const Vec4& at, float force); Vec4 Middle() const;
};
