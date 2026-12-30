// Bringing 3D models into the project: the import window, and putting 4D models into the scene.
#include "Editor.h"
#include "Icons.h"
#include "ModelImport.h"
#include "Platform.h"
#include "../engine/Components.h"
#include "../engine/Log.h"
#include <algorithm>
#include <filesystem>
#include <imgui.h>

GameObject* Editor::AddModel(const std::string& name, GameObject* parent) {
    auto* o = Models::Place(scene, name, parent, true); if (!o) { LOG_ERROR("The model '%s' could not be used", name.c_str()); return nullptr; }
    if (!parent) for (int i = 0; i < 4; i++) { const Vec4 p = camPos + SceneCamera().basis.Col(2) * 7; o->transform.position[i] = std::round(p[i] * 2) / 2; } return o;
}
void Editor::OpenImportModel(const std::string& path) { modelFiles.push_back(path); }
void Editor::OpenModel(const std::string& name) { modelFiles.push_back("\n" + name); }     // the line break marks a model of the project
bool Editor::ImportModelFile(const std::string& path, bool place, bool falls) {
    std::string name, notes, error; const ModelOptions o{ modelShape, modelThickness, modelTwist, modelTriangles, modelParts };
    if (!ImportModel(path, o, name, notes, error)) { modelProblem = error; LOG_ERROR("%s could not be imported: %s", path.c_str(), error.c_str()); return false; }
    LOG_INFO("Imported the model '%s'. %s", name.c_str(), notes.c_str()); modelLearner = name; projectDir = assetDir + "/models";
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
