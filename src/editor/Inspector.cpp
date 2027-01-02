#include "../engine/CppScripts.h"
#include "Editor.h"
#include "ModelBreak.h"
#include "Hints.h"
#include "../engine/Destruction.h"
#include "../engine/Model.h"
#include "../engine/Convex4D.h"
#include "../engine/Script.h"
#include "../engine/Prefabs.h"
#include "../engine/Assets.h"
#include "../engine/Log.h"
#include "Icons.h"
#include "ObjectTools.h"
#include "Widgets.h"
#include "imgui_internal.h"
#include "../engine/CustomShader.h"
#include "Platform.h"
#include "../game/Behaviours.h"
#include <sstream>
#include <filesystem>
#include <set>

namespace {
const char* const kAxisName[4] = { "X", "Y", "Z", "W" };
const ImU32 kAxisColor[4] = { IM_COL32(214, 72, 72, 255), IM_COL32(96, 180, 72, 255), IM_COL32(70, 120, 230, 255), IM_COL32(176, 92, 220, 255) };

// Draws a component's Reflect() description as an editable property grid.
struct InspectorVisitor : Visitor {
    bool changed = false;
    std::function<std::vector<std::string>()> sceneNames;
    std::function<TextureView(const std::string&)> image; std::function<std::string(const std::string&)> importImage;
    std::function<void(const std::string&)> editScript; std::function<void()> newScript; std::function<void(bool, bool)> newShader;
    std::set<std::string> differs;             // fields that the selected objects do not have in common
    std::function<std::string(const char*)> about;       // what is known about a field
    // For the name that was just drawn.
    void Tip(const char* n) {
        if (!ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip) || ImGui::IsItemActive()) return; const std::string t = about ? about(n) : ""; const bool mixed = differs.count(n) > 0; if (t.empty() && !mixed) return;
        if (!ImGui::BeginTooltip()) return; ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26); if (!t.empty()) ImGui::TextUnformatted(t.c_str()); if (mixed) { if (!t.empty()) ImGui::Spacing(); ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "The selected objects differ here. A change sets all of them."); } ImGui::PopTextWrapPos(); ImGui::EndTooltip();
    }
    void Label(const char* n) {
        ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); if (differs.count(n)) { ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "%s", n); } else ImGui::TextUnformatted(n); Tip(n);
        ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-FLT_MIN); ImGui::PushID(n);
    }
    void End(bool c) { changed |= c; ImGui::PopID(); }
    // Numbers also change by dragging their name, which leaves more room for the mouse than the field.
    bool NameDrag(const char* n, ImGuiDataType type, void* v, float speed, const void* min, const void* max, const char* format, ImGuiSliderFlags flags) {
        ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::PushID(n); const ImVec2 p = ImGui::GetCursorScreenPos(); ImGui::InvisibleButton("name", ImVec2(std::max(ImGui::GetContentRegionAvail().x, 4.0f), ImGui::GetFrameHeight()));
        const ImGuiID id = ImGui::GetItemID(); const bool lit = ImGui::IsItemHovered() || ImGui::IsItemActive(), mixed = differs.count(n) > 0; if (lit) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        const bool c = ImGui::DragBehavior(id, type, v, speed, min, max, format, flags); if (c) ImGui::MarkItemEdited(id);
        Tip(n);
        const ImVec2 q(ImGui::GetItemRectMax()); ImGui::PushClipRect(p, q, true); ImGui::GetWindowDrawList()->AddText(ImVec2(p.x, p.y + ImGui::GetStyle().FramePadding.y), mixed ? IM_COL32(255, 204, 102, 255) : lit ? IM_COL32_WHITE : ImGui::GetColorU32(ImGuiCol_Text), n, ImGui::FindRenderedTextEnd(n)); ImGui::PopClipRect();
        ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-FLT_MIN); return c;
    }
    // Without limits min and max are both 0. AlwaysClamp would then hold the value at 0, so it is only for fields that have limits.
    template<class T> static ImGuiSliderFlags Limits(T min, T max) { return min < max ? ImGuiSliderFlags_AlwaysClamp : ImGuiSliderFlags_None; }
    // Short where that says it all; otherwise with enough digits that looking at a value, or moving a large one a little, does not round it.
    static const char* Digits(float v) { char b[32]; snprintf(b, sizeof b, "%.3g", v); return std::fabs(v) < 100 && (float)atof(b) == v ? "%.3g" : std::fabs(v) < 100 ? "%.6g" : "%.7g"; }
    void Float(const char* n, float& v, float speed, float min, float max) override { const bool c = NameDrag(n, ImGuiDataType_Float, &v, speed, &min, &max, Digits(v), Limits(min, max)); End(ImGui::DragFloat("##v", &v, speed, min, max, Digits(v), Limits(min, max)) || c); }
    void Bool(const char* n, bool& v) override { Label(n); End(ImGui::Checkbox("##v", &v)); }
    void Color(const char* n, Vec4& v) override { Label(n); End(ImGui::ColorEdit3("##v", &v.x, ImGuiColorEditFlags_NoInputs)); }
    void Enum(const char* n, int& v, const char* const* names, int count) override { Label(n); End(ImGui::Combo("##v", &v, names, count)); }
    void Text(const char* n, std::string& v) override {
        Label(n); std::vector<char> b(std::max<size_t>(v.size() * 2, 4096)); memcpy(b.data(), v.c_str(), v.size());      // zeros follow
        bool c = ImGui::InputText("##v", b.data(), b.size()); if (c) v = b.data(); End(c);
    }
    void MeshRef(const char* n, std::string& v) override {
        Label(n); bool c = false;
        if (ImGui::BeginCombo("##v", v.c_str(), ImGuiComboFlags_HeightLarge)) {
            for (auto& m : MeshNames()) if (ImGui::Selectable(m.c_str(), m == v)) { v = m; c = true; }
            auto lands = Terrains::List(); if (!lands.empty()) ImGui::SeparatorText("Terrains"); for (auto& n : lands) if (const std::string m = Terrains::MeshOf(n); ImGui::Selectable(m.c_str(), m == v)) { v = m; c = true; }
            auto models = Models::List(); if (!models.empty()) ImGui::SeparatorText("3D models"); for (auto& m : models) if (ImGui::Selectable(m.c_str(), m == v)) { v = m; c = true; }
            ImGui::EndCombo();
        }
        End(c);
    }
    void SceneRef(const char* n, std::string& v) override {
        Label(n); bool c = false;
        if (ImGui::BeginCombo("##v", v.empty() ? "(none)" : v.c_str())) {
            if (ImGui::Selectable("(none)", v.empty())) { v.clear(); c = true; }
            for (auto& s : sceneNames ? sceneNames() : std::vector<std::string>()) if (ImGui::Selectable(s.c_str(), s == v)) { v = s; c = true; }
            ImGui::EndCombo();
        }
        End(c);
    }
    std::function<std::vector<std::string>(bool)> names; std::function<std::string(uint64_t)> nameOf;      // true: collision layers, false: objects of the scene
    void ObjectRef(const char* n, std::string& v) override {
        Label(n); bool c = false; const auto list = names ? names(false) : std::vector<std::string>(); const bool lost = !v.empty() && std::find(list.begin(), list.end(), v) == list.end(); const float b = ImGui::GetFrameHeight(); char t[256]; snprintf(t, sizeof t, "%s", v.c_str());
        ImGui::SetNextItemWidth(std::max(ImGui::GetContentRegionAvail().x - b, 30.0f)); if (lost) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.5f, 0.4f, 1)); if (ImGui::InputTextWithHint("##v", "(none)", t, sizeof t)) { v = t; c = true; } if (lost) ImGui::PopStyleColor(); ImGui::SetItemTooltip(lost ? "There is no object with this name now." : "Drag an object from the Hierarchy to here. If several have this name, the closest one in the Hierarchy counts.");
        if (ImGui::BeginDragDropTarget()) { if (auto* p = ImGui::AcceptDragDropPayload("OBJECT")) { v = nameOf ? nameOf(*(const uint64_t*)p->Data) : ""; c = true; } ImGui::EndDragDropTarget(); }
        ImGui::SameLine(0, 0); if (ImGui::BeginCombo("##list", nullptr, ImGuiComboFlags_NoPreview | ImGuiComboFlags_HeightLarge | ImGuiComboFlags_PopupAlignLeft)) { if (ImGui::Selectable("(none)", v.empty())) { v.clear(); c = true; } for (auto& x : list) if (ImGui::Selectable(x.c_str(), x == v)) { v = x; c = true; } ImGui::EndCombo(); } End(c);
    }
    static std::string PrefabName(const ImGuiPayload* p) { return std::filesystem::u8path((const char*)p->Data).lexically_relative(std::filesystem::u8path(Assets::Root() + "/prefabs")).replace_extension().generic_u8string(); }
    const Scene* scene = nullptr; const GameObject* self = nullptr;        // where references look, and the object that is shown
    void Linked(const char* n, RefBase& r, const char* type, RefBase::Finder find) override {
        Label(n); if (!scene) { ImGui::TextDisabled("-"); End(false); return; } bool c = false; const GameObject* o = scene->Find(r.object); if (o && o->destroyed) o = nullptr; const Component* part = o && find ? find(*o, r.number) : nullptr; static std::vector<std::string> prefabs;
        const auto known = r.prefab.empty() ? std::vector<std::string>() : Prefabs::List(); const bool lost = r.prefab.empty() ? r.object && (!o || (find && !part)) : std::find(known.begin(), known.end(), r.prefab) == known.end();
        auto fits = [&](const std::string& p) { const Json* j = Prefabs::Find(p); if (!j || !find) return j != nullptr; Scene alone; auto* x = alone.Instantiate(*j); return x && find(*x, 0); }; auto take = [&](const std::string& p) { r = {}; r.prefab = p; };
        auto title = [&](const GameObject& x, const Component* k, int number) { std::string t = x.name; if (k) t += std::string(" (") + k->TypeName() + (number ? " " + std::to_string(number + 1) : "") + ")"; return t; };
        const std::string now = lost ? std::string("Missing (") + type + ")" : !r.prefab.empty() ? r.prefab + (find ? std::string(" (") + type + ", prefab)" : " (prefab)") : o ? title(*o, part, r.number) : std::string("None (") + type + ")"; auto choose = [&](uint64_t id, int number) { r = {}; r.object = id; r.number = number; c = true; };
        if (lost) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.5f, 0.4f, 1)); const bool open = ImGui::BeginCombo("##v", now.c_str(), ImGuiComboFlags_HeightLarge); if (lost) ImGui::PopStyleColor();
        if (open) {
            static char search[64]; if (ImGui::IsWindowAppearing()) { prefabs.clear(); for (auto& p : Prefabs::List()) if (fits(p)) prefabs.push_back(p); search[0] = 0; ImGui::SetKeyboardFocusHere(); } ImGui::SetNextItemWidth(-FLT_MIN); ImGui::InputTextWithHint("##search", "Search", search, sizeof search);
            if (ImGui::Selectable("None", !r.object && r.prefab.empty())) choose(0, 0); int shown = 0;
            auto row = [&](const GameObject& x, const Component* k, int number) {
                const std::string t = title(x, k, number); if (*search && !ImStristr(t.c_str(), nullptr, search, nullptr)) return; shown++; ImGui::PushID((int)x.id); ImGui::PushID(number);
                if (ImGui::Selectable(t.c_str(), r.object == x.id && r.number == number)) choose(x.id, number); if (&x == self) { ImGui::SameLine(); ImGui::TextDisabled("this object"); } else if (x.parent) { ImGui::SameLine(); ImGui::TextDisabled("in %s", x.parent->name.c_str()); } ImGui::PopID(); ImGui::PopID(); };
            auto rows = [&](const GameObject& x) { if (x.destroyed) return; if (!find) { row(x, nullptr, 0); return; } for (int i = 0; auto* k = find(x, i); i++) row(x, k, i); };
            if (self) rows(*self); scene->ForEach([&](GameObject& x) { if (&x != self) rows(x); });
            bool first = true; for (auto& p : prefabs) { if (*search && !ImStristr(p.c_str(), nullptr, search, nullptr)) continue; if (first) ImGui::SeparatorText("Prefabs"); first = false; shown++; ImGui::PushID("prefab"); if (ImGui::Selectable(p.c_str(), p == r.prefab)) { take(p); c = true; } ImGui::PopID(); }
            if (!shown) ImGui::TextDisabled(*search ? "Nothing found" : "No object has a %s", type); ImGui::EndCombo();
        }
        else if (find) ImGui::SetItemTooltip(lost ? "The object, the prefab or its %s is gone." : "Drag an object with a %s from the Hierarchy here, or a prefab from the Project panel, or choose one.", type); else ImGui::SetItemTooltip(lost ? "The object or prefab is gone." : "Drag an object from the Hierarchy here, or a prefab from the Project panel, or choose one.");
        if (ImGui::BeginDragDropTarget()) {
            if (auto* p = ImGui::AcceptDragDropPayload("OBJECT")) { const uint64_t id = *(const uint64_t*)p->Data; auto* x = scene->Find(id);
                const GameObject* has = nullptr; std::function<void(const GameObject&)> look = [&](const GameObject& g) { if (has || g.destroyed) return; if (!find || find(g, 0)) { has = &g; return; } for (auto& k : g.children) look(*k); }; if (x) look(*x);      // the object, or the first one below it that has it
                if (has) choose(has->id, 0); else if (x) LOG_WARN("'%s' has no %s, so %s cannot refer to it.", x->name.c_str(), type, n); }
            if (auto* p = ImGui::AcceptDragDropPayload("PREFAB")) { const std::string name = PrefabName(p); if (fits(name)) { take(name); c = true; } else LOG_WARN("The prefab '%s' has no %s on its topmost object, so %s cannot refer to it.", name.c_str(), type, n); }
            ImGui::EndDragDropTarget();
        }
        End(c);
    }
    std::function<std::string(uint64_t)> prefabOf;             // the prefab that an object of the scene is a copy of
    void PrefabRef(const char* n, std::string& v) override {
        Label(n); bool c = false; const auto list = Prefabs::List(); const bool lost = !v.empty() && std::find(list.begin(), list.end(), v) == list.end();
        if (lost) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.5f, 0.4f, 1)); const bool open = ImGui::BeginCombo("##v", v.empty() ? "(none)" : v.c_str(), ImGuiComboFlags_HeightLarge); if (lost) ImGui::PopStyleColor();
        if (open) { if (ImGui::Selectable("(none)", v.empty())) { v.clear(); c = true; } for (auto& x : list) if (ImGui::Selectable(x.c_str(), x == v)) { v = x; c = true; } ImGui::EndCombo(); }
        else ImGui::SetItemTooltip(lost ? "There is no prefab with this name." : "Drag a prefab from the Project panel here, or a copy of one from the Hierarchy.");
        if (ImGui::BeginDragDropTarget()) {
            if (auto* p = ImGui::AcceptDragDropPayload("PREFAB")) { v = PrefabName(p); c = true; }
            if (auto* p = ImGui::AcceptDragDropPayload("OBJECT")) { const std::string from = prefabOf ? prefabOf(*(const uint64_t*)p->Data) : ""; if (!from.empty()) { v = from; c = true; } else LOG_WARN("This object is not a copy of a prefab. Right-click it and choose Save as Prefab first."); }
            ImGui::EndDragDropTarget();
        }
        End(c);
    }
    void LayerRef(const char* n, std::string& v, bool several) override {
        Label(n); bool c = false; const auto list = names ? names(true) : std::vector<std::string>();
        if (ImGui::BeginCombo("##v", v.empty() ? several ? "(none)" : "Default" : v.c_str(), ImGuiComboFlags_HeightLarge)) {
            for (auto& x : list) {
                if (!several) { if (ImGui::Selectable(x.c_str(), x == v || (v.empty() && x == "Default"))) { v = x == "Default" ? "" : x; c = true; } continue; }
                bool on = Collider::Listed(v, x); if (!ImGui::Checkbox(x.c_str(), &on)) continue; std::string r; for (auto& y : list) if (y == x ? on : Collider::Listed(v, y)) r += (r.empty() ? "" : ", ") + y; v = r; c = true;
            }
            static char fresh[64] = ""; ImGui::Separator(); ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10); const bool enter = ImGui::InputTextWithHint("##new", "New layer", fresh, sizeof fresh, ImGuiInputTextFlags_EnterReturnsTrue); ImGui::SameLine(); std::string name = fresh; name.erase(std::remove(name.begin(), name.end(), ','), name.end());
            if ((ImGui::Button("Add") || enter) && !name.empty()) { if (!several) v = name; else if (!Collider::Listed(v, name)) v += (v.empty() ? "" : ", ") + name; fresh[0] = 0; c = true; if (!several) ImGui::CloseCurrentPopup(); } ImGui::EndCombo();
        }
        End(c);
    }
    void ActionRef(const char* n, std::string& v) override {
        Label(n); bool c = false; const bool there = Actions::Exists(v); if (!there) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.5f, 0.4f, 1)); const bool open = ImGui::BeginCombo("##v", v.empty() ? "(none)" : v.c_str(), ImGuiComboFlags_HeightLarge); if (!there) ImGui::PopStyleColor();
        if (open) { for (auto& a : Actions::Project().actions) if (ImGui::Selectable(a.name.c_str(), a.name == v)) { v = a.name; c = true; } ImGui::EndCombo(); }
        ImGui::SetItemTooltip(there ? "Actions and their keys are in Window > Input." : "There is no such action in Window > Input."); End(c);
    }
    bool Interactive() const override { return true; }
    void Keys(const char* n, std::vector<ParticleKey>& v, bool color) override { Label(n); float w = ImGui::GetContentRegionAvail().x; End(color ? GradientEdit("##k", v, w) : CurveEdit("##k", v, ImVec2(w, ImGui::GetFontSize() * 4))); }
    void Int(const char* n, int& v, int min, int max) override { const bool c = NameDrag(n, ImGuiDataType_S32, &v, 0.1f, &min, &max, "%d", Limits(min, max)); End(ImGui::DragInt("##v", &v, 0.1f, min, max, "%d", Limits(min, max)) || c); }
    void ShaderRef(const char* n, std::string& v, bool fullscreen) override {
        Label(n); bool c = false; float b = ImGui::GetFrameHeight() + 4;
        ImGui::SetNextItemWidth(std::max(ImGui::GetContentRegionAvail().x - 2 * (b + 3), 30.0f));
        if (ImGui::BeginCombo("##v", v.empty() ? fullscreen ? "(none)" : "(standard)" : v.c_str(), ImGuiComboFlags_HeightLarge)) {
            if (ImGui::Selectable(fullscreen ? "(none)" : "(standard)", v.empty())) { v.clear(); c = true; }
            for (auto& s : Shaders::List()) if (auto* i = Shaders::Find(s); i && i->fullscreen == fullscreen) if (ImGui::Selectable(s.c_str(), s == v)) { v = s; c = true; }
            ImGui::EndCombo();
        }
        ImGui::SameLine(0, 3); ImGui::BeginDisabled(v.empty()); if (ImGui::Button(ICON_CODE, ImVec2(b, 0)) && editScript) editScript(Shaders::FileName(v)); ImGui::EndDisabled(); ImGui::SetItemTooltip("Edit the shader");
        ImGui::SameLine(0, 3); if (ImGui::Button(ICON_ADD, ImVec2(b, 0))) ImGui::OpenPopup("new"); ImGui::SetItemTooltip("New shader");
        if (ImGui::BeginPopup("new")) {
            if (ImGui::MenuItem(ICON_GRAPH "  Shader Graph...") && newShader) newShader(fullscreen, true);
            if (ImGui::MenuItem(ICON_SHADER "  Shader Code...") && newShader) newShader(fullscreen, false);
            ImGui::EndPopup();
        }
        if (!v.empty()) if (auto* i = Shaders::Find(v); !i || !i->ok || i->fullscreen != fullscreen) {
            std::string why = !i ? "This shader file is missing." : !i->ok ? (Shaders::IsGraph(Shaders::FileName(v)) ? "" : "Line " + std::to_string(i->line) + ": ") + i->error : fullscreen ? "This shader is for materials." : "This shader is for the whole screen.";
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.5f, 0.4f, 1)); ImGui::TextWrapped("%s", why.c_str()); ImGui::PopStyleColor();
        }
        End(c);
    }
    std::function<void(const std::string&)> previewSound; std::function<std::string(const std::string&)> importSound; std::function<bool(const std::string&)> soundPlays;
    void SoundRef(const char* n, std::string& v) override {
        Label(n); bool c = false; const auto list = Sounds::List(); const float b = ImGui::GetFrameHeight() + 4; ImGui::SetNextItemWidth(std::max(ImGui::GetContentRegionAvail().x - 2 * (b + 3), 30.0f));
        if (ImGui::BeginCombo("##v", v.empty() ? "(none)" : v.c_str(), ImGuiComboFlags_HeightLarge)) { if (ImGui::Selectable("(none)", v.empty())) { v.clear(); c = true; } for (auto& x : list) if (ImGui::Selectable(x.c_str(), x == v)) { v = x; c = true; } ImGui::EndCombo(); }
        if (ImGui::BeginDragDropTarget()) { if (auto* p = ImGui::AcceptDragDropPayload("SOUND")) { v = (const char*)p->Data; c = true; } ImGui::EndDragDropTarget(); }
        const bool on = soundPlays && soundPlays(v); ImGui::SameLine(0, 3); ImGui::BeginDisabled(v.empty()); if (ImGui::Button(on ? ICON_STOP : ICON_PLAY, ImVec2(b, 0)) && previewSound) previewSound(v); ImGui::EndDisabled(); ImGui::SetItemTooltip(on ? "Stop" : "Listen to it");
        ImGui::SameLine(0, 3); if (ImGui::Button(ICON_FOLDER, ImVec2(b, 0)) && importSound) { std::string f = Platform::OpenSound(); if (!f.empty()) f = importSound(f); if (!f.empty()) { v = f; c = true; } } ImGui::SetItemTooltip("Import a sound file");
        if (!v.empty() && std::find(list.begin(), list.end(), v) == list.end()) ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "This sound is missing."); End(c);
    }
    std::vector<std::string> modelClips;       // of the object that is shown
    void ClipRef(const char* n, std::string& v, bool model) override {
        Label(n); bool c = false; const auto list = model ? modelClips : Animations::List(); ImGui::BeginDisabled(model && list.empty() && v.empty());
        if (ImGui::BeginCombo("##v", v.empty() ? model && list.empty() ? "(the model has none)" : "(none)" : v.c_str(), ImGuiComboFlags_HeightLarge)) { if (ImGui::Selectable("(none)", v.empty())) { v.clear(); c = true; } for (auto& x : list) if (ImGui::Selectable(x.c_str(), x == v)) { v = x; c = true; } ImGui::EndCombo(); }
        ImGui::EndDisabled(); if (!v.empty() && std::find(list.begin(), list.end(), v) == list.end()) ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "This animation is missing."); End(c);
    }
    void StatesRef(const char* n, std::string& v) override {
        Label(n); bool c = false; const auto list = StateMachines::List(); if (ImGui::BeginCombo("##v", v.empty() ? "(none)" : v.c_str(), ImGuiComboFlags_HeightLarge)) { if (ImGui::Selectable("(none)", v.empty())) { v.clear(); c = true; } for (auto& x : list) if (ImGui::Selectable(x.c_str(), x == v)) { v = x; c = true; } ImGui::EndCombo(); }
        if (!v.empty() && std::find(list.begin(), list.end(), v) == list.end()) ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "These states are missing."); End(c);
    }
    void MaterialRef(const char* n, std::string& v) override {
        Label(n); bool c = false;
        if (ImGui::BeginCombo("##v", v.empty() ? "(own look)" : v.c_str(), ImGuiComboFlags_HeightLarge)) {
            if (ImGui::Selectable("(own look)", v.empty())) { v.clear(); c = true; }
            for (auto& m : Materials::List()) if (ImGui::Selectable(m.c_str(), m == v)) { v = m; c = true; }
            ImGui::EndCombo();
        }
        if (ImGui::BeginDragDropTarget()) { if (auto* p = ImGui::AcceptDragDropPayload("MATERIAL")) { v = (const char*)p->Data; c = true; } ImGui::EndDragDropTarget(); }
        End(c);
    }
    void TextureRef(const char* n, std::string& v) override {
        Label(n); bool c = false; float h = ImGui::GetFrameHeight();
        if (TextureView t = image ? image(v) : TextureView(); t.raw) {
            ImGui::Image((ImTextureID)(intptr_t)t.raw, ImVec2(h, h));
            if (ImGui::BeginItemTooltip()) { ImGui::Image((ImTextureID)(intptr_t)t.raw, ImVec2(h * 8, h * 8 * t.height / t.width)); ImGui::Text("%d x %d", t.width, t.height); ImGui::EndTooltip(); }
            ImGui::SameLine(0, 3);
        }
        ImGui::SetNextItemWidth(std::max(ImGui::GetContentRegionAvail().x - h - 7, 30.0f));
        if (ImGui::BeginCombo("##v", v.empty() ? "(none)" : v.c_str(), ImGuiComboFlags_HeightLarge)) {
            if (ImGui::Selectable("(none)", v.empty())) { v.clear(); c = true; }
            for (auto& t : Textures::List()) if (ImGui::Selectable(t.c_str(), t == v)) { v = t; c = true; }
            ImGui::EndCombo();
        }
        if (ImGui::BeginDragDropTarget()) { if (auto* p = ImGui::AcceptDragDropPayload("TEXTURE")) { v = (const char*)p->Data; c = true; } ImGui::EndDragDropTarget(); }
        ImGui::SameLine(0, 3);
        if (ImGui::Button(ICON_FOLDER, ImVec2(h + 4, 0)) && importImage) { std::string f = Platform::OpenImage(); if (!f.empty()) f = importImage(f); if (!f.empty()) { v = f; c = true; } }
        ImGui::SetItemTooltip("Import an image");
        End(c);
    }
    // Shows a surface. The default grey would dim a newly chosen image, so it becomes white.
    void Look(Surface& s) { std::string before = s.texture; s.Reflect(*this); BrightenForTexture(s, before); }
    static void BrightenForTexture(Surface& s, const std::string& before) { Vec4 d = s.color - Surface().color; if (before.empty() && !s.texture.empty() && Dot(d, d) < 1e-6f) s.color = { 1, 1, 1, 1 }; }
    void ScriptRef(const char* n, std::string& v) override {
        Label(n); bool c = false; float b = ImGui::GetFrameHeight() + 4;
        ImGui::SetNextItemWidth(std::max(ImGui::GetContentRegionAvail().x - 2 * (b + 3), 30.0f));
        if (ImGui::BeginCombo("##v", v.empty() ? "(none)" : v.c_str())) {
            for (auto& s : Scripts::List()) if (ImGui::Selectable(s.c_str(), s == v)) { v = s; c = true; }
            ImGui::EndCombo();
        }
        if (ImGui::BeginDragDropTarget()) { if (auto* p = ImGui::AcceptDragDropPayload("SCRIPT")) { v = (const char*)p->Data; c = true; } ImGui::EndDragDropTarget(); }
        ImGui::SameLine(0, 3); ImGui::BeginDisabled(v.empty()); if (ImGui::Button(ICON_CODE, ImVec2(b, 0)) && editScript) editScript(v); ImGui::EndDisabled(); ImGui::SetItemTooltip("Edit the script");
        ImGui::SameLine(0, 3); if (ImGui::Button(ICON_ADD, ImVec2(b, 0)) && newScript) newScript(); ImGui::SetItemTooltip("New script");
        End(c);
    }
    void Properties(std::vector<ScriptProperty>& list) override {
        ImGui::PushID("properties");
        for (auto& p : list) switch (p.type) {
            case ScriptProperty::Number: Float(p.name.c_str(), p.number, p.min < p.max ? (p.max - p.min) / 300 : 0.05f, p.min, p.max); break;
            case ScriptProperty::Color: Color(p.name.c_str(), p.vec); break;
            case ScriptProperty::Texture: TextureRef(p.name.c_str(), p.text); break;
            case ScriptProperty::Prefab: PrefabRef(p.name.c_str(), p.text); break;
            case ScriptProperty::Bool: Bool(p.name.c_str(), p.flag); break;
            case ScriptProperty::String: Text(p.name.c_str(), p.text); break;
            case ScriptProperty::Vector: Vector(p.name.c_str(), p.vec, 0.05f); break;
        }
        ImGui::PopID();
    }
    int cell = -1; bool grabbed = false;       // which of the cells changed, and whether one was taken hold of
    bool Cells(float* v, int first, int count, const char* const* names, float speed, const char* fmt) {
        bool c = false; float gap = 3, w = (ImGui::GetContentRegionAvail().x - gap * (count - 1)) / count;
        for (int i = 0; i < count; i++) {
            if (i) ImGui::SameLine(0, gap);
            ImGui::PushID(first + i); ImGui::SetNextItemWidth(std::max(w, 10.0f));
            if (ImGui::DragFloat("##c", v + i, speed, 0, 0, fmt)) { c = true; cell = first + i; } grabbed |= ImGui::IsItemActivated();
            ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddRectFilled(a, ImVec2(a.x + 3, b.y), names ? IM_COL32(150, 130, 90, 255) : kAxisColor[i], 1);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", names ? names[i] : kAxisName[i]);
            ImGui::PopID();
        }
        return c;
    }
    void Vector(const char* n, Vec4& v, float speed) override { Label(n); End(Cells(&v.x, 0, 4, nullptr, speed, "%.2f")); }
    void Planes(const char* n, Angles6& v) override {
        Label(n);
        bool a = Cells(v.a, 0, 3, kPlaneNames, 0.5f, "%.1f°"), b = Cells(v.a + 3, 3, 3, kPlaneNames + 3, 0.5f, "%.1f°");
        End(a || b);
    }
};
bool BeginProps() {
    if (!ImGui::BeginTable("props", 2, ImGuiTableFlags_SizingStretchProp)) return false;
    ImGui::TableSetupColumn("n", 0, 0.36f); ImGui::TableSetupColumn("v", 0, 0.64f);
    return true;
}
}

bool DrawFields(const std::function<void(Visitor&)>& reflect) { InspectorVisitor v; if (BeginProps()) { reflect(v); ImGui::EndTable(); } return v.changed; }

bool ScaleField(const std::vector<Vec4*>& all, bool& lock, bool differs) {
    static std::vector<Vec4> from;             // the sizes when the field was taken hold of. Without them the proportions would be lost on the way through 0
    InspectorVisitor v; v.about = Hints::ForObject; if (differs) v.differs.insert("Scale"); std::vector<Vec4> now; for (auto* s : all) now.push_back(*s); v.Label("Scale");
    const float b = ImGui::GetFrameHeight(); ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, ImGui::GetStyle().FramePadding.y)); if (ImGui::Button(lock ? ICON_LOCK "###lock" : ICON_UNLOCK "###lock", ImVec2(b, b))) lock = !lock; ImGui::PopStyleVar(); ImGui::SetItemTooltip(lock ? "Locked: the four axes grow and shrink together.\nClick to change them one by one." : "Click to keep the proportions: a change of one axis then changes all four."); ImGui::SameLine(0, 3);
    Vec4 shown = *all[0]; const bool c = v.Cells(&shown.x, 0, 4, nullptr, 0.02f, "%.2f"); if (v.grabbed || from.size() != all.size()) from = now;
    if (c) for (size_t i = 0; i < all.size(); i++) {
        const float to = shown[v.cell], was = from[i][v.cell]; Vec4& s = *all[i];
        if (!lock) s[v.cell] = to; else if (was != 0) { s = from[i] * (to / was); s[v.cell] = to; } else if (Dot(from[i], from[i]) == 0) s = Vec4(to, to, to, to); else s[v.cell] = to;
    }
    v.End(c); return c;
}

// The fields of a material file. Changes show at once and are saved when the edit is finished.
bool Editor::EditMaterial(const std::string& name) {
    Surface* s = Materials::Find(name);
    if (!s) { ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "The material '%s' is missing or damaged.", name.c_str()); return false; }
    std::string before = Materials::Text(*s); InspectorVisitor v; v.about = Hints::ForLook;
    v.image = [this](const std::string& n) { return renderer->Texture(n); }; v.importImage = [this](const std::string& p) { return ImportImage(p); };
    v.editScript = [this](const std::string& f) { OpenScriptFile(f); }; v.newShader = [this](bool full, bool graph) { OpenNewShader(full, graph); };
    ImGui::PushID(name.c_str()); if (BeginProps()) { v.Look(*s); ImGui::EndTable(); } ImGui::PopID();
    if (v.changed) MaterialChanged(name, before);
    return v.changed;
}

void Editor::InspectorPanel() {
    if (!ImGui::Begin("Inspector")) { ImGui::End(); return; }
    InspectorVisitor v;
    v.previewSound = [this](const std::string& n) { PreviewSound(n); }; v.importSound = [this](const std::string& p) { return ImportSound(p); }; v.soundPlays = [this](const std::string& n) { return n == previewedSound && Audio::IsPlaying(previewVoice); };
    v.sceneNames = [this] { std::vector<std::string> n; for (auto& p : SceneFiles()) n.push_back(SceneName(p)); return n; };
    v.editScript = [this](const std::string& n) { OpenScriptFile(n); }; v.newScript = [this] { OpenNewScript(true); }; v.newShader = [this](bool full, bool graph) { OpenNewShader(full, graph); };
    v.image = [this](const std::string& n) { return renderer->Texture(n); }; v.importImage = [this](const std::string& p) { return ImportImage(p); };
    v.nameOf = [this](uint64_t id) { auto* x = scene.Find(id); return x ? x->name : std::string(); };
    v.prefabOf = [this](uint64_t id) { auto* x = scene.Find(id); auto* top = x ? CopyOf(*x) : nullptr; return top ? top->prefab : std::string(); };
    v.names = [this](bool layers) {
        if (layers) return LayerNames(); std::vector<std::string> r; scene.ForEach([&](GameObject& x) { if (std::find(r.begin(), r.end(), x.name) == r.end()) r.push_back(x.name); }); std::sort(r.begin(), r.end()); return r;
    };
    if (AssetInspector()) { ImGui::End(); return; }
    GameObject* o = Primary();
    if (!o && !selectedMaterial.empty()) {
        ImGui::SeparatorText((ICON_MATERIAL "  " + selectedMaterial).c_str());
        int n = MaterialUsers(selectedMaterial); ImGui::TextDisabled("Used by %d object%s in this scene", n, n == 1 ? "" : "s");
        EditMaterial(selectedMaterial); ImGui::End(); return;
    }
    if (!o && InPrefab()) { ImGui::SeparatorText("Prefab"); ImGui::TextWrapped("Select an object of '%s' in the Hierarchy or Scene view to edit it.", PrefabName(scenePath).c_str()); ImGui::End(); return; }
    if (!o) {
        ImGui::SeparatorText("Scene");
        v.about = Hints::ForScene; if (BeginProps()) { v.Text("Name", scene.name); scene.env.Reflect(v); ImGui::EndTable(); }
        ImGui::Spacing();
        ImGui::TextWrapped("Select an object in the Hierarchy or Scene view to edit it.");
        if (v.changed) Changed();
        ImGui::End();
        return;
    }
    // With several objects selected, the last one is shown and every change to it is made to the others as well.
    std::vector<GameObject*> others; for (auto id : selection) if (auto* x = scene.Find(id); x && x != o) others.push_back(x);
    ImGui::PushID((int)o->id);
    if (ImGui::Checkbox("##active", &o->active)) { for (auto* x : others) x->active = o->active; v.changed = true; }
    ImGui::SameLine(); ImGui::SetNextItemWidth(-FLT_MIN);
    char name[128]; snprintf(name, sizeof name, "%s", o->name.c_str());
    if (ImGui::InputText("##name", name, sizeof name)) { o->name = name; for (auto* x : others) x->name = name; v.changed = true; }
    if (!others.empty()) { ImGui::TextDisabled("%d objects selected. Changes are made to all.", (int)others.size() + 1); ImGui::SetItemTooltip("The values are those of '%s', which was selected last.\nNames in yellow: the objects differ there.", o->name.c_str()); }
    else PrefabHeader(*o);
    if (TagAndLayer(*o, others)) v.changed = true;

    if (ImGui::CollapsingHeader("Transform 4D", ImGuiTreeNodeFlags_DefaultOpen) && BeginProps()) {
        const Transform4 before = o->transform; auto differ = [&](const char* name, auto same) { for (auto* x : others) if (!same(x->transform)) v.differs.insert(name); };
        differ("Position", [&](const Transform4& t) { const Vec4 d = t.position - before.position; return Dot(d, d) < 1e-8f; }); differ("Scale", [&](const Transform4& t) { const Vec4 d = t.scale - before.scale; return Dot(d, d) < 1e-8f; }); differ("Rotation", [&](const Transform4& t) { for (int i = 0; i < 4; i++) { const Vec4 d = t.rotation.Col(i) - before.rotation.Col(i); if (Dot(d, d) > 1e-6f) return false; } return true; });
        v.about = Hints::ForObject; v.Vector("Position", o->transform.position, 0.05f); v.about = nullptr;
        // Angles are derived from the rotation matrix. While a field is being dragged keep the typed
        // values, because several angle sets can describe the same rotation.
        static uint64_t cachedId = 0; static Angles6 cached;
        Mat4 m = FromAngles(cached); float diff = 0;
        for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) diff = std::max(diff, std::fabs(m[i][j] - o->transform.rotation[i][j]));
        if (cachedId != o->id || diff > 1e-3f) { cached = ToAngles(o->transform.rotation); cachedId = o->id; }
        InspectorVisitor r; r.about = Hints::ForObject; r.differs = v.differs; const Angles6 turned = cached; r.Planes("Rotation", cached);
        if (r.changed) { for (auto* x : others) { Angles6 a = ToAngles(x->transform.rotation); for (int i = 0; i < 6; i++) if (cached.a[i] != turned.a[i]) a.a[i] = cached.a[i]; x->transform.rotation = FromAngles(a); } o->transform.rotation = FromAngles(cached); v.changed = true; }
        std::vector<Vec4*> sizes{ &o->transform.scale }; for (auto* x : others) sizes.push_back(&x->transform.scale); if (ScaleField(sizes, lockScale, v.differs.count("Scale") > 0)) v.changed = true;
        ImGui::EndTable(); v.differs.clear(); for (auto* x : others) for (int i = 0; i < 4; i++) { if (o->transform.position[i] != before.position[i]) x->transform.position[i] = o->transform.position[i]; }
        const bool whole = o->whole; const float wholeFrom = o->wholeFrom, wholeTo = o->wholeTo;
        // The range is kept relative to the object, so it moves along; people think in the W of the scene, so that is what they edit.
        if (ImGui::Checkbox("Seen Whole", &o->whole)) { if (o->whole && o->wholeFrom == 0 && o->wholeTo == 0) { o->wholeFrom = -2; o->wholeTo = 2; } v.changed = true; }
        ImGui::SetItemTooltip("Between two W values this object and everything below it shows its full size.\nFurther away it shrinks as usual. Collisions follow what you see.");
        auto* above = o->parent ? o->parent->WholeSource() : nullptr;
        if (o->whole) {
            const float at = o->WorldPosition().w, here = camPos.w, gap = ImGui::GetStyle().ItemInnerSpacing.x, w = (ImGui::GetContentRegionAvail().x - gap * 3 - ImGui::CalcTextSize("Here").x - ImGui::GetStyle().FramePadding.x * 2) / 2;
            float from = at + o->wholeFrom, to = at + o->wholeTo; bool edited = false;
            ImGui::SetNextItemWidth(w); edited |= ImGui::DragFloat("##from", &from, 0.05f, -1000, to, "from W %.2f", ImGuiSliderFlags_AlwaysClamp); ImGui::SameLine(0, gap);
            ImGui::SetNextItemWidth(w); edited |= ImGui::DragFloat("##to", &to, 0.05f, from, 1000, "to W %.2f", ImGuiSliderFlags_AlwaysClamp); ImGui::SameLine(0, gap);
            if (ImGui::Button("Here")) { const float half = (to - from) / 2; from = here - half; to = here + half; edited = true; } ImGui::SetItemTooltip("Centers the range on the W you are looking at now (%.2f)", here);
            if (edited) { o->wholeFrom = from - at; o->wholeTo = std::max(from, to) - at; v.changed = true; }
        }
        else if (above) ImGui::TextDisabled("Seen whole with %s, W %.2f to %.2f", above->name.c_str(), above->WorldPosition().w + above->wholeFrom, above->WorldPosition().w + above->wholeTo);
        if (o->whole != whole || o->wholeFrom != wholeFrom || o->wholeTo != wholeTo) for (auto* x : others) { x->whole = o->whole; x->wholeFrom = o->wholeFrom; x->wholeTo = o->wholeTo; }
    }
    int remove = -1; std::string paste;
    for (int i = 0; i < (int)o->components.size(); i++) {
        Component& c = *o->components[i];
        ImGui::PushID(i);
        bool keep = true;
        std::vector<Component*> same; for (auto* x : others) if (auto* k = ObjectTools::Like(*x, *o, c)) same.push_back(k);
        std::string title = c.TypeName(); if (same.size() < others.size()) title += "  (" + std::to_string(same.size() + 1) + " of " + std::to_string(others.size() + 1) + ")"; title += "###" + std::string(c.TypeName());
        const bool show = showComponent && showComponent == o->components[i].get(); if (show) { ImGui::SetNextItemOpen(true); showComponent = nullptr; }
        bool open = ImGui::CollapsingHeader(title.c_str(), &keep, ImGuiTreeNodeFlags_DefaultOpen); if (show) ImGui::SetScrollHereY(0);
        if (!keep) remove = i;
        const bool ours = CppScripts::Loaded() && std::find(CppScripts::Types().begin(), CppScripts::Types().end(), c.TypeName()) != CppScripts::Types().end(), lost = dynamic_cast<MissingComponent*>(&c) != nullptr;
        if (ImGui::BeginPopupContextItem("code")) {
            const std::string text = ImGui::GetClipboardText() ? ImGui::GetClipboardText() : "", type = ObjectTools::CopiedType(text);
            if (ImGui::MenuItem("Copy Component", nullptr, false, !lost)) ImGui::SetClipboardText(ObjectTools::CopyComponent(c, scenePath).c_str());
            if (ImGui::MenuItem("Paste Values", nullptr, false, type == c.TypeName())) { ObjectTools::PasteValues(c, text, scenePath); for (auto* k : same) ObjectTools::PasteValues(*k, text, scenePath); v.changed = true; } ImGui::SetItemTooltip("Gives this component the values of the copied one. Both have to be of the same kind.");
            if (ImGui::MenuItem(type.empty() ? "Paste as New Component" : ("Paste " + type + " as New").c_str(), nullptr, false, !type.empty())) paste = text;
            if (!dynamic_cast<LuaScript*>(&c)) { ImGui::Separator();
            const bool source = ours || lost || Code::HasSource(home); if (ImGui::MenuItem("Edit C++ Code", nullptr, false, source)) EditCode(c.TypeName(), false); if (ImGui::MenuItem("Show C++ Declaration", nullptr, false, source)) EditCode(c.TypeName(), true); if (!source) ImGui::TextDisabled("This editor runs without its source code"); } ImGui::EndPopup();
        }
        if (lost && open) { ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.8f, 0.4f, 1)); ImGui::TextWrapped("%s", cpp.builder.Running() ? "Is being compiled..." : Code::FindScript(assetDir + "/scripts", c.TypeName()).line ? "This C++ script does not compile right now. The Console says why. Its values are kept." : "There is no component with this name any more. Its values are kept."); ImGui::PopStyleColor(); }
        auto* lua = dynamic_cast<LuaScript*>(&c); bool before = v.changed; v.changed = false;
        if (lua && !lua->script.empty()) lua->SyncProperties();
        Json was; if (!same.empty()) { was = ObjectTools::FieldsOf(c); if (same.size() <= 50) for (auto* k : same) { const Json theirs = ObjectTools::FieldsOf(*k); for (auto& [key, value] : was.obj) { auto* t = theirs.Find(key.c_str()); if (!t || t->Dump() != value.Dump()) v.differs.insert(key == "enabled" ? "Enabled" : key); } } }
        std::string script = lua ? lua->script : ""; auto* animator = dynamic_cast<Animator*>(&c); if (animator) v.modelClips = animator->ModelClips();
        auto* look = dynamic_cast<Drawable*>(&c); std::string texture = look ? look->texture : "";
        v.scene = &scene; v.self = o;
        if (open && BeginProps()) { v.about = [&c](const char* n) { return Hints::For(c, n); }; v.Bool("Enabled", c.enabled); c.Reflect(v); v.about = nullptr; ImGui::EndTable(); }
        if (lua && v.changed) { if (lua->script != script) { lua->SyncProperties(); lua->Restart(); } else lua->ApplyProperties(); }
        if (look && v.changed) InspectorVisitor::BrightenForTexture(*look, texture);
        if (look && open) {
            if (dynamic_cast<ParticleSystem*>(&c) && ImGui::Button(ICON_PARTICLES "  Open Particle Editor", ImVec2(-FLT_MIN, 0))) { focusTab = "Particles"; focusDelay = 1; }
            if (look->material.empty()) { if (ImGui::Button(ICON_MATERIAL "  Save as Material...", ImVec2(-FLT_MIN, 0))) OpenNewMaterial(o->id); ImGui::SetItemTooltip("Put this look into a file that other objects can use"); }
            else {
                ImGui::SeparatorText((ICON_MATERIAL "  " + look->material).c_str());
                int n = MaterialUsers(look->material); ImGui::TextDisabled(n == 1 ? "Used by this object only" : "Shared by %d objects", n);
                ImGui::SameLine(); if (ImGui::SmallButton("Make Unique")) { look->MakeUnique(); v.changed = true; } ImGui::SetItemTooltip("Copy the look into this object, detached from the material");
                if (!look->material.empty()) EditMaterial(look->material);
            }
        }
        if (dynamic_cast<Humanoid*>(&c) && open) if (auto* r = o->Get<MeshRenderer>(); r && Models::Find(r->mesh)) if (ImGui::Button("Humanoid Setup...", ImVec2(-FLT_MIN, 0))) OpenRig(r->mesh.substr(0, r->mesh.find('#')));
        if (animator && open) { if (ImGui::Button(ICON_ANIMATION "  Open Animation Panel", ImVec2(-FLT_MIN, 0))) { focusTab = "Animation"; focusDelay = 1; } if (ImGui::Button(ICON_GRAPH "  Animation States", ImVec2(-FLT_MIN, 0))) { if (animator->states.empty()) { focusTab = "States"; focusDelay = 1; } else OpenStates(animator->states); } if (o->Get<Rigidbody>() && !animator->objectClip.empty()) ImGui::TextWrapped("The Rigidbody moves this object as well. If the animation changes its place, put them on different objects."); }
        v.differs.clear(); if (v.changed && !same.empty()) { const Json now = ObjectTools::FieldsOf(c); for (auto* k : same) ObjectTools::Change(*k, was, now); }
        v.changed |= before;
        if (lua && open && !lua->script.empty()) if (auto& i2 = Scripts::Inspect(lua->script); !i2.ok) { ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.45f, 0.4f, 1)); ImGui::TextWrapped("%s", i2.error.c_str()); ImGui::PopStyleColor(); }
        if (auto* r = dynamic_cast<MeshRenderer*>(&c); open && r && (r->mesh == "Terrain" || Terrains::Is(r->mesh))) {
            ImGui::BeginDisabled(play != Play::Stopped); if (ImGui::Button(r->mesh == "Terrain" ? "Make It Editable" : "Sculpt", ImVec2(-FLT_MIN, 0))) { if (r->mesh == "Terrain") pending = [this, id = o->id] { if (auto* g = scene.Find(id)) OwnTerrain(*g); }; else tool = Tool::Sculpt; focusTab = "Scene"; focusDelay = 1; } ImGui::EndDisabled();
            ImGui::SetItemTooltip("%s", r->mesh == "Terrain" ? "The built-in terrain is a formula. This makes a file with the same hills for this object, which can be shaped." : "Shape the ground with brushes in the Scene view (T)");
        }
        if (auto* d = dynamic_cast<Carvable*>(&c); open && d) {
            const std::string why = Carvable::Problem(*o); if (!why.empty()) { ImGui::PushTextWrapPos(0); ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "%s", why.c_str()); ImGui::PopTextWrapPos(); }
            else if (!o->Get<Collider>()) ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "Add a Collider, so that it can be hit."); else if (play != Play::Stopped) ImGui::TextDisabled("%d holes", d->Holes());
        }
        if (auto* d = dynamic_cast<Destructible*>(&c); open && d) {
            auto* r = o->Get<MeshRenderer>(); const bool can = r && CanBreak(r->mesh); if (d->pieces.empty()) ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), can ? "It has no pieces yet." : "It has no pieces. They can be made of 3D models and tesseracts.");
            if (const std::string model = WholeOf(*o); !model.empty()) {
                ImGui::PushTextWrapPos(0); ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "This object is made of the pieces themselves. They hold together until it breaks, but it costs more to draw, and its Collider has to be fitted by hand."); ImGui::PopTextWrapPos();
                ImGui::BeginDisabled(play != Play::Stopped || InPrefab()); if (ImGui::Button("Use the Whole Model", ImVec2(-FLT_MIN, 0))) makeWhole = o->id; ImGui::EndDisabled(); ImGui::SetItemTooltip("Puts '%s' in its place, with a Collider of its shape. Place, size and the other components stay.", model.c_str());
            }
            if (!o->Get<Collider>() && d->breakSpeed > 0) ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "Add a Collider, so that it can be hit.");
            ImGui::BeginDisabled(!can || play != Play::Stopped); if (ImGui::Button(d->pieces.empty() ? "Bake Pieces..." : "Bake Pieces Again...", ImVec2(-FLT_MIN, 0))) OpenBreak(r->mesh, o); ImGui::EndDisabled();
        }
        if (auto* j = dynamic_cast<Joint*>(&c); open && j) {
            const GameObject* g = scene.FindNear(*o, j->to); auto moves = [](const GameObject& x) { auto* rb = x.Get<Rigidbody>(); return rb && rb->enabled && !rb->kinematic; };
            if (!moves(*o) && !(g && moves(*g))) ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "Nothing moves here: add a Rigidbody."); else if (g && moves(*g) && o->IsDescendantOf(g)) ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "Do not put it below the object it is held to: it would be moved twice.");
        }
        if (auto* col = dynamic_cast<Collider*>(&c); open && col && (col->shape == Collider::Hyperbox || col->shape == Collider::Hypersphere)) {
            static float margin = 0; const float em = ImGui::GetFontSize(); ImGui::SetNextItemWidth(em * 8); ImGui::DragFloat("##margin", &margin, 0.01f, 0, 100, "margin %.2f", ImGuiSliderFlags_AlwaysClamp); ImGui::SetItemTooltip("How much larger than the mesh it gets on every side");
            ImGui::SameLine(); if (ImGui::Button("Fit to Mesh", ImVec2(-FLT_MIN, 0))) { bool any = ObjectTools::FitCollider(*o, *col, margin); for (size_t k = 0; k < same.size(); k++) if (auto* other = dynamic_cast<Collider*>(same[k])) any |= ObjectTools::FitCollider(*other->owner, *other, margin); if (any) v.changed = true; else LOG_WARN("'%s' and the objects below it have no mesh that the Collider could fit", o->name.c_str()); }
            ImGui::SetItemTooltip("Sets Center and %s, so that it encloses this object and everything below it", col->shape == Collider::Hyperbox ? "Size" : "Radius");
        }
        if (auto* col = dynamic_cast<Collider*>(&c); open && col && col->enabled && col->isTrigger) if (auto* solid = ObjectTools::SolidBelow(*o)) {
            ImGui::PushTextWrapPos(0); ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "'%s' below this object has a solid Collider. Things can go through this one, but still bump into that one.", solid->name.c_str()); ImGui::PopTextWrapPos();
            if (ImGui::SmallButton("Show It")) pending = [this, id = solid->id] { Select(id); };
        }
        if (auto* col = dynamic_cast<Collider*>(&c); open && col && col->shape == Collider::Plane) {
            ImGui::PushTextWrapPos(0); ImGui::TextDisabled("Goes on forever, along W too. Everything below it is solid. Turn the object to tilt it; Size and Radius do not count.");
            if (auto* rb = o->Get<Rigidbody>(); rb && rb->enabled) ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "A plane never falls or gets pushed: its Rigidbody does nothing."); ImGui::PopTextWrapPos();
        }
        if (auto* col = dynamic_cast<Collider*>(&c); open && col && col->shape == Collider::Convex) {
            auto* mr = o->Get<MeshRenderer>();
            if (!mr) ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "Add a MeshRenderer: its mesh defines the shape.");
            else if (auto* set = GetConvexSet(mr->mesh)) ImGui::TextDisabled("Made of %d convex parts", (int)set->parts.size());
            else if (!GetConvexShape(mr->mesh)) ImGui::TextWrapped("%s has no solid shape, so a hypersphere with the given Radius is used instead.", mr->mesh.c_str());
        }
        ImGui::PopID();
    }
    if (!paste.empty()) { PasteComponent(paste); v.changed = true; }
    if (remove >= 0) { for (auto* x : others) if (auto* k = ObjectTools::Like(*x, *o, *o->components[remove])) x->components.erase(std::find_if(x->components.begin(), x->components.end(), [&](auto& c) { return c.get() == k; })); o->components.erase(o->components.begin() + remove); v.changed = true; }

    ImGui::Spacing();
    if (ImGui::Button(ICON_ADD "  Add Component", ImVec2(-FLT_MIN, 0))) ImGui::OpenPopup("add");
    if (ImGui::BeginPopup("add")) {
        static char find[64] = ""; static int at = 0; const float em = ImGui::GetFontSize(); if (ImGui::IsWindowAppearing()) { find[0] = 0; at = 0; ImGui::SetKeyboardFocusHere(); }
        ImGui::SetNextItemWidth(em * 18); const std::string before = find; const bool enter = ImGui::InputTextWithHint("##find", ICON_SEARCH "  Search", find, sizeof find, ImGuiInputTextFlags_EnterReturnsTrue); if (before != find) at = 0;
        // A name without its spaces, so that "rigid body" finds Rigidbody. All words have to be there, in the name or the category.
        auto plain = [](const std::string& s) { std::string r; for (char c : s) if (c != ' ' && c != '_') r += (char)tolower((unsigned char)c); return r; };
        std::vector<std::string> words; { std::istringstream in(find); std::string w; while (in >> w) words.push_back(plain(w)); } const std::string whole = plain(find); const bool searching = !words.empty();
        struct Item { std::string label, category; const ComponentType* type; std::string script; int rank; }; std::vector<Item> items;
        auto offer = [&](const std::string& name, const std::string& label, const char* category, const ComponentType* type) {
            const std::string n = plain(name), all = n + " " + plain(category); int rank = 3; if (searching) { if (n.find(whole) == std::string::npos) for (auto& w : words) if (all.find(w) == std::string::npos) return; rank = n == whole ? 0 : n.rfind(whole, 0) == 0 ? 1 : n.find(whole) != std::string::npos ? 2 : 3; }
            items.push_back({ label, category, type, type ? "" : name, rank }); };
        std::vector<std::string> groups{ "Rendering", "Animation", "Sound", "Physics", "Multiplayer", "UI", "Scripts" }; for (auto& t : ComponentTypes()) if (std::find(groups.begin(), groups.end(), t.category) == groups.end()) groups.push_back(t.category);      // none may be missing
        for (auto& cat : groups) for (auto& t : ComponentTypes()) if (t.category == cat) offer(t.name, t.name, cat.c_str(), &t);
        for (auto& n : Scripts::List()) offer(n, ICON_CODE "  " + n, "Your Scripts", nullptr); if (searching) std::stable_sort(items.begin(), items.end(), [](auto& a, auto& b) { return a.rank < b.rank; });       // the best one first
        const int count = (int)items.size(), step = searching ? (int)ImGui::IsKeyPressed(ImGuiKey_DownArrow) - (int)ImGui::IsKeyPressed(ImGuiKey_UpArrow) : 0; at = std::clamp(at + step, 0, std::max(count - 1, 0)); int chosen = searching && enter && count ? at : -1;
        ImGui::BeginChild("list", ImVec2(em * 18, em * 22)); std::string group;
        for (int i = 0; i < count; i++) {
            auto& x = items[i]; if (!searching && group != x.category) ImGui::SeparatorText((group = x.category).c_str()); ImGui::PushID(i); if (ImGui::Selectable(x.label.c_str(), searching && i == at)) chosen = i;
            if (searching) { if (step && i == at) ImGui::SetScrollHereY(); const float w = ImGui::CalcTextSize(x.category.c_str()).x; ImGui::SameLine(std::max(ImGui::GetContentRegionMax().x - w, ImGui::CalcTextSize(x.label.c_str()).x + em)); ImGui::TextDisabled("%s", x.category.c_str()); } ImGui::PopID();
        }
        if (!count) ImGui::TextDisabled("Nothing has this name."); ImGui::EndChild(); ImGui::Separator();
        if (chosen >= 0) {
            ImGui::CloseCurrentPopup(); if (!items[chosen].type) { const std::string& n = items[chosen].script; AttachScript(*o, n); for (auto* x : others) AttachScript(*x, n); }
            else { const ComponentType& t = *items[chosen].type; if (dynamic_cast<PlayerController*>(t.create().get())) AddPlayerController(*o, t.name); else { o->Add(t.name); for (auto* x : others) { bool has = false; for (auto& c : x->components) has |= t.name == c->TypeName(); if (!has) x->Add(t.name); } } v.changed = true; }
        }
        const std::string text = ImGui::GetClipboardText() ? ImGui::GetClipboardText() : "", copied = ObjectTools::CopiedType(text);
        if (!copied.empty() && ImGui::MenuItem(("Paste " + copied).c_str())) { PasteComponent(text); v.changed = true; } if (!copied.empty()) ImGui::SetItemTooltip("The component that was copied last, with its values");
        if (ImGui::MenuItem(ICON_ADD "  New Lua Script...")) OpenNewScript(true);
        if (ImGui::MenuItem(ICON_ADD "  New C++ Script...")) OpenNewCpp(true);
        ImGui::EndPopup();
    }
    ImGui::PopID();
    if (v.changed) Changed();
    ImGui::End();
}
