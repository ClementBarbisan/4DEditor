// Reading and writing image files through Windows. Pixels are RGBA, top row first. Paths are UTF-8.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Image { int width = 0, height = 0; std::vector<uint8_t> rgba; };
bool LoadImageFile(const std::string& path, Image& out, int maxSize = 8192);   // larger images are scaled down
bool SavePngFile(const std::string& path, const Image& image);
