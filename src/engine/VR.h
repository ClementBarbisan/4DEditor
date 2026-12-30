// The state of a VR headset, for the engine and for scripts. The session that fills it in is in src/vr.
// The headset lives in the visible 3D slice of a "rig": the game camera, held level. Poses are in the rig's own axes:
// right, up, forward (metres); W stays 0, so that head and hands never leave the slice.
#pragma once
#include "Math4D.h"
#include <string>
#include <vector>

class Scene;

namespace VR {
struct Pose { bool tracked = false; Vec4 pos; Mat4 rot; };
// The points of a tracked hand, in the order of OpenXR: palm, wrist, four of the thumb, then five of each finger from its root to its tip.
enum { Palm, Wrist, ThumbRoot, ThumbTip = 5, IndexRoot = 6, IndexTip = 10, MiddleRoot = 11, RingRoot = 16, LittleRoot = 21, LittleTip = 25, kJoints };
struct Hand {
    Pose grip, aim; float trigger = 0, squeeze = 0, x = 0, y = 0; bool primary = false, secondary = false, stick = false;   // primary: A or X; secondary: B or Y
    bool bare = false;                         // seen by the headset's cameras, without a controller
    Pose joints[kJoints]; float radius[kJoints] = {}, pinch[4] = {};   // pinch: thumb against index, middle, ring and little finger, 0 to 1
    bool inReach = false, holding = false;        // something can be picked up or is held, so a pinch means that; set by VRHand
    int finger = -1; Vec4 from; bool drag = false;                     // the finger that pinches, and where the hand was when it began
};
struct Eye { Vec4 pos; Mat4 rot; float left = -1, right = 1, up = 1, down = -1; };   // edges of the view as tangents
// Something the player's real room consists of, from the scan that the headset made: FLOOR, CEILING, WALL_FACE, TABLE, COUCH, DOOR_FRAME, ...
// pose: its middle; the third axis points away from the inside of the room, or down for furniture. Flat things have no size on that axis.
struct RoomPart { std::string label; Pose pose; Vec4 size; };
enum RoomState { RoomUnknown, RoomSearching, RoomReady, RoomEmpty, RoomDenied, RoomUnsupported };   // Empty: the player never scanned the room
struct State {
    bool active = false, focused = false;      // focused: the player sees the game and not the headset's own menu
    Hand hands[2]; Eye eyes[2]; Pose head; bool menu = false; Pose panel; float panelWidth = 0, panelHeight = 0;     // panel: where the interface of the screen floats, in the rig's axes
    std::string system;
    bool canPassthrough = false, passthrough = false;     // the real room is shown behind the scene: possible, and happening now
    bool wantRoom = false, scanRoom = false; RoomState roomState = RoomUnknown; std::vector<RoomPart> room; int roomVersion = 0;   // want, scan: requests to the session
    float buzz[2] = {}, buzzSeconds[2] = {};   // requested vibration, taken by the session
};
State& Get();
inline bool IsActive() { return Get().active; } [[deprecated("it is called IsActive now")]] inline bool Active() { return IsActive(); }

struct Rig { bool valid = false; Vec4 pos; Mat4 basis; };
Rig RigOf(const Scene& s);                     // where the headset's origin is in the scene
Pose InScene(const Rig& r, const Pose& p);
Pose HandInScene(const Scene& s, int hand, bool aim = false);   // hand: 0 left, 1 right
inline Pose HeadInScene(const Scene& s) { return InScene(RigOf(s), Get().head); }
void Vibrate(int hand, float strength, float seconds);
const std::vector<RoomPart>& TestRoom();       // stands in for a scan
const char* PauseText();
bool ReadGestures(int hand);                   // bare hand: joints -> poses, trigger, grip, stick and buttons; true while it asks for the menu
Vec4 PinchPoint(const Hand& h);                // between the thumb and the finger that pinches it, in the rig's axes
float HeadYaw();                               // degrees the head is turned to the right of the rig
void ApplyControls();                          // hands -> Input, once per frame
}
