// Reads ordinary 3D models (FBX, glTF, GLB, OBJ, STL) and turns them into the project's 4D models.
#pragma once
#include "Rigging.h"

struct ModelOptions { int shape = Model::Rounded; float thickness = 0.6f, twist = 0; int maxTriangles = 3000, parts = 12; };
void MakeModelGrid(Model& m, int size);                      // fills grid and depth, which straight models need for their ends
std::vector<Vec4> ModelHull(const std::vector<Vec4>& points);      // corners of a convex hull with few of them, for Model::hulls. Flat ones are made a little thicker
bool IsModelFile(const std::string& path);
// Writes <assets>/models/<name>.model4d and the textures it needs. name: chosen from the file name, and never one that is taken. notes: what the user should know.
bool ImportModel(const std::string& path, const ModelOptions& options, std::string& name, std::string& notes, std::string& error);
// What a file has to teach. body: it also holds a model.
struct MovementFile { std::vector<std::string> names; bool body = false; Skeleton skeleton; };
bool ReadMovements(const std::string& path, MovementFile& file, std::string& error);        // false: it cannot be read, or nothing moves in it
bool CanLearn(const Model& model, const MovementFile& file);                                 // both are human, or most of the bones that move have the same names
// Teaches a model of the project the movements of a file. A human figure may be built differently there or be missing.
bool AddMovements(const std::string& path, const std::string& model, std::string& notes, std::string& error);
bool MakeMannequin(std::string& name, std::string& error);     // a plain figure with bones, as the model "Mannequin"; kept if it is there already
