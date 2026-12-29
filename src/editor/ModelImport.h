// Reads ordinary 3D models (FBX, glTF, GLB, OBJ, STL) and turns them into the project's 4D models.
#pragma once
#include "Rigging.h"

struct ModelOptions { int shape = Model::Rounded; float thickness = 0.6f, twist = 0; int maxTriangles = 3000, parts = 12; };
bool IsModelFile(const std::string& path);
// Writes <assets>/models/<name>.model4d and the textures it needs. name: chosen from the file name, and never one that is taken. notes: what the user should know.
bool ImportModel(const std::string& path, const ModelOptions& options, std::string& name, std::string& notes, std::string& error);
// Teaches a humanoid of the project the movements of a file, whose figure may be built differently or be missing.
bool AddMovements(const std::string& path, const std::string& model, std::string& notes, std::string& error);
bool MakeMannequin(std::string& name, std::string& error);     // a plain figure with bones, as the model "Mannequin"; kept if it is there already
