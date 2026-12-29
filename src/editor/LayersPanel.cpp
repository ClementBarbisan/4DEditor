// Window > Collision Layers: which layers collide, for the whole project.
#include "Editor.h"
#include "../engine/Layers.h"
#include "../engine/Log.h"
#include "Icons.h"
#include "imgui_internal.h"
#include <algorithm>

std::vector<std::string> Editor::LayerNames() const {        // those of the project and those that colliders of this scene use
    std::vector<std::string> r; auto add = [&](const std::string& n) { if (!n.empty() && std::none_of(r.begin(), r.end(), [&](auto& x) { return !_stricmp(x.c_str(), n.c_str()); })) r.push_back(n); }; add("Default"); for (auto& n : Layers::Project().names) add(n); const size_t own = r.size();
    scene.ForEach([&](GameObject& x) { for (auto& c : x.components) if (auto* k = dynamic_cast<Collider*>(c.get())) { add(k->layer); for (size_t p = 0; p < k->passes.size();) { size_t e = std::min(k->passes.find(',', p), k->passes.size()), a = p, b = e; while (a < b && k->passes[a] == ' ') a++; while (b > a && k->passes[b - 1] == ' ') b--; add(k->passes.substr(a, b - a)); p = e + 1; } } });
    std::sort(r.begin() + own, r.end()); return r;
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
