#include "Humanoid.h"
#include "Animation.h"
#include "Components.h"
#include "Log.h"
#include "Physics4D.h"
#include <cstring>
#include <map>
#include <memory>

using namespace Human;
namespace {
using V = Vec4;
V Cross3(const V& a, const V& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0 }; }
V Flat(V v) { v.w = 0; return v; }
// Turns as quaternions
V Mul(const V& a, const V& b) { return { a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z }; }
V Back(const V& q) { return { -q.x, -q.y, -q.z, q.w }; }
V Turned(const V& q, const V& v) { const V u = Flat(q), t = Cross3(u, v) * 2; return Flat(v + t * q.w + Cross3(u, t)); }
V About(const V& axis, float degrees) { const float a = degrees * kDeg / 2; V q = axis * std::sin(a); q.w = std::cos(a); return q; }
V X(float d) { return About({ 1, 0, 0, 0 }, d); }
V Y(float d) { return About({ 0, 1, 0, 0 }, d); }
V Z(float d) { return About({ 0, 0, 1, 0 }, d); }
V Slerp(const V& a, V b, float t) {
    float d = Dot(a, b); if (d < 0) { b = -b; d = -d; } if (d > 0.9995f) return Normalize(Lerp(a, b, t));
    const float angle = std::acos(d); return Normalize(a * std::sin((1 - t) * angle) + b * std::sin(t * angle));
}
V Between(const V& a, const V& b) {                     // the shortest turn from one direction to another
    const V p = Normalize(a), q = Normalize(b); const float d = Dot(p, q); if (d < -0.9999f) { V n = Cross3(p, std::fabs(p.y) < 0.9f ? V(0, 1, 0, 0) : V(1, 0, 0, 0)); return Flat(Normalize(n)); }
    V r = Cross3(p, q); r.w = 1 + d; return Normalize(r);
}
std::vector<Affine4> Places(const Skeleton& s, const Skeleton::Pose& p) { return s.Places(p); }

const char* const kNames[Count] = { "Hips", "Spine", "Chest", "Neck", "Head", "Left Shoulder", "Left Upper Arm", "Left Forearm", "Left Hand", "Right Shoulder", "Right Upper Arm", "Right Forearm", "Right Hand",
    "Left Thigh", "Left Shin", "Left Foot", "Left Toes", "Right Thigh", "Right Shin", "Right Foot", "Right Toes" };
const int kParents[Count] = { -1, Hips, Spine, Chest, Neck, Chest, LeftShoulder, LeftUpperArm, LeftForearm, Chest, RightShoulder, RightUpperArm, RightForearm, Hips, LeftThigh, LeftShin, LeftFoot, Hips, RightThigh, RightShin, RightFoot };
}

const char* Human::NameOf(int b) { return b >= 0 && b < Count ? kNames[b] : ""; }
int Human::ParentOf(int b) { return kParents[b]; }
int Human::MirrorOf(int b) { return b >= LeftShoulder && b <= LeftHand ? b + 4 : b >= RightShoulder && b <= RightHand ? b - 4 : b >= LeftThigh && b <= LeftToes ? b + 4 : b >= RightThigh ? b - 4 : b; }
bool Human::Needed(int b) { return b == Hips || b == Head || b == LeftUpperArm || b == LeftForearm || b == RightUpperArm || b == RightForearm || b == LeftThigh || b == LeftShin || b == RightThigh || b == RightShin; }
int Human::Find(const std::string& name) {
    auto plain = [](const std::string& s) { std::string r; for (char c : s) if (isalnum((unsigned char)c)) r += (char)tolower((unsigned char)c); return r; };
    const std::string want = plain(name); for (int i = 0; i < Count; i++) if (plain(kNames[i]) == want) return i; return -1;
}

// ---------------------------------------------------------------- which bone is what

Skeleton::HumanMap Human::Detect(const Skeleton& s) {
    Skeleton::HumanMap none; none.fill(-1); auto r = none; const int n = (int)s.bones.size(); struct Word { std::string text; int side = 0; }; std::vector<Word> words(n);      // side: 1 left, 2 right
    auto is = [](const std::string& t, std::initializer_list<const char*> list) { for (auto* x : list) if (t == x) return true; return false; };
    for (int i = 0; i < n; i++) {
        // "mixamorig:LeftUpLeg", "upperarm_l", "J_Bip_L_UpperArm", "DEF-thigh.R" and "ArmL" become a word and a side.
        std::string name = s.bones[i].name; if (const size_t c = name.rfind(':'); c != std::string::npos) name = name.substr(c + 1);
        std::vector<std::string> parts(1); char before = 0; for (size_t k = 0; k < name.size(); k++) {
            const char c = name[k]; const bool next = k + 1 < name.size() && islower((unsigned char)name[k + 1]); if (!isalnum((unsigned char)c)) { parts.emplace_back(); before = 0; continue; }
            if (isupper((unsigned char)c) && before && (!isupper((unsigned char)before) || next)) parts.emplace_back(); parts.back() += (char)tolower((unsigned char)c); before = c;
        }
        auto& w = words[i]; for (auto& p : parts) {
            if (p.empty() || is(p, { "j", "bip", "bip01", "bip001", "biped", "valve", "valvebiped", "def", "org", "mixamorig", "rig", "c", "bone", "b", "jnt", "joint", "bn", "skel", "m", "mid" })) continue;
            if (p == "l" || p == "left") { w.side = 1; continue; } if (p == "r" || p == "right") { w.side = 2; continue; }
            for (int side = 1; side < 3; side++) { const std::string t = side == 1 ? "left" : "right"; if (p.size() > t.size() && !p.compare(0, t.size(), t)) { w.side = side; p = p.substr(t.size()); } }
            w.text += p;
        }
        while (!w.text.empty() && isdigit((unsigned char)w.text.back()) && w.text.compare(0, 5, "spine")) w.text.pop_back();
        for (auto* no : { "twist", "roll", "ik", "pole", "target", "ctrl", "control", "end", "nub", "helper", "thumb", "index", "middle", "ring", "pinky", "little", "finger", "top", "jiggle", "breast", "eye", "jaw", "hair" }) if (const size_t at = w.text.find(no); at != std::string::npos && (strlen(no) > 3 || at + strlen(no) == w.text.size() || at == 0)) { w.text.clear(); break; }
    }
    std::vector<int> depth(n); for (int i = 0; i < n; i++) depth[i] = s.bones[i].parent < 0 ? 0 : depth[s.bones[i].parent] + 1;
    auto first = [&](int side, std::initializer_list<const char*> list) { int best = -1; for (int i = 0; i < n; i++) if (words[i].side == side && is(words[i].text, list) && (best < 0 || depth[i] < depth[best])) best = i; return best; };
    auto below = [&](int i, int top) { for (; i >= 0; i = s.bones[i].parent) if (i == top) return true; return false; };

    r[Head] = first(0, { "head" }); r[Neck] = first(0, { "neck", "neck01" }); r[Hips] = first(0, { "hips", "hip", "pelvis" });
    for (int k = 0; k < 2; k++) {
        const int side = k + 1, arm = k ? RightShoulder : LeftShoulder, leg = k ? RightThigh : LeftThigh;
        r[arm] = first(side, { "shoulder", "clavicle", "collar", "collarbone", "clav" }); r[arm + 2] = first(side, { "forearm", "lowerarm", "lowarm", "elbow", "armlower", "lowerarm01" }); r[arm + 3] = first(side, { "hand", "wrist", "palm" });
        r[arm + 1] = first(side, { "upperarm", "uparm", "armupper", "bicep", "upperarm01" }); if (const int blade = first(side, { "scapula" }); blade >= 0) { if (r[arm + 1] < 0) r[arm + 1] = r[arm]; r[arm] = blade; }      // Advanced Skeleton
        if (r[arm + 1] < 0) r[arm + 1] = first(side, { "arm" }); if (r[arm + 1] < 0) { r[arm + 1] = r[arm]; r[arm] = -1; }      // some call the upper arm a shoulder
        if (r[arm + 2] < 0 && r[arm + 3] >= 0 && r[arm + 1] >= 0 && s.bones[r[arm + 3]].parent == r[arm + 1]) { r[arm + 2] = r[arm + 3]; r[arm + 3] = -1; }                                                     // arms of two bones
        r[leg] = first(side, { "thigh", "upleg", "upperleg", "legupper", "thigh01" }); r[leg + 1] = first(side, { "shin", "calf", "lowerleg", "lowleg", "knee", "leglower", "calf01" });
        const int plain = first(side, { "leg" }); if (r[leg] < 0) r[leg] = plain; else if (r[leg + 1] < 0) r[leg + 1] = plain; if (r[leg] < 0) { r[leg] = first(side, { "hip" }); }
        r[leg + 2] = first(side, { "foot", "ankle" }); r[leg + 3] = first(side, { "toe", "toes", "toebase", "ball", "toe0" });
    }
    // Rigify calls the whole back "spine", from the hips to the head.
    if (r[Hips] < 0 && r[LeftThigh] >= 0) { int p = s.bones[r[LeftThigh]].parent; while (p >= 0 && !below(r[RightThigh], p)) p = s.bones[p].parent; r[Hips] = p; }
    if (r[Head] < 0) { for (int i = 0; i < n; i++) if (!words[i].text.compare(0, 5, "spine") && (r[Head] < 0 || depth[i] > depth[r[Head]])) r[Head] = i; if (r[Head] >= 0 && r[Neck] < 0) r[Neck] = s.bones[r[Head]].parent; }
    if (r[Hips] >= 0 && r[Head] >= 0) {
        // What lies between the hips and the arms is the back.
        int joint = r[LeftShoulder] >= 0 ? r[LeftShoulder] : r[LeftUpperArm]; std::vector<int> back; for (int i = joint >= 0 ? s.bones[joint].parent : -1; i >= 0 && i != r[Hips]; i = s.bones[i].parent) back.insert(back.begin(), i);
        if (!back.empty()) r[Spine] = back[0]; if (back.size() > 1) r[Chest] = back.back(); if (r[Neck] == r[Spine] || r[Neck] == r[Chest] || r[Neck] == r[Hips]) r[Neck] = -1;
    }
    for (int b = 1; b < Count; b++) if (r[b] >= 0) { int p = kParents[b]; while (p >= 0 && r[p] < 0) p = kParents[p]; if (p >= 0 && (r[b] == r[p] || !below(r[b], r[p]))) r[b] = -1; }
    Skeleton copy; copy.bones = s.bones; copy.place = s.place; copy.human = r; return Human::Problem(copy).empty() ? r : none;
}
std::string Human::Problem(const Skeleton& s) {
    auto& h = s.human; const int n = (int)s.bones.size(); std::string missing; for (int b = 0; b < Count; b++) if (Needed(b) && (h[b] < 0 || h[b] >= n)) missing += (missing.empty() ? "" : ", ") + std::string(kNames[b]); if (!missing.empty()) return "Not chosen yet: " + missing;
    for (int b = 0; b < Count; b++) if (h[b] >= n) return std::string(kNames[b]) + " is a bone that does not exist"; else if (h[b] >= 0) {
        for (int k = 0; k < b; k++) if (h[k] == h[b]) return std::string(kNames[k]) + " and " + kNames[b] + " are the same bone";
        int p = kParents[b]; while (p >= 0 && h[p] < 0) p = kParents[p]; if (p < 0) continue; int i = s.bones[h[b]].parent; while (i >= 0 && i != h[p]) i = s.bones[i].parent; if (i < 0) return std::string(kNames[b]) + " does not hang on " + kNames[p];
    }
    const auto at = Places(s, s.Rest()); if (Length(at[h[LeftThigh]].t - at[h[RightThigh]].t) < 1e-6f && Length(at[h[LeftUpperArm]].t - at[h[RightUpperArm]].t) < 1e-6f) return "Its left and right are at the same place"; return "";
}

// ---------------------------------------------------------------- from bones to a body and back

std::vector<Vec4> Rig::Turns(const Skeleton::Pose& p) const { std::vector<Vec4> r(p.size()); for (size_t i = 0; i < p.size(); i++) { const V own = Normalize(p[i].turn); r[i] = s->bones[i].parent < 0 ? own : Mul(r[s->bones[i].parent], own); } return r; }
Vec4 Rig::FromBody(const Vec4& q) const { V r = (axes.Col(0) * q.x + axes.Col(1) * q.y + axes.Col(2) * q.z) * side; r.w = q.w; return r; }
Vec4 Rig::ToBody(const Vec4& q) const { const V v = Flat(q); return { Dot(axes.Col(0), v) * side, Dot(axes.Col(1), v) * side, Dot(axes.Col(2), v) * side, q.w }; }
Rig::Rig(const Skeleton& skeleton) : s(&skeleton), part(skeleton.bones.size(), -1) {
    auto& h = s->human; for (int b = 0; b < Count; b++) if (h[b] >= 0 && h[b] < (int)part.size()) part[h[b]] = b;
    const auto pose = s->Rest(); const auto at = Places(*s, pose); const auto turns = Turns(pose); auto place = [&](int b) { return at[h[b]].t; };
    // The model stands upright along y. In the space of its file, forward follows from left and up; mirrored spaces need the other side.
    const Mat4 in = Inverse(s->place.m); const V a = s->place.m.Col(0), b2 = s->place.m.Col(1), c = s->place.m.Col(2); const bool mirrored = Dot(Cross3(a, b2), c) < 0;
    const V up = Normalize(Flat(in * V(0, 1, 0, 0))); V left = place(LeftThigh) - place(RightThigh); left = left - up * Dot(left, up); const V arms = place(LeftUpperArm) - place(RightUpperArm); if (Length(left) < 0.05f * Length(arms)) left = arms - up * Dot(arms, up); left = Normalize(Flat(left));
    side = mirrored ? 1.0f : -1.0f; axes.SetCol(0, left); axes.SetCol(1, up); axes.SetCol(2, Cross3(left, up) * side); axes.SetCol(3, { 0, 0, 0, 1 });
    // Models are made with their arms at different heights. Straighten arms and legs, so that all of them start out alike.
    V fix[Count]; for (int b = 0; b < Count; b++) {
        fix[b] = { 0, 0, 0, 1 }; if (h[b] < 0) continue; const bool arm = b == LeftUpperArm || b == LeftForearm || b == RightUpperArm || b == RightForearm, legs = b == LeftThigh || b == LeftShin || b == RightThigh || b == RightShin;
        if (b == LeftForearm || b == RightForearm || b == LeftHand || b == RightHand || b == LeftShin || b == RightShin) fix[b] = fix[kParents[b]];
        int next = arm || legs ? h[b + 1] : -1; if ((arm || legs) && next < 0) for (size_t i = 0; i < part.size() && next < 0; i++) if (s->bones[i].parent == h[b] && Length(at[i].t - at[h[b]].t) > 1e-6f) next = (int)i;
        if (next >= 0) { const V to = arm ? left * (b < RightShoulder ? 1.0f : -1.0f) : -up, now = Turned(fix[b], Flat(at[next].t - at[h[b]].t)); if (Length(now) > 1e-6f) fix[b] = Mul(Between(now, to), fix[b]); }
        rest[b] = Mul(fix[b], turns[h[b]]);
    }
    for (int b = 0; b < Count; b++) if (h[b] < 0) rest[b] = { 0, 0, 0, 1 };
    hips = Flat(place(Hips)); leg = 0; for (int k : { LeftThigh, RightThigh }) { leg += Length(place(k) - place(k + 1)) / 2; if (h[k + 2] >= 0) leg += Length(place(k + 1) - place(k + 2)) / 2; else leg += Length(place(k) - place(k + 1)) / 2; } leg = std::max(leg, 1e-5f);
}
Pose Rig::Read(const Skeleton::Pose& p) const {
    Pose r; const auto turns = Turns(p); for (int b = 0; b < Count; b++) if (s->human[b] >= 0) r.turn[b] = Normalize(ToBody(Mul(turns[s->human[b]], Back(rest[b])))); else if (kParents[b] >= 0) r.turn[b] = r.turn[kParents[b]];
    const V d = (Places(*s, p)[s->human[Hips]].t - hips) / leg; r.hips = { Dot(d, axes.Col(0)), Dot(d, axes.Col(1)), Dot(d, axes.Col(2)), 0 }; return r;
}
static void PutHips(const Rig& r, Skeleton::Pose& p, const Vec4& at) {
    const int i = r.s->human[Hips], up = r.s->bones[i].parent; Affine4 above; std::vector<int> chain; for (int k = up; k >= 0; k = r.s->bones[k].parent) chain.push_back(k); for (size_t k = chain.size(); k-- > 0;) above = above * Skeleton::Local(p[chain[k]]); p[i].move = Flat(Inverse(above).Point(at));
}
void Rig::Write(const Pose& h, Skeleton::Pose& p) const {
    std::vector<V> now(p.size()); for (size_t i = 0; i < p.size(); i++) {
        const int up = s->bones[i].parent; const V above = up < 0 ? V(0, 0, 0, 1) : now[up]; if (part[i] < 0) { now[i] = Mul(above, Normalize(p[i].turn)); continue; }
        now[i] = Normalize(Mul(FromBody(h.turn[part[i]]), rest[part[i]])); p[i].turn = Normalize(Mul(Back(above), now[i]));
    }
    PutHips(*this, p, hips + (axes.Col(0) * h.hips.x + axes.Col(1) * h.hips.y + axes.Col(2) * h.hips.z) * leg);
}
void Rig::MoveHips(Skeleton::Pose& p, const Vec4& by) const { PutHips(*this, p, Flat(Places(*s, p)[s->human[Hips]].t) + (axes.Col(0) * by.x + axes.Col(1) * by.y + axes.Col(2) * by.z) * leg); }
void Rig::Reach(Skeleton::Pose& p, int end, const Vec4& target, float amount) const {
    const int c = s->human[end], b = s->human[end - 1], a = s->human[end - 2]; if (a < 0 || b < 0 || c < 0 || amount <= 0) return; const auto at = Places(*s, p); const auto turns = Turns(p); const V A = Flat(at[a].t), B = Flat(at[b].t), C = Flat(at[c].t);
    const float u = Length(B - A), l = Length(C - B); if (u < 1e-6f || l < 1e-6f) return; const V goal = Lerp(C, Flat(Inverse(s->place).Point(target)), std::min(amount, 1.0f)); V way = goal - A; float far = Length(way); if (far < 1e-6f) return; way = way / far; far = std::clamp(far, std::fabs(u - l) * 1.01f + 1e-5f, (u + l) * 0.9995f);
    // The elbow stays on the side where it is. If the arm is straight, elbows go down and back, and knees forward.
    V out = (B - A) - way * Dot(B - A, way); const bool arm = end == LeftHand || end == RightHand; const V hint = arm ? -axes.Col(2) - axes.Col(1) : axes.Col(2); const float bent = Length(out) / u; if (bent < 0.15f) out = out * (bent / 0.15f) + (hint - way * Dot(hint, way)) * (u * (1 - bent / 0.15f)); if (Length(out) < 1e-6f) out = axes.Col(0) - way * Dot(axes.Col(0), way); out = Normalize(out);
    const float x = (u * u - l * l + far * far) / (2 * far), y = std::sqrt(std::max(u * u - x * x, 0.0f)); const V elbow = A + way * x + out * y, tip = A + way * far;
    const V first = Between(B - A, elbow - A), second = Mul(Between(Turned(first, C - B), tip - elbow), first); auto put = [&](int bone, const V& turn, const V& above) { const int up = s->bones[bone].parent; p[bone].turn = Normalize(Mul(Back(up < 0 ? V(0, 0, 0, 1) : Mul(above, turns[up])), Mul(turn, turns[bone]))); };
    put(a, first, { 0, 0, 0, 1 }); put(b, second, first);
}
void Rig::Look(Skeleton::Pose& p, const Vec4& target, float amount) const {
    auto h = Read(p); const V d = Flat(Inverse(s->place).Point(target)) - Flat(Places(*s, p)[s->human[Head]].t); const V chest = h.turn[Chest], v = Turned(Back(chest), { Dot(d, axes.Col(0)), Dot(d, axes.Col(1)), Dot(d, axes.Col(2)), 0 }); if (Length(v) < 1e-6f) return;
    // Nobody turns their head all the way around: what is behind is let go.
    const float yaw = std::atan2(v.x, v.z) / kDeg, pitch = std::atan2(v.y, std::sqrt(v.x * v.x + v.z * v.z)) / kDeg; amount *= std::clamp((150 - std::fabs(yaw)) / 40, 0.0f, 1.0f); if (amount <= 0) return; auto to = [&](float part) { return Mul(chest, Mul(Y(std::clamp(yaw, -75.0f, 75.0f) * part), X(-std::clamp(pitch, -40.0f, 50.0f) * part))); };
    const auto turns = Turns(p); V above = { 0, 0, 0, 1 }; for (int b : { Neck, Head }) if (const int i = s->human[b]; i >= 0) {
        const V now = Mul(FromBody(Slerp(h.turn[b], to(b == Neck ? 0.4f : 1.0f), amount)), rest[b]); const int up = s->bones[i].parent; p[i].turn = Normalize(Mul(Back(up < 0 ? V(0, 0, 0, 1) : Mul(above, turns[up])), now)); above = Mul(now, Back(turns[i]));
    }
}
static std::map<const Skeleton*, std::unique_ptr<Rig>> s_rigs; static std::map<std::pair<const Model*, std::string>, float> s_paces;
const Rig& Human::RigOf(const Skeleton& s) { auto& r = s_rigs[&s]; if (!r) r = std::make_unique<Rig>(s); return *r; }
void Human::Forget() { s_rigs.clear(); s_paces.clear(); }

// ---------------------------------------------------------------- movements without a file

namespace {
struct Made { const char* name; float length; }; const Made kMade[] = { { "Idle", 4 }, { "Walk", 1.1f }, { "Run", 0.72f }, { "Jump", 1 }, { "Wave", 1.6f }, { "Cheer", 1 }, { "Dance", 2 }, { "Sit", 4 }, { "Arms Out", 1 } };
enum { Idle, Walk, Run, Jump, Wave, Cheer, Dance, Sit, ArmsOut };
}
const std::vector<std::string>& Human::Movements() { static const std::vector<std::string> r = [] { std::vector<std::string> n; for (auto& m : kMade) n.push_back(m.name); return n; }(); return r; }
float Human::LengthOf(int m) { return kMade[m].length; }
Pose Human::Move(int m, float time) {
    // Each part is turned compared to the one it hangs on. Angles in degrees.
    V own[Count]; for (auto& q : own) q = { 0, 0, 0, 1 }; Pose r; if (m == ArmsOut) return r; const float p = time / kMade[m].length * 2 * kPi, s = std::sin(p), c = std::cos(p);
    auto arm = [&](int k, float down, float swing, float elbow) { const float d = k ? 1.0f : -1.0f; own[k ? RightUpperArm : LeftUpperArm] = Mul(X(-swing), Z(d * down)); own[k ? RightForearm : LeftForearm] = Y(d * elbow); };
    float lift = 0, reach = 0; auto leg = [&](int k, float forward, float knee, float toes, float apart = 0) { const int b = k ? RightThigh : LeftThigh; own[b] = Mul(X(-forward), Z(k ? -apart : apart)); own[b + 1] = X(knee); own[b + 2] = X(toes - knee + forward); reach = std::max(reach, 0.52f * std::cos(forward * kDeg) + 0.48f * std::cos((forward - knee) * kDeg)); };       // toes: how far they point down
    auto rise = [](float x) { return x > 0 ? x : 0; };
    if (m == Walk || m == Run) {
        const bool run = m == Run; for (int k = 0; k < 2; k++) { const float f = k ? -s : s, g = k ? -c : c; leg(k, run ? 40 * f + 8 : 25 * f, run ? 18 + 80 * rise(g) : 5 + 48 * rise(g) * rise(g), run ? 35 * rise(-f) - 5 * rise(f) : 28 * rise(-f) - 14 * rise(f)); arm(k, run ? 72.0f : 80.0f, run ? -38 * f : -22 * f, run ? 85.0f : 16 - 8 * f); }
        own[Hips] = Y(run ? -8 * s : -5 * s); own[Spine] = Mul(X(run ? 9.0f : 2.0f), Y(run ? 10 * s : 7 * s)); own[Neck] = X(run ? -6.0f : 0.0f); own[Head] = Y(-3 * s); r.hips.x = run ? 0 : -0.02f * c; lift = run ? 0.09f * std::fabs(c) : 0;
    } else if (m == Jump) { leg(0, 32 + 5 * s, 62 + 6 * s, 20); leg(1, 6 - 5 * s, 28 + 6 * s, 30); arm(0, 20 + 8 * s, 15, 30); arm(1, 20 - 8 * s, -10, 30); own[Spine] = X(6); own[Neck] = X(-5); reach = 1; }
    else if (m == Sit) { leg(0, 88, 88, 0, 6); leg(1, 88, 88, 0, 6); arm(0, 78, 34, 42); arm(1, 78, 34, 42); own[Spine] = X(3 + 1.0f * s); own[Head] = X(-2 - s); }
    else if (m == Cheer) { const float up = std::fabs(std::sin(p)); leg(0, 14 * (1 - up), 28 * (1 - up), 18 * up); leg(1, 14 * (1 - up), 28 * (1 - up), 18 * up); for (int k = 0; k < 2; k++) arm(k, -58 - 14 * up, 0, 20); own[Head] = X(-10); lift = 0.16f * up; }
    else if (m == Dance) {
        for (int k = 0; k < 2; k++) { const float f = k ? -s : s; leg(k, 14 + 12 * rise(f), 28 + 24 * rise(f), 12 * rise(f), 4); arm(k, 48 + 22 * f, 30 + 20 * std::sin(2 * p), 95 + 15 * f); } own[Hips] = Mul(Y(12 * s), Z(5 * s)); own[Spine] = Mul(Y(-20 * s), Z(-9 * s)); own[Head] = X(6 * std::sin(2 * p)); r.hips.x = 0.09f * s;
    } else {
        leg(0, 2, 4, 0, 2); leg(1, 2, 4, 0, 2); arm(0, 80, 3 + s, 14); arm(1, 80, 3 + s, 14); own[Spine] = X(1.2f * s); own[Head] = Mul(X(-0.8f * s), Y(3 * std::sin(p / 1))); r.hips.x = 0;
        if (m == Wave) { own[RightUpperArm] = Mul(Z(-12), Y(-12)); own[RightForearm] = Z(-78 + 24 * std::sin(2 * p)); own[Head] = Z(4); own[Spine] = Z(-2); }
    }
    r.hips.y = reach - 1 + lift; for (int b = 0; b < Count; b++) r.turn[b] = kParents[b] < 0 ? own[b] : Mul(r.turn[kParents[b]], own[b]); return r;
}

// ---------------------------------------------------------------- movements by name

Motion Motion::Find(const Model& m, const std::string& name) {
    Motion r; if (auto* c = m.skeleton.Find(name)) { r.clip = c; r.length = c->length; return r; } if (!Is(m.skeleton)) return r; const size_t own = strlen(kFolder);
    if (!name.compare(0, own, kFolder)) { auto& all = Movements(); for (size_t i = 0; i < all.size(); i++) if (!name.compare(own, std::string::npos, all[i])) { r.made = (int)i; r.length = LengthOf((int)i); return r; } }
    for (size_t at = name.find('/'); at != std::string::npos; at = name.find('/', at + 1)) if (auto* o = Models::Find(name.substr(0, at)); o && Is(o->skeleton) && o->Moves()) if (auto* c = o->skeleton.Find(name.substr(at + 1))) { r.clip = c; r.from = o == &m ? nullptr : &o->skeleton; r.length = c->length; return r; }
    return r;
}
std::vector<std::string> Motion::Shared(const Model& m) {
    std::vector<std::string> r; if (!Is(m.skeleton)) return r; for (auto& n : Movements()) r.push_back(kFolder + n);
    for (auto& n : Models::List()) if (auto* o = Models::Find(n); o && o != &m && o->Moves() && Is(o->skeleton)) for (auto& c : o->skeleton.clips) r.push_back(n + "/" + c.name); return r;
}
void Motion::Pose(const Skeleton& s, float time, bool inPlace, Skeleton::Pose& out) const {
    out = s.Rest(); if (made >= 0) { RigOf(s).Write(Human::Move(made, time), out); return; } if (!clip) return; const Skeleton& source = from ? *from : s; const bool human = Is(source);
    Vec4 drift; if (inPlace && human && length > 0) { auto a = source.Rest(), b = a; source.Sample(*clip, 0, a); source.Sample(*clip, length, b); auto& rig = RigOf(source); drift = (rig.Read(b).hips - rig.Read(a).hips) * (time / length); drift.y = 0; }
    if (!from) { s.Sample(*clip, time, out); if (Dot(drift, drift) > 0) RigOf(s).MoveHips(out, -drift); return; }
    auto theirs = source.Rest(); source.Sample(*clip, time, theirs); auto h = RigOf(source).Read(theirs); h.hips -= drift; RigOf(s).Write(h, out);
}
float Motion::Pace(const Model& m, const std::string& name) {
    const std::pair<const Model*, std::string> key{ &m, name }; if (auto i = s_paces.find(key); i != s_paces.end()) return i->second; float& r = s_paces[key]; r = 0; const Motion f = Find(m, name); if (!f || !Is(m.skeleton) || f.length <= 0) return r;
    // The foot that is lower stands on the ground. It should not slide, so its speed is the speed of the walk.
    auto& rig = RigOf(m.skeleton); auto end = [&](int k) { const int b = m.skeleton.human[k + 2]; return b >= 0 ? b : m.skeleton.human[k + 1]; }; const int feet[2] = { end(LeftThigh), end(RightThigh) }; const int steps = 48; Vec4 before[2]; double way = 0, time = 0;
    for (int i = 0; i <= steps; i++) {
        Skeleton::Pose p; f.Pose(m.skeleton, f.length * i / steps, true, p); const auto at = Places(m.skeleton, p); Vec4 now[2]; for (int k = 0; k < 2; k++) now[k] = Flat(at[feet[k]].t); const Vec4 up = rig.axes.Col(1); const int low = Dot(now[0], up) < Dot(now[1], up) ? 0 : 1;
        if (i) if (const float back = -Dot(now[low] - before[low], rig.axes.Col(2)); back > 0) { way += back; time += f.length / steps; } before[0] = now[0]; before[1] = now[1];
    }
    return r = time > 0 ? float(way / time) * Length(m.skeleton.place.m * rig.axes.Col(2)) : 0;
}

// ---------------------------------------------------------------- components

REGISTER_COMPONENT(Humanoid, "Animation");
REGISTER_COMPONENT(BoneAttachment, "Animation");
static const Model* HumanModel(const GameObject& o) { auto* r = o.Get<MeshRenderer>(); if (!r) return nullptr; auto* m = Models::Find(r->mesh); return m && m->Moves() && Is(m->skeleton) ? m : nullptr; }
GameObject* FigureOf(GameObject& o) { if (HumanModel(o)) return &o; for (auto& c : o.children) if (!c->destroyed) if (auto* f = FigureOf(*c)) return f; return nullptr; }
bool FacesBack(GameObject& o) { auto* f = FigureOf(o); if (!f) return false; const Skeleton& s = HumanModel(*f)->skeleton; return (Transpose(o.WorldRotation()) * (f->WorldRotation() * (s.place.m * RigOf(s).axes.Col(2)))).z < 0; }
bool BonePlace(GameObject& o, int bone, Vec4& at) {
    auto* m = HumanModel(o); if (!m || bone < 0 || m->skeleton.human[bone] < 0) return false; auto* a = o.Get<Animator>(); const size_t i = (size_t)m->skeleton.human[bone];
    const Affine4 now = a && a->bones.size() == m->skeleton.bones.size() ? a->bones[i] : m->skeleton.place * Places(m->skeleton, m->skeleton.Rest())[i]; at = o.World().Point(now.t); return true;
}
void Humanoid::Reflect(Visitor& v) {
    v.Bool("Move By Itself", automatic); v.ClipRef("Standing", idle, true); v.ClipRef("Walking", walk, true); v.ClipRef("Running", run, true); v.ClipRef("In The Air", air, true); v.Float("Runs From", runFrom, 0.05f, 0, 1000);
    v.Text("Look At", lookAt); v.Text("Left Hand On", hold[0]); v.Text("Right Hand On", hold[1]); v.Float("Follow", amount, 0.01f, 0, 1);
}
void Humanoid::Start(Scene&) { known = false; velocity = {}; inAir = 0; auto* a = owner->Get<Animator>(); if (!a) { a = owner->Add<Animator>(); a->playOnStart = false; } if (automatic) a->inPlace = true; if (!HumanModel(*owner)) LOG_ERROR("Humanoid on '%s': the model on this object is no humanoid", owner->name.c_str()); }
void Humanoid::Update(Scene& s, float dt) {
    if (dt <= 0) return; auto follow = [&](Goal& g, const std::string& name) { if (!g.set) { GameObject* o = name.empty() ? nullptr : s.Find(name); g.on = o != nullptr; if (o) g.at = o->WorldPosition(); } const float to = g.on ? amount : 0; g.part += std::clamp(to - g.part, -dt * 4, dt * 4); };
    follow(look, lookAt); for (int k = 0; k < 2; k++) follow(hands[k], hold[k]);
    auto* a = owner->Get<Animator>(); const Model* m = HumanModel(*owner); if (!a || !m || !automatic) { known = false; return; }
    const Affine4 world = owner->World(); if (!known) { last = world.t; known = true; } const Vec4 up = Normalize(world.m.Col(1)); const float tall = Length(world.m.Col(1)); Vec4 v = (world.t - last) / dt; last = world.t; if (Length(v) > 100) v = {};      // a jump through a portal is no run
    GameObject* top = owner; while (top->parent) top = top->parent; QueryFilter f; f.ignore = { top }; RayHit hit; const float down = tall * (0.5f * (m->high.y - m->low.y) + 0.12f) + 0.1f; const bool ground = Raycast(s, world.Point((m->low + m->high) * 0.5f), -up, down, hit, 0, f);
    if (ground && hit.object) if (auto* b = hit.object->Get<Rigidbody>()) v -= b->velocity;
    // Gliding along W is not walking: nobody sees where the legs would go.
    inAir = ground ? 0 : inAir + dt; v = v - up * Dot(v, up); if (const Vec4 ana = Normalize(world.m.Col(3)); Length(ana) > 0.5f) v = v - ana * Dot(v, ana); velocity = Lerp(velocity, v, 1 - std::exp(-dt * 12)); const float fast = Length(velocity);
    if (!a->states.empty()) return;            // the animation states decide
    // What a script or the Animator plays goes first, until it ends.
    if (!a->body.layers.empty()) if (auto& l = a->body.layers.back(); l.playing && l.clip != idle && l.clip != walk && l.clip != run && l.clip != air) return;
    Animator::Options o; o.loop = Animator::Loop; o.fade = 0.18f; const std::string* clip = &idle; if (inAir > 0.12f) { clip = &air; o.fade = 0.12f; } else if (fast > 0.15f) {
        clip = fast >= runFrom ? &run : &walk; const Vec4 ahead = world.m * (m->skeleton.place.m * RigOf(m->skeleton).axes.Col(2)); const float pace = Motion::Pace(*m, *clip) * tall; o.speed = pace > 1e-4f ? std::clamp(fast / pace, 0.35f, 2.5f) : 1; if (Dot(velocity, Normalize(ahead)) < -0.3f * fast) o.speed = -o.speed;
    }
    if (std::string e; !clip->empty()) a->Play(*clip, o, e);
}
void Humanoid::Adjust(const Skeleton& s, const Affine4& world, Skeleton::Pose& p) const {
    if (!Is(s)) return; const Affine4 in = Inverse(world); auto& rig = RigOf(s); auto at = [&](const Goal& g) { return Flat(in.Point(g.at)); };
    if (look.part > 0) rig.Look(p, at(look), look.part); for (int k = 0; k < 2; k++) if (hands[k].part > 0) rig.Reach(p, k ? RightHand : LeftHand, at(hands[k]), hands[k].part);
}
const Model* BonesOf(const GameObject& o) {
    auto model = [](const GameObject* g) { auto* r = g ? g->Get<MeshRenderer>() : nullptr; const Model* m = r ? Models::Find(r->mesh) : nullptr; return m && m->Moves() ? m : nullptr; };
    const Model* m = model(&o); return m && m != model(o.parent) ? m : nullptr;
}
static std::vector<Affine4> InModel(const GameObject& o, const Model& m) {
    if (auto* a = o.Get<Animator>(); a && a->bones.size() == m.skeleton.bones.size()) return a->bones; auto r = m.skeleton.Places(m.skeleton.Rest()); for (auto& b : r) b = m.skeleton.place * b; return r;
}
std::vector<Affine4> BonePlaces(const GameObject& o) { auto* m = BonesOf(o); if (!m) return {}; auto r = InModel(o, *m); const Affine4 w = o.World(); for (auto& b : r) b = w * b; return r; }
bool AttachToBone(Scene& s, GameObject& o, GameObject& model, int bone, bool jump) {
    auto* m = BonesOf(model); if (!m || bone < 0 || bone >= (int)m->skeleton.bones.size() || &o == &model || model.IsDescendantOf(&o)) return false; if (o.parent != &model && !s.Reparent(o, &model)) return false;
    auto* b = o.Get<BoneAttachment>(); if (!b) b = o.Add<BoneAttachment>(); b->enabled = true; b->started = b->ready = false; b->other = m->skeleton.bones[bone].name;
    for (int i = 0; i < Count; i++) if (m->skeleton.human[i] == bone) { b->bone = i; b->other.clear(); break; }      // by its part of the body, so that another figure can take the place of this one
    if (b->Find(m->skeleton) != bone) return false; if (auto* r = o.Get<Rigidbody>()) { b->fell |= !r->kinematic; r->kinematic = true; r->velocity = {}; } if (auto* c = o.Get<Collider>()) { b->pushed |= !c->isTrigger; c->isTrigger = true; }
    if (jump) o.SetWorldPosition(BonePlaces(model)[bone].t); return true;
}
void DetachFromBone(GameObject& o) { o.components.erase(std::remove_if(o.components.begin(), o.components.end(), [](auto& c) { return dynamic_cast<BoneAttachment*>(c.get()) != nullptr; }), o.components.end()); }
bool ReleaseFromBone(Scene& s, GameObject& o) { return DetachFromBone(s, o); }
bool DetachFromBone(Scene& s, GameObject& o) {
    auto* b = o.Get<BoneAttachment>(); if (!b) return false; if (auto* r = o.Get<Rigidbody>(); r && b->fell) { r->kinematic = false; r->velocity = {}; r->angular = {}; } if (auto* c = o.Get<Collider>(); c && b->pushed) c->isTrigger = false; o.Remove(*b); s.Reparent(o, nullptr); return true;
}
int BoneAttachment::Find(const Skeleton& s) const { if (other.empty()) return s.human[std::clamp(bone, 0, Count - 1)]; for (size_t i = 0; i < s.bones.size(); i++) if (s.bones[i].name == other) return (int)i; return -1; }
void BoneAttachment::Reflect(Visitor& v) { v.Enum("Bone", bone, kNames, Count); v.Text("Other Bone", other); }
void BoneAttachment::Start(Scene&) {
    ready = false; for (GameObject* p = owner->parent; p; p = p->parent) if (auto* m = BonesOf(*p)) {
        const int i = Find(m->skeleton); if (i < 0) { LOG_ERROR("Bone Attachment on '%s': the model %s has no such bone", owner->name.c_str(), p->name.c_str()); return; }
        // Something that is attached while the figure moves stays where it is on the bone.
        const Affine4 rest = m->skeleton.place * Places(m->skeleton, m->skeleton.Rest())[i]; home = rest * Inverse(InModel(*p, *m)[i]) * Inverse(p->World()) * owner->World(); ready = true; return;
    }
    LOG_ERROR("Bone Attachment on '%s': there is no model with bones above it", owner->name.c_str());
}
GameObject* AddFigure(Scene& s, GameObject& player, const std::string& model, float height) {
    auto* o = Models::Place(s, model, &player, false); auto* m = Models::Find(model); if (!o || !m) return o; const float size = height / std::max(m->high.y - m->low.y, 1e-3f); o->transform.scale = Vec4(1, 1, 1, 1) * size; o->transform.position = { 0, -0.5f - m->low.y * size, 0, 0 };
    if (Is(m->skeleton)) { if ((m->skeleton.place.m * RigOf(m->skeleton).axes.Col(2)).z < 0) o->transform.rotation = RotatePlane(XZ, kPi); if (auto* a = o->Get<Animator>()) a->modelClip.clear(); if (!o->Get<Humanoid>()) o->Add<Humanoid>(); }
    if (auto* r = o->Get<MeshRenderer>()) r->outline = false; for (auto& c : o->children) if (auto* r = c->Get<MeshRenderer>()) r->outline = false; return o;
}
