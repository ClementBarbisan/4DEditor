// Gameplay scripts. To add your own: derive from Component, declare TypeName/Reflect/Update,
// and put REGISTER_COMPONENT(YourType, "Scripts") in Behaviours.cpp. It then shows up in Add Component.
#pragma once
#include "../engine/Actions.h"
#include "../engine/Components.h"
#include "../engine/Destruction.h"
#include "../engine/Carving.h"

struct Rotator4D : Component {
    Angles6 speed;                              // degrees per second in each of the 6 planes
    const char* TypeName() const override;
    void Reflect(Visitor& v) override { v.Planes("Speed", speed); }
    void Update(Scene&, float dt) override;
};

struct Oscillator4D : Component {
    Vec4 offset{ 0, 0, 0, 4 };
    float period = 6, phase = 0;
    Vec4 origin;
    const char* TypeName() const override;
    void Reflect(Visitor& v) override { v.Vector("Offset", offset); v.Float("Period", period, 0.05f, 0.1f, 600); v.Float("Phase", phase, 0.01f, 0, 1); }
    void Start(Scene&) override;
    void Update(Scene&, float dt) override;
};

// What both player controllers share: walking, jumping, looking around and turning into W.
struct PlayerController : Component {
    float speed = 6, sprint = 1.8f, jump = 6.5f, sensitivity = 0.12f, vrTurn = 30, stepHeight = 0.5f; Vec4 wPerMove{ 0.1f, 0.1f, 0.1f, 0 }; bool showHelp = true, alongW = true;     // alongW: the player may move and turn along W by itself
    void Start(Scene&) override;
    void Update(Scene&, float dt) override;
    void MoveTo(const Vec4& position, const Mat4& rotation);      // to another place, which is also where it returns to after a fall
protected:
    void ReflectShared(Visitor& v);
    virtual void Arrive();                     // starts anew from where the object is now
    virtual void Turned(float yawDegrees) = 0;                    // the view turned: `heading` and `pitch` are up to date
    virtual void Place(Scene& s, float dt, const Vec4& wish) = 0; // set the object's and the camera's rotation
    GameObject* CameraObject() const;
    Mat4 heading;                              // the view without its pitch: right, up, forward, ana
    float pitch = 0; Vec4 spawn; Mat4 spawnRotation; bool turned = false;
    Vec4 last; float drift = 0, owed = 0, beyond = 0;      // for wPerMove: the speed in W it causes now, what is left to make up for, and how far it would be past the limit of the scene
    Vec4 own, walked;                          // the speed that comes from walking, and how far that may have led; being shoved is no walking
    Vec4 before, wanted; float climb = 0, hangs = 0; void StepUp(const Scene& s, struct Rigidbody& rb, const Vec4& went, float dt);      // low ledges, also those along W, which cannot be seen
    Actions::WMove wMove; Vec4 slide, slid;    // steps along W that are still to go, and the velocity they cause now
};
struct FirstPersonController : PlayerController {
    const char* TypeName() const override;
    void Reflect(Visitor& v) override { ReflectShared(v); }
protected:
    void Turned(float) override {}
    void Place(Scene&, float dt, const Vec4& wish) override;
};
struct ThirdPersonController : PlayerController {   // the camera follows behind and keeps clear of walls
    float distance = 5, height = 1, shoulder = 0, turnSpeed = 720; bool faceCamera = false, turnAround = false;      // turnAround: for models whose front is not known, because they have no human skeleton
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
protected:
    void Arrive() override;
    void Turned(float yaw) override { facing -= yaw; }            // the character keeps its direction while the camera orbits
    void Place(Scene&, float dt, const Vec4& wish) override;
    float facing = 0, reach = 0; bool back = false;      // back: the front of the character points against its object
                // degrees from the view direction; present camera distance
};
// Gives a player what its controller needs and it does not have yet: collider, body, camera and, in third person, a visible character.
void CompletePlayer(Scene& s, GameObject& o);
void AddCharacter(Scene& s, GameObject& o, const Vec4& color, bool looks = true);       // a simple figure; looks: its head is an object of its own, "Look"

struct VRHand : Component {                     // follows a controller; the grip button picks up and throws bodies
    int hand = 1; float reach = 0.16f; bool canGrab = true, fingers = true;    // fingers: a bare hand is shown as it is seen
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
    void Update(Scene&, float dt) override;
private:
    void ShowFingers(Scene& s, bool on);
    std::vector<uint64_t> bones; uint64_t held = 0; Vec4 offset; Mat4 turn; bool squeezed = false, wasTrigger = false; float wasGravity = 1; Vec4 recent[4]; int next = 0;
};
void AddHands(Scene& s, GameObject& camera);   // simple ones, unless the scene brings its own
// The player's real room as part of the scene: things rest on its floor and tables and bounce off its walls.
// It is placed around the game camera, which should stay where it is; the headset's scan says where everything stands.
struct VRRoom : Component {
    enum { Hidden, HidesOthers, Visible }; int look = HidesOthers; std::string material; float sizeW = 8, moveW = 1.5f; bool testRoom = true, hands = true, solid = true;
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
    void Update(Scene&, float dt) override;
private:
    std::vector<uint64_t> parts; int version = -1; float waited = 0; Actions::WMove wMove;
};
struct BallLauncher : Component {
    float speed = 16, radius = 0.25f, lifetime = 12;
    int fired = 0;
    const char* TypeName() const override;
    void Reflect(Visitor& v) override { v.Float("Speed", speed, 0.1f, 0, 200); v.Float("Radius", radius, 0.01f, 0.05f, 5); v.Float("Lifetime", lifetime, 0.1f, 0.1f, 600); }
    void Update(Scene&, float dt) override;
};

// Calls events or functions when an action of Window > Input starts, goes on, completes or is cancelled.
struct InputEvents : Component {
    bool RunsPaused() const override { return true; }
    std::string action = "Jump", start, progress, complete, cancel; int call = 0;
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
    void Start(Scene&) override;
    void OnInput(Scene& s, const InputEvent& e) override;
};

struct Lifetime : Component {
    float seconds = 10;
    const char* TypeName() const override;
    void Reflect(Visitor& v) override { v.Float("Seconds", seconds, 0.1f, 0, 3600); }
    void Update(Scene& s, float dt) override { if ((seconds -= dt) <= 0) s.Destroy(*owner); }
};

struct Collectible4D : Component {              // needs a trigger Collider and a kinematic Rigidbody
    const char* TypeName() const override;
    void Start(Scene&) override;                // stays collected when the player comes back to this scene
    void OnCollision(Scene&, GameObject& other) override;
};

struct ScenePortal : Component {                // loads another scene when the player touches its trigger Collider
    std::string target;
    const char* TypeName() const override;
    void Reflect(Visitor& v) override { v.SceneRef("Target Scene", target); }
    void OnCollision(Scene&, GameObject& other) override;
};

// Where the player appears when the scene starts. In a multiplayer game the first spot is for the first player, the next one for the second, and so on. Each has
// the prefab of its spot; a spot without one, and players beyond the last spot, take the first that is chosen.
struct StartSpot : Component {
    std::string player;                         // the prefab
    // At which W the other players see the one who starts here. Within the range they see the whole figure, outside of it nothing at all, and cannot touch or hit it.
    enum { WhereItIs, BetweenW, AroundPlayer }; int seenBy = WhereItIs; float fromW = -1, toW = 1;      // BetweenW: fixed values of W; AroundPlayer: counted from the W of the player
    bool Shows(float viewerW, float playerW, float& from, float& to) const;      // from, to: the range, counted from the player. With WhereItIs it is always true
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
    static std::vector<StartSpot*> In(const Scene& s);      // those that are on, in the order of the Hierarchy
    void Put(GameObject& who) const;            // moves a player here, so that it looks the way of the arrow
    static void Put(GameObject& who, const Vec4& position, const Mat4& facing);
    static std::vector<std::string> Cast(const Scene& s);   // the prefabs of the players by their number, from 0 for those beyond the last spot. Empty: none is chosen
    GameObject* Make(Scene& s, const std::string& prefab, GameObject* instead = nullptr) const;        // the player of this machine, in place of `instead`; null if there is no such prefab
    static void Begin(Scene& s);                // makes the player; called once for every scene, before anything starts
};

void BuildEmptyScene(Scene& s);     // a sun, a camera and a floor: how a new project begins
void BuildSampleScene(Scene& s);
void BuildStencilDoors(Scene& s); void WriteStencilDoorAssets(const std::string& assets);      // part of it: see StencilDoors.cpp
void WriteSampleScripts(const std::string& folder);   // only those that are missing
void BuildMixedRealityScene(Scene& s);
void BuildHumanoidScene(Scene& s, const std::string& model); void WriteHumanoidScripts(const std::string& folder);     // model: a humanoid of the project
void BuildMultiplayerScene(Scene& s); void WriteMultiplayerScripts(const std::string& folder);
void BuildShowcaseScene(Scene& s); void WriteShowcaseAssets(const std::string& assets);
void BuildIslandsScene(Scene& s);   // assets/scenes/Islands.scene4d
