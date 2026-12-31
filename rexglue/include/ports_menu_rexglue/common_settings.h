// Settings that more than one game has: the row's words, its choices, its default and its place in the ini file, declared once.
//
// One function for each row. A game calls those it has and puts the rows on its own pages, in its own order, by the ids below:
//
//   std::vector<HostSetting> all;
//   all.push_back(FullscreenSetting(menu.FullscreenApply()));
//   all.push_back(AntialiasingSetting({[] { return samples; }, [](const std::string& v) { samples = v; /* and the renderer */ }}));
//   all.push_back(LogDetailSetting());
//
// What it gets is a plain HostSetting, the game's to change before SetUp (another help text, say).
//
//   id                    in the ini file                        default      the SDK setting behind it
//   fullscreen            [Display] fullscreen                   false        fullscreen
//   window_size           [Display] resolution                   the game's   window_width, window_height (only read)
//   monitor               [Display] monitor                      0            monitor
//   vsync                 [Display] vsync                        true         vsync (set as well)
//   frame_rate            [Display] refresh_rate                 the game's
//   internal_resolution   [Graphics] internal_resolution_scale   1
//   antialiasing          [Graphics] antialiasing                off
//   texture_filtering     [Graphics] anisotropic_filtering       app
//   mute                  audio_mute (above the first section)   false        audio_mute
//   stick_speed           [Controller] stick_speed               game         stick_speed, which the game defines
//   key_ramp              mnk_stick_ramp_ms (above it too)       120          mnk_stick_ramp_ms
//   menu_text_size        [Display] settings_text_size           normal
//   key_hints             [Display] startup_hint                 true         show_startup_hints
//   log_level             [Diagnostics] log_level                warn         log_level
//   stick_log             [Diagnostics] stick_log                false        stick_log, which the game defines
//
// Players have files with these sections, keys and values: none of them may ever change. (tests/common_settings_tests.cpp has
// them written down once more.) A default is what "Reset all settings" goes back to, so it must be what
// a new file means, whether the game writes the line into it or leaves it out.
//
// The file is read by the game, not here, and may hold other spellings of a value ("4x"). The game turns them into the ones the
// rows have before the menu asks (else a row shows its default, or, where typed values are kept, the odd word); the line in the
// file stays as it was typed until the player changes that setting.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "ports_menu/ports_menu.h"
#include "ports_menu_rexglue/cvar_settings.h"

namespace pmenu::rexglue {

using ApplyValue = std::function<void(const std::string& value)>;

// A value the game itself holds, both ways in the words of the ini file. Without `apply` a row waits for the next start and says
// so. Always give `now`: without it the row shows the default whatever the file says, a player who picks what the menu
// believes is there already changes nothing in the file, and the log has an error that names the row.
struct Live {
  std::function<std::string()> now;   // the one in force; asked when the menu is set up
  ApplyValue apply;                   // Setting::apply: at once on every change and on Undo, on the thread that draws the menu
};

HostSetting FullscreenSetting(ApplyValue apply);   // OverlayMenu::FullscreenApply()
// `fallback`: the size a new file has ("1920x1080"). `apply`: OverlayMenu::WindowSizeApply(); an empty one = the size waits for
// the next start, and the row says so.
HostSetting WindowSizeSetting(std::string fallback, ApplyValue apply);
HostSetting MonitorSetting(int monitors);          // how many there are; 0 = not known
HostSetting VsyncSetting(Live renderer);           // "true", "false". A change sets the SDK's "vsync" first, then calls `apply`
// The game's own rates, default and help. A rate typed into the file is kept and shown as "144 pictures a second".
HostSetting FrameRateSetting(std::vector<Choice> rates, std::string fallback, std::string help, Live game);
HostSetting InternalResolutionSetting(Live renderer);   // "window", "1" to "6"
HostSetting AntialiasingSetting(Live renderer);         // "off", "2", "4", "8"
HostSetting TextureFilteringSetting(std::function<std::string()> now);   // "app", "off", "2" to "16"; for the next start
HostSetting MuteSetting();
HostSetting StickSpeedSetting();
HostSetting KeyRampSetting();
// "tiny", "small", "normal", "large": what OverlayHost::text_size answers from. "larger", in older files, is shown as Large. A game
// that checks the word it reads from its file does it with text_size_word(text_size_of(word)), or the new ones are lost there.
HostSetting MenuTextSizeSetting(Live game);
HostSetting KeyHintsSetting();
HostSetting LogDetailSetting();
HostSetting StickLogSetting();

// Rows to read, for where the graphics card or the screen does not do what the row above says. Called while the page's rows
// are put together, so that they come and go with what the renderer says. Each goes in under its setting's row, wherever that
// is; nothing happens on a page without that row, or when there is nothing to say. Call each once for a page: two calls, two rows.

// What V-Sync comes to on this screen. A renderer with the same list of its own may cast: the order here stays. Put a static_assert
// for each of the five beside the cast, so that the game does not build once its own list has another order:
//   static_assert(int(MyVsync::OffWaiting) == int(VsyncGives::OffWaiting));
enum class VsyncGives {
  WhatItSays,     // no row
  OffNoTearing,   // off, and the screen never tears
  OffWaiting,     // off, and it waits all the same
  OnMayTear,      // on, and it may tear
  OnWaiting,      // on, and it waits
};
void AddVsyncNow(std::vector<Row>& rows, VsyncGives gives);                 // "V-Sync now", under "vsync"
// `samples`: those in use when they are fewer than asked for (1 = none); 0 = as asked, no row.
void AddAntialiasingNow(std::vector<Row>& rows, uint32_t samples);          // "Antialiasing now", under "antialiasing"

}  // namespace pmenu::rexglue
