// The Scene, Game and 4D Preview panels, including the four-axis gizmo.
#include "../engine/Navigation.h"
#include "../engine/VR.h"
#include "../engine/Humanoid.h"
#include "../engine/Input.h"
#include "Editor.h"
#include "Icons.h"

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
    ImVec2 Handle(const Vec4& centreView, ImVec2 centre, const Vec4& dir, float units) const {
        Vec4 d = cam.DirToView(dir) * units; Vec4 v = centreView + Vec4(d.x, d.y, d.z, 0);
        ImVec2 p = centre; View(v, p);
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

void Editor::Focus() {
    GameObject* o = Primary(); if (!o) return;
    float r = 1;
    for (auto& it : Renderer::Collect(scene)) if (it.id == o->id) r = std::min(it.worldRadius, 40.0f);
    camPos = o->World().t - SceneCamera().basis.Col(2) * (r * 2.4f + 1);
}

// The clock for shaders: they stay animated while the game is not running.
float Editor::ShaderTime() const { return play == Play::Stopped ? (float)ImGui::GetTime() : scene.time; }
uint64_t Editor::ObjectAt(const Camera4& cam, ImVec2 pos, ImVec2 size, bool icons) const {
    ImVec2 m = ImGui::GetMousePos(); Projector pr(cam, pos, size);
    Vec4 dir((m.x - pos.x - size.x / 2) / pr.f, -(m.y - pos.y - size.y / 2) / pr.f, 1, 0);
    uint64_t hit = 0; float best = 1e30f;
    if (icons) scene.ForEach([&](GameObject& o) {   // light and camera icons first
        ImVec2 p; Vec4 v = cam.ToView(o.World().t + Vec4(0, 0, 0, o.WholeShift(cam.pos.w)));
        if ((o.Get<Light>() || o.Get<Camera>() || (o.Get<ParticleSystem>() && !o.Get<MeshRenderer>())) && o.ActiveInHierarchy() && std::fabs(v.w) < 3 && pr.View(v, p) && Dot2(p - m, p - m) < 200) hit = o.id;
    });
    struct Hit { float d; uint64_t id; const Surface* look; }; std::vector<Hit> hits;
    if (!hit) for (auto& it : Renderer::Collect(scene, &cam)) {
        Vec4 c = cam.ToView(it.world.t);
        if (!it.mesh || !dynamic_cast<const MeshRenderer*>(it.material) || std::fabs(c.w) > it.worldRadius) continue;      // particles cannot be picked
        float d = RaycastSlice(*it.mesh, Affine4{ Transpose(cam.basis) * it.world.m, c }, dir);
        if (d > 0) hits.push_back({ d, it.id, &it.material->Look() });
    }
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
    if (!o || tool == Tool::Select) { gizmoHot = gizmoActive = -1; return; }
    Projector pr(cam, pos, size);
    Vec4 centre = o->World().t; centre.w += o->WholeShift(cam.pos.w); Vec4 cv = cam.ToView(centre); ImVec2 c;       // the handles are where the object is seen
    if (!pr.View(cv, c) || cv.z < 0.2f) { if (gizmoActive < 0) gizmoHot = -1; return; }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 mouse = ImGui::GetMousePos();
    float scale = ImGui::GetFontSize() / 16, units = 95 * scale * cv.z / pr.f, pick = 9 * scale;
    Mat4 frame = localSpace || tool == Tool::Scale ? o->WorldRotation() : Mat4();
    bool dragging = gizmoActive >= 0;
    int hot = -1; float bestD = pick; ImVec2 hotDir;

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
        ImVec2 dm = mouse - c; bool lit = (dragging ? gizmoActive : gizmoHot) == 4;
        if (Dot2(dm, dm) < 90 * scale * scale) { hot = 4; hotDir = {}; }
        dl->AddRectFilled(c - ImVec2(6, 6) * scale, c + ImVec2(6, 6) * scale, lit ? kHot : IM_COL32(230, 230, 230, 255), 2);
    }
    if (!dragging) gizmoHot = hovered && !flying ? hot : -1;

    if (gizmoHot >= 0 && !dragging && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        gizmoActive = gizmoHot; gizmoMouse = mouse; gizmoDir = hotDir; gizmoUnits = cv.z / pr.f; grabs.clear();
        if (tool == Tool::Rotate) { gizmoA = frame.Col(kPlaneAxes[gizmoHot][0]); gizmoB = frame.Col(kPlaneAxes[gizmoHot][1]); }
        else if (gizmoHot < 4) gizmoA = frame.Col(gizmoHot);
        auto objs = tool == Tool::Move ? SelectedRoots() : std::vector<GameObject*>{ o };
        for (auto* g : objs) grabs.push_back({ g->id, g->World().t, g->WorldRotation(), g->transform.scale });
    }
    if (gizmoActive < 0) return;
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) { gizmoActive = -1; Changed(); return; }

    ImVec2 delta = mouse - gizmoMouse;
    float along = Dot2(gizmoDir, gizmoDir) > 1e-6f ? Dot2(delta, gizmoDir) / Dot2(gizmoDir, gizmoDir) : 0;
    bool doSnap = snapping != ImGui::GetIO().KeyCtrl;
    auto round = [&](float v, float s) { return doSnap && s > 0 ? std::round(v / s) * s : v; };
    char text[96] = "";
    for (auto& g : grabs) {
        GameObject* t = scene.Find(g.id); if (!t) continue;
        if (tool == Tool::Move) {
            Vec4 move = gizmoActive < 4 ? gizmoA * round(along, snap)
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

// Shows where every object lies along the unseen direction. Drag to move the visible slice.
void Editor::WRuler(ImVec2 pos, ImVec2 size) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    Vec4 ana = SceneCamera().basis.Col(3); float here = Dot(camPos, ana);
    static float range = 12;
    ImGui::SetCursorScreenPos(pos); ImGui::InvisibleButton("wruler", size);
    auto X = [&](float w) { return pos.x + size.x * (0.5f + w / (2 * range)); };
    if (ImGui::IsItemActive()) {
        float w = std::clamp(((ImGui::GetMousePos().x - pos.x) / size.x - 0.5f) * 2 * range, -range, range);
        if (ImGui::GetIO().KeyCtrl) w = std::round(w * 2) / 2;
        camPos += ana * (w - here); here = w;
    }
    if (ImGui::IsItemHovered()) {
        float wheel = ImGui::GetIO().MouseWheel; if (wheel != 0) range = std::clamp(range * std::pow(0.85f, wheel), 1.0f, 200.0f);
        if (!ImGui::IsItemActive()) ImGui::SetTooltip("W slice: drag to move the visible 3D slice through the 4th dimension.\nBars show how far each object reaches along W. Scroll to zoom.");
    }
    dl->AddRectFilled(pos, pos + size, IM_COL32(22, 24, 30, 235));
    dl->PushClipRect(pos, pos + size, true);
    float bars = size.y - ImGui::GetFontSize() - 3; int n = 0;
    for (auto& it : Renderer::Collect(scene)) {
        if (!it.mesh || !it.outline || it.mesh->name == "Terrain") continue;
        float e = 0; for (int i = 0; i < 4; i++) e += std::fabs(Dot(it.world.m.Col(i), ana)) * it.mesh->halfExtent[i];
        auto* object = scene.Find(it.id); auto* source = object ? object->WholeSource() : nullptr; const float from = source ? source->wholeFrom * ana.w : 0, to = source ? source->wholeTo * ana.w : 0;
        float w = Dot(it.world.t, ana), y = pos.y + 2 + (n++ % 6) * bars / 6; Vec4 k = it.material->color; bool sel = IsSelected(it.id);
        dl->AddRectFilled({ X(w - e + std::min(from, to)), y }, { std::max(X(w + e + std::max(from, to)), X(w - e + std::min(from, to)) + 2), y + bars / 6 - 1 }, sel ? kHot : ImGui::ColorConvertFloat4ToU32({ k.x, k.y, k.z, 0.6f }), 1);
    }
    float step = range > 60 ? 20.0f : range > 25 ? 10.0f : range > 8 ? 2.0f : range > 3 ? 1.0f : 0.5f;
    for (float w = std::ceil(-range / step) * step; w <= range; w += step) {
        char t[16]; snprintf(t, sizeof t, "%g", w); ImVec2 ts = ImGui::CalcTextSize(t);
        dl->AddLine({ X(w), pos.y + bars }, { X(w), pos.y + bars + 4 }, IM_COL32(150, 150, 160, 160));
        dl->AddText({ X(w) - ts.x / 2, pos.y + size.y - ts.y }, IM_COL32(150, 152, 165, 220), t);
    }
    float x = std::clamp(X(here), pos.x + 1, pos.x + size.x - 1);
    dl->AddLine({ x, pos.y }, { x, pos.y + size.y }, kAxis[3], 2.5f);
    dl->AddTriangleFilled({ x - 6, pos.y }, { x + 6, pos.y }, { x, pos.y + 8 }, kAxis[3]);
    dl->PopClipRect();
}

void Editor::Icons(const Camera4& cam, ImVec2 pos, ImVec2 size) {
    Projector pr(cam, pos, size); ImDrawList* dl = ImGui::GetWindowDrawList();
    scene.ForEach([&](GameObject& o) {
        const char* icon = o.Get<Light>() ? ICON_LIGHT : o.Get<Camera>() ? ICON_CAMERA : o.Get<ParticleSystem>() && !o.Get<MeshRenderer>() ? ICON_PARTICLES : o.Get<AudioSource>() && !o.Get<MeshRenderer>() ? ICON_SOUND : nullptr;
        if (!icon || !o.ActiveInHierarchy()) return;
        Vec4 v = cam.ToView(o.World().t + Vec4(0, 0, 0, o.WholeShift(cam.pos.w))); ImVec2 p; float a = 1 - std::fabs(v.w) / 3;
        if (a <= 0 || !pr.View(v, p)) return;
        ImVec2 ts = ImGui::CalcTextSize(icon); p = p - ts * 0.5f; int al = (int)(a * 255);
        dl->AddText(p + ImVec2(1, 1), IM_COL32(0, 0, 0, al), icon);
        dl->AddText(p, IsSelected(o.id) ? kHot : IM_COL32(255, 245, 210, al), icon);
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
        if (auto* j = dynamic_cast<Joint*>(c.get())) { Vec4 a, b; if (!j->Ends(scene, a, b)) continue; const GameObject* g = scene.FindNear(*o, j->to); line(o->World().t, b, joint); if (j->kind == Joint::Rope || j->kind == Joint::Spring) line(b, a, joint); else if (g) line(a, g->World().t, joint); dot(a, joint); dot(b, joint); }
        else if (auto* n = dynamic_cast<Navigator*>(c.get())) { auto& p = n->Way().points; for (size_t i = 1; i < p.size(); i++) line(p[i - 1], p[i], way); for (auto& x : p) dot(x, way); }
    }
}

void Editor::ScenePanel(float dt) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    bool open = ImGui::Begin("Scene", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (!open) { ImGui::End(); if (flying) { flying = false; Input::CaptureMouse(false); } return; }

    float em = ImGui::GetFontSize();
    ImGui::SetCursorPos(ImGui::GetCursorPos() + ImVec2(em * 0.4f, em * 0.25f));
    ImGui::SetNextItemWidth(em * 8);
    int mode = (int)viewMode;
    if (ImGui::Combo("##mode", &mode, "3D Slice\0" "4D Projection\0" "Slice + 4D\0")) viewMode = (ViewMode)mode;
    ImGui::SetItemTooltip("3D Slice: the cross-section you would see standing in 4D space\n4D Projection: whole objects as wireframes, W shown as perspective\nSlice + 4D: both");
    ImGui::SameLine(); ImGui::Checkbox("Grid", &showGrid);
    ImGui::SameLine(); ImGui::Checkbox("Ghosts", &showGhosts); ImGui::SetItemTooltip("Outline objects outside the slice: blue towards -W (kata), orange towards +W (ana)");
    ImGui::SameLine(); ImGui::Checkbox("Shadows", &showShadows);
    ImGui::SameLine(); ImGui::Checkbox("Effects", &showEffects); ImGui::SetItemTooltip("Show fullscreen shaders in this view too");
    ImGui::SameLine(); ImGui::SetNextItemWidth(em * 6); ImGui::DragFloat("##speed", &camSpeed, 0.1f, 0.1f, 200, "Speed %.1f");
    ImGui::SameLine();
    if (ImGui::Button("Reset W view")) { camHeading = Mat4(); camPitch = -15; camPos.w = 0; }
    ImGui::SetItemTooltip("Turn the camera back to the ordinary XYZ slice at W = 0");
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + em * 0.1f);

    ImVec2 pos = ImGui::GetCursorScreenPos(), avail = ImGui::GetContentRegionAvail(); float ruler = em * 2.6f;
    ImVec2 size(std::max(avail.x, 32.0f), std::max(avail.y - ruler, 32.0f));
    ImGui::InvisibleButton("view", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    bool hovered = ImGui::IsItemHovered();
    if (ImGui::BeginDragDropTarget()) {
        if (auto* p = ImGui::AcceptDragDropPayload("MODEL")) if (auto* o = AddModel((const char*)p->Data, nullptr)) { Select(o->id); Changed(); }
        if (auto* p = ImGui::AcceptDragDropPayload("PREFAB")) if (auto* o = InstantiatePrefab((const char*)p->Data)) Select(o->id);
        for (const char* kind : { "MATERIAL", "TEXTURE" }) if (auto* p = ImGui::AcceptDragDropPayload(kind))
            if (auto* o = scene.Find(ObjectAt(SceneCamera(), pos, size, false))) { if (kind[0] == 'M') SetMaterial(*o, (const char*)p->Data); else SetTexture(*o, (const char*)p->Data); Select(o->id); }
        ImGui::EndDragDropTarget();
    }

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) { flying = true; ImGui::SetWindowFocus(); Input::CaptureMouse(true); }
    if (flying && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) { flying = false; Input::CaptureMouse(false); }
    if (flying) { ImGui::SetMouseCursor(ImGuiMouseCursor_None); FlyCamera(dt); }
    Camera4 cam = SceneCamera(); ImGuiIO& io = ImGui::GetIO();
    if (hovered && ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0)) camPos += cam.basis.Col(0) * (-io.MouseDelta.x * 0.015f) + cam.basis.Col(1) * (io.MouseDelta.y * 0.015f);
    if (hovered && io.MouseWheel != 0) {
        if (flying) camSpeed = std::clamp(camSpeed * std::pow(1.15f, io.MouseWheel), 0.1f, 200.0f);
        else camPos += cam.basis.Col(io.KeyShift ? 3 : 2) * (io.MouseWheel * (io.KeyShift ? 0.25f : 1.0f));
    }
    cam = SceneCamera();

    RenderOptions opt; opt.mode = viewMode; opt.grid = showGrid; opt.shadows = showShadows; opt.time = ShaderTime(); opt.applyEffects = showEffects; opt.selected = selection;
    opt.ghostOpacity = showGhosts ? 0.4f : 0; opt.ghostRange = 5;
    renderer->Resize(sceneRT, (int)size.x, (int)size.y);
    renderer->Render(sceneRT, cam, scene, opt);
    sceneStats = renderer->stats;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddImage((ImTextureID)(intptr_t)sceneRT.srv.Get(), pos, pos + size);
    dl->PushClipRect(pos, pos + size, true);
    Icons(cam, pos, size);
    bool wasActive = gizmoActive >= 0;
    Gizmo(cam, pos, size, hovered); DrawBones(cam, pos, size); DrawLinks(cam, pos, size);
    AxisWidget(cam, pos + ImVec2(size.x - em * 4, em * 4), em * 2.3f);
    if (hovered && !wasActive && gizmoHot < 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) Pick(cam, pos, size);

    std::string hint = flying ? Input::Label(Key::W) + Input::Label(Key::A) + Input::Label(Key::S) + Input::Label(Key::D) + " fly  " + Input::Label(Key::Q) + "/" + Input::Label(Key::E) +
        " down/up  " + Input::Label(Key::Z) + "/" + Input::Label(Key::C) + " kata/ana (W)  Alt+mouse turn into W  Shift faster" : "Hold right mouse to fly   Shift+wheel moves along W";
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
    Scene& s = PlayerScene(i); auto* dl = ImGui::GetWindowDrawList(); ImGui::SetCursorScreenPos(pos); ImGui::PushID(i); ImGui::InvisibleButton("view", size); const bool clicked = ImGui::IsItemClicked(), focus = i == testFocus; ImGui::PopID(); const float em = ImGui::GetFontSize(); RenderTarget& rt = i ? guests[i - 1]->view : gameRT;
    dl->PushClipRect(pos, pos + size, true); if (RenderGame(*renderer, rt, s, (int)size.x, (int)size.y)) dl->AddImage((ImTextureID)(intptr_t)rt.srv.Get(), pos, pos + size); else dl->AddText(pos + size * 0.5f - ImVec2(60, 0), IM_COL32(200, 200, 200, 255), s.net && s.net->state == NetSession::Joining ? "Joining..." : "No active Camera");
    if (play == Play::Playing) {
        if (testControl && focus) s.gameInput = true;
        if (clicked && !s.gameInput) { PlayerScene(testFocus).gameInput = false; testFocus = i; s.gameInput = true; Input::CaptureMouse(true); }
        if (focus && s.gameInput && !testControl && (ImGui::IsKeyPressed(ImGuiKey_Escape) || !Input::MouseCaptured())) { s.gameInput = false; Input::CaptureMouse(false); }
        if (focus && s.gameInput) ImGui::SetMouseCursor(ImGuiMouseCursor_None);
    }
    DrawHud(*renderer, dl, pos, size, s, s.gameInput); const int id = s.net ? s.net->me : 0; const Vec4 c = Net::ColorOf(id ? id : i + 1); const ImU32 color = ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, 1));
    const std::string text = "Player " + std::to_string(id ? id : i + 1) + (i ? "" : " (host)") + (s.net && s.net->state == NetSession::Ended ? "  not connected" : s.gameInput ? "  Esc releases the mouse" : "  Click to control"); const ImVec2 at = pos + ImVec2(em, size.y - em * 1.8f), n = ImGui::CalcTextSize(text.c_str());
    dl->AddRectFilled(at - ImVec2(6, 2), at + n + ImVec2(6, 3), IM_COL32(0, 0, 0, 130), 4); dl->AddText(at, color, text.c_str()); if (i == testFocus) dl->AddRect(pos, pos + size, color, 0.0f, 2.0f); dl->PopClipRect();
}

void Editor::GamePanel() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    bool open = ImGui::Begin("Game", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (!open) { for (auto& g : guests) g->scene.gameInput = false; scene.gameInput = VR::Active() && VR::Get().focused && play == Play::Playing; ImGui::End(); return; }
    ImVec2 pos = ImGui::GetCursorScreenPos(), size = ImGui::GetContentRegionAvail(); size = { std::max(size.x, 32.0f), std::max(size.y, 32.0f) };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (!guests.empty() && !VR::Active()) {
        const int n = (int)guests.size() + 1, columns = n > 2 || size.x > size.y * 1.1f ? 2 : 1, rows = (n + columns - 1) / columns; const float gap = 4; const ImVec2 each((size.x - gap * (columns - 1)) / columns, (size.y - gap * (rows - 1)) / rows);
        for (int i = 0; i < n; i++) GameView4(i, pos + ImVec2((i % columns) * (each.x + gap), (i / columns) * (each.y + gap)), each); ImGui::End(); return;
    }
    ImGui::InvisibleButton("game", size);
    const bool vr = play != Play::Stopped && VR::Active();
    if (vr) MirrorVR(dl, pos, size);
    else if (RenderGame(*renderer, gameRT, scene, (int)size.x, (int)size.y)) dl->AddImage((ImTextureID)(intptr_t)gameRT.srv.Get(), pos, pos + size);
    else dl->AddText(pos + size * 0.5f - ImVec2(120, 0), IM_COL32(200, 200, 200, 255), "No active Camera in the scene");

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
    ImGui::End();
}

void Editor::PreviewPanel(float dt) {
    if (!ImGui::Begin("4D Preview", nullptr, ImGuiWindowFlags_NoScrollbar)) { ImGui::End(); return; }
    GameObject* o = Primary(); MeshRenderer* m = o ? o->Get<MeshRenderer>() : nullptr;
    static MeshRenderer sample; static GameObject stand; static const char* shapes[] = { "Tesseract", "Hypersphere", "24-Cell", "Duocylinder" };
    bool material = !o && !selectedMaterial.empty();
    if (material) { sample.material = selectedMaterial; sample.mesh = shapes[previewShape]; m = &sample; o = &stand; }
    const Mesh4D* mesh = m ? m->Shape() : nullptr;
    if (!mesh) { ImGui::TextWrapped("Select an object with a mesh to see its complete 4D shape."); ImGui::End(); return; }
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
