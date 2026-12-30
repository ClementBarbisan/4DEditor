// Materials and textures in the editor: creating, importing, assigning, editing and thumbnails.
#include "Editor.h"
#include "SoundImport.h"
#include "ModelImport.h"
#include "../engine/Assets.h"
#include "../engine/Image.h"
#include "../engine/Log.h"
#include "Icons.h"
#include "Platform.h"
#include <cstring>
#include <filesystem>

namespace fs = std::filesystem;
static std::string Stem(const std::string& n) { return fs::u8path(n).stem().u8string(); }

int Editor::MaterialUsers(const std::string& name) const {
    int n = 0; scene.ForEach([&](GameObject& o) { for (auto& c : o.components) if (auto* m = dynamic_cast<Drawable*>(c.get())) n += m->material == name; }); return n;
}
void Editor::SetMaterial(GameObject& o, const std::string& name) {
    auto* m = o.Get<Drawable>();
    if (!m) { LOG_WARN("'%s' has no MeshRenderer, so it cannot show a material", o.name.c_str()); return; }
    if (m->material != name) { m->material = name; Changed(); }
}
// Dropping an image on an object: the material that shows it is created on first use.
void Editor::SetTexture(GameObject& o, const std::string& texture) {
    if (!o.Get<Drawable>()) { SetMaterial(o, ""); return; }
    std::string base = Stem(texture), name = base; auto all = Materials::List();
    for (int i = 2;; i++) {
        bool taken = false; for (auto& m : all) if (_stricmp(m.c_str(), name.c_str()) == 0) { taken = true; name = m; }
        if (!taken) { Surface s; s.color = { 1, 1, 1, 1 }; s.texture = texture; if (!Materials::Create(name, s)) { LOG_ERROR("Could not create material '%s'", name.c_str()); return; } LOG_INFO("Created material '%s'", name.c_str()); break; }
        if (Surface* s = Materials::Find(name); s && s->texture == texture) break;
        name = base + " " + std::to_string(i);
    }
    SetMaterial(o, name);
}

// Copies an image into the project and returns its name there; empty if it is not usable.
std::string Editor::ImportImage(const std::string& path, const std::string& folder) {
    Image im; std::error_code ec; fs::path from = fs::u8path(path), base = fs::u8path(assetDir + "/textures"), dir = folder.empty() ? base : fs::u8path(folder);
    if (!Assets::IsImage(path)) { LOG_WARN("%s is not a supported image (png, jpg, bmp, gif, tif)", path.c_str()); return ""; }
    if (!LoadImageFile(path, im, 64)) { LOG_ERROR("Could not read the image %s", path.c_str()); return ""; }
    fs::path rel = fs::weakly_canonical(from, ec).lexically_relative(fs::weakly_canonical(base, ec));
    if (!rel.empty() && rel.begin()->u8string() != "..") return rel.generic_u8string();            // already part of the project
    fs::path to = dir / from.filename();
    for (int i = 2; fs::exists(to, ec); i++) to = dir / fs::u8path(from.stem().u8string() + " " + std::to_string(i) + from.extension().u8string());
    fs::create_directories(dir, ec); fs::copy_file(from, to, ec);
    if (ec) { LOG_ERROR("Could not copy %s: %s", path.c_str(), ec.message().c_str()); return ""; }
    LOG_INFO("Imported %s", to.filename().u8string().c_str()); projectDir = dir.generic_u8string(); projectFile = to.generic_u8string();
    return to.lexically_relative(base).generic_u8string();
}
// Turns a sound file into one that the engine plays on every platform. Long ones are stored in a quarter of the space.
std::string Editor::ImportSound(const std::string& path, const std::string& folder) {
    std::error_code ec; const fs::path from = fs::u8path(path), base = fs::u8path(assetDir + "/sounds"), dir = folder.empty() ? base : fs::u8path(folder); SoundClip c; std::string error;
    if (!ReadSoundFile(path, c, error)) { LOG_ERROR("Could not import %s: %s", path.c_str(), error.c_str()); return ""; }
    const fs::path rel = fs::weakly_canonical(from, ec).lexically_relative(fs::weakly_canonical(base, ec)); if (auto same = rel; !rel.empty() && rel.begin()->u8string() != ".." && _stricmp(rel.extension().u8string().c_str(), ".wav") == 0) return same.replace_extension().generic_u8string();
    fs::create_directories(dir, ec); fs::path to = dir / fs::u8path(from.stem().u8string() + ".wav"); for (int i = 2; fs::exists(to, ec); i++) to = dir / fs::u8path(from.stem().u8string() + " " + std::to_string(i) + ".wav");
    if (!WriteTextFile(to.generic_u8string(), Sounds::WriteWav(c, c.Length() > 10))) { LOG_ERROR("Could not write %s", to.u8string().c_str()); return ""; }
    LOG_INFO("Imported the sound %s, %.1f seconds", to.stem().u8string().c_str(), c.Length()); projectDir = dir.generic_u8string(); projectFile = to.generic_u8string(); return to.lexically_relative(base).replace_extension().generic_u8string();
}
void Editor::PreviewSound(const std::string& name) {      // the same sound again: stop
    const bool same = previewedSound == name && Audio::IsPlaying(previewVoice); Audio::Stop(previewVoice, 0.05f); previewVoice = 0; previewedSound = name; if (!same) previewVoice = Audio::Play(Sounds::Find(name), {});
}

// ---------------------------------------------------------------- editing, with undo

// Called after a material was changed in place. `before` is its text from before the change.
void Editor::MaterialChanged(const std::string& name, const std::string& before) {
    if (materialDirty == name) return;
    CommitMaterial(); materialDirty = name; materialBefore = before;
}
void Editor::CommitMaterial() {
    if (materialDirty.empty()) return;
    std::string name = std::move(materialDirty); materialDirty.clear();
    Surface* s = Materials::Find(name); if (!s || Materials::Text(*s) == materialBefore) return;
    if (dirty) CommitUndo();
    undo.push_back({ "", name, std::move(materialBefore) }); redo.clear(); Materials::Save(name);
}
// Swaps the material's present state with the one in the step, which then leads back again.
void Editor::SwapMaterial(Step& s) {
    Surface* m = Materials::Find(s.material); if (!m) return;
    std::string now = Materials::Text(*m); Materials::SetText(s.material, s.text); Materials::Save(s.material); s.text = std::move(now);
}

void Editor::NewMaterialDialog() {
    if (openNewMaterial) { ImGui::OpenPopup("New Material"); openNewMaterial = false; }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("New Material", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 18);
    bool enter = ImGui::InputText("Name", newMaterialName, sizeof newMaterialName, ImGuiInputTextFlags_EnterReturnsTrue);
    std::string name = newMaterialName; bool valid = !name.empty() && name[0] != '.' && name[0] != ' ' && name.back() != ' ' && name.back() != '.', exists = false;
    for (char c : name) valid &= !strchr("<>:\"/\\|?*", c) && (unsigned char)c >= 32;
    for (auto& m : Materials::List()) exists |= _stricmp(m.c_str(), name.c_str()) == 0;
    GameObject* target = scene.Find(newMaterialTarget);
    if (target) ImGui::TextDisabled("Keeps the look of '%s' and is assigned to it.", target->name.c_str());
    if (exists) ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "A material with this name already exists.");
    else if (!valid && !name.empty()) ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "Names cannot contain < > : \" / \\ | ? *");
    ImGui::BeginDisabled(!valid || exists); bool create = ImGui::Button("Create"); ImGui::EndDisabled();
    ImGui::SameLine(); bool close = ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape);
    if ((create || enter) && valid && !exists) {
        Drawable* m = target ? target->Get<Drawable>() : nullptr;
        if (Materials::Create(name, m ? m->Look() : Surface())) {
            if (m) SetMaterial(*target, name); else { selection.clear(); selectedMaterial = name; projectDir = assetDir + "/materials"; }
        } else LOG_ERROR("Could not create material '%s'", name.c_str());
        close = true;
    }
    if (close) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

// ---------------------------------------------------------------- thumbnails

ImTextureID Editor::MaterialThumbnail(const std::string& name) {
    const Surface* s = Materials::Find(name); std::string text = Materials::Text(s ? *s : Materials::Missing());
    auto& t = thumbnails[name];
    if (!t.target.srv || t.text != text) {
        t.text = text;
        static GameObject lamp; static Light* light = nullptr;
        if (!light) { light = lamp.Add<Light>(); light->intensity = 2.2f; lamp.transform.rotation = RotatePlane(XY, -35 * kDeg) * RotatePlane(YZ, -40 * kDeg); }
        MeshRenderer m; m.material = name;
        DrawItem it; it.mesh = GetMesh("Tesseract"); it.material = &m; it.scale = Vec4(1, 1, 1, 1) * 1.15f; it.worldRadius = 2;
        it.rotation = RotatePlane(YZ, 24 * kDeg) * RotatePlane(XZ, 35 * kDeg); it.world.m = it.rotation * Diagonal(it.scale);
        Camera4 cam; cam.pos = { 0, 0, -4.2f, 0 }; cam.fovY = 27 * kDeg;
        RenderOptions opt; opt.sky = false; opt.shadows = false; opt.background = { 0.115f, 0.12f, 0.14f, 1 };
        renderer->Resize(t.target, 128, 128); renderer->Render(t.target, cam, { it }, { light }, Environment(), opt);
    }
    return (ImTextureID)(intptr_t)t.target.srv.Get();
}
