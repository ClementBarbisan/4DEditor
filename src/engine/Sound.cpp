#include "Sound.h"
#include "Assets.h"
#include "Components.h"
#include "Log.h"
#include "Physics4D.h"
#include "VR.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <set>

namespace fs = std::filesystem;

// ---------------------------------------------------------------- files

static const int kSteps[89] = { 7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767 };
static const int kIndex[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
struct Adpcm {                 // one channel: 4 bits say how the next sample differs
    int value = 0, index = 0;
    int Decode(int n) { const int s = kSteps[index]; int d = s >> 3; if (n & 4) d += s; if (n & 2) d += s >> 1; if (n & 1) d += s >> 2; value = std::clamp(n & 8 ? value - d : value + d, -32768, 32767); index = std::clamp(index + kIndex[n & 7], 0, 88); return value; }
    int Encode(int want) { int d = want - value, n = 0, s = kSteps[index]; if (d < 0) { n = 8; d = -d; } if (d >= s) { n |= 4; d -= s; } if (d >= s >> 1) { n |= 2; d -= s >> 1; } if (d >= s >> 2) n |= 1; Decode(n); return n; }
};

bool Sounds::ReadWav(const std::string& b, SoundClip& c, std::string& error) {
    auto fail = [&](const char* m) { error = m; return false; }; auto* p = (const uint8_t*)b.data(); const size_t n = b.size();
    auto u16 = [&](size_t i) { return (unsigned)p[i] | (unsigned)p[i + 1] << 8; }; auto u32 = [&](size_t i) { return (uint32_t)u16(i) | (uint32_t)u16(i + 2) << 16; };
    if (n < 12 || memcmp(p, "RIFF", 4) || memcmp(p + 8, "WAVE", 4)) return fail("this is not a WAV file");
    unsigned kind = 0, ch = 0, bits = 0, block = 0; uint32_t rate = 0, total = 0; size_t data = 0, size = 0;
    for (size_t i = 12; i + 8 <= n;) {
        const size_t len = std::min<size_t>(u32(i + 4), n - i - 8), at = i + 8;       // recordings that were cut off still play
        if (!memcmp(p + i, "fmt ", 4) && len >= 16) { kind = u16(at); ch = u16(at + 2); rate = u32(at + 4); block = u16(at + 12); bits = u16(at + 14); if (kind == 0xFFFE && len >= 26) kind = u16(at + 24); }
        else if (!memcmp(p + i, "fact", 4) && len >= 4) total = u32(at); else if (!memcmp(p + i, "data", 4)) { data = at; size = len; break; }
        i = at + len + (len & 1);
    }
    if (!data || !ch) return fail("the file is damaged"); if (ch > 8 || rate < 1000 || rate > 384000) return fail("its number of channels or its sample rate is not supported");
    const int out = std::min(ch, 2u); c.rate = (int)rate; c.channels = out; c.data.clear();
    if (kind == 0x11) {
        if (bits != 4 || ch > 2 || block <= 4 * ch || block % (4 * ch)) return fail("this kind of ADPCM is not supported");
        const size_t per = (block / ch - 4) * 2 + 1, blocks = (size + block - 1) / block; c.data.reserve(blocks * per * ch);
        for (size_t k = 0; k < blocks; k++) {
            const size_t at = data + k * block, len = std::min<size_t>(block, data + size - at); if (len < 4 * ch) break; Adpcm s[2]; const size_t first = c.data.size(), groups = (len - 4 * ch) / (4 * ch); c.data.resize(first + (1 + groups * 8) * ch);
            for (unsigned q = 0; q < ch; q++) {
                s[q].value = (int16_t)u16(at + 4 * q); s[q].index = std::min<int>(p[at + 4 * q + 2], 88); c.data[first + q] = (int16_t)s[q].value;
                for (size_t g = 0; g < groups; g++) for (int j = 0; j < 8; j++) { const uint8_t v = p[at + 4 * ch + (g * ch + q) * 4 + j / 2]; c.data[first + (1 + g * 8 + j) * ch + q] = (int16_t)s[q].Decode(j & 1 ? v >> 4 : v & 15); }
            }
        }
        if (total && c.data.size() > (size_t)total * ch) c.data.resize((size_t)total * ch);
    } else {
        const unsigned bytes = bits / 8; if (!((kind == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) || (kind == 3 && (bits == 32 || bits == 64)))) return fail("this kind of WAV file is not supported");
        const size_t frames = size / (bytes * ch); c.data.resize(frames * out);
        auto sample = [&](size_t i) -> float {
            if (kind == 3) { double v; if (bits == 32) { float f; memcpy(&f, p + i, 4); v = f; } else memcpy(&v, p + i, 8); return std::isfinite(v) ? (float)std::clamp(v, -8.0, 8.0) : 0; }
            if (bits == 8) return (p[i] - 128) / 128.0f; if (bits == 16) return (int16_t)u16(i) / 32768.0f; if (bits == 24) return (float)((int32_t)((uint32_t)p[i] << 8 | (uint32_t)p[i + 1] << 16 | (uint32_t)p[i + 2] << 24) / 2147483648.0); return (float)((int32_t)u32(i) / 2147483648.0);
        };
        for (size_t f = 0; f < frames; f++) {
            float v[2] = {}; for (unsigned q = 0; q < ch; q++) { const float x = sample(data + (f * ch + q) * bytes); if (q < 2) v[q] += x; else if (q != 3) for (float& y : v) y += x * 0.5f; }     // surround: the rest goes to both sides, without the bass channel
            for (int q = 0; q < out; q++) c.data[f * out + q] = (int16_t)std::lround(std::clamp(v[q] / (ch > 2 ? 1.5f : 1.0f), -1.0f, 32767 / 32768.0f) * 32768);
        }
    }
    return c.data.empty() ? fail("the file contains no sound") : true;
}
std::string Sounds::WriteWav(const SoundClip& c, bool compress) {
    std::string r; auto u16 = [&](unsigned v) { r += (char)v; r += (char)(v >> 8); }; auto u32 = [&](uint32_t v) { u16(v & 0xffff); u16(v >> 16); }; const unsigned ch = (unsigned)c.channels; const size_t frames = c.Frames();
    const unsigned block = compress ? 1024 * ch : 2 * ch, per = compress ? (1024 - 4) * 2 + 1 : 1; const uint32_t size = (uint32_t)((frames + per - 1) / per * block);
    r = "RIFF"; u32((compress ? 52 : 36) + size); r += "WAVEfmt "; u32(compress ? 20 : 16); u16(compress ? 0x11 : 1); u16(ch); u32((uint32_t)c.rate); u32((uint32_t)((uint64_t)c.rate * block / per)); u16(block); u16(compress ? 4 : 16);
    if (compress) { u16(2); u16(per); r += "fact"; u32(4); u32((uint32_t)frames); } r += "data"; u32(size); r.reserve(r.size() + size);
    if (!compress) { for (int16_t v : c.data) u16((uint16_t)v); return r; }
    Adpcm s[2]; auto at = [&](size_t f, unsigned q) { return (int)c.data[std::min(f, frames - 1) * ch + q]; };
    for (size_t f = 0; f < frames; f += per) {
        for (unsigned q = 0; q < ch; q++) { s[q].value = at(f, q); u16((uint16_t)(int16_t)s[q].value); r += (char)s[q].index; r += '\0'; }
        for (unsigned g = 0; g < per - 1; g += 8) for (unsigned q = 0; q < ch; q++) for (int j = 0; j < 8; j += 2) { const int low = s[q].Encode(at(f + 1 + g + j, q)), high = s[q].Encode(at(f + 2 + g + j, q)); r += (char)(low | high << 4); }
    }
    return r;
}

std::string Sounds::WriteRecording(const std::vector<float>& v) { SoundClip c; c.channels = 2; for (float x : v) c.data.push_back((int16_t)std::lround(std::clamp(x, -1.0f, 1.0f) * 32767)); return WriteWav(c, false); }

struct Loaded { std::shared_ptr<const SoundClip> clip; fs::file_time_type time; };
static std::map<std::string, Loaded> s_loaded; static std::string s_loadedFrom;
static fs::file_time_type TimeOf(const std::string& name) { std::error_code ec; auto t = fs::last_write_time(fs::u8path(Sounds::PathOf(name)), ec); return ec ? fs::file_time_type() : t; }
std::vector<std::string> Sounds::List() { return Assets::List("sounds", { ".wav" }, false); }
std::string Sounds::PathOf(const std::string& n) { return Assets::Root() + "/sounds/" + n + ".wav"; }
std::shared_ptr<const SoundClip> Sounds::Find(const std::string& name) {
    if (!Assets::SafeName(name)) return nullptr; if (s_loadedFrom != Assets::Root()) { s_loaded.clear(); s_loadedFrom = Assets::Root(); }
    if (auto i = s_loaded.find(name); i != s_loaded.end()) return i->second.clip;
    Loaded l; l.time = TimeOf(name); std::string text, error; auto c = std::make_shared<SoundClip>();
    if (ReadTextFile(PathOf(name), text)) { if (ReadWav(text, *c, error)) l.clip = c; else LOG_ERROR("The sound %s cannot be used: %s", name.c_str(), error.c_str()); }
    return (s_loaded[name] = l).clip;
}
void Sounds::Refresh() { for (auto i = s_loaded.begin(); i != s_loaded.end();) i = TimeOf(i->first) == i->second.time ? std::next(i) : s_loaded.erase(i); }

// ---------------------------------------------------------------- mixer

namespace {
struct Channel {
    uint64_t id = 0, object = 0; const Scene* scene = nullptr; std::shared_ptr<const SoundClip> clip; SoundParams p; double pos = 0;
    float left = 0, right = 0, open = 1, low[4] = {}, fade = 1, fadeStep = 0; bool fresh = true, stopping = false, held = false; float runs = 1; Audio::Heard heard; float loud = 0;
    float hidden = 0, hides = 0; bool unsure = false; int rest = 0;       // behind walls: as heard now, and where that goes
};
constexpr int kLookEvery = 6;        // frames between two looks for walls
constexpr int kBlock = 256; constexpr size_t kAudible = 48, kMost = 256;
struct Mixer {
    std::set<const Scene*> held; std::mutex lock; std::vector<Channel> all; uint64_t next = 1; Audio::Listener listener; const Scene* audience = nullptr; float volume = 1, groups[SoundGroups] = { 1, 1, 1, 1 }, limiter = 0, peak = 0, running = 1; bool paused = false;
    Channel* Find(uint64_t id) { for (auto& c : all) if (c.id == id) return &c; return nullptr; }
    void Stop(Channel& c, float fade) { if (c.held && c.runs <= 0) { c.held = false; c.stopping = true; c.fade = 0; c.fadeStep = -1; return; } c.held = false; if (c.fresh) { c.stopping = true; c.fade = 0; c.fadeStep = -1; return; } const float step = -1 / (std::max(fade, 0.01f) * Sounds::kRate); c.fadeStep = c.stopping ? std::min(c.fadeStep, step) : step; c.stopping = true; }      // never at once, which would click
};
Mixer& M() { static Mixer* m = new Mixer; return *m; }         // stays until the program ends, since the output may still use it
using Lock = std::lock_guard<std::mutex>;
}

const char* const kSoundGroups[SoundGroups] = { "Effects", "Music", "Voices", "Interface" };
int FindSoundGroup(const std::string& n) { for (int i = 0; i < SoundGroups; i++) { const std::string g = kSoundGroups[i]; if (g.size() == n.size() && std::equal(g.begin(), g.end(), n.begin(), [](char a, char b) { return tolower((unsigned char)a) == tolower((unsigned char)b); })) return i; } return -1; }
static int GroupOf(int g) { return g >= 0 && g < SoundGroups ? g : EffectSounds; }

Audio::Heard Audio::Hear(const Listener& l, const SoundParams& p, float hidden) {
    Heard h; if (!p.spatial) return h; const Vec4 d = Transpose(l.basis) * (p.position - l.pos); const float n = std::max(p.nearDistance, 0.01f), f = std::max(p.farDistance, n + 0.01f), far4 = Length(d);
    // The distance counts all four directions, but left and right exist only within the listener's slice.
    const float kept = std::clamp(hidden, 0.0f, 1.0f) * std::clamp(p.walls, 0.0f, 1.0f);        // a wall takes the high tones first
    const float gain = (1 - kept) * (far4 <= n ? 1 : n / far4 * std::clamp((f - far4) / (f - n), 0.0f, 1.0f)), flat = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z), side = d.x / std::max(flat, n) * 0.85f, a = (side + 1) * kPi / 4;
    h.left = gain * std::cos(a) * std::sqrt(2.0f); h.right = gain * std::sin(a) * std::sqrt(2.0f); const float w = std::fabs(d.w); h.muffled = std::clamp(p.muffling, 0.0f, 1.0f) * w / (w + 2); h.muffled = 1 - (1 - h.muffled) * (1 - 0.7f * kept); return h;
}
uint64_t Audio::Play(std::shared_ptr<const SoundClip> clip, const SoundParams& p, const Scene* scene, uint64_t object, float fadeIn) {
    if (!clip || clip->data.empty()) return 0; auto& m = M(); Lock hold(m.lock);
    if (m.all.size() >= kMost) { size_t drop = 0; for (size_t i = 0; i < m.all.size(); i++) if (m.all[i].p.loop < m.all[drop].p.loop) drop = i; m.all.erase(m.all.begin() + drop); }
    Channel c; c.id = m.next++; c.object = object; c.scene = scene; c.clip = std::move(clip); c.p = p; c.unsure = scene && p.spatial && p.walls > 0; if (fadeIn > 0) { c.fade = 0; c.fadeStep = 1 / (fadeIn * Sounds::kRate); } m.all.push_back(std::move(c)); return m.all.back().id;
}
bool Audio::IsPlaying(uint64_t id) { auto& m = M(); Lock h(m.lock); auto* c = m.Find(id); return c && !c->stopping; }
bool Audio::Get(uint64_t id, SoundParams& p) { auto& m = M(); Lock h(m.lock); auto* c = m.Find(id); if (!c) return false; p = c->p; return true; }
void Audio::Set(uint64_t id, const SoundParams& p) { auto& m = M(); Lock h(m.lock); if (auto* c = m.Find(id)) c->p = p; }
float Audio::Position(uint64_t id) { auto& m = M(); Lock h(m.lock); auto* c = m.Find(id); return c ? (float)(c->pos / c->clip->rate) : 0; }
void Audio::Stop(uint64_t id, float fade) { auto& m = M(); Lock h(m.lock); if (auto* c = m.Find(id)) m.Stop(*c, fade); }
void Audio::StopObject(const Scene* s, uint64_t o, float fade) { auto& m = M(); Lock h(m.lock); for (auto& c : m.all) if (c.scene == s && c.object == o) m.Stop(c, fade); }
void Audio::StopScene(const Scene* s, bool loops, float fade) { auto& m = M(); Lock h(m.lock); for (auto& c : m.all) if (c.scene == s && (c.p.loop || !loops)) m.Stop(c, fade); }
void Audio::StopAll() { auto& m = M(); Lock h(m.lock); m.volume = 1; std::fill(m.groups, m.groups + SoundGroups, 1.0f); if (m.paused) m.all.erase(std::remove_if(m.all.begin(), m.all.end(), [](auto& c) { return c.scene; }), m.all.end()); for (auto& c : m.all) m.Stop(c, 0); }
std::vector<Audio::Voice> Audio::Voices(const Scene* s) { std::vector<Voice> r; auto& m = M(); Lock h(m.lock); for (auto& c : m.all) if (c.scene == s && !c.stopping) r.push_back({ c.id, c.object, c.p.loop }); return r; }
void Audio::Hold(const Scene* s, bool on) {
    auto& m = M(); Lock h(m.lock); if (on == (m.held.count(s) > 0)) return; if (on) m.held.insert(s); else m.held.erase(s);
    for (auto& c : m.all) if (c.scene == s) c.held = on && !c.stopping && !(c.pos < 0.1 * c.clip->rate && !c.p.loop && !c.p.spatial);        // the click of the button that paused the game is heard to its end
}
void Audio::SetListener(const Listener& l) { auto& m = M(); Lock h(m.lock); m.listener = l; }
void Audio::SetPaused(bool p) { auto& m = M(); Lock h(m.lock); m.paused = p; }
void Audio::SetVolume(float v) { auto& m = M(); Lock h(m.lock); m.volume = std::clamp(v, 0.0f, 4.0f); }
float Audio::Volume() { auto& m = M(); Lock h(m.lock); return m.volume; }
void Audio::SetGroupVolume(int g, float v) { auto& m = M(); Lock h(m.lock); m.groups[GroupOf(g)] = std::clamp(v, 0.0f, 4.0f); }
float Audio::GroupVolume(int g) { auto& m = M(); Lock h(m.lock); return m.groups[GroupOf(g)]; }
std::vector<Audio::Unsure> Audio::LookFor(const Scene* s, Listener& l) {
    std::vector<Unsure> r; auto& m = M(); Lock h(m.lock); l = m.listener; if (m.audience && m.audience != s) return r; bool due = false;
    for (auto& c : m.all) if (c.scene == s && !c.stopping && c.p.spatial && c.p.walls > 0) due |= c.unsure || --c.rest <= 0;
    if (due) for (auto& c : m.all) if (c.scene == s && !c.stopping && c.p.spatial && c.p.walls > 0) {        // all at once, as preparing the walls is the larger part of the work
        c.rest = kLookEvery; if (Length(c.p.position - m.listener.pos) < c.p.farDistance) r.push_back({ c.id, c.object, c.p.position }); else c.unsure = false;
    }
    return r;
}
void Audio::Hide(uint64_t id, float hidden) { auto& m = M(); Lock h(m.lock); if (auto* c = m.Find(id)) { c->hides = std::clamp(hidden, 0.0f, 1.0f); if (c->unsure) c->hidden = c->hides; c->unsure = false; } }
float Audio::Peak() { auto& m = M(); Lock h(m.lock); float p = m.peak; m.peak = 0; return p; }

// Adds up to kBlock samples of one sound. false: it is over.
static bool Render(Channel& c, float* out, const float* running, int frames, bool audible) {
    const SoundClip& s = *c.clip; const int64_t n = (int64_t)s.Frames(); const int ch = s.channels; const int16_t* d = s.data.data(); const double step = (double)s.rate / Sounds::kRate * std::clamp(c.p.pitch, 0.05f, 8.0f);
    const float want[2] = { c.heard.left * c.p.volume, c.heard.right * c.p.volume }, m = c.heard.muffled, open = m > 0 ? 1 - std::exp(-2 * kPi * 20000 * std::pow(0.02f, m) / Sounds::kRate) : 1;       // a low pass: 20 kHz down to 400 Hz
    if (c.fresh) { c.left = want[0]; c.right = want[1]; c.open = open; c.fresh = false; }
    if (!audible) { c.pos += step * frames; c.left = want[0]; c.right = want[1]; c.open = open; c.fade += c.fadeStep * frames; c.runs = c.held ? 0.0f : 1.0f; }
    const float glide = 1 - std::exp(-1.0f / (0.008f * Sounds::kRate)); auto at = [&](int64_t i, int q) -> float { if (c.p.loop) { i %= n; if (i < 0) i += n; } else if (i < 0 || i >= n) return 0; return d[i * ch + q] / 32768.0f; };
    const float pause = (c.held ? -1 : 1) / (0.01f * Sounds::kRate);
    for (int i = 0; audible && i < frames; i++) {
        c.runs = std::clamp(c.runs + pause, 0.0f, 1.0f);
        if (c.pos >= (double)n) { if (!c.p.loop) return false; c.pos = std::fmod(c.pos, (double)n); }
        const int64_t k = (int64_t)c.pos; const float t = (float)(c.pos - (double)k); float v[2];
        for (int q = 0; q < ch; q++) { const float a = at(k - 1, q), b = at(k, q), e = at(k + 1, q), f = at(k + 2, q); v[q] = b + 0.5f * t * (e - a + t * (2 * a - 5 * b + 4 * e - f + t * (3 * (b - e) + f - a))); }       // Catmull-Rom
        if (ch == 1) v[1] = v[0]; else if (c.p.spatial) v[0] = v[1] = (v[0] + v[1]) * 0.5f;
        c.left += (want[0] - c.left) * glide; c.right += (want[1] - c.right) * glide; c.open += (open - c.open) * glide; c.fade += c.fadeStep; if (c.fade >= 1 && c.fadeStep > 0) { c.fade = 1; c.fadeStep = 0; } if (c.fade <= 0 && c.stopping) return false;
        for (int q = 0; q < 2; q++) { c.low[q] += (v[q] - c.low[q]) * c.open; c.low[q + 2] += (c.low[q] - c.low[q + 2]) * c.open; out[i * 2 + q] += c.low[q + 2] * (q ? c.right : c.left) * c.fade * c.runs * (c.scene ? running[i] : 1); }
        c.pos += step;
    }
    if (c.fade >= 1 && c.fadeStep > 0) { c.fade = 1; c.fadeStep = 0; } if (c.fade <= 0 && c.stopping) return false;
    if (c.pos >= (double)n) { if (!c.p.loop) return false; c.pos = std::fmod(c.pos, (double)n); } return true;
}
const Scene* Audio::Audience() { return M().audience; }
void Audio::SetAudience(const Scene* s) { auto& m = M(); Lock hold(m.lock); m.audience = s; }
void Audio::Mix(float* out, int frames) {
    auto& m = M(); Lock hold(m.lock); std::fill(out, out + frames * 2, 0.0f); std::vector<float> loud; loud.reserve(m.all.size());
    for (; frames > 0; out += kBlock * 2, frames -= kBlock) {
        const int n = std::min(frames, kBlock); float running[kBlock]; const float rate = 1 / (0.01f * Sounds::kRate); const bool silent = m.paused && m.running <= 0;
        for (int i = 0; i < n; i++) running[i] = m.running = std::clamp(m.running + (m.paused ? -rate : rate), 0.0f, 1.0f);
        loud.clear(); for (auto& c : m.all) { c.hidden += (c.hides - c.hidden) * (1 - std::exp(-(float)n / (0.08f * Sounds::kRate))); c.heard = Hear(m.listener, c.p, c.hidden); const float group = m.groups[GroupOf(c.p.group)]; c.heard.left *= group; c.heard.right *= group; if (c.scene && m.audience && c.scene != m.audience) c.heard = { 0, 0, 0 }; c.loud = std::max({ c.heard.left * c.p.volume, c.heard.right * c.p.volume, c.left, c.right }) * std::max(c.fade, 0.01f); loud.push_back(c.loud); }
        float least = 0; if (loud.size() > kAudible) { std::nth_element(loud.begin(), loud.begin() + kAudible, loud.end(), std::greater<float>()); least = loud[kAudible]; }     // only the loudest are worth the work
        for (size_t i = 0; i < m.all.size();) { auto& c = m.all[i]; if ((c.scene && silent) || (c.unsure && !c.stopping && (!m.audience || c.scene == m.audience)) || (c.held && c.runs <= 0) || Render(c, out, running, n, c.loud >= least && c.loud > 0.0001f)) i++; else m.all.erase(m.all.begin() + i); }
        for (int i = 0; i < n; i++) {          // many sounds together are turned down instead of cut off
            float* s = out + i * 2; s[0] *= m.volume; s[1] *= m.volume; m.limiter = std::max({ std::fabs(s[0]), std::fabs(s[1]), m.limiter * 0.99995f }); if (m.limiter > 0.95f) { s[0] *= 0.95f / m.limiter; s[1] *= 0.95f / m.limiter; } m.peak = std::max({ m.peak, std::fabs(s[0]), std::fabs(s[1]) });
        }
    }
}

// ---------------------------------------------------------------- component

REGISTER_COMPONENT(AudioSource, "Sound");
void AudioSource::Reflect(Visitor& v) {
    v.SoundRef("Sound", sound); v.Enum("Group", group, kSoundGroups, SoundGroups);
    v.Float("Volume", volume, 0.01f, 0, 4); v.Float("Pitch", pitch, 0.01f, 0.05f, 8);
    v.Bool("Loop", loop); v.Bool("Play On Start", playOnStart); v.Bool("Play On Collision", playOnCollision); v.Bool("In The World", spatial);
    if (spatial || !v.Interactive()) { v.Float("Near Distance", nearDistance, 0.05f, 0.01f, 1000); v.Float("Far Distance", farDistance, 0.2f, 0.02f, 10000); v.Float("W Muffling", muffling, 0.01f, 0, 1); v.Float("Wall Blocking", walls, 0.01f, 0, 1); }
}
SoundParams AudioSource::Params() const { SoundParams p; p.volume = volume; p.pitch = pitch; p.nearDistance = nearDistance; p.farDistance = farDistance; p.muffling = muffling; p.walls = walls; p.group = group; p.loop = loop; p.spatial = spatial; p.position = owner->WorldPosition(); return p; }
bool AudioSource::Play(Scene& s, float fadeIn) {
    Audio::Stop(voice); voice = 0; playing = sound; if (sound.empty()) return false; auto clip = Sounds::Find(sound); if (!clip) { LOG_ERROR("%s cannot play the sound '%s', which is missing or damaged", owner->name.c_str(), sound.c_str()); return false; }
    voice = Audio::Play(clip, Params(), &s, owner->id, fadeIn); return true;
}
void AudioSource::Start(Scene& s) { if (playOnStart) Play(s); else if (!sound.empty()) Sounds::Find(sound); }        // reads the file before it is needed
void AudioSource::Update(Scene& s, float) { if (!voice || !Audio::IsPlaying(voice)) return; if (sound != playing) Play(s); else Audio::Set(voice, Params()); }
void AudioSource::OnCollision(Scene& s, GameObject&) { if (!playOnCollision || (lastHit >= 0 && s.time - lastHit < 0.08f)) return; lastHit = s.time; Play(s); }

// Which part of a sound is behind walls: from it to the ears and to six places around them, so that it changes softly at an edge, also at one along W.
static void LookForWalls(Scene& s, const GameObject* ears) {
    Audio::Listener l; const auto all = Audio::LookFor(&s, l); if (all.empty()) return;
    const GameObject* me = ears; for (auto* o = ears; o; o = o->parent) if (o->Get<Rigidbody>()) me = o;       // the player does not stand in their own way
    float reach = 1; for (auto& u : all) reach = std::max(reach, Length(u.position - l.pos) + 1); CollisionSpace space(s); space.Around(l.pos, reach);
    Vec4 ends[7]; int n = 0; ends[n++] = l.pos; for (int axis : { 0, 1, 3 }) for (float side : { -0.4f, 0.4f }) { const Vec4 to = l.pos + l.basis * Axis(axis) * side; ends[n++] = space.Blocked(l.pos, to, me) ? l.pos : to; }      // not through the wall one stands at
    for (auto& u : all) { const auto* from = u.object ? s.Find(u.object) : nullptr; int hidden = 0; for (auto& to : ends) hidden += space.Blocked(u.position, to, me, from, &l.pos); Audio::Hide(u.id, hidden / 7.0f); }
}
void PlaySounds(Scene& s) {
    const GameObject* ears = nullptr;
    if (auto* a = Audio::Audience(); !a || a == &s) if (auto* c = FindGameCamera(s)) {
        Audio::Listener l{ c->owner->WorldPosition(), c->owner->WorldRotation() };
        if (VR::IsActive()) if (auto h = VR::HeadInScene(s); h.tracked) l = { h.pos, h.rot };
        Audio::SetListener(l); ears = c->owner;
    }
    for (auto& v : Audio::Voices(&s)) if (v.object) {
        auto* o = s.Find(v.object); bool live = o && o->IsActiveInHierarchy(); if (live) for (auto& c : o->components) if (auto* a = dynamic_cast<AudioSource*>(c.get()); a && a->voice == v.id) live = a->enabled;
        if (live) { SoundParams p; if (Audio::Get(v.id, p) && p.spatial) { p.position = o->WorldPosition(); Audio::Set(v.id, p); } } else if (v.loop) Audio::Stop(v.id, 0.05f);      // what plays once may finish after its object is gone
    }
    LookForWalls(s, ears);
}
