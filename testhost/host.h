// The test host's made-up game: its settings, its menu, a moving stand-in for the game picture, and the frame loop
// both the scripted mode and the window mode run.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "ports_menu/ports_menu.h"
#include "soft_raster.h"

namespace testhost {

struct Host {
  explicit Host(const std::string& ini_path);
  void build_menu();
  void make_icons();   // uploads the stand-in icons once, before any frame (never inside a draw)

  // one frame: input in, game tick, ImGui frame with the menu, draw data out
  void frame(const pmenu::RawInput& in, float dt, ImVec2 display, ImFont* const* fonts, int font_count);
  void draw_game_picture(ImVec2 display);

  pmenu::Model model;
  std::unique_ptr<pmenu::IniFile> store;
  std::unique_ptr<pmenu::Menu> menu;
  Texture icons;
  bool use_icons = true;
  bool pause_hook = false;        // give the menu the optional pause hook (set before build_menu)
  bool paused = false;
  bool quit = false;
  long long ticks = 0;            // the stand-in game's time
  int game_input_frames = 0;      // frames in which the game was handed input with something held
  double time = 0.0;
  std::map<std::string, std::string> applied;   // the last value each apply function ran with
  std::vector<std::string> log;
  std::string update_state = "unchecked";
};

}  // namespace testhost
