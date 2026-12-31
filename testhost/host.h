// The test host's made-up game: its settings, its menu, a moving stand-in for the game picture, and the frame loop
// both the scripted mode and the window mode run.
#pragma once

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "ports_menu/ports_menu.h"
#include "setup_window.h"
#include "soft_raster.h"

namespace testhost {

// The fonts of the host's pictures: the library's own (pmenu::add_fonts), or the TrueType file `path` names, baked the same way,
// to see the menu with another font.
std::vector<ImFont*> host_fonts(ImFontAtlas& atlas, const std::string& path);

pmenu::NoticeAt notice_place(const std::string& word);   // "top" (and anything else), "bottom", "top_left" ... "bottom_right"

struct Host {
  explicit Host(const std::string& ini_path);
  void build_menu();
  void make_icons();   // uploads the stand-in icons once, before any frame (never inside a draw)

  // one frame: input in, game tick, ImGui frame with the menu, draw data out
  void frame(const pmenu::RawInput& in, float dt, ImVec2 display, ImFont* const* fonts, int font_count);
  void setup_frame(const pmenu::RawInput& in, float dt, ImVec2 display, ImFont* font);   // the same while the set-up window is up
  void draw_game_picture(ImVec2 display);
  // the capture rows' stand-in "device": any pad button, B only when asked
  pmenu::Capture detect_pad_button(bool b_too = false);

  pmenu::Model model;
  std::unique_ptr<pmenu::IniFile> store;
  std::unique_ptr<pmenu::Menu> menu;
  std::unique_ptr<SetupPages> setup;   // the made-up set-up window; there is no game and no menu while it is there
  Texture icons;
  bool use_icons = true;
  bool pause_hook = false;        // give the menu the optional pause hook (set before build_menu)
  bool use_extras = false;        // one more entry, "Extra" (set before build_menu); the window mode has it
  bool light_theme = false;       // a host with colours of its own (set before build_menu)
  bool same_rows = false;         // the same rows for every text size (set before build_menu)
  pmenu::TextSize text_size = pmenu::TextSize::Normal;
  bool device_gone = false;      // "Use the device" has been off: back on only at the next start
  bool test_runs = false;         // the made-up thing that must not go on once its page is left
  bool paused = false;
  bool quit = false;
  long long ticks = 0;            // the stand-in game's time
  int game_input_frames = 0;      // frames in which the game was handed input with something held
  double time = 0.0;
  std::map<std::string, std::string> applied;   // the last value each apply function ran with
  std::vector<std::string> log;
  std::string update_state = "unchecked";
  float download = -1.0f;         // the made-up download: 0 to 1 while it runs (ten seconds), else below 0
  bool list_key_down = false;     // the second key (F7) opens the menu on Achievements
  bool earn_key_down = false;     // F8 earns the next award, also while the list is on the screen
  std::set<int> earned;           // which awards are unlocked, by number from 0
  uint64_t awards_version = 0;
  void earn_next();
  // the stand-in device: what is held this frame, what was held when the wait began, and when that was
  std::vector<std::string> pad_held, pad_held_at_begin;
  double detect_since = 0.0;
};

}  // namespace testhost
