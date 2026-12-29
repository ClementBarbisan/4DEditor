#include "Skeleton.h"
#include "Humanoid.h"
#include <algorithm>

namespace {
Vec4 Slerp(const Vec4& a, Vec4 b, float t) {
    float d = Dot(a, b); if (d < 0) { b = -b; d = -d; }
    if (d > 0.9995f) return Normalize(Lerp(a, b, t));
    const float angle = std::acos(d); return Normalize(a * std::sin((1 - t) * angle) + b * std::sin(t * angle));
}
}
Affine4 Skeleton::Local(const Place& p) {
    const float x = p.turn.x, y = p.turn.y, z = p.turn.z, w = p.turn.w; Affine4 r;
    const float m[3][3] = { { 1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w) }, { 2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w) }, { 2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y) } };
    for (int i = 0; i < 3; i++) for (int k = 0; k < 3; k++) r.m[i][k] = m[i][k] * p.size[k];
    r.t = p.move; r.t.w = 0; return r;
}
namespace {
Vec4 Between(int kind, const Vec4& a, const Vec4& b, float t) { return kind == Skeleton::Turn ? Slerp(a, b, t) : Lerp(a, b, t); }
double Round(double v) { if (v == 0 || !std::isfinite(v)) return 0; const double s = std::pow(10, 5 - std::floor(std::log10(std::fabs(v)))); return std::round(v * s) / s; }    // six digits
Json Numbers(const float* v, size_t n) { Json j = Json::MakeArray(); for (size_t i = 0; i < n; i++) j.arr.push_back(Json(Round(v[i]))); return j; }
std::vector<float> Floats(const Json& o, const char* n) { std::vector<float> r; if (auto* f = o.Find(n)) for (auto& x : f->arr) r.push_back(std::isfinite(x.FloatOr(0)) ? x.FloatOr(0) : 0); return r; }
Json Matrix(const Affine4& a) { float v[12]; for (int i = 0; i < 3; i++) { for (int k = 0; k < 3; k++) v[i * 4 + k] = a.m[i][k]; v[i * 4 + 3] = a.t[i]; } return Numbers(v, 12); }
bool Matrix(const std::vector<float>& v, Affine4& a) { if (v.size() != 12) return false; for (int i = 0; i < 3; i++) { for (int k = 0; k < 3; k++) a.m[i][k] = v[i * 4 + k]; a.t[i] = v[i * 4 + 3]; } return true; }
}

const Skeleton::Clip* Skeleton::Find(const std::string& name) const { for (auto& c : clips) if (c.name == name) return &c; return nullptr; }
Skeleton::Pose Skeleton::Rest() const { Pose p; p.reserve(bones.size()); for (auto& b : bones) p.push_back(b.rest); return p; }
void Skeleton::Sample(const Clip& c, float time, Pose& pose) const {
    for (auto& t : c.tracks) {
        const size_t i = std::upper_bound(t.times.begin(), t.times.end(), time) - t.times.begin(); Vec4 v;
        if (i == 0) v = t.values.front(); else if (i == t.times.size()) v = t.values.back();
        else v = t.step ? t.values[i - 1] : Between(t.kind, t.values[i - 1], t.values[i], (time - t.times[i - 1]) / std::max(t.times[i] - t.times[i - 1], 1e-6f));
        auto& p = pose[t.bone]; (t.kind == Move ? p.move : t.kind == Turn ? p.turn : p.size) = v;
    }
}
void Skeleton::Blend(Pose& a, const Pose& b, float f) {
    for (size_t i = 0; i < a.size() && i < b.size(); i++) { a[i].move = Lerp(a[i].move, b[i].move, f); a[i].turn = Slerp(a[i].turn, b[i].turn, f); a[i].size = Lerp(a[i].size, b[i].size, f); }
}
std::vector<Affine4> Skeleton::Places(const Pose& pose) const { std::vector<Affine4> r(bones.size()); for (size_t i = 0; i < r.size(); i++) { r[i] = Local(pose[i]); if (bones[i].parent >= 0) r[i] = r[bones[i].parent] * r[i]; } return r; }
std::vector<Affine4> Skeleton::Matrices(const Pose& pose) const {
    std::vector<Affine4> world(bones.size()), r; r.reserve(joints.size());
    for (size_t i = 0; i < bones.size(); i++) world[i] = (bones[i].parent < 0 ? place : world[bones[i].parent]) * Local(pose[i]);
    for (auto& j : joints) r.push_back(world[j.bone] * j.bind);
    return r;
}
Affine4 Skeleton::Mix(const std::vector<Affine4>& joints, const Weight& w) {
    if (w.part[0] >= 0.9999f) return joints[w.joint[0]];
    Affine4 r; bool any = false; for (int i = 0; i < 4; i++) for (int k = 0; k < 4; k++) r.m[i][k] = 0;
    for (int n = 0; n < 4; n++) if (w.part[n] > 0) { any = true; auto& j = joints[w.joint[n]]; for (int i = 0; i < 3; i++) for (int k = 0; k < 3; k++) r.m[i][k] += j.m[i][k] * w.part[n]; r.t += j.t * w.part[n]; }
    if (!any) return {}; r.m[3][3] = 1; return r;
}
Skeleton::Weight Skeleton::Merge(const Weight& a, const Weight& b, float f) {
    std::vector<std::pair<float, int>> all; auto add = [&](const Weight& w, float s) { for (int i = 0; i < 4; i++) if (w.part[i] * s > 0) { bool found = false; for (auto& x : all) if (x.second == w.joint[i]) { x.first += w.part[i] * s; found = true; } if (!found) all.push_back({ w.part[i] * s, w.joint[i] }); } };
    add(a, 1 - f); add(b, f); std::sort(all.rbegin(), all.rend()); if (all.size() > 4) all.resize(4); float sum = 0; for (auto& x : all) sum += x.first;
    Weight r; for (size_t i = 0; i < all.size(); i++) { r.joint[i] = all[i].second; r.part[i] = all[i].first / sum; } return r;
}
void Skeleton::Thin(Track& t, float tolerance) {
    if (t.times.size() < 2) return; std::vector<float> times{ t.times[0] }; std::vector<Vec4> values{ t.values[0] }; size_t from = 0;
    auto close = [&](const Vec4& a, const Vec4& b) { const Vec4 d = t.kind == Turn && Dot(a, b) < 0 ? a + b : a - b; return Dot(d, d) <= tolerance * tolerance; };
    for (size_t i = 1; i + 1 < t.times.size(); i++) {
        // Can the way from the last kept key to the next one stand in for everything between them?
        bool same = i + 1 - from < 200; for (size_t k = from + 1; same && k <= i; k++) same = close(t.values[k], t.step ? t.values[from] : Between(t.kind, t.values[from], t.values[i + 1], (t.times[k] - t.times[from]) / std::max(t.times[i + 1] - t.times[from], 1e-6f)));
        if (!same) { times.push_back(t.times[i]); values.push_back(t.values[i]); from = i; }
    }
    if (!close(t.values.back(), values.back()) || times.size() > 1) { times.push_back(t.times.back()); values.push_back(t.values.back()); }
    t.times = times; t.values = values;
}

static const char* const kKinds[] = { "move", "turn", "size" };
Json Skeleton::Save() const {
    Json j = Json::MakeObject(), b = Json::MakeArray(), k = Json::MakeArray(), c = Json::MakeArray(); j.Set("place", Matrix(place));
    for (auto& x : bones) { Json o = Json::MakeObject(); o.Set("name", x.name); o.Set("parent", (double)x.parent); o.Set("move", Numbers(&x.rest.move.x, 3)); o.Set("turn", Numbers(&x.rest.turn.x, 4)); o.Set("size", Numbers(&x.rest.size.x, 3)); b.arr.push_back(o); }
    for (auto& x : joints) { Json o = Json::MakeObject(); o.Set("bone", (double)x.bone); o.Set("bind", Matrix(x.bind)); k.arr.push_back(o); }
    for (auto& x : clips) {
        Json o = Json::MakeObject(), list = Json::MakeArray(); o.Set("name", x.name); o.Set("length", Round(x.length));
        for (auto& t : x.tracks) { Json q = Json::MakeObject(); const int n = t.kind == Turn ? 4 : 3; std::vector<float> v; for (auto& a : t.values) for (int i = 0; i < n; i++) v.push_back(a[i]); q.Set("bone", (double)t.bone); q.Set("what", kKinds[t.kind]); if (t.step) q.Set("step", true); q.Set("times", Numbers(t.times.data(), t.times.size())); q.Set("values", Numbers(v.data(), v.size())); list.arr.push_back(q); }
        o.Set("tracks", list); c.arr.push_back(o);
    }
    Json h = Json::MakeObject(); for (int i = 0; i < kHuman; i++) if (human[i] >= 0) h.Set(Human::NameOf(i), (double)human[i]); j.Set("human", h);
    j.Set("bones", b); j.Set("joints", k); j.Set("clips", c); return j;
}
bool Skeleton::Load(const Json& j, std::string& error) {
    auto fail = [&](const char* why) { error = why; return false; }; auto text = [](const Json& o, const char* n) { auto* f = o.Find(n); return f ? f->StringOr("") : std::string(); };
    auto whole = [](const Json& o, const char* n) { auto* f = o.Find(n); return f && f->type == Json::Number && std::fabs(f->num) < 1e6 ? (int)f->num : -1; }; auto vec = [](const std::vector<float>& v, Vec4& to) { for (size_t i = 0; i < v.size() && i < 4; i++) to[(int)i] = v[i]; };
    if (!Matrix(Floats(j, "place"), place)) return fail("the place of its bones is damaged");
    if (auto* l = j.Find("bones")) for (auto& o : l->arr) { Bone b; b.name = text(o, "name"); b.parent = whole(o, "parent"); if (b.parent < -1 || b.parent >= (int)bones.size()) return fail("its bones are in a wrong order"); vec(Floats(o, "move"), b.rest.move); vec(Floats(o, "turn"), b.rest.turn); vec(Floats(o, "size"), b.rest.size); bones.push_back(b); }
    if (auto* l = j.Find("joints")) for (auto& o : l->arr) { Joint k; k.bone = whole(o, "bone"); if (k.bone < 0 || k.bone >= (int)bones.size() || !Matrix(Floats(o, "bind"), k.bind)) return fail("a joint is damaged"); joints.push_back(k); }
    if (auto* l = j.Find("clips")) for (auto& o : l->arr) {
        Clip c; c.name = text(o, "name"); c.length = o.Find("length") ? std::clamp(o.Find("length")->FloatOr(0), 0.0f, 36000.0f) : 0;
        if (auto* list = o.Find("tracks")) for (auto& q : list->arr) {
            Track t; t.bone = whole(q, "bone"); const std::string what = text(q, "what"); t.kind = what == "turn" ? Turn : what == "size" ? Size : Move; t.step = q.Find("step") && q.Find("step")->BoolOr(false); t.times = Floats(q, "times"); const auto v = Floats(q, "values"); const size_t n = t.kind == Turn ? 4 : 3;
            if (t.bone < 0 || t.bone >= (int)bones.size() || t.times.empty() || v.size() != t.times.size() * n || !std::is_sorted(t.times.begin(), t.times.end())) return fail("one of its animations is damaged");
            for (size_t i = 0; i < t.times.size(); i++) { Vec4 a; for (size_t k = 0; k < n; k++) a[(int)k] = v[i * n + k]; t.values.push_back(a); } c.tracks.push_back(std::move(t));
        }
        clips.push_back(std::move(c));
    }
    if (auto* h = j.Find("human")) { for (auto& x : h->obj) if (const int b = Human::Find(x.first); b >= 0 && x.second.type == Json::Number && x.second.num >= 0 && x.second.num < (double)bones.size()) human[b] = (int)x.second.num; if (!Human::Problem(*this).empty()) human.fill(-1); }
    else human = Human::Detect(*this);          // files from before there were humanoids
    return true;
}
