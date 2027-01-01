// Multiplayer: one machine hosts, the others join it. Every machine runs the whole scene; each shared object is moved by one of them
// and follows on the others. A session belongs to a Scene and works inside Scene::Update, so games and the editor need nothing else.
#pragma once
#include "NetLink.h"
#include "Scene.h"
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

// The same place, rotation, size and activity for everyone.
struct NetworkObject : Component {
    enum { Host, Touch }; int mover = Touch;        // Touch: whoever touches a body moves it from then on, so that pushing feels immediate
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
    void OnCollision(Scene&, GameObject& other) override;
};
// Optional, on the player: how the others see it.
struct NetworkPlayer : Component {
    std::string mesh; Vec4 size{ 1, 1, 1, 1 }; bool colored = true, showName = true, solid = true;     // no mesh: the player's own character, or a simple figure
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
};

class NetSession {
public:
    static constexpr int kPort = 7777, kMaxPlayers = 16, kVersion = 3;
    struct Player { int id = 0; std::string name; float ping = 0; };
    enum State { Joining, Running, Ended };

    static std::shared_ptr<NetSession> Host(const std::string& name);                       // alone at first
    static std::shared_ptr<NetSession> Join(std::unique_ptr<NetLink> link, const std::string& name);
    ~NetSession();
    bool OpenDoor(int port, bool thisComputerOnly, std::string& error);                     // lets others in over the network
    void Add(std::unique_ptr<NetLink> link);                                                // somebody who joins
    void Leave();

    State state = Running; std::string error;           // why it ended
    int me = 1, port = 0; bool IsHost() const { return me == 1; }
    std::vector<Player> players;                        // everyone, this machine included, sorted by id
    const Player* Find(int id) const { for (auto& p : players) if (p.id == id) return &p; return nullptr; }
    uint64_t sentBytes = 0, receivedBytes = 0;
    float delay = 0.1f;                                 // others are shown this much in the past, so that they move smoothly

    // Called by Scene.
    void Begin(Scene& s, float dt); void End(Scene& s, float dt); bool Redirect(Scene& s, const std::string& scene);

    // For scripts and game code.
    bool Mine(const GameObject& o) const;               // this machine decides about the object
    int OwnerOf(const GameObject& o) const;             // 0: it is not shared
    bool Take(Scene& s, GameObject& o);
    void Share(Scene& s, GameObject& o);                // gives an object made while playing to everyone
    GameObject* PlayerObject(Scene& s, int id) const;
    void Send(Scene& s, const std::string& name, const Json& args, int to = 0);             // to: 0 everyone, this machine included
    void Set(Scene& s, const std::string& name, const Json& value);
    const std::map<std::string, Json>& Values() const { return values; }
    uint64_t NetIdOf(const GameObject& o) const; GameObject* ByNetId(Scene& s, uint64_t id) const;

private:
    struct Pose { Vec4 pos; Mat4 rot; Vec4 scale{ 1, 1, 1, 1 }; Vec4 lookPos; Mat4 look; bool active = true, solid = true; };      // solid: of players, their Collider is on
    struct Sample { double time; Pose p; };
    struct Shared { uint64_t object = 0; int owner = 1; std::deque<Sample> samples; Pose sent; bool everSent = false, made = false; double taken = -10; Vec4 lastPos; bool stopped = false, led = false; std::vector<uint64_t> held; std::string shown; };      // held: what the bones of another player carry here, shown: the message that it is from
    struct Peer { std::unique_ptr<NetLink> link; int id = 0; int scene = -1; double heard = 0, pinged = 0; };          // scene: the last one that it has loaded
    std::vector<Peer> peers; std::unique_ptr<NetListener> door;
    std::map<uint64_t, Shared> shared; std::set<uint64_t> gone; std::map<uint64_t, uint64_t> byObject;                  // object id in the scene -> net id
    std::map<std::string, Json> values;
    struct Told { std::string last; std::deque<std::pair<double, std::string>> next; }; std::map<uint64_t, Told> told;       // the animation states of what others move, and of what this machine moves. next: to be shown at that time
    // The quickest messages of the last few seconds tell how another machine's clock differs from this one.
    struct Clock { double offset = 0, best = 0, next = 0; bool set = false; void Heard(double o, double now) { if (!set) { set = true; offset = best = o; next = now + 1.5; } best = best < o ? best : o; if (o < offset) offset = o; if (now > next) { offset = best; best = o; next = now + 1.5; } } }; std::map<int, Clock> clocks;
    double now = 0, lastSend = -1, lastTouch = 0; uint64_t counter = 0; int generation = 0, loads = -1; int asked = -1; double waiting = 0; std::string wanted; bool placed = false; std::string myName;
    std::map<int, std::string> holds; std::map<uint64_t, Affine4> homes; std::string holding;      // what the players carry, see Hold. homes: where the things of this machine's player are in the figure at rest
    void Hold(Scene& s, bool tell); void Show(Scene& s, Shared& x, GameObject& figure, const std::string& text);
    Shared mySelf; uint64_t self = 0;                                  // this machine's player object
    std::vector<std::string> cast;                                    // see StartSpot::Cast
    std::vector<uint64_t> spots;                                      // the objects with the start spots, one for each player
    std::string RoleOf(int id) const { return cast.empty() ? "" : cast[id > 0 && id < (int)cast.size() ? id : 0]; }

    void Handle(Scene& s, Peer& from, const std::string& m); void Drop(Scene& s, size_t peer, std::string why); void End(const std::string& why);
    void Out(Peer& p, const std::string& m); void All(const std::string& m, int except = 0, bool sceneOnly = false);
    void Loaded(Scene& s); void Snapshot(Scene& s, Peer& p); void Register(Scene& s); void Place(Scene& s); void Apply(Scene& s); void Touches(Scene& s); void Release(Scene& s);
    void Forget(Scene& s, uint64_t id, bool destroy); GameObject* Avatar(Scene& s, int id); GameObject* Receive(Scene& s, uint64_t id, int owner, const std::string& json);
    Pose PoseOf(Scene& s, const GameObject& o, bool player) const; bool At(Shared& x, double t, Pose& p) const; std::string Spawned(Scene& s, uint64_t id) const; void Fire(Scene& s, const char* event, int id);
};

namespace Net {
bool Uses(const Scene& s);                              // is it made for several players?
GameObject* LocalPlayer(const Scene& s);                // the one that this machine controls
// A negative port is open only for programs on the same computer, which needs no permission from the firewall.
bool Host(Scene& s, int port, const std::string& name, std::string& error);
bool Join(Scene& s, const std::string& address, const std::string& name, std::string& error);
void Leave(Scene& s);
// The same as net in Lua. All of it works alone too: then this machine is the host, and the only player.
bool IsHost(const Scene& s); int Me(const Scene& s); bool IsMine(const Scene& s, const GameObject& o);      // IsMine: this machine moves it
int Owner(const Scene& s, const GameObject& o);         // the number of the player whose machine moves it, also for the figure of another player. Yours for what only you have
GameObject* Player(const Scene& s, int player);         // the player with this number as it is seen here, or null
void Send(Scene& s, const std::string& name, const Json& arguments = Json::MakeArray(), int to = 0);         // to: 0 everyone, this machine included
void On(Scene& s, const std::string& name, struct Component* who, std::function<void(int from, const Json& arguments)> call);
void Set(Scene& s, const std::string& name, const Json& value); Json Get(const Scene& s, const std::string& name);       // a value that everyone has, also those who join later. Null if there is none
void OnChange(Scene& s, const std::string& name, struct Component* who, std::function<void(const Json& value)> call);
Vec4 ColorOf(int player);
void Share(Scene& s, GameObject& o);                    // does nothing without a session
}
