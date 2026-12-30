// How long the parts of a frame take, on the processor and on the graphics card. For the Stats in the Game view.
#pragma once
#include <d3d11.h>

namespace FrameTimes {
enum Part { Logic, Physics, Drawing, Parts };       // of the game, on the processor
// Milliseconds a frame, on average over the last half second.
struct Times { float frame = 0, slowest = 0, cpu = 0, part[Parts] = {}, gpu = 0, gpuGame = 0; bool known = false, gpuKnown = false; float Fps() const { return frame > 0 ? 1000 / frame : 0; } };
void Begin(ID3D11Device* device, ID3D11DeviceContext* context);      // at the start of a frame
void End();                                         // before the image is shown, which waits for the screen
void Release();                                     // before the graphics device goes
const Times& Last();

struct Measure { explicit Measure(Part p); ~Measure(); Part part; long long start; };       // counts until its end
struct MeasureGame { MeasureGame(); ~MeasureGame(); int at; };                              // what the graphics card is told until its end is for the game
}
