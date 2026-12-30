// Stand-in, see ../cvar.h: the window's events, as far as input_reader.h names them. Nothing sends any but the test.
#pragma once

namespace rex::ui {

class UIEvent {};
class UISetupEvent : public UIEvent {};
class KeyEvent : public UIEvent {};
class MouseEvent : public UIEvent {};

class WindowListener {
 public:
  virtual ~WindowListener() = default;
  virtual void OnClosing(UIEvent&) {}
  virtual void OnLostFocus(UISetupEvent&) {}
};

class WindowInputListener {
 public:
  virtual ~WindowInputListener() = default;
  virtual void OnKeyDown(KeyEvent&) {}
  virtual void OnKeyUp(KeyEvent&) {}
  virtual void OnMouseDown(MouseEvent&) {}
  virtual void OnMouseUp(MouseEvent&) {}
  virtual void OnMouseMove(MouseEvent&) {}
  virtual void OnMouseWheel(MouseEvent&) {}
};

}  // namespace rex::ui
