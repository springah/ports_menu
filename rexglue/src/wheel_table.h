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
// Whether the force test of this id is left out: hidden itself, or the spring's when the centring row is. The SDK plays that
// one at the centring setting, which nobody could then see or change.
bool WheelTestHidden(const WheelHost& host, std::string_view id);
// What in `rows` and `buttons` does not do what it says, a line of the log each: ids that are no row, and defaults that the row
// cannot show.
std::vector<std::string> WheelHostProblems(const WheelHost& host);

// ── The buttons ──────────────────────────────────────────────────────────────

struct WheelButton {
  std::string name;    // as in the setting
  std::string label;
  std::string help;    // a sentence more for the row's help, or empty
};

inline constexpr size_t kWheelButtonCount = 22;   // the SDK's names; wheel_pages.cpp holds it against them
inline constexpr size_t kWheelButtonsEach = 4;    // as many buttons a name can have; the same

// Every name of the setting, in the order a player looks for them; without the hidden ones when `shown_only`.
std::vector<WheelButton> WheelButtonRows(const WheelHost& host, bool shown_only);

// The setting's text, name:button pairs: "a", "5" or "1DD2:100C/3". A name is there once for each of its buttons.
using WheelButtonPairs = std::vector<std::pair<std::string, std::string>>;
WheelButtonPairs ParseWheelButtons(std::string_view text);
// Each once, in the order they are written, and as many as count.
std::vector<std::string> WheelButtonsOf(const WheelButtonPairs& pairs, std::string_view name);
// `name` on `value`: what that name had goes, or stays with `add` (the new one comes after it), and any other name loses that
// button.
std::string WithWheelButton(WheelButtonPairs pairs, const std::string& name, const std::string& value, bool add = false);
// The setting's value with `value` taken from `name`, or all its buttons when it is empty; "auto" when none is left, or only
// names whose rows are hidden.
std::string WithoutWheelButton(const WheelHost& host, WheelButtonPairs pairs, const std::string& name,
                               const std::string& value = "");

// What the pages say of them. "Button 3 on 1DD2:100C":
std::string ButtonText(const std::string& value);
// "Buttons 0 and 2 on 044F:B660"; on more than one device each with its own. Without the devices when they are not wanted.
std::string ButtonsText(const std::vector<std::string>& values, bool devices = true);
std::string InSentence(std::string text);   // "button 0", for the middle of a sentence
bool HasButton(const std::vector<std::string>& values, const std::string& value);
std::string WheelButtonLabel(const WheelHost& host, std::string_view name);
// The row's text: its buttons, and which of them is held when there are several (`held_pairs`: the held ones of all names).
std::string ButtonsShown(const std::vector<std::string>& values, bool held, const std::string& held_pairs, std::string_view name);
// For a gear with a button that a lower gear has too, which a line written by hand can do; else empty.
std::string AlsoOnALowerGear(const WheelHost& host, const WheelButtonPairs& pairs, const std::string& name);

std::string Lower(std::string s);

}  // namespace pmenu::rexglue
