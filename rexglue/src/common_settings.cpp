// The settings that more than one game has (common_settings.h).
#include "ports_menu_rexglue/common_settings.h"

#include <algorithm>
#include <utility>

#include <rex/cvar.h>
#include <rex/logging.h>

namespace pmenu::rexglue {
namespace {

HostSetting OfGame(Setting s, Live live) {
  if (!live.apply) s.when = When::NextStart;   // nothing can follow a change now, and the row says so
  if (!live.now) {   // the game's mistake: the menu may show another value than the file has
    REXLOG_ERROR("menu: the game does not say which value \"{}\" has now; the menu shows its default", s.label);
    live.now = [fallback = s.fallback] { return fallback; };
  }
  s.apply = std::move(live.apply);
  return {std::move(s), std::move(live.now), nullptr};
}

void AddUnder(std::vector<Row>& rows, const char* id, Row row) {
  const auto it = std::find_if(rows.begin(), rows.end(),
                               [id](const Row& r) { return r.type == Row::Type::Setting && r.setting_id == id; });
  if (it != rows.end()) rows.insert(it + 1, std::move(row));
}

}  // namespace

HostSetting FullscreenSetting(ApplyValue apply) {
  Setting s = Toggle(Base("fullscreen", "Fullscreen",
                          "Fullscreen or a window. There is a key for it too: see Keyboard keys under Controls.", "Display",
                          "fullscreen"),
                     "false");
  s.apply = std::move(apply);
  return OfCvar(std::move(s), "fullscreen");
}

HostSetting WindowSizeSetting(std::string fallback, ApplyValue apply) {
  Setting s = Pick(Base("window_size", "Window size", "The size of the window.", "Display", "resolution"),
                   {{"1280x720", ""}, {"1600x900", ""}, {"1920x1080", ""}, {"2560x1080", ""}, {"2560x1440", ""},
                    {"3440x1440", ""}, {"3840x2160", ""}},
                   fallback, apply ? When::Now : When::NextStart);
  s.keep_unlisted = true;   // any size typed into the file
  s.settle = 0.6f;          // the window, and the menu with it, should not jump through every size on the way to the wanted one
  s.apply = std::move(apply);
  // (The two SDK settings are not written here: see window_size.h.)
  return {std::move(s), [] { return Cvar("window_width") + "x" + Cvar("window_height"); }, nullptr};
}

HostSetting MonitorSetting(int monitors) {
  std::vector<Choice> which{{"0", "Default"}};
  for (int i = 1; i <= std::max(monitors, 1); ++i) which.push_back({std::to_string(i), ""});
  Setting s = Pick(Base("monitor", "Monitor", "Which screen the game opens on.", "Display", "monitor"), std::move(which), "0",
                   When::NextStart);
  s.keep_unlisted = true;   // one that is not plugged in now
  return OfCvar(std::move(s), "monitor");
}

HostSetting VsyncSetting(Live renderer) {
  // (The help is only what always holds: "V-Sync now" says it when a screen cannot.)
  Setting s = Toggle(Base("vsync", "V-Sync", "No tearing, where the screen can do that without waiting.", "Display", "vsync"),
                     "true");
  if (renderer.apply)
    renderer.apply = [to_renderer = std::move(renderer.apply)](const std::string& v) {
      rex::cvar::SetFlagByName("vsync", v);
      to_renderer(v);
    };
  return OfGame(std::move(s), std::move(renderer));
}

HostSetting FrameRateSetting(std::vector<Choice> rates, std::string fallback, std::string help, Live game) {
  Setting s = Pick(Base("frame_rate", "Frame rate", help.c_str(), "Display", "refresh_rate"), std::move(rates), fallback);
  s.keep_unlisted = true;   // a number typed into the file
  s.unlisted_label = [](const std::string& v) { return v + " pictures a second"; };
  return OfGame(std::move(s), std::move(game));
}

HostSetting InternalResolutionSetting(Live renderer) {
  return OfGame(Pick(Base("internal_resolution", "Internal resolution",
                          "How sharply the game is drawn. Higher needs a faster graphics card. Window size draws it for the "
                          "window's own pixels.",
                          "Graphics", "internal_resolution_scale"),
                     {{"window", "Window size"}, {"1", "1x (720p)"}, {"2", "2x (1440p)"}, {"3", "3x (4K)"}, {"4", "4x"},
                      {"5", "5x"}, {"6", "6x"}},
                     "1"),
                std::move(renderer));
}

HostSetting AntialiasingSetting(Live renderer) {
  return OfGame(Pick(Base("antialiasing", "Antialiasing",
                          "Smooths the edges of the 3D picture. Higher needs a faster graphics card.", "Graphics",
                          "antialiasing"),
                     {{"off", "Off"}, {"2", "2x"}, {"4", "4x (as on the console)"}, {"8", "8x"}}, "off"),
                std::move(renderer));
}

HostSetting TextureFilteringSetting(std::function<std::string()> now) {
  Setting s = Pick(Base("texture_filtering", "Texture filtering",
                        "How sharp the road stays in the distance. Game is what the game asks for.", "Graphics",
                        "anisotropic_filtering"),
                   {{"app", "Game"}, {"off", "Off"}, {"2", "2x"}, {"4", "4x"}, {"8", "8x"}, {"16", "16x"}}, "app",
                   When::NextStart);
  s.keep_unlisted = true;   // 12, typed into the file
  s.unlisted_label = [](const std::string& v) { return v + "x"; };
  return OfGame(std::move(s), {std::move(now), nullptr});
}

HostSetting MuteSetting() {
  return OfCvar(Toggle(Base("mute", "Mute", "No sound at all.", "", "audio_mute"), "false"), "audio_mute");
}

HostSetting StickSpeedSetting() {
  return OfCvar(Pick(Base("stick_speed", "Stick speed", "How fast the steering follows the stick.", "Controller",
                          "stick_speed"),
                     {{"slower", "Slower"}, {"game", "Game"}, {"faster", "Faster"}, {"fastest", "Fastest"}}, "game"),
                "stick_speed");
}

HostSetting KeyRampSetting() {
  return OfCvar(Slide(Base("key_ramp", "Key steering ramp", "How long a held steering key takes to reach full lock.", "",
                           "mnk_stick_ramp_ms"),
                      0, 1000, 10, " ms", "120"),
                "mnk_stick_ramp_ms");
}

HostSetting MenuTextSizeSetting(Live game) {
  // "larger", from an older file, is Large here too, also when the game holds it as it was typed. (keep_unlisted would show it as a
  // fifth choice.) Nothing changed by that, so the line in the file stays until the player picks another size.
  if (game.now) game.now = [now = std::move(game.now)] { return std::string(text_size_word(text_size_of(now()))); };
  return OfGame(Pick(Base("menu_text_size", "Menu text size",
                          "The size of the text in this menu, the notices and the set-up window.", "Display",
                          "settings_text_size"),
                     {{"tiny", "Tiny"}, {"small", "Small"}, {"normal", "Normal"}, {"large", "Large"}}, "normal"),
                std::move(game));
}

HostSetting KeyHintsSetting() {
  return OfCvar(Toggle(Base("key_hints", "Key hints at start", "Shows the useful keys for ten seconds when the game starts.",
                            "Display", "startup_hint"),
                       "true", When::NextStart),
                "show_startup_hints");
}

HostSetting LogDetailSetting() {
  return OfCvar(Pick(Base("log_level", "Log detail", "How much is written to the log.", "Diagnostics", "log_level"),
                     {{"off", "Off"}, {"critical", "Critical"}, {"error", "Errors"}, {"warn", "Warnings"}, {"info", "Info"},
                      {"debug", "Debug"}, {"trace", "Trace"}},
                     "warn"),
                "log_level");
}

HostSetting StickLogSetting() {
  return OfCvar(Toggle(Base("stick_log", "Stick log", "Logs what the game makes of the stick, and what the stick settings did.",
                            "Diagnostics", "stick_log"),
                       "false"),
                "stick_log");
}

void AddVsyncNow(std::vector<Row>& rows, VsyncGives gives) {
  const char* now = nullptr;
  switch (gives) {
    case VsyncGives::WhatItSays: break;
    case VsyncGives::OffNoTearing: now = "No wait, but this screen never tears"; break;
    case VsyncGives::OffWaiting: now = "Still on: this screen always waits"; break;
    case VsyncGives::OnMayTear: now = "May tear on this screen"; break;
    case VsyncGives::OnWaiting: now = "Waits for the screen"; break;
  }
  if (now != nullptr) AddUnder(rows, "vsync", Row::text("V-Sync now", [now] { return std::string(now); }));
}

void AddAntialiasingNow(std::vector<Row>& rows, uint32_t samples) {
  if (samples == 0) return;
  AddUnder(rows, "antialiasing", Row::text("Antialiasing now", [samples] {
    return samples == 1 ? std::string("Off: not possible here") : std::to_string(samples) + "x: no more is possible here";
  }));
}

}  // namespace pmenu::rexglue
