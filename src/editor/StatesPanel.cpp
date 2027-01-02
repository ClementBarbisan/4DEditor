// The States panel: boxes for animations, and arrows for what leads from one to the next.
#define IMGUI_DEFINE_MATH_OPERATORS
#include "Editor.h"
#include "../engine/Assets.h"
#include "../engine/Log.h"
#include "../engine/Model.h"
#include "../engine/States.h"
#include "Icons.h"
#include "imgui_internal.h"
#include <algorithm>
#include <cmath>

static const char* const kAny = "Any State";
// The animations for states when no figure is selected: those of a figure in the scene that uses them, or else of every model, since the figure can be in a prefab.
static std::vector<std::string> ClipsFor(Scene& scene, const std::string& states) {
    std::vector<std::string> r; Animator* user = nullptr; scene.ForEach([&](GameObject& o) { if (auto* a = o.Get<Animator>(); a && !user && a->states == states) user = a; }); if (user) r = user->ModelClips();
    auto add = [&](const std::string& n) { if (std::find(r.begin(), r.end(), n) == r.end()) r.push_back(n); };
    if (r.empty()) for (auto& n : Models::List()) if (auto* m = Models::Find(n); m && m->Moves()) { if (Human::Is(m->skeleton)) { for (auto& c : Motion::Shared(*m)) add(c); for (auto& c : m->skeleton.clips) add(n + "/" + c.name); } else for (auto& c : m->skeleton.clips) add(c.name); }
    return r;
}
static Animator* AnimatorOf(GameObject* o) { for (auto* p = o; p; p = p->parent) if (auto* a = p->Get<Animator>()) return a; std::function<Animator*(GameObject&)> below = [&](GameObject& g) -> Animator* { if (auto* a = g.Get<Animator>()) return a; for (auto& c : g.children) if (!c->destroyed) if (auto* a = below(*c)) return a; return nullptr; }; return o ? below(*o) : nullptr; }

void Editor::OpenStates(const std::string& name) { statesView.name = name; statesView.state.clear(); statesView.way = -1; statesView.fit = true; focusTab = "States"; focusDelay = 1; }
StateMachine* Editor::EditStates() { auto* m = StateMachines::Find(statesView.name); if (!m || statesDirty == statesView.name) return m; CommitStates(); statesDirty = statesView.name; statesBefore = m->Save(); return m; }
void Editor::CommitStates() {
    CommitTerrain();       // wherever this is called, that is needed too
    if (statesDirty.empty()) return; const std::string name = std::move(statesDirty); statesDirty.clear(); auto* m = StateMachines::Find(name); if (!m || m->Save() == statesBefore) return;
    if (dirty) CommitUndo(); Step s; s.states = name; s.text = std::move(statesBefore); undo.push_back(std::move(s)); redo.clear(); StateMachines::Write(name);
}
void Editor::SwapStates(Step& s) { auto* m = StateMachines::Find(s.states); if (!m) return; std::string now = m->Save(); StateMachines::SetText(s.states, s.text); StateMachines::Write(s.states); s.text = std::move(now); statesView.way = -1; if (!m->Find(statesView.state)) statesView.state.clear(); }

// What a new file starts with: for a person walking, running and falling, for other models a state for each of their animations.
static StateMachine Begin(Animator* a) {
    StateMachine m; auto state = [&](const char* n, const std::string& clip, float x, float y) -> StateMachine::State& { StateMachine::State s; s.name = n; s.clip = clip; s.x = x; s.y = y; m.states.push_back(s); return m.states.back(); }; auto way = [&](const char* from, const char* to, const char* value, int test, float n, float fade) { StateMachine::Way w; w.from = from; w.to = to; w.rules = { { value, test, n } }; w.fade = fade; m.ways.push_back(w); };
    auto* h = a ? a->owner->Get<Humanoid>() : nullptr; if (h && !h->idle.empty() && !h->walk.empty()) {
        const Model* model = nullptr; if (auto* r = a->owner->Get<MeshRenderer>()) model = Models::Find(r->mesh); const float tall = Length(a->owner->World().m.Col(1));
        auto moving = [&](const char* n, const std::string& clip, float x, float y) { auto& s = state(n, clip, x, y); const float pace = model ? Motion::Pace(*model, clip) * tall : 0; if (pace > 1e-3f) { s.speed = 1 / pace; s.speedBy = "Speed"; } };       // feet as fast as the ground
        state("Stand", h->idle, 40, 40); moving("Walk", h->walk, 300, 40); way("Stand", "Walk", "Speed", StateMachine::Above, 0.2f, 0.18f); way("Walk", "Stand", "Speed", StateMachine::Below, 0.15f, 0.18f);
        if (!h->run.empty()) { moving("Run", h->run, 560, 40); way("Walk", "Run", "Speed", StateMachine::Above, h->runFrom, 0.18f); way("Run", "Walk", "Speed", StateMachine::Below, h->runFrom * 0.9f, 0.18f); }
        if (!h->air.empty()) { state("Fall", h->air, 300, 220); way("", "Fall", "On Ground", StateMachine::Off, 0, 0.12f); way("Fall", "Stand", "On Ground", StateMachine::On, 0, 0.15f); }
    } else if (a) { int i = 0; auto clips = a->ModelClips(); if (clips.empty() && !a->objectClip.empty()) clips.push_back(a->objectClip); for (auto& c : clips) if (i < 12) { std::string n = c.substr(c.rfind('/') + 1); if (m.Find(n)) continue; state(n.c_str(), c, 40 + (i % 3) * 260.0f, 40 + (i / 3) * 110.0f); i++; } }
    if (m.states.empty()) state("Start", "", 40, 40); m.start = m.states[0].name; float low = 0; for (auto& s : m.states) low = std::max(low, s.y); m.anyX = 40; m.anyY = std::max(low, 110.0f) + (m.states.size() > 4 ? 110 : 0); return m;
}
static std::string Free(const StateMachine& m, std::string base) { std::string n = base; for (int i = 2; m.Find(n) || n == kAny; i++) n = base + " " + std::to_string(i); return n; }
// The name changes while it is typed: a click on something else would otherwise come before the end of the typing, and the name would go to what was clicked.
static bool g_rename = false;            // the name field of the chosen state gets the keyboard
static bool Name(const char* label, const std::string& now, const std::function<bool(const std::string&)>& taken, std::string& out) {       // true: `out` is the new name
    static char text[64]; static ImGuiID editing = 0; const ImGuiID id = ImGui::GetID(label); char shown[64]; snprintf(shown, sizeof shown, "%s", now.c_str()); const bool mine = editing == id; ImGui::InputText(label, mine ? text : shown, 64); if (ImGui::IsItemActivated() && !mine) { editing = id; snprintf(text, sizeof text, "%s", shown); }
    if (editing != id) return false; out = text; while (!out.empty() && out.back() == ' ') out.pop_back(); const bool other = !out.empty() && out != now, no = other && taken(out);
    if (no && ImGui::IsItemActive()) ImGui::SetTooltip("'%s' exists already", out.c_str()); const bool typed = ImGui::IsItemEdited(); if (!ImGui::IsItemActive()) editing = 0; return typed && other && !no;
}

void Editor::StatesPanel() {
    auto& v = statesView; const float em = ImGui::GetFontSize(); const bool playing = play != Play::Stopped; Animator* a = AnimatorOf(Primary());
    if (a && a->owner->id != v.object) { v.object = a->owner->id; if (!a->states.empty() && a->states != v.name) { v.name = a->states; v.state.clear(); v.way = -1; v.fit = true; } } else if (!a) v.object = 0;
    if (auto* w = ImGui::FindWindowByName("Shader Graph"); w && w->DockId) ImGui::SetNextWindowDockID(w->DockId, ImGuiCond_FirstUseEver);      // layouts from before this panel existed
    const bool open = ImGui::Begin("States"); statesFocused = open && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows); if (!open) { ImGui::End(); return; }
    ImGui::SetNextItemWidth(em * 11); if (ImGui::BeginCombo("##file", v.name.empty() ? "(no states)" : v.name.c_str(), ImGuiComboFlags_HeightLarge)) { for (auto& n : StateMachines::List()) if (ImGui::Selectable(n.c_str(), n == v.name)) OpenStates(n); ImGui::EndCombo(); }
    ImGui::SameLine(); ImGui::BeginDisabled(playing); if (ImGui::Button(ICON_ADD " New...")) { ImGui::OpenPopup("new"); snprintf(v.fresh, sizeof v.fresh, "%s", a ? a->owner->name.c_str() : "States"); } ImGui::EndDisabled();
    if (ImGui::BeginPopup("new")) {
        ImGui::SetNextItemWidth(em * 12); if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere(); bool go = ImGui::InputText("Name", v.fresh, sizeof v.fresh, ImGuiInputTextFlags_EnterReturnsTrue); go |= ImGui::Button("Create"); if (a) ImGui::TextDisabled("'%s' will use it.", a->owner->name.c_str());
        if (go) { std::string base; for (char c : std::string(v.fresh)) base += (unsigned char)c < 32 || strchr("<>:\"/\\|?*", c) ? '_' : c; std::string n = base; const StateMachine m = Begin(a); bool ok = StateMachines::Create(n, m); for (int i = 2; i < 100 && !ok; i++) ok = StateMachines::Create(n = base + " " + std::to_string(i), m); if (ok) { OpenStates(n); if (a) { a->states = n; Changed(); } ImGui::CloseCurrentPopup(); } else LOG_ERROR("Could not create the animation states '%s'", base.c_str()); }
        ImGui::EndPopup();
    }
    StateMachine* m = StateMachines::Find(v.name); const bool runs = a && a->states == v.name;
    if (a && m && !runs && !playing) { ImGui::SameLine(); if (ImGui::Button(("Use for '" + a->owner->name + "'").c_str())) { a->states = v.name; Changed(); } }
    if (!m) { ImGui::TextWrapped("%s", !v.name.empty() ? ("The animation states '" + v.name + "' are missing or damaged.").c_str() : "States choose which animation plays: standing, walking, jumping... Select an object with an Animator and press New."); ImGui::End(); return; }
    if (playing) { ImGui::SameLine(); ImGui::AlignTextToFramePadding(); if (runs) ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "'%s' is in %s", a->owner->name.c_str(), a->State().empty() ? "no state" : a->State().c_str()); else ImGui::TextDisabled("Select an object that uses these states to watch it."); }

    // ---- the canvas
    const float side = std::min(em * 20, ImGui::GetContentRegionAvail().x * 0.45f); ImGui::BeginChild("canvas", ImVec2(-side, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGuiIO& io = ImGui::GetIO(); ImDrawList* dl = ImGui::GetWindowDrawList(); const ImVec2 origin = ImGui::GetCursorScreenPos(); ImVec2 size = ImMax(ImGui::GetContentRegionAvail(), ImVec2(50, 50)); const float unit = em / 16, width = 180, height = 56;
    if (v.fit) { v.fit = v.last.x != size.x || v.last.y != size.y; v.last = size; ImVec2 lo(m->anyX, m->anyY), hi(m->anyX + width, m->anyY + height); for (auto& s : m->states) { lo = ImMin(lo, ImVec2(s.x, s.y)); hi = ImMax(hi, ImVec2(s.x + width, s.y + height)); } v.zoom = std::clamp(std::min(size.x / (hi.x - lo.x + 80), size.y / (hi.y - lo.y + 80)) / unit, 0.35f, 1.1f); v.pan = size * 0.5f - (lo + hi) * 0.5f * v.zoom * unit; }
    const float k = v.zoom * unit; const ImVec2 mouse = io.MousePos; auto screen = [&](float x, float y) { return ImVec2(origin.x + v.pan.x + x * k, origin.y + v.pan.y + y * k); }; const ImVec2 at((mouse.x - origin.x - v.pan.x) / k, (mouse.y - origin.y - v.pan.y) / k);
    dl->AddRectFilled(origin, origin + size, IM_COL32(24, 25, 30, 255)); float grid = 32 * k; while (grid < 14) grid *= 4; for (float x = std::fmod(v.pan.x, grid); x < size.x; x += grid) if (x >= 0) dl->AddLine(ImVec2(origin.x + x, origin.y), ImVec2(origin.x + x, origin.y + size.y), IM_COL32(255, 255, 255, 9)); for (float y = std::fmod(v.pan.y, grid); y < size.y; y += grid) if (y >= 0) dl->AddLine(ImVec2(origin.x, origin.y + y), ImVec2(origin.x + size.x, origin.y + y), IM_COL32(255, 255, 255, 9));
    dl->AddText(ImVec2(origin.x + 8, origin.y + size.y - em - 8), IM_COL32(110, 114, 128, 255), playing ? "Right-drag: move   Wheel: zoom" : "Right-click: add a state   Drag from a dot: add a way   Right-drag: move   Wheel: zoom");
    ImGui::SetNextItemAllowOverlap(); ImGui::InvisibleButton("bg", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle); const bool back = ImGui::IsItemHovered(), pressed = ImGui::IsItemActivated() && ImGui::IsMouseClicked(0), inside = ImRect(origin, origin + size).Contains(mouse) && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    if (ImGui::IsItemActive() && (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0) || ImGui::IsMouseDragging(ImGuiMouseButton_Right, 4))) v.pan = v.pan + io.MouseDelta;
    if (inside && io.MouseWheel != 0) { const float z = std::clamp(v.zoom * std::pow(1.12f, io.MouseWheel), 0.25f, 2.0f); const ImVec2 q = mouse - origin; v.pan = q - (q - v.pan) * (z / v.zoom); v.zoom = z; }
    auto place = [&](const std::string& n) { if (n.empty()) return ImVec2(m->anyX, m->anyY); auto* s = m->Find(n); return s ? ImVec2(s->x, s->y) : ImVec2(); }; auto middle = [&](const std::string& n) { const ImVec2 p = place(n); return screen(p.x + width / 2, p.y + height / 2); };

    // Ways, behind the boxes. Several between the same two lie next to each other.
    int hot = -1; std::map<std::pair<std::string, std::string>, int> beside;
    auto arrow = [&](ImVec2 from, ImVec2 to, int lane, ImU32 col, float thick) {
        ImVec2 d = to - from; const float l = std::max(std::sqrt(d.x * d.x + d.y * d.y), 1.0f); d = d / l; const ImVec2 n(-d.y, d.x); const float off = (9 + lane * 14) * k; from = from + n * off; to = to + n * off; dl->AddLine(from, to, col, thick); const ImVec2 c = (from + to) * 0.5f; const float r = 7 * std::max(k, 0.7f); dl->AddTriangleFilled(c + d * r, c - d * r + n * r, c - d * r - n * r, col); return std::make_pair(from, to);
    };
    for (int i = 0; i < (int)m->ways.size(); i++) {
        auto& w = m->ways[i]; const int lane = beside[{ w.from, w.to }]++; const bool chosen = i == v.way, live = playing && runs && a->run.time < 0.4f && a->State() == w.to; const ImU32 col = chosen ? IM_COL32(255, 190, 90, 255) : live ? IM_COL32(140, 230, 150, 255) : IM_COL32(150, 154, 170, 255);
        if (w.from == w.to) { const ImVec2 p = place(w.to), c = screen(p.x + width * 0.8f - lane * 22, p.y); const float r = 15 * k; dl->AddCircle(c, r, col, 0, 2 * std::max(k, 0.6f)); const ImVec2 q = mouse - c; if (back && std::fabs(std::sqrt(q.x * q.x + q.y * q.y) - r) < 6) hot = i; continue; }
        auto e = arrow(middle(w.from), middle(w.to), lane, col, (chosen ? 3.0f : 2.0f) * std::max(k, 0.6f)); const ImVec2 p = ImLineClosestPoint(e.first, e.second, mouse) - mouse; if (back && p.x * p.x + p.y * p.y < 50) hot = i;
    }
    if (hot >= 0) { auto& w = m->ways[hot]; std::string t = (w.from.empty() ? kAny : w.from) + " to " + w.to; for (auto& r : w.rules) { char b[160]; if (r.test <= StateMachine::Below) snprintf(b, sizeof b, "\n%s %s %g", r.value.c_str(), r.test == StateMachine::Above ? "above" : "below", r.number); else snprintf(b, sizeof b, m->KindOf(r.value) == StateMachine::Trigger ? "\n%s" : r.test == StateMachine::On ? "\n%s is on" : "\n%s is off", r.value.c_str()); t += b; } if (w.wait > 0) t += "\nafter " + std::to_string((int)(w.wait * 100 + 0.5f)) + "% of the animation"; ImGui::SetTooltip("%s", t.c_str()); }
    if (pressed) { v.way = hot; v.state.clear(); v.any = false; }

    // Boxes
    std::string over; bool overBox = false, toMenu = false; std::string removed, renamed; (void)renamed; ImGui::PushFont(nullptr, 16 * k / ImGui::GetStyle().FontScaleDpi);
    for (int i = -1; i < (int)m->states.size(); i++) {
        const std::string name = i < 0 ? "" : m->states[i].name; const ImVec2 w = place(name), p = screen(w.x, w.y), e = p + ImVec2(width, height) * k; const bool any = i < 0, chosen = any ? v.any : name == v.state, start = !any && name == m->start, now = playing && runs && !any && a->State() == name; ImGui::PushID(i);
        dl->AddRectFilled(p + ImVec2(3, 4) * k, e + ImVec2(3, 4) * k, IM_COL32(0, 0, 0, 70), 7 * k); dl->AddRectFilled(p, e, any ? IM_COL32(58, 52, 80, 250) : start ? IM_COL32(40, 74, 58, 250) : IM_COL32(43, 45, 54, 250), 7 * k); dl->AddRect(p, e, chosen ? IM_COL32(255, 190, 90, 255) : now ? IM_COL32(140, 230, 150, 255) : IM_COL32(80, 84, 98, 255), 7 * k, 0, chosen || now ? 2.5f : 1.0f);
        dl->PushClipRect(p, e - ImVec2(8, 0) * k, true); dl->AddText(p + ImVec2(10, 7) * k, IM_COL32_WHITE, any ? kAny : name.c_str()); dl->AddText(p + ImVec2(10, 29) * k, IM_COL32(165, 170, 185, 255), any ? "from wherever it is" : m->states[i].clip.empty() ? "(no animation)" : m->states[i].clip.c_str()); dl->PopClipRect();
        if (now) { const float part = a->run.played; float t = 0, l = 0; if (part >= 0 && a->At(m->states[i].clip, t, l) && l > 0) dl->AddRectFilled(ImVec2(p.x + 6 * k, e.y - 6 * k), ImVec2(p.x + 6 * k + (e.x - p.x - 12 * k) * std::clamp(t / l, 0.0f, 1.0f), e.y - 3 * k), IM_COL32(140, 230, 150, 255), 2); }
        const ImVec2 dot(e.x, (p.y + e.y) / 2); const ImVec2 q = mouse - dot; const bool onDot = !playing && inside && q.x * q.x + q.y * q.y < 100 * std::max(k * k, 0.5f);
        ImGui::SetCursorScreenPos(p); ImGui::SetNextItemAllowOverlap(); ImGui::InvisibleButton("box", e - p, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight); if (ImRect(p, e).Contains(mouse) && inside) { over = name; overBox = true; }
        if (ImGui::IsItemActivated()) { v.state = name; v.any = any; v.way = -1; g_rename = !any && !playing && !onDot && ImGui::IsMouseDoubleClicked(0); if (onDot && ImGui::IsMouseClicked(0)) { v.linking = true; v.from = name; } }
        if (ImGui::IsItemActive() && !v.linking && !playing && ImGui::IsMouseDragging(0, 3)) if (auto* x = EditStates()) { if (any) { x->anyX += io.MouseDelta.x / k; x->anyY += io.MouseDelta.y / k; } else { x->states[i].x += io.MouseDelta.x / k; x->states[i].y += io.MouseDelta.y / k; } }
        if (!playing && ImGui::IsItemClicked(ImGuiMouseButton_Right)) { ImGui::OpenPopup("box menu"); }
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase); if (ImGui::BeginPopup("box menu")) {
            toMenu = true; if (ImGui::BeginMenu("New Way To")) { for (auto& s : m->states) if (ImGui::MenuItem(s.name.c_str())) { v.from = name; v.link = s.name; } ImGui::EndMenu(); }
            if (!any && ImGui::MenuItem("Start Here", nullptr, start, !start)) if (auto* x = EditStates()) x->start = name; if (!any && ImGui::MenuItem("Rename", "Double-click")) { v.state = name; v.any = false; v.way = -1; g_rename = true; } if (!any && ImGui::MenuItem("Delete", "Del")) removed = name; ImGui::EndPopup();
        }
        ImGui::PopFont(); if (!playing) { dl->AddCircleFilled(dot, (onDot ? 7 : 5) * k, IM_COL32(28, 29, 35, 255)); dl->AddCircle(dot, (onDot ? 7 : 5) * k, IM_COL32(190, 170, 255, 255), 0, 1.5f); } ImGui::PopID();
    }
    ImGui::PopFont();
    if (v.linking) { arrow(middle(v.from), mouse, 0, IM_COL32(255, 230, 150, 255), 2.5f); if (!ImGui::IsMouseDown(0)) { v.linking = false; if (overBox && !over.empty()) v.link = over; } }
    if (!v.link.empty()) { if (auto* x = EditStates(); x && x->Find(v.link)) { StateMachine::Way w; w.from = v.from; w.to = v.link; x->ways.push_back(w); v.way = (int)x->ways.size() - 1; v.state.clear(); v.any = false; } v.link.clear(); }
    if (back && !toMenu && !playing && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && std::fabs(io.MouseDragMaxDistanceSqr[1]) < 16) { v.menuX = at.x; v.menuY = at.y; ImGui::OpenPopup("add"); }
    if (ImGui::BeginPopup("add")) { if (ImGui::MenuItem(ICON_ADD "  New State")) if (auto* x = EditStates()) { StateMachine::State s; s.name = Free(*x, "State"); s.x = v.menuX; s.y = v.menuY; if (x->states.empty()) x->start = s.name; x->states.push_back(s); v.state = s.name; v.way = -1; v.any = false; } if (ImGui::MenuItem("Show All")) v.fit = true; ImGui::EndPopup(); }
    if (statesFocused && !playing && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) { if (v.way >= 0 && v.way < (int)m->ways.size()) { if (auto* x = EditStates()) x->ways.erase(x->ways.begin() + v.way); v.way = -1; } else if (!v.state.empty()) removed = v.state; }
    if (statesFocused && !io.WantTextInput && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false)) v.fit = true;
    if (!removed.empty()) if (auto* x = EditStates()) { x->Remove(removed); v.state.clear(); v.way = -1; } ImGui::EndChild();

    // ---- the chosen state or way, and the values
    ImGui::SameLine(); ImGui::BeginChild("side", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding); m = StateMachines::Find(v.name); auto measured = [](const std::string& n) { for (auto& x : StateMachine::Measured()) if (n == x.name) return true; return false; };
    ImGui::PushItemWidth(-em * 5.5f); ImGui::BeginDisabled(playing); auto pick = [&](const char* label, std::string& now, bool numbers, bool none) {
        bool c = false; const bool lost = !now.empty() && m->KindOf(now) < 0; if (lost) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.5f, 0.4f, 1)); const bool o = ImGui::BeginCombo(label, now.empty() ? "(none)" : now.c_str()); if (lost) ImGui::PopStyleColor(); if (!o) return false; if (none && ImGui::Selectable("(none)", now.empty())) { now.clear(); c = true; }
        for (auto& x : StateMachine::Measured()) if (!numbers || x.kind == StateMachine::Number) { if (ImGui::Selectable(x.name, now == x.name)) { now = x.name; c = true; } ImGui::SetItemTooltip("%s", x.help); } if (!m->values.empty()) ImGui::Separator(); for (auto& x : m->values) if ((!numbers || x.kind == StateMachine::Number) && ImGui::Selectable(x.name.c_str(), now == x.name)) { now = x.name; c = true; } ImGui::EndCombo(); return c; };
    if (auto* s = m->Find(v.state)) {
        ImGui::SeparatorText("State"); StateMachine::State n = *s; bool c = false; std::string to; ImGui::PushID(int(s - m->states.data())); if (g_rename && !ImGui::IsAnyItemActive() && !ImGui::IsMouseDown(0) && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) { ImGui::SetKeyboardFocusHere(); g_rename = false; } const bool changed = Name("Name", s->name, [&](const std::string& n) { return m->Find(n) || n == kAny; }, to); ImGui::PopID(); if (changed) { if (auto* x = EditStates()) { const std::string old = v.state; x->Rename(old, to); v.state = to; s = x->Find(to); n = *s; } }
        std::vector<std::string> own = a ? a->ModelClips() : ClipsFor(scene, v.name), list = Animations::List(); const bool lost = !n.clip.empty() && std::find(own.begin(), own.end(), n.clip) == own.end() && std::find(list.begin(), list.end(), n.clip) == list.end(); if (lost) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.5f, 0.4f, 1));
        const bool o = ImGui::BeginCombo("Animation", n.clip.empty() ? "(none)" : n.clip.c_str(), ImGuiComboFlags_HeightLarge); if (lost) ImGui::PopStyleColor(); if (o) { if (ImGui::Selectable("(none)", n.clip.empty())) { n.clip.clear(); c = true; } if (!own.empty()) ImGui::SeparatorText(a ? "From the 3D model" : "From the 3D models"); for (auto& x : own) if (ImGui::Selectable(x.c_str(), x == n.clip)) { n.clip = x; c = true; } if (!list.empty()) ImGui::SeparatorText("In this project"); for (auto& x : list) if (ImGui::Selectable(x.c_str(), x == n.clip)) { n.clip = x; c = true; } ImGui::EndCombo(); }
        c |= ImGui::Combo("Repeat", &n.loop, "Once\0Loop\0Ping-Pong\0"); c |= ImGui::DragFloat("Speed", &n.speed, 0.01f, -20, 20, "%.2f"); c |= pick("Times", n.speedBy, true, true); ImGui::SetItemTooltip("The speed is multiplied with this value. With Speed, feet go as fast as the ground.");
        bool start = m->start == s->name; if (ImGui::Checkbox("Starts here", &start) && start) if (auto* x = EditStates()) x->start = v.state; if (c) if (auto* x = EditStates()) if (auto* y = x->Find(v.state)) { n.x = y->x; n.y = y->y; *y = n; }
        ImGui::TextDisabled("Ways from here"); for (int i = 0; i < (int)m->ways.size(); i++) if (m->ways[i].from == v.state) { ImGui::PushID(i); if (ImGui::Selectable(("to " + m->ways[i].to).c_str())) { v.way = i; } ImGui::PopID(); } if (v.way >= 0) v.state.clear();
    } else if (v.way >= 0 && v.way < (int)m->ways.size()) {
        StateMachine::Way w = m->ways[v.way]; bool c = false; ImGui::SeparatorText("Way"); ImGui::TextWrapped("%s  >  %s", w.from.empty() ? kAny : w.from.c_str(), w.to.c_str()); float wait = w.wait * 100; if (ImGui::SliderFloat("Wait For", &wait, 0, 100, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) { w.wait = wait / 100; c = true; } ImGui::SetItemTooltip("How much of the animation has to play first. 100%%: until it is over.");
        c |= ImGui::DragFloat("Fade", &w.fade, 0.01f, 0, 10, "%.2f s", ImGuiSliderFlags_AlwaysClamp); ImGui::SetItemTooltip("How long one animation turns into the other"); ImGui::TextDisabled(w.rules.empty() ? w.wait > 0 ? "Always after that." : "Always, at once. Add a rule or let it wait." : w.rules.size() > 1 ? "When all of these are true:" : "When this is true:"); int gone = -1;
        for (int i = 0; i < (int)w.rules.size(); i++) {
            auto& r = w.rules[i]; ImGui::PushID(i); const float all = ImGui::GetContentRegionAvail().x, x = ImGui::GetFrameHeight(); int kind = m->KindOf(r.value); ImGui::SetNextItemWidth(kind == StateMachine::Trigger ? all - x - 4 : all * 0.42f); if (pick("##value", r.value, false, false)) { kind = m->KindOf(r.value); r.test = kind == StateMachine::Number ? StateMachine::Above : StateMachine::On; c = true; }
            if (kind == StateMachine::Number) { int t = r.test == StateMachine::Below; ImGui::SameLine(0, 2); ImGui::SetNextItemWidth(all * 0.27f); if (ImGui::Combo("##is", &t, "above\0below\0")) { r.test = t; c = true; } ImGui::SameLine(0, 2); ImGui::SetNextItemWidth(all * 0.31f - x - 8); c |= ImGui::DragFloat("##n", &r.number, 0.02f, 0, 0, "%.2f"); }
            else if (kind == StateMachine::Switch) { int t = r.test == StateMachine::Off; ImGui::SameLine(0, 2); ImGui::SetNextItemWidth(all * 0.58f - x - 6); if (ImGui::Combo("##is", &t, "is on\0is off\0")) { r.test = t ? StateMachine::Off : StateMachine::On; c = true; } } ImGui::SameLine(0, 2); if (ImGui::Button(ICON_DELETE)) gone = i; ImGui::PopID();
        }
        if (gone >= 0) { w.rules.erase(w.rules.begin() + gone); c = true; } if (ImGui::Button(ICON_ADD " Rule")) { w.rules.push_back({ "Speed", StateMachine::Above, 0.2f }); c = true; } ImGui::SameLine(); const bool del = ImGui::Button("Delete Way"); if (c || del) if (auto* x = EditStates()) { if (del) { x->ways.erase(x->ways.begin() + v.way); v.way = -1; } else x->ways[v.way] = w; }
    } else ImGui::TextWrapped(v.any ? "Ways from here can be taken in every state, for example to fall or to get hurt." : "Click a state or a way to change it.");
    ImGui::EndDisabled();

    ImGui::SeparatorText("Values"); int gone = -1; static const char* const kinds[] = { "Number", "Switch", "Trigger" }; for (int i = 0; i < (int)m->values.size(); i++) {
        auto x = m->values[i]; ImGui::PushID(i); const float all = ImGui::GetContentRegionAvail().x, b = ImGui::GetFrameHeight(); bool c = false; std::string to; ImGui::BeginDisabled(playing); ImGui::SetNextItemWidth(all * 0.55f); if (Name("##name", x.name, [&](const std::string& n) { return m->KindOf(n) >= 0; }, to)) if (auto* y = EditStates()) { y->RenameValue(x.name, to); x.name = to; } ImGui::EndDisabled(); ImGui::SameLine(0, 4);
        if (playing && runs) { std::string e; float now = a->Value(x.name); ImGui::SetNextItemWidth(all * 0.45f - 8); if (x.kind == StateMachine::Trigger) { if (ImGui::Button("Set off")) a->SetValue(x.name, 1, e); } else if (x.kind == StateMachine::Switch) { bool on = now != 0; if (ImGui::Checkbox("##v", &on)) a->SetValue(x.name, on, e); } else if (ImGui::DragFloat("##v", &now, 0.02f)) a->SetValue(x.name, now, e); }
        else { ImGui::BeginDisabled(playing); if (x.kind == StateMachine::Trigger) { ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("trigger"); } else if (x.kind == StateMachine::Switch) { bool on = x.start != 0; if (ImGui::Checkbox("##v", &on)) { x.start = on; c = true; } } else { ImGui::SetNextItemWidth(all * 0.45f - b - 10); c |= ImGui::DragFloat("##v", &x.start, 0.02f); } ImGui::SetItemTooltip("%s at the beginning", kinds[x.kind]); ImGui::SameLine(all - b + ImGui::GetCursorStartPos().x); if (ImGui::Button(ICON_DELETE)) gone = i; ImGui::EndDisabled(); }
        if (c) if (auto* y = EditStates()) y->values[i] = x; ImGui::PopID();
    }
    if (gone >= 0) if (auto* y = EditStates()) y->values.erase(y->values.begin() + gone);
    ImGui::BeginDisabled(playing); if (ImGui::Button(ICON_ADD " Value")) ImGui::OpenPopup("value"); ImGui::EndDisabled(); if (ImGui::BeginPopup("value")) { static const char* const help[] = { "A number, such as health", "On or off, such as angry", "Happens once, such as a jump or a hit" }; for (int i = 0; i < 3; i++) { if (ImGui::MenuItem(kinds[i])) if (auto* y = EditStates()) { std::string n = kinds[i]; for (int q = 2; y->KindOf(n) >= 0; q++) n = std::string(kinds[i]) + " " + std::to_string(q); y->values.push_back({ n, i, 0 }); } ImGui::SetItemTooltip("%s", help[i]); } ImGui::EndPopup(); }
    ImGui::TextDisabled("Measured"); for (auto& x : StateMachine::Measured()) { if (playing && runs) { if (x.kind == StateMachine::Switch) ImGui::Text("%s: %s", x.name, a->Value(x.name) != 0 ? "on" : "off"); else ImGui::Text("%s: %.2f", x.name, a->Value(x.name)); } else ImGui::TextUnformatted(x.name); ImGui::SetItemTooltip("%s", x.help); }
    ImGui::PopItemWidth(); ImGui::EndChild(); ImGui::End();
}
