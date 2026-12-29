// Turns a checked game (files: path and contents) into one for browsers or for the Quest. The players come from platforms/.
#pragma once
#include "../engine/Json.h"
#include <string>
#include <utility>
#include <vector>
using GameFiles = std::vector<std::pair<std::string, std::string>>;
bool ExportWeb(const std::string& platforms, const std::string& folder, const std::string& name, const GameFiles& files, std::string& error, const std::string& player = "");      // player: one that contains C++ scripts, instead of the ready-made one
bool ExportQuest(const std::string& platforms, const std::string& folder, const std::string& name, const GameFiles& files, bool vulkan, std::string& apk, std::string& error, const std::string& player = "");
bool InstallOnQuest(const std::string& apk, const std::string& name, std::string& error);     // over USB, and starts it
bool ToSpirv(Json& shaders, std::string& error);                         // from Renderer::Portable, for Vulkan
bool ToPng(const std::string& image, int maxSize, std::string& png);      // the file's contents as PNG
