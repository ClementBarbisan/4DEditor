// Sound files, the mixer that all platforms share, and the component that plays sounds in a scene.
// A sound is a file <assets>/sounds/<name>.wav. The editor converts other formats when they are imported.
// The mixer works without a sound card too: automated runs advance it with the game's clock.
#pragma once
#include "Scene.h"
#include <memory>

struct SoundClip {
    int rate = 48000, channels = 1; std::vector<int16_t> data;          // one or two channels, interleaved
    size_t Frames() const { return data.size() / (size_t)channels; }
    float Length() const { return (float)Frames() / rate; }
};

namespace Sounds {
constexpr int kRate = 48000;                                            // of the mixer
std::vector<std::string> List();
std::string PathOf(const std::string& name);
std::shared_ptr<const SoundClip> Find(const std::string& name);         // nullptr if missing or damaged; kept in memory
void Refresh();                                                         // forgets files that changed
bool ReadWav(const std::string& bytes, SoundClip& c, std::string& error);   // PCM, float and IMA ADPCM
std::string WriteWav(const SoundClip& c, bool compress);                // compress: IMA ADPCM, a quarter of the size
std::string WriteRecording(const std::vector<float>& stereo);           // of the mixer's output
}

// Every sound belongs to one of these groups, each with a volume of its own.
enum SoundGroup { EffectSounds, MusicSounds, VoiceSounds, InterfaceSounds, SoundGroups };
extern const char* const kSoundGroups[SoundGroups];                     // Effects, Music, Voices, Interface
int FindSoundGroup(const std::string& name);                            // -1: there is none. Small letters are fine

struct SoundParams {
    float volume = 1, pitch = 1, nearDistance = 2, farDistance = 40, muffling = 1; bool loop = false, spatial = false;
    float walls = 0.8f; int group = EffectSounds;                       // walls: how much of it solid things between it and the listener keep back
    Vec4 position;                                                      // of a spatial sound, in the scene
};

namespace Audio {
struct Listener { Vec4 pos; Mat4 basis; };                              // columns: right, up, forward, ana
struct Heard { float left = 1, right = 1, muffled = 0; };               // muffled: 0 clear, 1 far away along W
Heard Hear(const Listener& l, const SoundParams& p, float hidden = 0);  // without the volume. hidden: which part of the way is behind walls, 0 to 1

// `scene` and `object` say to whom a sound belongs. Sounds without a scene (previews in the editor) go on while the game is paused.
uint64_t Play(std::shared_ptr<const SoundClip> clip, const SoundParams& p, const Scene* scene = nullptr, uint64_t object = 0, float fadeIn = 0);
bool IsPlaying(uint64_t id);                                              // false from the moment it is told to stop
FORMERLY("IsPlaying") inline bool Playing(uint64_t id) { return IsPlaying(id); }
bool Get(uint64_t id, SoundParams& p); void Set(uint64_t id, const SoundParams& p);
float Position(uint64_t id);                                            // seconds into the file
void Stop(uint64_t id, float fade = 0); void StopObject(const Scene* scene, uint64_t object, float fade = 0);
void StopScene(const Scene* scene, bool loopsOnly, float fade = 0); void StopAll();
struct Voice { uint64_t id, object; bool loop; }; std::vector<Voice> Voices(const Scene* scene);
const Scene* Audience(); void SetAudience(const Scene* s);                                       // with several scenes at once: the only one that is heard. nullptr: all
void Hold(const Scene* scene, bool on);                                  // a paused game: what is playing waits. Sounds that begin afterwards are heard, such as those of a menu
void SetListener(const Listener& l); void SetPaused(bool paused);
void SetVolume(float v); float Volume();                                // of everything
void SetGroupVolume(int group, float v); float GroupVolume(int group);   // multiplied by that
// Which sounds of the scene have to be looked for behind walls now, and who listens. Until Hide was called for a new one it waits, so that it does not begin too loud.
struct Unsure { uint64_t id, object; Vec4 position; }; std::vector<Unsure> LookFor(const Scene* scene, Listener& l); void Hide(uint64_t id, float hidden);

void Mix(float* stereo, int frames);                                    // called by the output, from its own thread on some platforms
float Peak();                                                           // the loudest sample since the last call

// SoundOutput.cpp: WASAPI, Web Audio or AAudio.
void Open(); void Close();                                              // never fails: without a device the sounds go on silently
void Tick(float dt);                                                    // once per frame
void Record(std::vector<float>* to);                                    // with automated runs: what Tick would have played
const char* OutputState();
}

struct AudioSource : Component {
    std::string sound; float volume = 1, pitch = 1, nearDistance = 2, farDistance = 40, muffling = 1, walls = 0.8f; int group = EffectSounds; bool loop = false, playOnStart = true, playOnCollision = false, spatial = true;
    uint64_t voice = 0; std::string playing; float lastHit = -1;        // while the game runs
    const char* TypeName() const override;
    void Reflect(Visitor& v) override;
    void Start(Scene& s) override; void Update(Scene& s, float dt) override; void OnCollision(Scene& s, GameObject& other) override;
    bool Play(Scene& s, float fadeIn = 0); SoundParams Params() const;
};
void PlaySounds(Scene& scene);                                          // once per frame: moves the listener and the sounds
