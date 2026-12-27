// The steering wheel pages over the SDK's wheel_* settings: "Steering wheel", and behind it "Pedals and buttons" (with "Wheel
// buttons") and "Test the forces".
//
// An axis is set by moving it and a button by pressing it: the SDK does the watching (InputSystem::WheelCaptureStart) and
// hands back the value in the setting's own format. The pages read the device itself, so they show what the wheel does while
// the game gets a wheel at rest (keeping the wheel from the game while InputClaimed() is the game's part).
//
// A name on the Wheel buttons page can have up to four buttons and is held while any of them is: the setting has it once for each
// ("gear1:12 gear1:14"). The page looks the same for it: only when a new button is pressed for a name that the player has given
// one before, a page asks whether to add it, to replace what is there or to leave it. One of several is taken away by pressing it.
//
// How a game takes them: in its CMake file, set PMENU_REXGLUE_WHEEL to ON before the library is added (off by default, because
// it needs an SDK with the wheel calls: WheelCaptureStart / Poll / Cancel, GetWheelSetupInfo, GetWheelFFTestInfo, WheelFFTest, and
// with several buttons for a name: kWheelButtonsPerName, WheelSetupInfo::buttons_held).
// Then:
//
//   WheelHost wheel;
//   wheel.input = overlay.input;
//   wheel.ini_name = "game.ini";
//   wheel.rows["wheel_light_steering"].hidden = true;                                     // the game has no such force
//   wheel.rows["wheel_flip_push"] = {"Reverse the forces", "For a wheel that ..."};       // other words
//   wheel.rows["wheel_enabled"].fallback = "false";                                       // another default
//   wheel.buttons["x"] = {"Handbrake (X)"};
//   wheel.buttons["gear1"].hidden = true;
//
//   settings: WheelSettings(wheel), and WheelLogSetting(wheel) where the game has its settings for logs
//   pages:    Row::open_page("Steering wheel", [&menu, wheel] { return MakeWheelPage(menu, "Steering wheel", wheel); })
//
// All three calls get the same WheelHost, filled in before the first. Each keeps a copy. What it leaves alone is as the pages
// have it: the pages' titles, the order, the axis rows, the ranges of the sliders and the messages are the same for every game.
//
// `input`, `more_rows` and `after_pushes` are called at every picture while a page is up, on the thread that draws, inside the
// menu's own turn: they must be quick, must not open or close the menu, and what they use must live as long as the menu does.
#pragma once

#ifndef PMENU_REXGLUE_WHEEL
#error "The steering wheel pages are not built: set PMENU_REXGLUE_WHEEL to ON before ports_menu is added"
#endif

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "ports_menu/ports_menu.h"
#include "ports_menu_rexglue/cvar_settings.h"

namespace rex::input {
class InputSystem;
}

namespace pmenu::rexglue {

// What a game wants different about one row. Empty = as it is.
struct WheelRowChange {
  std::string label;
  std::string help;
  // Rows of settings only: the default, as the ini file has it ("false", "30"). It is what "Reset all settings" goes back to
  // and nothing else: the game's own start value and the ini file it writes for a new player must say the same. A slider can
  // only show its steps (wheel_rotation, wheel_strength and wheel_centring go in tens, unless `step` says otherwise): for a value between two the nearest is
  // taken, for one that is no value the row keeps its own default, and WheelSettings says so in the log.
  std::string fallback;
  bool hidden = false;
  int step = 0;   // of a slider, for a default that is not on the row's own steps; 0 = the row's own
};

struct WheelHost {
  std::function<rex::input::InputSystem*()> input;   // null once the game shuts down
  std::string ini_name;                              // for "name it in game.ini"; empty = that hint is left out

  // The rows that are not as they come, by id.
  //   settings   wheel_enabled, wheel_rotation, wheel_force_feedback, wheel_strength, wheel_centring, wheel_dead_zone,
  //              wheel_light_steering, wheel_flip_push. A hidden one is no setting of the menu at all: "Reset all settings"
  //              leaves it alone, and its line in the ini file still counts if the game reads it.
  //   tests      test_spring, test_push_left, test_push_right. `help` is what the wheel does; the strength is added to it.
  //              Hiding wheel_centring hides test_spring as well: the SDK plays it at that setting, so at 0 it would do
  //              nothing with no row to tell why.
  // An id that is none of these does nothing, and WheelSettings says so in the log. (wheel_log is no row of these pages: change
  // what WheelLogSetting returns.)
  std::map<std::string, WheelRowChange> rows;

  // The same for the Wheel buttons page (label, help, hidden), by the SDK's names (kWheelButtonNames: "a", "shift_up", "gear1" ...). `help` is a
  // sentence after "Choose it, then press the button on the wheel." (not shown on a row with several buttons).
  std::map<std::string, WheelRowChange> buttons;

  bool forces = true;                       // false: no force settings and no "Test the forces"
  std::vector<std::string> effects_used;    // of the effect types a wheel offers, those to name ("spring"); empty = all
  std::function<std::vector<Row>()> more_rows;   // the game's own rows, at the end of the first page
  // The game's own rows at the end of "Test the forces", under Result, once a push was played on this visit to the page and none
  // plays now: which ones were. For a question to the player, who has just felt it.
  std::function<std::vector<Row>(bool left, bool right)> after_pushes;

  // For a game whose ini file may still have the SDK's own lines above the first section ("wheel_rotation = 900"): sets
  // HostSetting::old_top_line for every setting here.
  bool drop_old_top_lines = false;
};

// The settings of the pages: section [Wheel], keys enabled, rotation, force_feedback, force_feedback_strength,
// force_feedback_centring, force_feedback_dead_zone, force_feedback_light_steering, force_feedback_flip_push, steering_axis,
// accelerator_axis, brake_axis, buttons. ([Wheel] device has no row: the game reads it.)
std::vector<HostSetting> WheelSettings(const WheelHost& host);
// "Wheel log" (id wheel_log, [Wheel] log), for the page a game has its settings for logs on.
HostSetting WheelLogSetting(const WheelHost& host);

// The first page. `menu` outlives it, and has the settings above.
std::unique_ptr<Page> MakeWheelPage(Menu& menu, std::string title, WheelHost host);

}  // namespace pmenu::rexglue
