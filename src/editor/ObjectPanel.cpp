// Copy and paste, renaming with F2, and dropping to the floor.
#include "Editor.h"
#include "ObjectTools.h"
#include "../engine/Log.h"

bool Editor::CanPaste() const { return ObjectTools::IsCopy(ownClipboard ? clipboard : ImGui::GetClipboardText() ? ImGui::GetClipboardText() : ""); }
void Editor::CopySelection() {
    HideAnimation(); auto all = SelectedRoots(); if (all.empty()) return; std::vector<GameObject*> sorted; scene.ForEach([&](GameObject& o) { if (std::find(all.begin(), all.end(), &o) != all.end()) sorted.push_back(&o); });
    clipboard = ObjectTools::Copy(sorted, scenePath); if (!ownClipboard) ImGui::SetClipboardText(clipboard.c_str());
}
void Editor::CutSelection() { CopySelection(); DeleteSelection(); }
void Editor::PasteObjects(bool asChild) {
    HideAnimation(); if (!CanPaste()) return; const std::string text = ownClipboard ? clipboard : ImGui::GetClipboardText(); GameObject *o = Primary(), *parent = asChild ? o : o ? o->parent : scene.Find(ObjectTools::ParentOf(text, scenePath));
    auto made = ObjectTools::Paste(scene, text, scenePath, parent); if (made.empty()) { LOG_WARN("The clipboard holds no objects that can be pasted"); return; } selection.clear(); for (auto* m : made) selection.push_back(m->id); anchor = selection.front(); scrollTo = selection.back(); Changed();
}
void Editor::RenameObject() { if (auto* o = Primary()) { filter[0] = 0; renaming = o->id; renameFocus = true; scrollTo = o->id; snprintf(renameText, sizeof renameText, "%s", o->name.c_str()); } }
void Editor::DropToFloor() {
    HideAnimation(); auto all = SelectedRoots(); std::sort(all.begin(), all.end(), [](GameObject* a, GameObject* b) { return a->WorldPosition().y < b->WorldPosition().y; });       // from the lowest one, so that a stack stays a stack
    bool moved = false; for (auto* o : all) { float gap = 0; if (!ObjectTools::FloorBelow(scene, *o, gap)) { LOG_WARN("There is nothing solid below '%s'. Only objects with a Collider hold others, and only where they are along W.", o->name.c_str()); continue; } if (std::fabs(gap) < 1e-4f) continue; o->SetWorldPosition(o->WorldPosition() - Axis(1) * gap); moved = true; }
    if (moved) Changed();
}
