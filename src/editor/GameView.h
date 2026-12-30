// Game rendering shared by the editor's Game panel and built, standalone games.
#pragma once
#include "../engine/Renderer.h"
#include "imgui.h"

namespace Actions { struct Map; }
bool RenderGame(Renderer& r, RenderTarget& t, const Scene& scene, int w, int h);   // false when the scene has no camera
// VR: draws both eyes and prepares the text panel. Call FinishVR once per frame, after ImGui has been drawn.
void RenderVR(Renderer& r, Scene& scene, const std::string& message = "");   // the message replaces the scene's own text
void FinishVR(Renderer& r);                   // also draws the interface in the scene, so call it without VR too
void PrepareBoards(Renderer& r, const Scene& scene, const Camera4& view, int height);      // before a view of the scene that is `height` pixels high is drawn
void FinishBoards(Renderer& r);                // what FinishVR does for them, where there is no VR
void DrawTestRoom(ImDrawList* dl, ImVec2 pos, ImVec2 size, int eye, ImVec2 a, ImVec2 b);
void MirrorVR(ImDrawList* dl, ImVec2 pos, ImVec2 size);      // what the headset shows, for the window on the PC
bool NetMenu(Scene& scene, ImVec2 button);      // hosting, joining and leaving, for the menu of a game; true when a game was joined or hosted
bool ControlsEditor(Actions::Map& map, const Actions::Map& original, bool project);      // the list of bindings; true when something changed. project: actions can be added and removed
bool ControlsPage(bool& open);                 // the same for the player of a game, who may change the controls; true while it is shown
bool ListeningForKey(); void StopListening();
void DrawHud(Renderer& r, ImDrawList* dl, ImVec2 pos, ImVec2 size, Scene& scene, bool crosshair);
void DrawUI(Renderer& r, ImDrawList* dl, ImVec2 pos, ImVec2 size, const Scene& scene, bool pointer);      // the interface of the game, see UI.h
