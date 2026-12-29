// Gives bones to figures that have none: finds the joints of a standing body, and decides which points follow which bone.
#pragma once
#include "../engine/Humanoid.h"

using Joints = std::array<Vec4, Human::Count>;                  // where each part begins, in the space of the model
// A guess for a figure that stands upright with its arms held away from the body. turned: it faces +z instead of -z, as most files do.
bool GuessJoints(const Model& m, bool turned, Joints& joints, std::string& error);
bool MakeRig(Model& m, const Joints& joints, std::string& error);      // replaces bones, weights and movements
void MannequinShape(std::vector<Vec4>& corners, std::vector<int>& looks, Joints& joints);      // three corners per triangle; looks: 1 is the visor
