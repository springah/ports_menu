// The table behind the steering wheel pages (wheel_table.h). Needs nothing of the SDK.
#include "wheel_table.h"

#include <algorithm>
#include <cctype>
#include <iterator>

namespace pmenu::rexglue {
namespace {

using Waits = WheelSetting::Waits;

struct Spec {
  const char* id;
  const char* key;    // in [Wheel]
  const char* cvar;
  const char* label;
  const char* help;
  const char* fallback;
  Waits waits = Waits::Never;
  bool force = false;           // goes with WheelHost::forces
  int min = 0, max = 0, step = 0;   // a slider when there is a step, a switch otherwise
  const char* unit = "";
};

constexpr Spec kRows[] = {
    {"wheel_enabled", "enabled", "wheel", "Use a steering wheel",
     "Gives a wheel to player 1. Switched on, it may need plugging in again.", "true", Waits::ForWheel},
    {"wheel_rotation", "rotation", "wheel_rotation", "Wheel rotation",
     "Degrees the wheel turns from one end to the other. The same number as in the wheel's own software.", "270", Waits::Never,
     false, 90, 1440, 10, " degrees"},
    {"wheel_force_feedback", "force_feedback", "wheel_force_feedback", "Force feedback", "The game's forces on the wheel.", "true",
     Waits::ForForces, true},
    {"wheel_strength", "force_feedback_strength", "wheel_force_feedback_strength", "Strength",
     "Every force, in percent of what the game asks for.", "100", Waits::Never, true, 0, 400, 10, " %"},
    {"wheel_centring", "force_feedback_centring", "wheel_force_feedback_centring", "Centring spring",
     "The pull back to the middle, on top of Strength. Collisions keep their push.", "100", Waits::Never, true, 0, 200, 10, " %"},
    {"wheel_dead_zone", "force_feedback_dead_zone", "wheel_force_feedback_dead_zone", "Centre dead zone",
     "The part around the middle where the centring spring does not pull.", "0", Waits::Never, true, 0, 25, 1, " %"},
    {"wheel_light_steering", "force_feedback_light_steering", "wheel_force_feedback_light_steering", "Light steering",
     "The lighter steering the game asks for while driving. Off may calm a wheel that swings from side to side.", "true",
     Waits::Never, true},
    {"wheel_flip_push", "force_feedback_flip_push", "wheel_force_feedback_flip_push", "Reverse collision push",
     "For a wheel that pushes toward the wall instead of away from it.", "false", Waits::Never, true},
};

// Set by turning or pressing. Text in the SDK's own format ("auto", "2-", "1DD2:100C/1+", "a:0 b:1"), kept as it was typed until
// it is changed.
constexpr std::pair<const char*, const char*> kAssigned[] = {
    {"wheel_steering_axis", "steering_axis"},
    {"wheel_accelerator_axis", "accelerator_axis"},
    {"wheel_brake_axis", "brake_axis"},
    {"wheel_buttons", "buttons"},
};

constexpr const char* kTests[] = {"test_spring", "test_push_left", "test_push_right"};

constexpr const char* kGear = "For a shifter with a place for each gear.";
constexpr const char* kDpad = "The wheel's own D-pad works without this.";
struct ButtonRow {
  const char* name;
  const char* label;
  const char* help = "";
};
constexpr ButtonRow kButtons[] = {
    {"a", "A"},
    {"b", "B"},
    {"x", "X"},
    {"y", "Y"},
    {"start", "Start"},
    {"back", "Back"},
    {"shift_up", "Shift up"},
    {"shift_down", "Shift down"},
    {"gear1", "Gear 1", kGear},
    {"gear2", "Gear 2", kGear},
    {"gear3", "Gear 3", kGear},
    {"gear4", "Gear 4", kGear},
    {"gear5", "Gear 5", kGear},
    {"gear6", "Gear 6", kGear},
    {"lb", "LB"},
    {"rb", "RB"},
    {"ls", "Left stick press"},
    {"rs", "Right stick press"},
    {"up", "D-pad up", kDpad},
    {"down", "D-pad down", kDpad},
    {"left", "D-pad left", kDpad},
    {"right", "D-pad right", kDpad},
};

bool Has(const Spec& row, const WheelHost& host) {
  return (host.forces || !row.force) && !ChangeOf(host.rows, row.id).hidden;
}

std::string Or(const std::string& theirs, const char* ours) { return theirs.empty() ? std::string(ours) : theirs; }

Setting InWheelSection(const char* id, const char* key, const char* label, const char* help, const char* fallback) {
  Setting s;
  s.id = id;
  s.label = label;
  s.help = help;
  s.section = "Wheel";
  s.key = key;
  s.fallback = fallback;
  return s;
}

}  // namespace

const WheelRowChange& ChangeOf(const std::map<std::string, WheelRowChange>& changes, std::string_view id) {
  static const WheelRowChange none;
  const auto it = changes.find(std::string(id));
  return it == changes.end() ? none : it->second;
}

std::vector<WheelSetting> WheelTable(const WheelHost& host) {
  std::vector<WheelSetting> all;
  for (const Spec& row : kRows) {
    if (!Has(row, host)) continue;
    const WheelRowChange& theirs = ChangeOf(host.rows, row.id);
    Setting s = InWheelSection(row.id, row.key, row.label, row.help, row.fallback);
    s.label = Or(theirs.label, row.label);
    s.help = Or(theirs.help, row.help);
    s.fallback = Or(theirs.fallback, row.fallback);
    if (row.step != 0) {
      s.kind = Kind::Slider;
      s.min = row.min;
      s.max = row.max;
      s.step = row.step;
      s.unit = row.unit;
    }
    all.push_back({std::move(s), row.cvar, row.waits});
  }
  for (const auto& [cvar, key] : kAssigned) {
    Setting s = InWheelSection(cvar, key, key, "", "auto");
    s.kind = Kind::Choice;
    s.choices = {{"auto", "Auto"}};
    s.keep_unlisted = true;
    all.push_back({std::move(s), cvar});
  }
  return all;
}

std::vector<std::string> WheelRowIds(const WheelHost& host) {
  std::vector<std::string> ids;
  for (const Spec& row : kRows)
    if (Has(row, host)) ids.push_back(row.id);
  return ids;
}

WheelSetting WheelLogEntry() {
  return {InWheelSection("wheel_log", "log", "Wheel log", "Logs the wheel's axes and buttons, and every force the game sends it.",
                         "false"),
          "wheel_log"};
}

std::string UnknownWheelRows(const WheelHost& host) {
  std::string unknown;
  const auto add = [&unknown](const std::string& id) { unknown += (unknown.empty() ? "" : ", ") + id; };
  for (const auto& [id, change] : host.rows) {
    const bool row = std::any_of(std::begin(kRows), std::end(kRows), [&](const Spec& r) { return id == r.id; });
    if (!row && std::find(std::begin(kTests), std::end(kTests), id) == std::end(kTests)) add(id);
  }
  for (const auto& [name, change] : host.buttons)
    if (std::none_of(std::begin(kButtons), std::end(kButtons), [&](const ButtonRow& b) { return name == b.name; })) add(name);
  return unknown;
}

std::vector<WheelButton> WheelButtonRows(const WheelHost& host, bool shown_only) {
  std::vector<WheelButton> rows;
  for (const ButtonRow& b : kButtons) {
    const WheelRowChange& theirs = ChangeOf(host.buttons, b.name);
    if (shown_only && theirs.hidden) continue;
    rows.push_back({b.name, Or(theirs.label, b.label), Or(theirs.help, b.help)});
  }
  return rows;
}

std::string Lower(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

WheelButtonPairs ParseWheelButtons(std::string_view text) {
  WheelButtonPairs pairs;
  while (!text.empty()) {
    const size_t end = text.find_first_of(" ,;\t");
    const std::string_view pair = text.substr(0, end);
    text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
    const size_t sep = pair.find_first_of(":=");
    if (pair.empty() || sep == std::string_view::npos) continue;
    pairs.emplace_back(Lower(std::string(pair.substr(0, sep))), std::string(pair.substr(sep + 1)));
  }
  return pairs;
}

std::string WheelButtonOf(const WheelButtonPairs& pairs, std::string_view name) {
  std::string value;
  for (const auto& [n, v] : pairs) {
    if (n == name) value = v;
  }
  return value;
}

std::string WithWheelButton(WheelButtonPairs pairs, const std::string& name, const std::string& value) {
  std::erase_if(pairs, [&](const auto& p) { return p.first == name || (!value.empty() && Lower(p.second) == Lower(value)); });
  if (!value.empty()) pairs.emplace_back(name, value);
  std::string text;
  for (const auto& [n, v] : pairs) text += (text.empty() ? "" : " ") + n + ":" + v;
  return text;
}

}  // namespace pmenu::rexglue
