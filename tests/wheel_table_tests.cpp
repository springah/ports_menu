// Tests for rexglue/src/wheel_table.cpp: the settings of the steering wheel pages, the rows a game leaves out or words its own
// way, and the text of the `buttons` setting. Nothing of the SDK, so nothing of the pages themselves.
#include <algorithm>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "wheel_table.h"

using namespace pmenu;
using namespace pmenu::rexglue;

static int g_checks = 0, g_fails = 0;
#define CHECK(cond)                                               \
  do {                                                            \
    ++g_checks;                                                   \
    if (!(cond)) {                                                \
      ++g_fails;                                                  \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
    }                                                             \
  } while (0)

using Ids = std::vector<std::string>;

static const WheelSetting* find(const std::vector<WheelSetting>& all, const std::string& id) {
  for (const WheelSetting& s : all)
    if (s.setting.id == id) return &s;
  return nullptr;
}

static void test_table() {
  // id, ini key, the SDK's setting, default: what is in players' files and must not move
  const char* const expected[][4] = {
      {"wheel_enabled", "enabled", "wheel", "true"},
      {"wheel_rotation", "rotation", "wheel_rotation", "270"},
      {"wheel_force_feedback", "force_feedback", "wheel_force_feedback", "true"},
      {"wheel_strength", "force_feedback_strength", "wheel_force_feedback_strength", "100"},
      {"wheel_centring", "force_feedback_centring", "wheel_force_feedback_centring", "100"},
      {"wheel_dead_zone", "force_feedback_dead_zone", "wheel_force_feedback_dead_zone", "0"},
      {"wheel_light_steering", "force_feedback_light_steering", "wheel_force_feedback_light_steering", "true"},
      {"wheel_flip_push", "force_feedback_flip_push", "wheel_force_feedback_flip_push", "false"},
      {"wheel_steering_axis", "steering_axis", "wheel_steering_axis", "auto"},
      {"wheel_accelerator_axis", "accelerator_axis", "wheel_accelerator_axis", "auto"},
      {"wheel_brake_axis", "brake_axis", "wheel_brake_axis", "auto"},
      {"wheel_buttons", "buttons", "wheel_buttons", "auto"},
  };
  const std::vector<WheelSetting> all = WheelTable({});
  CHECK(all.size() == std::size(expected));
  for (size_t i = 0; i < std::min(all.size(), std::size(expected)); ++i) {
    const Setting& s = all[i].setting;
    CHECK(s.id == expected[i][0] && s.section == "Wheel" && s.key == expected[i][1]);
    CHECK(all[i].cvar == std::string(expected[i][2]) && s.fallback == expected[i][3]);
    std::string out;
    CHECK(Model::normalise(s, s.fallback, out) && out == s.fallback);
    CHECK(!s.apply && !s.waits && s.when == When::Now);
  }
  // the words, by their row: a changed one shows in every game
  const std::map<std::string, std::pair<std::string, std::string>> words = {
      {"wheel_enabled", {"Use a steering wheel", "Gives a wheel to player 1. Switched on, it may need plugging in again."}},
      {"wheel_rotation", {"Wheel rotation", "Degrees the wheel turns from one end to the other. The same number as in the wheel's own software."}},
      {"wheel_force_feedback", {"Force feedback", "The game's forces on the wheel."}},
      {"wheel_strength", {"Strength", "Every force, in percent of what the game asks for."}},
      {"wheel_centring", {"Centring spring", "The pull back to the middle, on top of Strength. Collisions keep their push."}},
      {"wheel_dead_zone", {"Centre dead zone", "The part around the middle where the centring spring does not pull."}},
      {"wheel_light_steering", {"Light steering", "The lighter steering the game asks for while driving. Off may calm a wheel that swings from side to side."}},
      {"wheel_flip_push", {"Reverse collision push", "For a wheel that pushes toward the wall instead of away from it."}},
  };
  for (const auto& [id, text] : words) {
    const WheelSetting* s = find(all, id);
    CHECK(s != nullptr && s->setting.label == text.first && s->setting.help == text.second);
  }
  const auto range = [&](const char* id, int min, int max, int step, const char* unit) {
    const WheelSetting* s = find(all, id);
    return s != nullptr && s->setting.kind == Kind::Slider && s->setting.min == min && s->setting.max == max &&
           s->setting.step == step && s->setting.unit == unit;
  };
  CHECK(range("wheel_rotation", 90, 1440, 10, " degrees") && range("wheel_strength", 0, 400, 10, " %"));
  CHECK(range("wheel_centring", 0, 200, 10, " %") && range("wheel_dead_zone", 0, 25, 1, " %"));
  for (const WheelSetting& s : all) {
    using Waits = WheelSetting::Waits;
    CHECK(s.waits == (s.setting.id == "wheel_enabled"          ? Waits::ForWheel
                      : s.setting.id == "wheel_force_feedback" ? Waits::ForForces
                                                               : Waits::Never));
  }
  const WheelSetting log = WheelLogEntry();
  CHECK(log.setting.id == "wheel_log" && log.setting.section == "Wheel" && log.setting.key == "log" && log.setting.fallback == "false");
  CHECK(log.cvar == std::string("wheel_log") && log.setting.kind == Kind::Toggle);
}

// The menu's model over the table: what a file has comes in and goes out as it is, a captured value too.
static void test_model() {
  Model model;
  for (WheelSetting& s : WheelTable({})) model.add(std::move(s.setting));
  std::map<std::string, std::string> file = {{"rotation", "900"}, {"brake_axis", "1DD2:100C/1+"}, {"enabled", "false"}};
  std::vector<Change> written;
  CallbackStore store(
      [&](const std::string& section, const std::string& key, std::string& value) {
        const auto it = file.find(key);
        if (section != "Wheel" || it == file.end()) return false;
        value = it->second;
        return true;
      },
      [&](const std::vector<Change>& changes, std::string*) {
        written = changes;
        return true;
      });
  model.load(store);
  CHECK(model.get("wheel_rotation") == "900" && model.get("wheel_brake_axis") == "1DD2:100C/1+" && !model.get_bool("wheel_enabled"));
  CHECK(model.get("wheel_strength") == "100" && model.get("wheel_buttons") == "auto" && !model.unsaved());
  CHECK(model.set("wheel_buttons", "a:0 b:1DD2:100C/3") && model.set("wheel_brake_axis", "auto") && model.save(store));
  CHECK(written.size() == 2);
  for (const Change& c : written)
    CHECK(c.section == "Wheel" && (c.key == "buttons" ? c.value == "a:0 b:1DD2:100C/3" : c.key == "brake_axis" && c.value == "auto"));
}

static void test_rows() {
  const Ids every = {"wheel_enabled",  "wheel_rotation",  "wheel_force_feedback", "wheel_strength",
                     "wheel_centring", "wheel_dead_zone", "wheel_light_steering", "wheel_flip_push"};
  CHECK(WheelRowIds({}) == every);

  WheelHost host;
  host.rows["wheel_light_steering"].hidden = true;
  host.rows["wheel_centring"].hidden = true;
  host.rows["wheel_dead_zone"].hidden = true;
  host.rows["wheel_flip_push"] = {"Reverse the forces", "Turns every force around."};
  host.rows["wheel_enabled"].fallback = "false";
  host.rows["test_spring"].hidden = true;
  CHECK(WheelRowIds(host) == Ids({"wheel_enabled", "wheel_rotation", "wheel_force_feedback", "wheel_strength", "wheel_flip_push"}));
  const std::vector<WheelSetting> all = WheelTable(host);
  CHECK(all.size() == 9 && find(all, "wheel_centring") == nullptr && find(all, "wheel_buttons") != nullptr);
  const std::vector<WheelSetting> plain = WheelTable({});
  if (const WheelSetting *flip = find(all, "wheel_flip_push"), *was = find(plain, "wheel_flip_push"); flip != nullptr && was != nullptr) {
    CHECK(flip->setting.label == "Reverse the forces" && flip->setting.help == "Turns every force around.");
    CHECK(flip->setting.fallback == "false" && flip->setting.key == was->setting.key && flip->cvar == std::string(was->cvar));
  }
  if (const WheelSetting *on = find(all, "wheel_enabled"), *was = find(plain, "wheel_enabled"); on != nullptr && was != nullptr)
    CHECK(on->setting.fallback == "false" && on->setting.label == was->setting.label && on->setting.help == was->setting.help);
  CHECK(WheelHostProblems(host).empty() && WheelHostProblems({}).empty());

  WheelHost quiet;
  quiet.forces = false;
  CHECK(WheelRowIds(quiet) == Ids({"wheel_enabled", "wheel_rotation"}) && WheelTable(quiet).size() == 6);

  host.rows["wheel_rotatoin"].hidden = true;
  host.rows["wheel_buttons"].hidden = true;   // the page itself cannot be left out
  host.buttons["gear7"].hidden = true;
  const Ids lines = WheelHostProblems(host);
  CHECK(lines.size() == 3 && lines[0].find("\"wheel_buttons\"") != std::string::npos);
  CHECK(lines.size() == 3 && lines[1].find("\"wheel_rotatoin\"") != std::string::npos && lines[2].find("\"gear7\"") != std::string::npos);
  CHECK(find(WheelTable(host), "wheel_buttons") != nullptr);
}

// A default the row cannot show is not passed over.
static void test_defaults() {
  const auto given = [](const char* id, const char* fallback, const char* used, bool told) {
    WheelHost host;
    host.rows[id].fallback = fallback;
    const std::vector<WheelSetting> all = WheelTable(host);
    const WheelSetting* s = find(all, id);
    const Ids lines = WheelHostProblems(host);
    // the model takes it as it is: what the log says is what a reset gives
    Model model;
    const std::string kept = s != nullptr ? model.add(s->setting).fallback : "";
    return kept == used && (told ? lines.size() == 1 && lines[0].find(id) != std::string::npos &&
                                       lines[0].find("\"" + std::string(fallback) + "\"") != std::string::npos &&
                                       lines[0].find(std::string(" ") + used + " is used") != std::string::npos
                                 : lines.empty());
  };
  CHECK(given("wheel_strength", "30", "30", false) && given("wheel_strength", "0", "0", false));
  CHECK(given("wheel_strength", "25", "30", true));
  CHECK(given("wheel_strength", "30 %", "30", true) && given("wheel_strength", "30%", "30", true));
  CHECK(given("wheel_rotation", "900 degrees", "900", true));
  CHECK(given("wheel_strength", "500", "400", true) && given("wheel_strength", "thirty", "100", true) && given("wheel_strength", "%", "100", true));
  CHECK(given("wheel_enabled", "false", "false", false) && given("wheel_enabled", "off", "false", true) && given("wheel_enabled", "nope", "true", true));
}

static void test_spring_test() {
  WheelHost host;
  CHECK(!WheelTestHidden(host, "test_spring") && !WheelTestHidden(host, "test_push_left") && !WheelTestHidden(host, ""));
  host.rows["wheel_centring"].hidden = true;
  CHECK(WheelTestHidden(host, "test_spring") && !WheelTestHidden(host, "test_push_left"));
  host.rows["test_push_left"].hidden = true;
  CHECK(WheelTestHidden(host, "test_push_left") && !WheelTestHidden(host, "test_push_right"));
}

static void test_button_rows() {
  const std::vector<WheelButton> every = WheelButtonRows({}, true);
  std::set<std::string> names;
  for (const WheelButton& b : every) names.insert(b.name);
  CHECK(every.size() == 22 && names.size() == 22 && every.front().label == "A" && every.back().name == "right");

  WheelHost host;
  host.buttons["x"] = {"Handbrake (X)", "Also in the menus."};
  host.buttons["gear1"] = {"First", "", "", true};
  const std::vector<WheelButton> shown = WheelButtonRows(host, true), all = WheelButtonRows(host, false);
  CHECK(shown.size() == 21 && all.size() == 22);
  CHECK(shown[2].name == "x" && shown[2].label == "Handbrake (X)" && shown[2].help == "Also in the menus.");
  CHECK(std::none_of(shown.begin(), shown.end(), [](const WheelButton& b) { return b.name == "gear1"; }));
  CHECK(shown[8].name == "gear2" && shown[8].help == "For a shifter with a place for each gear.");
}

static void test_button_text() {
  const WheelButtonPairs pairs = ParseWheelButtons("A:0, b=1;x:1DD2:100C/3\tstray a:7 :9");
  using Values = std::vector<std::string>;
  CHECK(pairs.size() == 5 && WheelButtonsOf(pairs, "a") == Values({"0", "7"}) && WheelButtonsOf(pairs, "b") == Values{"1"});
  CHECK(WheelButtonsOf(pairs, "x") == Values{"1DD2:100C/3"} && WheelButtonsOf(pairs, "y").empty());
  CHECK(WheelButtonsOf(ParseWheelButtons("a:1DD2:100C/3 a:1dd2:100c/3 a:4"), "a") == Values({"1DD2:100C/3", "4"}));   // each once
  CHECK(WheelButtonsOf(ParseWheelButtons("a:1 a:2 a:3 a:4 a:5"), "a") == Values({"1", "2", "3", "4"}));   // four count
  CHECK(ParseWheelButtons("").empty() && ParseWheelButtons("auto").empty());

  const WheelButtonPairs two = ParseWheelButtons("a:0 b:1 x:1DD2:100C/3");
  CHECK(WithWheelButton(two, "y", "5") == "a:0 b:1 x:1DD2:100C/3 y:5");
  CHECK(WithWheelButton(two, "b", "5") == "a:0 x:1DD2:100C/3 b:5");
  CHECK(WithWheelButton(two, "b", "0") == "x:1DD2:100C/3 b:0");              // taken from a
  CHECK(WithWheelButton(two, "b", "1dd2:100c/3") == "a:0 b:1dd2:100c/3");   // the same button in small letters
  // one more: beside the name's others, and taken from who had it, whose other button stays
  CHECK(WithWheelButton(two, "a", "5", true) == "a:0 a:5 b:1 x:1DD2:100C/3");
  CHECK(WithWheelButton(two, "a", "1", true) == "a:0 a:1 x:1DD2:100C/3");
  CHECK(WithWheelButton(two, "y", "5", true) == "a:0 b:1 x:1DD2:100C/3 y:5");
  const WheelButtonPairs many = ParseWheelButtons("a:0 a:5 b:1 b:6");
  CHECK(WithWheelButton(many, "a", "6", true) == "a:0 a:5 a:6 b:1");
  CHECK(WithWheelButton(many, "a", "7") == "b:1 b:6 a:7");   // all of a's go

  WheelHost host;
  CHECK(WithoutWheelButton(host, two, "b") == "a:0 x:1DD2:100C/3" && WithoutWheelButton(host, ParseWheelButtons("a:0"), "a") == "auto");
  CHECK(WithoutWheelButton(host, ParseWheelButtons("a:0 gear1:5"), "a") == "gear1:5");
  CHECK(WithoutWheelButton(host, many, "a", "0") == "a:5 b:1 b:6" && WithoutWheelButton(host, many, "a") == "b:1 b:6");
  CHECK(WithoutWheelButton(host, ParseWheelButtons("a:0"), "a", "0") == "auto");
  host.buttons["gear1"].hidden = true;   // nothing on the page has a button then
  CHECK(WithoutWheelButton(host, ParseWheelButtons("a:0 gear1:5"), "a") == "auto");
  CHECK(WithoutWheelButton(host, ParseWheelButtons("a:0 b:1 gear1:5"), "a") == "b:1 gear1:5");
}

static void test_button_words() {
  using Values = std::vector<std::string>;
  CHECK(ButtonsText({"5"}) == "Button 5" && ButtonsText({"044F:B660/0"}) == "Button 0 on 044F:B660");
  CHECK(ButtonsText({"044F:B660/0", "044f:b660/2", "044F:B660/4"}) == "Buttons 0, 2 and 4 on 044F:B660");
  CHECK(ButtonsText({"044F:B660/0", "9"}) == "Buttons 0 on 044F:B660 and 9" && ButtonsText({"044F:B660/0", "9"}, false) == "Buttons 0 and 9");
  CHECK(ButtonsText({"0", "9"}) == "Buttons 0 and 9");
  // a row: one button as it always was, several with the one that is held, the devices only where they fit
  const Values one = {"044F:B660/0"}, two = {"044F:B660/0", "044F:B660/2"}, mixed = {"12", "044F:B660/11", "1DD2:100C/3", "13"};
  CHECK(ButtonsShown(one, false, "", "gear1") == "Button 0 on 044F:B660");
  CHECK(ButtonsShown(one, true, "gear1:044F:B660/0", "gear1") == "Button 0 on 044F:B660   held");
  CHECK(ButtonsShown(two, false, "", "gear1") == "Buttons 0 and 2 on 044F:B660");
  CHECK(ButtonsShown(two, true, "a:5 gear1:044F:B660/2", "gear1") == "Buttons 0 and 2   held: 2");
  CHECK(ButtonsShown(two, true, "gear1:044F:B660/0 gear1:044F:B660/2", "gear1") == "Buttons 0 and 2   held: 0, 2");
  CHECK(ButtonsShown(mixed, false, "", "a") == "Buttons 12, 11, 3 and 13");
  // one button on two gears
  WheelHost host;
  host.buttons["gear1"].label = "First";
  const WheelButtonPairs pairs = ParseWheelButtons("a:5 b:5 gear1:044F:B660/0 gear2:044f:b660/0 gear2:7 gear3:8");
  CHECK(AlsoOnALowerGear(host, pairs, "gear2") == "Button 0 on 044f:b660 is on First too, and the lower gear counts.");
  CHECK(AlsoOnALowerGear(host, pairs, "gear1").empty() && AlsoOnALowerGear(host, pairs, "gear3").empty());
  CHECK(AlsoOnALowerGear(host, pairs, "b").empty());   // only gears shut each other out
}

int main() {
  test_table();
  test_model();
  test_rows();
  test_defaults();
  test_spring_test();
  test_button_rows();
  test_button_text();
  test_button_words();
  std::printf("%d checks, %d failed\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
