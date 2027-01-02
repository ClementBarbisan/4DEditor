// The Scene, Game and 4D Preview panels, including the four-axis gizmo.
#include "FrameTimes.h"
#include "../game/Behaviours.h"
#include "../engine/Navigation.h"
#include "../engine/VR.h"
#include "../engine/Humanoid.h"
#include "../engine/Input.h"
#include "Editor.h"
#include "ObjectTools.h"
#include "../engine/Convex4D.h"
#include "../engine/Destruction.h"
#include "../engine/Mesh4D.h"
#include "../engine/Physics4D.h"
#include "../engine/UI.h"
#include "Icons.h"
#include <unordered_map>

namespace {
const ImU32 kAxis[4] = { IM_COL32(235, 80, 80, 255), IM_COL32(120, 210, 90, 255), IM_COL32(85, 140, 255, 255), IM_COL32(200, 110, 255, 255) };
const ImU32 kHot = IM_COL32(255, 220, 70, 255);
const char* kAxisName[4] = { "X", "Y", "Z", "W" };

ImVec2 operator+(ImVec2 a, ImVec2 b) { return { a.x + b.x, a.y + b.y }; }
ImVec2 operator-(ImVec2 a, ImVec2 b) { return { a.x - b.x, a.y - b.y }; }
ImVec2 operator*(ImVec2 a, float s) { return { a.x * s, a.y * s }; }
float Dot2(ImVec2 a, ImVec2 b) { return a.x * b.x + a.y * b.y; }
float SegmentDistance(ImVec2 p, ImVec2 a, ImVec2 b) {
    ImVec2 d = b - a; float l = Dot2(d, d), t = l > 0 ? std::clamp(Dot2(p - a, d) / l, 0.0f, 1.0f) : 0;
    ImVec2 q = p - (a + d * t); return std::sqrt(Dot2(q, q));
}

struct Projector {
    const Camera4& cam; ImVec2 pos, size; float f;   // f: pixels per unit at depth 1
    Projector(const Camera4& c, ImVec2 p, ImVec2 s) : cam(c), pos(p), size(s), f(s.y / 2 / std::tan(c.fovY / 2)) {}
    bool View(const Vec4& v, ImVec2& out) const {
        if (v.z < cam.nearZ) return false;
        out = { pos.x + size.x / 2 + v.x / v.z * f, pos.y + size.y / 2 - v.y / v.z * f };
        return true;
    }
    // W is perpendicular to everything on screen, so gizmos draw it along a fixed diagonal.
    ImVec2 Handle(const Vec4& centreView, ImVec2 center, const Vec4& dir, float units) const {
        Vec4 d = cam.DirToView(dir) * units; Vec4 v = centreView + Vec4(d.x, d.y, d.z, 0);
        ImVec2 p = center; View(v, p);
        return p + ImVec2(-0.8f, 0.6f) * (d.w * f / centreView.z);
    }
};
}

Camera4 Editor::SceneCamera() const {
    Camera4 c; c.pos = camPos; c.basis = camHeading * RotatePlane(YZ, -camPitch * kDeg);
    return c;
}

void Editor::FlyCamera(float dt) {
    float dx, dy; Input::MouseDelta(dx, dy);
    if (Input::Down(Key::Alt)) camHeading = Orthonormalize(camHeading * RotatePlane(ZW, -dx * 0.15f * kDeg) * RotatePlane(XW, dy * 0.15f * kDeg));
    else { camHeading = Orthonormalize(camHeading * RotatePlane(XZ, -dx * 0.15f * kDeg)); camPitch = std::clamp(camPitch - dy * 0.15f, -89.0f, 89.0f); }
    auto axis = [](Key p, Key n) { return (float)Input::Down(p) - (float)Input::Down(n); };
    Vec4 v = SceneCamera().basis * Vec4(axis(Key::D, Key::A), 0, axis(Key::W, Key::S), axis(Key::C, Key::Z));
    v.y += axis(Key::E, Key::Q);
    camPos += v * (camSpeed * dt * (Input::Down(Key::Shift) ? 3.0f : 1.0f));
}

// What scripts show with Gizmos. A line may go on along W: the part in the slice is bright, the rest faint.
void Editor::DrawGizmos(const Scene& s, const Camera4& cam, ImVec2 pos, ImVec2 size) {
    if (!showGizmos || s.gizmos.empty()) return; const Projector pr(cam, pos, size); auto* dl = ImGui::GetWindowDrawList(); dl->PushClipRect(pos, pos + size, true); const float close = cam.nearZ * 1.01f; const ImVec2 room = size * 2.0f;
    for (auto& g : s.gizmos) {
        Vec4 a = cam.ToView(g.from), b = cam.ToView(g.to); if (a.z < close && b.z < close) continue;
        if (a.z < close) a = a + (b - a) * ((close - a.z) / (b.z - a.z)); else if (b.z < close) b = b + (a - b) * ((close - b.z) / (a.z - b.z));
        ImVec2 p, q; if (!pr.View(a, p) || !pr.View(b, q)) continue; const int steps = std::fabs(a.w - b.w) > 0.1f ? 24 : 1;
        for (int i = 0; i < steps; i++) {
            // Straight lines stay straight on the screen; only the depth goes on unevenly.
            const float t0 = (float)i / steps, t1 = (float)(i + 1) / steps; ImVec2 from, to; const Vec4 u = a + (b - a) * t0, v = a + (b - a) * t1; if (!pr.View(u, from) || !pr.View(v, to)) continue;
            const float away = u.w * v.w <= 0 ? 0 : std::min(std::fabs(u.w), std::fabs(v.w)), seen = away < 0.15f ? 1.0f : 0.3f;
            // Points beside the camera are very far out on the screen, which the drawing cannot take.
            float l0 = 0, l1 = 1; const ImVec2 d = to - from; bool in = true; const float lo[2] = { pos.x - room.x, pos.y - room.y }, hi[2] = { pos.x + size.x + room.x, pos.y + size.y + room.y }, at[2] = { from.x, from.y }, go[2] = { d.x, d.y };
            for (int k = 0; k < 2 && in; k++) { if (std::fabs(go[k]) < 1e-6f) { in = at[k] >= lo[k] && at[k] <= hi[k]; continue; } float x = (lo[k] - at[k]) / go[k], y = (hi[k] - at[k]) / go[k]; if (x > y) std::swap(x, y); l0 = std::max(l0, x); l1 = std::min(l1, y); in = l0 < l1; } if (!in) continue;
            const ImVec2 x = from + d * l0, y = from + d * l1; dl->AddLine(x, y, IM_COL32(0, 0, 0, (int)(130 * seen)), 3.5f); dl->AddLine(x, y, ImGui::ColorConvertFloat4ToU32(ImVec4(g.color.x, g.color.y, g.color.z, std::clamp(g.color.w, 0.0f, 1.0f) * seen)), 1.8f);
        }
    }
    dl->PopClipRect();
}

// What collides, as the physics sees it: the outline of its cut with the slice. Two corners of the cut are joined where they lie on the same two cells of the shape.
namespace {
struct Outline {
    const Projector& pr; ImDrawList* dl; ImU32 color; float close;
    void Line(Vec4 a, Vec4 b) const {
        if (a.z < close && b.z < close) return; if (a.z < close) a = a + (b - a) * ((close - a.z) / (b.z - a.z)); else if (b.z < close) b = b + (a - b) * ((close - b.z) / (a.z - b.z));
        ImVec2 p, q; if (!pr.View(a, p) || !pr.View(b, q)) return; const ImVec2 lo = pr.pos - pr.size, hi = pr.pos + pr.size * 2.0f; float l0 = 0, l1 = 1; const ImVec2 d = q - p; const float at[2] = { p.x, p.y }, go[2] = { d.x, d.y }, low[2] = { lo.x, lo.y }, high[2] = { hi.x, hi.y };
        for (int k = 0; k < 2; k++) { if (std::fabs(go[k]) < 1e-6f) { if (at[k] < low[k] || at[k] > high[k]) return; continue; } float x = (low[k] - at[k]) / go[k], y = (high[k] - at[k]) / go[k]; if (x > y) std::swap(x, y); l0 = std::max(l0, x); l1 = std::min(l1, y); if (l0 >= l1) return; }       // far outside the screen
        dl->AddLine(p + d * l0, p + d * l1, color, 1.6f);
    }
    // turn and at: from the axes of the shape into the view.
    void Shape(const ConvexShape& s, const Mat4& turn, const Vec4& at) const {
        struct Corner { int a, b; Vec4 p; }; static std::vector<Vec4> v; static std::vector<Corner> cut; v.clear(); cut.clear(); bool below = false, above = false;
        for (auto& x : s.verts) { v.push_back(at + turn * x); (v.back().w < 0 ? below : above) = true; } if (!below || !above) return;
        // Which pairs of cells meet at each edge. It is the same in every frame, and takes the longest.
        struct Known { const Vec4* verts; size_t count, planes; Vec4 first; std::vector<std::vector<std::pair<int, int>>> pairs; }; static std::unordered_map<const ConvexShape*, Known> all; if (all.size() > 20000) all.clear();
        auto& k = all[&s]; if (k.verts != s.verts.data() || k.count != s.verts.size() || k.planes != s.planes.size() || k.pairs.size() != s.edges.size() || Length(k.first - s.verts[0]) > 0) {
            k = { s.verts.data(), s.verts.size(), s.planes.size(), s.verts[0], {} }; std::vector<std::vector<int>> on(s.verts.size());
            for (size_t i = 0; i < on.size(); i++) for (size_t q = 0; q < s.planes.size(); q++) if (std::fabs(Dot(s.planes[q].n, s.verts[i]) - s.planes[q].d) < 1e-3f * (1 + s.bound)) on[i].push_back((int)q);
            for (auto& e : s.edges) { std::vector<int> both; std::set_intersection(on[e.first].begin(), on[e.first].end(), on[e.second].begin(), on[e.second].end(), std::back_inserter(both)); k.pairs.emplace_back(); for (size_t i = 0; i < both.size(); i++) for (size_t q = i + 1; q < both.size(); q++) if (Dot(s.planes[both[i]].n, s.planes[both[q]].n) < 0.9999f) k.pairs.back().push_back({ both[i], both[q] }); }
        }
        for (size_t i = 0; i < s.edges.size(); i++) { const Vec4 &a = v[s.edges[i].first], &b = v[s.edges[i].second]; if ((a.w < 0) == (b.w < 0)) continue; const Vec4 p = a + (b - a) * (a.w / (a.w - b.w)); for (auto& q : k.pairs[i]) cut.push_back({ q.first, q.second, p }); }
        std::sort(cut.begin(), cut.end(), [](const Corner& x, const Corner& y) { return x.a != y.a ? x.a < y.a : x.b < y.b; });
        for (size_t i = 0; i < cut.size();) { size_t n = i + 1; while (n < cut.size() && cut[n].a == cut[i].a && cut[n].b == cut[i].b) n++; size_t f = i; for (size_t k = i; k < n; k++) if (Dot(cut[k].p - cut[i].p, cut[k].p - cut[i].p) > Dot(cut[f].p - cut[i].p, cut[f].p - cut[i].p)) f = k; if (f != i) Line(cut[i].p, cut[f].p); i = n; }
    }
    void Ball(const Camera4& cam, Vec4 middle, float radius) const {
        const float r2 = radius * radius - middle.w * middle.w; if (r2 <= 0) return; const float r = std::sqrt(r2); middle.w = 0; Vec4 axis[3]; int n = 0;
        for (int i = 0; i < 4 && n < 3; i++) { Vec4 x = cam.DirToView(Axis(i)); x.w = 0; for (int k = 0; k < n; k++) x -= axis[k] * Dot(x, axis[k]); if (Dot(x, x) > 0.05f) axis[n++] = Normalize(x); }
        for (int a = 0; a < n; a++) for (int i = 0; i < 40; i++) { auto at = [&](int k) { const float t = k * 6.2831853f / 40; return middle + (axis[a] * std::cos(t) + axis[(a + 1) % n] * std::sin(t)) * r; }; Line(at(i), at(i + 1)); }
    }
    // Round shapes: the cut with the cells of their mesh.
    void Mesh(const Mesh4D& m, const Mat4& turn, const Vec4& at) const {
        static std::vector<Vec4> v; v.clear(); for (auto& x : m.verts) v.push_back(at + turn * x.p); if (v.size() > 60000) return;
        for (size_t i = 0; i + 3 < m.tets.size(); i += 4) { Vec4 p[4]; int n = 0; for (int a = 0; a < 4; a++) for (int b = a + 1; b < 4; b++) { const Vec4 &x = v[m.tets[i + a]], &y = v[m.tets[i + b]]; if ((x.w < 0) != (y.w < 0) && n < 4) p[n++] = x + (y - x) * (x.w / (x.w - y.w)); } if (n == 4) std::swap(p[2], p[3]); for (int k = 0; k < n; k++) Line(p[k], p[(k + 1) % n]); }
    }
};
}
void Editor::DrawColliders(const Scene& s, const Camera4& cam, ImVec2 pos, ImVec2 size, bool chosen) {
    if (!showColliders && !(chosen && showGizmos)) return; const Projector pr(cam, pos, size); auto* dl = ImGui::GetWindowDrawList(); dl->PushClipRect(pos, pos + size, true);
    s.ForEach([&](GameObject& o) {
        const bool picked = chosen && IsSelected(o.id); if ((!picked && !showColliders) || o.destroyed || !o.IsActiveInHierarchy() || Destructible::Holds(o)) return; auto* c = o.Get<Collider>(); if (!c || !c->enabled || c->shape == Collider::Terrain) return;
        const Outline draw{ pr, dl, c->isTrigger ? IM_COL32(255, 190, 70, picked ? 255 : 150) : IM_COL32(110, 255, 140, picked ? 255 : 150), cam.nearZ * 1.01f };
        const Affine4 w = o.World(); Vec4 grown; for (int i = 0; i < 4; i++) grown[i] = Length(w.m.Col(i)); const Mat4 rot = o.WorldRotation();
        auto turned = [&](const Vec4& by) { Mat4 m; for (int i = 0; i < 4; i++) { const Vec4 x = cam.DirToView(rot.Col(i)) * by[i]; for (int k = 0; k < 4; k++) m[k][i] = x[k]; } return m; }; auto sized = [&] { Vec4 r; for (int i = 0; i < 4; i++) r[i] = std::max(0.001f, std::fabs(c->size[i] * grown[i])); return r; };
        auto* r = o.Get<MeshRenderer>(); const ConvexSet* set = r ? r->carvedSet.get() : nullptr; const bool carved = set && c->shape != Collider::Convex; const ConvexShape* one = nullptr; int shape = set && c->shape != Collider::Plane ? Collider::Convex : c->shape;
        if (!set && shape == Collider::Convex) { one = r ? GetConvexShape(r->mesh) : nullptr; if (!one && r) set = GetConvexSet(r->mesh); if (!one && !set) shape = Collider::Hypersphere; }
        const Vec4 at = cam.ToView((carved && shape != Collider::Plane ? w.t : c->Middle()) + Vec4(0, 0, 0, o.WholeShift(cam.pos.w)));
        if (shape == Collider::Hypersphere) { draw.Ball(cam, at, c->radius * std::max({ grown.x, grown.y, grown.z, grown.w })); return; }
        if (shape == Collider::Plane) {          // a grid on it, around the place that is nearest to the camera, and an arrow on the free side
            const Vec4 n4 = cam.DirToView(rot.Col(1)); const Vec4 n(n4.x, n4.y, n4.z, 0); const float l = Length(n); if (l < 1e-3f) return; const Vec4 up = n / l, flat(at.x, at.y, at.z, 0); const float d = Dot(n4, at) / l;       // what of it lies in the slice
            Vec4 side; for (int i : { 0, 2, 3 }) { Vec4 x = cam.DirToView(rot.Col(i)); x.w = 0; x = x - up * Dot(x, up); if (Dot(x, x) > Dot(side, side) + 0.01f) side = x; } side = Normalize(side); const Vec4 other(up.y * side.z - up.z * side.y, up.z * side.x - up.x * side.z, up.x * side.y - up.y * side.x, 0);
            const Vec4 from = flat + up * (d - Dot(up, flat)), foot = up * d - from; float step = 1; while (step * 8 < std::fabs(d)) step *= 2; const float a = std::round(Dot(foot, side) / step) * step, b = std::round(Dot(foot, other) / step) * step, reach = step * 12;
            for (int i = -12; i <= 12; i++) { const Vec4 x = from + side * (a + i * step) + other * b, y = from + side * a + other * (b + i * step); draw.Line(x - other * reach, x + other * reach); draw.Line(y - side * reach, y + side * reach); }
            const Vec4 tip = from + up * 1.5f; draw.Line(from, tip); for (const Vec4& x : { side, other }) for (float k : { -0.2f, 0.2f }) draw.Line(tip, tip - up * 0.4f + x * k); return;
        }
        const Mat4 m = turned(carved ? grown : sized()); if (set) { for (auto& p : set->parts) draw.Shape(p.shape, m, at); return; }
        if (!one) one = GetConvexShape("Tesseract"); if (one && one->kind == ConvexShape::Polytope) draw.Shape(*one, m, at); else if (const Mesh4D* mesh = r ? GetMesh(r->mesh) : nullptr) draw.Mesh(*mesh, m, at);
    });
    dl->PopClipRect();
}

// A model or prefab that is dragged over the view already shows where it would be: on the first collider under the mouse.
void Editor::DropObjects(ImVec2 pos, ImVec2 size) {
    for (const char* kind : { "MODEL", "PREFAB" }) {
        const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kind, ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect); if (!p) continue;
        const bool let = p->IsDelivery(); drop.over = true; if (!let && play != Play::Stopped) return;       // a running game gets it only when it is dropped
        if (!drop.id && !drop.tried) {
            drop.tried = true; const bool was = dirty; const std::string what = (const char*)p->Data; auto* made = kind[0] == 'M' ? AddModel(what, nullptr) : InstantiatePrefab(what); dirty = was;
            if (made) { drop.id = made->id; drop.outline = ObjectTools::Outline(*made); }
        }
        GameObject* o = drop.id ? scene.Find(drop.id) : nullptr; if (!o) { drop.id = 0; return; }
        const Camera4 cam = SceneCamera(); const ImVec2 m = ImGui::GetMousePos(); const Projector pr(cam, pos, size); const ImGuiIO& io = ImGui::GetIO();
        const Vec4 way = Normalize(cam.basis * Vec4((m.x - pos.x - size.x / 2) / pr.f, -(m.y - pos.y - size.y / 2) / pr.f, 1, 0)); QueryFilter others; others.ignore = { o }; RayHit h;
        if (Raycast(scene, cam.pos, way, 1000, h, 0, others)) {
            if (snapping != io.KeyCtrl && snap > 0) for (int i = 0; i < 4; i++) if (std::fabs(h.normal[i]) > 0.999f) { for (int k = 0; k < 3; k++) if (k != i) h.point[k] = std::round(h.point[k] / snap) * snap; break; }     // along a straight surface
            o->SetWorldPosition(ObjectTools::PlaceOn(drop.outline, h.point, h.normal));
        } else o->SetWorldPosition(cam.pos + way * 7);
        if (let) { Select(o->id); drop.id = 0; Changed(); } return;
    }
}
// Dragged out of the view again, or let go somewhere else.
void Editor::EndDrop() {
    if (!drop.over) { if (auto* o = drop.id ? scene.Find(drop.id) : nullptr) { scene.Destroy(*o); scene.FlushDestroyed(); } drop.id = 0; drop.tried = false; }
    drop.over = false;
}

// The arrow keys move the camera without the mouse, once the Scene view was clicked.
void Editor::ArrowCamera(float dt) {
    const ImGuiIO& io = ImGui::GetIO(); if (io.WantTextInput || io.KeyAlt || scene.gameInput || !ImGui::IsWindowFocused()) return;
    auto axis = [](ImGuiKey p, ImGuiKey n) { return (float)ImGui::IsKeyDown(p) - (float)ImGui::IsKeyDown(n); };
    const float ahead = axis(ImGuiKey_UpArrow, ImGuiKey_DownArrow);
    Vec4 v = SceneCamera().basis * Vec4(axis(ImGuiKey_RightArrow, ImGuiKey_LeftArrow), 0, io.KeyCtrl ? 0 : ahead, io.KeyCtrl ? ahead : 0);
    v.y += axis(ImGuiKey_PageUp, ImGuiKey_PageDown);
    camPos += v * (camSpeed * dt * (io.KeyShift ? 3.0f : 1.0f));
}

void Editor::Focus() {
    GameObject* o = Primary(); if (!o) return;
    float r = 1;
    for (auto& it : Renderer::Collect(scene)) if (it.id == o->id) r = std::min(it.worldRadius, 40.0f);
    camPos = o->WorldPosition() - SceneCamera().basis.Col(2) * (r * 2.4f + 1);
}

// The clock for shaders: they stay animated while the game is not running.
float Editor::ShaderTime() const { return play == Play::Stopped ? (float)ImGui::GetTime() : scene.time; }
uint64_t Editor::ObjectAt(const Camera4& cam, ImVec2 pos, ImVec2 size, bool icons) const {
    ImVec2 m = ImGui::GetMousePos(); Projector pr(cam, pos, size);
    Vec4 dir((m.x - pos.x - size.x / 2) / pr.f, -(m.y - pos.y - size.y / 2) / pr.f, 1, 0);
    uint64_t hit = 0; float best = 1e30f;
    if (icons) scene.ForEach([&](GameObject& o) {   // light and camera icons first
        ImVec2 p; Vec4 v = cam.ToView(o.WorldPosition() + Vec4(0, 0, 0, o.WholeShift(cam.pos.w)));
        if ((o.Get<Light>() || o.Get<Camera>() || (o.Get<ParticleSystem>() && !o.Get<MeshRenderer>())) && o.IsActiveInHierarchy() && std::fabs(v.w) < 3 && pr.View(v, p) && Dot2(p - m, p - m) < 200) hit = o.id;
    });
    struct Hit { float d; uint64_t id; const Surface* look; }; std::vector<Hit> hits;
    if (!hit) for (auto& it : Renderer::Collect(scene, &cam)) {
        Vec4 c = cam.ToView(it.world.t);
        if (!it.mesh || !dynamic_cast<const MeshRenderer*>(it.material) || std::fabs(c.w) > it.worldRadius) continue;      // particles cannot be picked
        float d = RaycastSlice(*it.mesh, Affine4{ Transpose(cam.basis) * it.world.m, c }, dir);
        if (d > 0) hits.push_back({ d, it.id, &it.material->Look() });
    }
    if (!hit) for (auto& b : UI::Boards(scene, cam)) { float d, x, y; if (UI::Hit(b, cam, cam.pos, cam.basis * dir, d, x, y) && x >= 0 && y >= 0 && x <= b.width && y <= b.height) { static const Surface plain; uint64_t id = b.object->id; for (auto& p : b.items) if (IsSelected(id) && p.rect.Has(x, y)) hit = p.element->owner->id; if (hit) return hit; hits.push_back({ d, id, &plain }); } }      // first the canvas, with a second click what is on it
    // Only what is seen there: stencils hide things, and a window that draws nothing is picked only if there is nothing else.
    auto window = [](const Surface& s) { return s.stencil == Surface::StencilWrite || s.stencil == Surface::StencilWriteInvisible; };
    for (auto& h : hits) {
        const Surface& s = *h.look; bool marked = false; for (auto& w : hits) marked |= window(*w.look) && w.look->stencilValue == s.stencilValue;
        if ((s.stencil == Surface::StencilInside && !marked) || (s.stencil == Surface::StencilOutside && marked)) continue;
        const float d = h.d + (s.stencil == Surface::StencilWriteInvisible ? 1e6f : 0.0f); if (d < best) { best = d; hit = h.id; }
    }
    return hit;
}
void Editor::Pick(const Camera4& cam, ImVec2 pos, ImVec2 size) {
    const bool ctrl = ImGui::GetIO().KeyCtrl, shift = ImGui::GetIO().KeyShift; const uint64_t hit = ObjectAt(cam, pos, size, true);
    if (!hit) { if (!ctrl && !shift) selection.clear(); }
    else if (shift) { selection.erase(std::remove(selection.begin(), selection.end(), hit), selection.end()); selection.push_back(hit); anchor = hit; }      // adds; there is no order here for a range
    else Select(hit, ctrl);
}

void Editor::Gizmo(const Camera4& cam, ImVec2 pos, ImVec2 size, bool hovered) {
    GameObject* o = Primary();
    if (!o || tool == Tool::Select || tool == Tool::Sculpt) { gizmoHot = gizmoActive = -1; return; }
    Projector pr(cam, pos, size);
    Vec4 center = o->WorldPosition(); center.w += o->WholeShift(cam.pos.w); Vec4 cv = cam.ToView(center); ImVec2 c;       // the handles are where the object is seen
    if (!pr.View(cv, c) || cv.z < 0.2f) { if (gizmoActive < 0) gizmoHot = -1; return; }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 mouse = ImGui::GetMousePos();
    float scale = ImGui::GetFontSize() / 16, units = 95 * scale * cv.z / pr.f, pick = 9 * scale;
    Mat4 frame = localSpace || tool == Tool::Scale ? o->WorldRotation() : Mat4();
    bool dragging = gizmoActive >= 0;
    int hot = -1; float bestD = pick; ImVec2 hotDir, hotDir2;      // moving and scaling: 0 to 3 is one axis, 4 the middle, 5 to 10 the two axes of a plane

    if (tool == Tool::Rotate) {
        for (int p = 0; p < 6; p++) {
            Vec4 a = frame.Col(kPlaneAxes[p][0]), b = frame.Col(kPlaneAxes[p][1]);
            const int N = 64; ImVec2 pt[N + 1];
            for (int i = 0; i <= N; i++) { float t = i * 2 * kPi / N; pt[i] = pr.Handle(cv, c, a * std::cos(t) + b * std::sin(t), units * (p < 3 ? 1 : 0.82f)); }
            for (int i = 0; i < N; i++) {
                float d = SegmentDistance(mouse, pt[i], pt[i + 1]);
                ImVec2 tangent = (pt[i + 1] - pt[i]) * (N / (2 * kPi));   // pixels per radian
                if (Dot2(tangent, tangent) < 900 * scale * scale) continue;   // the tip of an edge-on ring cannot be dragged
                if (d < bestD) { bestD = d; hot = p; hotDir = tangent; }
            }
            // 3D planes take the colour of the axis they turn around; planes containing W are thinner, in their own shades.
            ImU32 col = p == XY ? kAxis[2] : p == XZ ? kAxis[1] : p == YZ ? kAxis[0] : p == XW ? IM_COL32(255, 130, 200, 255) : p == YW ? kAxis[3] : IM_COL32(255, 175, 90, 255);
            bool lit = p == (dragging ? gizmoActive : gizmoHot);
            for (int i = 0; i < N; i++) dl->AddLine(pt[i], pt[i + 1], lit ? kHot : col, lit ? 3.5f : p < 3 ? 2.2f : 1.5f);
            if (lit || p >= 3) dl->AddText(pt[p >= 3 ? 8 : 0] + ImVec2(5, -8), lit ? kHot : col, kPlaneNames[p]);
        }
    } else {
        for (int i = 0; i < 4; i++) {
            ImVec2 e = pr.Handle(cv, c, frame.Col(i), units), d = e - c; float len = std::sqrt(Dot2(d, d));
            bool lit = i == (dragging ? gizmoActive : gizmoHot); ImU32 col = lit ? kHot : kAxis[i];
            if (len > 12) {
                float dist = SegmentDistance(mouse, c + d * 0.15f, e);
                if (dist < bestD) { bestD = dist; hot = i; hotDir = d * (1 / units); }
                ImVec2 n = d * (1 / len), s(-n.y, n.x);
                dl->AddLine(c, e, col, lit ? 4.0f : 3.0f);
                if (tool == Tool::Move) dl->AddTriangleFilled(e + n * (14 * scale), e + s * (6 * scale), e - s * (6 * scale), col);
                else dl->AddRectFilled(e - ImVec2(6, 6) * scale, e + ImVec2(6, 6) * scale, col);
                dl->AddText(e + n * (18 * scale) - ImVec2(4, 8) * scale, col, kAxisName[i]);
            }
        }
        // A square between each two axes changes both. Those with W lie further out, so that the squares do not cover each other.
        ImVec2 arm[4]; for (int i = 0; i < 4; i++) arm[i] = pr.Handle(cv, c, frame.Col(i), units) - c; float nearest = 1e9f;
        for (int p = 0; p < 6; p++) {
            const int a = kPlaneAxes[p][0], b = kPlaneAxes[p][1]; const ImVec2 u = arm[a], v = arm[b]; const float area = std::fabs(u.x * v.y - u.y * v.x), lu = std::sqrt(Dot2(u, u)), lv = std::sqrt(Dot2(v, v)); const bool on = (dragging ? gizmoActive : gizmoHot) == 5 + p;
            if (!on && (lu < 15 * scale || lv < 15 * scale || area < 0.07f * lu * lv)) continue;        // seen from the side, the mouse could not tell the two axes apart
            const float from = p < 3 ? 0.22f : 0.5f, to = from + 0.28f; const ImVec2 q[4] = { c + u * from + v * from, c + u * to + v * from, c + u * to + v * to, c + u * from + v * to }, mid = (q[0] + q[2]) * 0.5f;
            bool in = true; float turn = 0; for (int i = 0; i < 4; i++) { const ImVec2 e = q[(i + 1) & 3] - q[i], m = mouse - q[i]; const float s = e.x * m.y - e.y * m.x; if (s * turn < 0) in = false; turn = s; }
            in |= std::min(SegmentDistance(mouse, q[0], q[2]), SegmentDistance(mouse, q[1], q[3])) < 4 * scale;        // also when it is seen as a thin line
            if (bestD < 5 * scale && hot < 5) in = false;        // right on an arrow
            if (in && Dot2(mouse - mid, mouse - mid) < nearest) { nearest = Dot2(mouse - mid, mouse - mid); hot = 5 + p; hotDir = u * (1 / units); hotDir2 = v * (1 / units); }
            const auto fade = [](ImU32 k, int alpha) { return (k & ~IM_COL32_A_MASK) | ((ImU32)alpha << IM_COL32_A_SHIFT); };
            dl->AddQuadFilled(q[0], q[1], q[2], q[3], on ? fade(kHot, 170) : fade(kAxis[a], 60)); if (!on) dl->AddQuadFilled(q[0], q[1], q[2], q[3], fade(kAxis[b], 60));
            dl->AddLine(q[1], q[2], on ? kHot : kAxis[a], 2); dl->AddLine(q[2], q[3], on ? kHot : kAxis[b], 2);        // each edge has the colour of the axis that it is reached along
            if (on) { const ImVec2 ts = ImGui::CalcTextSize(kPlaneNames[p]); dl->AddText(mid - ts * 0.5f, IM_COL32(20, 20, 25, 255), kPlaneNames[p]); }
        }
        ImVec2 dm = mouse - c; bool lit = (dragging ? gizmoActive : gizmoHot) == 4;
        if (Dot2(dm, dm) < 90 * scale * scale) { hot = 4; hotDir = {}; }        // the middle goes first
        dl->AddRectFilled(c - ImVec2(6, 6) * scale, c + ImVec2(6, 6) * scale, lit ? kHot : IM_COL32(230, 230, 230, 255), 2);
    }
    if (!dragging) gizmoHot = hovered && !flying ? hot : -1;

    if (gizmoHot >= 0 && !dragging && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        gizmoActive = gizmoHot; gizmoMouse = mouse; gizmoDir = hotDir; gizmoDir2 = hotDir2; gizmoUnits = cv.z / pr.f; grabs.clear();
        if (tool == Tool::Rotate) { gizmoA = frame.Col(kPlaneAxes[gizmoHot][0]); gizmoB = frame.Col(kPlaneAxes[gizmoHot][1]); }
        else if (gizmoHot < 4) gizmoA = frame.Col(gizmoHot); else if (gizmoHot > 4) { gizmoA = frame.Col(kPlaneAxes[gizmoHot - 5][0]); gizmoB = frame.Col(kPlaneAxes[gizmoHot - 5][1]); }
        auto objs = tool == Tool::Move ? SelectedRoots() : std::vector<GameObject*>{ o };
        for (auto* g : objs) grabs.push_back({ g->id, g->WorldPosition(), g->WorldRotation(), g->transform.scale });
    }
    if (gizmoActive < 0) return;
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) { gizmoActive = -1; Changed(); return; }

    ImVec2 delta = mouse - gizmoMouse;
    float along = Dot2(gizmoDir, gizmoDir) > 1e-6f ? Dot2(delta, gizmoDir) / Dot2(gizmoDir, gizmoDir) : 0;
    float first = 0, second = 0; if (tool != Tool::Rotate && gizmoActive > 4) if (const float det = gizmoDir.x * gizmoDir2.y - gizmoDir.y * gizmoDir2.x; std::fabs(det) > 1e-6f) { first = (delta.x * gizmoDir2.y - delta.y * gizmoDir2.x) / det; second = (gizmoDir.x * delta.y - gizmoDir.y * delta.x) / det; }      // how far along each of the two axes, so that the object stays under the mouse
    bool doSnap = snapping != ImGui::GetIO().KeyCtrl;
    auto round = [&](float v, float s) { return doSnap && s > 0 ? std::round(v / s) * s : v; };
    char text[96] = "";
    for (auto& g : grabs) {
        GameObject* t = scene.Find(g.id); if (!t) continue;
        if (tool == Tool::Move) {
            Vec4 move = gizmoActive < 4 ? gizmoA * round(along, snap) : gizmoActive > 4 ? gizmoA * round(first, snap) + gizmoB * round(second, snap)
                : cam.basis.Col(0) * round(delta.x * gizmoUnits, snap) - cam.basis.Col(1) * round(delta.y * gizmoUnits, snap);
            t->SetWorldPosition(g.pos + move);
            snprintf(text, sizeof text, "%+.2f %+.2f %+.2f %+.2f", move.x, move.y, move.z, move.w);
        } else if (tool == Tool::Rotate) {
            float a = round(along / kDeg, snapAngle);
            t->SetWorldRotation(RotatePlane(gizmoA, gizmoB, a * kDeg) * g.rot);
            snprintf(text, sizeof text, "%s %+.1f\xC2\xB0", kPlaneNames[gizmoActive], a);
        } else {
            t->transform.scale = g.scale;
            if (gizmoActive < 4) t->transform.scale[gizmoActive] = std::max(0.01f, round(g.scale[gizmoActive] * (1 + along / units), snap));
            else if (gizmoActive > 4) for (int k : { kPlaneAxes[gizmoActive - 5][0], kPlaneAxes[gizmoActive - 5][1] }) t->transform.scale[k] = std::max(0.01f, round(g.scale[k] * (1 + (first + second) / (2 * units)), snap));      // both by the same factor
            else t->transform.scale = g.scale * std::max(0.01f, 1 + (delta.x - delta.y) / (150 * scale));
            Vec4 s = t->transform.scale; snprintf(text, sizeof text, "%.2f %.2f %.2f %.2f", s.x, s.y, s.z, s.w);
        }
    }
    dl->AddText(mouse + ImVec2(19, 1), IM_COL32(0, 0, 0, 200), text); dl->AddText(mouse + ImVec2(18, 0), kHot, text);
}

void Editor::AxisWidget(const Camera4& cam, ImVec2 c, float r) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddCircleFilled(c, r * 1.3f, IM_COL32(20, 22, 28, 120));
    for (int i = 0; i < 4; i++) {
        Vec4 d = cam.DirToView(Axis(i)); ImVec2 e = c + ImVec2(d.x, -d.y) * r + ImVec2(-0.8f, 0.6f) * (d.w * r);
        dl->AddLine(c, e, kAxis[i], 2); dl->AddCircleFilled(e, r * 0.2f, kAxis[i]);
        ImVec2 ts = ImGui::CalcTextSize(kAxisName[i]);
        dl->AddText(e - ts * 0.5f, IM_COL32(15, 15, 20, 255), kAxisName[i]);
    }
}

// Shows where every object lies along the unseen direction. The scale moves the visible slice, the bars move their objects.
void Editor::WRuler(ImVec2 pos, ImVec2 size) {
    auto& r = wruler; ImDrawList* dl = ImGui::GetWindowDrawList(); ImGuiIO& io = ImGui::GetIO(); const float em = ImGui::GetFontSize(), edge = 5, head = std::floor(em * 1.7f), row = std::floor(em * 1.2f), bar = 11;
    const Vec4 ana = SceneCamera().basis.Col(3); float here = Dot(camPos, ana);
    // The upper edge changes the height.
    ImGui::SetCursorScreenPos(pos); ImGui::InvisibleButton("wheight", ImVec2(size.x, edge)); const bool sizing = ImGui::IsItemActive() || ImGui::IsItemHovered(); if (sizing) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    if (ImGui::IsItemActive()) r.height = std::clamp((size.y - io.MouseDelta.y) / em, 3.0f, 40.0f);
    dl->AddRectFilled(pos, pos + size, IM_COL32(22, 24, 30, 255)); dl->AddRectFilled(pos, pos + ImVec2(size.x, 2), sizing ? kHot : kAxis[3]); pos.y += edge; size.y -= edge;

    // One bar for each object, in lanes where they do not cover each other: small ones first, so that floors and walls are at the bottom.
    struct Bar { uint64_t id; float from, to, reach; ImU32 color; std::string name; float text = 0; int lane = 0; Vec4 part; std::vector<Bar> kids; }; std::vector<Bar> all; std::map<uint64_t, size_t> index;
    for (auto& it : Renderer::Collect(scene)) {
        if (!it.mesh || !it.outline || it.mesh->ground) continue;
        float e = 0, reach = 0; Vec4 part; for (int i = 0; i < 4; i++) { e += part[i] = std::fabs(Dot(it.world.m.Col(i), ana)) * it.mesh->halfExtent[i]; reach += Length(it.world.m.Col(i)) * it.mesh->halfExtent[i]; }
        auto* object = scene.Find(it.id); auto* source = object ? object->WholeSource() : nullptr; const float from = source ? source->wholeFrom * ana.w : 0, to = source ? source->wholeTo * ana.w : 0, w = Dot(it.world.t, ana);
        const Vec4 k = it.material->color; Bar b{ it.id, w - e + std::min(from, to), w + e + std::max(from, to), reach, ImGui::ColorConvertFloat4ToU32({ k.x, k.y, k.z, 1 }), object ? object->name : "" }; b.part = part;
        if (auto [i, fresh] = index.try_emplace(it.id, all.size()); fresh) all.push_back(b); else { auto& o = all[i->second]; o.from = std::min(o.from, b.from); o.to = std::max(o.to, b.to); if (b.reach > o.reach) { o.reach = b.reach; o.part = b.part; } }
    }
    // Merged lanes: one bar for all of their objects, which goes by the first one.
    if (!scene.lanes.empty()) {
        std::vector<char> gone(all.size()); for (auto& l : scene.lanes) {
            std::vector<size_t> in; for (auto id : l) if (auto i = index.find(id); i != index.end() && !gone[i->second]) in.push_back(i->second); if (in.size() < 2) continue;
            Bar b = all[in[0]]; for (size_t i : in) { auto& x = all[i]; b.from = std::min(b.from, x.from); b.to = std::max(b.to, x.to); b.reach = std::max(b.reach, x.reach); b.kids.push_back(x); gone[i] = 1; } b.name += " +" + std::to_string(in.size() - 1); gone[in[0]] = 0; all[in[0]] = std::move(b);
        }
        size_t n = 0; for (size_t i = 0; i < all.size(); i++) if (!gone[i]) { if (n != i) all[n] = std::move(all[i]); n++; } all.erase(all.begin() + n, all.end());
    }
    auto chosen = [&](GameObject* o) { for (; o; o = o->parent) if (IsSelected(o->id)) return true; return false; };       // itself, or as a part of something
    auto any = [&](const Bar& b) { if (b.kids.empty()) return chosen(scene.Find(b.id)); for (auto& k : b.kids) if (chosen(scene.Find(k.id))) return true; return false; };
    auto whole = [&](const Bar& b) { if (b.kids.empty()) return chosen(scene.Find(b.id)); for (auto& k : b.kids) if (!chosen(scene.Find(k.id))) return false; return true; };
    auto add = [&](const Bar& b) { if (b.kids.empty()) { if (!IsSelected(b.id)) Select(b.id, true); } else for (auto& k : b.kids) if (!chosen(scene.Find(k.id))) Select(k.id, true); };
    auto only = [&](const Bar& b) { Select(b.id); add(b); }; auto drop = [&](const Bar& b) { if (b.kids.empty()) Select(b.id, true); else for (auto& k : b.kids) if (IsSelected(k.id)) Select(k.id, true); };
    std::stable_sort(all.begin(), all.end(), [](const Bar& a, const Bar& b) { return a.reach < b.reach - 1e-3f; });
    const float width = size.x - bar, unit = width / (2 * r.range); auto X = [&](float w) { return pos.x + width / 2 + w * unit; };
    for (auto& b : all) b.text = ImGui::CalcTextSize(b.name.c_str()).x; auto Right = [&](const Bar& b) { return std::max(X(b.to), X(b.from) + 4); }; auto Beside = [&](const Bar& b) { return b.text > Right(b) - X(b.from) - 7; }; auto End = [&](const Bar& b) { return Right(b) + (Beside(b) ? b.text + 5 : 0); };       // a name that does not fit into its bar is beside it
    std::vector<std::map<float, float>> lanes; const bool keep = r.drag == 2 || play != Play::Stopped; if (!keep && (r.count != all.size() || r.packed != r.range)) { r.lanes.clear(); r.count = all.size(); r.packed = r.range; }       // bars stay in their lanes as long as they fit, and while things move
    auto put = [&](int lane, float a, float b, bool force) { if ((int)lanes.size() <= lane) lanes.resize(lane + 1); auto& l = lanes[lane]; auto n = l.lower_bound(a); if (!force && ((n != l.end() && n->first < b) || (n != l.begin() && std::prev(n)->second > a))) return false; auto& end = l[a]; end = std::max(end, b); return true; };
    for (int first = 1; first >= 0; first--) for (auto& b : all) if (auto i = r.lanes.find(b.id); (int)any(b) == first && i != r.lanes.end() && !put(b.lane = i->second, X(b.from), End(b) + 4, keep)) r.lanes.erase(i);
    for (auto& b : all) if (!r.lanes.count(b.id)) { const float x0 = X(b.from), x1 = End(b) + 4; for (b.lane = 0; !put(b.lane, x0, x1, b.lane >= 200);) b.lane++; r.lanes[b.id] = b.lane; }

    const ImVec2 mouse = io.MousePos, body = pos + ImVec2(0, head); const float bodyH = size.y - head, content = lanes.size() * row + 4, most = std::max(content - bodyH, 0.0f);
    if (uint64_t now = selection.empty() ? 0 : selection.back(); now != r.shown) { r.shown = now; if (auto* l = scene.LaneOf(now)) for (auto id : *l) if (index.count(id)) { now = id; break; } if (auto i = r.lanes.find(now); i != r.lanes.end() && !r.drag) r.scroll = std::clamp(r.scroll, (i->second + 1) * row + 4 - bodyH, (float)i->second * row); }
    if (most > 0) {
        ImGui::SetCursorScreenPos(body + ImVec2(width, 0)); ImGui::InvisibleButton("wscroll", ImVec2(bar, std::max(bodyH, 1.0f))); const bool on = ImGui::IsItemActive(), over = ImGui::IsItemHovered(); if (on) r.scroll += io.MouseDelta.y * content / bodyH; r.scroll = std::clamp(r.scroll, 0.0f, most);
        const float y = body.y + r.scroll / content * bodyH; dl->AddRectFilled({ body.x + width + 2, y }, { body.x + size.x - 2, y + std::max(bodyH * bodyH / content, 8.0f) }, on || over ? IM_COL32(150, 152, 165, 255) : IM_COL32(90, 92, 104, 255), 4);
    }
    r.scroll = std::clamp(r.scroll, 0.0f, most); auto Y = [&](const Bar& b) { return body.y + 2 + b.lane * row - r.scroll; };

    ImGui::SetCursorScreenPos(pos); ImGui::InvisibleButton("wruler", ImVec2(std::max(width, 1.0f), size.y)); const bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive(), pressed = ImGui::IsItemActivated(), explain = ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip);
    const Bar* hot = nullptr; if (r.drag == 2) { for (auto& b : all) if (b.id == r.grabbed) hot = &b; }
    else if (hovered && !r.drag && mouse.y >= body.y) for (auto& b : all) if (mouse.x >= X(b.from) - 2 && mouse.x <= End(b) + 2 && mouse.y >= Y(b) && mouse.y < Y(b) + row) hot = &b;
    int side = r.drag == 2 ? r.side : 0; if (hot && !r.drag) { const float x0 = X(hot->from), x1 = Right(*hot), in = std::min(5.0f, (x1 - x0) / 4); if (mouse.x < x0 + in) side = -1; else if (mouse.x > x1 - in && mouse.x < x1 + 4) side = 1; }       // near an end
    if (hovered && hot && !r.drag && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) { if (!whole(*hot)) only(*hot); r.shown = selection.empty() ? 0 : selection.back(); ImGui::OpenPopup("wmenu"); }
    if (ImGui::BeginPopup("wmenu")) {
        std::vector<uint64_t> ids; int bars = 0; const Bar* merged = nullptr; int shared = 0; for (auto& b : all) if (any(b)) { bars++; if (b.kids.empty()) ids.push_back(b.id); else { merged = &b; shared++; for (auto& k : b.kids) ids.push_back(k.id); } }
        if (ImGui::MenuItem(bars > 1 ? ("Merge " + std::to_string(bars) + " Lanes").c_str() : "Merge Lanes", nullptr, false, bars > 1)) { scene.MergeLanes(ids); r.count = 0; Changed(); } if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(bars > 1 ? "Gives the selected objects one bar, which moves and resizes all of them" : "Select several objects first: Shift+click on their bars, or in the Hierarchy");
        if (ImGui::MenuItem(shared > 1 ? "Split Lanes" : "Split Lane", nullptr, false, shared > 0)) { for (auto id : ids) scene.SplitLane(id); r.count = 0; Changed(); }
        if (shared == 1 && ImGui::BeginMenu("Take Out")) { uint64_t out = 0; for (auto& k : merged->kids) { ImGui::PushID((int)k.id); if (ImGui::MenuItem(k.name.c_str())) out = k.id; ImGui::PopID(); } if (out) { scene.LeaveLane(out); r.count = 0; Changed(); } ImGui::EndMenu(); }
        ImGui::EndPopup();
    }
    // The limits of the scene: a line each, which can be dragged by its handle on the scale.
    const bool limits = scene.env.limitW && std::fabs(ana.w) > 0.5f; float* limit[2] = { &scene.env.lowestW, &scene.env.highestW }; int edgeOf = r.drag == 3 ? r.side : -1;
    if (limits && !r.drag && hovered && mouse.y < body.y + 4) for (int i = 0; i < 2; i++) if (std::fabs(mouse.x - X(*limit[i] * ana.w)) < 6) edgeOf = i;
    if (pressed && edgeOf >= 0) { r.drag = 3; r.side = edgeOf; r.moved = false; }
    else if (pressed) {
        r.moved = false; r.drag = hot ? 2 : 1; r.side = side; r.dropped = hot ? hot->id : 0;
        if (hot) {
            r.grabbed = hot->id; if (io.KeyCtrl || io.KeyShift) { if (!whole(*hot)) add(*hot); else if (io.KeyCtrl) r.grabbed = 0; } else if (!whole(*hot)) only(*hot);
            r.shown = selection.empty() ? 0 : selection.back(); r.from = mouse.x; r.grabs.clear(); for (auto* o : SelectedRoots()) r.grabs.push_back({ o->id, o->WorldPosition() });
            if (auto* o = scene.Find(hot->id)) { auto* s = o->WholeSource(); r.start[0] = hot->from; r.start[1] = hot->to; r.start[2] = s ? s->wholeFrom : 0; r.start[3] = s ? s->wholeTo : 0; r.part = hot->part; r.scale = o->transform.scale; r.at = o->WorldPosition(); }
            r.parts.clear(); for (auto& k : hot->kids) { auto* o = scene.Find(k.id); bool below = false; for (auto& x : hot->kids) below |= o && x.id != k.id && o->IsDescendantOf(scene.Find(x.id)); if (o && !below) r.parts.push_back({ k.id, k.from, k.to, k.part, o->transform.scale, o->WorldPosition() }); }
        }
    }
    if (active && r.drag == 3 && limits) { const float w = (mouse.x - pos.x - width / 2) / unit / ana.w, grid = snapping != io.KeyCtrl && snap > 0 ? snap : 0.01f, to = std::round(w / grid) * grid; float& x = *limit[r.side]; const float held = r.side ? std::max(to, scene.env.lowestW) : std::min(to, scene.env.highestW); if (held != x) { x = held; Changed(); } }
    if (active && r.drag == 1) { float w = std::clamp((mouse.x - pos.x - width / 2) / unit, -r.range, r.range); if (io.KeyCtrl) w = std::round(w * 2) / 2; camPos += ana * (w - here); here = w; }
    auto round = [&](float w) { return snapping != io.KeyCtrl && snap > 0 ? std::round(w / snap) * snap : w; };
    if (active && r.drag == 2 && r.side && r.grabbed && (r.moved || std::fabs(mouse.x - r.from) > 2)) if (auto* o = scene.Find(r.grabbed); o && hot && !hot->kids.empty()) {
        // Several as if they were one: everything between the two ends gets closer together or further apart by the same factor.
        r.moved = true; Changed(); const float a = r.start[0], b = r.start[1], size = b - a, by = round(r.start[r.side > 0] + (mouse.x - r.from) / unit) - r.start[r.side > 0]; if (size > 1e-4f) {
            const float f = std::max((size + by * r.side * (io.KeyAlt ? 2 : 1)) / size, 0.01f), fixed = io.KeyAlt ? (a + b) / 2 : r.side > 0 ? a : b; std::vector<const GameObject*> done; auto to = [&](float w) { return fixed + (w - fixed) * f; };
            for (auto& p : r.parts) if (auto* x = scene.Find(p.id)) {
                float full = 0; int k = 0; for (int i = 0; i < 4; i++) { full += p.part[i]; if (p.part[i] > p.part[k]) k = i; } const float w = Dot(p.at, ana), at = to(w); x->SetWorldPosition(p.at + ana * (at - w));
                if (auto* source = x->WholeSource(); source && std::fabs(ana.w) > 0.5f) {
                    if (std::find(done.begin(), done.end(), source) != done.end()) continue; done.push_back(source); float low = to(p.from) + full - at, high = to(p.to) - full - at; if (low > high) low = high = (low + high) / 2;
                    auto* s = scene.Find(source->id); s->wholeFrom = std::min(low / ana.w, high / ana.w); s->wholeTo = std::max(low / ana.w, high / ana.w);
                } else if (p.part[k] > 1e-6f) { Vec4 s = p.scale; if (lockScale) s = s * f; else { const float rest = full - p.part[k]; s[k] *= std::max((full * f - rest) / p.part[k], 0.01f / std::max(std::fabs(s[k]), 0.01f)); } x->transform.scale = s; }
            }
        }
    } else if (o) {
        r.moved = true; Changed(); const float end = round(r.start[r.side > 0] + (mouse.x - r.from) / unit), by = end - r.start[r.side > 0];
        if (auto* source = o->WholeSource(); source && std::fabs(ana.w) > 0.5f) {
            auto* s = scene.Find(source->id);       // it has the same size all along, so this changes where it is seen
            const bool upper = (r.side > 0) == (ana.w > 0); if (upper) s->wholeTo = std::max(r.start[3] + by / ana.w, r.start[2]); else s->wholeFrom = std::min(r.start[2] + by / ana.w, r.start[3]);
            if (io.KeyAlt) { if (upper) s->wholeFrom = std::min(r.start[2] - by / ana.w, r.start[3]); else s->wholeTo = std::max(r.start[3] - by / ana.w, r.start[2]); }
        } else {
            int k = 0; float full = 0; for (int i = 0; i < 4; i++) { full += r.part[i]; if (r.part[i] > r.part[k]) k = i; }
            if (r.part[k] > 1e-6f) {        // the other end stays, or the middle with Alt
                const float half = std::max(full + (io.KeyAlt ? 1 : 0.5f) * by * r.side, 0.0f), least = 0.01f; Vec4 s = r.scale; float now = 0;
                if (lockScale) { const float f = std::max(half / full, least); s = r.scale * f; now = full * f; }
                else { const float rest = full - r.part[k], f = std::max((half - rest) / r.part[k], least / std::max(std::fabs(r.scale[k]), least)); s[k] = r.scale[k] * f; now = rest + r.part[k] * f; }
                o->transform.scale = s; o->SetWorldPosition(io.KeyAlt ? r.at : r.at + ana * ((now - full) * r.side));
            }
        }
    }
    if (active && r.drag == 2 && !r.side && r.grabbed && (r.moved || std::fabs(mouse.x - r.from) > 3)) {
        r.moved = true; float by = (mouse.x - r.from) / unit;
        if (snapping != io.KeyCtrl && snap > 0 && !r.grabs.empty()) { const float w = Dot(r.grabs[0].second, ana); by = std::round((w + by) / snap) * snap - w; }       // to a round place, not by a round distance
        for (auto& [id, at] : r.grabs) if (auto* o = scene.Find(id)) { const Vec4 to = at + ana * by; if (Length(to - o->WorldPosition()) > 1e-5f) { o->SetWorldPosition(to); Changed(); } }
    }
    if (!active && r.drag) { if (r.drag == 2 && !r.moved && !io.KeyCtrl && !io.KeyShift && r.grabbed && hot) { only(*hot); r.shown = selection.back(); } if (r.drag == 2 && !r.grabbed) for (auto& b : all) if (b.id == r.dropped) { drop(b); r.shown = selection.empty() ? 0 : selection.back(); } if (r.moved) r.shown = 0; r.drag = 0; }
    if (hovered && io.MouseWheel != 0) { if (io.KeyShift) r.scroll = std::clamp(r.scroll - io.MouseWheel * row, 0.0f, most); else r.range = std::clamp(r.range * std::pow(0.85f, io.MouseWheel), 1.0f, 200.0f); }
    if (hot && !side) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); else if (hot || (hovered && mouse.y < body.y) || r.drag) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);

    // The scale, and its lines behind the bars.
    dl->PushClipRect(pos, pos + size, true); dl->AddRectFilled(pos, pos + ImVec2(size.x, head), IM_COL32(40, 42, 54, 255));
    const float step = r.range > 60 ? 20.0f : r.range > 25 ? 10.0f : r.range > 8 ? 2.0f : r.range > 3 ? 1.0f : 0.5f;
    for (float w = std::ceil(-r.range / step) * step; w <= r.range + 1e-3f; w += step / 2) {
        const bool main = std::fabs(std::remainder(w, step)) < step * 0.1f; const float x = X(w); dl->AddLine({ x, body.y - (main ? 6.0f : 3.0f) }, { x, body.y }, IM_COL32(190, 190, 205, 255)); if (!main) continue;
        dl->AddLine({ x, body.y }, { x, pos.y + size.y }, std::fabs(w) < 1e-3f ? IM_COL32(255, 255, 255, 70) : IM_COL32(255, 255, 255, 24)); char t[16]; snprintf(t, sizeof t, "%g", std::fabs(w) < 1e-3f ? 0.0f : w); const ImVec2 ts = ImGui::CalcTextSize(t); dl->AddText({ x - ts.x / 2, pos.y + 1 }, IM_COL32(222, 224, 235, 255), t);
    }
    // Bright: in the slice that is visible now.
    dl->PushClipRect(body, body + ImVec2(width, bodyH), true);
    for (auto& b : all) {
        const float y = Y(b); if (y > body.y + bodyH || y + row < body.y) continue; bool in = b.kids.empty() && b.from <= here && b.to >= here; for (auto& k : b.kids) in |= k.from <= here && k.to >= here; const bool sel = any(b); const float x0 = X(b.from), x1 = Right(b); const ImVec2 p0(x0, y), p1(x1, y + row - 2);
        ImVec4 k = ImGui::ColorConvertU32ToFloat4(b.color); const float dim = in || sel || hot == &b ? 0.95f : 0.45f; const ImVec4 back(0.086f, 0.094f, 0.118f, 1); k = { back.x + (k.x - back.x) * dim, back.y + (k.y - back.y) * dim, back.z + (k.z - back.z) * dim, 1 };
        if (!b.kids.empty()) for (int i = 1; i <= 2; i++) dl->AddRectFilled(p0 + ImVec2(i * 1.5f, i * 1.5f), p1 + ImVec2(i * 1.5f, i * 1.0f), i == 1 ? IM_COL32(200, 202, 215, 110) : IM_COL32(200, 202, 215, 60), 3);      // looks like a pile
        dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(k), 3); if (sel || hot == &b) dl->AddRect(p0, p1, sel ? kHot : IM_COL32_WHITE, 3, 2);
        if (hot == &b && side) { const float x = side < 0 ? x0 : x1; dl->AddRectFilled({ x - 3, y - 1 }, { x + 3, y + row - 1 }, IM_COL32_WHITE, 2); dl->AddRect({ x - 3, y - 1 }, { x + 3, y + row - 1 }, IM_COL32(0, 0, 0, 200), 2); }
        if (Beside(b)) { dl->AddText({ x1 + 5, y + (row - 2 - em) / 2 }, sel ? kHot : in || hot == &b ? IM_COL32(222, 224, 235, 255) : IM_COL32(150, 152, 165, 255), b.name.c_str()); continue; }
        const float left = std::max(x0, body.x) + 4, right = std::min(x1, body.x + width) - 3; if (right - left < em * 1.5f) continue;
        dl->PushClipRect({ left, y }, { right, y + row }, true); const bool light = 0.3f * k.x + 0.59f * k.y + 0.11f * k.z > 0.5f; dl->AddText({ left, y + (row - 2 - em) / 2 }, light ? IM_COL32(15, 16, 20, 255) : IM_COL32(240, 240, 246, 255), b.name.c_str()); dl->PopClipRect();
    }
    if (limits) for (int i = 0; i < 2; i++) {
        const float x = X(*limit[i] * ana.w); const bool left = (i == 0) == (ana.w > 0); dl->AddRectFilled({ left ? body.x : std::max(x, body.x), body.y }, { left ? std::min(x, body.x + width) : body.x + width, body.y + bodyH }, IM_COL32(200, 60, 50, 46));
    }
    dl->PopClipRect();
    if (limits) for (int i = 0; i < 2; i++) { const float x = X(*limit[i] * ana.w); const ImU32 k = edgeOf == i ? kHot : IM_COL32(235, 95, 80, 255); dl->AddLine({ x, body.y - 4 }, { x, pos.y + size.y }, k, 2); dl->AddRectFilled({ x - 4, body.y - 12 }, { x + 4, body.y }, k, 2); }
    { const float x = std::clamp(X(here), pos.x + 1, pos.x + width - 1); char t[32]; snprintf(t, sizeof t, "W %.2f", std::fabs(here) < 0.005f ? 0.0f : here); const ImVec2 ts = ImGui::CalcTextSize(t); const float half = ts.x / 2 + 6, c = std::clamp(x, pos.x + half, std::max(pos.x + half, pos.x + width - half));
      dl->AddLine({ x, body.y - 2 }, { x, pos.y + size.y }, IM_COL32(0, 0, 0, 150), 5); dl->AddLine({ x, body.y - 2 }, { x, pos.y + size.y }, kAxis[3], 3); dl->AddRectFilled({ c - half, pos.y + 1 }, { c + half, body.y - 5 }, kAxis[3], 4); dl->AddTriangleFilled({ x - 6, body.y - 5 }, { x + 6, body.y - 5 }, { x, body.y + 2 }, kAxis[3]); dl->AddText({ c - ts.x / 2, pos.y + (head - 4 - ts.y) / 2 }, IM_COL32(20, 12, 28, 255), t); }
    dl->PopClipRect();
    if (ImGui::IsPopupOpen("wmenu")) {}
    else if (edgeOf >= 0) ImGui::SetTooltip("%s W of the scene: %.2f\nPlayers and bodies stop here. Drag to change it", edgeOf ? "Highest" : "Lowest", *limit[edgeOf]);
    else if (hot && !hot->kids.empty()) {
        if (r.drag) ImGui::SetTooltip("%s  from %.2f to %.2f", hot->name.c_str(), hot->from, hot->to);
        else if (explain) { std::string names; for (size_t i = 0; i < hot->kids.size() && i < 8; i++) names += (i ? ", " : "") + hot->kids[i].name; if (hot->kids.size() > 8) names += ", ..."; ImGui::SetTooltip("%d objects in one lane: %s\nReaches from %.2f to %.2f\nDrag to move all of them along W, an end to resize all. Right-click to split", (int)hot->kids.size(), names.c_str(), hot->from, hot->to); }
    }
    else if (hot) { if (auto* o = scene.Find(hot->id)) { const float w = Dot(o->WorldPosition(), ana); if (r.drag && side) ImGui::SetTooltip("%s  from %.2f to %.2f", o->name.c_str(), hot->from, hot->to); else if (r.drag) ImGui::SetTooltip("%s  W %.2f", o->name.c_str(), w); else if (explain) ImGui::SetTooltip("%s\nW %.2f, reaches from %.2f to %.2f\n%s", o->name.c_str(), w, hot->from, hot->to, !side ? "Drag to move it along W, drag an end to resize it" : o->WholeSource() && std::fabs(ana.w) > 0.5f ? "Drag to change where it is seen whole. Alt: both ends" : lockScale ? "Drag to resize it on all axes. Alt: both ends" : "Drag to resize it. Alt: both ends"); } }
    else if (explain && !r.drag) ImGui::SetTooltip("Drag here to move the visible slice along W, drag a bar to move its object, an end to resize it.\nBright bars are in the slice. Scroll to zoom%s.", most > 0 ? ", Shift+scroll for more bars" : "");
}

void Editor::Icons(const Camera4& cam, ImVec2 pos, ImVec2 size) {
    Projector pr(cam, pos, size); ImDrawList* dl = ImGui::GetWindowDrawList();
    for (auto& b : UI::Boards(scene, cam)) {        // frames of what is selected: a canvas, or something on it
        auto frame = [&](const UIRect& q, ImU32 color) { ImVec2 at[4]; const float x[2] = { q.x / b.width * 2 - 1, (q.x + q.w) / b.width * 2 - 1 }, y[2] = { 1 - q.y / b.height * 2, 1 - (q.y + q.h) / b.height * 2 }; for (int i = 0; i < 4; i++) { Vec4 v = cam.ToView(b.center + b.right * x[i == 1 || i == 2] + b.up * y[i / 2]); if (!pr.View(v, at[i])) return; } dl->AddPolyline(at, 4, color, 2.0f, ImDrawFlags_Closed); };
        if (IsSelected(b.object->id)) frame({ 0, 0, b.width, b.height }, kHot); for (auto& p : b.items) if (IsSelected(p.element->owner->id)) frame(p.rect, IM_COL32(120, 200, 255, 255));
    }
    scene.ForEach([&](GameObject& o) {
        const char* icon = o.Get<Light>() ? ICON_LIGHT : o.Get<Camera>() ? ICON_CAMERA : o.Get<ParticleSystem>() && !o.Get<MeshRenderer>() ? ICON_PARTICLES : o.Get<AudioSource>() && !o.Get<MeshRenderer>() ? ICON_SOUND : o.Get<StartSpot>() ? ICON_FLAG : nullptr;
        if (!icon || !o.IsActiveInHierarchy()) return;
        Vec4 v = cam.ToView(o.WorldPosition() + Vec4(0, 0, 0, o.WholeShift(cam.pos.w))); ImVec2 p; float a = 1 - std::fabs(v.w) / 3;
        if (a <= 0 || !pr.View(v, p)) return;
        ImVec2 ts = ImGui::CalcTextSize(icon); int al = (int)(a * 255); const ImU32 color = IsSelected(o.id) ? kHot : IM_COL32(255, 245, 210, al);
        if (o.Get<StartSpot>()) {               // where the player will look
            const Vec4 at = o.WorldPosition() + Vec4(0, 0, 0, o.WholeShift(cam.pos.w)), to = at + o.WorldRotation().Col(2) * 1.2f, side = o.WorldRotation().Col(0) * 0.15f, back = o.WorldRotation().Col(2) * 0.3f; ImVec2 q, l, r;
            if (pr.View(cam.ToView(to), q) && pr.View(cam.ToView(to - back - side), l) && pr.View(cam.ToView(to - back + side), r)) { dl->AddLine(p, q, IM_COL32(0, 0, 0, al * 2 / 3), 4); dl->AddLine(p, q, color, 2); dl->AddLine(l, q, color, 2); dl->AddLine(r, q, color, 2); }
        }
        p = p - ts * 0.5f;
        dl->AddText(p + ImVec2(1, 1), IM_COL32(0, 0, 0, al), icon);
        dl->AddText(p, color, icon);
    });
}

// The bones of the selected model, once one of them was clicked in the Hierarchy.
void Editor::DrawBones(const Camera4& cam, ImVec2 pos, ImVec2 size) {
    GameObject* o = selection.size() == 1 ? scene.Find(selection[0]) : nullptr; if (!o || SelectedBone(o->id) < 0) return; const Model* m = BonesOf(*o); if (!m) return;
    const auto at = BonePlaces(*o); const Vec4 seen(0, 0, 0, o->WholeShift(cam.pos.w)); Projector pr(cam, pos, size); ImDrawList* dl = ImGui::GetWindowDrawList();
    for (size_t i = 0; i < at.size() && i < m->skeleton.bones.size(); i++) {
        ImVec2 a, b; if (!pr.View(cam.ToView(at[i].t + seen), a)) continue; const int up = m->skeleton.bones[i].parent; const bool hot = (int)i == boneIndex;
        if (up >= 0 && pr.View(cam.ToView(at[up].t + seen), b)) { dl->AddLine(a, b, IM_COL32(0, 0, 0, 160), 4); dl->AddLine(a, b, IM_COL32(190, 205, 255, 230), 2); } dl->AddCircleFilled(a, hot ? 6.0f : 3.0f, hot ? kHot : IM_COL32(190, 205, 255, 230));
        if (hot) { const ImVec2 n = ImGui::CalcTextSize(m->skeleton.bones[i].name.c_str()), t = a + ImVec2(-14 - n.x, -n.y / 2); dl->AddRectFilled(t - ImVec2(5, 2), t + n + ImVec2(5, 2), IM_COL32(20, 22, 30, 215), 4); dl->AddText(t, IM_COL32_WHITE, m->skeleton.bones[i].name.c_str()); }
    }
}

// What the joints of the selected objects hold, and the way that a Navigator takes.
void Editor::DrawLinks(const Camera4& cam, ImVec2 pos, ImVec2 size) {
    Projector pr(cam, pos, size); ImDrawList* dl = ImGui::GetWindowDrawList(); auto line = [&](const Vec4& a, const Vec4& b, ImU32 c) { ImVec2 p, q; if (pr.View(cam.ToView(a), p) && pr.View(cam.ToView(b), q)) { dl->AddLine(p, q, IM_COL32(0, 0, 0, 150), 4); dl->AddLine(p, q, c, 2); } }; auto dot = [&](const Vec4& a, ImU32 c) { ImVec2 p; if (pr.View(cam.ToView(a), p)) { dl->AddCircleFilled(p, 6, IM_COL32(0, 0, 0, 150)); dl->AddCircleFilled(p, 4, c); } };
    const ImU32 joint = IM_COL32(120, 230, 150, 255), way = IM_COL32(255, 200, 90, 255);
    for (uint64_t id : selection) if (auto* o = scene.Find(id)) for (auto& c : o->components) {
        if (auto* e = dynamic_cast<EndlessSpace*>(c.get())) {       // its edges
            const Vec4 m = o->WorldPosition(), h = e->size * 0.5f; auto at = [&](int k) { return m + Vec4(k & 1 ? h.x : -h.x, k & 2 ? h.y : -h.y, k & 4 ? h.z : -h.z, cam.pos.w - m.w); };
            for (int k = 0; k < 8; k++) for (int b : { 1, 2, 4 }) if (!(k & b) && e->size[b == 4 ? 2 : b - 1] > 0) { const Vec4 p = at(k), q = at(k | b); for (int i = 0; i < 12; i++) line(Lerp(p, q, i / 12.0f), Lerp(p, q, (i + 1) / 12.0f), way); }
            continue;
        }
        if (auto* j = dynamic_cast<Joint*>(c.get())) { Vec4 a, b; if (!j->Ends(scene, a, b)) continue; const GameObject* g = scene.FindNear(*o, j->to); line(o->WorldPosition(), b, joint); if (j->kind == Joint::Rope || j->kind == Joint::Spring) line(b, a, joint); else if (g) line(a, g->WorldPosition(), joint); dot(a, joint); dot(b, joint); }
        else if (auto* n = dynamic_cast<Navigator*>(c.get())) { auto& p = n->Way().points; for (size_t i = 1; i < p.size(); i++) line(p[i - 1], p[i], way); for (auto& x : p) dot(x, way); }
    }
}

void Editor::ScenePanel(float dt) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    bool open = ImGui::Begin("Scene", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (!open) { EndDrop(); ImGui::End(); if (flying) { flying = false; Input::CaptureMouse(false); } return; }

    float em = ImGui::GetFontSize();
    ImGui::SetCursorPos(ImGui::GetCursorPos() + ImVec2(em * 0.4f, em * 0.25f));
    if (InPrefab()) { PrefabBar(true); ImGui::SetCursorPosX(ImGui::GetCursorPosX() + em * 0.4f); }
    ImGui::SetNextItemWidth(em * 8);
    int mode = (int)viewMode;
    if (ImGui::Combo("##mode", &mode, "3D Slice\0" "4D Projection\0" "Slice + 4D\0")) viewMode = (ViewMode)mode;
    ImGui::SetItemTooltip("3D Slice: the cross-section you would see standing in 4D space\n4D Projection: whole objects as wireframes, W shown as perspective\nSlice + 4D: both");
    ImGui::SameLine(); ImGui::Checkbox("Grid", &showGrid);
    ImGui::SameLine(); ImGui::Checkbox("Ghosts", &showGhosts); ImGui::SetItemTooltip("Outline objects outside the slice: blue towards -W (kata), orange towards +W (ana)");
    ImGui::SameLine(); ImGui::Checkbox("Shadows", &showShadows);
    ImGui::SameLine(); ImGui::Checkbox("Effects", &showEffects); ImGui::SetItemTooltip("Show fullscreen shaders in this view too");
    ImGui::SameLine(); ImGui::Checkbox("Gizmos", &showGizmos); ImGui::SetItemTooltip("Show the lines that scripts draw with Gizmos, here and in the Game view, and the colliders of the selected objects. Finished games never show them.");
    ImGui::SameLine(); ImGui::Checkbox("Colliders", &showColliders); ImGui::SetItemTooltip("Show the outlines of all colliders, here and in the Game view: green, or orange for triggers. You see where they are in the slice. A terrain collider is the ground itself and has no outline.");
    ImGui::SameLine(); ImGui::SetNextItemWidth(em * 6); ImGui::DragFloat("##speed", &camSpeed, 0.1f, 0.1f, 200, "Speed %.1f");
    ImGui::SameLine();
    if (ImGui::Button("Reset W view")) { camHeading = Mat4(); camPitch = -15; camPos.w = 0; }
    ImGui::SetItemTooltip("Turn the camera back to the ordinary XYZ slice at W = 0");
    if (tool == Tool::Sculpt) SculptBar();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + em * 0.1f);

    ImVec2 pos = ImGui::GetCursorScreenPos(), avail = ImGui::GetContentRegionAvail(); float ruler = std::min(em * (wruler.height > 0 ? wruler.height : 8.2f), std::max(avail.y * 0.6f, em * 3));
    ImVec2 size(std::max(avail.x, 32.0f), std::max(avail.y - ruler, 32.0f));
    ImGui::InvisibleButton("view", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    bool hovered = ImGui::IsItemHovered();
    if (ImGui::BeginDragDropTarget()) {
        DropObjects(pos, size);
        for (const char* kind : { "MATERIAL", "TEXTURE" }) if (auto* p = ImGui::AcceptDragDropPayload(kind))
            if (auto* o = scene.Find(ObjectAt(SceneCamera(), pos, size, false))) { if (kind[0] == 'M') SetMaterial(*o, (const char*)p->Data); else SetTexture(*o, (const char*)p->Data); Select(o->id); }
        ImGui::EndDragDropTarget();
    }
    EndDrop();

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) { flying = true; ImGui::SetWindowFocus(); Input::CaptureMouse(true); }
    if (flying && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) { flying = false; Input::CaptureMouse(false); }
    if (flying) { ImGui::SetMouseCursor(ImGuiMouseCursor_None); FlyCamera(dt); }
    ArrowCamera(dt);
    Camera4 cam = SceneCamera(); ImGuiIO& io = ImGui::GetIO();
    if (hovered && ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0)) camPos += cam.basis.Col(0) * (-io.MouseDelta.x * 0.015f) + cam.basis.Col(1) * (io.MouseDelta.y * 0.015f);
    if (hovered && io.MouseWheel != 0) {
        if (flying) camSpeed = std::clamp(camSpeed * std::pow(1.15f, io.MouseWheel), 0.1f, 200.0f);
        else if (tool == Tool::Sculpt && io.KeyCtrl) sculpt.brush.size = std::clamp(sculpt.brush.size * std::pow(1.15f, io.MouseWheel), 0.1f, 500.0f);
        else camPos += cam.basis.Col(io.KeyShift ? 3 : 2) * (io.MouseWheel * (io.KeyShift ? 0.25f : 1.0f));
    }
    cam = SceneCamera();

    RenderOptions opt; opt.mode = viewMode; opt.grid = showGrid; opt.shadows = showShadows; opt.time = ShaderTime(); opt.applyEffects = showEffects; opt.selected = selection; opt.lamp = InPrefab();
    opt.ghostOpacity = showGhosts ? 0.4f : 0; opt.ghostRange = 5;
    renderer->Resize(sceneRT, (int)size.x, (int)size.y);
    PrepareBoards(*renderer, scene, cam, (int)size.y); renderer->Render(sceneRT, cam, scene, opt);
    sceneStats = renderer->stats;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddImage((ImTextureID)(intptr_t)sceneRT.srv.Get(), pos, pos + size);
    dl->PushClipRect(pos, pos + size, true);
    Icons(cam, pos, size);
    bool wasActive = gizmoActive >= 0;
    DrawColliders(scene, cam, pos, size, true); DrawGizmos(scene, cam, pos, size); Gizmo(cam, pos, size, hovered); DrawBones(cam, pos, size); DrawLinks(cam, pos, size);
    AxisWidget(cam, pos + ImVec2(size.x - em * 4, em * 4), em * 2.3f);
    const bool shaping = Sculpt(cam, pos, size, hovered, dt);
    if (!shaping && hovered && !wasActive && gizmoHot < 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) Pick(cam, pos, size);

    std::string hint = drop.id ? "Let go to place it here   Ctrl switches snapping" : flying ? Input::Label(Key::W) + Input::Label(Key::A) + Input::Label(Key::S) + Input::Label(Key::D) + " fly  " + Input::Label(Key::Q) + "/" + Input::Label(Key::E) +
        " down/up  " + Input::Label(Key::Z) + "/" + Input::Label(Key::C) + " kata/ana (W)  Alt+mouse turn into W  Shift faster" : tool == Tool::Sculpt ? "Hold the left mouse button to shape the ground   Shift lowers   Ctrl smooths   Ctrl+wheel brush size   Shift+wheel along W" : "Arrows move   Page Up/Down up/down   Ctrl+Up/Down along W   Hold right mouse to fly";
    dl->AddText(pos + ImVec2(em * 0.6f + 1, size.y - em * 1.5f + 1), IM_COL32(0, 0, 0, 170), hint.c_str());
    dl->AddText(pos + ImVec2(em * 0.6f, size.y - em * 1.5f), IM_COL32(255, 255, 255, 200), hint.c_str());

    GameObject* sel = Primary();
    if (Camera* c = sel ? sel->Get<Camera>() : nullptr) {   // what the selected camera sees
        ImVec2 is(std::floor(size.x * 0.28f), std::floor(size.x * 0.28f * 9 / 16)), ip = pos + size - is - ImVec2(em, em);
        renderer->Resize(insetRT, (int)is.x, (int)is.y);
        RenderOptions io2; io2.ghostOpacity = c->ghostOpacity; io2.ghostRange = c->ghostRange; io2.time = ShaderTime();
        renderer->Render(insetRT, c->View(), scene, io2);
        dl->AddImage((ImTextureID)(intptr_t)insetRT.srv.Get(), ip, ip + is); dl->AddRect(ip, ip + is, IM_COL32(20, 22, 28, 255), 0, 2);
        dl->AddText(ip + ImVec2(6, 3), IM_COL32_WHITE, sel->name.c_str());
    }
    dl->PopClipRect();
    WRuler(pos + ImVec2(0, size.y), ImVec2(size.x, ruler));
    ImGui::End();
}

// The view of one of several players.
void Editor::GameView4(int i, ImVec2 pos, ImVec2 size) {
    Scene& s = PlayerScene(i); auto* dl = ImGui::GetWindowDrawList(); ImGui::SetCursorScreenPos(pos); ImGui::PushID(i); ImGui::SetNextItemAllowOverlap(); ImGui::InvisibleButton("view", size); const bool clicked = ImGui::IsItemClicked(), focus = i == testFocus; ImGui::PopID(); const float em = ImGui::GetFontSize(); RenderTarget& rt = i ? guests[i - 1]->view : gameRT;
    dl->PushClipRect(pos, pos + size, true); if (DrawGame(rt, s, (int)size.x, (int)size.y)) dl->AddImage((ImTextureID)(intptr_t)rt.srv.Get(), pos, pos + size); else dl->AddText(pos + size * 0.5f - ImVec2(60, 0), IM_COL32(200, 200, 200, 255), s.net && s.net->state == NetSession::Joining ? "Joining..." : "No active Camera");
    if (play == Play::Playing) {
        if (testControl && focus) s.gameInput = true;
        if (clicked && !s.gameInput) { PlayerScene(testFocus).gameInput = false; testFocus = i; s.gameInput = true; Input::CaptureMouse(true); }
        if (focus && s.gameInput && !testControl && (ImGui::IsKeyPressed(ImGuiKey_Escape) || !Input::MouseCaptured())) { s.gameInput = false; Input::CaptureMouse(false); }
        if (focus && s.gameInput) ImGui::SetMouseCursor(ImGuiMouseCursor_None);
    }
    if (auto* c = FindGameCamera(s)) { DrawColliders(s, c->View(), pos, size, false); DrawGizmos(s, c->View(), pos, size); } DrawHud(*renderer, dl, pos, size, s, s.gameInput); const int id = s.net ? s.net->me : 0; const Vec4 c = Net::ColorOf(id ? id : i + 1); const ImU32 color = ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, 1));
    const std::string text = "Player " + std::to_string(id ? id : i + 1) + (i ? "" : " (host)") + (s.net && s.net->state == NetSession::Ended ? "  not connected" : s.gameInput ? "  Esc releases the mouse" : "  Click to control"); const ImVec2 at = pos + ImVec2(em, size.y - em * 1.8f), n = ImGui::CalcTextSize(text.c_str());
    dl->AddRectFilled(at - ImVec2(6, 2), at + n + ImVec2(6, 3), IM_COL32(0, 0, 0, 130), 4); dl->AddText(at, color, text.c_str()); if (i == testFocus) dl->AddRect(pos, pos + size, color, 0.0f, 2.0f); dl->PopClipRect();
}

void Editor::GamePanel() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    bool open = ImGui::Begin("Game", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (!open) { for (auto& g : guests) g->scene.gameInput = false; scene.gameInput = VR::IsActive() && VR::Get().focused && play == Play::Playing; ImGui::End(); return; }
    ImVec2 pos = ImGui::GetCursorScreenPos(), size = ImGui::GetContentRegionAvail(); size = { std::max(size.x, 32.0f), std::max(size.y, 32.0f) };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (!guests.empty() && !VR::IsActive()) {
        const int n = (int)guests.size() + 1, columns = n > 2 || size.x > size.y * 1.1f ? 2 : 1, rows = (n + columns - 1) / columns; const float gap = 4; const ImVec2 each((size.x - gap * (columns - 1)) / columns, (size.y - gap * (rows - 1)) / rows);
        for (int i = 0; i < n; i++) GameView4(i, pos + ImVec2((i % columns) * (each.x + gap), (i / columns) * (each.y + gap)), each); StatsOverlay(pos, size); ImGui::End(); return;
    }
    ImGui::SetNextItemAllowOverlap(); ImGui::InvisibleButton("game", size);
    const bool vr = play != Play::Stopped && VR::IsActive();
    if (vr) MirrorVR(dl, pos, size);
    else if (DrawGame(gameRT, scene, (int)size.x, (int)size.y)) dl->AddImage((ImTextureID)(intptr_t)gameRT.srv.Get(), pos, pos + size);
    else if (InPrefab()) { RenderOptions o; o.lamp = true; o.time = ShaderTime(); renderer->Resize(gameRT, (int)size.x, (int)size.y); renderer->Render(gameRT, SceneCamera(), scene, o); dl->AddImage((ImTextureID)(intptr_t)gameRT.srv.Get(), pos, pos + size); }      // a prefab rarely has a camera: seen from the Scene view
    else dl->AddText(pos + size * 0.5f - ImVec2(120, 0), IM_COL32(200, 200, 200, 255), "No active Camera in the scene");

    if (auto* c = vr ? nullptr : FindGameCamera(scene)) { DrawColliders(scene, c->View(), pos, size, false); DrawGizmos(scene, c->View(), pos, size); }
    if (play == Play::Stopped) PlaceUI(pos, size, ImGui::IsItemHovered());
    if (vr) scene.gameInput = play == Play::Playing && VR::Get().focused;
    else if (play == Play::Playing) {
        if (testControl) scene.gameInput = true;
        if (!vrProblem.empty()) dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), pos + ImVec2(ImGui::GetFontSize(), size.y - ImGui::GetFontSize() * 4), IM_COL32(255, 190, 120, 255), ("VR could not start: " + vrProblem).c_str(), nullptr, std::max(size.x - 40, 50.0f));
        if (ImGui::IsItemClicked() && !scene.gameInput) { scene.gameInput = true; Input::CaptureMouse(true); }
        if (scene.gameInput && !testControl && (ImGui::IsKeyPressed(ImGuiKey_Escape) || !Input::MouseCaptured())) { scene.gameInput = false; Input::CaptureMouse(false); }
        if (scene.gameInput) ImGui::SetMouseCursor(ImGuiMouseCursor_None);
        DrawHud(*renderer, dl, pos, size, scene, scene.gameInput);
        const char* t = scene.gameInput ? "Esc releases the mouse" : "Click to control the game";
        dl->AddText(pos + ImVec2(size.x - ImGui::CalcTextSize(t).x - ImGui::GetFontSize(), size.y - ImGui::GetFontSize() * 1.6f), IM_COL32(255, 255, 255, 190), t);
    }
    StatsOverlay(pos, size); ImGui::End();
}

bool Editor::DrawGame(RenderTarget& t, Scene& s, int w, int h) {
    FrameTimes::Measure m(FrameTimes::Drawing); FrameTimes::MeasureGame g; if (!RenderGame(*renderer, t, s, w, h)) return false; gameStats.drawn += renderer->stats.drawn; gameStats.culled += renderer->stats.culled; gameStats.hidden += renderer->stats.hidden; gameStats.tetrahedra += renderer->stats.tetrahedra; return true;
}
// Frame rate and where the time goes, in the corner of the Game view.
void Editor::StatsOverlay(ImVec2 pos, ImVec2 size) {
    const float em = ImGui::GetFontSize(), line = std::floor(em * 1.3f); auto* dl = ImGui::GetWindowDrawList(); bool control = false; for (int i = 0; i <= (int)guests.size(); i++) control |= PlayerScene(i).gameInput; const RenderStats drawn = gameStats; gameStats = {};
    const ImVec2 button(em * 3.6f, line + 4), at(pos.x + size.x - button.x - em * 0.6f, pos.y + em * 0.6f); if (size.x < em * 18 || size.y < em * 6) return;
    if (!control) {         // while the game has the mouse there is nothing to click
        ImGui::SetCursorScreenPos(at); if (ImGui::InvisibleButton("##stats", button)) { showStats = !showStats; std::error_code ec; if (showStats) std::filesystem::remove(std::filesystem::u8path(home + "/hide_stats"), ec); else WriteTextFile(home + "/hide_stats", "The Stats in the Game view are hidden.\n"); }
        const bool hot = ImGui::IsItemHovered(); ImGui::SetItemTooltip(showStats ? "Hide the frame rate and times" : "Show the frame rate and times"); dl->AddRectFilled(at, at + button, hot ? IM_COL32(110, 85, 180, 230) : IM_COL32(0, 0, 0, 150), 4); const ImVec2 n = ImGui::CalcTextSize("Stats"); dl->AddText(at + (button - n) * 0.5f, IM_COL32(255, 255, 255, 230), "Stats");
    }
    const auto& t = FrameTimes::Last(); if (!showStats || !t.known) return;
    struct Row { const char* name; std::string value; bool part; }; std::vector<Row> rows; auto ms = [](float v) { char b[32]; snprintf(b, sizeof b, "%.2f ms", v); return std::string(b); }; auto count = [](long long n) { std::string s = std::to_string(n); for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert(i, " "); return s; };
    char fps[32]; snprintf(fps, sizeof fps, "%.0f", t.Fps()); rows = { { "FPS", fps, false }, { "Frame", ms(t.frame), false }, { "Slowest", ms(t.slowest), false }, { "CPU", ms(t.cpu), false } };
    float game = 0; for (float p : t.part) game += p; if (play != Play::Stopped) { rows.push_back({ "Scripts, animation", ms(t.part[FrameTimes::Logic]), true }); rows.push_back({ "Physics", ms(t.part[FrameTimes::Physics]), true }); } rows.push_back({ "Drawing the game", ms(t.part[FrameTimes::Drawing]), true }); rows.push_back({ "Editor", ms(std::max(t.cpu - game, 0.0f)), true });
    rows.push_back({ "GPU", t.gpuKnown ? ms(t.gpu) : "not known", false }); if (t.gpuKnown) { rows.push_back({ "Game", ms(t.gpuGame), true }); rows.push_back({ "Editor", ms(std::max(t.gpu - t.gpuGame, 0.0f)), true }); }
    rows.push_back({ "Objects drawn", count(drawn.drawn), false }); if (drawn.hidden) rows.push_back({ "Behind others", count(drawn.hidden), true }); rows.push_back({ "Tetrahedra", count(drawn.tetrahedra), false }); if (play != Play::Stopped) { long long bodies = physics.bodyCount, contacts = physics.contactCount; for (auto& g : guests) { bodies += g->physics.bodyCount; contacts += g->physics.contactCount; } rows.push_back({ "Bodies", count(bodies), false }); rows.push_back({ "Contacts", count(contacts), false }); }
    const float width = em * 15; const ImVec2 box(pos.x + size.x - width - em * 0.6f, at.y + button.y + 4), end(box.x + width, box.y + rows.size() * line + em * 0.6f); dl->PushClipRect(pos, pos + size, true); dl->AddRectFilled(box, end, IM_COL32(0, 0, 0, 165), 4); float y = box.y + em * 0.3f;
    for (auto& r : rows) { const ImU32 c = r.part ? IM_COL32(185, 190, 205, 255) : IM_COL32(255, 255, 255, 255); dl->AddText(ImVec2(box.x + em * (r.part ? 1.4f : 0.6f), y), c, r.name); dl->AddText(ImVec2(end.x - em * 0.6f - ImGui::CalcTextSize(r.value.c_str()).x, y), c, r.value.c_str()); y += line; } dl->PopClipRect();
}

void Editor::PreviewPanel(float dt) {
    if (!ImGui::Begin("4D Preview", nullptr, ImGuiWindowFlags_NoScrollbar)) { ImGui::End(); return; }
    if (PreviewFile(dt)) { ImGui::End(); return; }
    GameObject* o = Primary(); MeshRenderer* m = o ? o->Get<MeshRenderer>() : nullptr;
    static MeshRenderer sample; static GameObject stand; static const char* shapes[] = { "Tesseract", "Hypersphere", "24-Cell", "Duocylinder" };
    bool material = !o && !selectedMaterial.empty();
    if (material) { sample.material = selectedMaterial; sample.mesh = shapes[previewShape]; m = &sample; o = &stand; }
    const Mesh4D* mesh = m ? m->Shape() : nullptr;
    if (!mesh) { ImGui::TextWrapped("Select an object with a mesh to see its complete 4D shape, or click a file in the Project panel."); ImGui::End(); return; }
    float em = ImGui::GetFontSize();
    ImGui::Checkbox("Spin", &previewSpin); ImGui::SameLine(); ImGui::SetNextItemWidth(em * 7);
    ImGui::Combo("##pm", &previewMode, "Slice\0Projection\0Both\0");
    ImGui::SameLine(); if (ImGui::Button("Reset")) previewRot = Mat4();
    if (material) { ImGui::SameLine(); ImGui::SetNextItemWidth(em * 7); ImGui::Combo("##shape", &previewShape, shapes, 4); }
    ImVec2 pos = ImGui::GetCursorScreenPos(), size = ImGui::GetContentRegionAvail(); size = { std::max(size.x, 32.0f), std::max(size.y, 32.0f) };
    ImGui::InvisibleButton("pv", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    ImVec2 d = ImGui::GetIO().MouseDelta;
    if (ImGui::IsItemActive()) {
        bool w = ImGui::IsMouseDown(ImGuiMouseButton_Right);
        previewRot = RotatePlane(w ? XW : XZ, d.x * 0.01f) * RotatePlane(w ? YW : YZ, d.y * 0.01f) * previewRot;
    } else if (previewSpin) previewRot = RotatePlane(XZ, dt * 0.35f) * RotatePlane(XW, dt * 0.5f) * RotatePlane(ZW, dt * 0.2f) * previewRot;
    previewRot = Orthonormalize(previewRot);
    ImGui::SetItemTooltip("Drag: turn in 3D. Right-drag: turn through W.");

    static GameObject lamp; static Light* light = nullptr;
    if (!light) { light = lamp.Add<Light>(); light->intensity = 2; lamp.transform.rotation = RotatePlane(XY, -35 * kDeg) * RotatePlane(YZ, 50 * kDeg); lamp.transform.rotation = RotatePlane(YZ, -90 * kDeg) * lamp.transform.rotation; }
    DrawItem it; it.id = o->id; it.mesh = mesh; it.material = m; it.scale = o->transform.scale;
    float s = std::max({ std::fabs(it.scale.x), std::fabs(it.scale.y), std::fabs(it.scale.z), std::fabs(it.scale.w), 1e-4f }) * mesh->radius;
    it.rotation = previewRot; it.world.m = previewRot * Diagonal(it.scale * (1 / s)); it.worldRadius = 1;
    Camera4 cam; cam.pos = { 0, 0, -4.6f, 0 }; cam.fovY = 38 * kDeg;
    RenderOptions opt; opt.mode = previewMode == 0 ? ViewMode::Slice : previewMode == 1 ? ViewMode::Projection : ViewMode::Both;
    opt.sky = false; opt.shadows = false;
    renderer->Resize(previewRT, (int)size.x, (int)size.y);
    opt.time = ShaderTime();
    renderer->Render(previewRT, cam, { it }, { light }, Environment(), opt);
    ImGui::GetWindowDrawList()->AddImage((ImTextureID)(intptr_t)previewRT.srv.Get(), pos, pos + size);
    ImGui::End();
}
