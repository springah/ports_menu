// A made-up set-up window, as a game shows one before it starts: plain ImGui pages in the library's look (ports_menu/setup_look.h).
// It finds, copies and downloads nothing: its buttons change what is shown or write a line into the log.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ports_menu/setup_look.h"

namespace testhost {

class SetupPages {
 public:
  enum class Page { Find, Working, Done, Updates };

  explicit SetupPages(std::vector<std::string>& log) : log_(log) { add_long_names(); }

  // What a script says: a page ("find", "working", "done", "updates"), or what is on it. False: no such word.
  bool say(const std::string& word);
  void draw(ImVec2 display, ImFont* font);
  const std::string& focus() const { return focus_; }     // the label of what has the cursor
  bool all_buttons_seen() const { return buttons_seen_; }   // every button of the foot was drawn whole
  const char* page_at() const { return scroll_max_ <= 0.0f ? "whole" : scroll_ <= 0.0f ? "top" : scroll_ >= scroll_max_ ? "end" : "between"; }
  bool wants_quit = false;

 private:
  void draw_find();
  void draw_working();
  void draw_done();
  void draw_updates();
  void go_to(Page page);
  bool button(const char* label);
  void note_item(const char* label, bool in_foot);
  bool back_pressed() const { return !after_release_ && back_pressed_; }
  void after_release(std::function<void()> action);
  void add_long_names();

  std::vector<std::string>& log_;
  Page page_ = Page::Find;
  bool focus_pending_ = true;
  std::string focus_;
  bool buttons_seen_ = true, foot_ = false;
  std::function<void()> after_release_;
  bool back_pressed_ = false, back_was_down_ = false;

  std::vector<std::string> sources_, long_names_, steps_;
  std::string status_;
  pmenu::Tone status_tone_ = pmenu::Tone::Marker;
  bool every_tone_ = false, in_place_ = false, old_saves_ = false, by_launcher_ = false, busy_ = false;
  char path_[256] = {};
  float fraction_ = 0.42f, scroll_ = 0.0f, scroll_max_ = 0.0f;
  bool newer_ = false, downloading_ = false, failed_ = false, update_failed_ = false;
};

}  // namespace testhost
