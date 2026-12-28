// A made-up living room for trying games without a headset. The simulated headset reports it as its scan.
#include "VR.h"

const std::vector<VR::RoomPart>& VR::TestRoom() {
    static const std::vector<RoomPart> room = [] {
        std::vector<RoomPart> r; const float floor = -1.6f, top = 1.0f, side = 2.2f, back = -1.8f, front = 3.2f, mid = (back + front) / 2;
        auto add = [&](const char* label, Vec4 centre, Vec4 x, Vec4 y, Vec4 away, Vec4 size) { RoomPart p; p.label = label; p.pose.tracked = true; p.pose.pos = centre; p.pose.rot.SetCol(0, x); p.pose.rot.SetCol(1, y); p.pose.rot.SetCol(2, away); p.size = size; r.push_back(p); };
        const Vec4 X = Axis(0), Y = Axis(1), Z = Axis(2);
        add("FLOOR", { 0, floor, mid, 0 }, X, Z, -Y, { 2 * side, front - back, 0, 0 }); add("CEILING", { 0, top, mid, 0 }, X, -Z, Y, { 2 * side, front - back, 0, 0 });
        add("WALL_FACE", { 0, (floor + top) / 2, front, 0 }, X, Y, Z, { 2 * side, top - floor, 0, 0 }); add("WALL_FACE", { 0, (floor + top) / 2, back, 0 }, -X, Y, -Z, { 2 * side, top - floor, 0, 0 });
        add("WALL_FACE", { side, (floor + top) / 2, mid, 0 }, -Z, Y, X, { front - back, top - floor, 0, 0 }); add("WALL_FACE", { -side, (floor + top) / 2, mid, 0 }, Z, Y, -X, { front - back, top - floor, 0, 0 });
        add("WINDOW_FRAME", { -0.9f, 0, front, 0 }, X, Y, Z, { 1.3f, 1.1f, 0, 0 }); add("DOOR_FRAME", { side, floor + 1, 0.2f, 0 }, -Z, Y, X, { 0.9f, 2, 0, 0 });
        add("TABLE", { 0.1f, floor + 0.36f, 1.7f, 0 }, X, Z, -Y, { 1.3f, 0.7f, 0.72f, 0 }); add("COUCH", { -1.7f, floor + 0.4f, 1.1f, 0 }, X, Z, -Y, { 0.9f, 1.9f, 0.8f, 0 });
        return r;
    }();
    return room;
}
