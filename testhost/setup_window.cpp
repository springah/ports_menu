#include "setup_window.h"

#include <cstdio>

#include "imgui_internal.h"   // the raw state of a key, and whether an item was drawn whole

namespace testhost {

using namespace pmenu;

namespace {
const char* const kLongPath = "D:\\Games\\Stand-in Collection\\a folder with a long name\\another folder under it\\unpacked\\stand-in game";

// ImGui's own navigation takes Escape and B for "cancel", and IsKeyPressed then says no to everyone else.
bool raw_down(ImGuiKey key) { return ImGui::GetIO().KeysData[key - ImGuiKey_NamedKey_BEGIN].Down; }
}  // namespace

void SetupPages::add_long_names() {
  long_names_ = {"files\\  (694 file(s), 1.2 GB)", std::string(kLongPath) + "  (folder)", "D:\\Downloads\\0123456789ABCDEF  (1.2 GB)"};
  for (int i = 1; i <= 24; ++i) steps_.push_back("Copied data\\level" + std::to_string(i) + ".bin");
}

bool SetupPages::say(const std::string& word) {
  if (word == "find") go_to(Page::Find);
  else if (word == "working") go_to(Page::Working);
  else if (word == "done") go_to(Page::Done);
  else if (word == "updates") go_to(Page::Updates);
  else if (word == "files") sources_ = long_names_, in_place_ = true, focus_pending_ = true;
  else if (word == "long-path") std::snprintf(path_, sizeof path_, "%s", kLongPath);
  else if (word == "busy") busy_ = true;   // as while a file is being picked
  else if (word == "old-saves") old_saves_ = true;
  else if (word == "launcher") by_launcher_ = true;
  else if (word == "every-tone") every_tone_ = true;
  else if (word == "status-warn") status_ = std::string("Not found: ") + kLongPath, status_tone_ = Tone::Marker;
  else if (word == "status-bad") status_ = "That file is damaged: it ends too early.", status_tone_ = Tone::Bad;
  else if (word == "status-good") status_ = "That is the whole game.", status_tone_ = Tone::Good;
  else if (word == "failed") failed_ = true;
  else if (word == "newer") newer_ = true, focus_pending_ = true;
  else if (word == "download") downloading_ = true, focus_pending_ = true;
  else if (word == "update-failed") downloading_ = false, update_failed_ = true;
  else return false;
  return true;
}

void SetupPages::go_to(Page page) {
  page_ = page;
  focus_pending_ = true;
}

void SetupPages::after_release(std::function<void()> action) {
  if (!after_release_) after_release_ = std::move(action);
}

void SetupPages::note_item(const char* label, bool in_foot) {
  if (ImGui::IsItemFocused()) focus_ = label;
  const ImGuiWindow* const w = ImGui::GetCurrentWindow();
  if (in_foot && !w->ClipRect.Contains(ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()))) buttons_seen_ = false;
}

bool SetupPages::button(const char* label) {
  const bool hit = setup_button(label);
  note_item(label, foot_);
  if (hit) log_.push_back(std::string("setup: ") + label);
  return hit;
}

void SetupPages::draw(ImVec2 display, ImFont* font) {
  const bool back = raw_down(ImGuiKey_GamepadFaceRight) || raw_down(ImGuiKey_Escape);
  back_pressed_ = back && !back_was_down_ && !ImGui::IsAnyItemActive();
  back_was_down_ = back;
  if (after_release_ && !raw_down(ImGuiKey_GamepadFaceDown) && !raw_down(ImGuiKey_Enter) && !raw_down(ImGuiKey_Space) && !back) {
    const auto action = std::move(after_release_);
    after_release_ = nullptr;
    action();
  }
  focus_.clear();
  buttons_seen_ = true;
  foot_ = false;

  SetupLook look;
  look.display = display;
  look.font = font;
  look.page = (int)page_;
  look.take_focus = focus_pending_;
  SetupWindow window("Stand-in Game (test host) v0.1##setup", look);
  scroll_ = ImGui::GetScrollY();
  scroll_max_ = ImGui::GetScrollMaxY();
  switch (page_) {
    case Page::Find: draw_find(); break;
    case Page::Working: draw_working(); break;
    case Page::Done: draw_done(); break;
    case Page::Updates: draw_updates(); break;
  }
}

void SetupPages::draw_find() {
  setup_text("This program runs from your own copy of the stand-in game. Put it in the files folder (D:\\Games\\Stand-in\\files), or add it "
             "here: the package as it came (a file with a long name of figures and letters), a folder it was unpacked to, or a zip file "
             "holding either. Files are recognised by what they hold, not by name.");
  if (old_saves_) {
    ImGui::Spacing();
    setup_text("Your earlier saves are still in C:\\Users\\Player\\Documents\\stand-in, and this start uses D:\\Games\\Stand-in\\saves: to "
               "go on with them, quit, copy what is in the first folder into the second, and start again.",
               Tone::Marker);
  }
  ImGui::Spacing();
  ImGui::BeginDisabled(busy_);
  if (sources_.empty()) setup_focus(focus_pending_);
  button("Browse for a file...");
  ImGui::SameLine();
  button("Browse for a folder...");
  ImGui::SameLine();
  setup_text("or drop a file on this window", Tone::Dim);
  ImGui::TextUnformatted("Or type a path:");
  ImGui::SetNextItemWidth(-setup_button_width("Add") - ImGui::GetStyle().ItemSpacing.x);
  const bool entered = setup_input("##path", path_, sizeof path_, ImGuiInputTextFlags_EnterReturnsTrue);
  note_item("the path", false);
  ImGui::SameLine();
  if ((button("Add") || entered) && path_[0]) {
    sources_.push_back(path_);
    path_[0] = 0;
  }
  ImGui::EndDisabled();
  ImGui::Spacing();

  ImGui::TextUnformatted(sources_.empty() ? "Nothing to read yet." : "Will be read:");
  const std::string only_read = "Your files are only read, never changed or moved.";
  const std::string which_way =
      in_place_ ? "Install copies the game (about 1.2 GB) into game and plays from there. Play from where it is copies nothing and plays from " +
                      std::string(kLongPath) + ", which must stay where it is."
                : "";
  const float below = setup_text_height(only_read) + setup_text_height(which_way);
  if (ImGui::BeginChild("##sources", ImVec2(0, setup_list_height(below)), ImGuiChildFlags_Borders)) {
    int remove = -1;
    for (int i = 0; i < (int)sources_.size(); ++i) {
      ImGui::PushID(i);
      if (setup_list_row(sources_[i], i > 0 ? "Remove" : nullptr)) remove = i;
      if (i > 0) note_item("Remove", false);
      ImGui::PopID();
    }
    if (remove >= 0) sources_.erase(sources_.begin() + remove);
  }
  ImGui::EndChild();
  note_item("the list", false);
  setup_text(only_read, Tone::Dim);
  setup_text(which_way, Tone::Dim);

  setup_foot();
  foot_ = true;
  setup_text(status_, status_tone_);
  if (every_tone_) {
    setup_text("A line that is only said.");
    setup_text("A line that went well.", Tone::Good);
    setup_text("A line to look at twice.", Tone::Marker);
    setup_text("A line that says what went wrong.", Tone::Bad);
  }
  ImGui::BeginDisabled(sources_.empty());
  if (!sources_.empty()) setup_focus(focus_pending_);
  if (button("Play")) after_release([this] { go_to(Page::Working); });
  if (in_place_) {
    ImGui::SameLine();
    if (button("Play from where it is")) after_release([this] { go_to(Page::Done); });
  }
  ImGui::EndDisabled();
  ImGui::SameLine();
  if (!by_launcher_) {
    if (button("Check for updates")) after_release([this] { go_to(Page::Updates); });
    ImGui::SameLine();
  }
  if (button("Quit")) wants_quit = true;
  if (by_launcher_) {
    ImGui::SameLine();
    setup_text("The launcher started the game and updates it (it said so in the variable STAND_IN_LAUNCHER, which is set).", Tone::Dim);
  }
}

void SetupPages::draw_working() {
  ImGui::TextUnformatted("Installing your game files...");
  ImGui::Spacing();
  if (ImGui::BeginChild("##log", ImVec2(0, setup_list_height(0)), ImGuiChildFlags_Borders)) {
    for (const auto& step : steps_) ImGui::TextWrapped("%s", step.c_str());
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - ImGui::GetTextLineHeight() * 2.0f) ImGui::SetScrollHereY(1.0f);
  }
  ImGui::EndChild();
  setup_foot();
  foot_ = true;
  setup_line("data\\level25.bin", Tone::Dim);
  char label[32];
  std::snprintf(label, sizeof label, "%.0f%%", fraction_ * 100.0f);
  setup_progress(fraction_, label);
  setup_focus(focus_pending_);
  if (button("Cancel") || back_pressed()) after_release([this] { go_to(Page::Find); });
}

void SetupPages::draw_done() {
  if (failed_) setup_text("The game was not installed: this is another version than the one this program is made for.", Tone::Bad);
  else setup_text("Ready to play. The game was copied into D:\\Games\\Stand-in\\game.", Tone::Good);
  ImGui::Spacing();
  if (ImGui::BeginChild("##summary", ImVec2(0, setup_list_height(0)), ImGuiChildFlags_Borders)) {
    setup_text("Read files\\ (694 file(s), 1.2 GB).");
    setup_text("Found the game's program, and it is the right version.", Tone::Good);
    setup_text("2 files were not needed and stay where they are.", Tone::Marker);
    if (failed_) setup_text("D:\\Downloads\\0123456789ABCDEF is damaged: it ends too early.", Tone::Bad);
    ImGui::BulletText("%s", "The game before this one is kept in game.before.");
  }
  ImGui::EndChild();
  setup_foot();
  foot_ = true;
  setup_focus(focus_pending_);
  if (!failed_) {
    if (button("Play")) wants_quit = true;
    ImGui::SameLine();
  }
  if (button("Add more files")) go_to(Page::Find);
  ImGui::SameLine();
  if (button("Quit")) wants_quit = true;
}

void SetupPages::draw_updates() {
  setup_heading("Updates");
  if (downloading_) {
    ImGui::TextUnformatted("Downloading v0.2...");
    char label[64];
    std::snprintf(label, sizeof label, "%.1f of 38.7 MB", fraction_ * 38.7f);
    setup_progress(fraction_, label);
    setup_foot();
    foot_ = true;
    setup_focus(focus_pending_);
    if (button("Cancel") || back_pressed()) {
      downloading_ = false;
      focus_pending_ = true;
    }
    return;
  }
  if (update_failed_) {   // the state a page forgets: buttons, and setup_focus is not called for any of them
    setup_text("The download was broken off. Nothing was changed.", Tone::Bad);
    setup_foot();
    foot_ = true;
    if (button("Back") || back_pressed()) after_release([this] { go_to(Page::Find); });
    ImGui::SameLine();
    button("Play");
    return;
  }
  if (newer_) {
    setup_text("Version 0.2 is out; this is 0.1.", Tone::Good);
    ImGui::Spacing();
    setup_text("Download and install replaces standin.exe and the files that came with it. Your game files, saved games and settings are not "
               "touched.");
  } else {
    ImGui::TextUnformatted("Asking for the newest release...");
    setup_progress(-1.0f, "checking...");
  }
  setup_foot();
  foot_ = true;
  if (newer_) {
    if (button("Download and install")) after_release([this] { say("download"); });
    ImGui::SameLine();
    button("Open the release page");
    ImGui::SameLine();
  }
  setup_focus(focus_pending_);   // never on what replaces files
  if (button("Back") || back_pressed()) after_release([this] { go_to(Page::Find); });
}

}  // namespace testhost
