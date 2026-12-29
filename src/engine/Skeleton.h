// Bones that move the points of a 3D model, and the movements that came with it. Everything here is three-dimensional (w stays 0).
#pragma once
#include "Json.h"
#include "Math4D.h"
#include <array>
#include <string>
#include <vector>

struct Skeleton {
    struct Place { Vec4 move, turn{ 0, 0, 0, 1 }, size{ 1, 1, 1, 0 }; };          // relative to the parent; turn: a quaternion
    struct Bone { std::string name; int parent = -1; Place rest; };             // parents come first
    enum Kind { Move, Turn, Size };
    struct Track { int bone = 0, kind = Move; bool step = false; std::vector<float> times; std::vector<Vec4> values; };
    struct Clip { std::string name; float length = 0; std::vector<Track> tracks; };
    struct Joint { int bone = 0; Affine4 bind; };                                // bind: from the model into the space of the bone
    struct Weight { int joint[4] = { -1, -1, -1, -1 }; float part[4] = {}; };    // of one point; parts add up to 1, or are all 0 for points that never move
    using Pose = std::vector<Place>;

    static constexpr int kHuman = 21; using HumanMap = std::array<int, kHuman>;  // which bone is which part of a human body, see Humanoid.h; all -1 for others

    std::vector<Bone> bones; std::vector<Joint> joints; std::vector<Clip> clips;
    HumanMap human = [] { HumanMap m; m.fill(-1); return m; }();
    Affine4 place;                                                               // from the space of the bones into the model

    const Clip* Find(const std::string& name) const;
    Pose Rest() const;
    void Sample(const Clip& c, float time, Pose& pose) const;                    // bones without a track keep their place
    static void Blend(Pose& pose, const Pose& to, float amount);
    std::vector<Affine4> Matrices(const Pose& pose) const;                       // one per joint, from the resting model to the posed one
    static Affine4 Local(const Place& p);
    std::vector<Affine4> Places(const Pose& pose) const;                         // of the bones, in the space of the file they came from
    static Affine4 Mix(const std::vector<Affine4>& joints, const Weight& w);
    static Weight Merge(const Weight& a, const Weight& b, float amount);
    static void Thin(Track& t, float tolerance);                                 // drops keys that lie on the way between their neighbours

    Json Save() const; bool Load(const Json& j, std::string& error);
};
