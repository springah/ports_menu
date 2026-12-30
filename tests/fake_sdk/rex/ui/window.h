// Stand-in, see ../cvar.h: the window's list of listeners.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <rex/ui/window_listener.h>

namespace rex::ui {

class Window {
 public:
  void AddInputListener(WindowInputListener* listener, size_t) {
    if (!Tells(listener)) listeners.push_back(listener);
  }
  void RemoveInputListener(WindowInputListener* listener) {
    listeners.erase(std::remove(listeners.begin(), listeners.end(), listener), listeners.end());
  }
  bool Tells(const WindowInputListener* listener) const {
    return std::find(listeners.begin(), listeners.end(), listener) != listeners.end();
  }
  void ReleaseMouse() {}
  uint32_t GetMediumDpi() const { return 96; }
  uint32_t GetDpi() const { return 96; }

  std::vector<WindowInputListener*> listeners;
};

}  // namespace rex::ui
