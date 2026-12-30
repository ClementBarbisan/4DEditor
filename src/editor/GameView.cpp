#include "GameView.h"
#include "../engine/Net.h"
#include "../engine/UI.h"
#include "../engine/VR.h"
#include "../vr/Session.h"
#include <map>
#include <cmath>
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
    PrepareBoards(r, scene, cam->View(), h); r.Render(t, cam->View(), scene, o);
    return true;
}
bool NetMenu(Scene& s, ImVec2 b) {
    static char address[128] = "", name[64] = ""; static std::string problem; bool done = false; if (!Net::Uses(s)) return false; ImGui::SeparatorText("Multiplayer");
    if (s.net && s.net->state != NetSession::Ended) {
        auto& n = *s.net; if (n.state == NetSession::Joining) ImGui::TextUnformatted("Joining...");
        for (auto& p : n.players) { const Vec4 c = Net::ColorOf(p.id); ImGui::TextColored(ImVec4(c.x, c.y, c.z, 1), "%s%s", p.name.c_str(), p.id == n.me ? " (you)" : p.id == 1 ? " (host)" : ""); if (p.id != 1) { ImGui::SameLine(); ImGui::TextDisabled("%.0f ms", p.ping * 1000); } }
        if (n.IsHost() && n.port) { static std::vector<std::string> list = NetLinks::Addresses(); ImGui::TextDisabled("Others join with"); for (auto& a : list) ImGui::Text("%s%s", a.c_str(), n.port == NetSession::kPort ? "" : (":" + std::to_string(n.port)).c_str()); }
        if (ImGui::Button("Leave", b)) { problem.clear(); n.Leave(); } return false;
    }
    if (s.net && !s.net->error.empty()) problem = s.net->error;
    ImGui::SetNextItemWidth(b.x); ImGui::InputTextWithHint("##name", "Your name", name, sizeof name);
    if (NetLinks::CanListen() && ImGui::Button("Host", b)) { problem.clear(); done = Net::Host(s, NetSession::kPort, name, problem); }
    ImGui::SetNextItemWidth(b.x); ImGui::InputTextWithHint("##address", "Address, like 192.168.1.5", address, sizeof address);
    ImGui::BeginDisabled(!address[0]); if (ImGui::Button("Join", b)) { problem.clear(); done = Net::Join(s, address, name, problem); } ImGui::EndDisabled();
    if (!problem.empty()) { ImGui::PushTextWrapPos(b.x + ImGui::GetStyle().WindowPadding.x); ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "%s", problem.c_str()); ImGui::PopTextWrapPos(); } return done;
}
// The interface draws images of the project; each graphics system names them in its own way.
static ImTextureID Picture(Renderer& r, const std::string& name, float& shape) {
    const TextureView t = r.Texture(name); if (!t.raw) return ImTextureID(); shape = (float)t.width / std::max(t.height, 1);
#if defined(ENGINE_VULKAN)
    static std::map<VkImageView, VkDescriptorSet> sets; auto& s = sets[t.raw]; if (!s) s = ImGui_ImplVulkan_AddTexture(t.raw, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL); return (ImTextureID)s;
#else
    return (ImTextureID)(intptr_t)t.raw;
#endif
}
static ImU32 Shade(const Vec4& c, float opacity, float light = 0) { return ImGui::ColorConvertFloat4ToU32(ImVec4(std::min(c.x + light, 1.0f), std::min(c.y + light, 1.0f), std::min(c.z + light, 1.0f), c.w * opacity)); }
// k: pixels for one unit. pointer: the interface of the screen can be clicked now.
static void DrawPlaced(Renderer& r, ImDrawList* dl, ImVec2 pos, float k, const std::vector<UI::Placed>& all, const Scene& scene, bool pointer) {
    ImFont* font = ImGui::GetFont(); const auto& u = scene.ui;
    auto write = [&](const std::string& text, float height, const Vec4& color, float opacity, ImVec2 a, ImVec2 b, float alignX, float alignY, bool shadow) {       // line by line, so that each one is aligned
        const float h = std::max(height * k, 1.0f), wide = std::max(b.x - a.x, 1.0f); std::vector<std::string> lines;
        for (size_t p = 0; p <= text.size();) { const size_t e = std::min(text.find('\n', p), text.size()); const char *c = text.c_str() + p, *end = text.c_str() + e; if (c == end) lines.push_back(""); while (c < end) { const char* w = font->CalcWordWrapPosition(h, c, end, wide); if (w <= c) w = c + 1; lines.emplace_back(c, w); c = w; while (c < end && *c == ' ') c++; } p = e + 1; }
        float y = a.y + (b.y - a.y - h * lines.size()) * alignY;
        for (auto& l : lines) { const float w = font->CalcTextSizeA(h, FLT_MAX, 0, l.c_str()).x, x = a.x + (wide - w) * alignX; if (shadow) dl->AddText(font, h, ImVec2(x + h * 0.05f, y + h * 0.05f), IM_COL32(0, 0, 0, (int)(170 * opacity * color.w)), l.c_str()); dl->AddText(font, h, ImVec2(x, y), Shade(color, opacity), l.c_str()); y += h; }
    };
    for (auto& p : all) {
        const float o = p.opacity; const ImVec2 a(pos.x + p.rect.x * k, pos.y + p.rect.y * k), b(a.x + p.rect.w * k, a.y + p.rect.h * k), m((a.x + b.x) / 2, (a.y + b.y) / 2); const uint64_t id = p.element->owner->id; const float h = b.y - a.y, round = std::min(12 * k, h / 2);
        const bool lit = (pointer && (u.keys ? u.focus == id : u.over == id)) || u.worldOver == id, pressed = (pointer && u.held == id) || u.worldHeld == id; const float light = pressed ? -0.08f : lit ? 0.12f : 0;
        if (auto* e = dynamic_cast<UIPanel*>(p.element)) dl->AddRectFilled(a, b, Shade(e->color, o), std::min(e->rounding * k, std::min(h, b.x - a.x) / 2));
        else if (auto* e = dynamic_cast<UIText*>(p.element)) write(UI::Fill(scene, e->text), e->size, e->color, o, a, b, e->align / 2.0f, 0.5f, e->shadow);
        else if (auto* e = dynamic_cast<UIRadar*>(p.element)) {
            const ImU32 line = Shade(Vec4(1, 1, 1, 0.16f), o), kata = Shade(Vec4(0.4f, 0.62f, 1, 1), o), ana = Shade(Vec4(1, 0.65f, 0.3f, 1), o); const float text = 22 * k, low = b.y - text * 1.3f, sx = (b.x - a.x) / 2 / e->range, sy = (low - a.y) / 2 / e->ahead; const ImVec2 c(m.x, (a.y + low) / 2);
            dl->AddRectFilled(a, b, Shade(e->color, o * 0.85f), 12 * k); dl->PushClipRect(ImVec2(a.x + 3 * k, a.y + 3 * k), ImVec2(b.x - 3 * k, low), true);
            const float gap = std::max(1.0f, std::ceil(e->range / 8)); for (float w = gap; w < e->range; w += gap) for (float s : { -w, w }) dl->AddLine(ImVec2(c.x + s * sx, a.y), ImVec2(c.x + s * sx, low), line); dl->AddLine(ImVec2(a.x, c.y), ImVec2(b.x, c.y), line);
            for (auto& q : e->Marks(scene)) {
                const float least = 3 * k; const ImVec2 mid(c.x + (q.w0 + q.w1) / 2 * sx, c.y - (q.f0 + q.f1) / 2 * sy), half(std::max((q.w1 - q.w0) / 2 * sx, least), std::max((q.f1 - q.f0) / 2 * sy, least)); const bool here = q.w0 <= 0 && q.w1 >= 0; const ImVec2 u(mid.x - half.x, mid.y - half.y), v(mid.x + half.x, mid.y + half.y);
                dl->AddRectFilled(u, v, Shade(q.color, o * q.opacity * 0.8f), 3 * k); dl->AddRect(u, v, here ? Shade(Vec4(1, 1, 1, 1), o * q.opacity) : Shade(q.w0 > 0 ? Vec4(1, 0.65f, 0.3f, 1) : Vec4(0.4f, 0.62f, 1, 1), o * q.opacity), 3 * k, std::max(1.5f * k, 1.0f));
                if (e->names) write(q.object->name, 18, Vec4(1, 1, 1, 1), o * q.opacity, ImVec2(mid.x - 200 * k, v.y), ImVec2(mid.x + 200 * k, v.y + 20 * k), 0.5f, 0, true);
            }
            dl->AddLine(ImVec2(c.x, a.y), ImVec2(c.x, low), Shade(Vec4(1, 1, 1, 0.65f), o), std::max(2 * k, 1.0f)); const float s = 9 * k; dl->AddTriangleFilled(ImVec2(c.x, c.y - s), ImVec2(c.x + s * 0.8f, c.y + s * 0.8f), ImVec2(c.x - s * 0.8f, c.y + s * 0.8f), Shade(Vec4(1, 1, 1, 1), o)); dl->PopClipRect();
            dl->AddText(font, text, ImVec2(a.x + 10 * k, low), kata, "kata"); const float wide = font->CalcTextSizeA(text, FLT_MAX, 0, "ana").x; dl->AddText(font, text, ImVec2(b.x - 10 * k - wide, low), ana, "ana"); char at[32]; Camera* cam = FindGameCamera(scene); snprintf(at, sizeof at, "W %.1f", cam ? cam->owner->WorldPosition().w : 0); write(at, 22, Vec4(1, 1, 1, 1), o, ImVec2(a.x, low), ImVec2(b.x, low + text), 0.5f, 0, false);
        }
        else if (auto* e = dynamic_cast<UIImage*>(p.element)) {
            float shape = 1; const ImTextureID t = e->texture.empty() ? ImTextureID() : Picture(r, e->texture, shape); if (!t) { dl->AddRect(a, b, Shade(e->color, o * 0.5f)); continue; }
            ImVec2 c = a, d = b; if (e->keepShape && h > 0) { float w = b.x - a.x, t2 = h; if (w / t2 > shape) w = t2 * shape; else t2 = w / shape; c = ImVec2(m.x - w / 2, m.y - t2 / 2); d = ImVec2(m.x + w / 2, m.y + t2 / 2); } dl->AddImage(t, c, d, ImVec2(0, 0), ImVec2(1, 1), Shade(e->color, o));
        }
        else if (auto* e = dynamic_cast<UIBar*>(p.element)) {
            const float f = e->Fraction(scene), edge = std::max(2 * k, 1.0f); dl->AddRectFilled(a, b, Shade(e->back, o), round); const ImVec2 c(a.x + edge, a.y + edge), d(b.x - edge, b.y - edge);
            if (f > 0) { dl->PushClipRect(e->upright ? ImVec2(c.x, d.y - (d.y - c.y) * f) : c, e->upright ? d : ImVec2(c.x + (d.x - c.x) * f, d.y), true); dl->AddRectFilled(c, d, Shade(e->color, o), std::max(round - edge, 0.0f)); dl->PopClipRect(); }
            if (!e->text.empty()) write(UI::Fill(scene, e->text), p.rect.h * 0.7f, Vec4(1, 1, 1, 1), o, a, b, 0.5f, 0.5f, true);
        }
        else if (auto* e = dynamic_cast<UIButton*>(p.element)) { dl->AddRectFilled(a, b, Shade(e->color, o, light), round); if (lit) dl->AddRect(a, b, Shade(Vec4(1, 1, 1, 1), o), round, std::max(3 * k, 1.0f)); write(UI::Fill(scene, e->text), e->size, e->textColor, o, a, b, 0.5f, 0.5f, false); }
        else if (auto* e = dynamic_cast<UISlider*>(p.element)) {
            const float f = e->max == e->min ? 0 : (e->Now(scene) - e->min) / (e->max - e->min), x = a.x + h / 2 + (b.x - a.x - h) * f, t = h * 0.12f; dl->AddRectFilled(ImVec2(a.x + h / 2, m.y - t), ImVec2(b.x - h / 2, m.y + t), Shade(Vec4(0.25f, 0.26f, 0.3f, 1), o), t); dl->AddRectFilled(ImVec2(a.x + h / 2, m.y - t), ImVec2(x, m.y + t), Shade(e->color, o), t);
            dl->AddCircleFilled(ImVec2(x, m.y), h * 0.36f, Shade(Vec4(0.93f, 0.93f, 0.97f, 1), o)); if (lit || pressed) dl->AddCircle(ImVec2(x, m.y), h * 0.44f, Shade(e->color, o), 0, std::max(3 * k, 1.0f));
        }
        else if (auto* e = dynamic_cast<UIToggle*>(p.element)) {
            const bool on = e->Now(scene); const float t = std::min(h * 0.32f, (b.x - a.x) / 4), l = a.x + t * 0.3f; dl->AddRectFilled(ImVec2(l, m.y - t), ImVec2(l + t * 3.6f, m.y + t), Shade(on ? e->color : Vec4(0.25f, 0.26f, 0.3f, 1), o, light), t); dl->AddCircleFilled(ImVec2(on ? l + t * 2.6f : l + t, m.y), t * 0.75f, Shade(Vec4(0.95f, 0.95f, 0.98f, 1), o));
            if (lit) dl->AddRect(ImVec2(l, m.y - t), ImVec2(l + t * 3.6f, m.y + t), Shade(Vec4(1, 1, 1, 1), o), t, std::max(2 * k, 1.0f)); write(UI::Fill(scene, e->text), e->size, Vec4(1, 1, 1, 1), o, ImVec2(l + t * 4.4f, a.y), b, 0, 0.5f, true);
        }
    }
}
void DrawUI(Renderer& r, ImDrawList* dl, ImVec2 pos, ImVec2 size, const Scene& scene, bool pointer) {
    const float k = size.y / 1080; const auto all = UI::Layout(scene, size.x / std::max(k, 1e-3f)); if (all.empty()) return; const auto& u = scene.ui; dl->PushClipRect(pos, ImVec2(pos.x + size.x, pos.y + size.y), true);
    DrawPlaced(r, dl, pos, k, all, scene, pointer);
    if (pointer && u.open && !u.keys) { const ImVec2 c(pos.x + u.x * k, pos.y + u.y * k); const float s = 30 * k; const ImVec2 q[] = { c, ImVec2(c.x, c.y + s), ImVec2(c.x + s * 0.27f, c.y + s * 0.74f), ImVec2(c.x + s * 0.71f, c.y + s * 0.71f) }; dl->AddTriangleFilled(q[0], q[1], q[2], IM_COL32_WHITE); dl->AddTriangleFilled(q[0], q[2], q[3], IM_COL32_WHITE); dl->AddPolyline(q, 4, IM_COL32(0, 0, 0, 255), std::max(2 * k, 1.0f), ImDrawFlags_Closed); }
    dl->PopClipRect();
}
static void DrawTexts(ImDrawList* dl, ImVec2 pos, ImVec2 size, const Scene& scene) {
    float line = ImGui::GetFontSize(), y = pos.y + line;
    ImFont* font = ImGui::GetFont();
    if (auto* cam = scene.labels.empty() ? nullptr : FindGameCamera(scene)) {
        const Camera4 c = cam->View(); const float tall = std::tan(c.fovY / 2);
        for (auto& l : scene.labels) {          // also for what is out of sight along W, with the way there
            const Vec4 v = c.ToView(l.at); if (v.z < 0.2f) continue; char text[160]; if (std::fabs(v.w) > 0.4f) snprintf(text, sizeof text, "%s  (%s %.1f)", l.text.c_str(), v.w > 0 ? "ana" : "kata", std::fabs(v.w)); else snprintf(text, sizeof text, "%s", l.text.c_str());
            const ImVec2 n = ImGui::CalcTextSize(text), at(pos.x + size.x / 2 + v.x / (v.z * tall) * size.y / 2 - n.x / 2, pos.y + size.y / 2 - v.y / (v.z * tall) * size.y / 2 - n.y); if (at.x < pos.x || at.y < pos.y || at.x + n.x > pos.x + size.x || at.y + n.y > pos.y + size.y) continue;
            dl->AddRectFilled(ImVec2(at.x - 5, at.y - 1), ImVec2(at.x + n.x + 5, at.y + n.y + 2), IM_COL32(0, 0, 0, 110), 4); dl->AddText(at, ImGui::ColorConvertFloat4ToU32(ImVec4(l.color.x * 0.6f + 0.4f, l.color.y * 0.6f + 0.4f, l.color.z * 0.6f + 0.4f, 1)), text);
        }
    }
    for (size_t i = 0; i < scene.hud.size(); i++) {
        float s = i == 0 ? line * 1.5f : line;
        const char* text = scene.hud[i].c_str();
        ImVec2 at(pos.x + line, y);
        float wrap = std::max(size.x - 2 * line, 50.0f);
        dl->AddText(font, s, ImVec2(at.x + 1, at.y + 1), IM_COL32(0, 0, 0, 190), text, nullptr, wrap);
        dl->AddText(font, s, at, IM_COL32_WHITE, text, nullptr, wrap);
        y += font->CalcTextSizeA(s, FLT_MAX, wrap, text).y + 4;
    }
}
void DrawHud(Renderer& r, ImDrawList* dl, ImVec2 pos, ImVec2 size, Scene& scene, bool crosshair) {
    UI::Measure(scene, size.x, size.y); DrawTexts(dl, pos, size, scene); DrawUI(r, dl, pos, size, scene, crosshair);
    if (crosshair && !scene.ui.open) {
        ImVec2 c(pos.x + size.x / 2, pos.y + size.y / 2);
        dl->AddCircleFilled(c, 3.5f, IM_COL32(0, 0, 0, 120)); dl->AddCircleFilled(c, 2.2f, IM_COL32_WHITE);
    }
}

// A plain picture without depth, for text and interface.
static void MakeFlatTarget(Renderer& r, RenderTarget& t, int w, int h) {
    (void)r;
#if defined(ENGINE_VULKAN)
    Renderer::MakeFlat(t, w, h);
#elif defined(_WIN32)
    D3D11_TEXTURE2D_DESC d{}; d.Width = t.width = w; d.Height = t.height = h; d.MipLevels = d.ArraySize = 1; d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1; d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (SUCCEEDED(r.Device()->CreateTexture2D(&d, nullptr, &t.resolved))) { r.Device()->CreateRenderTargetView(t.resolved.Get(), nullptr, &t.rtv); r.Device()->CreateShaderResourceView(t.resolved.Get(), nullptr, &t.srv); }
#else
    t.width = w; t.height = h; glGenTextures(1, &t.srv); glBindTexture(GL_TEXTURE_2D, t.srv); glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, w, h); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glGenFramebuffers(1, &t.resolvedFbo); glBindFramebuffer(GL_FRAMEBUFFER, t.resolvedFbo); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.srv, 0); glBindFramebuffer(GL_FRAMEBUFFER, 0);
#endif
}
static void Paint(Renderer& r, RenderTarget& t, ImDrawList* list) {
    const float clear[4] = {}; ImDrawData d; d.Valid = true; d.DisplaySize = ImVec2((float)t.width, (float)t.height); d.FramebufferScale = ImVec2(1, 1); d.OwnerViewport = ImGui::GetMainViewport(); d.AddDrawList(list);
#if defined(ENGINE_VULKAN)
    (void)r; Renderer::BeginFlat(t, clear); ImGui_ImplVulkan_RenderDrawData(&d, Vk::Commands()); Renderer::EndFlat();
#elif defined(_WIN32)
    r.Context()->OMSetRenderTargets(1, t.rtv.GetAddressOf(), nullptr); r.Context()->ClearRenderTargetView(t.rtv.Get(), clear); ImGui_ImplDX11_RenderDrawData(&d);
    ID3D11RenderTargetView* none = nullptr; r.Context()->OMSetRenderTargets(1, &none, nullptr);
#else
    (void)r; glBindFramebuffer(GL_FRAMEBUFFER, t.resolvedFbo); glViewport(0, 0, t.width, t.height); glDisable(GL_SCISSOR_TEST); glClearColor(clear[0], clear[1], clear[2], clear[3]); glClear(GL_COLOR_BUFFER_BIT); ImGui_ImplOpenGL3_RenderDrawData(&d); glBindFramebuffer(GL_FRAMEBUFFER, 0);
#endif
}

// ---- interface in the scene. Each canvas is a picture, drawn at the end of a frame and shown by the next one, so that letters are ready when it is drawn.
namespace {
struct BoardPicture { RenderTarget target; ImDrawList* list = nullptr; float k = 0, wanted = 0; int width = 0, height = 0, frame = -1; };
std::map<std::string, BoardPicture> boardPictures;
}
void PrepareBoards(Renderer& r, const Scene& scene, const Camera4& view, int height) {
    const int now = ImGui::GetFrameCount(); const Camera4 cam = UI::Viewer(scene, view); const float tall = view.tanY > 0 ? view.tanY : std::tan(cam.fovY / 2);
    for (auto& b : UI::Boards(scene, cam)) {
        const Vec4 v = cam.ToView(b.center); const float reach = Length(b.right) + Length(b.up); if (v.z < -reach) continue;
        // As many pixels as it has on the screen, in steps. It only gets fewer when far fewer are enough.
        const float distance = std::max(Length(Vec4(v.x, v.y, v.z, 0)) - reach * 0.7f, 0.25f), k0 = std::max(Length(b.up) * 2 / b.height * height / (2 * tall * distance), 0.02f), w = b.width + 2 * UI::kEdge, h = b.height + 2 * UI::kEdge; const float most = 2048 / std::max(w, h), need = std::min(std::exp2(std::ceil(std::log2(k0) * 2) / 2), most);
        auto& p = boardPictures[b.picture]; if (p.frame == now) { if (need <= p.k * 1.01f) continue; } else p.wanted = 0; p.wanted = std::max(p.wanted, need); if (p.wanted > p.k * 1.01f || p.wanted < p.k * 0.45f || p.k > most * 1.01f) p.k = p.wanted; p.frame = now;
        p.width = std::max((int)std::ceil(w * p.k), 8); p.height = std::max((int)std::ceil(h * p.k), 8); if (!p.list) p.list = IM_NEW(ImDrawList)(ImGui::GetDrawListSharedData());
        p.list->_ResetForNewFrame(); p.list->PushTexture(ImGui::GetIO().Fonts->TexRef); const float e = UI::kEdge * p.k; p.list->PushClipRect(ImVec2(e, e), ImVec2(p.width - e, p.height - e)); DrawPlaced(r, p.list, ImVec2(e, e), p.k, b.items, scene, false);
        if (VR::IsActive() && scene.ui.board == b.object->id) { const ImVec2 c(e + scene.ui.boardX * p.k, e + scene.ui.boardY * p.k); p.list->AddCircleFilled(c, 9 * p.k, IM_COL32(20, 25, 40, 230)); p.list->AddCircleFilled(c, 6 * p.k, IM_COL32_WHITE); }
        p.list->PopClipRect(); p.list->PopTexture();
    }
}
void FinishBoards(Renderer& r) {
    const int now = ImGui::GetFrameCount();
    for (auto i = boardPictures.begin(); i != boardPictures.end();) {
        auto& p = i->second; if (p.frame != now) { if (now - p.frame < 120) { ++i; continue; } Renderer::Free(p.target); if (p.list) IM_DELETE(p.list); r.pictures.erase(i->first); i = boardPictures.erase(i); continue; }
        if (p.target.width != p.width || p.target.height != p.height) { Renderer::Free(p.target); MakeFlatTarget(r, p.target, p.width, p.height); }
        if (p.target.srv) { Paint(r, p.target, p.list); TextureView v; v.width = p.width; v.height = p.height;
#if defined(_WIN32) && !defined(ENGINE_VULKAN)
            v.color = v.raw = p.target.srv.Get();
#else
            v.color = v.raw = p.target.srv;
#endif
            r.pictures[i->first] = v; } ++i;
    }
}

static ImDrawList* panel = nullptr; static bool panelUsed = false;
void RenderVR(Renderer& r, Scene& scene, const std::string& message) {
    panelUsed = false; if (!VR::IsActive()) return;
    const ImVec2 size((float)VRSession::kHudWidth, (float)VRSession::kHudHeight), half(size.x, size.y / 2); UI::Measure(scene, size.x, size.y);
    { auto* cam = FindGameCamera(scene); const auto& e = VR::Get().eyes[0]; if (cam) { Camera4 c = cam->View(); c.tanY = (e.up - e.down) / 2; const auto* t = VRSession::Mirror(0); PrepareBoards(r, scene, c, t ? t->height : 1800); } }
    VRSession::Render(r, scene); const bool text = !scene.hud.empty() || !message.empty(); if (!text && UI::Layout(scene, scene.ui.width).empty()) return;
    if (!panel) panel = IM_NEW(ImDrawList)(ImGui::GetDrawListSharedData());
    panel->_ResetForNewFrame(); panel->PushTexture(ImGui::GetIO().Fonts->TexRef); panel->PushClipRect(ImVec2(0, 0), size);
    if (text) panel->AddRectFilled(ImVec2(0, half.y), size, IM_COL32(10, 12, 20, 120), 40); ImGui::PushFont(nullptr, 36);
    if (message.empty()) { DrawTexts(panel, ImVec2(0, half.y), half, scene); DrawUI(r, panel, ImVec2(0, 0), size, scene, true); } else panel->AddText(ImVec2(40, half.y + 40), IM_COL32_WHITE, message.c_str());
    ImGui::PopFont(); panel->PopClipRect(); panel->PopTexture(); panelUsed = true;
}
void FinishVR(Renderer& r) {
    FinishBoards(r);
    if (!VR::IsActive()) return;
    if (!panelUsed) { VRSession::EndFrame(nullptr); return; }
    VRSession::EndFrame([&](RenderTarget& t) { if (!t.srv) MakeFlatTarget(r, t, VRSession::kHudWidth, VRSession::kHudHeight); Paint(r, t, panel); });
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
