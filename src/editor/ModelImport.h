// Reads ordinary 3D models (glTF, GLB, OBJ, STL) and turns them into the project's 4D models.
#pragma once
#include "../engine/Model.h"

struct ModelOptions { int shape = Model::Rounded; float thickness = 0.6f, twist = 0; int maxTriangles = 3000, parts = 12; };
bool IsModelFile(const std::string& path);
// Writes <assets>/models/<name>.model4d and the textures it needs. name: chosen from the file name, and never one that is taken. notes: what the user should know.
bool ImportModel(const std::string& path, const ModelOptions& options, std::string& name, std::string& notes, std::string& error);
