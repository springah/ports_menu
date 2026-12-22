// The window's size on the running game (window_size.h).
#include "ports_menu_rexglue/window_size.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

#if !defined(__APPLE__)
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_video.h>
#endif

#include <rex/logging.h>

namespace pmenu::rexglue {
namespace {

uint64_t pack(uint32_t w, uint32_t h) { return uint64_t(w) << 32 | h; }
uint32_t width_of(uint64_t size) { return uint32_t(size >> 32); }
uint32_t height_of(uint64_t size) { return uint32_t(size); }
std::string text_of(uint32_t w, uint32_t h) { return std::to_string(w) + "x" + std::to_string(h); }

uint64_t parse(const std::string& size) {
  unsigned w = 0, h = 0;
  return std::sscanf(size.c_str(), "%ux%u", &w, &h) == 2 && w != 0 && h != 0 ? pack(w, h) : 0;
}

#if !defined(__APPLE__)
SDL_Window* the_window() {
  int count = 0;
  SDL_Window** const all = SDL_GetWindows(&count);
  SDL_Window* const window = all != nullptr && count > 0 ? all[0] : nullptr;
  SDL_free(all);
  return window;
}

// The setting is in the units the SDK opens the window in: a screen shown at 150 % makes it half as large again.
uint64_t in_pixels(SDL_Window* window, uint64_t size) {
  float scale = window != nullptr ? SDL_GetWindowDisplayScale(window) : 1.0f;
  if (!(scale > 0.0f)) scale = 1.0f;
  return pack(uint32_t(std::lround(float(width_of(size)) * scale)), uint32_t(std::lround(float(height_of(size)) * scale)));
}
#endif

}  // namespace

WindowSize::WindowSize(std::function<void(std::function<void()>)> later, const std::string& started_as)
    : later_(std::move(later)) {
#if !defined(__APPLE__)
  if (const uint64_t size = parse(started_as)) wanted_.store(in_pixels(the_window(), size));
#else
  (void)started_as;
#endif
}

void WindowSize::Set(const std::string& size) {
  const uint64_t asked = parse(size);
  if (asked == 0 || !kLive) return;
  waiting_.store(0);   // whatever was picked before it
  told_waiting_.store(false);
  later_([self = shared_from_this(), asked] { self->ApplyOnUiThread(width_of(asked), height_of(asked)); });
}

void WindowSize::Follow(uint32_t width, uint32_t height, bool fullscreen) {
  width_ = width;
  height_ = height;
  fullscreen_ = fullscreen;
  if (fullscreen) return;
  if (const uint64_t asked = waiting_.exchange(0))
    later_([self = shared_from_this(), asked] { self->ApplyOnUiThread(width_of(asked), height_of(asked)); });
}

std::string WindowSize::Help() const {
  if (fullscreen_) return "The size of the window when the game is not fullscreen.";
  std::string help = "The size of the window.";
  const uint64_t wanted = wanted_.load();
  if (width_ != 0 && height_ != 0 && wanted != 0 && pack(width_, height_) != wanted) {
    help += " It is " + text_of(width_, height_) + " now.";
  } else if (too_large_.load()) {
    help += " This one is larger than the screen.";
  }
  return help;
}

bool WindowSize::TakeShortfall(std::string& text) {
  const uint64_t got = shortfall_.exchange(0);
  if (got == 0) return false;
  text = "The screen has room for " + text_of(width_of(got), height_of(got)) + ".";
  return true;
}

void WindowSize::ApplyOnUiThread([[maybe_unused]] uint32_t width, [[maybe_unused]] uint32_t height) {
#if !defined(__APPLE__)
  SDL_Window* const window = the_window();
  if (window == nullptr) {
    REXLOG_WARN("window: {} cannot be set on the running game; it is for the next start", text_of(width, height));
    return;
  }
  const uint64_t size = in_pixels(window, pack(width, height));
  wanted_.store(size);
  if ((SDL_GetWindowFlags(window) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MINIMIZED)) != 0) {
    // Windows does not take a size for a fullscreen window, nor for one that is only a button of the taskbar. Follow brings
    // it again, picture after picture while the window is on its way back: said once.
    waiting_.store(pack(width, height));
    if (!told_waiting_.exchange(true))
      REXLOG_WARN("window: {} is kept for when the window is back (it is fullscreen or minimised)", text_of(width, height));
    return;
  }
  if ((SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) != 0) {
    SDL_RestoreWindow(window);
    SDL_SyncWindow(window);
  }
  int x = 0, y = 0, old_w = 0, old_h = 0;
  SDL_GetWindowPosition(window, &x, &y);
  SDL_GetWindowSize(window, &old_w, &old_h);
  if (pack(uint32_t(old_w), uint32_t(old_h)) == size) return;

  if (!SDL_SetWindowSize(window, int(width_of(size)), int(height_of(size))))
    REXLOG_WARN("window: {} was refused: {}", text_of(width_of(size), height_of(size)), SDL_GetError());
  SDL_SyncWindow(window);
  int w = 0, h = 0;
  SDL_GetWindowSize(window, &w, &h);

  // Its middle stays where it was, as long as the title bar can still be reached and nothing hangs over an edge that would
  // fit. (A Wayland desktop places windows itself and refuses; a Steam Deck's Gaming Mode may as well, that was not tried.)
  SDL_Rect usable{};
  if (const SDL_DisplayID display = SDL_GetDisplayForWindow(window);
      display != 0 && SDL_GetDisplayUsableBounds(display, &usable)) {
    int top = 0, left = 0, bottom = 0, right = 0;
    SDL_GetWindowBordersSize(window, &top, &left, &bottom, &right);   // zeros when not known
    const int min_x = usable.x + left, min_y = usable.y + top;
    const int max_x = usable.x + usable.w - right - w, max_y = usable.y + usable.h - bottom - h;
    SDL_SetWindowPosition(window, std::max(min_x, std::min(x + (old_w - w) / 2, max_x)),
                          std::max(min_y, std::min(y + (old_h - h) / 2, max_y)));
    SDL_SyncWindow(window);
    too_large_.store(w > usable.w || h > usable.h);
  }
  REXLOG_WARN("window: {} asked for, {} set (it was {})", text_of(width_of(size), height_of(size)),
              text_of(uint32_t(w), uint32_t(h)), text_of(uint32_t(old_w), uint32_t(old_h)));
  if (uint32_t(w) < width_of(size) || uint32_t(h) < height_of(size)) shortfall_.store(pack(uint32_t(w), uint32_t(h)));
#endif
}

}  // namespace pmenu::rexglue
