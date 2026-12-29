#include "UI.h"
#include "Components.h"
#include "Input.h"
#include "Script.h"
#include "Sound.h"
#include "VR.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>

REGISTER_COMPONENT(UIPanel, "UI");
REGISTER_COMPONENT(UIText, "UI");
REGISTER_COMPONENT(UIImage, "UI");
REGISTER_COMPONENT(UIBar, "UI");
REGISTER_COMPONENT(UIButton, "UI");
REGISTER_COMPONENT(UISlider, "UI");
REGISTER_COMPONENT(UIToggle, "UI");
REGISTER_COMPONENT(UIRadar, "UI");

void UIElement::ReflectPlace(Visitor& v) {
    static const char* const names[] = { "Top left", "Top", "Top right", "Left", "Center", "Right", "Bottom left", "Bottom", "Bottom right" };
    v.Enum("Anchor", anchor, names, 9); v.Float("X", x, 1); v.Float("Y", y, 1); v.Float("Width", width, 1, 0, 4000); v.Float("Height", height, 1, 0, 4000); v.Float("Opacity", opacity, 0.01f, 0, 1); v.Bool("At Object", atObject);
}
void UIPanel::Reflect(Visitor& v) { v.Color("Color", color); v.Float("Rounding", rounding, 0.5f, 0, 500); ReflectPlace(v); }
void UIText::Reflect(Visitor& v) { static const char* const a[] = { "Left", "Center", "Right" }; v.Text("Text", text); v.Float("Font Size", size, 0.5f, 4, 400); v.Color("Color", color); v.Enum("Align", align, a, 3); v.Bool("Shadow", shadow); ReflectPlace(v); }
void UIImage::Reflect(Visitor& v) { v.TextureRef("Texture", texture); v.Color("Color", color); v.Bool("Keep Shape", keepShape); ReflectPlace(v); }
void UIBar::Reflect(Visitor& v) { v.Text("Game Value", value); v.Float("Amount", amount, 0.01f); v.Float("Max", max, 0.1f, 0.001f, 1000000); v.Text("Text", text); v.Color("Color", color); v.Color("Background", back); v.Bool("Upright", upright); ReflectPlace(v); }
void UIButton::Reflect(Visitor& v) { v.Text("Text", text); v.Text("Event", event); v.SceneRef("Open Scene", scene); v.Float("Font Size", size, 0.5f, 4, 400); v.Color("Color", color); v.Color("Text Color", textColor); ReflectPlace(v); }
void UISlider::Reflect(Visitor& v) { v.Text("Game Value", value); v.Float("Start", start, 0.01f); v.Float("Min", min, 0.01f); v.Float("Max", max, 0.01f); v.Text("Event", event); v.Color("Color", color); ReflectPlace(v); }
void UIToggle::Reflect(Visitor& v) { v.Text("Text", text); v.Text("Game Value", value); v.Bool("Start", start); v.Text("Event", event); v.Float("Font Size", size, 0.5f, 4, 400); v.Color("Color", color); ReflectPlace(v); }
void UIRadar::Reflect(Visitor& v) { v.Float("Range W", range, 0.1f, 0.5f, 1000); v.Float("Range Ahead", ahead, 0.1f, 0.5f, 1000); v.Float("Range Sides", sides, 0.1f, 0.1f, 1000); v.LayerRef("Only Layers", layers, true); v.Bool("Names", names); v.Color("Color", color); ReflectPlace(v); }
std::vector<UIRadar::Mark> UIRadar::Marks(const Scene& s) const {
    std::vector<Mark> r; Camera* cam = FindGameCamera(s); if (!cam) return r; const Camera4 view = cam->View(); const GameObject* me = cam->owner; while (me->parent) me = me->parent;
    Vec4 up = Dot(s.env.gravity, s.env.gravity) > 1e-6f ? Normalize(-s.env.gravity) : Axis(1), ana = view.basis.Col(3); if (Dot(up - view.basis.Col(1), up - view.basis.Col(1)) > 3.9f) up = view.basis.Col(1);
    Vec4 ahead4 = view.basis.Col(2); ahead4 -= up * Dot(ahead4, up); ahead4 -= ana * Dot(ahead4, ana); if (Dot(ahead4, ahead4) < 1e-4f) ahead4 = view.basis.Col(1) - up * Dot(view.basis.Col(1), up); if (Dot(ahead4, ahead4) < 1e-6f) return r; ahead4 = Normalize(ahead4); const Vec4 right = view.basis.Col(0);
    s.ForEach([&](GameObject& o) {
        auto* c = o.Get<Collider>(); if (!c || !c->enabled || c->shape == Collider::Terrain || !o.ActiveInHierarchy() || (!layers.empty() && !Collider::Listed(layers, c->layer))) return;
        const Affine4 at = o.World(); const Vec4 d = at.t - view.pos; Vec4 half = c->size / 2; auto* m = o.Get<MeshRenderer>(); if (c->shape == Collider::Convex && m) if (auto* mesh = GetMesh(m->mesh)) half = mesh->halfExtent * c->size;
        auto reach = [&](const Vec4& n) { float e = 0, big = 0; for (int i = 0; i < 4; i++) { e += std::fabs(half[i] * Dot(at.m.Col(i), n)); big = std::max(big, Length(at.m.Col(i))); } return c->shape == Collider::Hypersphere ? c->radius * big : e; };
        const float w = Dot(d, ana), f = Dot(d, ahead4), rw = reach(ana), rf = reach(ahead4); Mark k{ w - rw, w + rw, f - rf, f + rf, 1, m ? m->Look().color : Vec4(0.8f, 0.8f, 0.85f, 1), &o, &o == me || o.IsDescendantOf(me) };
        if (o.whole || o.WholeSource()) { const auto* x = o.WholeSource(); k.w0 += x->wholeFrom; k.w1 += x->wholeTo; }       // where it is seen, it is
        if (k.w0 > range || k.w1 < -range || k.f0 > ahead || k.f1 < -ahead || (k.self && cam->owner != &o && cam->owner->IsDescendantOf(&o))) return;
        const float high = std::max(std::fabs(Dot(d, up)) - reach(up), 0.0f), side = std::max(std::fabs(Dot(d, right)) - reach(right), 0.0f); if (!k.self && k.w0 <= 0 && k.w1 >= 0 && k.f0 <= 0 && k.f1 >= 0 && high > 0) return;       // the ground below, or a ceiling
        if (k.self && &o == cam->owner) return; k.opacity = 1 - std::max(high, side) / sides; if (k.self) k.opacity = 1; if (k.opacity > 0.02f) r.push_back(k);
    });
    std::stable_sort(r.begin(), r.end(), [](const Mark& a, const Mark& b) { return (a.w1 - a.w0) * (a.f1 - a.f0) > (b.w1 - b.w0) * (b.f1 - b.f0); }); return r;      // small ones on top
}

float UI::Value(const Scene& s, const std::string& n, float otherwise) { if (n == "score") return (float)s.score; if (n == "time") return s.time; auto it = s.globals.find(n); return it == s.globals.end() ? otherwise : it->second; }
void UI::SetValue(Scene& s, const std::string& n, float v) { if (n == "score") s.score = (int)std::lround(v); else if (!n.empty()) s.globals[n] = v; if (n == "volume") Audio::SetVolume(v); }      // so that a slider for it needs no script
float UIBar::Fraction(const Scene& s) const { const float f = (value.empty() ? amount : UI::Value(s, value, amount)) / std::max(max, 1e-6f); return std::isfinite(f) ? std::clamp(f, 0.0f, 1.0f) : 0; }
float UISlider::Now(const Scene& s) const { return std::clamp(UI::Value(s, value, start), std::min(min, max), std::max(min, max)); }
bool UIToggle::Now(const Scene& s) const { return UI::Value(s, value, start) != 0; }

std::string UI::Fill(const Scene& s, const std::string& t) {
    std::string r;
    for (size_t i = 0; i < t.size(); i++) {
        if (t[i] == '\\' && i + 1 < t.size() && t[i + 1] == 'n') { r += '\n'; i++; continue; }
        const size_t e = t[i] == '{' ? t.find('}', i) : std::string::npos; if (e == std::string::npos || e == i + 1) { r += t[i]; continue; }
        std::string name = t.substr(i + 1, e - i - 1); int digits = -1; if (const size_t c = name.rfind(':'); c != std::string::npos) { digits = std::clamp(atoi(name.c_str() + c + 1), 0, 6); name.resize(c); }
        const float v = Value(s, name); char b[64]; if (digits >= 0) snprintf(b, sizeof b, "%.*f", digits, v); else if (std::fabs(v - std::round(v)) < 0.005f) snprintf(b, sizeof b, "%.0f", std::round(v) + 0.0f); else { snprintf(b, sizeof b, "%.2f", v); for (size_t n = strlen(b); n && b[n - 1] == '0'; n--) b[n - 1] = 0; }
        r += b; i = e;
    }
    return r;
}

static UIRect Place(const UIElement& e, const UIRect& in) {
    UIRect r; const int ax = e.anchor % 3, ay = e.anchor / 3;
    if (e.width > 0) { r.w = e.width; r.x = in.x + (in.w - r.w) * ax / 2 + e.x; } else { r.w = std::max(in.w - 2 * std::fabs(e.x), 0.0f); r.x = in.x + std::fabs(e.x); }       // no width: all of it, with a margin
    if (e.height > 0) { r.h = e.height; r.y = in.y + (in.h - r.h) * ay / 2 + e.y; } else { r.h = std::max(in.h - 2 * std::fabs(e.y), 0.0f); r.y = in.y + std::fabs(e.y); }
    return r;
}
std::vector<UI::Placed> UI::Layout(const Scene& s, float width) {
    std::vector<Placed> out, world; Camera* cam = nullptr; bool looked = false; Camera4 view;
    struct Area { UIRect rect; float opacity; bool world = false; };
    std::function<void(GameObject&, Area)> visit = [&](GameObject& o, Area in) {
        if (!o.active || o.destroyed) return; Area inside = in; bool first = true;
        for (auto& c : o.components) if (auto* e = dynamic_cast<UIElement*>(c.get())) {
            Area here = in; bool seen = true;
            if (e->atObject) {
                if (VR::Active()) { if (first) inside.opacity = 0; first = false; continue; }      // the panel of a headset does not lie over the world
                if (!looked) { looked = true; cam = FindGameCamera(s); if (cam) view = cam->View(); } seen = false; if (!cam) continue;
                Vec4 p = o.World().t; p.w += o.WholeShift(view.pos.w); const Vec4 v = view.ToView(p); const float fade = 1.5f - std::fabs(v.w); if (v.z < 0.2f || fade <= 0) { if (first) inside.opacity = 0; first = false; continue; }     // behind the camera, or too far along W
                const float k = 540 / (v.z * std::tan(view.fovY / 2)); here = { { width / 2 + v.x * k, 540 - v.y * k, 0, 0 }, in.opacity * std::min(fade, 1.0f), true }; seen = true;
            }
            const UIRect r = Place(*e, here.rect); const float a = here.opacity * std::clamp(e->opacity, 0.0f, 1.0f); if (first) { inside = { r, here.opacity, here.world }; first = false; }
            if (e->enabled && seen && a > 0.004f) (here.world ? world : out).push_back({ e, r, a });
        }
        for (auto& c : o.children) visit(*c, inside);
    };
    for (auto& o : s.roots) visit(*o, { { 0, 0, width, 1080 }, 1 });
    world.insert(world.end(), out.begin(), out.end()); return world;       // what is on objects lies below menus
}

bool UI::Open(const Scene& s) { for (auto& p : Layout(s, s.ui.width)) if (p.element->Clickable()) return true; return false; }
static Json List(Json v) { Json a = Json::MakeArray(); a.arr.push_back(std::move(v)); return a; }
void UI::Click(Scene& s, UIElement& e, float at) {
    GameObject& o = *e.owner;
    if (auto* b = dynamic_cast<UIButton*>(&e)) { const std::string event = b->event, next = b->scene; if (!event.empty()) s.Fire(event); Scripts::Send(s, o, "on_click", Json::MakeArray()); if (!next.empty()) s.LoadScene(next); }
    else if (auto* t = dynamic_cast<UIToggle*>(&e)) { const std::string event = t->event; const bool on = !t->Now(s); SetValue(s, t->value, on); if (!event.empty()) s.Fire(event, List(on)); Scripts::Send(s, o, "on_change", List(on)); }
    else if (auto* l = dynamic_cast<UISlider*>(&e); l && at >= 0) { const std::string event = l->event; const float v = l->min + (l->max - l->min) * std::clamp(at, 0.0f, 1.0f); if (v == l->Now(s) && s.globals.count(l->value)) return; SetValue(s, l->value, v); if (!event.empty()) s.Fire(event, List(v)); Scripts::Send(s, o, "on_change", List(v)); }
}
void UI::Update(Scene& s, float dt) {
    auto& u = s.ui; const auto all = Layout(s, u.width); std::vector<Placed> items; for (auto& p : all) if (p.element->Clickable()) items.push_back(p);
    for (auto& p : all) { if (auto* l = dynamic_cast<UISlider*>(p.element)) { if (!l->value.empty() && !s.globals.count(l->value)) SetValue(s, l->value, l->Now(s)); } else if (auto* t = dynamic_cast<UIToggle*>(p.element)) if (!t->value.empty() && !s.globals.count(t->value)) SetValue(s, t->value, t->start); }       // scripts can read them from the start
    const bool was = u.open; u.open = !items.empty(); if (!u.open) { u.over = u.held = u.focus = 0; u.keys = false; return; } if (!was) { u.x = u.width / 2; u.y = 540; u.keys = Input::LastUsed() != Device::Desk; }
    auto find = [&](uint64_t id) -> const Placed* { for (auto& p : items) if (p.element->owner->id == id) return &p; return nullptr; };
    if (!find(u.focus)) u.focus = u.keys ? items[0].element->owner->id : 0; if (!s.gameInput || !was) { u.held = 0; return; }     // what was pressed before the menu came is not for the menu

    float dx = 0, dy = 0; Input::MouseDelta(dx, dy); if (dx || dy) { u.keys = false; const float k = 1080 / std::max(u.pixels, 1.0f); u.x = std::clamp(u.x + dx * k, 0.0f, u.width); u.y = std::clamp(u.y + dy * k, 0.0f, 1080.0f); }
    u.over = 0; if (!u.keys) for (auto& p : items) if (p.rect.Has(u.x, u.y)) u.over = p.element->owner->id;        // the last one is on top
    auto slide = [&](const Placed& p) { if (dynamic_cast<UISlider*>(p.element)) Click(s, *p.element, (u.x - p.rect.x - p.rect.h / 2) / std::max(p.rect.w - p.rect.h, 1.0f)); };
    const bool mouse = Input::Held(Key::MouseLeft), mouseWas = Input::WasHeld(Key::MouseLeft);
    if (mouse && !mouseWas) { u.keys = false; u.held = u.over; }
    if (u.held && mouse) { if (auto* p = find(u.held)) slide(*p); }
    else if (u.held) { const uint64_t id = u.held; u.held = 0; if (id == u.over) if (auto* p = find(id)) Click(s, *p->element); return; }        // let go over the same one

    // Without a pointer: to the closest one in that direction.
    auto hit = [](std::initializer_list<Key> keys) { for (Key k : keys) if (Input::Held(k) && !Input::WasHeld(k)) return true; return false; };
    auto on = [](std::initializer_list<Key> keys) { for (Key k : keys) if (Input::Held(k)) return true; return false; };
    float right = (float)on({ Key::Right, Key::PadRight }) - (float)on({ Key::Left, Key::PadLeft }), down = (float)on({ Key::Down, Key::PadDown }) - (float)on({ Key::Up, Key::PadUp });
    for (Analog a : { Analog::PadLeftX, Analog::VRLeftX, Analog::VRRightX }) if (const float v = Input::Value(a); std::fabs(v) > 0.6f) right = v; for (Analog a : { Analog::PadLeftY, Analog::VRLeftY, Analog::VRRightY }) if (const float v = Input::Value(a); std::fabs(v) > 0.6f) down = -v;
    u.wait = right || down ? u.wait - dt : 0;
    if ((right || down) && u.wait <= 0) {
        const Placed* from = find(u.focus); const bool sideways = std::fabs(right) > std::fabs(down); u.wait = u.keys && from ? 0.22f : 0.35f; u.keys = true;
        if (!from) u.focus = items[0].element->owner->id;
        else if (auto* l = dynamic_cast<UISlider*>(from->element); l && sideways) { u.wait = 0.08f; Click(s, *l, (l->Now(s) - l->min) / (l->max == l->min ? 1 : l->max - l->min) + (right > 0 ? 0.05f : -0.05f)); return; }
        else {
            const float cx = from->rect.x + from->rect.w / 2, cy = from->rect.y + from->rect.h / 2; float best = 1e9f;
            for (auto& p : items) { const float ox = p.rect.x + p.rect.w / 2 - cx, oy = p.rect.y + p.rect.h / 2 - cy, along = sideways ? ox * (right > 0 ? 1 : -1) : oy * (down > 0 ? 1 : -1), across = std::fabs(sideways ? oy : ox); if (along > 1 && along + 2 * across < best) { best = along + 2 * across; u.focus = p.element->owner->id; } }
        }
    }
    if (hit({ Key::Enter, Key::Space, Key::PadA, Key::VRA, Key::VRX, Key::VRLeftTrigger, Key::VRRightTrigger })) { if (auto* p = find(u.focus); p && u.keys) Click(s, *p->element); else if (!u.focus) { u.keys = true; u.focus = items[0].element->owner->id; } }
}
