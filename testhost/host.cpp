#include "host.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "ports_menu/fonts.h"

namespace testhost {

using namespace pmenu;

namespace {
Choice C(const char* v, const char* l = "") { return Choice{v, l}; }

std::vector<std::string> held_buttons(const RawInput& in) {
  std::vector<std::string> out;
  for (const Pad& p : in.pads) {
    if (!p.connected) continue;
    const struct { bool down; const char* name; } all[] = {
        {p.a, "A"},   {p.b, "B"},         {p.x, "X"},        {p.y, "Y"},       {p.lb, "LB"}, {p.rb, "RB"},     {p.start, "Start"}, {p.back, "Back"},
        {p.l3, "L3"}, {p.r3, "R3"},       {p.up, "Up"},     {p.down, "Down"}, {p.left, "Left"}, {p.right, "Right"},
    };
    for (const auto& b : all)
      if (b.down) out.push_back(b.name);
  }
  return out;
}

constexpr int kAwards = 24;
int award_points(int i) { return 10 + (i % 4) * 10; }
std::string award_title(int i) { return "Stand-in award " + std::to_string(i + 1); }
}  // namespace

std::vector<ImFont*> host_fonts(ImFontAtlas& atlas, const std::string& path) {
  std::vector<ImFont*> fonts = add_fonts(atlas);
  if (path.empty()) return fonts;
  for (ImFont*& f : fonts) {
    ImFontConfig config;
    config.OversampleH = 2;
    config.OversampleV = 1;
    if (ImFont* other = atlas.AddFontFromFileTTF(path.c_str(), f->LegacySize, &config)) f = other;
  }
  return fonts;
}

NoticeAt notice_place(const std::string& v) {
  return v == "top_left"       ? NoticeAt::TopLeft
         : v == "top_right"    ? NoticeAt::TopRight
         : v == "bottom_left"  ? NoticeAt::BottomLeft
         : v == "bottom_right" ? NoticeAt::BottomRight
         : v == "bottom"       ? NoticeAt::BottomCentre
                               : NoticeAt::TopCentre;
}

Host::Host(const std::string& ini_path) {
  auto add = [&](Setting s) {
    const std::string id = s.id;
    if (!s.apply) s.apply = [this, id](const std::string& v) { applied[id] = v; };
    model.add(std::move(s));
  };
  // Display
  add({"window_size", "Window size", "The window's size.", Kind::Choice, "1280x720",
       {C("1280x720"), C("1280x800"), C("1600x900"), C("1920x1080"), C("2560x1440")}, 0, 0, 1, "", When::Now, "display", "window_size", nullptr});
  add({"fullscreen", "Fullscreen", "", Kind::Toggle, "false", {}, 0, 0, 1, "", When::Now, "display", "fullscreen", nullptr});
  add({"vsync", "V-Sync", "Auto: no tearing and no waiting where the display allows it.", Kind::Choice, "auto",
       {C("auto", "Auto (no tearing, no waiting)"), C("on", "On"), C("off", "Off (may tear)")}, 0, 0, 1, "", When::Now, "display", "vsync", nullptr});
  {
    Setting s{"frame_rate", "Frame rate", "Another rate can be typed into the settings file, from 20 to 1000.", Kind::Choice, "60",
              {C("30"), C("60"), C("120"), C("display", "Match the display")}, 0, 0, 1, "", When::Now, "display", "frame_rate", nullptr};
    s.keep_unlisted = true;
    s.accept_unlisted = [](const std::string& v) {
      return v.find_first_not_of("0123456789") == std::string::npos && std::atoi(v.c_str()) >= 20 && std::atoi(v.c_str()) <= 1000;
    };
    s.unlisted_label = [](const std::string& v) { return v + " (from the file)"; };
    add(std::move(s));
  }
  add({"brightness", "Brightness", "Changes the picture behind this menu at once.", Kind::Slider, "100", {}, 50, 150, 5, " %", When::Now,
       "display", "brightness", nullptr});
  add({"renderer", "Renderer", "The graphics interface. Read once, when the game starts.", Kind::Choice, "vulkan",
       {C("vulkan", "Vulkan"), C("d3d12", "Direct3D 12")}, 0, 0, 1, "", When::NextStart, "display", "renderer", nullptr});
  // Sound
  add({"volume", "Volume", "", Kind::Slider, "80", {}, 0, 100, 5, " %", When::Now, "sound", "volume", nullptr});
  add({"music_volume", "Music", "", Kind::Slider, "80", {}, 0, 100, 5, " %", When::Now, "sound", "music_volume", nullptr});
  add({"mute", "Mute", "", Kind::Toggle, "false", {}, 0, 0, 1, "", When::Now, "sound", "mute", nullptr});
  // Controls
  add({"keyboard_pad", "Keyboard plays as pad 1", "", Kind::Toggle, "true", {}, 0, 0, 1, "", When::Now, "input", "keyboard", nullptr});
  add({"stick_dead_zone", "Stick dead zone", "How far the stick moves before anything happens.", Kind::Slider, "9", {}, 0, 30, 1, " %",
       When::Now, "input", "stick_dead_zone", nullptr});
  add({"stick_response", "Stick response", "", Kind::Choice, "linear", {C("linear", "Linear"), C("curve", "Curved"), C("game", "As the game")},
       0, 0, 1, "", When::Now, "input", "stick_response", nullptr});
  {   // what the capture row found: a free-text setting without a row of its own, so Undo, saving and defaults cover it
    Setting s{"action_button", "Action button", "", Kind::Choice, "auto", {C("auto", "Automatic")}, 0, 0, 1, "", When::Now, "input",
              "action_button", nullptr};
    s.keep_unlisted = true;
    s.unlisted_label = [](const std::string& v) { return "Pad button " + v; };
    add(std::move(s));
  }
  static const char* const kBinds[][3] = {
      {"key_a", "A button", "Space"},       {"key_b", "B button", "LeftShift"},  {"key_x", "X button", "R"},
      {"key_y", "Y button", "E"},           {"key_lt", "Left trigger", "S"},     {"key_rt", "Right trigger", "W"},
      {"key_lb", "Left shoulder", "Q"},     {"key_rb", "Right shoulder", "F"},   {"key_up", "Up", "UpArrow"},
      {"key_down", "Down", "DownArrow"},    {"key_left", "Left", "LeftArrow"},   {"key_right", "Right", "RightArrow"},
      {"key_start", "Start", "Enter"},      {"key_back", "Back", "Backspace"},   {"key_l3", "Left stick press", "C"},
      {"key_r3", "Right stick press", "V"},
  };
  for (auto& b : kBinds) {
    Setting s{b[0], b[1], "", Kind::KeyBind, b[2], {}, 0, 0, 1, "", When::Now, "keys", b[0], nullptr};
    // the triggers count while driving, up and down in the game's own menus: those may share a key
    if (s.id == "key_lt" || s.id == "key_rt") s.key_scope = "driving";
    if (s.id == "key_up" || s.id == "key_down") s.key_scope = "menus";
    add(std::move(s));
  }
  // the host's second key (Host::frame): no row and not stored, only so that no row can take it
  add({"list_key", "Achievements", "", Kind::KeyBind, "F7", {}, 0, 0, 1, "", When::Now, "", "", nullptr});
  // Debug
  add({"log_level", "Log detail", "", Kind::Choice, "info", {C("error", "Errors"), C("warn", "Warnings"), C("info", "Normal"), C("debug", "Everything")},
       0, 0, 1, "", When::Now, "debug", "log_level", nullptr});
  add({"show_frame_times", "Frame times on screen", "", Kind::Toggle, "false", {}, 0, 0, 1, "", When::Now, "debug", "frame_times", nullptr});
  add({"audio_buffer", "Audio buffer",
       "Larger is steadier, smaller answers sooner. A help this long shows how the room under the rows fits the longest one "
       "of the page: the rows above it stay where they are when the cursor comes to this row and leaves it again, and the "
       "note about the next start keeps a line of its own below.",
       Kind::Choice, "512", {C("256"), C("512"), C("1024"), C("2048")}, 0, 0, 1, "", When::NextStart, "debug", "audio_buffer", nullptr});
  add({"notice_position", "Notices appear", "Changing it shows one there.", Kind::Choice, "top",
       {C("top", "At the top"), C("top_left", "Top left"), C("top_right", "Top right"), C("bottom_left", "Bottom left"),
        C("bottom_right", "Bottom right")},
       0, 0, 1, "", When::Now, "debug", "notice_position", [this](const std::string& v) {
         applied["notice_position"] = v;
         menu->notice_at = notice_place(v);
         menu->notice("Notices appear here", model.shown("notice_position"));
       }});
  add({"skip_opening", "Skip the opening", "Kept at the top of the settings file, before any section.", Kind::Toggle, "false", {}, 0, 0, 1, "",
       When::Now, "", "skip_opening", nullptr});
  // The Extra entry (`use_extras`); not stored
  {
    Setting s{"device", "Use the device", "Off acts at once. On waits for the next start once it has been off.", Kind::Toggle, "true", {}, 0, 0,
              1, "", When::Now, "", "", [this](const std::string& v) {
                applied["device"] = v;
                device_gone |= v == "false";
              }};
    s.waits = [this](const std::string& v) { return v == "true" && device_gone; };
    add(std::move(s));
  }
  {
    Setting s{"canvas", "Canvas size", "Taken over once it has stood still for half a second.", Kind::Choice, "medium",
              {C("small", "Small"), C("medium", "Medium"), C("large", "Large"), C("huge", "Huge")}, 0, 0, 1, "", When::Now, "", "", nullptr};
    s.settle = 0.5f;
    s.apply = [this](const std::string& v) {
      applied["canvas"] = v;
      log.push_back("canvas is now " + v);
    };
    add(std::move(s));
  }
  // Updates
  add({"check_updates", "Check for a newer version at start", "", Kind::Toggle, "true", {}, 0, 0, 1, "", When::Now, "updates",
       "check_at_start", nullptr});

  for (int i = 0; i < 21; i += 3) earned.insert(i);

  store = std::make_unique<IniFile>(ini_path);
  model.load(*store);
}

void Host::earn_next() {
  for (int i = 0; i < kAwards; ++i)
    if (earned.insert(i).second) {
      ++awards_version;
      menu->notice("Award unlocked", award_title(i));
      return;
    }
}

void Host::make_icons() {
  // 8 x 8 cells of 32 px, each a coloured square with a darker frame: made once, before the first frame
  const int cell = 32, cells = 8;
  icons.w = icons.h = cell * cells;
  icons.rgba.assign((size_t)icons.w * icons.h, 0);
  for (int i = 0; i < cells * cells; ++i) {
    const int cx = (i % cells) * cell, cy = (i / cells) * cell;
    const uint32_t r = 60 + (i * 53) % 190, g = 60 + (i * 97) % 190, b = 60 + (i * 31) % 190;
    for (int y = 0; y < cell; ++y)
      for (int x = 0; x < cell; ++x) {
        const bool edge = x < 3 || y < 3 || x >= cell - 3 || y >= cell - 3;
        const bool mark = std::abs(x - y) < 3 || std::abs(x + y - cell) < 3;
        const float k = edge ? 0.5f : mark ? 1.25f : 1.0f;
        auto c = [&](uint32_t v) { return (uint32_t)std::min(255.0f, v * k); };
        icons.rgba[(size_t)(cy + y) * icons.w + cx + x] = 0xFF000000u | c(b) << 16 | c(g) << 8 | c(r);
      }
  }
}

Capture Host::detect_pad_button(bool b_too) {
  Capture c;
  c.b_is_answer = b_too;
  c.begin = [this] {
    log.push_back("device: looking");
    pad_held_at_begin = pad_held;
    detect_since = time;
  };
  c.poll = [this, b_too] {
    for (const auto& b : pad_held) {
      if (b == "B" && !b_too) continue;
      if (std::find(pad_held_at_begin.begin(), pad_held_at_begin.end(), b) != pad_held_at_begin.end()) continue;
      model.set("action_button", b);
      return Capture::Poll::Done;
    }
    pad_held_at_begin = pad_held;   // one let go can be pressed again
    return time - detect_since > 10.0 ? Capture::Poll::GaveUp : Capture::Poll::Waiting;
  };
  c.cancel = [this] { log.push_back("device: stopped looking"); };
  c.clear = [this] { model.reset("action_button"); };
  c.clear_word = "automatic";
  c.prompt = b_too ? "Press a pad button (Esc cancels)" : "Press a pad button (B or Esc cancels)";
  return c;
}

void Host::build_menu() {
  Hooks hooks;
  if (pause_hook)   // optional; by default the stand-in game runs on behind the menu, as the real hosts do
    hooks.set_paused = [this](bool p) {
      paused = p;
      log.push_back(p ? "game paused" : "game resumed");
    };
  hooks.quit = [this] { quit = true; };
  hooks.log = [this](const std::string& l) { log.push_back(l); };
  hooks.closed = [this] { log.push_back("host told: menu gone"); };
  hooks.notice_shown = [this](const std::string& title, const std::string& body) {
    log.push_back("host told: on screen: " + (title.empty() ? body : title));
  };
  Theme theme;
  if (light_theme) {
    theme.window_bg = ImVec4(0.93f, 0.93f, 0.92f, 0.97f);
    theme.title_bg = theme.frame_bg = ImVec4(0.74f, 0.80f, 0.88f, 1.0f);
    theme.selected_bg = ImVec4(0.74f, 0.80f, 0.88f, 1.0f);   // the same as the frames: only outlines can show those
    theme.text = ImVec4(0.08f, 0.08f, 0.10f, 1.0f);
  }
  if (same_rows) theme.small_rows = theme.tiny_rows = 1.0f;
  menu = std::make_unique<Menu>(model, store.get(), hooks, theme);
  menu->notice_at = notice_place(model.get("notice_position"));
  menu->footer_text = "test host 0.1";

  menu->add_category("Display", [this] {
    return std::vector<Row>{
        Row::setting("window_size"), Row::setting("fullscreen"), Row::setting("vsync"), Row::setting("frame_rate"),
        Row::setting("brightness"), Row::setting("renderer"),
        Row::action("Fullscreen now", "Switch (F11)", [this] { model.set("fullscreen", model.get_bool("fullscreen") ? "false" : "true"); }),
    };
  });
  menu->add_category("Sound", [] {
    return std::vector<Row>{Row::setting("volume"), Row::setting("music_volume"), Row::setting("mute")};
  });
  menu->add_category("Controls", [this] {
    std::vector<Row> rows{Row::setting("keyboard_pad"), Row::setting("stick_dead_zone"), Row::setting("stick_response")};
    rows.push_back(Row::open_page("Keyboard keys", [this] {
      return std::make_unique<RowsPage>("Keyboard keys", [this] {
        std::vector<Row> r;
        std::vector<std::string> ids;
        for (auto& s : model.settings())
          if (s->kind == Kind::KeyBind && !s->key.empty()) ids.push_back(s->id);
        for (const auto& id : ids) r.push_back(Row::setting(id));
        r.push_back(Row::action("All keys", "Default keys", [this, ids] {
          menu->status(model.reset_some(ids) ? "The keys are back to their defaults." : "The keys are at their defaults already.", false);
        }));
        return r;
      });
    }));
    rows.push_back(Row::capturing("Action button", [this] { return model.shown("action_button"); }, detect_pad_button()));
    rows.back().help = "Set by pressing it. The stand-in device is any pad button but B; it stops looking after 10 seconds.";
    return rows;
  });
  menu->add_page(
      "Achievements",
      std::make_unique<ListPage>(
          "Achievements",
          [this] {
            int points = 0, all = 0;
            for (int i = 0; i < kAwards; ++i) all += award_points(i);
            for (int i : earned) points += award_points(i);
            return std::to_string(earned.size()) + " of " + std::to_string(kAwards) + " unlocked    " + std::to_string(points) + " of " +
                   std::to_string(all) + " points";
          },
          [this] {
            std::vector<ListItem> items;
            for (int i = 0; i < kAwards; ++i) {
              ListItem it;
              const std::string no = std::to_string(i + 1);
              it.title = award_title(i);
              it.detail = "What award " + no + " asks for, in a sentence or two, as a game's list would say it.";
              if (i % 3 == 1) {   // some have a title and a description in a second language
                it.second = "(Ersatzpreis Nummer " + no + ")";
                it.detail += "\n(Was Preis " + no + " verlangt, in einem Satz oder in zwei, so wie es die Liste eines Spiels sagt.)";
              }
              it.right = std::to_string(award_points(i)) + " G";
              it.done = earned.count(i) != 0;
              if (use_icons) {
                it.icon.texture = (ImTextureID)(uintptr_t)&icons;
                const float u = (i % 8) / 8.0f, v = (i / 8) / 8.0f;
                it.icon.uv0 = ImVec2(u, v);
                it.icon.uv1 = ImVec2(u + 1.0f / 8.0f, v + 1.0f / 8.0f);
              }
              items.push_back(it);
            }
            return items;
          },
          [this] { return awards_version; }));
  menu->add_page(
      "Updates",
      std::make_unique<RowsPage>("Updates",
                                 [this] {
                                   std::vector<Row> r;
                                   r.push_back(Row::text("This version", [] { return std::string("0.1.0"); }));
                                   r.push_back(Row::text("Newest version", [this] {
                                     return update_state == "newer" ? std::string("0.2.0 (newer than this one)")
                                                                    : update_state == "current" ? std::string("0.1.0 (up to date)")
                                                                                                : std::string("not checked yet");
                                   }, update_state == "newer" ? Tone::Marker : Tone::Normal));
                                   r.push_back(Row::action("Look now", "Check now", [this] {
                                     update_state = "newer";
                                     menu->notice("Update available", "Version 0.2.0 can be installed from the Updates page.");
                                   }));
                                   Row install = Row::open_page("Install", [this] {
                                     return std::make_unique<AskPage>(
                                         "Install version 0.2.0?",
                                         "The made-up download takes ten seconds and the game runs on meanwhile.\n\n"
                                         "Your settings stay as they are. The new version runs from the next start.",
                                         std::vector<AskButton>{
                                             {"Not now", nullptr},
                                             {"Download and install", [this] { download = 0.0f; }},
                                             {"Skip this version", [this] {
                                                update_state = "unchecked";
                                                menu->status("Version 0.2.0 is skipped.", false);
                                              }}});
                                   });
                                   install.value = [] { return std::string("Download and install"); };
                                   install.enabled = [this] { return update_state == "newer" && download < 0.0f; };
                                   r.push_back(install);
                                   if (download >= 0.0f)
                                     r.push_back(Row::progress("Download", [this] { return download; }, [this] {
                                       char b[48];
                                       std::snprintf(b, sizeof b, "%.1f of 38.7 MB", download * 38.7f);
                                       return std::string(b);
                                     }));
                                   r.push_back(Row::setting("check_updates"));
                                   return r;
                                 }),
      [this] { return update_state == "newer" ? std::string("new") : std::string(); });
  menu->add_category("Debug", [this] {
    // too long for its column: the row takes the cursor and its help shows the whole of it
    const std::string path = "C:/Games/Stand-in Game/a folder with a long name/another folder under it/settings and saves/settings.ini";
    Row file = Row::text("Settings file", [path] { return path; });
    file.takes_cursor = true;
    file.help = path;
    return std::vector<Row>{
        Row::setting("log_level"), Row::setting("show_frame_times"), Row::setting("audio_buffer"),
        Row::text("Build", [] { return std::string("test host, made-up settings"); }, Tone::Dim),
        Row::action("Log folder", "Open", [] {}),
        Row::setting("skip_opening"),
        file,
        Row::setting("notice_position"),
        Row::open_page("Reset all settings", [this] {   // asks first, the cursor on the way back
          return std::make_unique<AskPage>(
              "Reset all settings", "Every setting on every page goes back to its default. Undo changes puts them back until the menu closes.",
              std::vector<AskButton>{
                  {"Keep my settings", nullptr},
                  {"Reset to defaults", [this] {
                     const int n = model.reset_all();
                     menu->status(n ? "All settings are back to their defaults." : "All settings are at their defaults already.", false);
                   }}});
        }),
    };
  });
  if (use_extras) {
    menu->add_category("Extra", [this] {
      std::vector<Row> rows{Row::setting("device"), Row::setting("canvas"),
                            Row::capturing("Any button", [this] { return model.shown("action_button"); }, detect_pad_button(true))};
      rows.back().help = "As on Controls, but B is an answer like the others.";
      rows.push_back(Row::open_page("Something that runs", [this] {   // stops when its page is left, however that happens
        auto page = std::make_unique<RowsPage>("Something that runs", [this] {
          return std::vector<Row>{
              Row::action("Test", "Start", [this] { test_runs = true; }),
              Row::text("State", [this] { return std::string(test_runs ? "running" : "stopped"); }, test_runs ? Tone::Marker : Tone::Dim),
              Row::open_page("Another page", [] {
                return std::make_unique<RowsPage>("Another page", [] { return std::vector<Row>{Row::action("Nothing", "Press", [] {})}; });
              })};
        });
        page->left = [this] {
          log.push_back(test_runs ? "page left: the test is stopped" : "page left");
          test_runs = false;
        };
        return page;
      }));
      for (const char* id : {"mute", "check_updates"}) {   // switches that cannot be changed now, one off and one on
        rows.push_back(Row::setting(id));
        rows.back().enabled = [] { return false; };
      }
      return rows;
    });
  }
  menu->add_action("Quit", [this] { quit = true; }, "Quit the game?");
}

void Host::draw_game_picture(ImVec2 display) {
  // the stand-in game: a square crossing the screen once a second and a tick counter; it stands still only while
  // paused (with the pause hook on)
  ImDrawList* bg = ImGui::GetBackgroundDrawList();
  const float k = model.get_int("brightness") / 100.0f;
  auto shade = [&](float v) { return std::min(1.0f, v * k); };
  bg->AddRectFilled(ImVec2(0, 0), display, ImGui::GetColorU32(ImVec4(shade(0.18f), shade(0.30f), shade(0.42f), 1.0f)));
  for (int i = 0; i < 12; ++i) {
    const float y = display.y * (i + 0.5f) / 12.0f;
    bg->AddLine(ImVec2(0, y), ImVec2(display.x, y), ImGui::GetColorU32(ImVec4(shade(0.25f), shade(0.38f), shade(0.5f), 1.0f)), 2.0f);
  }
  const float t = float(ticks % 120) / 120.0f;
  const float sz = display.y * 0.12f;
  const float x = t * (display.x - sz);
  bg->AddRectFilled(ImVec2(x, display.y * 0.78f), ImVec2(x + sz, display.y * 0.78f + sz),
                    ImGui::GetColorU32(ImVec4(shade(0.95f), shade(0.55f), shade(0.2f), 1.0f)), 8.0f);
  char buf[64];
  std::snprintf(buf, sizeof buf, "game tick %lld%s", ticks, paused ? "   (paused)" : "");
  bg->AddText(ImVec2(16, display.y - 32), IM_COL32(255, 255, 255, 220), buf);
}

// Input goes through ImGui's own navigation, as it does for a game's set-up window.
void Host::setup_frame(const RawInput& in, float dt, ImVec2 display, ImFont* font) {
  ImGuiIO& io = ImGui::GetIO();
  const ImGuiConfigFlags flags = io.ConfigFlags;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
  io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
  if (in.key_down)
    for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_GamepadStart; ++k) io.AddKeyEvent((ImGuiKey)k, in.key_down((ImGuiKey)k));
  const Pad& p = in.pads[0];
  const struct { ImGuiKey key; bool down; } buttons[] = {
      {ImGuiKey_GamepadFaceDown, p.a},    {ImGuiKey_GamepadFaceRight, p.b},     {ImGuiKey_GamepadDpadUp, p.up},
      {ImGuiKey_GamepadDpadDown, p.down}, {ImGuiKey_GamepadDpadLeft, p.left}, {ImGuiKey_GamepadDpadRight, p.right},
  };
  for (const auto& b : buttons) io.AddKeyEvent(b.key, p.connected && b.down);
  time += dt;
  io.DisplaySize = display;
  io.DeltaTime = dt > 0.0f ? dt : 1.0f / 60.0f;
  ImGui::NewFrame();
  // what the real ones clear the window to
  ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), display, ImGui::GetColorU32(ImVec4(0.05f, 0.06f, 0.08f, 1.0f)));
  setup->draw(display, font);
  if (setup->wants_quit) quit = true;
  ImGui::Render();
  io.ConfigFlags = flags;
}

void Host::frame(const RawInput& in, float dt, ImVec2 display, ImFont* const* fonts, int font_count) {
  if (setup) {
    setup_frame(in, dt, display, pick_font(fonts, font_count, display, text_size));
    return;
  }
  // input first: what the menu does not own goes to the game
  pad_held = held_buttons(in);
  // the host's second key: straight to the achievements list, and closes again; while a row waits it is only a key
  const bool list_key = in.key_down && in.key_down(ImGuiKey_F7);
  if (list_key && !list_key_down && !menu->capturing()) menu->toggle_at("Achievements");
  list_key_down = list_key;
  const bool earn_key = in.key_down && in.key_down(ImGuiKey_F8);
  if (earn_key && !earn_key_down && !menu->capturing()) earn_next();
  earn_key_down = earn_key;
  const bool menu_owns = menu->update_input(in, dt);
  if (!menu_owns) {
    bool held = in.mouse_down;
    for (const Pad& p : in.pads)
      held |= p.connected && (p.a || p.b || p.x || p.y || p.start || p.back || p.l3 || p.r3 || p.lb || p.rb || p.up || p.down || p.left || p.right);
    if (in.key_down)
      for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_GamepadStart; ++k) held |= in.key_down((ImGuiKey)k);
    if (held) ++game_input_frames;
  }
  if (!paused) ++ticks;
  time += dt;
  if (download >= 0.0f && (download += dt / 10.0f) >= 1.0f) {
    download = -1.0f;
    update_state = "unchecked";
    menu->status("Installed. It runs from the next start.", false);
  }

  ImGuiIO& io = ImGui::GetIO();
  io.DisplaySize = display;
  io.DeltaTime = dt > 0.0f ? dt : 1.0f / 60.0f;
  ImGui::NewFrame();
  draw_game_picture(display);
  Frame f;
  f.display = display;
  f.font = pick_font(fonts, font_count, display, text_size);
  f.time = time;
  f.text_size = text_size;
  menu->draw(f);
  ImGui::Render();
}

}  // namespace testhost
