// Stand-in, see ../cvar.h: the overlay's drawer. As the SDK's does, it goes onto the window's list with its first dialog and
// off it with its last, and draws an ImGui frame only while it has one.
#pragma once
#include <algorithm>
#include <cstddef>
#include <vector>

#include "imgui.h"

#include <rex/ui/imgui_dialog.h>
#include <rex/ui/window.h>
#include <rex/ui/window_listener.h>

namespace rex::ui {

class ImGuiDrawer : public WindowInputListener {
 public:
  ImGuiDrawer(Window* window, size_t z_order) : window_(window), z_order_(z_order) {}

  ImGuiIO& GetIO() { return ImGui::GetIO(); }
  bool HasDialogs() const { return !dialogs_.empty(); }
  void AddDialog(ImGuiDialog* dialog) {
    dialogs_.push_back(dialog);
    if (dialogs_.size() == 1) window_->AddInputListener(this, z_order_);
  }
  void RemoveDialog(ImGuiDialog* dialog) {
    dialogs_.erase(std::remove(dialogs_.begin(), dialogs_.end(), dialog), dialogs_.end());
    if (dialogs_.empty()) window_->RemoveInputListener(this);
  }
  void Draw(float seconds) {
    if (dialogs_.empty()) return;
    GetIO().DisplaySize = fake_display;
    GetIO().DeltaTime = seconds;
    fake_drawing = true;
    Navigate();
    ImGui::NewFrame();
    for (ImGuiDialog* dialog : std::vector<ImGuiDialog*>(dialogs_)) dialog->Draw();
    ImGui::Render();
    fake_drawing = false;
  }

  ImVec2 fake_display = ImVec2(1280, 720);
  bool fake_drawing = false;   // inside the overlay's pass

  Window* window() const { return window_; }

 private:
  // ImGui's navigation is on while a dialog asks for it.
  void Navigate() {
    int wanted = 0;
    for (const ImGuiDialog* dialog : dialogs_) {
      if (dialog->WantsGamepadNavigation()) wanted |= ImGuiConfigFlags_NavEnableGamepad;
      if (dialog->WantsGamepadNavigation() && dialog->WantsKeyboardNavigation()) wanted |= ImGuiConfigFlags_NavEnableKeyboard;
    }
    if (wanted != 0) GetIO().BackendFlags |= ImGuiBackendFlags_HasGamepad;
    GetIO().ConfigFlags = (GetIO().ConfigFlags & ~(ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard)) | wanted;
  }

  Window* window_;
  size_t z_order_;
  std::vector<ImGuiDialog*> dialogs_;
};

inline ImGuiDialog::ImGuiDialog(ImGuiDrawer* drawer) : drawer_(drawer) { drawer_->AddDialog(this); }
inline ImGuiDialog::~ImGuiDialog() { drawer_->RemoveDialog(this); }
inline void ImGuiDialog::Draw() {
  OnDraw(drawer_->GetIO());
  if (close_pending_) delete this;
}

}  // namespace rex::ui
