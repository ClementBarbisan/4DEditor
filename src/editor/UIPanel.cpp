// Making the interface of a game: ready-made pieces, and placing them with the mouse in the Game view while the game is stopped.
#define IMGUI_DEFINE_MATH_OPERATORS
#include "Editor.h"
#include "GameView.h"
#include "../engine/Assets.h"
#include "../engine/Log.h"
#include "../engine/UI.h"
#include <algorithm>
#include <cmath>
#include <filesystem>

template <class T> static T* Element(GameObject* o, int anchor, float x, float y, float w = 0, float h = 0) { auto* e = o->Add<T>(); e->anchor = anchor; e->x = x; e->y = y; if (w > 0) e->width = w; if (h > 0) e->height = h; return e; }

static const char* const kMenuScript = R"(-- Opens and closes a menu. "Window" is the object below this one that holds it.
properties = { key = "Tab", open_at_start = false }

local window
local function show(on)
  window.active = on
end

function start()
  window = self:find_child("Window")
  show(properties.open_at_start)
  event("menu_continue"):connect(function() show(false) end)
  event("menu_restart"):connect(function() scene.load(scene.name()) end)
end

function update(dt)
  if input.pressed(properties.key) or input.pressed("PadBack") or input.pressed("VRY") then show(not window.active) end
end
)";

void Editor::UIMenu(GameObject* parent, const std::function<void(GameObject*)>& done) {
    auto make = [&](const char* name, GameObject* in) { auto* o = scene.Create(name, in); return o; }; const int middle = UIElement::Center;
    if (ImGui::MenuItem("Text")) { auto* o = make("Text", parent); Element<UIText>(o, middle, 0, 0)->align = 1; done(o); }
    if (ImGui::MenuItem("Image")) { auto* o = make("Image", parent); Element<UIImage>(o, middle, 0, 0); done(o); }
    if (ImGui::MenuItem("Panel")) { auto* o = make("Panel", parent); Element<UIPanel>(o, middle, 0, 0); done(o); }
    if (ImGui::MenuItem("Button")) { auto* o = make("Button", parent); Element<UIButton>(o, middle, 0, 0); done(o); }
    if (ImGui::MenuItem("Bar")) { auto* o = make("Bar", parent); Element<UIBar>(o, middle, 0, 0); done(o); }
    if (ImGui::MenuItem("Slider")) { auto* o = make("Slider", parent); Element<UISlider>(o, middle, 0, 0); done(o); }
    if (ImGui::MenuItem("Switch")) { auto* o = make("Switch", parent); Element<UIToggle>(o, middle, 0, 0); done(o); }
    if (ImGui::MenuItem("W Radar")) { auto* o = make("W Radar", parent); o->Add<UIRadar>(); done(o); } ImGui::SetItemTooltip("A map of what is near the player along W: kata on the left, ana on the right, ahead at the top");
    ImGui::SeparatorText("In the world");
    if (ImGui::MenuItem("Canvas")) {
        auto* o = make("Canvas", parent); if (!parent) { const Camera4 cam = SceneCamera(); Vec4 ahead = cam.basis.Col(2); o->SetWorldPosition(cam.pos + ahead * 4.0f); ahead.y = 0; ahead -= cam.basis.Col(3) * Dot(ahead, cam.basis.Col(3)); if (Dot(ahead, ahead) > 1e-3f) { ahead = Normalize(ahead); Mat4 turn = cam.basis; turn.SetCol(2, ahead); turn.SetCol(1, Axis(1)); if (std::fabs(cam.basis.Col(0).y) < 1e-3f && std::fabs(cam.basis.Col(3).y) < 1e-3f) o->SetWorldRotation(Orthonormalize(turn)); } } else o->transform.position = { 0, 2, 0, 0 };
        o->Add<UICanvas>(); auto* w = make("Window", o); Element<UIPanel>(w, middle, 0, 0, 0, 0); auto* t = Element<UIText>(make("Title", w), UIElement::Top, 0, 60, 900, 120); t->text = "Hello"; t->size = 90; t->align = 1; auto* b = Element<UIButton>(make("Button", w), UIElement::Bottom, 0, -70, 500, 130); b->text = "Click me"; b->size = 60; done(o);
    }
    ImGui::SetItemTooltip("A surface in the scene, for signs, screens and menus that float in the world. What you put below it in the Hierarchy is shown on it.");
    ImGui::SeparatorText("Ready to use");
    if (ImGui::MenuItem("Health Bar")) { auto* o = make("Health Bar", parent); auto* b = Element<UIBar>(o, UIElement::BottomLeft, 40, -40); b->value = "health"; b->amount = b->max = 100; b->text = "Health"; done(o); }
    ImGui::SetItemTooltip("Shows the game's value \"health\", from 0 to 100. Scripts change it: game.health = 80");
    if (ImGui::MenuItem("Bar Above Object", nullptr, false, parent || Primary())) { auto* on = parent ? parent : Primary(); auto* o = make("Bar", on); o->transform.position = { 0, 1.2f, 0, 0 }; auto* b = Element<UIBar>(o, middle, 0, 0, 140, 16); b->atObject = true; done(o); }
    ImGui::SetItemTooltip("Follows the object in the scene, for the health of an enemy. Scripts change its Amount.");
    if (ImGui::MenuItem("Score")) { auto* o = make("Score", parent); auto* t = Element<UIText>(o, UIElement::TopRight, -40, 30, 500); t->text = "Score: {score}"; t->align = 2; done(o); }
    if (ImGui::MenuItem("Menu")) {
        const std::string file = Assets::Root() + "/scripts/Menu.lua"; std::error_code ec; if (!std::filesystem::exists(std::filesystem::u8path(file), ec) && !WriteTextFile(file, kMenuScript)) LOG_ERROR("Could not write %s", file.c_str());
        auto* o = make("Menu", parent); if (auto* s = dynamic_cast<LuaScript*>(o->Add("LuaScript"))) s->script = "Menu.lua"; auto* w = make("Window", o); Element<UIPanel>(w, middle, 0, 0, 640, 620);
        auto* t = Element<UIText>(make("Title", w), UIElement::Top, 0, 30, 560, 90); t->text = "Menu"; t->size = 64; t->align = 1;
        auto button = [&](const char* text, const char* event, float y) { auto* b = Element<UIButton>(make(text, w), UIElement::Top, 0, y, 480, 80); b->text = text; b->event = event; }; button("Continue", "menu_continue", 160); button("Start again", "menu_restart", 265);
        auto* v = Element<UIText>(make("Volume", w), UIElement::Top, 0, 390, 480, 50); v->text = "Volume"; v->size = 32; Element<UISlider>(make("Volume slider", w), UIElement::Top, 0, 445, 480, 60); done(o);
    }
    ImGui::SetItemTooltip("Opens with Tab, the Back button of a gamepad or Y in VR. Its script is scripts/Menu.lua");
}

void Editor::PlaceUI(ImVec2 pos, ImVec2 size, bool hovered) {
    auto* dl = ImGui::GetWindowDrawList(); UI::Measure(scene, size.x, size.y); DrawUI(*renderer, dl, pos, size, scene, false); const auto all = UI::Layout(scene, scene.ui.width); const float k = size.y / 1080, em = ImGui::GetFontSize(); const ImVec2 mouse = ImGui::GetIO().MousePos;
    if (all.empty()) { uiDrag = 0; return; } dl->PushClipRect(pos, pos + size, true); const UI::Placed *chosen = nullptr, *under = nullptr; GameObject* main = Primary();
    for (auto& p : all) { if (p.rect.Has((mouse.x - pos.x) / k, (mouse.y - pos.y) / k)) under = &p; if (p.element->owner == main) chosen = &p; }
    auto corner = [&](const UI::Placed& p) { return pos + ImVec2(p.rect.x + p.rect.w, p.rect.y + p.rect.h) * k; }; const bool grip = hovered && chosen && std::max(std::fabs(mouse.x - corner(*chosen).x), std::fabs(mouse.y - corner(*chosen).y)) < em * 0.6f;
    if (hovered && ImGui::IsMouseClicked(0)) {
        if (!grip && under) { if (under->element->owner != main) Select(under->element->owner->id, ImGui::GetIO().KeyCtrl); chosen = under; } uiDrag = grip ? 2 : under ? 1 : 0; uiMouse = mouse;
        if (uiDrag) { auto& e = *chosen->element; uiStart[0] = e.x; uiStart[1] = e.y; uiStart[2] = e.width; uiStart[3] = e.height; }
    }
    if (uiDrag && !ImGui::IsMouseDown(0)) { if (chosen && (mouse.x != uiMouse.x || mouse.y != uiMouse.y)) Changed(); uiDrag = 0; }
    if (uiDrag && chosen && (std::fabs(mouse.x - uiMouse.x) + std::fabs(mouse.y - uiMouse.y) > 2)) {
        auto& e = *chosen->element; const float step = ImGui::GetIO().KeyAlt ? 1.0f : 10.0f; const float d[2] = { (mouse.x - uiMouse.x) / k, (mouse.y - uiMouse.y) / k }; float* place[2] = { &e.x, &e.y }, *length[2] = { &e.width, &e.height }; const int side[2] = { e.anchor % 3, e.anchor / 3 };
        auto round = [&](float v) { return std::round(v / step) * step; };
        for (int i = 0; i < 2; i++) {
            if (uiStart[2 + i] <= 0) continue;          // as wide as what it is in: there is only a margin
            if (uiDrag == 1) { *place[i] = round(uiStart[i] + d[i]); continue; }
            const float now = std::max(round(uiStart[2 + i] + d[i]), step), more = now - uiStart[2 + i]; *length[i] = now; *place[i] = uiStart[i] + more * side[i] / 2.0f;         // the opposite corner stays where it is
        }
    }
    for (auto& p : UI::Layout(scene, scene.ui.width)) if (IsSelected(p.element->owner->id) || (hovered && !uiDrag && under && p.element == under->element)) {
        const bool own = IsSelected(p.element->owner->id); const ImVec2 a = pos + ImVec2(p.rect.x, p.rect.y) * k, b = corner(p); dl->AddRect(a, b, own ? IM_COL32(255, 190, 70, 255) : IM_COL32(255, 255, 255, 120), 0, own ? 2.0f : 1.0f); if (own && p.element->owner == main) dl->AddRectFilled(b - ImVec2(em, em) * 0.3f, b + ImVec2(em, em) * 0.3f, IM_COL32(255, 190, 70, 255));
    }
    if (grip || uiDrag == 2) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE); dl->PopClipRect();
}
