#pragma once
#include "../engine/Scene.h"
#include "imgui.h"

// Editors for values that change over the life of a particle. They return true when something changed.
bool CurveEdit(const char* id, std::vector<ParticleKey>& keys, ImVec2 size);       // numbers from 0 to 1
bool GradientEdit(const char* id, std::vector<ParticleKey>& keys, float width);
