// Animation clips made in the editor, and the component that plays them and the clips of imported models.
// A clip is a file <assets>/animations/<name>.anim4d. Its tracks change fields of an object and its children over time.
#pragma once
#include "Model.h"
#include "Scene.h"
#include "States.h"
#include <map>

struct AnimationClip {
    enum Ease { Smooth, Linear, Step };                          // the way to the next key; Smooth never goes past a key
    struct Key { float t = 0; float v[6] = {}; int ease = Smooth; };
    struct Track { std::string object, component, field; int count = 1; std::vector<Key> keys; };    // object: names of children, "Arm/Hand", or empty; component: "Transform" or a component type
    float length = 2; std::vector<Track> tracks;

    static void Sample(const Track& t, float time, float* v);
    static void Sort(Track& t);
    std::string Save() const; bool Load(const std::string& text, std::string& error);
};

namespace Animations {
std::vector<std::string> List();
std::string PathOf(const std::string& name);
AnimationClip* Find(const std::string& name);                    // nullptr if missing or damaged; read again when the file changes, after Refresh
bool Write(const std::string& name);                             // saves what Find returned
bool SetText(const std::string& name, const std::string& text);  // without saving
bool Create(const std::string& name, const AnimationClip& c);    // false if it exists or the name is not possible
void Refresh();
void Forget();                                                  // reads all files again
}

// One value of an object that can change over time.
struct AnimatedField {
    enum Kind { Number, Switch, Vector, Angles, Color };
    std::string component, name; int kind = Number, count = 1; float v[6] = {}, min = 0, max = 0;
};
std::vector<AnimatedField> FieldsOf(GameObject& o);
bool GetField(GameObject& o, const std::string& component, const std::string& field, AnimatedField& out);
bool SetField(GameObject& o, const std::string& component, const std::string& field, const float* v, int count);
bool LookHas(Component& c, const std::string& field);              // does it belong to the look that a material can replace?
GameObject* ChildByPath(GameObject& o, const std::string& path);  // "" is the object itself

struct Animator : Component {
    enum { Once, Loop, PingPong };
    std::string modelClip, objectClip, states; float speed = 1, fade = 0.25f, delayW = 0; int loop = Loop; bool playOnStart = true, relative = false, inPlace = false;
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
    void Start(Scene&) override;
    void Update(Scene&, float dt) override;

    struct Layer { std::string clip; float time = 0, speed = 1, fade = 0, age = 0, length = 0; int loop = Loop; bool playing = true; Vec4 start; };
    struct Channel { std::vector<Layer> layers; std::map<std::string, AnimatedField> base; };        // layers: the newest fades in over the others
    Channel body, object;                                         // clips of the model, and clips of the project
    std::vector<Affine4> bones;                                   // of the model on this object, in the space of that model; empty while it rests
    struct Options { float fade = -1, speed = 1; int loop = -1; bool restart = false; };              // -1: as set in the component
    bool Play(const std::string& clip, const Options& o, std::string& error);
    void Stop(const std::string& clip = "");                      // everything stays as it is at that moment
    bool IsPlaying(const std::string& clip = "") const; FORMERLY("IsPlaying") bool Playing(const std::string& clip = "") const { return IsPlaying(clip); }
    bool Seek(const std::string& clip, float seconds);            // jumps there, playing or not; false if that clip was not started
    bool At(const std::string& clip, float& seconds, float& length) const;     // where it is
    std::vector<std::string> ModelClips() const;                  // of the models on this object and its children; humanoids can use those of others too
    static float ClipTime(const Layer& l, float length);          // where in the clip a layer is
    // Animation states, see States.h. They decide what plays when `states` is set; a clip from Play goes before them until it ends.
    // A change is told with on_state(new, before) to the scripts on this object, and to those on the one that moves it.
    struct Running { std::string state; std::map<std::string, float> values; std::vector<std::pair<std::string, std::string>> changes; float time = 0, played = 0, air = 0; bool known = false, yielded = false, led = false; Vec4 last, velocity; } run;       // led: another machine decides, see Net
    const std::string& State() const { return run.state; } bool Enter(const std::string& state, float fade, std::string& error);
    float Value(const std::string& name) const; bool SetValue(const std::string& name, float value, std::string& error);       // switches and triggers: 1 or 0
    std::string Told() const; void Follow(const std::string& told);                                    // for multiplayer: the owner tells, the copies on other machines follow
    GameObject* Mover() const; void RunStates(Scene& scene, float dt);
    void ApplyObject(); void Show(const std::string& clip, bool model, float time);                   // Show: for the editor, one moment of one clip
};

void PoseModels(Scene& scene);                                    // gives every animated model its shape of this frame
