// Window > Collision Layers: which layers collide, for the whole project.
#include "Editor.h"
#include "../engine/Layers.h"
#include "../engine/Log.h"
#include "Icons.h"
#include "../engine/Prefabs.h"
#include "imgui_internal.h"
#include <algorithm>

std::vector<std::string> Editor::LayerNames() const {        // those of the project and those that colliders of this scene use
    std::vector<std::string> r; auto add = [&](const std::string& n) { if (!n.empty() && std::none_of(r.begin(), r.end(), [&](auto& x) { return !_stricmp(x.c_str(), n.c_str()); })) r.push_back(n); }; add("Default"); for (auto& n : Layers::Project().names) add(n); const size_t own = r.size();
    scene.ForEach([&](GameObject& x) { for (auto& c : x.components) if (auto* k = dynamic_cast<Collider*>(c.get())) { add(k->layer); for (size_t p = 0; p < k->passes.size();) { size_t e = std::min(k->passes.find(',', p), k->passes.size()), a = p, b = e; while (a < b && k->passes[a] == ' ') a++; while (b > a && k->passes[b - 1] == ' ') b--; add(k->passes.substr(a, b - a)); p = e + 1; } } });
    std::sort(r.begin() + own, r.end()); return r;
}
std::vector<std::string> Editor::TagNames() const {          // the usual ones, and those that this scene and the prefabs use
    std::vector<std::string> r{ kMainCamera, "Player", "Enemy" }; auto add = [&](const std::string& n) { if (!n.empty() && std::none_of(r.begin(), r.end(), [&](auto& x) { return !_stricmp(x.c_str(), n.c_str()); })) r.push_back(n); }; const size_t own = r.size();
    std::function<void(const Json&)> look = [&](const Json& j) { if (auto* t = j.Find("tag")) add(t->str); if (auto* c = j.Find("children")) for (auto& x : c->arr) look(x); };
    scene.ForEach([&](GameObject& x) { add(x.tag); }); for (auto& p : Prefabs::List()) if (auto* j = Prefabs::Find(p)) look(*j); std::sort(r.begin() + own, r.end()); return r;
}
// The row below the name in the Inspector. The layer belongs to the Collider, and is shown here too since it is looked for here.
bool Editor::TagAndLayer(GameObject& o, const std::vector<GameObject*>& others) {
    bool changed = false; const ImVec4 mixed(1, 0.8f, 0.4f, 1); const float gap = ImGui::GetStyle().ItemSpacing.x, half = (ImGui::GetContentRegionAvail().x - gap) / 2, start = ImGui::GetCursorPosX();
    auto label = [&](const char* text, bool differs) { ImGui::AlignTextToFramePadding(); if (differs) ImGui::TextColored(mixed, "%s", text); else ImGui::TextUnformatted(text); ImGui::SameLine(0, 6); };
    auto fresh = [&](char* text, size_t size, const char* hint) {      // a name that is not in the list yet
        ImGui::Separator(); ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9); const bool enter = ImGui::InputTextWithHint("##new", hint, text, size, ImGuiInputTextFlags_EnterReturnsTrue); ImGui::SameLine(); std::string n = text; n.erase(std::remove(n.begin(), n.end(), ','), n.end()); while (!n.empty() && n.back() == ' ') n.pop_back(); while (!n.empty() && n[0] == ' ') n.erase(0, 1);
        if ((ImGui::Button("Add") || enter) && !n.empty()) { text[0] = 0; ImGui::CloseCurrentPopup(); return n; } return std::string();
    };
    bool differs = false; for (auto* x : others) differs |= x->tag != o.tag; label("Tag", differs); ImGui::SetNextItemWidth(start + half - ImGui::GetCursorPosX());
    if (ImGui::BeginCombo("##tag", o.tag.empty() ? "(none)" : o.tag.c_str(), ImGuiComboFlags_HeightLarge)) {
        static char text[64] = ""; std::string pick = o.tag; bool chosen = false; if (ImGui::Selectable("(none)", o.tag.empty())) { pick.clear(); chosen = true; }
        for (auto& n : TagNames()) if (ImGui::Selectable(n.c_str(), o.HasTag(n))) { pick = n; chosen = true; } if (const std::string n = fresh(text, sizeof text, "New tag"); !n.empty()) { pick = n; chosen = true; }
        if (chosen) { o.tag = pick; for (auto* x : others) x->tag = pick; changed = true; } ImGui::EndCombo();
    } else ImGui::SetItemTooltip("What kind of thing it is. Scripts find it with scene.FindWithTag(\"Enemy\"), and the search above the Hierarchy with tag:Enemy.\nThe Camera with the tag MainCamera shows the game; scripts reach it as mainCamera.");
    auto* c = o.Get<Collider>(); differs = false; for (auto* x : others) if (auto* k = x->Get<Collider>()) differs |= c && k->layer != c->layer; ImGui::SameLine(start + half + gap); label("Layer", differs); ImGui::SetNextItemWidth(-FLT_MIN); ImGui::BeginDisabled(!c);
    if (ImGui::BeginCombo("##layer", !c ? "(no Collider)" : c->layer.empty() ? "Default" : c->layer.c_str(), ImGuiComboFlags_HeightLarge)) {
        static char text[64] = ""; std::string pick; bool chosen = false; for (auto& n : LayerNames()) if (ImGui::Selectable(n.c_str(), !_stricmp(n.c_str(), c->layer.empty() ? "Default" : c->layer.c_str()))) { pick = n == "Default" ? "" : n; chosen = true; }
        if (const std::string n = fresh(text, sizeof text, "New layer"); !n.empty()) { pick = n; chosen = true; Layers::Table t = Layers::Project(); if (play == Play::Stopped && !t.Has(n)) { t.Add(n); Layers::SaveProject(t); } }
        ImGui::Separator(); if (ImGui::Selectable("Which Layers Collide...")) { layersOpen = true; focusTab = "Collision Layers"; }
        if (chosen) { c->layer = pick; for (auto* x : others) if (auto* k = x->Get<Collider>()) k->layer = pick; changed = true; } ImGui::EndCombo();
    } else ImGui::SetItemTooltip("%s", c ? "Which objects it collides with depends on its layer: see Which Layers Collide... in this list, or Window > Collision Layers." : "Add a Collider to choose a layer."); ImGui::EndDisabled(); return changed;
}
void Editor::LayersWindow() {
    if (focusTab == "Collision Layers") layersOpen = true; if (!layersOpen) return; const float em = ImGui::GetFontSize(); auto* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(em * 34, em * 30), ImGuiCond_FirstUseEver); ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    if (ImGui::Begin("Collision Layers", &layersOpen)) {
        const bool playing = play != Play::Stopped; if (playing) ImGui::TextDisabled("Stop the game to change this."); else ImGui::TextWrapped("Checked: they collide. This counts for the whole project. A Collider chooses its layer in the Inspector, and can pass through more layers by itself.");
        Layers::Table t = Layers::Project(); const auto names = LayerNames(); const int n = (int)names.size(); bool changed = false; std::string gone; ImGui::BeginDisabled(playing);
        if (ImGui::BeginTable("matrix", n + 2, ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg | ImGuiTableFlags_HighlightHoveredColumn, ImVec2(0, -ImGui::GetFrameHeightWithSpacing() - 4))) {
            ImGui::TableSetupScrollFreeze(1, 2); ImGui::TableSetupColumn("##layer", ImGuiTableColumnFlags_NoHide); for (int i = n; i-- > 0;) ImGui::TableSetupColumn(names[i].c_str(), ImGuiTableColumnFlags_AngledHeader | ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight()); ImGui::TableSetupColumn("##remove");
            ImGui::TableAngledHeadersRow();
            for (int i = 0; i < n; i++) {
                ImGui::PushID(i); ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(names[i].c_str());
                for (int k = n; k-- > 0;) {        // half of the table: every pair once
                    ImGui::TableNextColumn(); if (k < i) continue; ImGui::PushID(k); bool on = t.Collide(names[i], names[k]); if (ImGui::Checkbox("##c", &on)) { t.Set(names[i], names[k], on); t.Add(names[i]); t.Add(names[k]); changed = true; }
                    ImGui::SetItemTooltip(i == k ? "%s with each other" : "%s and %s", names[i].c_str(), names[k].c_str()); ImGui::PopID();
                }
                ImGui::TableSetColumnIndex(n + 1); int used = 0; scene.ForEach([&](GameObject& o) { if (auto* c = o.Get<Collider>()) used += !_stricmp((c->layer.empty() ? "Default" : c->layer).c_str(), names[i].c_str()); });
                if (i) { if (ImGui::Button(ICON_DELETE)) gone = names[i]; if (used) ImGui::SetItemTooltip("%d colliders of this scene are on it. They keep its name, and collide with everything again.", used); else ImGui::SetItemTooltip("Remove this layer from the project"); } ImGui::PopID();
            }
            ImGui::EndTable();
        }
        static char fresh[64] = ""; ImGui::SetNextItemWidth(em * 14); bool add = ImGui::InputTextWithHint("##new", "New layer, such as Enemy", fresh, sizeof fresh, ImGuiInputTextFlags_EnterReturnsTrue); ImGui::SameLine(); add |= ImGui::Button(ICON_ADD " Add");
        std::string name = fresh; name.erase(std::remove(name.begin(), name.end(), ','), name.end()); while (!name.empty() && name.back() == ' ') name.pop_back(); while (!name.empty() && name[0] == ' ') name.erase(0, 1);
        if (add && !name.empty()) { if (n >= 63) LOG_WARN("64 collision layers are the most there can be."); else { t.Add(name); changed = true; } fresh[0] = 0; } if (!gone.empty()) { t.Remove(gone); changed = true; }
        ImGui::EndDisabled(); if (changed) Layers::SaveProject(t);
    }
    ImGui::End();
}
