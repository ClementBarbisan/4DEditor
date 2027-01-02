// Bringing 3D models into the project: the import window, and putting 4D models into the scene.
#include "Editor.h"
#include "Icons.h"
#include "ModelBreak.h"
#include "ModelImport.h"
#include "Platform.h"
#include "../engine/Assets.h"
#include "../engine/Components.h"
#include "../engine/Destruction.h"
#include "../engine/Prefabs.h"
#include "../engine/Log.h"
#include <algorithm>
#include <filesystem>
#include <imgui.h>

GameObject* Editor::AddModel(const std::string& name, GameObject* parent) {
    if (Terrains::Is(name)) return AddTerrain(Terrains::NameOf(name), parent);
    auto* o = Models::Place(scene, name, parent, true); if (!o) { LOG_ERROR("The model '%s' could not be used", name.c_str()); return nullptr; }
    if (!parent) for (int i = 0; i < 4; i++) { const Vec4 p = camPos + SceneCamera().basis.Col(2) * 7; o->transform.position[i] = std::round(p[i] * 2) / 2; } return o;
}
void Editor::OpenImportModel(const std::string& path) { modelFiles.push_back(path); }
void Editor::OpenModel(const std::string& name) { modelFiles.push_back("\n" + name); }     // the line break marks a model of the project
bool Editor::ImportModelFile(const std::string& path, bool place, bool falls) {
    std::string name, notes, error; const ModelOptions o{ modelShape, modelThickness, modelTwist, modelTriangles, modelParts };
    if (!ImportModel(path, o, name, notes, error)) { modelProblem = error; LOG_ERROR("%s could not be imported: %s", path.c_str(), error.c_str()); return false; }
    LOG_INFO("Imported the model '%s'. %s", name.c_str(), notes.c_str()); modelLearner = modelMade = name; projectDir = assetDir + "/models";
    if (place && play == Play::Stopped) if (auto* g = AddModel(name, nullptr)) { if (falls) g->Add<Rigidbody>(); Select(g->id); Changed(); }
    return true;
}

// Which movements the file in front holds, and who could learn them.
void Editor::LookAtModelFile() {
    const std::string& file = modelFiles.front(); if (modelRead == file) return; modelRead = file; static MovementFile found; found = {}; modelMoves = nullptr; modelOnlyMoves = false; modelLearners.clear(); std::string why; if (file[0] == '\n' || !ReadMovements(file, found, why)) return;
    modelMoves = &found; modelOnlyMoves = !found.body; for (auto& n : Models::List()) if (auto* m = Models::Find(n); m && CanLearn(*m, found)) modelLearners.push_back(n); const auto has = [&](const std::string& n) { return std::find(modelLearners.begin(), modelLearners.end(), n) != modelLearners.end(); };
    for (auto* o = Primary(); o; o = o->parent) if (auto* r = o->Get<MeshRenderer>()) if (const std::string n = r->mesh.substr(0, r->mesh.find('#')); has(n)) { modelLearner = n; break; }
    if (!has(modelLearner)) modelLearner = modelLearners.empty() ? "" : modelLearners[0];
}
void Editor::MovementsDialog() {
    const char* title = "Animations"; if (!ImGui::IsPopupOpen(title)) { ImGui::OpenPopup(title); modelProblem.clear(); } ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f)); if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    const float em = ImGui::GetFontSize(); const std::string file = modelFiles.front(); const auto& f = *modelMoves; const bool human = Human::Is(f.skeleton); bool close = false; ImGui::Text("%s", std::filesystem::u8path(file).filename().u8string().c_str()); ImGui::PushTextWrapPos(em * 26);
    std::string list; for (size_t i = 0; i < f.names.size() && i < 12; i++) list += (i ? ", " : "") + f.names[i]; if (f.names.size() > 12) list += " and " + std::to_string(f.names.size() - 12) + " more"; ImGui::TextDisabled("%s: %s", f.names.size() == 1 ? "Animation" : "Animations", list.c_str()); ImGui::Spacing();
    if (modelLearners.empty()) ImGui::TextUnformatted(human ? "These are movements of a human body, and this project has no humanoid yet." : "No model of this project has these bones. Import the model that the animations were made for first."); ImGui::PopTextWrapPos();
    if (!modelLearners.empty()) { ImGui::SetNextItemWidth(em * 16); if (ImGui::BeginCombo("Add them to", modelLearner.c_str())) { for (auto& n : modelLearners) if (ImGui::Selectable(n.c_str(), n == modelLearner)) modelLearner = n; ImGui::EndCombo(); } ImGui::SetItemTooltip(human ? "All humanoids can use them then, under a name such as %s/%s" : "The models with the same bones", modelLearner.c_str(), f.names[0].c_str()); }
    if (f.body && ImGui::Checkbox("Only the animations", &modelOnlyMoves)) close = false;
    if (!modelProblem.empty()) { ImGui::PushTextWrapPos(em * 26); ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "%s", modelProblem.c_str()); ImGui::PopTextWrapPos(); } ImGui::Spacing();
    auto teach = [&](const std::string& path) { std::string notes, error; if (AddMovements(path, modelLearner, notes, error)) { LOG_INFO("%s: %s Choose them in its Animator.", modelLearner.c_str(), notes.c_str()); return true; } modelProblem = error; LOG_ERROR("%s: %s", path.c_str(), error.c_str()); return false; };
    ImGui::BeginDisabled(play != Play::Stopped); bool one = false, all = false; if (modelLearners.empty()) { if (human && ImGui::Button("Add a Mannequin")) { std::string n, e; if (MakeMannequin(n, e)) { modelLearner = n; one = true; } else modelProblem = e; } } else one = ImGui::Button("Add");
    if (modelFiles.size() > 1 && !modelLearners.empty()) { ImGui::SameLine(); all = ImGui::Button(("Add All " + std::to_string(modelFiles.size())).c_str()); ImGui::SetItemTooltip("Also those of the other files that you dropped. Files that hold a model as well are asked about one by one, unless you chose only the animations for this one."); } ImGui::EndDisabled(); ImGui::SameLine();
    if (one) close = teach(file); if (all) { std::vector<std::string> left; for (auto& p : modelFiles) { MovementFile other; std::string e; if (p[0] == '\n' || (p != file && (!ReadMovements(p, other, e) || (other.body && !f.body)))) left.push_back(p); else teach(p); } modelFiles = std::move(left); modelFiles.insert(modelFiles.begin(), file); close = true; }
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) close = true; if (close) { projectDir = one || all ? assetDir + "/models" : projectDir; modelFiles.erase(modelFiles.begin()); modelRead.clear(); ImGui::CloseCurrentPopup(); } else if (!modelOnlyMoves) ImGui::CloseCurrentPopup(); ImGui::EndPopup();
}

// ---------------------------------------------------------------- pieces of things that can break
// Whether both are parts of one model: its materials are objects of their own, below the first one.
static bool SameModel(const GameObject* o, const std::string& model) { auto* r = o ? o->Get<MeshRenderer>() : nullptr; return r && r->mesh.substr(0, r->mesh.find('#')) == model; }
std::vector<GameObject*> Editor::ObjectsOf(const std::string& model) { std::vector<GameObject*> r; scene.ForEach([&](GameObject& o) { if (SameModel(&o, model) && !SameModel(o.parent, model)) r.push_back(&o); }); return r; }
void Editor::OpenBreak(const std::string& mesh, GameObject* o) { if (const std::string model = mesh.substr(0, mesh.find('#')); o && model != "Tesseract") while (SameModel(o->parent, model)) o = o->parent; if (o) Select(o->id); breakAll = true; breakMesh = mesh.substr(0, mesh.find('#')); breakObject = o ? o->id : 0; breakProblem.clear(); openBreak = true; if (auto* b = o ? o->Get<Rigidbody>() : nullptr) breakWeight = b->mass; }
void Editor::BreakDialog() {
    if (auto* p = makeWhole ? scene.Find(makeWhole) : nullptr) if (auto* g = MakeWhole(scene, *p)) { Select(g->id); showComponent = g->Get<Destructible>(); Changed(); LOG_INFO("'%s' is the whole model now. It turns into its pieces when it breaks.", g->name.c_str()); } makeWhole = 0;
    const char* title = "Break into Pieces"; if (openBreak) { ImGui::OpenPopup(title); openBreak = false; }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f)); if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    const float em = ImGui::GetFontSize(); GameObject* o = breakObject ? scene.Find(breakObject) : nullptr; ImGui::TextUnformatted(o ? o->name.c_str() : breakMesh.c_str());
    // A model has one set of pieces. Boxes come in many sizes: each object gets its own.
    auto* had = o ? o->Get<Destructible>() : nullptr; std::string prefab = breakMesh + " Pieces"; if (o && breakMesh == "Tesseract") { std::string n; for (char c : o->name) n += strchr("\\/:*?\"<>|#", c) || (unsigned char)c < 32 ? ' ' : c; while (!n.empty() && (n.back() == ' ' || n.back() == '.')) n.pop_back(); const std::string base = (n.empty() ? "Box" : n) + " Pieces"; prefab = base; for (int i = 2; Prefabs::Find(prefab) && !(had && had->pieces == prefab); i++) prefab = base + " " + std::to_string(i); }
    ImGui::PushTextWrapPos(em * 24); ImGui::TextDisabled("Cuts it in all four dimensions into closed pieces, each with its own Collider and Rigidbody. They become the prefab '%s'%s", prefab.c_str(), Prefabs::Find(prefab) ? ", in place of the one that is there. Changes that you made to it are lost." : "."); ImGui::PopTextWrapPos(); ImGui::Spacing(); ImGui::PushItemWidth(em * 11);
    ImGui::DragInt("Pieces", &breakPieces, 0.2f, 2, 100, "%d", ImGuiSliderFlags_AlwaysClamp); ImGui::SetItemTooltip("About as many. All of them move when it breaks, so more than 40 can be too much for a headset or a browser."); ImGui::DragInt("Pattern", &breakPattern, 0.1f, 1, 9999, "%d", ImGuiSliderFlags_AlwaysClamp); ImGui::SetItemTooltip("Another number, other cracks");
    ImGui::DragFloat("Weight", &breakWeight, 0.1f, 0.05f, 100000, "%.2f", ImGuiSliderFlags_AlwaysClamp); ImGui::SetItemTooltip("Of all pieces together. Large ones get more of it."); ImGui::ColorEdit3("Inside", &breakInside.x, ImGuiColorEditFlags_NoInputs); ImGui::SetItemTooltip("The color of the broken surfaces"); ImGui::PopItemWidth();
    const auto uses = o ? std::vector<GameObject*>{ o } : ObjectsOf(breakMesh); if (!o) {
        if (uses.empty()) { ImGui::PushTextWrapPos(em * 24); ImGui::TextDisabled("No object in this scene has this model. You also get the prefab '%s Breakable': put that one into scenes, not the pieces.", breakMesh.c_str()); ImGui::PopTextWrapPos(); }
        else { ImGui::Checkbox(uses.size() == 1 ? ("Make '" + uses[0]->name + "' in this scene destructible").c_str() : ("Make the " + std::to_string(uses.size()) + " objects with it in this scene destructible").c_str(), &breakAll); ImGui::SetItemTooltip("Gives them a Destructible component, so that hits and scripts can break them. Without it only the prefab is made."); }
    }
    if (!breakProblem.empty()) { ImGui::PushTextWrapPos(em * 24); ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "%s", breakProblem.c_str()); ImGui::PopTextWrapPos(); } ImGui::Spacing(); bool close = false;
    ImGui::BeginDisabled(play != Play::Stopped); if (ImGui::Button("Bake")) {
        BreakOptions b; b.pieces = breakPieces; b.pattern = breakPattern; b.weight = breakWeight; b.inside = breakInside; if (o) b.scale = o->WorldScale(); std::string notes; breakProblem.clear();
        if (!BakePieces(breakMesh, b, prefab, notes, breakProblem)) LOG_ERROR("%s could not be broken: %s", breakMesh.c_str(), breakProblem.c_str());
        else {
            LOG_INFO("Made the prefab '%s': %s", prefab.c_str(), notes.c_str()); if (o || breakAll) for (auto* u : uses) { auto* d = u->Get<Destructible>(); if (!d) d = u->Add<Destructible>(); d->pieces = prefab; if (!u->Get<Collider>()) u->Add<Collider>()->shape = Collider::For(u->Get<MeshRenderer>()->mesh); }
            if ((o || breakAll) && !uses.empty()) { Changed(); Select(uses[0]->id); showComponent = uses[0]->Get<Destructible>(); if (uses.size() == 1) LOG_INFO("'%s' has a Destructible component now.", uses[0]->name.c_str()); else LOG_INFO("%d objects have a Destructible component now.", (int)uses.size()); }
            if (std::string ready, why; !o && uses.empty()) { if (MakeBreakable(breakMesh, prefab, ready, why)) { LOG_INFO("Put the prefab '%s' into a scene. It turns into the pieces when it breaks.", ready.c_str()); prefab = ready; } else LOG_ERROR("%s", why.c_str()); }
            projectDir = assetDir + "/prefabs"; projectFile = assetDir + "/prefabs/" + prefab + ".prefab4d"; close = true;
        }
    }
    ImGui::EndDisabled(); ImGui::SameLine(); if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) close = true; if (close) ImGui::CloseCurrentPopup(); ImGui::EndPopup();
}

void Editor::ModelDialog() {
    if (modelFiles.empty()) return; LookAtModelFile(); if (modelMoves && modelOnlyMoves) { MovementsDialog(); return; }
    const std::string file = modelFiles.front(); const bool change = file[0] == '\n'; const std::string name = change ? file.substr(1) : std::filesystem::u8path(file).filename().u8string();
    const char* title = "3D Model to 4D"; if (!ImGui::IsPopupOpen(title)) { ImGui::OpenPopup(title); modelProblem.clear(); if (auto* m = change ? Models::Find(name) : nullptr) { modelShape = m->shape; modelThickness = m->thickness; modelTwist = m->twist; } }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f)); if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    const float em = ImGui::GetFontSize(); ImGui::Text("%s", name.c_str()); ImGui::PushTextWrapPos(em * 26); ImGui::TextDisabled("A 3D model has no size along W. Choose how it continues there. In the middle, at W = 0, you see the model as it was made."); ImGui::PopTextWrapPos(); ImGui::Spacing(); ImGui::PushItemWidth(em * 13);
    static const char* const ways[] = { "Rounded", "Tapered", "Straight", "Body" }; if (ImGui::BeginCombo("Along W", ways[modelShape])) { for (int i : { 3, 0, 1, 2 }) if (ImGui::Selectable(ways[i], i == modelShape)) modelShape = i; ImGui::EndCombo(); }
    ImGui::SetItemTooltip("Body: keeps its size and place while its limbs get thinner, thin ones first. Best for figures, animals and plants.\nRounded: the whole model shrinks towards both ends like a hypersphere.\nTapered: shrinks evenly to a point.\nStraight: stays the same, then ends at once, as a tesseract does.\n\nOnly straight models stand firmly when they can fall. The others are round along W too, and roll over in that direction.");
    ImGui::DragFloat("Thickness", &modelThickness, 0.01f, 0.01f, 10, "%.2f", ImGuiSliderFlags_AlwaysClamp); ImGui::SetItemTooltip("Size along W. The longest side of the model is 1.");
    ImGui::DragFloat("Twist", &modelTwist, 1, -720, 720, "%.0f degrees", ImGuiSliderFlags_AlwaysClamp); ImGui::SetItemTooltip("How far the model turns from one end of W to the other");
    if (!change) {
        ImGui::DragInt("Most triangles", &modelTriangles, 20, 100, 20000, "%d", ImGuiSliderFlags_AlwaysClamp); ImGui::SetItemTooltip("Larger models are simplified. Each triangle becomes about 20 tetrahedra.");
        ImGui::DragInt("Collision parts", &modelParts, 0.1f, 1, 32, "%d", ImGuiSliderFlags_AlwaysClamp); ImGui::SetItemTooltip("For collisions the model is divided into up to this many convex parts. More follow hollows better, and cost more time.");
        ImGui::Checkbox("Put it into the scene", &modelPlace); ImGui::SameLine(); ImGui::BeginDisabled(!modelPlace); ImGui::Checkbox("It can fall", &modelFalls); ImGui::EndDisabled();
    }
    if (modelMoves) { ImGui::Checkbox("Only the animations", &modelOnlyMoves); ImGui::SetItemTooltip("Leaves the model out, and teaches its %d animations to another one of the project", (int)modelMoves->names.size()); }
    ImGui::PopItemWidth(); if (!modelProblem.empty()) { ImGui::PushTextWrapPos(em * 26); ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "%s", modelProblem.c_str()); ImGui::PopTextWrapPos(); } ImGui::Spacing();
    bool close = false; ImGui::BeginDisabled(change && play != Play::Stopped);
    if (ImGui::Button(change ? "Apply" : "Import")) {
        modelProblem.clear(); if (!change) close = ImportModelFile(file, modelPlace, modelFalls);
        else if (auto* m = Models::Find(name)) { Model copy = *m; copy.shape = modelShape; copy.thickness = modelThickness; copy.twist = modelTwist; close = Models::Write(name, copy, modelProblem); } else modelProblem = "The model could not be read.";
    }
    ImGui::EndDisabled(); if (change) { ImGui::SameLine(); if (ImGui::Button("Humanoid...")) { OpenRig(name); close = true; } ImGui::SetItemTooltip("Give the figure bones, choose what they are, and try out movements"); } ImGui::SameLine(); if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) close = true;
    if (close) { modelFiles.erase(modelFiles.begin()); modelRead.clear(); ImGui::CloseCurrentPopup(); } else if (modelOnlyMoves) ImGui::CloseCurrentPopup(); ImGui::EndPopup();
}
