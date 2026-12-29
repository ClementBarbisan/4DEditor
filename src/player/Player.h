// A built game that does not use Direct3D: the parts that the browser, the Quest and Vulkan on Windows share.
#pragma once
#include "../editor/GameView.h"
#include "../engine/Net.h"
#include "../engine/Physics4D.h"

struct Player {
    Scene scene; Physics4D physics; Renderer renderer; RenderTarget target; bool menu = false, menuHeld = false, fullscreen = false; std::string root, start, title, join, name; bool hosts = false;      // hosts, join: a game with others from the start
    bool Init(const std::string& root, std::string& error);      // OpenGL or Vulkan has to run already; also starts ImGui
    void Restart(); bool Load(const std::string& name);
    void Update(float dt, bool input);
    bool Online() const { return scene.net && scene.net->state != NetSession::Ended; }
};
