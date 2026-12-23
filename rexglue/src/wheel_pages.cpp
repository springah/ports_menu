// The steering wheel pages (wheel_pages.h).
//
// A value column holds about forty letters, so it has the short of a thing ("Axis 1 on Fake Pedals") and the help under
// the rows has the whole of it, with the device's vendor:product id. A help stays within two lines (about 120 letters at
// the largest text size), whatever the device is called: the page's rows have the room that the longest help leaves.

#include "ports_menu_rexglue/wheel_pages.h"

#include <rex/cvar.h>
#include <rex/input/input_system.h>
#include <rex/input/wheel.h>
#include <rex/logging.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "wheel_table.h"

namespace pmenu::rexglue {
namespace {

using rex::input::WheelAxisInfo;
using rex::input::WheelCaptureKind;
using rex::input::WheelCaptureResult;
using rex::input::WheelCaptureStatus;
using rex::input::WheelFFTestInfo;
using rex::input::WheelFFTestKind;
using rex::input::WheelSetupInfo;

constexpr uint32_t kUser = rex::input::kWheelUserIndex;
constexpr const char* kButtonsSetting = "wheel_buttons";
static_assert(rex::input::kWheelButtonNames.size() == kWheelButtonCount, "the SDK has other wheel buttons than wheel_table.cpp");

struct AxisRow {
  const char* setting;
  const char* label;
  const char* now_label;
  WheelCaptureKind kind;
  const char* prompt;   // in the row while it waits
  const char* how;      // under the rows, after "Choose it, then "
};
constexpr AxisRow kSteering = {"wheel_steering_axis", "Steering", "Steering now", WheelCaptureKind::kSteering,
                               "Turn the wheel right", "turn the wheel to the right, a quarter turn or more."};
constexpr AxisRow kAccelerator = {"wheel_accelerator_axis", "Accelerator", "Accelerator now", WheelCaptureKind::kPedal,
                                  "Press it down, let go", "press it all the way down once and let go."};
constexpr AxisRow kBrake = {"wheel_brake_axis", "Brake", "Brake now", WheelCaptureKind::kPedal,
                            "Press it down, let go", "press it all the way down once and let go."};

std::string Capitalised(std::string s) {
  if (!s.empty()) s[0] = char(std::toupper(static_cast<unsigned char>(s[0])));
  return s;
}

std::string DeviceText(uint16_t vendor, uint16_t product, const std::string& name) {
  char id[16];
  std::snprintf(id, sizeof(id), "%04X:%04X", vendor, product);
  return name.empty() ? std::string(id) : name + " (" + id + ")";
}

// For a sentence that has more to say than the name.
std::string Shortened(const std::string& name, size_t letters) {
  if (name.size() <= letters) return name;
  size_t end = letters;
  while (end > 0 && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80) --end;   // not inside a letter
  return name.substr(0, end) + "...";
}

std::string ButtonText(const std::string& value) {
  const size_t slash = value.find('/');
  return slash == std::string::npos ? "Button " + value
                                    : "Button " + value.substr(slash + 1) + " on " + value.substr(0, slash);
}

// ── What the pages share ─────────────────────────────────────────────────────

struct Wheel {
  Menu& menu;
  const std::string title;   // of the first page
  const WheelHost host;
  std::string waiting;   // the setting or button name a capture runs for; empty = none
  bool could_not_start = false;
  float seconds_left = 0.0f;

  rex::input::InputSystem* Input() const { return host.input ? host.input() : nullptr; }

  std::optional<WheelSetupInfo> Info() const {
    WheelSetupInfo info;
    rex::input::InputSystem* const in = Input();
    if (in == nullptr || !in->GetWheelSetupInfo(kUser, &info)) return std::nullopt;
    return info;
  }

  // What a row is called here, for a sentence about it.
  std::string Label(const char* id) const {
    const Setting* const s = menu.model().find(id);
    return s != nullptr ? s->label : std::string();
  }
  std::string ButtonLabel(std::string_view name) const {
    for (const WheelButton& b : WheelButtonRows(host, false)) {
      if (name == b.name) return b.label;
    }
    return "?";
  }

  bool DryRun() const {
    WheelFFTestInfo ff;
    rex::input::InputSystem* const in = Input();
    return in != nullptr && in->GetWheelFFTestInfo(kUser, &ff) && ff.dry_run;
  }

  // With no wheel open: why, for a row and for a sentence.
  std::string NoWheelShort() const {
    return !rex::cvar::Query<bool>("wheel") ? "Switched off" : DryRun() ? "Test run, no device" : "None found";
  }
  std::string NoWheel() const {
    return !rex::cvar::Query<bool>("wheel") ? "The steering wheel is switched off."
           : DryRun()                       ? "A test run: there is no device behind this wheel."
                                            : "No steering wheel found.";
  }
  std::string NoWheelHelp() const {
    if (!rex::cvar::Query<bool>("wheel")) {
      const std::string row = Label("wheel_enabled");
      return "The steering wheel is switched off" + (row.empty() ? "." : ": see \"" + row + "\" on the " + title + " page.");
    }
    if (DryRun()) return NoWheel();
    return host.ini_name.empty() ? "No steering wheel found. Plug it in."
                                 : "No steering wheel found. Plug it in, or name it in " + host.ini_name +
                                       " ([Wheel] device) if it is not recognised.";
  }

  bool Set(const char* setting, const std::string& value) {
    if (!menu.model().set(setting, value)) return false;
    menu.log(std::string("set ") + setting + " = " + value);
    return true;
  }
};
using WheelPtr = std::shared_ptr<Wheel>;

// A row's wait, from the SDK's watching. `done` puts the answer in its setting. (The menu ends a wait itself when B or
// Esc is pressed, another row is clicked, or the menu closes. The wheel's buttons are player 1's pad buttons too, so for
// a button B is an answer: only Esc, or the eight seconds, end the wait then.)
Capture WaitFor(const WheelPtr& w, const std::string& what, WheelCaptureKind kind, const char* prompt,
                std::function<void(const WheelCaptureResult&)> done) {
  Capture c;
  c.b_is_answer = kind == WheelCaptureKind::kButton;
  c.prompt = prompt;
  if (w->waiting == what && w->seconds_left > 0.0f) {
    c.prompt += "   " + std::to_string(int(std::ceil(w->seconds_left))) + " s";
  }
  c.begin = [w, what, kind] {
    rex::input::InputSystem* const input = w->Input();
    w->could_not_start = input == nullptr || !input->WheelCaptureStart(kUser, kind);
    if (w->could_not_start) {
      w->menu.status(w->NoWheel(), true);
      return;
    }
    w->waiting = what;
    w->seconds_left = rex::input::kWheelCaptureSeconds;
  };
  c.poll = [w, done = std::move(done)] {
    if (w->could_not_start) return Capture::Poll::GaveUp;
    WheelCaptureResult result;
    if (rex::input::InputSystem* const input = w->Input()) input->WheelCapturePoll(kUser, &result);
    if (result.status == WheelCaptureStatus::kWaiting) {
      w->seconds_left = result.seconds_left;
      return Capture::Poll::Waiting;
    }
    w->waiting.clear();
    switch (result.status) {
      case WheelCaptureStatus::kDone:
        done(result);
        return Capture::Poll::Done;
      case WheelCaptureStatus::kNotReleased:
        w->menu.status("The pedal did not come back. Press it down once and let go.", true);
        break;
      case WheelCaptureStatus::kOwnDpad:
        w->menu.status("That is the wheel's own D-pad: nothing to assign.", false);
        break;
      case WheelCaptureStatus::kTimedOut:
        w->menu.status("Nothing came in 8 seconds. Left as it was.", true);
        break;
      default:
        w->menu.status("The wheel went away. Left as it was.", true);
        break;
    }
    return Capture::Poll::GaveUp;
  };
  c.cancel = [w] {
    if (w->could_not_start) return;
    if (rex::input::InputSystem* const input = w->Input()) input->WheelCaptureCancel(kUser);
    w->waiting.clear();
  };
  return c;
}

// ── Wheel buttons ────────────────────────────────────────────────────────────

void Assign(const WheelPtr& w, const std::string& name, const WheelCaptureResult& result) {
  const std::optional<WheelSetupInfo> info = w->Info();
  const WheelButtonPairs pairs = ParseWheelButtons(info ? info->buttons_map : w->menu.model().get(kButtonsSetting));
  bool shared = false;
  std::string taken;
  for (const auto& [n, value] : pairs) {
    if (n != name && Lower(value) == Lower(result.setting)) {
      shared = true;
      // A name the game has no use for is not worth a word.
      if (!ChangeOf(w->host.buttons, n).hidden) taken += (taken.empty() ? "" : ", ") + w->ButtonLabel(n);
    }
  }
  // The button it has already: the setting stays as it was written.
  if (shared || Lower(WheelButtonOf(pairs, name)) != Lower(result.setting)) {
    w->Set(kButtonsSetting, WithWheelButton(pairs, name, result.setting));
  }
  std::string said = w->ButtonLabel(name) + ": button " + std::to_string(result.index);
  if (!result.on_wheel) said += " on " + DeviceText(result.vendor, result.product, result.device_name);
  if (!taken.empty()) said += ", taken from " + taken;
  w->menu.status(said + ".", false);
}

void ClearButton(const WheelPtr& w, const WheelButtonPairs& pairs, const std::string& name) {
  const std::string left = WithoutWheelButton(w->host, pairs, name);
  w->Set(kButtonsSetting, left);
  w->menu.status(left == "auto" ? "No button was left, so all are on auto again." : w->ButtonLabel(name) + " has no button.",
                 false);
}

std::vector<Row> ButtonRows(const WheelPtr& w) {
  const std::optional<WheelSetupInfo> info = w->Info();
  const std::string& setting = w->menu.model().get(kButtonsSetting);
  const bool automatic = info ? info->buttons_auto : setting == "auto";
  const WheelButtonPairs pairs = ParseWheelButtons(info ? info->buttons_map : setting);

  std::vector<Row> rows;
  const std::string held_now = !info ? w->NoWheelShort() : info->raw_held.empty() ? "None" : info->raw_held;
  rows.push_back(Row::text(info ? "Buttons held now" : "Wheel", [held_now] { return held_now; }));
  for (const auto& [name, label, more] : WheelButtonRows(w->host, true)) {
    const std::string value = WheelButtonOf(pairs, name);
    std::string shown = value.empty() ? (automatic && !info ? "Auto" : "Not set") : ButtonText(value);
    if (automatic && !value.empty()) shown = "Auto (button " + value + ")";
    const auto slot = std::find(rex::input::kWheelButtonNames.begin(), rex::input::kWheelButtonNames.end(), name);
    const size_t bit = size_t(slot - rex::input::kWheelButtonNames.begin());
    if (info && bit < rex::input::kWheelButtonNames.size() && (info->names_held >> bit & 1u) != 0) {
      shown += "   held";
    }
    Capture capture = WaitFor(w, name, WheelCaptureKind::kButton, "Press the button",
                              [w, name = name](const WheelCaptureResult& r) { Assign(w, name, r); });
    if (!value.empty()) {
      capture.clear = [w, pairs, name = name] { ClearButton(w, pairs, name); };
      capture.clear_word = "no button";
    }
    rows.push_back(Row::capturing(label, [shown] { return shown; }, std::move(capture)));
    std::string help = "Choose it, then press the button on the wheel.";
    if (w->waiting == name) {
      help = "Press the button on the wheel. Esc cancels; after 8 seconds it stops by itself.";
    } else if (!info) {
      help = w->NoWheelHelp();
    } else if (!more.empty()) {
      help += " " + more;
    }
    rows.back().help = std::move(help);
  }
  rows.push_back(Row::action("All buttons", "All to auto", [w] {
    w->menu.status(w->Set(kButtonsSetting, "auto") ? "All buttons are on auto." : "All buttons are on auto already.", false);
  }));
  rows.back().help = "Auto is the usual layout of this make of wheel.";
  return rows;
}

// ── Pedals and buttons ───────────────────────────────────────────────────────

std::string AxisText(const WheelAxisInfo& a, bool whole) {
  if (a.mapped) return "Auto (the wheel's own layout)";
  std::string text = "axis " + std::to_string(a.index);
  if (!a.device_connected && !whole) return "Not connected (" + DeviceText(a.vendor, a.product, "") + ", " + text + ")";
  if (a.direction < 0) text += ", reversed";
  if (a.half) text += ", from the centre";
  if (!a.on_wheel) {
    text += " on " +
            (whole || a.device_name.empty() ? DeviceText(a.vendor, a.product, Shortened(a.device_name, 24)) : a.device_name);
    if (!a.device_connected) text += ", not connected";
  }
  return a.automatic ? "Auto (" + text + ")" : Capitalised(text);
}

// A pedal on auto that does not rest at an end of its axis: most often two pedals sharing one axis.
bool RestsMidWay(const WheelAxisInfo& a) { return a.automatic && a.centre_guess; }

// "62 %" with a bar of strokes that grows with it: the menu has no bar of its own.
std::string Percent(float fraction, const char* after = "") {
  const int percent = int(std::lround(std::clamp(fraction, 0.0f, 1.0f) * 100.0f));
  return std::to_string(percent) + " %" + after + "   " + std::string(size_t(percent * 3 / 10), '|');
}
std::string SteeringText(float steering) {
  if (std::lround(steering * 100.0f) == 0) return "Straight";
  return Percent(std::abs(steering), steering < 0.0f ? " left" : " right");
}

Row AxisCapture(const WheelPtr& w, const AxisRow& axis, const WheelAxisInfo* a) {
  const std::string& setting = w->menu.model().get(axis.setting);
  const std::string shown = a != nullptr ? AxisText(*a, false) : setting == "auto" ? "Auto" : setting;
  Capture capture = WaitFor(w, axis.setting, axis.kind, axis.prompt, [w, axis](const WheelCaptureResult& r) {
    w->Set(axis.setting, r.setting);
    std::string said = std::string(axis.label) + ": axis " + std::to_string(r.index);
    if (r.direction < 0) said += ", reversed";
    if (r.half) said += ", from the centre";
    if (!r.on_wheel) said += " on " + DeviceText(r.vendor, r.product, r.device_name);
    w->menu.status(said + ".", false);
  });
  if (setting != "auto") {
    capture.clear = [w, axis] {
      w->Set(axis.setting, "auto");
      w->menu.status(std::string(axis.label) + " is on auto.", false);
    };
    capture.clear_word = "auto";
  }
  Row row = Row::capturing(axis.label, [shown] { return shown; }, std::move(capture));
  if (w->waiting == axis.setting) {
    row.help = Capitalised(axis.how) + " B or Esc cancels.";
  } else if (a == nullptr) {
    row.help = w->NoWheelHelp();
  } else {
    row.help = std::string("Choose it, then ") + axis.how;
    if (!a->on_wheel) row.help += " Now: " + AxisText(*a, true) + ".";
  }
  return row;
}

// A text that may not fit in the value column: the row can take the cursor then, and its help has the whole of it.
Row LongText(const char* label, const std::string& text, std::string whole, Tone tone) {
  constexpr size_t kFits = 34;
  Row row = Row::text(label, [text] { return text; }, tone);
  if (text.size() > kFits || (text != whole && !whole.empty())) {
    row.takes_cursor = true;
    row.help = whole.empty() ? text : std::move(whole);
  }
  return row;
}

std::vector<Row> PedalRows(const WheelPtr& w) {
  const std::optional<WheelSetupInfo> info = w->Info();
  std::vector<Row> rows;
  rows.push_back(LongText("Wheel", info ? info->name : w->NoWheelShort(), "", Tone::Normal));
  if (info && !info->other_devices.empty()) {
    std::string all;
    for (const std::string& other : info->other_devices) all += (all.empty() ? "" : ", ") + other;
    const size_t count = info->other_devices.size();
    rows.push_back(
        LongText("Also watched", count == 1 ? all : "And " + std::to_string(count) + " other devices", all, Tone::Dim));
  }
  const bool mid_way = info && (RestsMidWay(info->accelerator_axis) || RestsMidWay(info->brake_axis));
  if (mid_way) {
    rows.push_back(Row::text("Check the pedals", [] { return std::string("One may read half pressed"); }, Tone::Marker));
  }

  const auto add = [&](const AxisRow& axis, const WheelAxisInfo* a, const std::string& now) {
    rows.push_back(AxisCapture(w, axis, a));
    if (mid_way && w->waiting.empty()) {
      rows.back().help =
          "A pedal rests mid-way. Set \"Combined\" pedals to \"Separate\" in the wheel's software, or "
          "assign each pedal here.";
    }
    rows.push_back(Row::text(axis.now_label, [now] { return now; }, info ? Tone::Normal : Tone::Dim));
  };
  add(kSteering, info ? &info->steering_axis : nullptr, info ? SteeringText(info->steering) : "-");
  add(kAccelerator, info ? &info->accelerator_axis : nullptr, info ? Percent(info->accelerator) : "-");
  add(kBrake, info ? &info->brake_axis : nullptr, info ? Percent(info->brake) : "-");

  rows.push_back(Row::open_page("Wheel buttons",
                                [w] { return std::make_unique<RowsPage>("Wheel buttons", [w] { return ButtonRows(w); }); }));
  if (!info) {
    rows.back().help = w->NoWheelHelp();
  } else {
    rows.back().help = "In use: " + DeviceText(info->vendor, info->product, Shortened(info->name, 70)) + ".";
  }
  return rows;
}

// ── Test the forces ──────────────────────────────────────────────────────────

// One visit to the page.
struct TestVisit {
  // The page was left, whichever way (B, another entry, the menu closed): a force that still plays ends with it.
  void Left() const {
    rex::input::InputSystem* const input = w->Input();
    WheelFFTestInfo ff;
    if (!pressed || input == nullptr || !input->GetWheelFFTestInfo(kUser, &ff) || !ff.playing) return;
    REXLOG_WARN("menu: the force test page was left: the test is stopped");
    input->WheelFFTest(kUser, WheelFFTestKind::kStop);
  }

  void Press(WheelFFTestKind kind) {
    pressed = kind;
    rex::input::InputSystem* const input = w->Input();
    WheelFFTestInfo ff;
    if (input == nullptr || !input->GetWheelFFTestInfo(kUser, &ff)) {
      REXLOG_WARN("menu: force test: nothing sent: {}", w->NoWheel());
      w->menu.status(w->NoWheel() + " Nothing to test.", true);
      return;
    }
    input->WheelFFTest(kUser, kind);
  }

  WheelPtr w;
  std::optional<WheelFFTestKind> pressed;   // the last one on this visit
};

// Of the effect types the wheel names, those the game wants named.
std::string UsedEffects(const std::string& all, const std::vector<std::string>& wanted) {
  std::string used;
  for (const std::string& type : wanted) {
    if (all.find(type) != std::string::npos) used += (used.empty() ? "" : ", ") + type;
  }
  return used.empty() ? all : used;
}

// "Push left: sent, the wheel accepted it." without the name the row above has already.
std::string WithoutName(const std::string& said) {
  const size_t colon = said.find(": ");
  return Capitalised(colon == std::string::npos ? said : said.substr(colon + 2));
}

std::vector<Row> TestRows(const std::shared_ptr<TestVisit>& visit) {
  const WheelPtr& w = visit->w;
  WheelFFTestInfo ff;
  rex::input::InputSystem* const input = w->Input();
  const bool wheel = input != nullptr && input->GetWheelFFTestInfo(kUser, &ff);

  // The rows these sentences name are the page's own; one that is hidden is not named.
  const std::string strength_row = w->Label("wheel_strength"), flip_row = w->Label("wheel_flip_push");
  const std::string strength =
      (strength_row.empty() ? " At " : " At " + strength_row + ", now ") + std::to_string(ff.strength_percent) + " %";
  const std::string push =
      strength + (!ff.flip_push ? "."
                                : ". " + (flip_row.empty() ? "The push is turned around" : flip_row + " is on") +
                                      ": it goes the other way.");
  std::string as_set;
  for (const char* id : {"wheel_centring", "wheel_dead_zone"}) {
    if (const std::string row = w->Label(id); !row.empty()) as_set += (as_set.empty() ? ", with " : " and ") + row;
  }
  if (!as_set.empty()) as_set += " as set";
  struct Test {
    const char* id;
    WheelFFTestKind kind;
    const char* label;
    const char* button;
    const char* does;
    std::string more;   // after what it does
  };
  const Test tests[] = {
      {"test_spring", WheelFFTestKind::kSpring, "Centring spring", "Play for 3 seconds",
       "The wheel pulls back to the middle and resists being turned.", strength + as_set + "."},
      {"test_push_left", WheelFFTestKind::kPushLeft, "Push left", "Play for 1 second", "The wheel turns to the left.", push},
      {"test_push_right", WheelFFTestKind::kPushRight, "Push right", "Play for 1 second", "The wheel turns to the right.",
       push},
      {"", WheelFFTestKind::kStop, "Stop", "Stop", "Ends a test now.",
       (wheel && ff.available ? " This wheel offers: " + UsedEffects(ff.effects, w->host.effects_used) + "." : "")},
  };
  std::vector<Row> rows;
  std::string playing;
  for (const Test& test : tests) {
    const WheelRowChange& theirs = ChangeOf(w->host.rows, test.id);
    if (WheelTestHidden(w->host, test.id)) continue;
    const std::string label = theirs.label.empty() ? std::string(test.label) : theirs.label;
    rows.push_back(Row::action(label, test.button, [visit, kind = test.kind] { visit->Press(kind); }));
    Row& row = rows.back();
    if (!wheel) {
      row.help = w->NoWheelHelp();
    } else if (!ff.available) {
      row.help = ff.why_not + " There is nothing to test.";
    } else if (visit->pressed == test.kind && !ff.playing) {
      row.help = ff.last;   // the wheel's whole answer; long when it refused
    } else {
      row.help = (theirs.help.empty() ? std::string(test.does) : theirs.help) + test.more;
    }
    if (ff.playing && ff.playing_kind == test.kind) playing = label;
  }

  std::string result = "Nothing sent yet";
  Tone tone = Tone::Dim;
  if (!wheel) {
    result = "No wheel, nothing to test";
  } else if (!ff.available) {
    result = "No force feedback on this wheel";
  } else if (ff.playing) {
    result = playing + ", " + std::to_string(int(std::ceil(ff.seconds_left))) + " s left";
    tone = Tone::Marker;
  } else if (visit->pressed) {
    result = WithoutName(ff.last);
    tone = Tone::Normal;
  } else if (!ff.enabled) {
    result = "Force feedback is off: nothing is sent";
    tone = Tone::Marker;
  }
  rows.push_back(Row::text("Result", [result] { return result; }, tone));
  return rows;
}

std::unique_ptr<Page> TestPage(const WheelPtr& w) {
  const auto visit = std::make_shared<TestVisit>(TestVisit{w, std::nullopt});
  auto page = std::make_unique<RowsPage>("Test the forces", [visit] { return TestRows(visit); });
  page->left = [visit] { visit->Left(); };
  return page;
}

// ── Steering wheel ───────────────────────────────────────────────────────────

std::vector<Row> WheelRows(const WheelPtr& w) {
  std::vector<Row> rows;
  for (const std::string& id : WheelRowIds(w->host)) {
    if (w->menu.model().find(id) != nullptr) rows.push_back(Row::setting(id));
  }
  const std::optional<WheelSetupInfo> info = w->Info();
  rows.push_back(Row::open_page(
      "Pedals and buttons", [w] { return std::make_unique<RowsPage>("Pedals and buttons", [w] { return PedalRows(w); }); }));
  rows.back().help =
      info ? "Which pedal and which button is which, set by pressing them. In use: " + Shortened(info->name, 40) + "."
           : w->NoWheelHelp();
  if (w->host.forces) {
    rows.push_back(Row::open_page("Test the forces", [w] { return TestPage(w); }));
    rows.back().help = "Plays one known force at a time, to feel what the wheel does.";
  }
  if (w->host.more_rows) {
    for (Row& row : w->host.more_rows()) rows.push_back(std::move(row));
  }
  return rows;
}

// The wheel is in use now (the dry run counts).
bool InUse(const std::function<rex::input::InputSystem*()>& input) {
  WheelFFTestInfo ff;
  rex::input::InputSystem* const in = input ? input() : nullptr;
  return in != nullptr && in->GetWheelFFTestInfo(kUser, &ff);
}

// Its forces can be sent (also true without a wheel: there is nothing they wait for).
bool ForcesInUse(const std::function<rex::input::InputSystem*()>& input) {
  WheelFFTestInfo ff;
  rex::input::InputSystem* const in = input ? input() : nullptr;
  // Of the SDK's reasons only this one goes away with a new start ("Force feedback was switched off when the wheel was
  // found ..."); a wheel that has no forces to offer will not have them then either.
  return in == nullptr || !in->GetWheelFFTestInfo(kUser, &ff) || ff.available ||
         ff.why_not.find("was switched off") == std::string::npos;
}

HostSetting HostSettingOf(WheelSetting row, const WheelHost& host) {
  using Waits = WheelSetting::Waits;
  HostSetting s;
  if (row.waits == Waits::Never) {
    s = OfCvar(std::move(row.setting), row.cvar);
  } else {
    s = DeviceSwitch(std::move(row.setting), row.cvar, [input = host.input, waits = row.waits] {
      return waits == Waits::ForWheel ? InUse(input) : ForcesInUse(input);
    });
  }
  if (host.drop_old_top_lines) s.old_top_line = row.cvar;
  return s;
}

}  // namespace

std::vector<HostSetting> WheelSettings(const WheelHost& host) {
  for (const std::string& line : WheelHostProblems(host)) REXLOG_WARN("menu: {}", line);
  std::vector<HostSetting> all;
  for (WheelSetting& row : WheelTable(host)) all.push_back(HostSettingOf(std::move(row), host));
  return all;
}

HostSetting WheelLogSetting(const WheelHost& host) { return HostSettingOf(WheelLogEntry(), host); }

std::unique_ptr<Page> MakeWheelPage(Menu& menu, std::string title, WheelHost host) {
  const auto w = std::make_shared<Wheel>(menu, title, std::move(host));
  return std::make_unique<RowsPage>(std::move(title), [w] { return WheelRows(w); });
}

}  // namespace pmenu::rexglue
