// The set-up window of a made-up game: the library's real pages (ports_menu/setup_pages.h) over stand-ins for everything a game would
// hand them. It reads, copies and downloads nothing; the install is a thread that counts, and the updater says what a script tells it.
#pragma once

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ports_menu/setup_pages.h"

namespace testhost {

// A text with paths in it, written as Windows has them, as the system it runs on has them: "D:\Games\game" is "/Games/game" elsewhere.
// (There a backslash is a letter like any other, and the whole of it would be the name of one file.)
std::string here(std::string text);

class SetupStand {
 public:
  explicit SetupStand(std::vector<std::string>& log);
  ~SetupStand();

  // What a script says; the words are in setup_window.cpp. Those about the game and its window count before the first picture, those
  // about the install and the updater at any time. False: no such word.
  bool say(const std::string& word);
  void draw(ImVec2 display, ImFont* font);
  pmenu::SetupHost& host() { return host_; }   // before the first picture, for what no word says; the stand-ins go over it
  pmenu::SetupPages* pages() { return pages_.get(); }   // null before the first picture

  std::string page() const;   // "setup", "working", "done", "updates", "damaged", or "finished"
  // Waits until the pages show `name`: the worker has ends of its own in real time. `frame` draws a picture. False: they never did.
  template <class Frame>
  bool wait_for(const std::string& name, const Frame& frame) {
    for (int i = 0; i < 400 && page() != name; ++i) {
      nap();
      frame();
    }
    return page() == name;
  }
  bool worker_gone() const;   // none of the installs that were begun still runs

  struct Item {
    std::string label;
    ImGuiID id;
    ImVec2 middle;
  };
  const std::string& focus() const { return focus_; }          // the label of what has the cursor
  const std::vector<Item>& items() const { return items_; }    // what can be pressed in the last picture, in order
  bool all_buttons_seen() const { return buttons_seen_; }      // every button of the foot was drawn whole
  const char* page_at() const;                                 // where its text is scrolled to: "whole", "top", "end" or "between"
  bool wants_quit = false;

  static constexpr const char* kTitle = "Stand-in Game (test host) v0.1";

 private:
  struct Work;
  void make_pages();
  void fill_host();
  static void nap();

  std::vector<std::string>& log_;
  pmenu::SetupHost host_;
  std::unique_ptr<pmenu::SetupPages> pages_;
  std::shared_ptr<Work> work_;
  std::string focus_;
  std::vector<Item> items_;
  bool buttons_seen_ = true;
  ImFont* font_ = nullptr;

  bool files_ = false, has_game_ = false, damaged_ = false, in_place_ = false, browser_ = true;
  std::string why_not_, chooser_;
  // the updater: what it will say
  bool cancelled_ = false, restart_fails_ = false, mixed_ = false, start_ = false, skipped_ = false, can_skip_ = true;
  std::string release_, outcome_;
  pmenu::SetupUpdateStep step_;
};

}  // namespace testhost
