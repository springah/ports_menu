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
constexpr ButtonRow kButtons[kWheelButtonCount] = {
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
static_assert(kButtons[kWheelButtonCount - 1].name != nullptr);   // as many as there are names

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

Setting SettingOf(const Spec& row, const WheelRowChange& theirs) {
  Setting s = InWheelSection(row.id, row.key, row.label, row.help, row.fallback);
  if (row.step != 0) {
    s.kind = Kind::Slider;
    s.min = row.min;
    s.max = row.max;
    s.step = theirs.step > 0 ? theirs.step : row.step;
    s.unit = row.unit;
  }
  return s;
}

// The default the game wants, in a form the row can show: "30 %" is 30, 25 on a row of tens is its nearest step, and what is no
// value at all leaves the row its own. `problem` says so when it is not the text the game gave.
std::string FallbackOf(const Spec& row, const WheelRowChange& theirs, std::string* problem) {
  const std::string& wanted = theirs.fallback;
  if (wanted.empty()) return row.fallback;
  const Setting s = SettingOf(row, theirs);
  std::string number = wanted;
  const std::string unit = s.unit.substr(std::min(s.unit.find_first_not_of(' '), s.unit.size()));
  if (!unit.empty() && number.ends_with(unit)) number.resize(number.size() - unit.size());
  std::string value;
  const bool usable = Model::normalise(s, number, value);
  if (!usable) value = row.fallback;
  if (problem != nullptr && value != wanted) {
    *problem = std::string(row.id) + ": the default \"" + wanted + "\" " +
               (usable ? "is not in the form or on a step of its row" : "is no value of its row") + ", " + value + " is used";
  }
  return value;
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
    Setting s = SettingOf(row, theirs);
    s.label = Or(theirs.label, row.label);
    s.help = Or(theirs.help, row.help);
    s.fallback = FallbackOf(row, theirs, nullptr);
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

bool WheelTestHidden(const WheelHost& host, std::string_view id) {
  return ChangeOf(host.rows, id).hidden || (id == "test_spring" && ChangeOf(host.rows, "wheel_centring").hidden);
}

std::vector<std::string> WheelHostProblems(const WheelHost& host) {
  std::vector<std::string> lines;
  for (const auto& [id, change] : host.rows) {
    const auto row = std::find_if(std::begin(kRows), std::end(kRows), [&](const Spec& r) { return id == r.id; });
    if (row != std::end(kRows)) {
      std::string line;
      FallbackOf(*row, change, &line);
      if (!line.empty()) lines.push_back(std::move(line));
    } else if (std::find(std::begin(kTests), std::end(kTests), id) == std::end(kTests)) {
      lines.push_back("the steering wheel pages have no row \"" + id + "\": what the game wants of it is not done");
    }
  }
  for (const auto& [name, change] : host.buttons)
    if (std::none_of(std::begin(kButtons), std::end(kButtons), [&](const ButtonRow& b) { return name == b.name; }))
      lines.push_back("the Wheel buttons page has no button \"" + name + "\": what the game wants of it is not done");
  return lines;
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

std::vector<std::string> WheelButtonsOf(const WheelButtonPairs& pairs, std::string_view name) {
  std::vector<std::string> values;
  for (const auto& [n, v] : pairs) {
    if (n != name || values.size() == kWheelButtonsEach) continue;
    if (std::none_of(values.begin(), values.end(), [&](const std::string& had) { return Lower(had) == Lower(v); }))
      values.push_back(v);
  }
  return values;
}

namespace {
std::string TextOf(const WheelButtonPairs& pairs) {
  std::string text;
  for (const auto& [n, v] : pairs) text += (text.empty() ? "" : " ") + n + ":" + v;
  return text;
}
}  // namespace

std::string WithWheelButton(WheelButtonPairs pairs, const std::string& name, const std::string& value, bool add) {
  std::erase_if(pairs, [&](const auto& p) { return (p.first == name && !add) || Lower(p.second) == Lower(value); });
  auto at = pairs.end();
  if (add) {   // beside the name's others, for who reads the file
    const auto last = std::find_if(pairs.rbegin(), pairs.rend(), [&](const auto& p) { return p.first == name; });
    if (last != pairs.rend()) at = last.base();
  }
  pairs.emplace(at, name, value);
  return TextOf(pairs);
}

std::string WithoutWheelButton(const WheelHost& host, WheelButtonPairs pairs, const std::string& name, const std::string& value) {
  std::erase_if(pairs, [&](const auto& p) { return p.first == name && (value.empty() || Lower(p.second) == Lower(value)); });
  const bool any = std::any_of(pairs.begin(), pairs.end(), [&](const auto& p) { return !ChangeOf(host.buttons, p.first).hidden; });
  return any ? TextOf(pairs) : "auto";
}

std::string ButtonText(const std::string& value) {
  const size_t slash = value.find('/');
  return slash == std::string::npos ? "Button " + value
                                    : "Button " + value.substr(slash + 1) + " on " + value.substr(0, slash);
}

std::string ButtonsText(const std::vector<std::string>& values, bool devices) {
  if (values.size() == 1) return ButtonText(values.front());
  const auto device = [](const std::string& v) { return v.substr(0, v.find('/') == std::string::npos ? 0 : v.find('/')); };
  const bool one = std::all_of(values.begin(), values.end(),
                               [&](const std::string& v) { return Lower(device(v)) == Lower(device(values.front())); });
  std::string text = "Buttons ";
  for (size_t i = 0; i < values.size(); ++i) {
    const std::string& v = values[i];
    text += i == 0 ? "" : i + 1 < values.size() ? ", " : " and ";
    text += one || !devices || device(v).empty() ? v.substr(v.find('/') + 1) : ButtonText(v).substr(7);
  }
  return devices && one && !device(values.front()).empty() ? text + " on " + device(values.front()) : text;
}

std::string InSentence(std::string text) {
  if (!text.empty()) text[0] = char(std::tolower(static_cast<unsigned char>(text[0])));
  return text;
}

bool HasButton(const std::vector<std::string>& values, const std::string& value) {
  return std::any_of(values.begin(), values.end(), [&](const std::string& v) { return Lower(v) == Lower(value); });
}

std::string WheelButtonLabel(const WheelHost& host, std::string_view name) {
  for (const WheelButton& b : WheelButtonRows(host, false)) {
    if (name == b.name) return b.label;
  }
  return "?";
}

// The row's text: its buttons, and which of them is held when there are several. The help has the devices when they do not fit.
std::string ButtonsShown(const std::vector<std::string>& values, bool held, const std::string& held_pairs, std::string_view name) {
  constexpr size_t kFits = 36;
  if (values.size() < 2) return ButtonText(values.empty() ? "" : values.front()) + (held ? "   held" : "");
  std::string which;
  if (held) {
    for (const std::string& v : WheelButtonsOf(ParseWheelButtons(held_pairs), name))
      which += (which.empty() ? "" : ", ") + v.substr(v.find('/') + 1);
    which = "   held: " + which;
  }
  const std::string whole = ButtonsText(values) + which;
  return whole.size() <= kFits ? whole : ButtonsText(values, false) + which;
}

// A line written by hand can have one button on two gears.
std::string AlsoOnALowerGear(const WheelHost& host, const WheelButtonPairs& pairs, const std::string& name) {
  if (!name.starts_with("gear")) return "";
  for (const std::string& value : WheelButtonsOf(pairs, name)) {
    for (const auto& [n, v] : pairs) {
      if (n.starts_with("gear") && n < name && Lower(v) == Lower(value))
        return ButtonText(value) + " is on " + WheelButtonLabel(host, n) + " too, and the lower gear counts.";
    }
  }
  return "";
}

}  // namespace pmenu::rexglue
