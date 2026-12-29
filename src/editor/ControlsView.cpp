// The list of actions with their bindings: the editor's Input window for the project, and the Controls page of a running game for its player.
#include "GameView.h"
#include "../engine/Actions.h"
#include "../engine/Pads.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>

namespace {
struct Listening { std::string action; int way = 1, index = -1; bool on = false, ready = false; double since = 0; } listening;       // index: the binding that is replaced, or -1 for a new one
bool Quiet() { for (int i = 0; i < (int)Key::Count; i++) if (Input::Held((Key)i)) return false; return true; }
bool KeyList(const char* label, std::string& picked, bool keys, bool axes) {       // everything there is, by device
    if (!ImGui::BeginMenu(label)) return false; bool done = false; static const char* const groups[] = { "Keyboard", "Mouse", "Gamepad", "VR controllers" };
    for (int g = 0; g < 4; g++) if (ImGui::BeginMenu(groups[g])) {
        auto group = [](Device d, bool mouse) { return d == Device::VR ? 3 : d == Device::Pad ? 2 : mouse ? 1 : 0; };
        if (keys) for (int i = 0; i < (int)Key::Count; i++) { const Key k = (Key)i; if (group(Input::DeviceOf(k), k >= Key::MouseLeft) == g && ImGui::MenuItem((Input::Label(k) + "##" + Input::Name(k)).c_str())) { picked = Input::Name(k); done = true; } }
        if (axes) for (int i = 0; i < (int)Analog::Count; i++) { const Analog a = (Analog)i; Actions::Binding b; b.axis = a; if (group(Input::DeviceOf(a), true) == g && ImGui::MenuItem(Actions::Describe(b, false).c_str())) { picked = a == Analog::MouseY ? "-MouseY" : Input::Name(a); done = true; } }
        ImGui::EndMenu();
    }
    ImGui::EndMenu(); return done;
}
void Tip(const char* t) { ImGui::SetItemTooltip("%s", t); }

struct Setup { std::string id; int step = -1; Pad rest; bool wait = true; PadLayout layout; } setup;       // asks for one button after the other
bool Resting(const Pad& p) { if (p.hat >= 0) return false; for (bool b : p.buttons) if (b) return false; return true; }
void Controllers() {
    if (!ImGui::CollapsingHeader("Controllers", ImGuiTreeNodeFlags_DefaultOpen)) return; const float em = ImGui::GetFontSize();
    if (Pads::Connected().empty()) ImGui::TextDisabled("No gamepad is connected.");
    int n = 0; for (auto& p : Pads::Connected()) {
        ImGui::PushID(n++); ImGui::AlignTextToFramePadding(); ImGui::Text("%s  (%s)", p.name.empty() ? "Gamepad" : p.name.c_str(), Pads::KindName(p.kind));
        if (!p.ready) { ImGui::SameLine(); if (ImGui::SmallButton("Set Up Buttons...")) { setup = {}; setup.id = p.id; setup.step = 0; ImGui::OpenPopup("Set Up Buttons"); } Tip("When buttons or sticks do something else than they should."); if (Pads::HasOwnLayout(p.id)) { ImGui::SameLine(); if (ImGui::SmallButton("Reset")) { Pads::SetLayout(p.id, nullptr); ImGui::PopID(); break; } } }
        std::string held; for (int i = 0; i < 16; i++) if (p.state.keys[i]) held += (held.empty() ? "" : ", ") + Input::Label((Key)((int)Key::PadA + i));
        auto stick = [&](const char* name, float x, float y) { if (!x && !y) return; char t[60]; snprintf(t, sizeof t, "%s%s %.1f %.1f", held.empty() ? "" : ", ", name, x, y); held += t; }; stick("left stick", p.state.axes[0], p.state.axes[1]); stick("right stick", p.state.axes[2], p.state.axes[3]);
        ImGui::TextDisabled("%s", held.empty() ? "Press something to see it here." : held.c_str());
        ImGui::SetNextWindowSize(ImVec2(em * 24, 0)); if (ImGui::BeginPopupModal("Set Up Buttons", nullptr, ImGuiWindowFlags_NoSavedSettings)) {
            static const char* const ask[22] = { "the lowest of the four buttons", "the right one of the four buttons", "the left one of the four buttons", "the highest of the four buttons", "the upper left shoulder button", "the upper right shoulder button", nullptr, nullptr, "Back, Select or Share", "Start or Options", "down on the left stick, like a button", "down on the right stick, like a button", "up on the cross", "down on the cross", "left on the cross", "right on the cross",
                "the left stick to the right", "the left stick up", "the right stick to the right", "the right stick up", "the left trigger, all the way", "the right trigger, all the way" };
            auto next = [&] { do setup.step++; while (setup.step < 22 && !ask[setup.step]); setup.wait = true; }; const bool axis = setup.step >= 16;
            if (setup.step < 22) {
                ImGui::TextWrapped("%s %s.", setup.step >= 16 && setup.step < 20 ? "Push" : "Press", ask[setup.step]); ImGui::ProgressBar(setup.step / 22.0f, ImVec2(-FLT_MIN, 4), "");
                if (setup.wait) { static double since = 0; static Pad last; const bool still = Resting(p) && Pads::Moved(last, p, true).empty() && last.axes.size() == p.axes.size(); if (!still) { since = ImGui::GetTime(); last = p; } if (ImGui::GetTime() - since > 0.35) { if (!setup.step) setup.rest = p; if (Pads::Moved(setup.rest, p, true).empty()) setup.wait = false; } ImGui::TextDisabled("Let go of everything first."); }
                else { if (const std::string s = Pads::Moved(setup.rest, p, axis); !s.empty()) { setup.layout[setup.step] = s; next(); } ImGui::TextDisabled("Waiting..."); }
                if (ImGui::Button("It Has None")) { setup.layout[setup.step].clear(); next(); } ImGui::SameLine();
            } else { ImGui::TextWrapped("That was all. Press Keep to use this in the editor and in all games on this computer or in this browser."); if (ImGui::Button("Keep")) { const PadLayout l = setup.layout; const std::string id = setup.id; setup = {}; ImGui::CloseCurrentPopup(); ImGui::EndPopup(); ImGui::PopID(); Pads::SetLayout(id, &l); break; } ImGui::SameLine(); }
            if (ImGui::Button("Cancel")) { setup = {}; ImGui::CloseCurrentPopup(); } ImGui::EndPopup();
        } else if (setup.id == p.id) setup = {};
        ImGui::PopID();
    }
    ImGui::Spacing();
}
}

bool ListeningForKey() { return listening.on || setup.step >= 0; }
void StopListening() { listening = {}; setup = {}; }

bool ControlsEditor(Actions::Map& map, const Actions::Map& original, bool project) {
    bool changed = false; const float em = ImGui::GetFontSize();
    // ---- how W changes
    if (ImGui::CollapsingHeader("Moving along W", ImGuiTreeNodeFlags_DefaultOpen)) {
        auto& w = map.w; ImGui::Indent(em * 0.5f);
        static const char* const modes[] = { "Glide while held", "One step per press", "Off" }, *const tips[] = { "The player moves along W as long as the key is held.", "Every press moves the player by the same distance along W.", "The player cannot move along W by itself." };
        for (int i = 0; i < 3; i++) { if (i) ImGui::SameLine(); changed |= ImGui::RadioButton(modes[i], &w.mode, i); Tip(tips[i]); }
        ImGui::SetNextItemWidth(em * 10); changed |= ImGui::SliderFloat("Step", &w.step, 0.05f, 5, "%.2f m", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp); Tip("How far one press, one notch of the mouse wheel or 100 pixels of mouse movement go.");
        ImGui::BeginDisabled(w.mode != Actions::WStyle::Glide); ImGui::SetNextItemWidth(em * 10); changed |= ImGui::SliderFloat("Speed", &w.speed, 0.05f, 4, "%.2f x walking", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp); ImGui::EndDisabled();
        changed |= ImGui::Checkbox("Walking and jumping also change W", &w.drift); Tip("By how much is set on each player controller: W Per X, W Per Y and W Per Z.");
        const char* section = nullptr;
        for (auto& c : Actions::WChoices()) {
            if (c.action != section) { section = c.action; ImGui::Spacing(); ImGui::TextUnformatted(section == Actions::kMoveW ? "Move along W with" : "Turn the view into W with"); }
            auto L = [](Key k) { const std::string n = Input::Label(k); return n.rfind("Pad ", 0) == 0 ? n.substr(4) : n; }; std::string pad = c.label; if (pad == "Gamepad: RB and LB") pad = "Gamepad: " + L(Key::PadRB) + " and " + L(Key::PadLB); else if (pad.rfind("Gamepad: hold LT", 0) == 0) pad = "Gamepad: hold " + L(Key::PadLT) + pad.substr(16);
            bool on = map.Has(c.action, c.bindings); ImGui::BeginDisabled(section == Actions::kMoveW && w.mode == Actions::WStyle::Off); ImGui::PushID(&c); const std::string keys = &c == &Actions::WChoices()[0] ? "Keys " + Input::Label(Key::E) + " and " + Input::Label(Key::Q) : pad; if (ImGui::Checkbox(keys.c_str(), &on)) { map.Set(c.action, c.bindings, on); changed = true; } ImGui::PopID(); ImGui::EndDisabled();
        }
        ImGui::Unindent(em * 0.5f); ImGui::Spacing();
    }
    Controllers();
    // ---- all actions
    if (listening.on) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) listening = {};
        else if (!listening.ready) { if (Quiet()) listening.ready = true; }
        else if (Actions::Action* a = map.Find(listening.action); !a) listening = {};
        else if (std::string t = Actions::Listen(a->axis); !t.empty()) {
            Actions::Binding b; if (Actions::Parse(t, b)) {
                if (listening.way < 0) b.scale = -b.scale; if (b.axis == Analog::Wheel || b.axis >= Analog::PadLeftX) if (!a->axis) b.scale = std::fabs(b.scale) * (t[0] == '-' ? -1.0f : 1.0f);
                if (listening.index >= 0 && listening.index < (int)a->bindings.size()) { b.with = a->bindings[listening.index].with == b.key && b.key != Key::Count ? Key::Count : a->bindings[listening.index].with; a->bindings[listening.index] = b; }
                else { bool there = false; for (auto& o : a->bindings) there |= o.Same(b); if (!there) a->bindings.push_back(b); }
                changed = true;
            }
            listening = {};
        }
    }
    if (!ImGui::CollapsingHeader("Actions", ImGuiTreeNodeFlags_DefaultOpen)) return changed;
    ImGui::PushTextWrapPos(0); ImGui::TextDisabled(project ? "Scripts ask for actions by name, such as input.pressed(\"Jump\"). Click a binding to change it." : "Click a binding to change it."); ImGui::PopTextWrapPos();
    std::string removeAction; const ImGuiStyle& st = ImGui::GetStyle();
    static InputTracker tracker; static std::map<std::string, InputEvent> seen; if (project) for (auto& e : tracker.Step(ImGui::GetIO().DeltaTime, !ImGui::GetIO().WantTextInput && !listening.on && setup.step < 0)) seen[e.action] = e;      // shows what a game would get
    if (ImGui::BeginTable("actions", project ? 4 : 2, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed, em * 9); ImGui::TableSetupColumn("Bindings", ImGuiTableColumnFlags_WidthStretch);
        if (project) { ImGui::TableSetupColumn("Hold", ImGuiTableColumnFlags_WidthFixed, em * 5); ImGui::TableSetupColumn("Event", ImGuiTableColumnFlags_WidthFixed, em * 5); ImGui::TableHeadersRow(); }
        for (auto& a : map.actions) {
            ImGui::PushID(a.name.c_str()); ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(a.name.c_str());
            const Actions::Action* first = original.Find(a.name);
            if (ImGui::BeginPopupContextItem("action")) { if (ImGui::MenuItem("Reset", nullptr, false, first && !Actions::SameBindings(*first, a))) { a.bindings = first->bindings; changed = true; } if (project && ImGui::MenuItem("Remove Action", nullptr, false, !a.builtin)) removeAction = a.name; ImGui::EndPopup(); }
            ImGui::TableNextColumn(); const float edge = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x; int remove = -1; bool begun = false;
            auto flow = [&](const std::string& t) { const float wide = ImGui::CalcTextSize(t.c_str(), nullptr, true).x + st.FramePadding.x * 2; if (begun && ImGui::GetItemRectMax().x + st.ItemSpacing.x + wide < edge) ImGui::SameLine(); begun = true; return ImGui::Button(t.c_str()); };
            for (int i = 0; i < (int)a.bindings.size(); i++) {
                auto& b = a.bindings[i]; ImGui::PushID(i); std::string t = Actions::Describe(b), shared; if (a.axis && b.key != Key::Count) t = (b.scale < 0 ? a.minus : a.plus) + ": " + t; if (listening.on && listening.action == a.name && listening.index == i) t = "...";
                for (auto& o : map.actions) for (auto& c : o.bindings) if (&c != &b && c.key == b.key && c.axis == b.axis && c.with == b.with) shared = o.name;
                if (!shared.empty()) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.75f, 0.3f, 1)); if (flow(t)) ImGui::OpenPopup("binding"); if (!shared.empty()) { ImGui::PopStyleColor(); ImGui::SetItemTooltip("Also used by %s", shared.c_str()); }
                if (ImGui::BeginPopup("binding")) {
                    if (ImGui::MenuItem("Press Another Key...")) listening = { a.name, b.scale < 0 ? -1 : 1, i, true, false, ImGui::GetTime() };
                    std::string p; if (KeyList("Choose Another", p, true, true)) { Actions::Binding n; Actions::Parse(p, n); if (n.key != Key::Count && b.scale < 0) n.scale = -1; n.with = n.key == b.with ? Key::Count : b.with; b = n; changed = true; ImGui::CloseCurrentPopup(); }
                    if (KeyList("Only While Holding", p, true, false)) { const Key k = Input::FromName(p.c_str()); if (k != b.key) { b.with = k; changed = true; } ImGui::CloseCurrentPopup(); }
                    if (b.with != Key::Count && ImGui::MenuItem(("Without " + Input::Label(b.with)).c_str())) { b.with = Key::Count; changed = true; }
                    if (a.axis || b.axis != Analog::Count) if (ImGui::MenuItem("Reverse")) { b.scale = -b.scale; changed = true; }
                    if (a.axis) { float s = std::fabs(b.scale); ImGui::SetNextItemWidth(em * 7); if (ImGui::SliderFloat("Strength", &s, 0.05f, 10, "%.2f", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp)) { b.scale = b.scale < 0 ? -s : s; changed = true; } }
                    ImGui::Separator(); if (ImGui::MenuItem("Remove")) remove = i; ImGui::EndPopup();
                }
                ImGui::PopID();
            }
            for (int way = 1; way >= (a.axis ? -1 : 1); way -= 2) {
                ImGui::PushID(100 + way); const bool on = listening.on && listening.action == a.name && listening.index < 0 && listening.way == way; const std::string t = on ? "Press a key, button or stick (Esc cancels)" : a.axis ? "+ " + (way > 0 ? a.plus : a.minus) : "+";
                if (on) ImGui::PushStyleColor(ImGuiCol_Button, st.Colors[ImGuiCol_ButtonActive]); if (flow(t + "###add")) ImGui::OpenPopup("add"); if (on) ImGui::PopStyleColor(); if (!on) Tip("Add a binding");
                if (ImGui::BeginPopup("add")) { if (ImGui::MenuItem("Press a Key...")) listening = { a.name, way, -1, true, false, ImGui::GetTime() }; std::string p; if (KeyList("Choose", p, true, true)) { Actions::Binding n; Actions::Parse(p, n); if (way < 0) n.scale = -n.scale; bool there = false; for (auto& o : a.bindings) there |= o.Same(n); if (!there) { a.bindings.push_back(n); changed = true; } ImGui::CloseCurrentPopup(); } ImGui::EndPopup(); }
                ImGui::PopID();
            }
            if (project) {
                ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-FLT_MIN); changed |= ImGui::DragFloat("##hold", &a.hold, 0.02f, 0, 60, a.hold > 0 ? "%.2f s" : "-", ImGuiSliderFlags_AlwaysClamp); Tip("How long it must be held until its event is complete. Letting go earlier cancels it. At 0 there is only start, progress and cancel.");
                ImGui::TableNextColumn(); if (auto it = seen.find(a.name); it != seen.end()) { auto& e = it->second; static const ImVec4 colors[] = { { 0.5f, 0.9f, 0.5f, 1 }, { 0.5f, 0.75f, 1, 1 }, { 1, 0.85f, 0.3f, 1 }, { 0.6f, 0.6f, 0.65f, 1 } }; ImGui::AlignTextToFramePadding(); ImGui::TextColored(colors[e.phase], "%s", InputEvent::Name(e.phase)); if (e.phase == InputEvent::Progress) ImGui::ProgressBar(a.hold > 0 ? e.progress : std::min(std::fabs(e.value), 1.0f), ImVec2(-FLT_MIN, 4), ""); }
            }
            if (remove >= 0) { a.bindings.erase(a.bindings.begin() + remove); changed = true; listening = {}; } ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (!removeAction.empty()) { map.actions.erase(std::remove_if(map.actions.begin(), map.actions.end(), [&](const Actions::Action& a) { return a.name == removeAction; }), map.actions.end()); changed = true; }
    if (project) {
        static char name[41] = ""; static bool axis = false; ImGui::Spacing(); ImGui::SetNextItemWidth(em * 10); ImGui::InputTextWithHint("##new", "New action", name, sizeof name); ImGui::SameLine(); ImGui::Checkbox("Two ways", &axis); Tip("For something with two directions, such as Zoom In and Zoom Out. Scripts read it with input.value."); ImGui::SameLine();
        ImGui::BeginDisabled(!Actions::GoodName(map, name)); if (ImGui::Button("Add Action")) { Actions::Action a; a.name = name; a.axis = axis; map.actions.push_back(a); name[0] = 0; changed = true; } ImGui::EndDisabled(); if (name[0] && !Actions::GoodName(map, name)) ImGui::SetItemTooltip("This name is taken, or it is the name of a key.");
    }
    ImGui::Spacing(); if (ImGui::Button("Reset All...")) ImGui::OpenPopup("reset");
    if (ImGui::BeginPopup("reset")) { ImGui::TextUnformatted(project ? "Use the default controls again? Your own actions stay." : "Use the game's own controls again?"); if (ImGui::Button("Reset")) { for (auto& a : map.actions) if (auto* o = original.Find(a.name)) { a.bindings = o->bindings; if (project) a.hold = o->hold; } map.w = original.w; changed = true; ImGui::CloseCurrentPopup(); } ImGui::SameLine(); if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup(); ImGui::EndPopup(); }
    return changed;
}

bool ControlsPage(bool& open) {
    if (!open) return false; auto* vp = ImGui::GetMainViewport(); const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f)); ImGui::SetNextWindowSize(ImVec2(std::min(em * 42, vp->Size.x * 0.95f), std::min(em * 38, vp->Size.y * 0.9f)));
    ImGui::Begin("Controls", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
    const bool busy = ListeningForKey(); if (ImGui::Button("Done", ImVec2(em * 8, 0)) || (!busy && ImGui::IsKeyPressed(ImGuiKey_Escape, false))) open = false;
    ImGui::BeginChild("list"); if (ControlsEditor(Actions::Current(), Actions::Project(), false) && !ImGui::IsAnyItemActive()) Actions::SaveUser(); static bool wasActive = false; const bool active = ImGui::IsAnyItemActive(); if ((wasActive && !active) || !open) Actions::SaveUser(); wasActive = active; ImGui::EndChild();
    ImGui::End(); if (!open) StopListening(); return true;
}
