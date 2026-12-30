#include "VR.h"
#include "Components.h"
#include "Input.h"
#include <algorithm>
#include <cmath>

VR::State& VR::Get() { static State s; return s; }
VR::Rig VR::RigOf(const Scene& s) {
    Rig r; auto* c = FindGameCamera(s); if (!c) return r;
    r.valid = true; r.pos = c->owner->WorldPosition(); Mat4 b = c->owner->WorldRotation();
    // Keep the player's head upright: "up" is the scene's up, and "forward" loses its slope. Ana stays as it is where possible.
    Vec4 up = Axis(1), f = b.Col(2) - up * b.Col(2).y; if (Dot(f, f) < 1e-4f) f = b.Col(1) * (b.Col(2).y > 0 ? -1.0f : 1.0f), f = f - up * f.y;
    f = Normalize(f); Vec4 a = b.Col(3); a = a - up * a.y; a = a - f * Dot(a, f); if (Dot(a, a) < 1e-4f) { a = Axis(3); a = a - f * a.w; }
    a = Normalize(a); Vec4 x = Normalize(Cross(up, f, a)); if (Dot(x, b.Col(0)) < 0) x = x * -1.0f;
    r.basis.SetCol(0, x); r.basis.SetCol(1, up); r.basis.SetCol(2, f); r.basis.SetCol(3, a); return r;
}
VR::Pose VR::InScene(const Rig& r, const Pose& p) { Pose o; o.tracked = p.tracked && r.valid; o.pos = r.pos + r.basis * p.pos; o.rot = r.basis * p.rot; return o; }
VR::Pose VR::HandInScene(const Scene& s, int hand, bool aim) { auto& h = Get().hands[hand ? 1 : 0]; return InScene(RigOf(s), aim ? h.aim : h.grip); }
void VR::Vibrate(int hand, float strength, float seconds) { auto& s = Get(); hand = hand ? 1 : 0; s.buzz[hand] = std::clamp(strength, 0.0f, 1.0f); s.buzzSeconds[hand] = std::clamp(seconds, 0.0f, 5.0f); }
float VR::HeadYaw() { Vec4 f = Get().head.rot.Col(2); return f.x * f.x + f.z * f.z < 1e-6f ? 0 : std::atan2(f.x, f.z) / kDeg; }

const char* VR::PauseText() { return Get().hands[0].bare || Get().hands[1].bare ? "Paused\n\nPinch with the right ring finger: go on\nPinch with the left middle finger: start again" : "Paused\n\nA: go on\nX: start again"; }
Vec4 VR::PinchPoint(const Hand& h) { return (h.joints[ThumbTip].pos + h.joints[IndexTip + 5 * std::max(h.finger, 0)].pos) * 0.5f; }
bool VR::ReadGestures(int side) {
    auto& s = Get(); Hand& o = s.hands[side]; const Vec4 palm = o.joints[Palm].pos; o.trigger = o.squeeze = o.x = o.y = 0; o.primary = o.secondary = o.stick = false;
    o.grip = o.joints[Palm]; const float size = Length(o.joints[MiddleRoot + 1].pos - o.joints[Wrist].pos); if (!o.grip.tracked || size < 0.03f) { o.finger = -1; o.aim.tracked = false; for (float& p : o.pinch) p = 0; return false; }
    // Pointing goes from about the shoulder through the root of the index finger, which is steadier than the finger itself.
    float yaw = HeadYaw() * kDeg; const Vec4 right(std::cos(yaw), 0, -std::sin(yaw), 0), front(std::sin(yaw), 0, std::cos(yaw), 0), shoulder = s.head.pos + right * (side ? 0.17f : -0.17f) - Axis(1) * 0.18f; const Vec4 at = o.joints[IndexRoot + 1].pos;
    Vec4 f = at - shoulder; f.w = 0; o.aim.tracked = Dot(f, f) > 1e-4f; if (o.aim.tracked) { f = Normalize(f); Vec4 r = Vec4(f.z, 0, -f.x, 0); r = Dot(r, r) < 1e-6f ? right : Normalize(r); o.aim.pos = at; o.aim.rot = {}; o.aim.rot.SetCol(0, r); o.aim.rot.SetCol(1, Vec4(f.y * r.z - f.z * r.y, f.z * r.x - f.x * r.z, f.x * r.y - f.y * r.x, 0)); o.aim.rot.SetCol(2, f); }
    // A fist: the tips of the last three fingers are near the palm. A pinch: the thumb touches a finger. The first finger that does counts until it lets go.
    float fist = 1; for (int k = 1; k < 4; k++) fist = std::min(fist, std::clamp((1 - Length(o.joints[IndexTip + 5 * k].pos - palm) / size) / 0.4f, 0.0f, 1.0f));
    int best = -1; for (int k = 0; k < 4; k++) { o.pinch[k] = fist > 0.7f ? 0 : std::clamp((0.045f - Length(o.joints[IndexTip + 5 * k].pos - o.joints[ThumbTip].pos)) / 0.03f, 0.0f, 1.0f); if (o.pinch[k] > 0.6f && (best < 0 || o.pinch[k] > o.pinch[best])) best = k; }
    if (o.finger >= 0 && o.pinch[o.finger] < 0.35f) o.finger = -1;
    if (o.finger < 0 && best >= 0) { o.finger = best; o.from = palm; o.drag = !o.inReach && !o.holding; }
    o.squeeze = fist; if (o.finger == 0) o.trigger = o.pinch[0]; if (o.holding) o.drag = false;
    // Moving a pinching hand works like a stick: left index finger to walk, right middle finger to turn and to move along W.
    if (o.finger == (side ? 1 : 0) && o.drag) { Vec4 d = (palm - o.from) * 10.0f; float x = Dot(d, right), y = side ? d.y : Dot(d, front), l = std::max(std::sqrt(x * x + y * y), 1.0f); o.x = x / l; o.y = y / l; }
    if (side) { o.primary = o.finger == 2; o.secondary = o.finger == 3; } else { o.primary = o.finger == 1; return o.finger == 2; } return false;
}

void VR::ApplyControls() {
    Input::ClearVirtual(); auto& s = Get(); if (!s.active || !s.focused) return;
    auto &l = s.hands[0], &r = s.hands[1]; 
    Input::SetVirtual(Analog::VRLeftX, Input::DeadZone(l.x)); Input::SetVirtual(Analog::VRLeftY, Input::DeadZone(l.y));
    const bool upright = std::fabs(r.y) > std::fabs(r.x); Input::SetVirtual(Analog::VRRightX, upright ? 0 : Input::DeadZone(r.x)); Input::SetVirtual(Analog::VRRightY, upright ? Input::DeadZone(r.y) : 0);    // it turns or moves along W, not both
    const bool fire = r.trigger > 0.6f && !(r.bare && (r.inReach || r.holding));
    Input::SetVirtual(Key::VRA, r.primary); Input::SetVirtual(Key::VRB, r.secondary); Input::SetVirtual(Key::VRX, l.primary); Input::SetVirtual(Key::VRY, l.secondary); Input::SetVirtual(Key::VRLeftStick, l.stick); Input::SetVirtual(Key::VRRightStick, r.stick);
    Input::SetVirtual(Key::VRLeftTrigger, l.trigger > 0.6f && !(l.bare && (l.inReach || l.holding))); Input::SetVirtual(Key::VRRightTrigger, fire); Input::SetVirtual(Key::VRLeftGrip, l.squeeze > 0.6f); Input::SetVirtual(Key::VRRightGrip, r.squeeze > 0.6f);
    // Scripts that ask for these keys work in a headset too.
    Input::SetVirtual(Key::Space, r.primary); Input::SetVirtual(Key::R, r.secondary); Input::SetVirtual(Key::Shift, l.stick); Input::SetVirtual(Key::MouseLeft, fire);
}
