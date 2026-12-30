// Stand-in, see ../cvar.h. What it does is in imgui_drawer.h.
#pragma once

struct ImGuiIO;

namespace rex::ui {

class ImGuiDrawer;

class ImGuiDialog {
 public:
  virtual ~ImGuiDialog();
  void Draw();

 protected:
  explicit ImGuiDialog(ImGuiDrawer* drawer);
  virtual void OnDraw(ImGuiIO&) {}

 private:
  ImGuiDrawer* drawer_;
};

}  // namespace rex::ui
