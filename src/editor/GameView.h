// Game rendering shared by the editor's Game panel and built, standalone games.
#pragma once
#include "../engine/Renderer.h"
#include "imgui.h"

bool RenderGame(Renderer& r, RenderTarget& t, const Scene& scene, int w, int h);   // false when the scene has no camera
// VR: draws both eyes and prepares the text panel. Call FinishVR once per frame, after ImGui has been drawn.
void RenderVR(Renderer& r, const Scene& scene, const std::string& message = "");   // the message replaces the scene's own text
void FinishVR(Renderer& r);
void DrawTestRoom(ImDrawList* dl, ImVec2 pos, ImVec2 size, int eye, ImVec2 a, ImVec2 b);
void MirrorVR(ImDrawList* dl, ImVec2 pos, ImVec2 size);      // what the headset shows, for the window on the PC
void DrawHud(ImDrawList* dl, ImVec2 pos, ImVec2 size, const Scene& scene, bool crosshair);
