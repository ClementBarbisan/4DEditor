// Translates compiled Direct3D shaders to GLSL ES 3.00, for WebGL 2 and the Quest. Working from the compiled form means
// that every shader of a project goes along unchanged, whether typed in or drawn as a graph. Windows only: it runs while building.
#pragma once
#include <string>
struct ID3D10Blob;
bool ToGlsl(ID3D10Blob* compiled, std::string& glsl, std::string& error, bool vulkan = false);
