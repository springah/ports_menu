// The keyboard, the mouse and the pads as the menu reads them in a game on the SDK.
//
// The menu asks what is held, whatever the game is allowed to see. The keyboard comes from the window's own key events; the
// pads from the SDK's input system, whose raw state also has the keyboard's pad keys merged in (the keyboard plays as player
// 1's pad): those are taken out again here, so that a key is a key and never also a pad button.
//
// OverlayMenu (overlay_menu.h) makes and uses one; a game has nothing to do with it but for the script.
#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include <rex/input/input_system.h>
#include <rex/ui/window_listener.h>

#include "ports_menu/ports_menu.h"

namespace pmenu::rexglue {

// The test switch: the environment variable with this name holds presses for the menu,
//   "40:F4 42:Down 43:Pad.A 44:Pad.L3+R3 45:Pad.Start+Back:3500 50:Click.640x360"
// at those seconds and for 150 ms or the given number of milliseconds: a key of the menu's keyboard (the names the keybind_*
// settings use), buttons of its pad, or the left mouse button at a point of the window. Only the menu gets them, never the
// game, and nothing is sent to any window; REX_PAD_SCRIPT and MNK_KEY_SCRIPT press what both read. The seconds count from
// the same moment as REX_PAD_SCRIPT's. Call it once, before the reader is made.
void SetScriptVariable(std::string name);
// It is set: nobody sits at this run, so a row that opens another program (a browser, a file manager, an updater) should only
// write to the log that it would have.
bool ScriptedRun();

// Listens to the window in front of every other listener. Its events come on the UI thread; the menu reads on the thread that
// presents.
class InputReader final : public rex::ui::WindowInputListener, public rex::ui::WindowListener {
 public:
  // UI thread, both. `window_binds`: the cvars that hold the window's own keys (see OverlayHost::window_binds).
  InputReader(rex::ui::Window* window, std::vector<std::string> window_binds);
  ~InputReader() override;

  // A key went down since the last Read (so a tap between two reads is not missed), or a scripted press is on or due.
  bool HasNews() const;
  // What is held now. The returned key_down refers to this object.
  RawInput Read(rex::input::InputSystem* input);

  // A key row waits for its key: a key pressed now is the answer and nobody else's until it is let go. (A fullscreen key would
  // also change the window, and a key just given to a second key of the menu would go on to open it, by its own repeats.)
  void SetWaitingForKey(bool waiting) { waiting_.store(waiting, std::memory_order_release); }

  // Hands what the mouse did since the last call to ImGui, on the thread that draws; `to_display` turns the window's pixels
  // into ImGui's. (The overlay's drawer would do it from the window's thread, in the middle of a frame.)
  void FeedMouse(ImGuiIO& io, float to_display);
  // Forgets what it did but for where it is: the menu comes onto the screen now. Any thread.
  void StartMouse();

  // For a test: a key pressed (and let go), as the window would deliver it. UI thread.
  void TapKey(rex::ui::KeyEvent& e, bool let_go);

 private:
  void OnKeyDown(rex::ui::KeyEvent& e) override;
  void OnKeyUp(rex::ui::KeyEvent& e) override;
  void OnMouseDown(rex::ui::MouseEvent& e) override;
  void OnMouseUp(rex::ui::MouseEvent& e) override;
  void OnMouseMove(rex::ui::MouseEvent& e) override;
  void OnMouseWheel(rex::ui::MouseEvent& e) override;
  void OnLostFocus(rex::ui::UISetupEvent& e) override;
  void OnClosing(rex::ui::UIEvent& e) override;
  void AddMouse(const rex::ui::MouseEvent& e, int button, bool down, float wheel);
  bool IsWindowKey(uint16_t vk) const;

  struct Step {
    double at = 0.0;
    double hold = 0.0;
    std::string name;       // as written, for the log
    uint16_t vk = 0;        // a key ...
    uint16_t buttons = 0;   // ... or pad buttons (XInput's bits) ...
    bool mouse = false;     // ... or a click at x, y
    int x = 0, y = 0;
    bool started = false, ended = false;
  };
  void ParseScript();
  void RunScript(RawInput& in);
  void SendMouse(bool down, int x, int y);

  struct MouseStep {
    float x = 0.0f, y = 0.0f;
    int button = -1;   // 0 left, 1 right; -1: moved, or the wheel
    bool down = false;
    float wheel = 0.0f;
  };

  static constexpr int kKeys = 256;
  rex::ui::Window* window_ = nullptr;
  const std::vector<std::string> window_binds_;
  std::atomic<bool> down_[kKeys] = {};      // held
  std::atomic<bool> pressed_[kKeys] = {};   // went down since the last Read
  std::atomic<bool> news_{false};
  std::atomic<bool> waiting_{false};        // SetWaitingForKey
  bool kept_[kKeys] = {};                   // pressed while it was set, still held (UI thread)
  std::atomic<uint32_t> mouse_{0};          // one bit a button
  std::atomic<uint32_t> mouse_pressed_{0};  // went down since the last Read
  uint32_t mouse_before_ = 0;               // mouse_ as the last Read saw it
  bool held_[kKeys] = {};                   // what the last Read saw
  std::mutex mouse_mutex_;
  std::vector<MouseStep> mouse_steps_;      // since the last FeedMouse
  MouseStep mouse_at_{-1.0f, -1.0f};        // where it was last seen
  std::vector<Step> script_;
};

}  // namespace pmenu::rexglue
