#include "../engine/CppScripts.h"
#include "Editor.h"
#include "../engine/Model.h"
#include "../engine/Convex4D.h"
#include "../engine/Script.h"
#include "Icons.h"
#include "Widgets.h"
#include "../engine/CustomShader.h"
#include "Platform.h"
#include "../game/Behaviours.h"

namespace {
const char* const kAxisName[4] = { "X", "Y", "Z", "W" };
const ImU32 kAxisColor[4] = { IM_COL32(214, 72, 72, 255), IM_COL32(96, 180, 72, 255), IM_COL32(70, 120, 230, 255), IM_COL32(176, 92, 220, 255) };

// Draws a component's Reflect() description as an editable property grid.
struct InspectorVisitor : Visitor {
    bool changed = false;
    std::function<std::vector<std::string>()> sceneNames;
    std::function<TextureView(const std::string&)> image; std::function<std::string(const std::string&)> importImage;
    std::function<void(const std::string&)> editScript; std::function<void()> newScript; std::function<void(bool, bool)> newShader;
    void Label(const char* n) {
        ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(n);
        ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-FLT_MIN); ImGui::PushID(n);
    }
    void End(bool c) { changed |= c; ImGui::PopID(); }
    void Float(const char* n, float& v, float speed, float min, float max) override { Label(n); End(ImGui::DragFloat("##v", &v, speed, min, max, "%.3g", ImGuiSliderFlags_AlwaysClamp)); }
    void Bool(const char* n, bool& v) override { Label(n); End(ImGui::Checkbox("##v", &v)); }
    void Color(const char* n, Vec4& v) override { Label(n); End(ImGui::ColorEdit3("##v", &v.x, ImGuiColorEditFlags_NoInputs)); }
    void Enum(const char* n, int& v, const char* const* names, int count) override { Label(n); End(ImGui::Combo("##v", &v, names, count)); }
    void Text(const char* n, std::string& v) override {
        Label(n); char b[256]; snprintf(b, sizeof b, "%s", v.c_str());
        bool c = ImGui::InputText("##v", b, sizeof b); if (c) v = b; End(c);
    }
    void MeshRef(const char* n, std::string& v) override {
        Label(n); bool c = false;
        if (ImGui::BeginCombo("##v", v.c_str(), ImGuiComboFlags_HeightLarge)) {
            for (auto& m : MeshNames()) if (ImGui::Selectable(m.c_str(), m == v)) { v = m; c = true; }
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
    void Int(const char* n, int& v, int min, int max) override { Label(n); End(ImGui::DragInt("##v", &v, 0.1f, min, max, "%d", ImGuiSliderFlags_AlwaysClamp)); }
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
            case ScriptProperty::Bool: Bool(p.name.c_str(), p.flag); break;
            case ScriptProperty::String: Text(p.name.c_str(), p.text); break;
            case ScriptProperty::Vector: Vector(p.name.c_str(), p.vec, 0.05f); break;
        }
        ImGui::PopID();
    }
    bool Cells(float* v, int first, int count, const char* const* names, float speed, const char* fmt) {
        bool c = false; float gap = 3, w = (ImGui::GetContentRegionAvail().x - gap * (count - 1)) / count;
        for (int i = 0; i < count; i++) {
            if (i) ImGui::SameLine(0, gap);
            ImGui::PushID(first + i); ImGui::SetNextItemWidth(std::max(w, 10.0f));
            c |= ImGui::DragFloat("##c", v + i, speed, 0, 0, fmt);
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

// The fields of a material file. Changes show at once and are saved when the edit is finished.
bool Editor::EditMaterial(const std::string& name) {
    Surface* s = Materials::Find(name);
    if (!s) { ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "The material '%s' is missing or damaged.", name.c_str()); return false; }
    std::string before = Materials::Text(*s); InspectorVisitor v;
    v.image = [this](const std::string& n) { return renderer->Texture(n); }; v.importImage = [this](const std::string& p) { return ImportImage(p); };
    v.editScript = [this](const std::string& f) { OpenScriptFile(f); }; v.newShader = [this](bool full, bool graph) { OpenNewShader(full, graph); };
    ImGui::PushID(name.c_str()); if (BeginProps()) { v.Look(*s); ImGui::EndTable(); } ImGui::PopID();
    if (v.changed) MaterialChanged(name, before);
    return v.changed;
}

void Editor::InspectorPanel() {
    if (!ImGui::Begin("Inspector")) { ImGui::End(); return; }
    InspectorVisitor v;
    v.previewSound = [this](const std::string& n) { PreviewSound(n); }; v.importSound = [this](const std::string& p) { return ImportSound(p); }; v.soundPlays = [this](const std::string& n) { return n == previewedSound && Audio::Playing(previewVoice); };
    v.sceneNames = [this] { std::vector<std::string> n; for (auto& p : SceneFiles()) n.push_back(SceneName(p)); return n; };
    v.editScript = [this](const std::string& n) { OpenScriptFile(n); }; v.newScript = [this] { OpenNewScript(true); }; v.newShader = [this](bool full, bool graph) { OpenNewShader(full, graph); };
    v.image = [this](const std::string& n) { return renderer->Texture(n); }; v.importImage = [this](const std::string& p) { return ImportImage(p); };
    v.nameOf = [this](uint64_t id) { auto* x = scene.Find(id); return x ? x->name : std::string(); };
    v.names = [this](bool layers) {
        if (layers) return LayerNames(); std::vector<std::string> r; scene.ForEach([&](GameObject& x) { if (std::find(r.begin(), r.end(), x.name) == r.end()) r.push_back(x.name); }); std::sort(r.begin(), r.end()); return r;
    };
    GameObject* o = Primary();
    if (!o && !selectedMaterial.empty()) {
        ImGui::SeparatorText((ICON_MATERIAL "  " + selectedMaterial).c_str());
        int n = MaterialUsers(selectedMaterial); ImGui::TextDisabled("Used by %d object%s in this scene", n, n == 1 ? "" : "s");
        EditMaterial(selectedMaterial); ImGui::End(); return;
    }
    if (!o) {
        ImGui::SeparatorText("Scene");
        if (BeginProps()) { v.Text("Name", scene.name); scene.env.Reflect(v); ImGui::EndTable(); }
        ImGui::Spacing();
        ImGui::TextWrapped("Select an object in the Hierarchy or Scene view to edit it.");
        if (v.changed) Changed();
        ImGui::End();
        return;
    }
    ImGui::PushID((int)o->id);
    v.changed |= ImGui::Checkbox("##active", &o->active);
    ImGui::SameLine(); ImGui::SetNextItemWidth(-FLT_MIN);
    char name[128]; snprintf(name, sizeof name, "%s", o->name.c_str());
    if (ImGui::InputText("##name", name, sizeof name)) { o->name = name; v.changed = true; }
    if (selection.size() > 1) ImGui::TextDisabled("%d objects selected; editing the last one", (int)selection.size());
    PrefabHeader(*o);

    if (ImGui::CollapsingHeader("Transform 4D", ImGuiTreeNodeFlags_DefaultOpen) && BeginProps()) {
        v.Vector("Position", o->transform.position, 0.05f);
        // Angles are derived from the rotation matrix. While a field is being dragged keep the typed
        // values, because several angle sets can describe the same rotation.
        static uint64_t cachedId = 0; static Angles6 cached;
        Mat4 m = FromAngles(cached); float diff = 0;
        for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) diff = std::max(diff, std::fabs(m[i][j] - o->transform.rotation[i][j]));
        if (cachedId != o->id || diff > 1e-3f) { cached = ToAngles(o->transform.rotation); cachedId = o->id; }
        InspectorVisitor r; r.Planes("Rotation", cached);
        if (r.changed) { o->transform.rotation = FromAngles(cached); v.changed = true; }
        v.Vector("Scale", o->transform.scale, 0.02f);
        ImGui::EndTable();
        // The range is kept relative to the object, so it moves along; people think in the W of the scene, so that is what they edit.
        if (ImGui::Checkbox("Seen Whole", &o->whole)) { if (o->whole && o->wholeFrom == 0 && o->wholeTo == 0) { o->wholeFrom = -2; o->wholeTo = 2; } v.changed = true; }
        ImGui::SetItemTooltip("Between two W values this object and everything below it shows its full size.\nFurther away it shrinks as usual. Collisions follow what you see.");
        auto* above = o->parent ? o->parent->WholeSource() : nullptr;
        if (o->whole) {
            const float at = o->World().t.w, here = camPos.w, gap = ImGui::GetStyle().ItemInnerSpacing.x, w = (ImGui::GetContentRegionAvail().x - gap * 3 - ImGui::CalcTextSize("Here").x - ImGui::GetStyle().FramePadding.x * 2) / 2;
            float from = at + o->wholeFrom, to = at + o->wholeTo; bool edited = false;
            ImGui::SetNextItemWidth(w); edited |= ImGui::DragFloat("##from", &from, 0.05f, -1000, to, "from W %.2f", ImGuiSliderFlags_AlwaysClamp); ImGui::SameLine(0, gap);
            ImGui::SetNextItemWidth(w); edited |= ImGui::DragFloat("##to", &to, 0.05f, from, 1000, "to W %.2f", ImGuiSliderFlags_AlwaysClamp); ImGui::SameLine(0, gap);
            if (ImGui::Button("Here")) { const float half = (to - from) / 2; from = here - half; to = here + half; edited = true; } ImGui::SetItemTooltip("Centers the range on the W you are looking at now (%.2f)", here);
            if (edited) { o->wholeFrom = from - at; o->wholeTo = std::max(from, to) - at; v.changed = true; }
        }
        else if (above) ImGui::TextDisabled("Seen whole with %s, W %.2f to %.2f", above->name.c_str(), above->World().t.w + above->wholeFrom, above->World().t.w + above->wholeTo);
    }
    int remove = -1;
    for (int i = 0; i < (int)o->components.size(); i++) {
        Component& c = *o->components[i];
        ImGui::PushID(i);
        bool keep = true;
        bool open = ImGui::CollapsingHeader(c.TypeName(), &keep, ImGuiTreeNodeFlags_DefaultOpen);
        if (!keep) remove = i;
        const bool ours = CppScripts::Loaded() && std::find(CppScripts::Types().begin(), CppScripts::Types().end(), c.TypeName()) != CppScripts::Types().end(), lost = dynamic_cast<MissingComponent*>(&c) != nullptr;
        if (!dynamic_cast<LuaScript*>(&c) && ImGui::BeginPopupContextItem("code")) {
            const bool source = ours || lost || Code::HasSource(home); if (ImGui::MenuItem("Edit C++ Code", nullptr, false, source)) EditCode(c.TypeName(), false); if (ImGui::MenuItem("Show C++ Declaration", nullptr, false, source)) EditCode(c.TypeName(), true); if (!source) ImGui::TextDisabled("This editor runs without its source code"); ImGui::EndPopup();
        }
        if (lost && open) { ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.8f, 0.4f, 1)); ImGui::TextWrapped("%s", cpp.builder.Running() ? "Is being compiled..." : Code::FindScript(assetDir + "/scripts", c.TypeName()).line ? "This C++ script does not compile right now. The Console says why. Its values are kept." : "There is no component with this name any more. Its values are kept."); ImGui::PopStyleColor(); }
        auto* lua = dynamic_cast<LuaScript*>(&c); bool before = v.changed; v.changed = false;
        if (lua && !lua->script.empty()) lua->SyncProperties();
        std::string script = lua ? lua->script : ""; auto* animator = dynamic_cast<Animator*>(&c); if (animator) v.modelClips = animator->ModelClips();
        auto* look = dynamic_cast<Drawable*>(&c); std::string texture = look ? look->texture : "";
        if (open && BeginProps()) { v.Bool("Enabled", c.enabled); c.Reflect(v); ImGui::EndTable(); }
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
        v.changed |= before;
        if (lua && open && !lua->script.empty()) if (auto& i2 = Scripts::Inspect(lua->script); !i2.ok) { ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.45f, 0.4f, 1)); ImGui::TextWrapped("%s", i2.error.c_str()); ImGui::PopStyleColor(); }
        if (auto* j = dynamic_cast<Joint*>(&c); open && j) {
            const GameObject* g = scene.FindNear(*o, j->to); auto moves = [](const GameObject& x) { auto* rb = x.Get<Rigidbody>(); return rb && rb->enabled && !rb->kinematic && x.Get<Collider>(); };
            if (!moves(*o) && !(g && moves(*g))) ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "Nothing moves here: add a Collider and a Rigidbody."); else if (g && moves(*g) && o->IsDescendantOf(g)) ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "Do not put it below the object it is held to: it would be moved twice.");
        }
        if (auto* col = dynamic_cast<Collider*>(&c); open && col && col->shape == Collider::Convex) {
            auto* mr = o->Get<MeshRenderer>();
            if (!mr) ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "Add a MeshRenderer: its mesh defines the shape.");
            else if (auto* set = GetConvexSet(mr->mesh)) ImGui::TextDisabled("Made of %d convex parts", (int)set->parts.size());
            else if (!GetConvexShape(mr->mesh)) ImGui::TextWrapped("%s has no solid shape, so a hypersphere with the given Radius is used instead.", mr->mesh.c_str());
        }
        ImGui::PopID();
    }
    if (remove >= 0) { o->components.erase(o->components.begin() + remove); v.changed = true; }

    ImGui::Spacing();
    if (ImGui::Button(ICON_ADD "  Add Component", ImVec2(-FLT_MIN, 0))) ImGui::OpenPopup("add");
    if (ImGui::BeginPopup("add")) {
        for (const char* cat : { "Rendering", "Animation", "Sound", "Physics", "UI", "Scripts" }) {
            ImGui::SeparatorText(cat);
            for (auto& t : ComponentTypes()) if (t.category == cat && ImGui::MenuItem(t.name.c_str())) { if (dynamic_cast<PlayerController*>(t.create().get())) AddPlayerController(*o, t.name); else o->Add(t.name); v.changed = true; }
        }
        if (ImGui::MenuItem(ICON_ADD "  New Lua Script...")) OpenNewScript(true);
        if (ImGui::MenuItem(ICON_ADD "  New C++ Script...")) OpenNewCpp(true);
        for (auto& n : Scripts::List()) if (ImGui::MenuItem((ICON_CODE "  " + n).c_str())) AttachScript(*o, n);
        ImGui::EndPopup();
    }
    ImGui::PopID();
    if (v.changed) Changed();
    ImGui::End();
}
