// The interface of a game: text, images, buttons, bars, sliders and switches over the picture. Each is a component on an object of the scene;
// objects below another one are placed inside of it. Lengths are in units of which the screen is always 1080 high, so it looks the same on every screen.
// While something can be clicked, the player stands still and a pointer appears. Arrow keys, gamepads and VR sticks work as well.
#pragma once
#include "Scene.h"

struct UIRect { float x = 0, y = 0, w = 0, h = 0; bool Has(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; } };
struct UIElement : Component {
    enum { TopLeft, Top, TopRight, Left, Center, Right, BottomLeft, Bottom, BottomRight };
    int anchor = Center; float x = 0, y = 0, width = 320, height = 64, opacity = 1; bool atObject = false;      // atObject: at the place of this object in the scene, for a bar above an enemy
    virtual bool Clickable() const { return false; }
protected:
    void ReflectPlace(Visitor& v);
};
struct UIPanel : UIElement {
    Vec4 color{ 0.06f, 0.07f, 0.1f, 1 }; float rounding = 16; UIPanel() { width = 600; height = 400; opacity = 0.85f; }
    const char* TypeName() const override; void Reflect(Visitor& v) override;
};
struct UIText : UIElement {
    std::string text = "Text"; float size = 40; Vec4 color{ 1, 1, 1, 1 }; int align = 0; bool shadow = true; UIText() { width = 600; }
    const char* TypeName() const override; void Reflect(Visitor& v) override;
};
struct UIImage : UIElement {
    std::string texture; Vec4 color{ 1, 1, 1, 1 }; bool keepShape = true; UIImage() { width = height = 256; }
    const char* TypeName() const override; void Reflect(Visitor& v) override;
};
struct UIBar : UIElement {
    std::string value, text; float amount = 1, max = 1; Vec4 color{ 0.85f, 0.2f, 0.2f, 1 }, back{ 0.1f, 0.1f, 0.12f, 1 }; bool upright = false; UIBar() { width = 400; height = 36; }
    float Fraction(const Scene& s) const; const char* TypeName() const override; void Reflect(Visitor& v) override;
};
struct UIButton : UIElement {
    std::string text = "Button", event, scene; float size = 36; Vec4 color{ 0.33f, 0.25f, 0.62f, 1 }, textColor{ 1, 1, 1, 1 }; bool Clickable() const override { return true; }
    const char* TypeName() const override; void Reflect(Visitor& v) override;
};
struct UISlider : UIElement {
    std::string value = "volume", event; float start = 1, min = 0, max = 1; Vec4 color{ 0.55f, 0.42f, 0.95f, 1 }; bool Clickable() const override { return true; } UISlider() { width = 400; height = 48; }
    float Now(const Scene& s) const; const char* TypeName() const override; void Reflect(Visitor& v) override;
};
struct UIToggle : UIElement {
    std::string text = "Switch", value = "option", event; bool start = false; float size = 36; Vec4 color{ 0.55f, 0.42f, 0.95f, 1 }; bool Clickable() const override { return true; } UIToggle() { width = 400; }
    bool Now(const Scene& s) const; const char* TypeName() const override; void Reflect(Visitor& v) override;
};

// A map of what is near the viewer: along W from left (kata) to right (ana), and ahead from bottom to top.
struct UIRadar : UIElement {
    float range = 6, ahead = 12, sides = 5; std::string layers; Vec4 color{ 0.05f, 0.06f, 0.1f, 1 }; bool names = false; UIRadar() { anchor = BottomRight; x = y = -30; width = 380; height = 300; opacity = 0.9f; }     // sides: things further up, down, left or right than this are not shown
    struct Mark { float w0, w1, f0, f1, opacity; Vec4 color; const GameObject* object; bool self; };        // from kata to ana, from behind to ahead, in units from the viewer
    std::vector<Mark> Marks(const Scene& s) const; const char* TypeName() const override; void Reflect(Visitor& v) override;
};

// A surface in the scene that shows the interface of the objects below it: a sign, a screen, a menu that floats in the world. It is part of the scene, so walls
// hide it, and it is where it is for both eyes in VR. The middle of the screen, the pointer or a controller of a headset points at it, and the player can walk meanwhile.
struct UICanvas : Component {
    float width = 1000, height = 600, unitsPerMeter = 400, reach = 6, thickness = 2, opacity = 1; bool facePlayer = false, onTop = false, clickable = true;      // width, height: in units of the interface
    const char* TypeName() const override; void Reflect(Visitor& v) override;
};

namespace UI {
struct Placed { UIElement* element; UIRect rect; float opacity; };
std::vector<Placed> Layout(const Scene& s, float width);        // what is visible, in the order in which it is drawn
std::string Fill(const Scene& s, const std::string& text);      // "Lives: {lives}" with the value; {time:1} has one decimal; \\n starts a new line
float Value(const Scene& s, const std::string& name, float otherwise = 0); void SetValue(Scene& s, const std::string& name, float v);     // a value of the game, "score" included. "volume" is also the loudness of everything
inline void Measure(Scene& s, float width, float height) { s.ui.pixels = height < 1 ? 1 : height; s.ui.width = width / s.ui.pixels * 1080; }       // the size of the picture in pixels
// What floats in the scene: every UICanvas, and in a headset also what is "At Object". The viewer is the camera that looks at it.
constexpr float kEdge = 8;                                      // units around it that stay empty, for a smooth edge
struct Board { const GameObject* object = nullptr; std::string picture; Vec4 center, right, up; float width = 0, height = 0, opacity = 1, reach = 0; bool onTop = false, clickable = false; std::vector<Placed> items; };      // right, up: from the middle to the edges
std::vector<Board> Boards(const Scene& s, const Camera4& viewer);
Camera4 Viewer(const Scene& s, const Camera4& view);            // the same camera, or the head in a headset
bool Hit(const Board& b, const Camera4& viewer, const Vec4& from, const Vec4& direction, float& distance, float& x, float& y);      // where a line meets its plane; x and y in units, outside of it too
inline bool IsPointing(const Scene& s) { return s.ui.worldOver || s.ui.worldHeld; }     // at something to click on a canvas: a click is for that, not for the weapon
bool Open(const Scene& s);                                      // whether there is something to click right now
void Update(Scene& s, float dt);                                // pointer, keys and clicks; called by Scene::Update
void Click(Scene& s, UIElement& e, float at = -1);              // at: where on a slider, 0 to 1
}
