// Small Windows helpers. All paths are UTF-8.
#pragma once
#include <string>
struct ID3D11Device; struct ID3D11DeviceContext; struct ID3D11Texture2D;
namespace Platform {
void SetWindow(void* hwnd);
std::string ExePath();
std::string OpenFile(const std::string& dir);
std::string OpenImage();
std::string OpenModel();
std::string OpenSound();
std::string SaveFile(const std::string& dir, const std::string& name);
std::string PickFolder(const std::string& start);
void Reveal(const std::string& folder);
bool Recycle(const std::string& fileOrFolder, std::string& error);        // into the recycle bin
void Launch(const std::string& exe);
std::string Documents();
bool StartEditor(const std::string& project, const std::string& scene = "");                             // another copy of this program
int RunTool(const std::string& commandLine, std::string& output);     // waits for it, without a window; -1 if it did not start
bool SavePng(ID3D11Device* dev, ID3D11DeviceContext* ctx, ID3D11Texture2D* tex, const std::string& path);
}
