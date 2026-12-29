// The Animation panel: a timeline of keys for any object, recording, and a preview of clips and of the animations of models.
// While a clip is shown, the scene holds the values of that moment. What belongs to the scene is kept in `originals`,
// so that saving, undo and Play never see the preview.
#define IMGUI_DEFINE_MATH_OPERATORS
#include "Editor.h"
#include "../engine/Prefabs.h"
#include "../engine/Animation.h"
#include "../engine/Components.h"
#include "../engine/Log.h"
#include "Icons.h"
#include "imgui_internal.h"
#include <cstring>

namespace {
std::string KeyOf(const std::string& o, const std::string& c, const std::string& f) { return o + "|" + c + "|" + f; }
std::string PathOf(const GameObject& root, const GameObject* o) { std::string p; for (; o && o != &root; o = o->parent) p = o->name + (p.empty() ? "" : "/" + p); return p; }
GameObject* RootOf(GameObject* o) { for (; o; o = o->parent) if (o->Get<Animator>()) return o; return nullptr; }
// Every object that a clip of this root can change, with its path. Other animated objects below it have clips of their own.
void Reachable(GameObject& root, GameObject& o, std::vector<std::pair<std::string, GameObject*>>& out) {
    const std::string p = PathOf(root, &o); if (ChildByPath(root, p) == &o) out.push_back({ p, &o }); for (auto& c : o.children) if (!c->destroyed && !c->Get<Animator>()) Reachable(root, *c, out);
}
std::string Label(const AnimationClip::Track& t) { std::string s = t.object.empty() ? "" : t.object + "  "; if (t.component != "Transform") s += t.component + "  "; return s + t.field; }
const char* const kEaseNames[] = { "Smooth", "Linear", "Step" };
}

// ---------------------------------------------------------------- the preview in the scene

void Editor::PutOriginals(bool swap) {         // swap: the values of the preview take their place
    for (auto& q : originals) {
        GameObject* o = scene.Find(q.id); if (!o) continue;
        if (q.look) { for (auto& c : o->components) if (auto* d = dynamic_cast<Drawable*>(c.get()); d && q.component == c->TypeName()) { std::swap(d->material, q.material); std::swap(static_cast<Surface&>(*d), *q.look); break; } continue; }
        if (q.component == "Transform" && q.field == "Rotation") { std::swap(o->transform.rotation, q.rotation); continue; }
        AnimatedField now; if (!GetField(*o, q.component, q.field, now)) continue; SetField(*o, q.component, q.field, q.value.v, q.value.count); q.value = now;
    }
    if (!swap) originals.clear();
}
// The scene as it is saved: without what the preview shows.
std::string Editor::SceneText() { auto text = [&] { Json j = scene.Save(); Prefabs::Mark(j); return j.Dump(); }; if (originals.empty()) return text(); PutOriginals(true); std::string s = text(); PutOriginals(true); return s; }
void Editor::HideAnimation() {
    CommitAnimation(); PutOriginals(false); seen.clear(); anim.playing = anim.record = anim.shown = false;
    if (auto* o = scene.Find(anim.object)) if (auto* a = o->Get<Animator>(); a && play == Play::Stopped) a->body = a->object = {};
}
void Editor::ShowAnimation(GameObject& root) {
    if (anim.model) { if (auto* a = root.Get<Animator>()) a->Show(anim.clip, true, anim.time); return; }
    const AnimationClip* c = Animations::Find(anim.clip); if (!c) return;
    for (auto& t : c->tracks) {
        GameObject* o = ChildByPath(root, t.object); AnimatedField now; if (!o || !GetField(*o, t.component, t.field, now) || now.count != t.count) continue;
        bool look = false; for (auto& k : o->components) if (t.component == k->TypeName()) { look = LookHas(*k, t.field); break; }
        if (std::none_of(originals.begin(), originals.end(), [&](auto& q) { return q.id == o->id && q.component == t.component && (q.look ? look : q.field == t.field); })) {
            Original q; q.id = o->id; q.component = t.component; q.field = t.field; q.value = now; q.rotation = o->transform.rotation;
            for (auto& k : o->components) if (auto* d = dynamic_cast<Drawable*>(k.get()); d && t.component == k->TypeName() && !d->material.empty() && look) { q.look = std::make_shared<Surface>(*d); q.material = d->material; }     // the object gets a look of its own while it is shown
            originals.push_back(q);
        }
        float v[6]; AnimationClip::Sample(t, anim.time, v); SetField(*o, t.component, t.field, v, t.count);
    }
}
void Editor::Remember(GameObject& root) { seen.clear(); std::vector<std::pair<std::string, GameObject*>> all; Reachable(root, root, all); for (auto& o : all) for (auto& f : FieldsOf(*o.second)) if (f.component != "Animator") seen[KeyOf(o.first, f.component, f.name)] = f; }

// ---------------------------------------------------------------- changing clips; one undo step per finished edit

AnimationClip* Editor::EditClip() {
    AnimationClip* c = anim.model ? nullptr : Animations::Find(anim.clip); if (!c || animationDirty == anim.clip) return c;
    CommitAnimation(); animationDirty = anim.clip; animationBefore = c->Save(); return c;
}
void Editor::CommitAnimation() {
    if (animationDirty.empty()) return; const std::string name = std::move(animationDirty); animationDirty.clear(); auto* c = Animations::Find(name); if (!c || c->Save() == animationBefore) return;
    if (dirty) CommitUndo(); Step s; s.animation = name; s.text = std::move(animationBefore); undo.push_back(std::move(s)); redo.clear(); Animations::Write(name);
}
void Editor::SwapAnimation(Step& s) {
    auto* c = Animations::Find(s.animation); if (!c) return; PutOriginals(false); seen.clear(); std::string now = c->Save(); Animations::SetText(s.animation, s.text); Animations::Write(s.animation); s.text = std::move(now); anim.track = anim.key = -1;
}
// Puts a key at the present time, or changes the one that is there. New tracks also keep the old value at the start.
void Editor::SetKey(const std::string& object, const AnimatedField& f, const AnimatedField* before) {
    AnimationClip* c = EditClip(); if (!c) return; AnimationClip::Track* t = nullptr; for (auto& x : c->tracks) if (x.object == object && x.component == f.component && x.field == f.name) t = &x;
    if (!t) { AnimationClip::Track n; n.object = object; n.component = f.component; n.field = f.name; n.count = f.count; if (before && anim.time > 0.01f) { AnimationClip::Key k; memcpy(k.v, before->v, sizeof k.v); n.keys.push_back(k); } c->tracks.push_back(n); t = &c->tracks.back(); }
    if (t->count != f.count) return; AnimationClip::Key k; k.t = anim.time; memcpy(k.v, f.v, sizeof k.v); if (f.kind == AnimatedField::Switch) k.ease = AnimationClip::Step;
    if (f.kind == AnimatedField::Angles && !t->keys.empty()) { float near_[6] = {}; AnimationClip::Sample(*t, anim.time, near_); for (int i = 0; i < 6; i++) k.v[i] += 360 * std::round((near_[i] - k.v[i]) / 360); }      // a turn continues instead of springing back
    anim.track = int(t - c->tracks.data()); for (size_t i = 0; i < t->keys.size(); i++) if (std::fabs(t->keys[i].t - k.t) < 0.005f) { memcpy(t->keys[i].v, k.v, sizeof k.v); anim.key = (int)i; return; }
    for (auto& x : t->keys) if (x.t < k.t) k.ease = x.ease; t->keys.push_back(k); AnimationClip::Sort(*t); for (size_t i = 0; i < t->keys.size(); i++) if (t->keys[i].t == k.t) anim.key = (int)i; c->length = std::max(c->length, k.t);
}

void Editor::OpenAnimation(const std::string& name) {
    GameObject* o = Primary(); if (!o) { LOG_WARN("Select the object that should play '%s' first", name.c_str()); return; }
    GameObject* root = RootOf(o); if (!root) { o->Add<Animator>()->objectClip = name; Changed(); root = o; } HideAnimation(); anim.object = root->id; anim.clip = name; anim.model = false; anim.time = 0; anim.shown = true; focusTab = "Animation"; focusDelay = 1;
}
void Editor::OpenAnimationAt(const std::string& what) {        // for automated runs: "name@seconds"
    const size_t at = what.find('@'); const std::string name = what.substr(0, at); const float t = at == std::string::npos ? 0 : (float)atof(what.c_str() + at + 1); GameObject* o = RootOf(Primary());
    if (o) { auto own = o->Get<Animator>()->ModelClips(); if (std::find(own.begin(), own.end(), name) != own.end()) { anim.object = o->id; anim.clip = name; anim.model = anim.shown = true; anim.time = t; return; } } OpenAnimation(name); anim.time = t;
}

// ---------------------------------------------------------------- the panel

void Editor::AnimationPanel(float dt) {
    // The preview is brought up to date in every frame, also while another panel hides this one.
    GameObject* chosen = Primary(); GameObject* root = play == Play::Stopped ? RootOf(chosen) : nullptr;
    if (play == Play::Stopped && anim.object && (!root || root->id != anim.object) && (chosen || !scene.Find(anim.object))) { HideAnimation(); anim.object = 0; anim.track = anim.key = -1; }
    if (root && root->id != anim.object) { auto* a = root->Get<Animator>(); anim = {}; anim.object = root->id; anim.model = a->objectClip.empty() && !a->modelClip.empty(); anim.clip = anim.model ? a->modelClip : a->objectClip; }
    if (!root && play == Play::Stopped) root = scene.Find(anim.object); if (root && !root->Get<Animator>()) { HideAnimation(); root = nullptr; anim.object = 0; }
    float length = 0; if (root) { if (!anim.model) { if (auto* c = Animations::Find(anim.clip)) length = c->length; } else { std::function<void(const GameObject&)> look = [&](const GameObject& o) { if (auto* r = o.Get<MeshRenderer>()) if (auto* m = Models::Find(r->mesh)) if (auto* c = m->skeleton.Find(anim.clip)) length = std::max(length, c->length); for (auto& k : o.children) look(*k); }; look(*root); } }
    if (root && anim.shown && anim.record && !seen.empty() && !anim.model) {      // what did the user change since the last frame?
        std::vector<std::pair<std::string, GameObject*>> all; Reachable(*root, *root, all);
        for (auto& o : all) for (auto& f : FieldsOf(*o.second)) { auto i = seen.find(KeyOf(o.first, f.component, f.name)); if (i == seen.end() || i->second.count != f.count) continue; float d = 0; for (int k = 0; k < f.count; k++) d = std::max(d, std::fabs(f.v[k] - i->second.v[k]) / (1 + std::fabs(f.v[k]))); if (d < 1e-5f) continue;
            // The scene keeps the value from before the recording.
            const AnimatedField before = i->second; bool tracked = false; if (auto* c = Animations::Find(anim.clip)) for (auto& t : c->tracks) tracked |= t.object == o.first && t.component == f.component && t.field == f.name; if (!tracked) { SetField(*o.second, f.component, f.name, before.v, before.count); }
            SetKey(o.first, f, tracked ? nullptr : &before); }
        if (auto* c = Animations::Find(anim.clip)) length = c->length;
    }

    if (auto* w = ImGui::FindWindowByName("Project"); w && w->DockId) ImGui::SetNextWindowDockID(w->DockId, ImGuiCond_FirstUseEver);     // layouts from before this panel existed
    const bool open = ImGui::Begin("Animation"); animationFocused = open && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    if (open && !root) {
        if (play != Play::Stopped) ImGui::TextWrapped("Stop the game to work on animations.");
        else if (!chosen) ImGui::TextWrapped("Select an object to animate it. Any value can change over time: the place in all four dimensions, the six rotations, colors, lights, numbers of your scripts...");
        else { ImGui::TextWrapped("'%s' has no Animator yet. It plays animations, of this object and everything below it.", chosen->name.c_str()); if (ImGui::Button(ICON_ADD "  Add Animator")) { auto* a = chosen->Add<Animator>(); auto own = a->ModelClips(); if (!own.empty()) a->modelClip = own[0]; Changed(); } }
    } else if (open) {
        Animator* a = root->Get<Animator>(); const float em = ImGui::GetFontSize(); const AnimationClip* clip = anim.model ? nullptr : Animations::Find(anim.clip); const auto own = a->ModelClips();
        ImGui::SetNextItemWidth(em * 11); if (ImGui::BeginCombo("##clip", anim.clip.empty() ? "(no animation)" : anim.clip.c_str(), ImGuiComboFlags_HeightLarge)) {
            auto choose = [&](const std::string& n, bool model) { ImGui::PushID(model); if (ImGui::Selectable(n.c_str(), n == anim.clip && model == anim.model)) { HideAnimation(); anim.clip = n; anim.model = model; anim.time = 0; anim.track = anim.key = -1; anim.shown = true; std::string& slot = model ? a->modelClip : a->objectClip; if (slot.empty()) { slot = n; Changed(); } } ImGui::PopID(); };
            if (!own.empty()) { ImGui::SeparatorText("From the 3D model"); for (auto& n : own) choose(n, true); } auto list = Animations::List(); if (!list.empty()) ImGui::SeparatorText("In this project"); for (auto& n : list) choose(n, false); ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("Which animation is shown here. What the object plays in the game is set in its Animator."); ImGui::SameLine();
        if (ImGui::Button(ICON_ADD " New...")) { ImGui::OpenPopup("new"); snprintf(newAnimationName, sizeof newAnimationName, "%s", root->name.c_str()); }
        if (ImGui::BeginPopup("new")) {
            ImGui::SetNextItemWidth(em * 12); if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere(); bool go = ImGui::InputText("Name", newAnimationName, sizeof newAnimationName, ImGuiInputTextFlags_EnterReturnsTrue); go |= ImGui::Button("Create");
            if (go) { std::string base; for (char c : std::string(newAnimationName)) base += (unsigned char)c < 32 || strchr("<>:\"/\\|?*", c) ? '_' : c; std::string n = base; for (int i = 2; i < 100 && !Animations::Create(n, {}); i++) n = base + " " + std::to_string(i); if (Animations::Find(n)) { HideAnimation(); anim.clip = n; anim.model = false; anim.time = 0; anim.track = anim.key = -1; anim.shown = anim.record = true; if (a->objectClip.empty()) { a->objectClip = n; Changed(); } ImGui::CloseCurrentPopup(); } else LOG_ERROR("'%s' cannot be used as a name", newAnimationName); }
            ImGui::EndPopup();
        }
        const bool usable = length > 0 || clip; ImGui::BeginDisabled(!usable); ImGui::SameLine();
        if (ImGui::Button(anim.playing ? ICON_PAUSE "##p" : ICON_PLAY "##p")) { anim.playing = !anim.playing; anim.shown = true; if (anim.playing && anim.time >= length - 1e-3f) anim.time = 0; } ImGui::SetItemTooltip(anim.playing ? "Pause" : "Play here, without starting the game");
        ImGui::SameLine(); ImGui::BeginDisabled(!anim.shown); if (ImGui::Button(ICON_STOP "##s")) { HideAnimation(); anim.time = 0; } ImGui::SetItemTooltip("End the preview: everything returns to its place in the scene"); ImGui::EndDisabled();
        ImGui::SameLine(); ImGui::SetNextItemWidth(em * 4); if (ImGui::DragFloat("##time", &anim.time, 0.01f, 0, std::max(length, 0.01f), "%.2f s", ImGuiSliderFlags_AlwaysClamp)) { anim.shown = true; anim.playing = false; }
        ImGui::EndDisabled();
        if (clip) {
            ImGui::SameLine(); const bool rec = anim.record; if (rec) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.2f, 0.2f, 1)); if (ImGui::Button("Record")) { anim.record = !rec; anim.shown |= anim.record; anim.playing = false; } if (rec) ImGui::PopStyleColor(); ImGui::SetItemTooltip("While this is on, every change to the object or its children\nbecomes a key at the present time: move it with the gizmo,\nor edit any number or color in the Inspector.");
            ImGui::SameLine(); if (ImGui::Button("Add Track")) ImGui::OpenPopup("track");
            if (ImGui::BeginPopup("track")) {
                std::vector<std::pair<std::string, GameObject*>> all; Reachable(*root, *root, all);
                for (auto& o : all) { ImGui::PushID((int)o.second->id); if (all.size() == 1 || ImGui::BeginMenu(o.first.empty() ? root->name.c_str() : o.first.c_str())) {
                    std::string last; for (auto& f : FieldsOf(*o.second)) { if (f.component == "Animator") continue; if (f.component != last) { ImGui::SeparatorText(f.component.c_str()); last = f.component; } bool has = false; for (auto& t : clip->tracks) has |= t.object == o.first && t.component == f.component && t.field == f.name; ImGui::PushID(f.component.c_str()); if (ImGui::MenuItem(f.name.c_str(), nullptr, has, !has)) { SetKey(o.first, f, nullptr); anim.shown = true; clip = Animations::Find(anim.clip); } ImGui::PopID(); }
                    if (all.size() > 1) ImGui::EndMenu(); } ImGui::PopID(); }
                ImGui::EndPopup();
            }
            ImGui::SameLine(); ImGui::SetNextItemWidth(em * 5); float l = clip->length; if (ImGui::DragFloat("Length", &l, 0.02f, 0.05f, 3600, "%.2f s", ImGuiSliderFlags_AlwaysClamp)) if (auto* c = EditClip()) { c->length = l; length = l; }
        } else if (anim.model && length > 0) { ImGui::SameLine(); ImGui::TextDisabled("%.2f s, made with the 3D model", length); }

        if (!usable) ImGui::TextWrapped("%s", anim.clip.empty() ? "Create an animation with New, or choose one from the list." : ("The animation '" + anim.clip + "' is missing or damaged.").c_str());
        else {
            // The timeline. The ruler moves the present time; the wheel zooms.
            anim.from = std::clamp(anim.from, 0.0f, length); if (anim.span <= 0 || anim.span > length || anim.span >= anim.length - 1e-4f) anim.span = length; anim.length = length; anim.from = std::min(anim.from, length - anim.span);
            const float names = clip ? em * 15 : 0, row = ImGui::GetFrameHeight(), ruler = em * 1.5f, below = clip ? row + ImGui::GetStyle().ItemSpacing.y * 3 + 2 : 0; ImGui::BeginChild("timeline", ImVec2(0, std::max(ImGui::GetContentRegionAvail().y - below, ruler + row)), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollWithMouse * (ImGui::GetIO().KeyCtrl ? 1 : 0));
            ImDrawList* dl = ImGui::GetWindowDrawList(); const ImVec2 p = ImGui::GetCursorScreenPos(), mouse = ImGui::GetIO().MousePos; const float x0 = p.x + names + 8, w = std::max(ImGui::GetContentRegionAvail().x - names - 20, 50.0f); auto X = [&](float t) { return x0 + (t - anim.from) / anim.span * w; }; auto T = [&](float x) { return std::clamp(anim.from + (x - x0) / w * anim.span, 0.0f, length); }; auto snapped = [&](float t) { return ImGui::GetIO().KeyAlt ? t : std::min(std::round(t * 20) / 20, length); };
            ImGui::SetCursorScreenPos(ImVec2(x0 - 6, p.y)); ImGui::InvisibleButton("ruler", ImVec2(w + 12, ruler)); if (ImGui::IsItemActive()) { anim.time = snapped(T(mouse.x)); anim.shown = true; anim.playing = false; } ImGui::SetItemTooltip("Drag to look at another moment. Ctrl + wheel zooms.");
            if (ImGui::IsWindowHovered() && ImGui::GetIO().KeyCtrl && ImGui::GetIO().MouseWheel != 0 && mouse.x > x0) { const float at = T(mouse.x), span = std::clamp(anim.span * std::pow(0.8f, ImGui::GetIO().MouseWheel), std::min(0.2f, length), length); anim.from = std::clamp(at - (at - anim.from) * span / anim.span, 0.0f, length - span); anim.span = span; }
            const size_t rows = clip ? clip->tracks.size() : 1; const float bottom = p.y + ruler + row * std::max<size_t>(rows, 1); dl->AddRectFilled(ImVec2(x0 - 6, p.y), ImVec2(x0 + w + 6, p.y + ruler), ImGui::GetColorU32(ImGuiCol_FrameBg), 3); float step = 0.05f; for (float s : { 0.1f, 0.25f, 0.5f, 1.0f, 2.0f, 5.0f, 10.0f, 30.0f, 60.0f, 300.0f }) if (step / anim.span * w < em * 3.2f) step = s;
            for (int i = (int)std::ceil(anim.from / step - 1e-3f); i * step <= anim.from + anim.span + 1e-3f; i++) { const float x = X(i * step); char b[24]; snprintf(b, sizeof b, step < 0.1f || step == 0.25f ? "%.2f" : step < 1 ? "%.1f" : "%.0f", i * step); dl->AddLine(ImVec2(x, p.y + ruler * 0.7f), ImVec2(x, bottom), IM_COL32(255, 255, 255, 22)); if (x + em * 2 < x0 + w + 6 || i == 0) dl->AddText(ImVec2(x + 3, p.y + 1), ImGui::GetColorU32(ImGuiCol_TextDisabled), b); }
            int removeTrack = -1, removeKey = -1; if (clip) for (int i = 0; i < (int)clip->tracks.size(); i++) {
                auto& t = clip->tracks[i]; ImGui::PushID(i); const float y = p.y + ruler + row * i; if (i & 1) dl->AddRectFilled(ImVec2(p.x, y), ImVec2(x0 + w + 6, y + row), IM_COL32(255, 255, 255, 8)); GameObject* o = ChildByPath(*root, t.object); AnimatedField now; const bool fits = o && GetField(*o, t.component, t.field, now) && now.count == t.count;
                ImGui::SetCursorScreenPos(ImVec2(p.x, y)); if (ImGui::Selectable("##t", anim.track == i, ImGuiSelectableFlags_AllowOverlap, ImVec2(names - row * 2 - 4, row))) { anim.track = i; anim.key = -1; } if (!fits) ImGui::SetItemTooltip("%s has no such value now, so this track does nothing.", o ? o->name.c_str() : t.object.c_str()); else ImGui::SetItemTooltip("%s", Label(t).c_str());
                dl->PushClipRect(ImVec2(p.x, y), ImVec2(p.x + names - row * 2 - 6, y + row), true); dl->AddText(ImVec2(p.x + 5, y + (row - em) / 2), fits ? ImGui::GetColorU32(ImGuiCol_Text) : IM_COL32(255, 130, 110, 255), Label(t).c_str()); dl->PopClipRect();
                ImGui::SetCursorScreenPos(ImVec2(p.x + names - row * 2 - 2, y)); ImGui::BeginDisabled(!fits); if (ImGui::Button(ICON_ADD "##k", ImVec2(row, row))) { AnimatedField f = now; if (!anim.shown) { AnimationClip::Sample(t, anim.time, f.v); } SetKey(t.object, f, nullptr); } ImGui::SetItemTooltip("Set a key at the present time"); ImGui::EndDisabled(); ImGui::SameLine(0, 1); if (ImGui::Button(ICON_DELETE "##d", ImVec2(row, row))) removeTrack = i; ImGui::SetItemTooltip("Remove this track");
                const float cy = y + row / 2; if (t.keys.size() > 1) dl->AddLine(ImVec2(std::max(X(t.keys.front().t), x0), cy), ImVec2(std::min(X(t.keys.back().t), x0 + w), cy), IM_COL32(150, 120, 235, 90), 3);
                ImGui::SetCursorScreenPos(ImVec2(x0 - 6, y)); ImGui::InvisibleButton("row", ImVec2(w + 12, row), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight); const bool over = ImGui::IsItemHovered(); int near_ = -1; float best = row * 0.45f; for (int k = 0; k < (int)t.keys.size(); k++) if (const float d = std::fabs(X(t.keys[k].t) - mouse.x); d < best) { best = d; near_ = k; }
                if (over) ImGui::SetTooltip(near_ >= 0 ? "%s\nDrag to move in time, right-click to remove" : "%s\nDouble-click to add a key", Label(t).c_str());
                if (over && ImGui::IsMouseClicked(0)) { anim.track = i; anim.key = near_; anim.grabbed = near_ >= 0; } if (over && near_ < 0 && ImGui::IsMouseDoubleClicked(0) && fits) { AnimatedField f = now; anim.time = snapped(T(mouse.x)); AnimationClip::Sample(t, anim.time, f.v); SetKey(t.object, f, nullptr); }
                if (over && near_ >= 0 && ImGui::IsMouseClicked(1)) { anim.track = i; removeKey = near_; }
                if (ImGui::IsItemActive() && anim.grabbed && anim.track == i && anim.key >= 0 && anim.key < (int)t.keys.size() && ImGui::IsMouseDragging(0, 3)) if (auto* c = EditClip()) { auto& keys = c->tracks[i].keys; const float at = snapped(T(mouse.x)); bool taken = false; for (int k = 0; k < (int)keys.size(); k++) taken |= k != anim.key && std::fabs(keys[k].t - at) < 0.005f; if (!taken) { keys[anim.key].t = at; AnimationClip::Sort(c->tracks[i]); for (int k = 0; k < (int)keys.size(); k++) if (keys[k].t == at) anim.key = k; } }
                for (int k = 0; k < (int)t.keys.size(); k++) { const float x = X(t.keys[k].t), r = row * 0.24f; if (x < x0 - 7 || x > x0 + w + 7) continue; const bool sel = anim.track == i && anim.key == k; const ImU32 col = sel ? IM_COL32(255, 200, 100, 255) : over && k == near_ ? IM_COL32_WHITE : IM_COL32(190, 170, 255, 255); if (t.keys[k].ease == AnimationClip::Step) dl->AddRectFilled(ImVec2(x - r * 0.8f, cy - r * 0.8f), ImVec2(x + r * 0.8f, cy + r * 0.8f), col); else dl->AddQuadFilled(ImVec2(x - r, cy), ImVec2(x, cy - r), ImVec2(x + r, cy), ImVec2(x, cy + r), col); }
                ImGui::PopID();
            } else dl->AddRectFilled(ImVec2(X(0), p.y + ruler + 4), ImVec2(X(length), p.y + ruler + row - 4), IM_COL32(120, 200, 200, 90), 4);
            if (clip && clip->tracks.empty()) { ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + ruler + 6)); ImGui::TextDisabled("%s", anim.record ? "Recording: drag the ruler to a moment, then move the object or change any value." : "Press Record and change the object, or add a track."); }
            const float now = X(anim.time); if (now >= x0 - 1 && now <= x0 + w + 1) { const ImU32 col = anim.record ? IM_COL32(240, 80, 70, 255) : IM_COL32(255, 200, 100, 255); dl->AddLine(ImVec2(now, p.y), ImVec2(now, bottom), col, 1.5f); dl->AddTriangleFilled(ImVec2(now - 5, p.y), ImVec2(now + 5, p.y), ImVec2(now, p.y + 8), col); }
            ImGui::SetCursorScreenPos(ImVec2(p.x, bottom)); ImGui::Dummy(ImVec2(1, 1));
            if (animationFocused && !ImGui::GetIO().WantTextInput && anim.track >= 0 && anim.key >= 0 && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) removeKey = anim.key;
            if (removeTrack >= 0) { if (auto* c = EditClip()) { c->tracks.erase(c->tracks.begin() + removeTrack); PutOriginals(false); anim.track = anim.key = -1; } }
            else if (removeKey >= 0) if (auto* c = EditClip(); c && anim.track < (int)c->tracks.size() && removeKey < (int)c->tracks[anim.track].keys.size()) { auto& t = c->tracks[anim.track]; t.keys.erase(t.keys.begin() + removeKey); if (t.keys.empty()) { c->tracks.erase(c->tracks.begin() + anim.track); PutOriginals(false); anim.track = -1; } anim.key = -1; }
            ImGui::EndChild();
            // The chosen key.
            if (clip) {
                ImGui::Separator(); if (anim.track >= 0 && anim.track < (int)clip->tracks.size() && anim.key >= 0 && anim.key < (int)clip->tracks[anim.track].keys.size()) {
                    auto t = clip->tracks[anim.track]; auto k = t.keys[anim.key]; bool changed = false; AnimatedField f; GameObject* o = ChildByPath(*root, t.object); f.kind = AnimatedField::Number; if (o) GetField(*o, t.component, t.field, f);
                    ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(Label(t).c_str()); ImGui::SameLine(); ImGui::SetNextItemWidth(em * 4); float at = k.t; changed |= ImGui::DragFloat("##kt", &at, 0.01f, 0, length, "%.2f s", ImGuiSliderFlags_AlwaysClamp); static const char* const axes[] = { "X %.2f", "Y %.2f", "Z %.2f", "W %.2f" }; static const char* const planes[] = { "XY %.1f\xC2\xB0", "XZ %.1f\xC2\xB0", "YZ %.1f\xC2\xB0", "XW %.1f\xC2\xB0", "YW %.1f\xC2\xB0", "ZW %.1f\xC2\xB0" };
                    if (f.kind == AnimatedField::Color && t.count == 4) { ImGui::SameLine(); ImGui::SetNextItemWidth(em * 14); changed |= ImGui::ColorEdit4("##kv", k.v, ImGuiColorEditFlags_NoAlpha | ImGuiColorEditFlags_Float); } else if (f.kind == AnimatedField::Switch) { bool on = k.v[0] >= 0.5f; ImGui::SameLine(); if (ImGui::Checkbox("On", &on)) { k.v[0] = on; changed = true; } }
                    else for (int i = 0; i < t.count; i++) { ImGui::PushID(i); ImGui::SameLine(0, 3); ImGui::SetNextItemWidth(em * 5); changed |= ImGui::DragFloat("##kv", &k.v[i], t.count == 6 ? 0.5f : 0.02f, f.min, f.max, t.count == 6 ? planes[i] : t.count == 4 ? axes[i] : "%.3f"); ImGui::PopID(); }
                    ImGui::SameLine(); ImGui::SetNextItemWidth(em * 5.5f); changed |= ImGui::Combo("##ease", &k.ease, kEaseNames, 3); ImGui::SetItemTooltip("How the value goes on to the next key"); if (changed) { bool taken = false; for (int i = 0; i < (int)t.keys.size(); i++) taken |= i != anim.key && std::fabs(t.keys[i].t - at) < 0.005f; if (!taken) k.t = at; if (auto* c = EditClip()) { auto& q = c->tracks[anim.track]; q.keys[anim.key] = k; AnimationClip::Sort(q); for (int i = 0; i < (int)q.keys.size(); i++) if (q.keys[i].t == k.t) anim.key = i; anim.shown = true; } }
                } else ImGui::TextDisabled("Click a key to change its value and how it goes on.");
            }
        }
    }
    ImGui::End();
    if (play != Play::Stopped) return;
    if (root && anim.shown) {
        if (anim.playing && length > 0) { anim.time += dt; if (anim.time > length) anim.time = std::fmod(anim.time, length); } anim.time = std::clamp(anim.time, 0.0f, std::max(length, 0.0f));
        ShowAnimation(*root); if (anim.record) Remember(*root); else seen.clear();
    }
    PoseModels(scene);
}
