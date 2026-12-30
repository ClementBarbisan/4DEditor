// What the 4D Preview panel shows for a file that was clicked in the Project panel. Models, prefabs and animations stand in a small scene of
// their own that holds only what can be seen: scripts, bodies and sounds are left out, so nothing in it can act.
#define IMGUI_DEFINE_MATH_OPERATORS
#include "Editor.h"
#include "../engine/Animation.h"
#include "../engine/Assets.h"
#include "../engine/CustomShader.h"
#include "../engine/Humanoid.h"
#include "../engine/Model.h"
#include "../engine/Particles.h"
#include "../engine/RenderData.h"
#include "../engine/Sound.h"
#include "../engine/States.h"
#include "Icons.h"
#include <cmath>
#include <set>

namespace fs = std::filesystem;

struct FilePreview {
    enum Kind { None, Thing, Picture, Listen, Shading, Place, Words };
    std::string path, name, info, text, clip; Kind kind = None; fs::file_time_type time{};      // name: as components call it
    Scene scene; GameObject *pivot = nullptr, *thing = nullptr; Animator* animator = nullptr; std::vector<std::string> clips; Vec4 middle; float radius = 1;
    std::vector<float> wave; std::vector<Vec4> places; float apart = 0; int width = 0, height = 0;
    Mat4 turn = RotatePlane(XZ, 20 * kDeg);
};

static fs::file_time_type TimeOf(const std::string& p) { std::error_code ec; auto t = fs::last_write_time(fs::u8path(p), ec); return ec ? fs::file_time_type{} : t; }
static std::string Many(size_t n, const char* what) { return std::to_string(n) + " " + what + (n == 1 ? "" : "s"); }
static void KeepVisible(Json& object) {
    static const std::set<std::string> seen = { "MeshRenderer", "Animator", "Humanoid", "BoneAttachment", "ParticleSystem", "Light", "Camera", "FullscreenEffect" };
    for (auto& kv : object.obj) {
        if (kv.first == "components") { auto& a = kv.second.arr; a.erase(std::remove_if(a.begin(), a.end(), [&](const Json& c) { auto* t = c.Find("type"); return !t || !seen.count(t->str); }), a.end()); }
        else if (kv.first == "children" || kv.first == "objects") for (auto& c : kv.second.arr) KeepVisible(c);
    }
}
static void Grow(const Scene& s, Vec4& low, Vec4& high, bool& any) {
    auto add = [&](const Vec4& p) { if (!any) low = high = p; any = true; for (int i = 0; i < 4; i++) { low[i] = std::min(low[i], p[i]); high[i] = std::max(high[i], p[i]); } };
    s.ForEach([&](GameObject& o) {
        if (!o.IsActiveInHierarchy()) return; const Affine4 w = o.World();
        if (auto* r = o.Get<MeshRenderer>(); r && r->enabled) if (auto* m = GetMesh(r->mesh)) { const size_t step = std::max<size_t>(1, m->verts.size() / 4000); for (size_t i = 0; i < m->verts.size(); i += step) add(w.Point(m->verts[i].p)); }
        if (auto* p = o.Get<ParticleSystem>(); p && p->enabled) for (int i = 0; i < 4; i++) for (float side : { -1.0f, 1.0f }) add(w.t + Axis(i) * (side * 1.2f));
    });
}

// How large the picture has to be when it spins around Y.
static float Reach(const Vec4& low, const Vec4& high, float least) { const Vec4 h = (high - low) * 0.5f; return std::max(std::max(h.y, std::sqrt(h.x * h.x + h.z * h.z)) * 1.05f, least); }

void Editor::LoadFilePreview() {
    auto old = filePreview; filePreview = std::make_shared<FilePreview>(); FilePreview& f = *filePreview; f.path = previewFile; f.time = TimeOf(f.path); if (old && old->path == f.path) { f.turn = old->turn; f.clip = old->clip; }
    const fs::path p = fs::u8path(f.path); const std::string ext = p.extension().u8string(); std::error_code ec; const auto size = fs::file_size(p, ec);
    auto below = [&](const char* folder, bool ending) { fs::path r = p.lexically_relative(fs::u8path(assetDir + "/" + folder)); return (ending ? r : r.replace_extension()).generic_u8string(); };
    auto stand = [&] { f.scene.env = Environment(); f.pivot = f.scene.Create("Preview"); f.kind = FilePreview::Thing; };
    auto fit = [&] { Vec4 low, high; bool any = false; Grow(f.scene, low, high, any); f.middle = (low + high) * 0.5f; f.radius = Reach(low, high, 1e-4f); return any; };
    auto words = [&](const std::string& t) { f.kind = FilePreview::Words; f.text = t; };
    if (ext == ".model4d") {
        f.name = below("models", false); stand(); f.thing = Models::Place(f.scene, f.name, f.pivot, false); const Model* m = Models::Find(f.name); if (!f.thing || !m) { words("This model is damaged."); return; } fit();
        f.info = m->solid.empty() ? Many(m->triangles.size() / 3, "triangle") : std::to_string(m->solidTets.size() / 4) + " tetrahedra"; if (m->Moves()) f.info += ", " + Many(m->skeleton.bones.size(), "bone") + (m->skeleton.clips.empty() ? "" : ", " + Many(m->skeleton.clips.size(), "animation"));
    } else if (ext == ".prefab4d" || ext == ".scene4d") {
        std::string t, e; Json j; if (!ReadTextFile(f.path, t) || !Json::Parse(t, j, e)) { words("This file is damaged. " + e); return; } KeepVisible(j);
        if (ext == ".scene4d") { f.kind = FilePreview::Place; f.scene.Load(j); size_t n = 0; f.scene.ForEach([&](GameObject&) { n++; }); f.info = Many(n, "object"); return; }
        f.name = below("prefabs", false); stand(); f.thing = f.scene.Instantiate(j, f.pivot); f.thing->active = true; f.thing->transform.position = {}; size_t n = 0; f.scene.ForEach([&](GameObject&) { n++; }); f.info = Many(n - 1, "object"); if (f.thing->children.size() > 1) for (auto& c : f.thing->children) f.places.push_back(c->transform.position); if (f.name.size() > 7 && f.name.find(" Pieces") != std::string::npos) f.apart = old && old->path == f.path ? old->apart : 0.4f;
        if (!fit()) { std::string list; f.scene.ForEach([&](GameObject& o) { if (&o != f.pivot) list += o.name + "\n"; }); words("Nothing in this prefab can be seen by itself. It holds:\n\n" + list); return; }
    } else if (ext == ".anim4d") {
        f.name = below("animations", false); auto* c = Animations::Find(f.name); if (!c) { words("This animation is damaged."); return; } char b[64]; snprintf(b, sizeof b, "%.2f seconds, ", c->length); f.info = b + Many(c->tracks.size(), "track");
        stand(); f.thing = f.scene.Create("Object", f.pivot); f.thing->Add<MeshRenderer>()->color = { 0.55f, 0.5f, 0.95f, 1 }; f.thing->Add<Animator>(); bool moves = false; for (auto& t : c->tracks) moves |= t.object.empty() && (t.component == "Transform" || t.component == "MeshRenderer"); if (!moves) { std::string list; for (auto& t : c->tracks) list += (t.object.empty() ? "" : t.object + ": ") + t.component + ", " + t.field + "\n"; words("It changes things that only its own object has:\n\n" + list); return; }
        auto* a = f.thing->Get<Animator>(); Vec4 low, high; bool any = false; std::string e; Animator::Options once; once.fade = 0; once.loop = Animator::Loop; if (a->Play(f.name, once, e)) for (int i = 0; i <= 40; i++) { a->Seek(f.name, c->length * i / 40.01f); a->Update(f.scene, 1e-5f); Grow(f.scene, low, high, any); } f.middle = (low + high) * 0.5f; f.radius = Reach(low, high, 0.6f); f.clip = f.name;
    } else if (Assets::IsImage(f.path)) { f.name = below("textures", true); f.kind = FilePreview::Picture; }
    else if (ext == ".wav") {
        f.name = below("sounds", false); auto c = Sounds::Find(f.name); if (!c || !c->Frames()) { words("This sound is damaged."); return; } f.kind = FilePreview::Listen; char b[64]; snprintf(b, sizeof b, "%.2f seconds, %s", c->Length(), c->channels == 2 ? "stereo" : "mono"); f.info = b;
        f.wave.assign(300, 0); const size_t n = c->data.size(), step = std::max<size_t>(1, n / 600000); for (size_t i = 0; i < n; i += step) { float& w = f.wave[i * f.wave.size() / n]; w = std::max(w, std::fabs(c->data[i] / 32768.0f)); }
    } else if (ext == ".hlsl" || ext == ".graph4d") { f.name = below("shaders", false); f.kind = FilePreview::Shading; }
    else if (ext == ".states4d") {
        auto* m = StateMachines::Find(below("animations", false)); if (!m) { words("These animation states are damaged."); return; } f.info = Many(m->states.size(), "state") + ", " + Many(m->ways.size(), "way"); std::string t;
        for (auto& s : m->states) t += s.name + (s.name == m->start ? "  (start)" : "") + "\n    " + (s.clip.empty() ? "no animation" : s.clip) + "\n"; words(t);
    } else if (ext == ".lua" || ext == ".cpp" || ext == ".h" || ext == ".txt" || ext == ".json" || ext == ".md") {
        std::string t; if (!ReadTextFile(f.path, t)) { words("This file cannot be read."); return; } f.info = Many((size_t)std::count(t.begin(), t.end(), '\n') + (t.empty() || t.back() == '\n' ? 0 : 1), "line"); if (t.size() > 20000) t = t.substr(0, t.rfind('\n', 20000)) + "\n..."; std::string plain; for (char c : t) if (c == '\t') plain += "    "; else if (c != '\r') plain += c; words(plain);
    } else words(std::to_string((unsigned long long)(ec ? 0 : (size + 1023) / 1024)) + " KB. There is no preview for this kind of file.");
    if (f.kind != FilePreview::Thing) return;
    // Whatever moves by itself, moves here too.
    std::function<void(GameObject&)> look = [&](GameObject& o) { if (auto* a = o.Get<Animator>(); a && !f.animator) { f.animator = a; a->states.clear(); f.clips = a->ModelClips(); if (ext == ".anim4d") f.clips.clear(); else if (std::find(f.clips.begin(), f.clips.end(), f.clip) == f.clips.end()) { f.clip.clear(); for (auto* w : { a->modelClip.empty() ? "Humanoid/Idle" : a->modelClip.c_str() }) if (std::find(f.clips.begin(), f.clips.end(), w) != f.clips.end()) f.clip = w; if (f.clip.empty() && !f.clips.empty()) f.clip = f.clips[0]; } } for (auto& c : o.children) look(*c); };
    if (ext == ".model4d") if (auto* m = Models::Find(f.name); m && m->Moves() && !f.thing->Get<Animator>()) f.thing->Add<Animator>(); look(*f.thing);
    if (f.animator && !f.clip.empty()) { std::string e; Animator::Options o; o.fade = 0; o.loop = Animator::Loop; o.restart = true; if (!f.animator->Play(f.clip, o, e)) f.clip.clear(); }
}

// Returns false when the panel should show the selection instead.
bool Editor::PreviewFile(float dt) {
    if (projectFile != previewLast) { previewLast = previewFile = projectFile; previewSelection = selection; } if (selection != previewSelection) { previewSelection = selection; previewFile.clear(); } std::error_code ec;
    if (previewFile.empty() || !fs::is_regular_file(fs::u8path(previewFile), ec) || fs::u8path(previewFile).extension() == ".mat4d") { filePreview.reset(); return false; }
    if (!filePreview || filePreview->path != previewFile || filePreview->time != TimeOf(previewFile)) LoadFilePreview();
    FilePreview& f = *filePreview; const float em = ImGui::GetFontSize();
    ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(fs::u8path(f.path).filename().u8string().c_str());
    if (auto* o = Primary()) { const std::string back = "Show " + (o->name.size() > 16 ? o->name.substr(0, 15) + "..." : o->name); const float w = ImGui::CalcTextSize(back.c_str()).x + ImGui::GetStyle().FramePadding.x * 2; ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - w)); if (ImGui::Button((back + "##back").c_str())) previewFile.clear(); ImGui::SetItemTooltip("Shows the selected object again"); }
    static GameObject lamp; static Light* light = nullptr; if (!light) { light = lamp.Add<Light>(); light->intensity = 2; lamp.transform.rotation = RotatePlane(YZ, -90 * kDeg) * RotatePlane(XY, -35 * kDeg) * RotatePlane(YZ, 50 * kDeg); }
    auto room = [&] { ImVec2 s = ImGui::GetContentRegionAvail(); return ImVec2(std::max(s.x, 32.0f), std::max(s.y, 32.0f)); }; ImDrawList* dl = ImGui::GetWindowDrawList();
    auto turn = [&](ImVec2 size) {
        ImGui::InvisibleButton("pv", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight); const ImVec2 d = ImGui::GetIO().MouseDelta;
        if (ImGui::IsItemActive()) { const bool w = ImGui::IsMouseDown(ImGuiMouseButton_Right); f.turn = RotatePlane(w ? XW : XZ, d.x * 0.01f) * RotatePlane(w ? YW : YZ, d.y * 0.01f) * f.turn; } else if (previewSpin) f.turn = f.turn * RotatePlane(XZ, dt * 0.5f); f.turn = Orthonormalize(f.turn); ImGui::SetItemTooltip("Drag: turn in 3D. Right-drag: turn through W."); };
    auto info = [&] { if (!f.info.empty()) ImGui::TextDisabled("%s", f.info.c_str()); };
    RenderOptions opt; opt.sky = false; opt.shadows = false; opt.time = ShaderTime(); opt.mode = previewFileMode == 0 ? ViewMode::Slice : previewFileMode == 1 ? ViewMode::Projection : ViewMode::Both;

    switch (f.kind) {
    case FilePreview::Thing: {
        info(); ImGui::Checkbox("Spin", &previewSpin); ImGui::SameLine(); ImGui::SetNextItemWidth(em * 6); ImGui::Combo("##pm", &previewFileMode, "Slice\0Projection\0Both\0"); ImGui::SameLine(); if (ImGui::Button("Reset")) f.turn = RotatePlane(XZ, 20 * kDeg);
        if (!f.places.empty()) { ImGui::SetNextItemWidth(-1); ImGui::SliderFloat("##apart", &f.apart, 0, 1.5f, "Apart: %.2f"); for (size_t i = 0; i < f.places.size() && i < f.thing->children.size(); i++) f.thing->children[i]->transform.position = f.places[i] * (1 + f.apart); }
        if (!f.clips.empty()) {
            ImGui::SetNextItemWidth(-1); if (ImGui::BeginCombo("##clip", f.clip.empty() ? "(no animation)" : f.clip.c_str(), ImGuiComboFlags_HeightLarge)) {
                if (ImGui::Selectable("(no animation)", f.clip.empty())) { f.clip.clear(); f.animator->Stop(); f.animator->bones.clear(); f.animator->body = {}; }
                for (auto& c : f.clips) if (ImGui::Selectable(c.c_str(), c == f.clip)) { std::string e; Animator::Options o; o.fade = 0.2f; o.loop = Animator::Loop; o.restart = true; if (f.animator->Play(c, o, e)) f.clip = c; } ImGui::EndCombo(); }
        }
        const ImVec2 pos = ImGui::GetCursorScreenPos(), size = room(); turn(size); const float step = std::min(dt, 0.1f);
        if (f.animator && !f.clip.empty()) f.animator->Update(f.scene, step);
        f.scene.ForEach([&](GameObject& o) { if (auto* p = o.Get<ParticleSystem>(); p && p->enabled && o.IsActiveInHierarchy()) { if (p->time < 0 || (p->time == 0 && !p->emitting) || (!p->looping && p->IsFinished() && p->time > p->duration + 0.7f)) p->Restart(f.scene.env, true); p->Simulate(f.scene.env, std::min(step, 0.05f)); } });
        PoseModels(f.scene); auto& t = f.pivot->transform; const float k = 1 / (f.radius * (1 + f.apart * 0.8f)); t.rotation = f.turn; t.scale = Vec4(k, k, k, k); t.position = (f.turn * f.middle) * -k;
        Camera4 cam; cam.pos = { 0, 0, -3.5f, 0 }; cam.fovY = 38 * kDeg; if (size.x < size.y) cam.pos.z *= size.y / size.x; renderer->Resize(previewRT, (int)size.x, (int)size.y); renderer->Render(previewRT, cam, RenderData::Collect(f.scene, &cam), { light }, Environment(), opt);
        dl->AddImage((ImTextureID)(intptr_t)previewRT.srv.Get(), pos, pos + size); break;
    }
    case FilePreview::Picture: {
        const TextureView v = renderer->Texture(f.name); if (!v.raw) { ImGui::TextWrapped("This image cannot be shown."); break; } ImGui::TextDisabled("%d x %d", v.width, v.height);
        const ImVec2 pos = ImGui::GetCursorScreenPos(), size = room(); const float k = std::min(size.x / v.width, size.y / v.height); const ImVec2 s(v.width * k, v.height * k), at = pos + (size - s) * 0.5f; ImGui::Dummy(size);
        dl->PushClipRect(at, at + s, true); const float q = em * 0.6f; dl->AddRectFilled(at, at + s, IM_COL32(70, 72, 80, 255)); for (int y = 0; y * q < s.y; y++) for (int x = y & 1; x * q < s.x; x += 2) dl->AddRectFilled(at + ImVec2(x * q, y * q), at + ImVec2((x + 1) * q, (y + 1) * q), IM_COL32(95, 98, 108, 255)); dl->PopClipRect();     // seen through what is transparent
        dl->AddImage((ImTextureID)(intptr_t)v.raw, at, at + s); break;
    }
    case FilePreview::Listen: {
        const bool on = previewedSound == f.name && Audio::IsPlaying(previewVoice); if (ImGui::Button(on ? ICON_STOP " Stop" : ICON_PLAY " Listen")) PreviewSound(f.name); ImGui::SameLine(); info();
        const ImVec2 pos = ImGui::GetCursorScreenPos(), size(room().x, std::min(room().y, em * 9)); ImGui::Dummy(size); dl->AddRectFilled(pos, pos + size, IM_COL32(24, 25, 30, 255), 4); const float mid = pos.y + size.y / 2; auto c = Sounds::Find(f.name); const float part = on && c ? Audio::Position(previewVoice) / std::max(c->Length(), 1e-4f) : 0;
        for (size_t i = 0; i < f.wave.size(); i++) { const float x = pos.x + size.x * (i + 0.5f) / f.wave.size(), h = std::max(1.0f, f.wave[i] * size.y * 0.46f); dl->AddLine(ImVec2(x, mid - h), ImVec2(x, mid + h), on && i < part * f.wave.size() ? IM_COL32(255, 200, 130, 255) : IM_COL32(150, 130, 220, 255), std::max(1.0f, size.x / f.wave.size() * 0.7f)); } break;
    }
    case FilePreview::Shading: {
        const ShaderInfo* s = Shaders::Find(f.name); if (!s || !s->ok) { ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.45f, 0.4f, 1)); ImGui::TextWrapped("%s", s && !s->error.empty() ? s->error.c_str() : "This shader cannot be used."); ImGui::PopStyleColor(); break; }
        ImGui::TextDisabled(s->fullscreen ? "Fullscreen, over what the game camera sees" : "Material shader");
        if (s->fullscreen) {
            const ImVec2 pos = ImGui::GetCursorScreenPos(), size = room(); ImGui::Dummy(size); renderer->Resize(previewRT, (int)size.x, (int)size.y); static FullscreenEffect effect; effect.shader = f.name; Shaders::Sync(effect.properties, f.name); auto* c = FindGameCamera(scene);
            RenderOptions full; full.time = ShaderTime(); full.applyEffects = false; full.effects = { &effect }; renderer->Render(previewRT, c ? c->View() : SceneCamera(), scene, full); dl->AddImage((ImTextureID)(intptr_t)previewRT.srv.Get(), pos, pos + size); break;
        }
        static const char* shapes[] = { "Tesseract", "Hypersphere", "24-Cell", "Duocylinder" }; ImGui::Checkbox("Spin", &previewSpin); ImGui::SameLine(); ImGui::SetNextItemWidth(em * 7); ImGui::Combo("##shape", &previewShape, shapes, 4);
        const ImVec2 pos = ImGui::GetCursorScreenPos(), size = room(); turn(size); static MeshRenderer r; static_cast<Surface&>(r) = Surface(); r.shader = f.name; Shaders::Sync(r.shaderProperties, f.name);
        const Mesh4D* m = GetMesh(shapes[previewShape]); DrawItem it; it.mesh = m; it.material = &r; it.scale = Vec4(1, 1, 1, 1) * (1 / m->radius); it.rotation = f.turn; it.world.m = f.turn * Diagonal(it.scale); it.worldRadius = 1; Camera4 cam; cam.pos = { 0, 0, -3.6f, 0 }; cam.fovY = 38 * kDeg; opt.mode = ViewMode::Slice;
        renderer->Resize(previewRT, (int)size.x, (int)size.y); renderer->Render(previewRT, cam, { it }, { light }, Environment(), opt); dl->AddImage((ImTextureID)(intptr_t)previewRT.srv.Get(), pos, pos + size); break;
    }
    case FilePreview::Place: {
        info(); const ImVec2 pos = ImGui::GetCursorScreenPos(), size = room(); ImGui::Dummy(size);
        if (f.width != (int)size.x || f.height != (int)size.y || !f.scene.roots.empty()) {      // one picture is enough, so the scene need not stay in memory
            if (f.scene.roots.empty()) { std::string t, e; Json j; if (ReadTextFile(f.path, t) && Json::Parse(t, j, e)) { KeepVisible(j); f.scene.Load(j); } }
            f.width = (int)size.x; f.height = (int)size.y; renderer->Resize(previewRT, f.width, f.height); Camera4 cam; cam.pos = { -7, 6, -15, 0 }; cam.basis = RotatePlane(XZ, -24 * kDeg) * RotatePlane(YZ, -17 * kDeg); if (auto* c = FindGameCamera(f.scene)) cam = c->View();
            PoseModels(f.scene); RenderOptions full; full.time = 0; renderer->Render(previewRT, cam, f.scene, full); f.scene.Clear();
        }
        dl->AddImage((ImTextureID)(intptr_t)previewRT.srv.Get(), pos, pos + size); break;
    }
    default:
        info(); ImGui::BeginChild("words", ImVec2(0, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar); const std::string ext = fs::u8path(f.path).extension().u8string(); const bool code = ext == ".lua" || ext == ".cpp" || ext == ".h" || ext == ".json";
        if (code) { ImGui::PushFont(ImGui::GetIO().Fonts->Fonts.Size > 1 ? ImGui::GetIO().Fonts->Fonts[1] : nullptr, 0); ImGui::TextUnformatted(f.text.c_str()); ImGui::PopFont(); } else ImGui::TextWrapped("%s", f.text.c_str()); ImGui::EndChild();
    }
    return true;
}
