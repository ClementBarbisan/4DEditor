// The program that a game runs in: quitting it, and its window. The editor and headsets have no window of the game's own.
// Pausing and slow motion belong to the scene, see Scene::paused and Scene::speed.
#pragma once

namespace App {
void Quit();                                   // at the end of the frame. In the editor it stops the game; a page shows its start again
bool Quitting();
bool HasWindow();                              // whether the two below can do something
bool Fullscreen(); void SetFullscreen(bool on);
void SetWindow(int width, int height);         // size of the picture in pixels, Windows only; leaves fullscreen
void Size(int& width, int& height);            // 0 where it is not known
void Reset();                                  // a new game begins: forgets what the last one asked for
void Tick(void* hwnd);                         // games on Windows, once per frame: does what was asked for
}
