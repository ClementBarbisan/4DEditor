// Window > Script Order: which scripts go first, for the whole project.
#include "Editor.h"
#include "../engine/RunOrder.h"
#include "../engine/Script.h"
#include "Code.h"
#include "Icons.h"
#include <algorithm>
#include <sstream>

// "rigid body" finds Rigidbody: all words have to be there, spaces and case do not count. 0: the whole name, then its beginning, somewhere, scattered; -1: no.
static int Rank(const std::string& name, const char* find) {
    auto plain = [](const std::string& s) { std::string r; for (char c : s) if (c != ' ' && c != '_') r += (char)tolower((unsigned char)c); return r; }; const std::string n = plain(name), whole = plain(find); const size_t at = n.find(whole);
    if (at != std::string::npos) return n == whole ? 0 : at ? 2 : 1; std::istringstream in(find); std::string w; while (in >> w) if (n.find(plain(w)) == std::string::npos) return -1; return 3;
}
void Editor::OrderWindow() {
    if (focusTab == "Script Order") orderOpen = true; if (!orderOpen) return; const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowSize(ImVec2(em * 28, em * 26), ImGuiCond_FirstUseEver); ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    if (ImGui::Begin("Script Order", &orderOpen)) {
        const bool playing = play != Play::Stopped; if (playing) ImGui::TextDisabled("Stop the game to change this."); else ImGui::TextWrapped("Lower numbers go first: in Awake, OnEnable, Start, OnInput, Update and OnDisable. This counts for the whole project. Everything that is not listed has 0.");
        RunOrder::Table t = RunOrder::Project(); bool changed = false; const auto lua = Scripts::List(); ImGui::BeginDisabled(playing);
        auto same = [](const std::string& a, const std::string& b) { return !_stricmp(a.c_str(), b.c_str()); };
        auto exists = [&](const std::string& n) { return std::any_of(lua.begin(), lua.end(), [&](auto& l) { return same(l, n); }) || std::any_of(ComponentTypes().begin(), ComponentTypes().end(), [&](auto& c) { return same(c.name, n); }); };
        static char filter[64] = ""; ImGui::EndDisabled(); ImGui::SetNextItemWidth(-FLT_MIN); ImGui::InputTextWithHint("##filter", ICON_SEARCH "  Search in this list", filter, sizeof filter, ImGuiInputTextFlags_EscapeClearsAll); ImGui::BeginDisabled(playing); const bool filtering = filter[strspn(filter, " ")] != 0; int shown = 0;
        if (ImGui::BeginTable("order", 3, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH, ImVec2(0, -ImGui::GetFrameHeightWithSpacing() - 4))) {
            ImGui::TableSetupScrollFreeze(0, 1); ImGui::TableSetupColumn("Script", ImGuiTableColumnFlags_WidthStretch); ImGui::TableSetupColumn("Order", ImGuiTableColumnFlags_WidthFixed, em * 7); ImGui::TableSetupColumn("##remove", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight() * 1.3f); ImGui::TableHeadersRow();
            // Sorted, but a row does not jump away while its number is being changed.
            static std::vector<std::string> rows; static bool editing = false; std::vector<std::pair<std::string, int>> sorted = t.steps; std::stable_sort(sorted.begin(), sorted.end(), [](auto& a, auto& b) { return a.second < b.second; });
            if (!editing || rows.size() != sorted.size()) { rows.clear(); for (auto& s : sorted) rows.push_back(s.first); } editing = false; std::string gone; bool usual = false;
            auto rest = [&] { usual = true; ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("Everything else"); ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("  0"); };
            for (auto& n : rows) {
                const int* now = t.Find(n); if (!now || (filtering && Rank(n, filter) < 0)) continue; shown++; int v = *now; if (v > 0 && !usual && !filtering) rest();
                ImGui::PushID(n.c_str()); ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); if (exists(n)) ImGui::TextUnformatted(n.c_str()); else { ImGui::TextDisabled("%s", n.c_str()); ImGui::SetItemTooltip("There is no script with this name now."); }
                ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-FLT_MIN); if (ImGui::DragInt("##n", &v, 0.2f, -RunOrder::kMost, RunOrder::kMost)) { t.Set(n, v); changed = true; } editing |= ImGui::IsItemActive(); ImGui::SetItemTooltip("Drag, or double-click to type. Negative: before everything else");
                ImGui::TableNextColumn(); if (ImGui::Button(ICON_DELETE)) gone = n; ImGui::SetItemTooltip("Back to the usual order"); ImGui::PopID();
            }
            if (!usual && !filtering) rest(); if (filtering && !shown) { ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextDisabled("Not in this list, so it has 0."); } ImGui::EndTable(); if (!gone.empty()) { t.Remove(gone); changed = true; }
        }
        if (ImGui::Button(ICON_ADD "  Add Script")) ImGui::OpenPopup("add");
        if (ImGui::BeginPopup("add")) {
            static char find[64] = ""; static int at = 0; if (ImGui::IsWindowAppearing()) { find[0] = 0; at = 0; ImGui::SetKeyboardFocusHere(); }
            ImGui::SetNextItemWidth(em * 18); const std::string before = find; const bool enter = ImGui::InputTextWithHint("##find", ICON_SEARCH "  Search", find, sizeof find, ImGuiInputTextFlags_EnterReturnsTrue); if (before != find) at = 0; const bool searching = find[strspn(find, " ")] != 0;
            static std::vector<std::string> own; if (ImGui::IsWindowAppearing()) { own.clear(); for (auto& c : ComponentTypes()) if (Code::FindScript(assetDir + "/scripts", c.name).line) own.push_back(c.name); std::sort(own.begin(), own.end()); }
            std::vector<std::string> others; for (auto& c : ComponentTypes()) if (c.name != "LuaScript" && std::find(own.begin(), own.end(), c.name) == own.end()) others.push_back(c.name); std::sort(others.begin(), others.end());
            struct Item { std::string name; bool builtIn; int rank; }; std::vector<Item> items; auto offer = [&](const std::string& n, bool builtIn) { const int rank = searching ? Rank(n, find) : 0; if (rank >= 0 && !t.Find(n)) items.push_back({ n, builtIn, rank }); };
            for (auto& n : own) offer(n, false); for (auto& n : lua) offer(n, false); for (auto& n : others) offer(n, true); if (searching) std::stable_sort(items.begin(), items.end(), [](auto& a, auto& b) { return a.rank < b.rank; });        // the best one first
            const int count = (int)items.size(), step = searching ? (int)ImGui::IsKeyPressed(ImGuiKey_DownArrow) - (int)ImGui::IsKeyPressed(ImGuiKey_UpArrow) : 0; at = std::clamp(at + step, 0, std::max(count - 1, 0)); int chosen = searching && enter && count ? at : -1, group = -1;
            ImGui::BeginChild("list", ImVec2(em * 18, em * 18));
            for (int i = 0; i < count; i++) { if (!searching && group != (int)items[i].builtIn) ImGui::SeparatorText((group = items[i].builtIn) ? "Built-in components" : "Your scripts"); if (ImGui::Selectable(items[i].name.c_str(), searching && i == at)) chosen = i; if (step && i == at) ImGui::SetScrollHereY(); }
            if (!count) ImGui::TextDisabled("%s", std::any_of(t.steps.begin(), t.steps.end(), [&](auto& s) { return Rank(s.first, find) >= 0; }) ? "It is in the list already." : "Nothing has this name."); ImGui::EndChild();
            if (chosen >= 0) { int first = 0; for (auto& s : t.steps) first = std::min(first, s.second); t.Set(items[chosen].name, std::max(first - 10, -RunOrder::kMost)); changed = true; filter[0] = 0; ImGui::CloseCurrentPopup(); }       // before the others, as that is mostly why
            ImGui::EndPopup();
        }
        ImGui::EndDisabled(); if (changed) RunOrder::SaveProject(t);
    }
    ImGui::End();
}
