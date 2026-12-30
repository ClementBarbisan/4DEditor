// The particle editor: a preview, playback, presets, and curves for size and color over the life of a particle.
#define IMGUI_DEFINE_MATH_OPERATORS
#include "Editor.h"
#include "../engine/Particles.h"
#include "Icons.h"
#include "Widgets.h"
#include "imgui_internal.h"

namespace {
void SortKeys(std::vector<ParticleKey>& k, int& chosen) {      // keeps track of the chosen key
    for (int i = 1; i < (int)k.size(); i++) for (int j = i; j > 0 && k[j].t < k[j - 1].t; j--) { std::swap(k[j], k[j - 1]); if (chosen == j) chosen = j - 1; else if (chosen == j - 1) chosen = j; }
}
ImU32 Rgb(const Vec4& c, float a) { return ImGui::ColorConvertFloat4ToU32(ImVec4(ImSaturate(c.x), ImSaturate(c.y), ImSaturate(c.z), a)); }
}

bool CurveEdit(const char* id, std::vector<ParticleKey>& keys, ImVec2 size) {
    ImGui::PushID(id); ImGuiStorage* store = ImGui::GetStateStorage(); ImGuiID key = ImGui::GetID("chosen"); int chosen = store->GetInt(key, -1); bool changed = false;
    ImVec2 p = ImGui::GetCursorScreenPos(), mouse = ImGui::GetIO().MousePos; float pad = 5; ImDrawList* dl = ImGui::GetWindowDrawList(); ImRect in(p + ImVec2(pad, pad), p + size - ImVec2(pad, pad));
    ImGui::InvisibleButton("curve", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    ImGui::SetItemTooltip("Drag points. Double-click adds a point, right-click removes one.");
    auto at = [&](const ParticleKey& k) { return ImVec2(in.Min.x + k.t * in.GetWidth(), in.Max.y - ImSaturate(k.v.x) * in.GetHeight()); };
    int near_ = -1; float best = 9; for (int i = 0; i < (int)keys.size(); i++) { ImVec2 d = at(keys[i]) - mouse; float l = std::sqrt(d.x * d.x + d.y * d.y); if (l < best) { best = l; near_ = i; } }
    float t = ImSaturate((mouse.x - in.Min.x) / in.GetWidth()), v = ImSaturate((in.Max.y - mouse.y) / in.GetHeight()); bool hovered = ImGui::IsItemHovered();
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) chosen = near_;
    if (hovered && near_ < 0 && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && keys.size() < 32) { keys.push_back({ t, Vec4(v, 0, 0, 0) }); chosen = (int)keys.size() - 1; SortKeys(keys, chosen); changed = true; }
    if (hovered && near_ >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && keys.size() > 1) { keys.erase(keys.begin() + near_); chosen = near_ = -1; changed = true; }
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1) && chosen >= 0 && chosen < (int)keys.size()) { keys[chosen].t = t; keys[chosen].v.x = v; SortKeys(keys, chosen); changed = true; }
    dl->AddRectFilled(p, p + size, ImGui::GetColorU32(ImGuiCol_FrameBg), 4); for (int i = 1; i < 4; i++) dl->AddLine(ImVec2(in.Min.x + in.GetWidth() * i / 4, in.Min.y), ImVec2(in.Min.x + in.GetWidth() * i / 4, in.Max.y), IM_COL32(255, 255, 255, 14));
    dl->AddLine(ImVec2(in.Min.x, in.GetCenter().y), ImVec2(in.Max.x, in.GetCenter().y), IM_COL32(255, 255, 255, 14));
    if (!keys.empty()) {
        ImVec2 last(in.Min.x, at(keys[0]).y); auto part = [&](ImVec2 to) { dl->AddQuadFilled(last, to, ImVec2(to.x, in.Max.y), ImVec2(last.x, in.Max.y), IM_COL32(150, 120, 235, 45)); dl->AddLine(last, to, IM_COL32(170, 140, 255, 255), 2); last = to; };
        for (auto& k : keys) part(at(k)); part(ImVec2(in.Max.x, last.y));
        for (int i = 0; i < (int)keys.size(); i++) dl->AddCircleFilled(at(keys[i]), i == near_ && hovered ? 5.5f : 4, i == chosen ? IM_COL32(255, 200, 100, 255) : IM_COL32_WHITE);
    }
    store->SetInt(key, chosen); ImGui::PopID(); return changed;
}

bool GradientEdit(const char* id, std::vector<ParticleKey>& keys, float width) {
    ImGui::PushID(id); ImGuiStorage* store = ImGui::GetStateStorage(); ImGuiID key = ImGui::GetID("chosen"); int chosen = store->GetInt(key, 0); bool changed = false;
    float h = ImGui::GetFrameHeight(), mark = 9; ImVec2 p = ImGui::GetCursorScreenPos(), mouse = ImGui::GetIO().MousePos; ImDrawList* dl = ImGui::GetWindowDrawList(); float x0 = p.x + 5, w = width - 10;
    ImGui::InvisibleButton("bar", ImVec2(width, h + mark), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    ImGui::SetItemTooltip("Click to add a color, drag its marker to move it, right-click to remove it.");
    float t = ImSaturate((mouse.x - x0) / w); int near_ = -1; float best = 7; for (int i = 0; i < (int)keys.size(); i++) if (float d = std::fabs(x0 + keys[i].t * w - mouse.x); d < best) { best = d; near_ = i; }
    bool hovered = ImGui::IsItemHovered();
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) { if (near_ >= 0) chosen = near_; else if (keys.size() < 32) { keys.push_back({ t, ParticleKeys::At(keys, t) }); chosen = (int)keys.size() - 1; SortKeys(keys, chosen); changed = true; } }
    if (hovered && near_ >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && keys.size() > 1) { keys.erase(keys.begin() + near_); chosen = 0; changed = true; near_ = -1; }
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1) && chosen >= 0 && chosen < (int)keys.size()) { keys[chosen].t = t; SortKeys(keys, chosen); changed = true; }
    for (float x = 0; x < w; x += h / 3) for (int r = 0; r < 3; r++) dl->AddRectFilled(ImVec2(x0 + x, p.y + r * h / 3), ImVec2(std::min(x0 + x + h / 3, x0 + w), p.y + (r + 1) * h / 3), ((int)(x / (h / 3) + 0.5f) + r) % 2 ? IM_COL32(90, 90, 95, 255) : IM_COL32(60, 60, 65, 255));
    const int steps = 48; for (int i = 0; i < steps; i++) { Vec4 a = ParticleKeys::At(keys, i / (float)steps), b = ParticleKeys::At(keys, (i + 1) / (float)steps); ImU32 ca = Rgb(a, ImSaturate(a.w)), cb = Rgb(b, ImSaturate(b.w)); dl->AddRectFilledMultiColor(ImVec2(x0 + w * i / steps, p.y), ImVec2(x0 + w * (i + 1) / steps, p.y + h), ca, cb, cb, ca); }
    for (int i = 0; i < (int)keys.size(); i++) { float x = x0 + keys[i].t * w, y = p.y + h; ImVec2 a(x, y - 3), b(x - 5, y + mark - 1), c(x + 5, y + mark - 1); dl->AddTriangleFilled(a, b, c, Rgb(keys[i].v, 1)); dl->AddTriangle(a, b, c, i == chosen ? IM_COL32(255, 200, 100, 255) : IM_COL32(220, 220, 225, 255), 1.5f); }
    if (chosen >= 0 && chosen < (int)keys.size()) { ImGui::SetNextItemWidth(width); changed |= ImGui::ColorEdit4("##color", &keys[chosen].v.x, ImGuiColorEditFlags_AlphaPreviewHalf | ImGuiColorEditFlags_AlphaBar); }
    store->SetInt(key, chosen); ImGui::PopID(); return changed;
}

// While the game is not running, selected particle systems play in the scene so that changes can be seen.
void Editor::PreviewParticles(float dt) {
    if (play != Play::Stopped) return;
    scene.ForEach([&](GameObject& o) {
        for (auto& c : o.components) if (auto* p = dynamic_cast<ParticleSystem*>(c.get())) {
            if (!IsSelected(o.id) || !p->enabled || !o.IsActiveInHierarchy()) { if (!p->particles.empty() || p->emitting) { p->particles.clear(); p->emitting = false; } p->time = -1; continue; }
            if (p->time < 0 || (p->time == 0 && !p->emitting)) p->Restart(scene.env, true);
            if (!particlesPaused) { for (float left = std::min(dt, 0.1f) * particleSpeed; left > 0; left -= 0.05f) p->Simulate(scene.env, std::min(left, 0.05f)); }
            if (!p->looping && p->IsFinished() && p->time > p->duration + 0.7f) p->Restart(scene.env, true);      // show single bursts again and again
        }
    });
}

void Editor::ParticlePanel() {
    if (auto* sv = ImGui::FindWindowByName("Project")) if (sv->DockId) ImGui::SetNextWindowDockID(sv->DockId, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Particles", nullptr, ImGuiWindowFlags_HorizontalScrollbar)) { ImGui::End(); return; }
    GameObject* o = Primary(); ParticleSystem* p = o ? o->Get<ParticleSystem>() : nullptr;
    if (!p) {
        std::vector<GameObject*> there; scene.ForEach([&](GameObject& g) { if (g.Get<ParticleSystem>()) there.push_back(&g); });
        if (!there.empty()) {
            ImGui::TextUnformatted("Edit the particles of an object in this scene:"); const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
            for (size_t i = 0; i < there.size(); i++) {
                const std::string text = std::string(ICON_PARTICLES "  ") + there[i]->name; const float w = ImGui::CalcTextSize(text.c_str()).x + ImGui::GetStyle().FramePadding.x * 2;
                if (i && ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + w < right) ImGui::SameLine();
                ImGui::PushID((int)i); if (ImGui::Button(text.c_str())) Select(there[i]->id); ImGui::PopID();
            }
            ImGui::Spacing();
        }
        ImGui::TextWrapped("Create new particles:");
        for (int i = 0; i < ParticlePresets::count; i++) { if (i && i % 8) ImGui::SameLine(); if (ImGui::Button(ParticlePresets::names[i])) SpawnParticles(i, nullptr); }
        ImGui::End(); return;
    }
    float em = ImGui::GetFontSize(); ImVec2 room = ImGui::GetContentRegionAvail(); float h = std::max(room.y, em * 9);
    // The object's particles on their own; the camera looks at the object from the side set by dragging.
    ImVec2 size(h * 1.25f, h), pos = ImGui::GetCursorScreenPos(); ImGui::InvisibleButton("view", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight); ImGui::SetItemTooltip("Drag to turn, right-drag to move along W, wheel to zoom");
    if (ImGui::IsItemActive()) { ImVec2 d = ImGui::GetIO().MouseDelta; if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) particleW += d.x * 0.005f * particleZoom / 4; else { particleYaw += d.x * 0.5f; particlePitch = std::clamp(particlePitch - d.y * 0.4f, -85.0f, 85.0f); } }
    if (ImGui::IsItemHovered() && ImGui::GetIO().MouseWheel != 0) particleZoom = std::clamp(particleZoom * std::pow(0.88f, ImGui::GetIO().MouseWheel), 0.3f, 100.0f);
    ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
    Camera4 cam; cam.basis = RotatePlane(XZ, -particleYaw * kDeg) * RotatePlane(YZ, -particlePitch * kDeg); cam.fovY = 45 * kDeg; Vec4 center = o->WorldPosition() + Vec4(0, 0.2f * particleZoom, 0, particleW); cam.pos = center - cam.basis.Col(2) * particleZoom;
    static GameObject lamp; static Light* light = nullptr; if (!light) { light = lamp.Add<Light>(); light->intensity = 2; lamp.transform.rotation = RotatePlane(XY, -35 * kDeg) * RotatePlane(YZ, 50 * kDeg); }
    std::vector<DrawItem> items; for (auto& i : Renderer::Collect(scene)) if (i.material == p) items.push_back(i);
    RenderOptions opt; opt.sky = false; opt.shadows = false; opt.time = ShaderTime(); opt.applyEffects = false; renderer->Resize(particleRT, (int)size.x, (int)size.y); renderer->Render(particleRT, cam, items, { light }, Environment(), opt);
    ImGui::GetWindowDrawList()->AddImage((ImTextureID)(intptr_t)particleRT.srv.Get(), pos, pos + size);

    ImGui::SameLine(); ImGui::BeginGroup();
    bool editing = play == Play::Stopped; ImGui::BeginDisabled(!editing);
    if (ImGui::Button(particlesPaused ? ICON_PLAY " Play" : ICON_PAUSE " Pause", ImVec2(em * 6, 0))) particlesPaused = !particlesPaused;
    ImGui::EndDisabled(); ImGui::SameLine(); if (ImGui::Button("Restart")) p->Restart(scene.env, true);
    ImGui::SetNextItemWidth(em * 10); ImGui::BeginDisabled(!editing); ImGui::SliderFloat("##speed", &particleSpeed, 0.05f, 2, "Speed %.2f"); ImGui::EndDisabled();
    ImGui::SetNextItemWidth(em * 10); if (ImGui::BeginCombo("##preset", "Load Preset", ImGuiComboFlags_HeightLarge)) { for (int i = 0; i < ParticlePresets::count; i++) if (ImGui::Selectable(ParticlePresets::names[i])) { ParticlePresets::Apply(*p, i); p->Restart(scene.env, true); Changed(); } ImGui::EndCombo(); }
    ImGui::Text("%d particles", (int)p->particles.size()); if ((int)p->particles.size() >= p->maxParticles) { ImGui::SameLine(); ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "(at the limit)"); }
    ImGui::EndGroup();

    ImGui::SameLine(0, em); ImGui::BeginGroup(); float w = std::max(ImGui::GetContentRegionAvail().x, em * 18), half = (w - em) / 2; bool wide = w > em * 34; if (!wide) half = w;
    ImGui::BeginGroup(); ImGui::TextUnformatted("Size over life"); if (CurveEdit("size", p->sizeOverLife, ImVec2(half, wide ? std::max(h - em * 1.6f, em * 6) : em * 6))) Changed(); ImGui::EndGroup();
    if (wide) ImGui::SameLine(0, em);
    ImGui::BeginGroup(); ImGui::TextUnformatted("Color over life"); if (GradientEdit("color", p->colorOverLife, half)) Changed(); ImGui::TextDisabled("All other settings are in the Inspector."); ImGui::EndGroup();
    ImGui::EndGroup();
    ImGui::End();
}

void Editor::SpawnParticles(int preset, GameObject* parent) {
    auto* o = Spawn(ParticlePresets::names[preset], parent); auto* p = o->Add<ParticleSystem>(); ParticlePresets::Apply(*p, preset); if (std::string(ParticlePresets::names[preset]) == "Snow") o->transform.position.y += 6; Changed(); Select(o->id); focusTab = "Particles"; focusDelay = 2;
}
