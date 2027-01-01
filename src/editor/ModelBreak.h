// Divides a 4D model into pieces that fit together exactly, for the Destructible component.
#pragma once
#include "../engine/Model.h"

struct BreakOptions { int pieces = 24, pattern = 1; float weight = 10; Vec4 inside{ 0.45f, 0.42f, 0.4f, 1 }; Vec4 scale{ 1, 1, 1, 1 }; };      // pattern: another number, other cracks. scale: how the object will be stretched, so that pieces do not come out as slices
// volumes: four-dimensional.
// The pieces of a model, each closed, with one convex hull. The cuts run in any direction of 4D, so there are other pieces at another W.
std::vector<Model> BreakModel(const Model& whole, const BreakOptions& options, std::vector<float>& volumes);
double SolidVolume(const Model& piece);                    // four-dimensional, from its surface
Model BoxModel();                                          // the same shape as the mesh "Tesseract"
bool CanBreak(const std::string& mesh);                    // a model of the project, or a tesseract
// Writes <assets>/models/<name> Pieces/Piece 1.model4d and so on, and the prefab "<name> Pieces" with a Collider and a Rigidbody for each. Those from last time are replaced.
bool BakePieces(const std::string& mesh, const BreakOptions& options, std::string& prefab, std::string& notes, std::string& error);
// Writes the prefab "<name> Breakable": the whole model with a Collider and a Destructible, ready to be put into scenes. One that is there stays as it is.
bool MakeBreakable(const std::string& model, const std::string& pieces, std::string& prefab, std::string& error);
// An object that is put together from its own pieces, such as the prefab with the pieces in a scene: the model they were made of, or nothing.
std::string WholeOf(const GameObject& o);
GameObject* MakeWhole(Scene& scene, GameObject& o);        // the same object with the whole model in place of the pieces; the old one is destroyed
