#pragma once
#include <openxr/openxr.h>
#include <string>
#include <vector>
// A stand-in for an OpenXR runtime, so that VR can be tried and tested without a headset.
PFN_xrGetInstanceProcAddr SimulatedRuntime();
void SimulatedInput(const std::string& name, float value);
void SimulatedHand(int hand, int finger, float pinch, float fist, float joints[26][3]);   // x right, y up, z towards the fingers, from the palm; finger: 0 index to 3 little
struct SimulatedReport { int frames = 0, layers = 0, quads = 0, rooms = 0; std::string problem; };
const SimulatedReport& SimulatedResult();
