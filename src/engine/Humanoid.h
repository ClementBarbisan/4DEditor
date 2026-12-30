// Humanoids: which bones of a skeleton are the parts of a human body. All humanoids share their movements, whatever their bones are called and
// however they are built, and there are a few movements that need no file. Everything here is three-dimensional, like the skeletons.
#pragma once
#include "Model.h"
#include "Scene.h"

namespace Human {
enum Bone { Hips, Spine, Chest, Neck, Head, LeftShoulder, LeftUpperArm, LeftForearm, LeftHand, RightShoulder, RightUpperArm, RightForearm, RightHand,
    LeftThigh, LeftShin, LeftFoot, LeftToes, RightThigh, RightShin, RightFoot, RightToes, Count };
static_assert(Count == Skeleton::kHuman, "one place for each part");
const char* NameOf(int bone);                       // "Left Upper Arm"
int Find(const std::string& name);                  // in any spelling: "left hand", "LeftHand"; -1 if there is none
int ParentOf(int bone); int MirrorOf(int bone);
bool Needed(int bone);                              // without these it is no humanoid
Skeleton::HumanMap Detect(const Skeleton& s);       // by the names of the bones: Mixamo, Unreal, VRM, Blender and most others. All -1 if it is no humanoid
std::string Problem(const Skeleton& s);             // what is missing or wrong, or ""
inline bool Is(const Skeleton& s) { return s.human[Hips] >= 0; }

// How a body stands, without its bones. turn: the way each part is turned compared to standing with the arms held out to the sides, along the
// axes left, up, forward. hips: how far they moved, in leg lengths.
struct Pose { Vec4 turn[Count]; Vec4 hips; Pose() { for (auto& t : turn) t = { 0, 0, 0, 1 }; } };

// A skeleton measured once, to read and write such poses.
struct Rig {
    const Skeleton* s; Mat4 axes; float side = 1, leg = 1; Vec4 rest[Count], hips; std::vector<int> part;    // axes: left, up and forward in the space of the bones; side: -1 if that space is mirrored; part: of each bone, or -1
    explicit Rig(const Skeleton& skeleton);
    Pose Read(const Skeleton::Pose& p) const;
    void Write(const Pose& h, Skeleton::Pose& p) const;
    void MoveHips(Skeleton::Pose& p, const Vec4& by) const;                             // by: as in Pose::hips
    void Reach(Skeleton::Pose& p, int end, const Vec4& target, float amount) const;     // bends an arm or a leg until its hand or foot is there; target: in the space of the model
    void Look(Skeleton::Pose& p, const Vec4& target, float amount) const;               // turns head and neck
    std::vector<Vec4> Turns(const Skeleton::Pose& p) const;                             // of all bones, in their common space
    Vec4 ToBody(const Vec4& turn) const, FromBody(const Vec4& turn) const;
};
const Rig& RigOf(const Skeleton& s);                // kept; only for models of the project
void Forget();

// Movements that need no file
constexpr const char* kFolder = "Humanoid/";
const std::vector<std::string>& Movements();        // "Idle", "Walk", ...
float LengthOf(int movement); Pose Move(int movement, float time);
}

// A movement for a model, by name: one of its own clips, "Humanoid/Walk", or "Robot/Dance" for a clip of another humanoid.
struct Motion {
    const Skeleton::Clip* clip = nullptr; const Skeleton* from = nullptr; int made = -1; float length = 0;      // from: of another model; made: one of Human::Movements
    explicit operator bool() const { return clip || made >= 0; }
    static Motion Find(const Model& m, const std::string& name);
    static std::vector<std::string> Shared(const Model& m);                             // what it can use besides its own clips
    void Pose(const Skeleton& s, float time, bool inPlace, Skeleton::Pose& out) const;  // inPlace: leaves out the way that the clip travels
    static float Pace(const Model& m, const std::string& name);                         // how fast the feet push backwards, in sizes of the model per second
};

// Lets a figure walk, run, jump and stand still by itself, as its object moves. Head and hands can follow something.
struct Humanoid : Component {
    bool automatic = true; std::string idle = "Humanoid/Idle", walk = "Humanoid/Walk", run = "Humanoid/Run", air = "Humanoid/Jump"; float runFrom = 3;
    std::string lookAt, hold[2]; float amount = 1;      // names of objects; hold: left, right
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
    void Start(Scene& s) override;
    void Update(Scene& s, float dt) override;

    struct Goal { bool set = false, on = false; Vec4 at; float part = 0; };             // set: by a script, which goes before the names above
    Goal look, hands[2];
    void Aim(Goal& g, const Vec4* at) { g.set = g.on = at != nullptr; if (at) g.at = *at; }
    bool Active() const { return look.part > 0 || hands[0].part > 0 || hands[1].part > 0; }
    void Adjust(const Skeleton& s, const Affine4& world, Skeleton::Pose& p) const;
private:
    Vec4 last, velocity; float inAir = 0; bool known = false;
};

// Moves with a bone of the model above it: a hat, a tool, a light. Put it where it belongs while the figure rests.
struct BoneAttachment : Component {
    int bone = Human::RightHand; std::string other;     // other: the name of any bone, also of models that are no humanoids; it goes first
    int Find(const Skeleton& s) const; const char* TypeName() const override; void Reflect(Visitor& v) override; void Start(Scene&) override;
    bool fell = false, pushed = false;                  // what AttachToBone switched off, for DetachFromBone
    Affine4 home; bool ready = false;                   // home: its place in the model at rest
};
// Puts a humanoid into a player, whose ball-shaped body is 1 high: feet on the ground, face forward.
GameObject* AddFigure(Scene& s, GameObject& player, const std::string& model, float height);
GameObject* FigureOf(GameObject& o);                    // the humanoid itself or the first one below it, or nullptr
bool FacesBack(GameObject& o);                       // whether the human figure on this object or below it looks along the object's -Z instead of its forward direction
const Model* BonesOf(const GameObject& o);              // the model on this object if it has bones; nullptr for its other parts
std::vector<Affine4> BonePlaces(const GameObject& o);   // of all bones now, in the world
// Makes o a child of the model that follows a bone. It stays where it is, or jumps to the bone. Bodies stop falling, and colliders stop pushing.
bool AttachToBone(Scene& s, GameObject& o, GameObject& model, int bone, bool jump); void DetachFromBone(GameObject& o);
FORMERLY("DetachFromBone") bool ReleaseFromBone(Scene& s, GameObject& o);
bool DetachFromBone(Scene& s, GameObject& o);          // while a game runs: it stays where it is, without a parent, and falls and collides as before
bool BonePlace(GameObject& figure, int bone, Vec4& at); // where it is now, in the world
