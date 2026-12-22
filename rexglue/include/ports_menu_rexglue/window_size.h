// A "Window size" setting that works on the running game's window.
//
// The window is SDL's and is resized on the UI thread, between two pictures; the game's renderer has to follow a resize, as
// when the window is dragged. A size picked while the game is fullscreen or minimised waits until the window comes back. A
// system may make the window smaller than asked: what it really became is said on the row.
//
// The SDK's window_width / window_height are left alone: the console's video mode is worked out from them when its own setting
// is at its default, so a change there while the game runs could reach the game.
//
// OverlayMenu (overlay_menu.h) has one and does all this for a setting with the id "window_size".
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace pmenu::rexglue {

class WindowSize : public std::enable_shared_from_this<WindowSize> {
 public:
  // False where the SDK's window is not SDL's (macOS): the setting is for the next start there.
#if defined(__APPLE__)
  static constexpr bool kLive = false;
#else
  static constexpr bool kLive = true;
#endif

  // `later` runs a function on the UI thread, not from inside the call. `started_as`: the size the window was made with
  // ("1920x1080"). UI thread.
  WindowSize(std::function<void(std::function<void()>)> later, const std::string& started_as);

  // The window gets this size ("1600x900"). Any thread.
  void Set(const std::string& size);

  // Every frame, on one thread. `width` x `height`: the window as the renderer has it.
  void Follow(uint32_t width, uint32_t height, bool fullscreen);
  // The help of the row, with the real size where that is not the one asked for.
  std::string Help() const;
  // Once after a change that could not be made in full: the sentence that says so.
  bool TakeShortfall(std::string& text);

 private:
  void ApplyOnUiThread(uint32_t width, uint32_t height);

  std::function<void(std::function<void()>)> later_;
  std::atomic<uint64_t> wanted_{0};      // the size asked for, in the window's own pixels (width << 32 | height)
  std::atomic<uint64_t> waiting_{0};     // picked while fullscreen or minimised, as it was asked for
  std::atomic<bool> told_waiting_{false};   // ... and the log says so
  std::atomic<uint64_t> shortfall_{0};   // what the window became instead of what was asked for
  std::atomic<bool> too_large_{false};   // what was set last does not fit on the screen
  uint32_t width_ = 0, height_ = 0;      // Follow's
  bool fullscreen_ = false;
};

}  // namespace pmenu::rexglue
