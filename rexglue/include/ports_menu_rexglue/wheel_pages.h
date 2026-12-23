// The steering wheel pages over the SDK's wheel_* settings: "Steering wheel", and behind it "Pedals and buttons" (with "Wheel
// buttons") and "Test the forces".
//
// An axis is set by moving it and a button by pressing it: the SDK does the watching (InputSystem::WheelCaptureStart) and
// hands back the value in the setting's own format. The pages read the device itself, so they show what the wheel does while
// the game gets a wheel at rest (keeping the wheel from the game while InputClaimed() is the game's part).
//
// How a game takes them:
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
//   settings: WheelSettings(wheel), and WheelLogSetting() where the game has its settings for logs
//   pages:    Row::open_page("Steering wheel", [&menu, wheel] { return MakeWheelPage(menu, "Steering wheel", wheel); })
//
// Both calls get the same WheelHost. What it leaves alone is as described in the pages' own words.
#pragma once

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
  std::string fallback;   // the default, in the setting's stored form (rows of settings only)
  bool hidden = false;
};

struct WheelHost {
  std::function<rex::input::InputSystem*()> input;   // null once the game shuts down
  std::string ini_name;                              // for "name it in game.ini"; empty = that hint is left out

  // The rows that are not as they come, by id.
  //   settings   wheel_enabled, wheel_rotation, wheel_force_feedback, wheel_strength, wheel_centring, wheel_dead_zone,
  //              wheel_light_steering, wheel_flip_push. A hidden one is no setting of the menu at all: "Reset all settings"
  //              leaves it alone, and its line in the ini file still counts.
  //   tests      test_spring, test_push_left, test_push_right. `help` is what the wheel does; the strength is added to it.
  // An id that is none of these does nothing, and MakeWheelPage says so in the log.
  std::map<std::string, WheelRowChange> rows;

  // The same for the Wheel buttons page, by the SDK's names (kWheelButtonNames: "a", "shift_up", "gear1" ...). `help` is a
  // sentence after "Choose it, then press the button on the wheel.".
  std::map<std::string, WheelRowChange> buttons;

  bool forces = true;                       // false: no force settings and no "Test the forces"
  std::vector<std::string> effects_used;    // of the effect types a wheel offers, those to name ("spring"); empty = all
  std::function<std::vector<Row>()> more_rows;   // the game's own rows, at the end of the first page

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
