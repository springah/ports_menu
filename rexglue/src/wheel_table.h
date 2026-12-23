// Of the steering wheel pages (wheel_pages.h) what needs nothing of the SDK, so that it can be tested without it: the table of
// settings, which rows a game has, and the `buttons` setting's text.
#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ports_menu_rexglue/wheel_pages.h"

namespace pmenu::rexglue {

// ── The settings ─────────────────────────────────────────────────────────────

struct WheelSetting {
  // What follows the switch "when it is found": see DeviceSwitch.
  enum class Waits { Never, ForWheel, ForForces };
  Setting setting;      // as the game wants it; `apply` and `waits` are not filled in
  const char* cvar;     // a constant
  Waits waits = Waits::Never;
};

// In the order of the pages, without the rows the game hides.
std::vector<WheelSetting> WheelTable(const WheelHost& host);
// The ids of those that are plain rows of the first page, in order (the others are set by turning or pressing).
std::vector<std::string> WheelRowIds(const WheelHost& host);
WheelSetting WheelLogEntry();

// The game's change for this row; an empty one when it has none.
const WheelRowChange& ChangeOf(const std::map<std::string, WheelRowChange>& changes, std::string_view id);
// The ids in `rows` and `buttons` that are no row, as "a, b"; empty when all are.
std::string UnknownWheelRows(const WheelHost& host);

// ── The buttons ──────────────────────────────────────────────────────────────

struct WheelButton {
  std::string name;    // as in the setting
  std::string label;
  std::string help;    // a sentence more for the row's help, or empty
};

// Every name of the setting, in the order a player looks for them; without the hidden ones when `shown_only`.
std::vector<WheelButton> WheelButtonRows(const WheelHost& host, bool shown_only);

// The setting's text, name:button pairs: "a", "5" or "1DD2:100C/3".
using WheelButtonPairs = std::vector<std::pair<std::string, std::string>>;
WheelButtonPairs ParseWheelButtons(std::string_view text);
std::string WheelButtonOf(const WheelButtonPairs& pairs, std::string_view name);   // the last one counts; empty = none
// `name` on `value` (empty = on none): what that name had goes, and so does any other name on that button.
std::string WithWheelButton(WheelButtonPairs pairs, const std::string& name, const std::string& value);

std::string Lower(std::string s);

}  // namespace pmenu::rexglue
