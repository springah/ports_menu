// Stand-in, see ../cvar.h. What it does is in imgui_drawer.h.
#pragma once

struct ImGuiIO;

namespace rex::ui {

class ImGuiDrawer;

class ImGuiDialog {
 public:
  virtual ~ImGuiDialog();
  void Draw();
  virtual bool WantsGamepadNavigation() const { return false; }
  virtual bool WantsKeyboardNavigation() const { return WantsGamepadNavigation(); }

 protected:
  explicit ImGuiDialog(ImGuiDrawer* drawer);
  ImGuiDrawer* imgui_drawer() const { return drawer_; }
  void Close() { close_pending_ = true; }   // Draw deletes the dialog then, behind OnDraw
  virtual void OnDraw(ImGuiIO&) {}

 private:
  ImGuiDrawer* drawer_;
  bool close_pending_ = false;
};

}  // namespace rex::ui
