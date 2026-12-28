#include "GameView.h"
#include "../engine/VR.h"
#include "../vr/Session.h"
#if defined(ENGINE_VULKAN)
#include "backends/imgui_impl_vulkan.h"
#elif defined(_WIN32)
#include "backends/imgui_impl_dx11.h"
#else
#include "backends/imgui_impl_opengl3.h"
#endif

bool RenderGame(Renderer& r, RenderTarget& t, const Scene& scene, int w, int h) {
    Camera* cam = FindGameCamera(scene);
    if (!cam) return false;
    r.Resize(t, w, h);
    RenderOptions o; o.ghostOpacity = cam->ghostOpacity; o.ghostRange = cam->ghostRange; o.time = scene.time;
    r.Render(t, cam->View(), scene, o);
    return true;
}
void DrawHud(ImDrawList* dl, ImVec2 pos, ImVec2 size, const Scene& scene, bool crosshair) {
    float line = ImGui::GetFontSize(), y = pos.y + line;
    ImFont* font = ImGui::GetFont();
    for (size_t i = 0; i < scene.hud.size(); i++) {
        float s = i == 0 ? line * 1.5f : line;
        const char* text = scene.hud[i].c_str();
        ImVec2 at(pos.x + line, y);
        float wrap = std::max(size.x - 2 * line, 50.0f);
        dl->AddText(font, s, ImVec2(at.x + 1, at.y + 1), IM_COL32(0, 0, 0, 190), text, nullptr, wrap);
        dl->AddText(font, s, at, IM_COL32_WHITE, text, nullptr, wrap);
        y += font->CalcTextSizeA(s, FLT_MAX, wrap, text).y + 4;
    }
    if (crosshair) {
        ImVec2 c(pos.x + size.x / 2, pos.y + size.y / 2);
        dl->AddCircleFilled(c, 3.5f, IM_COL32(0, 0, 0, 120)); dl->AddCircleFilled(c, 2.2f, IM_COL32_WHITE);
    }
}

static ImDrawList* panel = nullptr; static bool panelUsed = false;
void RenderVR(Renderer& r, const Scene& scene, const std::string& message) {
    panelUsed = false; if (!VR::Active()) return;
    VRSession::Render(r, scene); if (scene.hud.empty() && message.empty()) return;
    const ImVec2 size((float)VRSession::kHudWidth, (float)VRSession::kHudHeight); if (!panel) panel = IM_NEW(ImDrawList)(ImGui::GetDrawListSharedData());
    panel->_ResetForNewFrame(); panel->PushTexture(ImGui::GetIO().Fonts->TexRef); panel->PushClipRect(ImVec2(0, 0), size);
    panel->AddRectFilled(ImVec2(0, 0), size, IM_COL32(10, 12, 20, 120), 40); ImGui::PushFont(nullptr, 36);
    if (message.empty()) DrawHud(panel, ImVec2(0, 0), size, scene, false); else panel->AddText(ImVec2(40, 40), IM_COL32_WHITE, message.c_str());
    ImGui::PopFont(); panel->PopClipRect(); panel->PopTexture(); panelUsed = true;
}
void FinishVR(Renderer& r) {
    if (!VR::Active()) return;
    if (!panelUsed) { VRSession::EndFrame(nullptr); return; }
    VRSession::EndFrame([&](RenderTarget& t) {
        const float clear[4] = {}; ImDrawData d; d.Valid = true; d.DisplaySize = ImVec2((float)t.width, (float)t.height); d.FramebufferScale = ImVec2(1, 1); d.OwnerViewport = ImGui::GetMainViewport(); d.AddDrawList(panel);
#if defined(ENGINE_VULKAN)
        (void)r; Renderer::BeginFlat(t, clear); ImGui_ImplVulkan_RenderDrawData(&d, Vk::Commands()); Renderer::EndFlat();
#elif defined(_WIN32)
        r.Context()->OMSetRenderTargets(1, t.rtv.GetAddressOf(), nullptr); r.Context()->ClearRenderTargetView(t.rtv.Get(), clear); ImGui_ImplDX11_RenderDrawData(&d);
        ID3D11RenderTargetView* none = nullptr; r.Context()->OMSetRenderTargets(1, &none, nullptr);
#else
        (void)r; glBindFramebuffer(GL_FRAMEBUFFER, t.resolvedFbo); glViewport(0, 0, t.width, t.height); glDisable(GL_SCISSOR_TEST); glClearColor(clear[0], clear[1], clear[2], clear[3]); glClear(GL_COLOR_BUFFER_BIT); ImGui_ImplOpenGL3_RenderDrawData(&d); glBindFramebuffer(GL_FRAMEBUFFER, 0);
#endif
    });
    panelUsed = false;
}
// The simulated headset has no cameras: draws the test room as the eye would see it. a, b: which part of the view is shown.
void DrawTestRoom(ImDrawList* dl, ImVec2 pos, ImVec2 size, int eye, ImVec2 a, ImVec2 b) {
    const auto& e = VR::Get().eyes[eye]; dl->PushClipRect(pos, ImVec2(pos.x + size.x, pos.y + size.y), true); dl->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), IM_COL32(60, 60, 62, 255));
    auto face = [&](const Vec4& c, const Vec4& x, const Vec4& y, const Vec4& away, ImVec4 color) {
        if (Dot(c - e.pos, away) < 0) return; const Mat4 inv = Transpose(e.rot); Vec4 q[4] = { c - x - y, c + x - y, c + x + y, c - x + y }; for (auto& v : q) v = inv * (v - e.pos);
        ImVec2 out[8]; int n = 0; for (int i = 0; i < 4; i++) { const Vec4 &s = q[i], &t = q[(i + 1) % 4]; auto put = [&](const Vec4& v) { float u = (v.x / v.z - e.left) / (e.right - e.left), w = (e.up - v.y / v.z) / (e.up - e.down); out[n++] = ImVec2(pos.x + (u - a.x) / (b.x - a.x) * size.x, pos.y + (w - a.y) / (b.y - a.y) * size.y); };
            if (s.z > 0.05f) put(s); if ((s.z > 0.05f) != (t.z > 0.05f)) put(Lerp(s, t, (0.05f - s.z) / (t.z - s.z))); }
        if (n < 3) return; const float light = 0.8f + 0.2f * away.x * away.x - 0.25f * away.y; dl->AddConvexPolyFilled(out, n, ImGui::GetColorU32(ImVec4(color.x * light, color.y * light, color.z * light, 1))); dl->AddPolyline(out, n, IM_COL32(0, 0, 0, 60), 1.5f, ImDrawFlags_Closed);
    };
    for (auto& p : VR::TestRoom()) {
        const Vec4 x = p.pose.rot.Col(0) * (p.size.x / 2), y = p.pose.rot.Col(1) * (p.size.y / 2), z = p.pose.rot.Col(2), &c = p.pose.pos; const std::string& l = p.label;
        const ImVec4 color = l == "FLOOR" ? ImVec4(0.45f, 0.33f, 0.24f, 1) : l == "CEILING" ? ImVec4(0.85f, 0.85f, 0.83f, 1) : l == "WINDOW_FRAME" ? ImVec4(0.75f, 0.88f, 1, 1) : l == "DOOR_FRAME" ? ImVec4(0.5f, 0.38f, 0.28f, 1) : l == "TABLE" ? ImVec4(0.6f, 0.45f, 0.3f, 1) : l == "COUCH" ? ImVec4(0.35f, 0.42f, 0.4f, 1) : ImVec4(0.72f, 0.7f, 0.64f, 1);
        if (p.size.z < 0.01f) { face(c, x, y, z, color); continue; } const float h = p.size.z / 2;     // furniture from outside: the sides that face the eye
        for (float s : { -1.0f, 1.0f }) { face(c + z * (h * s), x, y, z * -s, color); face(c + x * s, y, z * h, Normalize(x) * -s, color); face(c + y * s, x, z * h, Normalize(y) * -s, color); }
    }
    dl->PopClipRect();
}
#if defined(_WIN32) && !defined(ENGINE_VULKAN)
void MirrorVR(ImDrawList* dl, ImVec2 pos, ImVec2 size) {
    int eyes = VRSession::IsSimulated() ? 2 : 1; float w = size.x / eyes;      // the simulated headset shows both eyes side by side
    for (int e = 0; e < eyes; e++) {
        auto* t = VRSession::Mirror(e); if (!t) continue;
        float want = w / std::max(size.y, 1.0f), have = (float)t->width / t->height; ImVec2 a(0, 0), b(1, 1);      // cut off what does not fit
        if (want > have) { a.y = 0.5f - have / want / 2; b.y = 1 - a.y; } else { a.x = 0.5f - want / have / 2; b.x = 1 - a.x; }
        if (VR::Get().passthrough) { if (VRSession::IsSimulated()) DrawTestRoom(dl, ImVec2(pos.x + e * w, pos.y), ImVec2(w, size.y), e, a, b); else dl->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), IM_COL32(45, 50, 58, 255)); }     // a PC does not get the pictures of the headset's cameras
        dl->AddImage((ImTextureID)(intptr_t)t->srv.Get(), ImVec2(pos.x + e * w, pos.y), ImVec2(pos.x + (e + 1) * w, pos.y + size.y), a, b);
    }
    if (auto* h = VRSession::Hud()) { float hw = size.x * 0.4f, hh = hw * h->height / h->width; dl->AddImage((ImTextureID)(intptr_t)h->srv.Get(), ImVec2(pos.x + (size.x - hw) / 2, pos.y + size.y - hh), ImVec2(pos.x + (size.x + hw) / 2, pos.y + size.y)); }
}
#endif
