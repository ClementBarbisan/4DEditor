// The node editor for shader graphs. Changes show in the preview and in the scene at once; the file is written when saving.
#define IMGUI_DEFINE_MATH_OPERATORS
#include "Editor.h"
#include "AssetFiles.h"
#include "../engine/Assets.h"
#include "../engine/CustomShader.h"
#include "../engine/Log.h"
#include "../engine/Material.h"
#include "../engine/Mesh4D.h"
#include "../engine/ShaderGraph.h"
#include "Icons.h"
#include "imgui_internal.h"
#include <cstring>
#include <filesystem>
#include <map>
#include <set>

namespace fs = std::filesystem;

struct Editor::OpenGraph {
    std::string name, saved, current; ShaderGraph g; std::vector<std::string> undo, redo;
    ImVec2 pan{ 0, 0 }, lastSize; float zoom = 1; bool open = true, select = true, fit = true, showCode = false;
    std::set<int> selection; int previewNode = 0;
    std::string code, error, compiled; int errorNode = 0; std::vector<int> lines;
    // Dragging: a new connection, a selection box or nodes
    bool linking = false, detached = false; GraphLink link; bool fromOutput = false; bool boxing = false; ImVec2 boxStart; int dragNode = 0;
    ImVec2 menuAt; bool openMenu = false, menuLink = false; std::string clipboard;
    RenderTarget view; int shape = 1; Mat4 rotation;
    fs::file_time_type time{};
    bool Modified() const { return current != saved; }
};

namespace {
std::string FileOf(const std::string& name) { return Assets::Root() + "/shaders/" + name + ".graph4d"; }
fs::file_time_type TimeOf(const std::string& name) { std::error_code ec; auto t = fs::last_write_time(fs::u8path(FileOf(name)), ec); return ec ? fs::file_time_type() : t; }
const char* const kPreviewShader = "~preview";
ImU32 CategoryColor(const std::string& c) {
    if (c == "Output") return IM_COL32(150, 60, 70, 255);
    if (c == "Values") return IM_COL32(150, 105, 40, 255);
    if (c == "Surface" || c == "Screen") return IM_COL32(50, 110, 125, 255);
    if (c == "Textures") return IM_COL32(125, 65, 130, 255);
    if (c == "Math") return IM_COL32(62, 85, 145, 255);
    if (c == "Vectors") return IM_COL32(75, 75, 150, 255);
    if (c == "Patterns") return IM_COL32(60, 120, 75, 255);
    if (c == "Colors") return IM_COL32(150, 80, 110, 255);
    return IM_COL32(95, 95, 105, 255);
}
ImU32 PinColor(int size) { static const ImU32 c[] = { IM_COL32(170, 200, 230, 255), IM_COL32(175, 180, 190, 255), IM_COL32(150, 220, 120, 255), IM_COL32(245, 200, 90, 255), IM_COL32(200, 130, 245, 255) }; return c[std::clamp(size, 0, 4)]; }
bool Input(const char* id, std::string& s, bool multiline = false, ImVec2 size = {}) {
    auto grow = [](ImGuiInputTextCallbackData* d) { if (d->EventFlag == ImGuiInputTextFlags_CallbackResize) { auto* t = (std::string*)d->UserData; t->resize(d->BufTextLen); d->Buf = t->data(); } return 0; };
    return multiline ? ImGui::InputTextMultiline(id, s.data(), s.capacity() + 1, size, ImGuiInputTextFlags_CallbackResize, grow, &s) : ImGui::InputText(id, s.data(), s.capacity() + 1, ImGuiInputTextFlags_CallbackResize, grow, &s);
}
float SegmentDistance(ImVec2 p, ImVec2 a, ImVec2 b) { ImVec2 q = ImLineClosestPoint(a, b, p) - p; return std::sqrt(q.x * q.x + q.y * q.y); }
}

bool Editor::AnyGraphModified() const { for (auto& g : graphs) if (g->Modified()) return true; return false; }
bool Editor::SaveAllGraphs() { bool ok = true; for (auto& g : graphs) if (g->Modified()) ok &= SaveGraph(*g); return ok; }

void Editor::OpenGraphFile(const std::string& name) {
    OpenGraph* o = nullptr; for (auto& g : graphs) if (g->name == name) o = g.get();
    if (!o) {
        auto n = std::make_shared<OpenGraph>(); std::string text, error; n->name = name;
        if (!ReadTextFile(FileOf(name), text)) { LOG_ERROR("Could not open shader graph %s", name.c_str()); return; }
        if (!n->g.Load(text, error)) { LOG_ERROR("%s.graph4d is damaged: %s", name.c_str(), error.c_str()); return; }
        n->saved = n->current = n->g.Save(); n->time = TimeOf(name);
        graphs.push_back(std::move(n)); o = graphs.back().get();
    }
    o->select = true; focusTab = "Shader Graph"; focusDelay = 2;
}
std::vector<std::pair<std::string, std::string>> Editor::UnsavedGraphs() const { std::vector<std::pair<std::string, std::string>> r; for (auto& g : graphs) if (g->Modified()) r.push_back({ g->name, g->current }); return r; }
void Editor::RenameOpenGraphs(const Rename& r) {
    auto now = [&](std::string& n) { if (n.empty()) return; const std::string p = r.MapPath(FileOf(n)), folder = Assets::Root() + "/shaders/"; n = p.substr(folder.size(), p.size() - folder.size() - 8); }; for (auto& g : graphs) { if (const std::string old = g->name; now(g->name), g->name != old) g->select = true; } now(activeGraph);
}
void Editor::CloseDeletedGraphs(const std::string& path) { graphs.erase(std::remove_if(graphs.begin(), graphs.end(), [&](auto& g) { return AssetFiles::Within(FileOf(g->name), path); }), graphs.end()); }
void Editor::OpenUnsavedGraph(const std::string& name, const std::string& text) { OpenGraphFile(name); for (auto& g : graphs) if (g->name == name) { ShaderGraph n; std::string e; if (n.Load(text, e)) { g->g = n; g->current = n.Save(); g->fit = true; } } }
bool Editor::SaveGraph(OpenGraph& g) {
    if (!WriteTextFile(FileOf(g.name), g.current)) { LOG_ERROR("Could not write shader graph %s", g.name.c_str()); return false; }
    g.saved = g.current; g.time = TimeOf(g.name); thumbnails.clear(); return true;
}

void Editor::GraphPanel(float dt) {
    if (auto* sv = ImGui::FindWindowByName("Scene")) if (sv->DockId) ImGui::SetNextWindowDockID(sv->DockId, ImGuiCond_FirstUseEver);
    static double nextLook = 0;
    if (ImGui::GetTime() > nextLook) {           // files changed by another program
        nextLook = ImGui::GetTime() + 1;
        for (auto& g : graphs) if (auto t = TimeOf(g->name); t != g->time) {
            std::string text, error; ShaderGraph n; g->time = t;
            if (g->Modified()) { LOG_WARN("%s.graph4d was changed outside the editor. Saving here will replace that version.", g->name.c_str()); continue; }
            if (ReadTextFile(FileOf(g->name), text) && n.Load(text, error)) { g->g = n; g->saved = g->current = n.Save(); g->undo.clear(); g->redo.clear(); g->selection.clear(); }
        }
    }
    bool visible = ImGui::Begin("Shader Graph", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    graphFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    if (!visible) { ImGui::End(); return; }

    if (ImGui::Button(ICON_ADD " New")) ImGui::OpenPopup("new");
    if (ImGui::BeginPopup("new")) { if (ImGui::MenuItem("For Materials...")) OpenNewShader(false, true); if (ImGui::MenuItem("Fullscreen...")) OpenNewShader(true, true); ImGui::EndPopup(); }
    ImGui::SameLine(); if (ImGui::Button(ICON_FOLDER " Open")) ImGui::OpenPopup("open");
    if (ImGui::BeginPopup("open")) {
        bool any = false; for (auto& n : Shaders::List()) if (Shaders::IsGraph(Shaders::FileName(n))) { any = true; if (ImGui::MenuItem(n.c_str())) OpenGraphFile(n); }
        if (!any) ImGui::TextDisabled("There are no shader graphs yet");
        ImGui::EndPopup();
    }
    OpenGraph* cur = nullptr; for (auto& g : graphs) if (g->name == activeGraph) cur = g.get();
    ImGui::SameLine(); ImGui::BeginDisabled(!cur || !cur->Modified()); if (ImGui::Button(ICON_SAVE " Save")) SaveGraph(*cur); ImGui::SetItemTooltip("Ctrl+S"); ImGui::EndDisabled();
    ImGui::SameLine(); ImGui::BeginDisabled(!cur); if (ImGui::Button("Frame All")) cur->fit = true;
    bool code = cur && cur->showCode; ImGui::SameLine(); if (ImGui::Checkbox("Code", &code)) cur->showCode = code; ImGui::SetItemTooltip("Show the HLSL this graph produces"); ImGui::EndDisabled();
    GameObject* target = Primary();
    if (cur && target && !cur->g.fullscreen && target->Get<MeshRenderer>()) {
        auto* m = target->Get<MeshRenderer>(); bool used = m->Look().shader == cur->name; ImGui::SameLine(); ImGui::BeginDisabled(used || !m->material.empty());
        if (ImGui::Button((used ? "Used by " + target->name : "Apply to " + target->name).c_str())) { m->shader = cur->name; Changed(); }
        ImGui::EndDisabled(); if (!m->material.empty()) ImGui::SetItemTooltip("This object uses the material '%s'. Choose the shader there.", m->material.c_str());
    }

    if (graphs.empty()) {
        ImGui::Spacing(); ImGui::TextWrapped("A shader graph builds the look of a surface, or an effect over the whole image, by connecting nodes. Create one with New.");
        activeGraph.clear(); ImGui::End(); return;
    }
    if (ImGui::BeginTabBar("graphs", ImGuiTabBarFlags_FittingPolicyScroll)) {
        for (auto& p : graphs) {
            OpenGraph& g = *p; ImGui::PushID(g.name.c_str());
            ImGuiTabItemFlags f = (g.Modified() ? ImGuiTabItemFlags_UnsavedDocument : 0) | (g.select ? ImGuiTabItemFlags_SetSelected : 0); g.select = false;
            if (ImGui::BeginTabItem(g.name.c_str(), &g.open, f)) {
                activeGraph = g.name; float side = ImGui::GetFontSize() * 17; ImVec2 room = ImGui::GetContentRegionAvail(); if (room.x < side * 2) side = 0;
                ImGui::BeginChild("canvas", ImVec2(room.x - (side > 0 ? side + 8 : 0), 0), 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
                GraphCanvas(g); ImGui::EndChild();
                if (side > 0) { ImGui::SameLine(); ImGui::BeginChild("side", ImVec2(0, 0)); GraphPreview(g, side, dt); ImGui::EndChild(); }
                ImGui::EndTabItem();
            }
            ImGui::PopID();
        }
        ImGui::EndTabBar();
    }
    // Take a step for undo once an edit is finished, and pass the result on to everything that uses the shader.
    static double compileAt = 0;
    for (auto& g : graphs) {
        if (g->name != activeGraph) continue;
        std::string now = g->g.Save();
        if (now != g->current && !ImGui::IsAnyItemActive()) { g->undo.push_back(g->current); if (g->undo.size() > 200) g->undo.erase(g->undo.begin()); g->redo.clear(); g->current = now; }
        std::string wanted = now + std::to_string(g->previewNode);
        if (wanted == g->compiled) { compileAt = 0; continue; }
        if (compileAt == 0) compileAt = ImGui::GetTime() + 0.12;            // wait for a pause while a value is being dragged
        if (ImGui::GetTime() < compileAt && !g->compiled.empty()) continue;
        compileAt = 0; g->compiled = wanted; int line = 0; g->error.clear(); g->errorNode = 0; std::string code; std::vector<int> lines;
        if (!g->g.Hlsl(code, lines, g->error, g->errorNode)) continue;
        g->code = code; g->lines = lines; ShaderInfo info = Shaders::Parse(code);
        if (!renderer->CheckShader(g->name, info, g->error, line)) { g->errorNode = line > 0 && line <= (int)lines.size() ? lines[line - 1] : 0; if (g->error.empty()) g->error = "it does not compile"; continue; }
        if (auto* live = Shaders::Find(g->name); !live || live->code != info.code || !live->ok) { Shaders::SetText(g->name, code, lines); thumbnails.clear(); }
        std::string e; int bad = 0; if (g->previewNode && g->g.Hlsl(code, lines, e, bad, g->previewNode)) Shaders::SetText(kPreviewShader, code, lines); else g->previewNode = 0;
    }
    for (auto& g : graphs) if (!g->open && g->Modified() && closingScript.empty()) { closingScript = g->name; ImGui::OpenPopup("Close graph"); }
    if (ImGui::BeginPopupModal("Close graph", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        OpenGraph* g = nullptr; for (auto& o : graphs) if (o->name == closingScript) g = o.get();
        ImGui::Text("Save changes to %s first?", closingScript.c_str()); bool done = !g;
        if (ImGui::Button("Save") && g) done = SaveGraph(*g);
        ImGui::SameLine(); if (ImGui::Button("Don't Save") && g) { g->current = g->saved; done = true; }
        ImGui::SameLine(); if (ImGui::Button("Cancel") && g) { g->open = true; done = true; }
        if (done) { closingScript.clear(); ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
    graphs.erase(std::remove_if(graphs.begin(), graphs.end(), [&](auto& g) { bool gone = !g->open && !g->Modified(); if (gone) { Shaders::Reload(g->name); thumbnails.clear(); } return gone; }), graphs.end());
    ImGui::End();
}

void Editor::GraphAddMenu(OpenGraph& g) {
    if (g.openMenu) { ImGui::OpenPopup("add node"); g.openMenu = false; nodeFilter[0] = 0; }
    if (!ImGui::BeginPopup("add node")) return;
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14); bool enter = ImGui::InputTextWithHint("##find", "Search nodes", nodeFilter, sizeof nodeFilter, ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::BeginChild("list", ImVec2(ImGui::GetFontSize() * 14, ImGui::GetFontSize() * 20)); std::string category; const GraphType* pick = nullptr;
    for (auto& t : GraphTypes()) {
        if (!(t.where & (g.g.fullscreen ? GraphType::Fullscreen : GraphType::Material))) continue;
        if (g.menuLink && (g.fromOutput ? t.in.empty() : t.out.empty())) continue;
        if (t.kind == GraphType::Output && std::any_of(g.g.nodes.begin(), g.g.nodes.end(), [&](auto& n) { return n.type == t.name; })) continue;
        if (nodeFilter[0] && !ImStristr(t.name, nullptr, nodeFilter, nullptr) && !ImStristr(t.category, nullptr, nodeFilter, nullptr)) continue;
        if (category != t.category) { category = t.category; ImGui::SeparatorText(t.category); }
        if (ImGui::Selectable(t.name) || (enter && !pick)) pick = &t;
        ImGui::SetItemTooltip("%s", t.help);
    }
    ImGui::EndChild();
    if (pick) {
        int id = g.g.Add(pick->name, g.menuAt.x, g.menuAt.y).id; g.selection = { id };
        if (g.menuLink) { if (g.fromOutput) { g.link.to = id; g.link.input = 0; } else { g.link.from = id; g.link.output = 0; g.g.Find(id)->x -= 180; } g.g.Connect(g.link); }
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void Editor::GraphCanvas(OpenGraph& g) {
    ImGuiIO& io = ImGui::GetIO(); ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 origin = ImGui::GetCursorScreenPos(), size = ImGui::GetContentRegionAvail(); size = { std::max(size.x, 50.0f), std::max(size.y, 50.0f) };
    const float unit = ImGui::GetFontSize() / 16, width = 158;       // graph units are pixels at 100%
    if (g.fit && !g.g.nodes.empty()) {
        g.fit = g.lastSize.x != size.x || g.lastSize.y != size.y; g.lastSize = size; ImVec2 lo(1e9f, 1e9f), hi(-1e9f, -1e9f);
        for (auto& n : g.g.nodes) { auto* t = FindGraphType(n.type); lo = ImMin(lo, ImVec2(n.x, n.y)); hi = ImMax(hi, ImVec2(n.x + width, n.y + 34 + 26 * (t->in.size() + t->out.size() + (t->kind != GraphType::Plain) * 2))); }
        g.zoom = std::clamp(std::min(size.x / (hi.x - lo.x + 60), size.y / (hi.y - lo.y + 60)) / unit, 0.3f, 1.15f);
        g.pan = size * 0.5f - (lo + hi) * 0.5f * g.zoom * unit;
    }
    const float k = g.zoom * unit; auto screen = [&](float x, float y) { return ImVec2(origin.x + g.pan.x + x * k, origin.y + g.pan.y + y * k); };
    ImVec2 mouse = io.MousePos, at((mouse.x - origin.x - g.pan.x) / k, (mouse.y - origin.y - g.pan.y) / k);
    dl->AddRectFilled(origin, origin + size, IM_COL32(24, 25, 30, 255)); float grid = 32 * k; while (grid < 14) grid *= 4;
    for (float x = std::fmod(g.pan.x, grid); x < size.x; x += grid) if (x >= 0) dl->AddLine(ImVec2(origin.x + x, origin.y), ImVec2(origin.x + x, origin.y + size.y), IM_COL32(255, 255, 255, 9));
    for (float y = std::fmod(g.pan.y, grid); y < size.y; y += grid) if (y >= 0) dl->AddLine(ImVec2(origin.x, origin.y + y), ImVec2(origin.x + size.x, origin.y + y), IM_COL32(255, 255, 255, 9));

    dl->AddText(ImVec2(origin.x + 8, origin.y + size.y - ImGui::GetFontSize() - 8), IM_COL32(110, 114, 128, 255), "Right-click: add a node   Drag from a dot: connect   Right-drag: move   Wheel: zoom");

    ImGui::SetNextItemAllowOverlap(); ImGui::InvisibleButton("bg", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    bool background = ImGui::IsItemHovered(), pressed = ImGui::IsItemActivated();
    bool inside = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImRect(origin, origin + size).Contains(mouse);
    if (ImGui::IsItemActive() && (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0) || ImGui::IsMouseDragging(ImGuiMouseButton_Right, 4))) g.pan = g.pan + io.MouseDelta;
    if (inside && io.MouseWheel != 0 && !io.KeyCtrl) { float z = std::clamp(g.zoom * std::pow(1.12f, io.MouseWheel), 0.25f, 2.0f); ImVec2 m = mouse - origin; g.pan = m - (m - g.pan) * (z / g.zoom); g.zoom = z; }

    ImGui::PushFont(nullptr, 16 * k / ImGui::GetStyle().FontScaleDpi); ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(5 * k, 2 * k)); ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4 * k); ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4 * k, 3 * k)); ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, ImVec2(4 * k, 3 * k));
    const float row = 26 * k, pad = 9 * k, w = width * k, title = 27 * k, radius = 5 * k;
    struct Pin { int node, index; bool output; ImVec2 p; int size; }; std::vector<Pin> pins;
    auto pinAt = [&](int node, int index, bool output) { for (auto& p : pins) if (p.node == node && p.index == index && p.output == output) return p; return Pin{}; };
    dl->ChannelsSplit(2); dl->ChannelsSetCurrent(1);
    int remove = 0, hoveredNode = 0; static ImVec2 pressedAt;
    std::vector<int> order; for (auto& n : g.g.nodes) if (!g.selection.count(n.id)) order.push_back(n.id); for (auto& n : g.g.nodes) if (g.selection.count(n.id)) order.push_back(n.id);
    for (int id : order) {
        GraphNode& n = *g.g.Find(id); const GraphType& t = *FindGraphType(n.type); ImGui::PushID(id);
        bool wide = t.kind == GraphType::Code; float nw = wide ? w * 1.5f : w; ImVec2 p = screen(n.x, n.y);
        int rows = (int)(t.in.size() + t.out.size()), extra = t.kind == GraphType::Value ? n.type == "Switch" ? 2 : n.exposed ? n.type == "Number" ? 4 : 3 : 2 : t.kind == GraphType::Texture ? 2 : t.kind == GraphType::Plane ? 1 : t.kind == GraphType::Code ? 3 : 0;
        ImVec2 end(p.x + nw, p.y + title + (rows + extra) * row + 6 * k); bool selected = g.selection.count(id) > 0;
        if (ImRect(p, end).Contains(mouse)) hoveredNode = id;
        dl->AddRectFilled(p + ImVec2(3 * k, 4 * k), end + ImVec2(3 * k, 4 * k), IM_COL32(0, 0, 0, 70), 7 * k);
        dl->AddRectFilled(p, end, IM_COL32(43, 45, 54, 250), 7 * k); dl->AddRectFilled(p, ImVec2(end.x, p.y + title - 2 * k), CategoryColor(t.category), 7 * k, ImDrawFlags_RoundCornersTop);
        dl->AddRect(p, end, id == g.errorNode ? IM_COL32(255, 90, 80, 255) : selected ? IM_COL32(255, 190, 90, 255) : IM_COL32(80, 84, 98, 255), 7 * k, 0, id == g.errorNode || selected ? 2.0f : 1.0f);
        dl->AddText(p + ImVec2(pad, 4 * k), IM_COL32_WHITE, t.name);
        if (id == g.previewNode) dl->AddText(ImVec2(end.x - 24 * k, p.y + 4 * k), IM_COL32(255, 220, 120, 255), ICON_EYE);

        ImGui::SetCursorScreenPos(p); ImGui::SetNextItemAllowOverlap(); ImGui::InvisibleButton("node", end - p, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
        if (ImGui::IsItemActivated() && !g.linking) { if (io.KeyCtrl || io.KeyShift) { if (selected) g.selection.erase(id); else g.selection.insert(id); } else if (!selected) g.selection = { id }; }
        if (ImGui::IsItemActive() && !g.linking && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3)) { ImVec2 d = io.MouseDelta; for (int s : g.selection) if (auto* m = g.g.Find(s)) { m->x += d.x / k; m->y += d.y / k; } }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal) && mouse.y < p.y + title && *t.help && !ImGui::IsAnyItemActive()) { ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase); ImGui::BeginTooltip(); ImGui::PushTextWrapPos(ImGui::GetFontSize() * 20); ImGui::TextUnformatted(t.help); ImGui::PopTextWrapPos(); ImGui::EndTooltip(); ImGui::PopFont(); }
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) ImGui::OpenPopup("node menu");
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase);
        if (ImGui::BeginPopup("node menu")) {
            if (!t.out.empty() && ImGui::MenuItem(id == g.previewNode ? "Stop Previewing This Node" : "Preview This Node")) g.previewNode = id == g.previewNode ? 0 : id;
            if (ImGui::MenuItem("Disconnect")) g.g.links.erase(std::remove_if(g.g.links.begin(), g.g.links.end(), [&](auto& l) { return l.from == id || l.to == id; }), g.g.links.end());
            if (ImGui::MenuItem("Delete", "Del")) remove = id;
            ImGui::EndPopup();
        }
        ImGui::PopFont();

        float y = p.y + title; auto text = [&](float x, const char* s, ImU32 c) { dl->AddText(ImVec2(x, y + 4 * k), c, s); };
        for (size_t i = 0; i < t.out.size(); i++, y += row) {
            float tw = ImGui::CalcTextSize(t.out[i].name).x; text(end.x - pad - tw, t.out[i].name, IM_COL32(215, 218, 228, 255)); pins.push_back({ id, (int)i, true, { end.x, y + row * 0.5f }, t.out[i].size });
        }
        ImGui::SetCursorScreenPos(ImVec2(p.x + pad, y + 2 * k)); ImGui::PushItemWidth(nw - 2 * pad);
        auto next = [&](int lines = 1) { y += row * lines; ImGui::SetCursorScreenPos(ImVec2(p.x + pad, y + 2 * k)); };
        if (t.kind == GraphType::Value) {
            if (n.type == "Number") { ImGui::DragFloat("##value", &n.value.x, n.min < n.max ? (n.max - n.min) / 200 : 0.01f, n.min, n.max, "%.4g"); }
            else if (n.type == "Color") { ImGui::ColorEdit4("##value", &n.value.x, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaPreviewHalf); ImGui::SameLine(); char hex[16]; snprintf(hex, sizeof hex, "#%02X%02X%02X", (int)(ImSaturate(n.value.x) * 255 + .5f), (int)(ImSaturate(n.value.y) * 255 + .5f), (int)(ImSaturate(n.value.z) * 255 + .5f)); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(hex); }
            else if (n.type == "Vector") ImGui::DragFloat4("##value", &n.value.x, 0.01f, 0, 0, "%.3g");
            else { bool on = n.value.x > 0.5f; if (ImGui::Checkbox("On", &on)) n.value.x = on ? 1.0f : 0.0f; }
            next();
            if (n.type != "Switch") { if (ImGui::Checkbox("Inspector", &n.exposed) && n.exposed && n.name.empty()) { n.name = n.type; for (auto& c : n.name) c = (char)tolower(c); n.name += std::to_string(id); } next(); }
            if (n.exposed || n.type == "Switch") { Input("##name", n.name); ImGui::SetItemTooltip("Name in the Inspector"); next(); }
            if (n.exposed && n.type == "Number") { ImGui::DragFloatRange2("##range", &n.min, &n.max, 0.05f, 0, 0, "%.4g", "%.4g"); ImGui::SetItemTooltip("Smallest and largest value; equal for no limits"); next(); }
        } else if (t.kind == GraphType::Texture) {
            ImGui::PushFont(nullptr, 16 * k / ImGui::GetStyle().FontScaleDpi);
            if (ImGui::BeginCombo("##image", n.text.empty() ? "(no image)" : n.text.c_str())) { if (ImGui::Selectable("(no image)", n.text.empty())) n.text.clear(); for (auto& f : Textures::List()) if (ImGui::Selectable(f.c_str(), f == n.text)) n.text = f; ImGui::EndCombo(); }
            if (ImGui::BeginDragDropTarget()) { if (auto* d = ImGui::AcceptDragDropPayload("TEXTURE")) n.text = (const char*)d->Data; ImGui::EndDragDropTarget(); }
            ImGui::PopFont(); next(); if (n.name.empty()) n.name = "image" + std::to_string(id); Input("##name", n.name); ImGui::SetItemTooltip("Name in the Inspector"); next();
        } else if (t.kind == GraphType::Plane) { ImGui::Combo("##plane", &n.plane, "XY\0XZ\0XW\0YZ\0YW\0ZW\0"); next(); }
        else if (t.kind == GraphType::Code) { Input("##code", n.text, true, ImVec2(nw - 2 * pad, row * 3 - 4 * k)); next(3); }
        ImGui::PopItemWidth();
        for (size_t i = 0; i < t.in.size(); i++, y += row) {
            auto& pin = t.in[i]; pins.push_back({ id, (int)i, false, { p.x, y + row * 0.5f }, pin.size }); bool connected = g.g.InputOf(id, (int)i) != nullptr;
            text(p.x + pad, pin.name, connected ? IM_COL32(215, 218, 228, 255) : IM_COL32(165, 170, 185, 255));
            if (connected || (pin.fallback && t.kind == GraphType::Output)) continue;
            if (pin.fallback) { const char* s = g.g.fullscreen ? "pixel" : "position"; text(end.x - pad - ImGui::CalcTextSize(s).x, s, IM_COL32(110, 115, 130, 255)); continue; }
            ImGui::PushID((int)i); float left = std::max(ImGui::CalcTextSize(pin.name).x + 2 * pad, nw * (pin.size > 1 ? 0.3f : 0.5f)); ImGui::SetCursorScreenPos(ImVec2(p.x + left, y + 2 * k)); ImGui::SetNextItemWidth(nw - left - pad);
            float* v = &n.in[i].x; if (pin.size > 1) ImGui::DragScalarN("##in", ImGuiDataType_Float, v, pin.size, 0.01f, nullptr, nullptr, "%.2g"); else ImGui::DragFloat("##in", v, std::max(std::fabs(*v) * 0.01f, 0.01f), 0, 0, "%.3g");
            ImGui::PopID();
        }
        ImGui::PopID();
    }

    // Connections, drawn behind the nodes
    const Pin* hot = nullptr; float reach = 11 * std::max(k, 0.6f); for (auto& p : pins) { ImVec2 d = p.p - mouse; if (inside && d.x * d.x + d.y * d.y < reach * reach) { hot = &p; reach = std::sqrt(d.x * d.x + d.y * d.y); } }
    auto curve = [&](ImVec2 a, ImVec2 b, ImU32 c, float thick) { float h = std::clamp(std::fabs(b.x - a.x) * 0.5f, 30 * k, 120 * k); dl->AddBezierCubic(a, ImVec2(a.x + h, a.y), ImVec2(b.x - h, b.y), b, c, thick); };
    dl->ChannelsSetCurrent(0); int hotLink = -1;
    for (size_t i = 0; i < g.g.links.size(); i++) {
        auto& l = g.g.links[i]; Pin a = pinAt(l.from, l.output, true), b = pinAt(l.to, l.input, false); float h = std::clamp(std::fabs(b.p.x - a.p.x) * 0.5f, 30 * k, 120 * k); ImVec2 last = a.p;
        if (background && !hot) for (int s = 1; s <= 20; s++) { ImVec2 q = ImBezierCubicCalc(a.p, ImVec2(a.p.x + h, a.p.y), ImVec2(b.p.x - h, b.p.y), b.p, s / 20.0f); if (SegmentDistance(mouse, last, q) < 6) hotLink = (int)i; last = q; }
        curve(a.p, b.p, hotLink == (int)i ? IM_COL32_WHITE : PinColor(a.size), 2.4f * std::max(k, 0.6f));
    }
    if (g.linking) { Pin fixed = g.fromOutput ? pinAt(g.link.from, g.link.output, true) : pinAt(g.link.to, g.link.input, false); ImVec2 a = fixed.p, b = hot && hot->output != g.fromOutput ? hot->p : mouse; if (!g.fromOutput) std::swap(a, b); curve(a, b, IM_COL32(255, 230, 150, 255), 2.6f * std::max(k, 0.6f)); }
    dl->ChannelsMerge();
    for (auto& p : pins) {
        bool used = p.output ? std::any_of(g.g.links.begin(), g.g.links.end(), [&](auto& l) { return l.from == p.node && l.output == p.index; }) : g.g.InputOf(p.node, p.index) != nullptr;
        dl->AddCircleFilled(p.p, radius + (hot == &p ? 2 : 0), IM_COL32(28, 29, 35, 255)); if (used || hot == &p) dl->AddCircleFilled(p.p, radius - 1 + (hot == &p ? 2 : 0), PinColor(p.size)); dl->AddCircle(p.p, radius + (hot == &p ? 2 : 0), PinColor(p.size), 0, 1.5f);
    }
    ImGui::PopStyleVar(4); ImGui::PopFont();

    bool popup = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && hot && !popup) {
        g.linking = true; g.detached = false; g.fromOutput = hot->output; g.boxing = false;
        if (hot->output) { g.link.from = hot->node; g.link.output = hot->index; }
        else if (auto* l = g.g.InputOf(hot->node, hot->index)) { g.link = *l; g.fromOutput = g.detached = true; g.g.links.erase(g.g.links.begin() + (l - g.g.links.data())); }   // pick up the existing connection
        else { g.link.to = hot->node; g.link.input = hot->index; }
        ImGui::SetActiveID(ImGui::GetID("linking"), ImGui::GetCurrentWindow());      // keeps nodes and fields from reacting
    }
    if (g.linking) {
        ImGui::KeepAliveID(ImGui::GetID("linking"));
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            g.linking = false; ImGui::ClearActiveID();
            if (hot && hot->output != g.fromOutput) {
                if (g.fromOutput) { g.link.to = hot->node; g.link.input = hot->index; } else { g.link.from = hot->node; g.link.output = hot->index; }
                if (!g.g.Connect(g.link)) LOG_WARN("These nodes cannot be connected: that would make a loop");
            } else if (!hot && !hoveredNode && inside && !g.detached) { g.openMenu = g.menuLink = true; g.menuAt = at; }
        }
    } else if (pressed && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        if (io.KeyAlt && hotLink >= 0) g.g.links.erase(g.g.links.begin() + hotLink); else { g.boxing = true; g.boxStart = at; if (!io.KeyCtrl && !io.KeyShift) g.selection.clear(); }
    }
    if (g.boxing) {
        ImVec2 a = screen(g.boxStart.x, g.boxStart.y); ImRect box(ImMin(a, mouse), ImMax(a, mouse)); dl->AddRectFilled(box.Min, box.Max, IM_COL32(255, 200, 100, 30)); dl->AddRect(box.Min, box.Max, IM_COL32(255, 200, 100, 140));
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) { g.boxing = false; if (box.GetWidth() > 4 || box.GetHeight() > 4) for (auto& n : g.g.nodes) { auto* t = FindGraphType(n.type); if (box.Overlaps(ImRect(screen(n.x, n.y), screen(n.x + width, n.y + 27 + 26 * (t->in.size() + t->out.size()))))) g.selection.insert(n.id); } }
    }
    if (background && !popup && ((ImGui::IsMouseReleased(ImGuiMouseButton_Right) && ImGui::GetMouseDragDelta(ImGuiMouseButton_Right, 4).x == 0 && ImGui::GetMouseDragDelta(ImGuiMouseButton_Right, 4).y == 0) || ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))) { g.openMenu = true; g.menuLink = false; g.menuAt = at; g.boxing = false; }

    if (graphFocused && !io.WantTextInput && !popup && !ImGui::IsAnyItemActive()) {
        auto swap = [&](std::vector<std::string>& from, std::vector<std::string>& to) { if (from.empty()) return; std::string e; to.push_back(g.current); g.current = from.back(); from.pop_back(); g.g.Load(g.current, e); g.current = g.g.Save(); };
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z)) swap(g.undo, g.redo);
        else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y)) swap(g.redo, g.undo);
        else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S)) { if (g.Modified()) SaveGraph(g); }
        else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_A)) for (auto& n : g.g.nodes) g.selection.insert(n.id);
        else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D) && !g.selection.empty()) {
            std::map<int, int> copy; auto nodes = g.g.nodes; auto links = g.g.links;
            for (auto& n : nodes) if (g.selection.count(n.id) && FindGraphType(n.type)->kind != GraphType::Output) { GraphNode c = n; c.id = g.g.nextId++; c.x += 30; c.y += 30; copy[n.id] = c.id; g.g.nodes.push_back(c); }
            for (auto& l : links) if (copy.count(l.to)) g.g.links.push_back({ copy.count(l.from) ? copy[l.from] : l.from, l.output, copy[l.to], l.input });
            g.selection.clear(); for (auto& c : copy) g.selection.insert(c.second);
        }
        else if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) { for (int id : g.selection) g.g.Remove(id); g.selection.clear(); }
        else if (ImGui::IsKeyPressed(ImGuiKey_F, false)) g.fit = true;
        else if (inside && ImGui::IsKeyPressed(ImGuiKey_Space, false)) { g.openMenu = true; g.menuLink = false; g.menuAt = at; }
    }
    if (remove) { g.g.Remove(remove); g.selection.erase(remove); }
    if (g.previewNode && !g.g.Find(g.previewNode)) g.previewNode = 0;
    GraphAddMenu(g);
    if (!g.error.empty()) { ImVec2 p(origin.x + 8, origin.y + size.y - ImGui::GetFrameHeight() - 6); dl->AddRectFilled(p - ImVec2(4, 4), ImVec2(p.x + ImGui::CalcTextSize(g.error.c_str()).x + 30, p.y + ImGui::GetFrameHeight()), IM_COL32(70, 25, 25, 235), 4); dl->AddText(p, IM_COL32(255, 150, 140, 255), (ICON_ERROR "  " + g.error).c_str()); }
}

void Editor::GraphPreview(OpenGraph& g, float width, float dt) {
    ImVec2 size(ImGui::GetContentRegionAvail().x, width * 0.85f), pos = ImGui::GetCursorScreenPos(); renderer->Resize(g.view, (int)size.x, (int)size.y);
    static const char* shapes[] = { "Tesseract", "Hypersphere", "24-Cell", "Duocylinder" }; std::string shader = g.previewNode ? kPreviewShader : g.name;
    ImGui::InvisibleButton("view", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    if (g.g.fullscreen) {                         // over what the game camera sees
        static FullscreenEffect effect; effect.shader = shader; Shaders::Sync(effect.properties, shader); auto* camera = FindGameCamera(scene); std::vector<const FullscreenEffect*> none;
        Camera4 cam = camera ? camera->View() : SceneCamera(); RenderOptions opt; opt.time = ShaderTime(); opt.applyEffects = false; opt.effects = { &effect };
        renderer->Render(g.view, cam, scene, opt);
    } else {
        static MeshRenderer look; static GameObject stand, lamp; static Light* light = nullptr;
        if (!light) { light = lamp.Add<Light>(); light->intensity = 2; lamp.transform.rotation = RotatePlane(YZ, -90 * kDeg) * RotatePlane(XY, -35 * kDeg) * RotatePlane(YZ, 50 * kDeg); }
        // Settings of the selected object are used when it has this shader.
        static_cast<Surface&>(look) = Surface(); if (auto* o = Primary()) if (auto* m = o->Get<MeshRenderer>(); m && m->Look().shader == g.name) static_cast<Surface&>(look) = m->Look();
        look.shader = shader; look.stencil = Surface::NoStencil; look.depth = Surface::DepthNormal; look.material.clear(); Shaders::Sync(look.shaderProperties, shader);
        if (ImGui::IsItemActive()) { ImVec2 d = ImGui::GetIO().MouseDelta; bool w = ImGui::IsMouseDown(ImGuiMouseButton_Right); g.rotation = Orthonormalize(RotatePlane(w ? XW : XZ, d.x * 0.01f) * RotatePlane(w ? YW : YZ, d.y * 0.01f) * g.rotation); }
        else g.rotation = Orthonormalize(RotatePlane(XZ, dt * 0.3f) * RotatePlane(XW, dt * 0.2f) * g.rotation);
        const Mesh4D* mesh = GetMesh(shapes[g.shape]); DrawItem it; it.mesh = mesh; it.material = &look; it.scale = Vec4(1, 1, 1, 1) * (1 / mesh->radius); it.rotation = g.rotation; it.world.m = g.rotation * Diagonal(it.scale); it.worldRadius = 1;
        Camera4 cam; cam.pos = { 0, 0, -3.6f, 0 }; cam.fovY = 38 * kDeg; RenderOptions opt; opt.shadows = false; opt.sky = false; opt.time = ShaderTime();
        renderer->Render(g.view, cam, { it }, { light }, Environment(), opt);
    }
    ImGui::GetWindowDrawList()->AddImage((ImTextureID)(intptr_t)g.view.srv.Get(), pos, pos + size);
    if (!g.g.fullscreen) { ImGui::SetNextItemWidth(-1); ImGui::Combo("##shape", &g.shape, shapes, 4); }
    if (g.previewNode) { ImGui::TextWrapped("Showing one node."); ImGui::SameLine(); if (ImGui::SmallButton("Show result")) g.previewNode = 0; }
    ImGui::Spacing();
    if (g.showCode) {
        ImGui::SeparatorText("HLSL"); if (ImGui::Button("Copy")) ImGui::SetClipboardText(g.code.c_str());
        ImGui::PushFont(ImGui::GetIO().Fonts->Fonts.Size > 1 ? ImGui::GetIO().Fonts->Fonts[1] : nullptr, 0); ImGui::BeginChild("code", ImVec2(0, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar); ImGui::TextUnformatted(g.code.c_str()); ImGui::EndChild(); ImGui::PopFont();
        return;
    }
    auto* info = Shaders::Find(g.name); if (info && !info->properties.empty()) { ImGui::SeparatorText("Inspector values"); for (auto& p : info->properties) ImGui::BulletText("%s", p.name.c_str()); }
    else ImGui::TextDisabled("Tick Inspector on a value\nto change it per material.");
}
