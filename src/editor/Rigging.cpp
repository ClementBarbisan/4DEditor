#include "Rigging.h"
#include <algorithm>
#include <cmath>
#include <queue>
#include <unordered_map>

using namespace Human;
namespace {
Vec4 Cross3(const Vec4& a, const Vec4& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0 }; }
float ToLine(const Vec4& p, const Vec4& a, const Vec4& b) { const Vec4 d = b - a; const float t = std::clamp(Dot(p - a, d) / std::max(Dot(d, d), 1e-12f), 0.0f, 1.0f); return Length(p - a - d * t); }
bool Back(int b) { return b <= Head; }

// The inside of the body as small cubes. Distances are measured through it, so that a hand next to the hip does not follow the hip.
struct Cubes {
    int n[3]; float size; Vec4 low; std::vector<char> solid;
    size_t At(int x, int y, int z) const { return x + n[0] * (y + size_t(n[1]) * z); }
    int Cell(const Vec4& p, int a) const { return std::clamp((int)std::floor((p[a] - low[a]) / size), 0, n[a] - 1); }
    size_t Of(const Vec4& p) const { return At(Cell(p, 0), Cell(p, 1), Cell(p, 2)); }
    Cubes(const Model& m, int most) {
        Vec4 lo = m.points[0], hi = lo; for (auto& p : m.points) for (int a = 0; a < 3; a++) { lo[a] = std::min(lo[a], p[a]); hi[a] = std::max(hi[a], p[a]); }
        size = std::max({ hi.x - lo.x, hi.y - lo.y, hi.z - lo.z, 1e-4f }) / most; low = lo - Vec4(size, size, size, 0) * 1.5f; for (int a = 0; a < 3; a++) n[a] = (int)std::ceil((hi[a] - low[a]) / size) + 2; solid.assign(size_t(n[0]) * n[1] * n[2], 0);
        // Lines along z: between where they enter and leave is the inside.
        std::vector<std::vector<std::pair<float, int>>> cuts(size_t(n[0]) * n[1]);
        for (size_t t = 0; t + 2 < m.triangles.size(); t += 3) {
            const Vec4 &a = m.points[m.triangles[t]], &b = m.points[m.triangles[t + 1]], &c = m.points[m.triangles[t + 2]]; const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
            const float reach = std::max({ Length(b - a), Length(c - a), Length(c - b) }); const int steps = std::clamp((int)std::ceil(reach / size * 1.5f), 1, 200); for (int i = 0; i <= steps; i++) for (int k = 0; i + k <= steps; k++) solid[Of(a + (b - a) * (float(i) / steps) + (c - a) * (float(k) / steps))] = 1;
            if (std::fabs(area) < 1e-12f) continue; const int x0 = Cell({ std::min({ a.x, b.x, c.x }), 0, 0, 0 }, 0), x1 = Cell({ std::max({ a.x, b.x, c.x }), 0, 0, 0 }, 0), y0 = Cell({ 0, std::min({ a.y, b.y, c.y }), 0, 0 }, 1), y1 = Cell({ 0, std::max({ a.y, b.y, c.y }), 0, 0 }, 1);
            for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
                const float px = low.x + (x + 0.5013f) * size, py = low.y + (y + 0.5007f) * size, u = ((px - a.x) * (c.y - a.y) - (py - a.y) * (c.x - a.x)) / area, v = ((b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x)) / area;
                if (u >= 0 && v >= 0 && u + v <= 1) cuts[x + size_t(n[0]) * y].push_back({ a.z + (b.z - a.z) * u + (c.z - a.z) * v, area > 0 ? 1 : -1 });
            }
        }
        for (int y = 0; y < n[1]; y++) for (int x = 0; x < n[0]; x++) {
            auto& c = cuts[x + size_t(n[0]) * y]; std::sort(c.begin(), c.end()); int in = 0; for (size_t i = 0; i + 1 < c.size(); i++) { in += c[i].second; if (in) for (int z = (int)std::ceil((c[i].first - low.z) / size - 0.5f); z < n[2] && low.z + (z + 0.5f) * size < c[i + 1].first; z++) if (z >= 0) solid[At(x, y, z)] = 1; }
        }
    }
    void Spread(const Vec4& a, const Vec4& b, std::vector<float>& far) const {
        far.assign(solid.size(), 1e9f); using Next = std::pair<float, size_t>; std::priority_queue<Next, std::vector<Next>, std::greater<Next>> todo; const int steps = (int)std::ceil(Length(b - a) / size * 2) + 1;
        for (int i = 0; i <= steps; i++) { const Vec4 p = Lerp(a, b, float(i) / steps); for (int c = 0; c < 8; c++) { Vec4 q = p; for (int k = 0; k < 3; k++) q[k] += (c >> k & 1 ? 0.5f : -0.5f) * size; const int x = Cell(q, 0), y = Cell(q, 1), z = Cell(q, 2); const float d = ToLine(low + Vec4(x + 0.5f, y + 0.5f, z + 0.5f, 0) * size, a, b); if (const size_t s = At(x, y, z); d < far[s]) { far[s] = d; todo.push({ d, s }); } } }
        while (!todo.empty()) {
            const auto [d, i] = todo.top(); todo.pop(); if (d > far[i]) continue; const int x = int(i % n[0]), y = int(i / n[0] % n[1]), z = int(i / n[0] / n[1]);
            for (int dz = -1; dz < 2; dz++) for (int dy = -1; dy < 2; dy++) for (int dx = -1; dx < 2; dx++) { const int X = x + dx, Y = y + dy, Z = z + dz; if (X < 0 || Y < 0 || Z < 0 || X >= n[0] || Y >= n[1] || Z >= n[2]) continue; const size_t s = At(X, Y, Z); if (!solid[s]) continue; const float e = d + size * std::sqrt(float(dx * dx + dy * dy + dz * dz)); if (e < far[s] - 1e-6f) { far[s] = e; todo.push({ e, s }); } }
        }
    }
};
}

bool GuessJoints(const Model& m, bool turned, Joints& j, std::string& error) {
    if (m.points.empty()) { error = "it has no points"; return false; } Vec4 lo = m.points[0], hi = lo; for (auto& p : m.points) for (int a = 0; a < 3; a++) { lo[a] = std::min(lo[a], p[a]); hi[a] = std::max(hi[a], p[a]); }
    const float H = hi.y - lo.y, front = turned ? 1.0f : -1.0f, left = turned ? -1.0f : 1.0f; if (H < 1e-4f || H < (hi.z - lo.z) * 1.2f) { error = "it does not look like a body that stands upright. Turn it so that the head is on top"; return false; }
    // Middles of slices through the inside of the body say more than its surface.
    const Cubes c(m, 72); auto slice = [&](Vec4 from, Vec4 to, Vec4& out) { Vec4 sum; int count = 0; const int a[3] = { c.Cell(from, 0), c.Cell(from, 1), c.Cell(from, 2) }, b[3] = { c.Cell(to, 0), c.Cell(to, 1), c.Cell(to, 2) }; for (int z = a[2]; z <= b[2]; z++) for (int y = a[1]; y <= b[1]; y++) for (int x = a[0]; x <= b[0]; x++) if (c.solid[c.At(x, y, z)]) { sum += c.low + Vec4(x + 0.5f, y + 0.5f, z + 0.5f, 0) * c.size; count++; } if (count) out = sum / (float)count; return count; };
    auto y = [&](float part) { return lo.y + H * part; }; Vec4 body = (lo + hi) * 0.5f; slice({ lo.x, y(0.5f), lo.z, 0 }, { hi.x, y(0.8f), hi.z, 0 }, body); const float mid = body.x;
    auto center = [&](float part, float wide) { Vec4 p(mid, y(part), body.z, 0); slice({ mid - wide * H, y(part) - c.size, lo.z, 0 }, { mid + wide * H, y(part) + c.size, hi.z, 0 }, p); p.x = mid; p.y = y(part); return p; };
    j[Hips] = center(0.53f, 0.09f); j[Spine] = center(0.60f, 0.09f); j[Chest] = center(0.70f, 0.09f); j[Neck] = center(0.84f, 0.05f); j[Head] = center(0.885f, 0.05f);
    for (int k = 0; k < 2; k++) {
        const float s = k ? -left : left; const int arm = k ? RightShoulder : LeftShoulder, leg = k ? RightThigh : LeftThigh; auto part = [&](float inner, float outer, float y0, float y1, Vec4& out) { const float a = mid + s * inner, b = mid + s * outer; return slice({ std::min(a, b), y0, lo.z, 0 }, { std::max(a, b), y1, hi.z, 0 }, out); };
        // The tip of the hand is what lies farthest to the side, above the knees.
        float far = 0; for (auto& p : m.points) if (p.y > y(0.3f)) far = std::max(far, (p.x - mid) * s); if (far < 0.16f * H) { error = "its arms lie against the body. They need to be held away from it"; return false; }
        Vec4 tip; int count = 0; for (auto& p : m.points) if (p.y > y(0.3f) && (p.x - mid) * s > far - 0.02f * H) { tip += p; count++; } tip = tip / (float)count;
        Vec4 shoulder(mid + s * 0.105f * H, y(0.815f), body.z, 0); Vec4 q = shoulder; if (part(0.08f * H, 0.13f * H, y(0.76f), y(0.86f), q)) shoulder.z = q.z; j[arm + 1] = shoulder; j[arm] = { mid + s * 0.03f * H, y(0.82f), (shoulder.z + j[Chest].z) / 2, 0 };
        auto along = [&](float t) { Vec4 p = Lerp(shoulder, tip, t), r = p; const float w = 0.055f * H; if (slice(p - Vec4(c.size, w, w, 0), p + Vec4(c.size, w, w, 0), r)) { r.x = p.x; return r; } return p; }; j[arm + 2] = along(0.43f); j[arm + 3] = along(0.76f); j[arm + 1].y = std::clamp(along(0.05f).y, y(0.79f), y(0.83f));
        Vec4 ankle(mid + s * 0.07f * H, y(0.05f), body.z, 0), knee = ankle; part(0.005f * H, 0.3f * H, y(0.045f), y(0.08f), ankle); part(0.005f * H, 0.3f * H, y(0.27f), y(0.30f), knee); ankle.y = y(0.05f); knee.y = y(0.285f); Vec4 thigh = knee; part(0.005f * H, 0.12f * H, y(0.44f), y(0.47f), thigh); thigh = { mid + s * std::clamp((thigh.x - mid) * s, 0.035f * H, 0.08f * H), y(0.515f), j[Hips].z, 0 };
        j[leg] = thigh; j[leg + 1] = knee; j[leg + 2] = ankle; float toe = 0; for (auto& p : m.points) if (p.y < y(0.06f) && (p.x - mid) * s > 0) toe = std::max(toe, (p.z - ankle.z) * front); j[leg + 3] = { ankle.x, y(0.018f), ankle.z + front * toe * 0.62f, 0 };
    }
    return true;
}

bool MakeRig(Model& m, const Joints& j, std::string& error) {
    Vec4 lo = m.points[0], hi = lo; for (auto& p : m.points) for (int a = 0; a < 3; a++) { lo[a] = std::min(lo[a], p[a]); hi[a] = std::max(hi[a], p[a]); } const float H = hi.y - lo.y;
    Skeleton s; for (int b = 0; b < Count; b++) { Skeleton::Bone x; x.name = NameOf(b); x.parent = ParentOf(b); x.rest.move = x.parent < 0 ? j[b] : j[b] - j[x.parent]; x.rest.move.w = 0; s.bones.push_back(x); Skeleton::Joint k; k.bone = b; k.bind.t = -j[b]; k.bind.t.w = 0; s.joints.push_back(k); s.human[b] = b; }
    error = Problem(s); if (!error.empty()) return false;
    // Where each bone ends
    Vec4 end[Count]; for (int b = 0; b < Count; b++) end[b] = j[b]; end[Hips] = j[Spine]; end[Spine] = j[Chest]; end[Chest] = j[Neck]; end[Neck] = j[Head]; end[Head] = { j[Head].x, (j[Head].y + hi.y * 2) / 3, j[Head].z, 0 };
    for (int b : { LeftShoulder, LeftUpperArm, LeftForearm, RightShoulder, RightUpperArm, RightForearm, LeftThigh, LeftShin, LeftFoot, RightThigh, RightShin, RightFoot }) end[b] = j[b + 1]; for (int b : { LeftHand, RightHand }) end[b] = j[b] + (j[b] - j[b - 1]) * 0.6f; for (int b : { LeftToes, RightToes }) end[b] = j[b] + (j[b] - Vec4(j[b - 1].x, j[b].y, j[b - 1].z, 0)) * 0.45f;
    const Cubes c(m, 72); std::vector<std::vector<float>> far(Count); for (int b = 0; b < Count; b++) c.Spread(j[b], end[b], far[b]);
    m.skeleton = s; m.weights.assign(m.points.size(), {});
    for (size_t i = 0; i < m.points.size(); i++) {
        const Vec4& p = m.points[i]; const size_t at = c.Of(p); float d[Count], best = 1e9f; bool any = false; for (int b = 0; b < Count; b++) any |= far[b][at] < 1e8f;
        for (int b = 0; b < Count; b++) { const float line = ToLine(p, j[b], end[b]); d[b] = !any ? line : far[b][at] > 1e8f ? 1e9f : std::max(line, far[b][at] - c.size * 0.9f); best = std::min(best, d[b]); }      // parts that touch nothing, such as eyes, follow what is nearest
        // Around a joint both bones have a say, the nearer one more.
        std::vector<std::pair<float, int>> w; const float blend = std::max(0.045f * H, best * 0.5f); for (int b = 0; b < Count; b++) { const float q = 1 - (d[b] - best) / blend; if (q > 0) w.push_back({ q * q, b }); } std::sort(w.rbegin(), w.rend()); if (w.size() > 4) w.resize(4); float sum = 0; for (auto& x : w) sum += x.first;
        for (size_t k = 0; k < w.size(); k++) { m.weights[i].joint[k] = w[k].second; m.weights[i].part[k] = w[k].first / sum; }
    }
    // Neighbours should not follow different bones too suddenly.
    std::vector<std::vector<uint32_t>> next(m.points.size()); for (size_t t = 0; t < m.triangles.size(); t += 3) for (int k = 0; k < 3; k++) { next[m.triangles[t + k]].push_back(m.triangles[t + (k + 1) % 3]); next[m.triangles[t + k]].push_back(m.triangles[t + (k + 2) % 3]); }
    for (int round = 0; round < 2; round++) { auto old = m.weights; for (size_t i = 0; i < next.size(); i++) { Skeleton::Weight mean = old[i]; float n = 1; for (uint32_t q : next[i]) { n++; mean = Skeleton::Merge(mean, old[q], 1 / n); } m.weights[i] = Skeleton::Merge(old[i], mean, 0.5f); } }
    return true;
}

// ---------------------------------------------------------------- a figure to start with

void MannequinShape(std::vector<Vec4>& out, std::vector<int>& looks, Joints& j) {
    // It is 1.8 high, faces -z like the figures of most files, and holds its arms out. Its left is +x.
    j[Hips] = { 0, 0.96f, 0, 0 }; j[Spine] = { 0, 1.08f, 0, 0 }; j[Chest] = { 0, 1.26f, 0, 0 }; j[Neck] = { 0, 1.49f, 0, 0 }; j[Head] = { 0, 1.57f, -0.01f, 0 };
    for (int k = 0; k < 2; k++) { const float s = k ? -1.0f : 1.0f; const int a = k ? RightShoulder : LeftShoulder, l = k ? RightThigh : LeftThigh; j[a] = { s * 0.05f, 1.44f, 0, 0 }; j[a + 1] = { s * 0.19f, 1.44f, 0, 0 }; j[a + 2] = { s * 0.46f, 1.44f, 0.005f, 0 }; j[a + 3] = { s * 0.71f, 1.44f, 0, 0 }; j[l] = { s * 0.1f, 0.92f, 0, 0 }; j[l + 1] = { s * 0.105f, 0.51f, -0.005f, 0 }; j[l + 2] = { s * 0.11f, 0.09f, 0.02f, 0 }; j[l + 3] = { s * 0.115f, 0.035f, -0.12f, 0 }; }
    struct Limb { Vec4 a, b; float r, q, flat; }; std::vector<Limb> limbs; auto limb = [&](Vec4 a, Vec4 b, float r, float q, float flat = 1) { limbs.push_back({ a, b, r, q, flat }); };        // flat: thinner from front to back
    limb({ 0, 0.95f, 0, 0 }, { 0, 1.1f, 0, 0 }, 0.145f, 0.125f, 0.78f); limb({ 0, 1.12f, 0, 0 }, { 0, 1.33f, 0, 0 }, 0.125f, 0.165f, 0.72f); limb({ -0.11f, 1.4f, 0, 0 }, { 0.11f, 1.4f, 0, 0 }, 0.085f, 0.085f, 0.9f); limb({ 0, 1.44f, 0, 0 }, { 0, 1.58f, -0.005f, 0 }, 0.052f, 0.05f); limb({ 0, 1.655f, -0.012f, 0 }, { 0, 1.695f, -0.008f, 0 }, 0.092f, 0.105f, 1.08f);
    for (int k = 0; k < 2; k++) {
        const float s = k ? -1.0f : 1.0f; const int a = k ? RightShoulder : LeftShoulder, l = k ? RightThigh : LeftThigh; limb(j[a + 1], j[a + 2], 0.062f, 0.045f); limb(j[a + 2], j[a + 3], 0.045f, 0.034f); limb(j[a + 3] + Vec4(s * 0.035f, 0, 0, 0), j[a + 3] + Vec4(s * 0.12f, -0.005f, 0, 0), 0.04f, 0.028f, 1.25f); limb(j[a + 3] + Vec4(s * 0.03f, 0, -0.03f, 0), j[a + 3] + Vec4(s * 0.075f, -0.004f, -0.07f, 0), 0.019f, 0.016f);
        limb(j[l] - Vec4(0, 0.03f, 0, 0), j[l + 1], 0.088f, 0.057f); limb(j[l + 1], j[l + 2], 0.057f, 0.04f); limb({ s * 0.111f, 0.052f, 0.035f, 0 }, { s * 0.116f, 0.04f, -0.15f, 0 }, 0.046f, 0.036f);
    }
    auto depth = [&](const Vec4& p) { float d = 1e9f; for (auto& l : limbs) { Vec4 q = p, a = l.a, b = l.b; q.z /= l.flat; a.z /= l.flat; b.z /= l.flat; const Vec4 v = b - a; const float t = std::clamp(Dot(q - a, v) / Dot(v, v), 0.0f, 1.0f), e = Length(q - a - v * t) - (l.r + (l.q - l.r) * t), h = std::max(0.035f - std::fabs(d - e), 0.0f) / 0.035f; d = std::min(d, e) - h * h * 0.035f * 0.25f; } return std::max(d, 0.004f - p.y); };      // parts flow into each other; the soles are flat
    // One point in each cube that the surface passes, four of them around every edge that it crosses
    const float size = 0.02f; const Vec4 low(-0.95f, -0.05f, -0.27f, 0); const int n[3] = { 96, 98, 26 }; std::vector<float> d(size_t(n[0]) * n[1] * n[2]); auto id = [&](int x, int y, int z) { return x + n[0] * (y + size_t(n[1]) * z); }; auto at = [&](int x, int y, int z) { return low + Vec4((float)x, (float)y, (float)z, 0) * size; };
    for (int z = 0; z < n[2]; z++) for (int y = 0; y < n[1]; y++) for (int x = 0; x < n[0]; x++) d[id(x, y, z)] = depth(at(x, y, z));
    std::unordered_map<size_t, Vec4> made; auto point = [&](int x, int y, int z) {
        auto f = made.find(id(x, y, z)); if (f != made.end()) return f->second; Vec4 sum; int count = 0; for (int a = 0; a < 3; a++) for (int c = 0; c < 4; c++) { int p[3] = { x, y, z }, q[3]; p[(a + 1) % 3] += c & 1; p[(a + 2) % 3] += c >> 1; for (int i = 0; i < 3; i++) q[i] = p[i]; q[a]++; const float u = d[id(p[0], p[1], p[2])], v = d[id(q[0], q[1], q[2])]; if ((u < 0) != (v < 0)) { sum += Lerp(at(p[0], p[1], p[2]), at(q[0], q[1], q[2]), u / (u - v)); count++; } }
        return made[id(x, y, z)] = sum / (float)std::max(count, 1);
    };
    for (int z = 1; z + 1 < n[2]; z++) for (int y = 1; y + 1 < n[1]; y++) for (int x = 1; x + 1 < n[0]; x++) for (int a = 0; a < 3; a++) {
        int q[3] = { x, y, z }; q[a]++; const float u = d[id(x, y, z)], v = d[id(q[0], q[1], q[2])]; if ((u < 0) == (v < 0)) continue; Vec4 c[4]; for (int i = 0; i < 4; i++) { int p[3] = { x, y, z }; p[(a + 1) % 3] -= i == 1 || i == 2; p[(a + 2) % 3] -= i >= 2; c[i] = point(p[0], p[1], p[2]); }
        for (int t = 0; t < 2; t++) { Vec4 p[3] = { c[0], c[t + 1], c[t + 2] }; if (v < 0) std::swap(p[1], p[2]); for (auto& w : p) out.push_back(w); const Vec4 mid = (p[0] + p[1] + p[2]) / 3.0f; looks.push_back(mid.z < -0.07f && mid.y > 1.635f && mid.y < 1.715f && std::fabs(mid.x) < 0.085f); }
    }
}
