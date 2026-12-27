// Tests for rexglue/src/wheel_pages.cpp in a real Menu, and for the store of cvar_settings.cpp, over tests/fake_sdk. What the
// SDK's own calls do with a device is not tested here, nor is anything drawn.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/input/input_system.h>
#include <rex/logging.h>

#include "ports_menu_rexglue/cvar_settings.h"
#include "ports_menu_rexglue/wheel_pages.h"

using namespace pmenu;
using namespace pmenu::rexglue;
using Force = rex::input::WheelFFTestKind;
using Status = rex::input::WheelCaptureStatus;

static int g_checks = 0, g_fails = 0;
#define CHECK(cond)                                               \
  do {                                                            \
    ++g_checks;                                                   \
    if (!(cond)) {                                                \
      ++g_fails;                                                  \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
    }                                                             \
  } while (0)

static const char* const kPath = "pmenu_wheel_pages_test.ini";

static void put_file(const std::string& text) { std::ofstream(kPath, std::ios::binary) << text; }

// A game: its wheel, its settings, its menu with the page behind Controls.
struct Game {
  explicit Game(WheelHost with = WheelHost(), bool log_too = false) : host(std::move(with)) {
    fake_log.clear();
    rex::cvar::fake_values = {{"wheel", "true"}, {"wheel_rotation", "270"}, {"wheel_force_feedback", "true"},
                              {"wheel_force_feedback_strength", "100"}, {"wheel_force_feedback_centring", "100"},
                              {"wheel_force_feedback_dead_zone", "0"}, {"wheel_force_feedback_light_steering", "true"},
                              {"wheel_force_feedback_flip_push", "false"}, {"wheel_steering_axis", "auto"},
                              {"wheel_accelerator_axis", "auto"}, {"wheel_brake_axis", "auto"}, {"wheel_buttons", "auto"},
                              {"wheel_log", "false"}};
    input.setup.name = "Test wheel";
    input.setup.buttons_map = "a:0 b:1";
    input.forces.available = true;
    host.input = [this] { return &input; };
    host.ini_name = "game.ini";
    settings = WheelSettings(host);
    if (log_too) settings.push_back(WheelLogSetting(host));
    lines_at_setup = fake_log;
  }
  void start() {
    for (const HostSetting& s : settings) model.add(s.setting);
    SettingsFile file;
    file.path = kPath;
    file.name = "game.ini";
    file.replace = [this](const std::filesystem::path&, const std::string& text, std::string* why) {
      if (!disk_ok) {
        *why = "disk full";
        return false;
      }
      put_file(text);
      return true;
    };
    store = MakeStore(settings, file);
    model.load(*store);
    menu = std::make_unique<Menu>(model, store.get(), Hooks());
    menu->add_category("Controls", [this] {
      return std::vector<Row>{Row::open_page("Wheel", [this] { return MakeWheelPage(*menu, "Steering wheel", host); })};
    });
    menu->add_category("Other", [] { return std::vector<Row>{Row::action("Nothing", "Do", [] {})}; });
    pads.pads[0].connected = true;
  }
  static std::string file() {
    std::ifstream in(kPath, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
  }
  void step(int n = 1) {
    while (n-- > 0) menu->update_input(pads, 1.0f / 60.0f);
  }
  // Onto the row with this label, from wherever the cursor is on its page.
  bool to(const std::string& label) {
    const auto there = [&] { return menu->focus_description().ends_with("/" + label); };
    for (int i = 0; i < 40 && !there(); ++i) menu->nav(Nav::Up);
    for (int i = 0; i < 40 && !there(); ++i) menu->nav(Nav::Down);
    if (!there()) std::printf("no row %s; the cursor is on %s\n", label.c_str(), menu->focus_description().c_str());
    return there();
  }
  bool enter(std::initializer_list<const char*> rows) {
    menu->open();
    step();
    menu->nav(Nav::Right);
    bool ok = true;
    for (const char* row : rows) {
      ok = ok && to(row);
      menu->nav(Nav::Accept);
      step();
    }
    return ok;
  }
  // Chooses a capture row; it waits after this.
  bool wait_on(const char* row) {
    const bool ok = to(row);
    menu->nav(Nav::Accept);
    step(3);
    return ok && menu->capturing();
  }

  rex::input::InputSystem input;
  WheelHost host;
  std::vector<HostSetting> settings;
  std::vector<std::string> lines_at_setup;
  bool disk_ok = true;
  Model model;
  std::unique_ptr<Store> store;
  std::unique_ptr<Menu> menu;
  RawInput pads;
};

// "wheel_rotation = 900" above the first section, through the real store.
static void test_old_top_lines() {
  const std::string old = "# head\r\nwheel_rotation = 900\r\nother = 1\r\n\r\n[Wheel]\r\nrotation = 270   # degrees\r\nlog = false\r\n";
  WheelHost host;
  host.drop_old_top_lines = true;
  put_file(old);
  Game g(host, true);
  CHECK(g.settings.size() == 13);
  for (const HostSetting& s : g.settings) CHECK(!s.old_top_line.empty() && rex::cvar::fake_values.count(s.old_top_line) == 1);
  rex::cvar::fake_values["wheel_rotation"] = "900";   // the SDK read the old line last
  g.start();
  CHECK(g.model.get("wheel_rotation") == "900" && Game::file() == old);   // loading writes nothing
  // another setting's save leaves the line alone
  CHECK(g.model.set("wheel_strength", "50") && g.model.save(*g.store));
  CHECK(Game::file().find("wheel_rotation = 900\r\n") != std::string::npos && Game::file().find("force_feedback_strength = 50\r\n") != std::string::npos);
  // a save that fails changes nothing, and the next one does both
  g.disk_ok = false;
  std::string why;
  CHECK(g.model.set("wheel_rotation", "540") && !g.model.save(*g.store, nullptr, &why) && why == "game.ini: disk full");
  CHECK(Game::file().find("wheel_rotation = 900") != std::string::npos && g.model.unsaved());
  g.disk_ok = true;
  CHECK(g.model.save(*g.store) && !g.model.unsaved());
  CHECK(Game::file() == "# head\r\nother = 1\r\n\r\n[Wheel]\r\nrotation = 540   # degrees\r\nlog = false\r\nforce_feedback_strength = 50\r\n");
  CHECK(fake_log.back().find("the old line wheel_rotation taken out") != std::string::npos);

  // without it the store leaves such a line where it is
  put_file(old);
  Game plain;
  for (const HostSetting& s : plain.settings) CHECK(s.old_top_line.empty());
  plain.start();
  CHECK(plain.model.set("wheel_rotation", "540") && plain.model.save(*plain.store));
  CHECK(Game::file().starts_with("# head\r\nwheel_rotation = 900\r\nother = 1\r\n"));
}

// What is wrong with a host is in the log when it hands the settings over, once, and not each time the page opens.
static void test_told_at_setup() {
  WheelHost host;
  host.rows["wheel_light_sterring"].hidden = true;
  host.rows["wheel_strength"].fallback = "30 %";
  host.buttons["gear9"].hidden = true;
  Game g(host);
  CHECK(g.lines_at_setup.size() == 3);
  g.start();
  CHECK(g.enter({"Wheel"}) && fake_log.size() == 3);
  Game fine;
  CHECK(fine.lines_at_setup.empty());
  // a default between the row's own steps, with the step that has it: shown as it is, and what a reset goes back to
  WheelHost fives;
  fives.rows["wheel_strength"].fallback = "35";
  CHECK(Game(fives).lines_at_setup.size() == 1);
  fives.rows["wheel_strength"].step = 5;
  Game five(fives);
  CHECK(five.lines_at_setup.empty());
  const auto row = std::find_if(five.settings.begin(), five.settings.end(), [](const HostSetting& s) { return s.setting.id == "wheel_strength"; });
  CHECK(row != five.settings.end() && row->setting.fallback == "35" && row->setting.step == 5);
}

static void test_capture() {
  put_file("[Wheel]\n");
  Game g;
  g.start();
  CHECK(g.enter({"Wheel", "Pedals and buttons"}) && g.wait_on("Brake") && g.input.starts == 1 && g.input.polls > 0);
  // the answer goes to the setting, and to the file when the menu closes
  g.input.capture.status = Status::kDone;
  g.input.capture.setting = "2-";
  g.input.capture.index = 2;
  g.input.capture.direction = -1;
  g.step(3);
  CHECK(!g.menu->capturing() && g.model.get("wheel_brake_axis") == "2-" && g.menu->status_text() == "Brake: axis 2, reversed.");
  // nothing came, and the wheel went away
  CHECK(g.wait_on("Brake"));
  g.input.capture.status = Status::kTimedOut;
  g.step(2);
  CHECK(!g.menu->capturing() && g.menu->status_text() == "Nothing came in 8 seconds. Left as it was.");
  CHECK(g.wait_on("Brake"));
  g.input.capture.status = Status::kCancelled;
  g.step(2);
  CHECK(g.menu->status_text() == "The wheel went away. Left as it was." && g.model.get("wheel_brake_axis") == "2-" && g.input.cancels == 0);
  // B ends the wait for an axis
  CHECK(g.wait_on("Brake"));
  g.pads.pads[0].b = true;
  g.step(2);
  g.pads.pads[0].b = false;
  g.step(2);
  CHECK(!g.menu->capturing() && g.input.cancels == 1 && g.menu->is_open());
  // the menu closed while a row waits
  CHECK(g.wait_on("Steering"));
  g.menu->close();
  g.step(2);
  CHECK(!g.menu->capturing() && g.input.cancels == 2 && g.input.starts == 5);
  CHECK(Game::file() == "[Wheel]\nbrake_axis = 2-\n");

  // the game ends with a page open and a row waiting: the menu goes while it is open
  Game quit;
  quit.start();
  CHECK(quit.enter({"Wheel", "Pedals and buttons"}) && quit.wait_on("Accelerator") && quit.input.cancels == 0);
  quit.menu.reset();
  CHECK(quit.input.cancels == 1 && quit.input.starts == 1);
}

static void test_buttons() {
  WheelHost host;
  host.buttons["gear1"].hidden = true;
  Game g(host);
  g.input.setup.buttons_auto = false;
  g.input.setup.buttons_map = "a:0 gear1:5";
  rex::cvar::fake_values["wheel_buttons"] = "a:0 gear1:5";
  g.start();
  CHECK(g.enter({"Wheel", "Pedals and buttons", "Wheel buttons"}));
  // B is a button like any other there
  CHECK(g.wait_on("X"));
  g.pads.pads[0].b = true;
  g.step(2);
  CHECK(g.menu->capturing() && g.input.cancels == 0);
  // a button that only a hidden name had: taken, and not a word about it
  g.input.capture.status = Status::kDone;
  g.input.capture.setting = "5";
  g.input.capture.index = 5;
  g.step(2);
  g.pads.pads[0].b = false;
  g.step(3);
  CHECK(!g.menu->capturing() && g.model.get("wheel_buttons") == "a:0 x:5" && g.menu->status_text() == "X: button 5.");
  // the last one with a row cleared: all on auto again, though the hidden one had a button
  CHECK(g.to("A"));
  g.menu->nav(Nav::Clear);
  CHECK(g.model.get("wheel_buttons") == "auto" && g.menu->status_text() == "No button was left, so all are on auto again.");
}

// A new button for a name that has one asks; the SDK's map follows the setting here as it does there.
static void test_several_buttons() {
  Game g;
  const auto put = [&g](const std::string& text) {
    g.input.setup.buttons_auto = false;
    g.input.setup.buttons_map = text;
    rex::cvar::fake_values["wheel_buttons"] = text;
  };
  const std::string first = "a:5 gear1:044F:B660/0 gear2:044F:B660/1";
  put(first);
  const std::string before = "[Wheel]\nbuttons = " + first + "\n";
  put_file(before);
  g.start();
  const auto now = [&g] { return g.model.get("wheel_buttons"); };
  // Chooses the row, which waits at once whatever it has, and answers with a button of the shifter ("044F:B660/2") or the wheel.
  // The wheel's button comes as pad A too, and stays down for a while: that must not answer the page that asks.
  const auto press = [&](const char* row, const std::string& setting) {
    const bool waits = g.wait_on(row);
    g.input.capture.status = Status::kDone;
    g.input.capture.setting = setting;
    const size_t slash = setting.find('/');
    g.input.capture.index = std::atoi(setting.c_str() + (slash == std::string::npos ? 0 : slash + 1));
    g.input.capture.on_wheel = slash == std::string::npos;
    g.input.capture.vendor = 0x044F;
    g.input.capture.product = 0xB660;
    g.pads.pads[0].a = true;
    g.step(5);
    g.pads.pads[0].a = false;
    g.step(3);
    return waits && !g.menu->capturing();
  };
  const auto at = [&g] { return g.menu->focus_description(); };
  const auto answer = [&](const std::string& text) {
    const bool ok = g.to(text);
    g.menu->nav(Nav::Accept);
    if (now() != "auto") put(now());
    g.step(3);
    return ok;
  };
  CHECK(g.enter({"Wheel", "Pedals and buttons", "Wheel buttons"}));

  // leave: by its answer and by B
  CHECK(press("Gear 1", "044F:B660/2") && at() == "pane:Gear 1/Add it: any of them does it");
  CHECK(now() == first && answer("Leave it as it is") && at() == "pane:Wheel buttons/Gear 1");
  CHECK(press("Gear 1", "044F:B660/2"));
  g.menu->nav(Nav::Back);
  CHECK(at() == "pane:Wheel buttons/Gear 1" && now() == first && !g.model.unsaved());
  // the one it has, and it is the only one: nothing to ask, nothing changed
  CHECK(press("Gear 1", "044F:b660/0") && at() == "pane:Wheel buttons/Gear 1" && now() == first);
  CHECK(g.menu->status_text() == "Gear 1: button 0 on 044F:B660." && !g.model.unsaved());

  // add
  CHECK(press("Gear 1", "044F:B660/2") && answer("Add it: any of them does it"));
  CHECK(now() == "a:5 gear1:044F:B660/0 gear1:044F:B660/2 gear2:044F:B660/1");
  CHECK(g.menu->status_text() == "Gear 1: added button 2 on 044F:B660.");
  // another gear's: taken from it once the answer is given, and said
  CHECK(press("Gear 1", "044F:B660/1") && now() == "a:5 gear1:044F:B660/0 gear1:044F:B660/2 gear2:044F:B660/1");
  CHECK(answer("Add it: any of them does it") && now() == "a:5 gear1:044F:B660/0 gear1:044F:B660/2 gear1:044F:B660/1");
  CHECK(g.menu->status_text() == "Gear 1: added button 1 on 044F:B660, taken from Gear 2.");
  // four at most: a fifth can only replace, and the cursor is on the safe answer
  CHECK(press("Gear 1", "6") && answer("Add it: any of them does it"));
  CHECK(now() == "a:5 gear1:044F:B660/0 gear1:044F:B660/2 gear1:044F:B660/1 gear1:6");
  CHECK(press("Gear 1", "7") && at() == "pane:Gear 1/Leave it as it is");
  g.menu->nav(Nav::Down);
  CHECK(at() == "pane:Gear 1/Replace the old ones");
  g.menu->nav(Nav::Back);

  // one of several pressed again: it can go; the cursor is on the safe answer
  CHECK(press("Gear 1", "044F:B660/1") && at() == "pane:Gear 1/Leave it as it is" && answer("Take this button away"));
  CHECK(now() == "a:5 gear1:044F:B660/0 gear1:044F:B660/2 gear1:6");
  CHECK(g.menu->status_text() == "Gear 1: buttons 0 on 044F:B660, 2 on 044F:B660 and 6.");
  // replace: all it had go
  CHECK(press("Gear 1", "044F:B660/3") && answer("Replace the old ones"));
  CHECK(now() == "a:5 gear1:044F:B660/3");
  CHECK(press("Gear 1", "044F:B660/4") && answer("Replace the old one"));
  CHECK(now() == "a:5 gear1:044F:B660/4" && g.menu->status_text() == "Gear 1: button 4 on 044F:B660.");
  // any action, not gears alone; X on the row takes all of them
  CHECK(press("A", "7") && answer("Add it: any of them does it") && now() == "a:5 a:7 gear1:044F:B660/4");
  CHECK(g.to("A"));
  g.menu->nav(Nav::Clear);
  put(now());
  g.step(2);
  CHECK(now() == "gear1:044F:B660/4" && g.menu->status_text() == "A has no button.");
  // a name without a button: taken at once, also from another
  CHECK(press("Gear 2", "044F:B660/4") && at() == "pane:Wheel buttons/Gear 2" && now() == "gear2:044F:B660/4");
  CHECK(g.menu->status_text() == "Gear 2: button 4 on 044F:B660, taken from Gear 1.");
  // on auto nothing is asked: what it gives is nobody's choice
  g.input.setup.buttons_auto = true;
  g.input.setup.buttons_map = "a:0 b:1";
  g.step(2);
  CHECK(press("A", "9") && at() == "pane:Wheel buttons/A" && now() == "b:1 a:9");
  CHECK(Game::file() == before);   // written when the menu closes
  g.menu->close();
  CHECK(Game::file() == "[Wheel]\nbuttons = b:1 a:9\n");
}

// "Undo changes" while the question stands, and after an answer: an answer goes by what there is at that moment.
static void test_undo_and_the_question() {
  const std::string first = "a:5 gear1:0 gear2:1";
  const auto run = [&](const std::string& before_question, const std::string& pressed, const std::string& answer, bool undo_first,
                       const std::string& at_start) {
    put_file("[Wheel]\nbuttons = " + at_start + "\n");
    Game g;
    const auto follow = [&g] {
      const std::string now = g.model.get("wheel_buttons");
      g.input.setup.buttons_auto = now == "auto";
      g.input.setup.buttons_map = now == "auto" ? "a:0 b:1 gear1:12" : now;
    };
    rex::cvar::fake_values["wheel_buttons"] = at_start;
    g.start();
    follow();
    CHECK(g.enter({"Wheel", "Pedals and buttons", "Wheel buttons"}));
    if (!before_question.empty()) g.model.set("wheel_buttons", before_question);   // a change made before
    follow();
    g.step(2);
    CHECK(g.wait_on("Gear 1"));
    g.input.capture.status = Status::kDone;
    g.input.capture.setting = pressed;
    g.input.capture.index = std::atoi(pressed.c_str());
    g.step(5);
    if (undo_first) {
      g.model.undo();
      follow();
    }
    CHECK(g.to(answer));
    g.menu->nav(Nav::Accept);
    follow();
    g.step(3);
    if (!undo_first) g.model.undo();
    return g.model.get("wheel_buttons");
  };
  // the change to A was undone while the question stood: it does not come back with the answer
  CHECK(run("a:7 gear1:0 gear2:1", "2", "Add it: any of them does it", true, first) == "a:5 gear1:0 gear1:2 gear2:1");
  CHECK(run("a:7 gear1:0 gear2:1", "2", "Replace the old one", true, first) == "a:5 gear2:1 gear1:2");
  // the button that would go is gone already
  CHECK(run("a:5 gear1:0 gear1:2 gear2:1", "2", "Take this button away", true, first) == first);
  // undone back to auto, which is nobody's choice: nothing to add it to
  CHECK(run("a:7 gear1:3", "2", "Add it: any of them does it", true, "auto") == "a:0 b:1 gear1:2");
  // undone back to four: a fifth is not written
  CHECK(run("gear1:0", "9", "Add it: any of them does it", true, "gear1:0 gear1:1 gear1:2 gear1:3") == "gear1:0 gear1:1 gear1:2 gear1:3");
  // undo after an answer: as the menu opened with it
  CHECK(run("", "2", "Add it: any of them does it", false, first) == first);
}

static void test_forces() {
  using Forces = std::vector<Force>;
  // however the page is left, the test that plays is stopped, once
  const auto left_by = [](const std::function<void(Game&)>& leave) {
    Game g;
    g.start();
    const bool there = g.enter({"Wheel", "Test the forces"}) && g.to("Push left");
    g.menu->nav(Nav::Accept);
    g.step();
    const bool played = g.input.tests == Forces{Force::kPushLeft};
    leave(g);
    return there && played && g.input.tests == Forces{Force::kPushLeft, Force::kStop};
  };
  CHECK(left_by([](Game& g) { g.menu->nav(Nav::Back); }));
  CHECK(left_by([](Game& g) { g.menu->nav(Nav::NextEntry); }));
  CHECK(left_by([](Game& g) { g.menu->close(); }));
  CHECK(left_by([](Game& g) { g.menu.reset(); }));   // the game ends with the test playing
  // one that is over is not stopped again
  Game over;
  over.start();
  CHECK(over.enter({"Wheel", "Test the forces", "Push right"}));
  over.input.forces.playing = false;
  over.menu->close();
  CHECK(over.input.tests == Forces{Force::kPushRight});

  // no centring row, no spring test
  WheelHost host;
  host.rows["wheel_centring"].hidden = true;
  Game g(host);
  g.start();
  CHECK(g.enter({"Wheel", "Test the forces"}) && g.menu->focus_description().ends_with("/Push left"));

  // the game's own rows: once a push has played on this visit and none plays now
  WheelHost asks;
  std::string told;
  asks.after_pushes = [&told](bool left, bool right) {
    told = std::string(left ? "left " : "") + (right ? "right" : "");
    return std::vector<Row>{Row::action("Did it turn?", "Answer", [] {})};
  };
  Game q(asks);
  q.start();
  CHECK(q.enter({"Wheel", "Test the forces"}) && told.empty() && !q.to("Did it turn?"));
  CHECK(q.to("Centring spring"));
  q.menu->nav(Nav::Accept);
  q.step();
  q.input.forces.playing = false;
  q.step();
  CHECK(!q.to("Did it turn?") && told.empty());   // the spring asks nothing
  CHECK(q.to("Push left"));
  q.menu->nav(Nav::Accept);
  q.step();
  q.step();
  CHECK(!q.to("Did it turn?") && told.empty());   // it plays still
  q.input.forces.playing = false;
  q.step();
  q.step();
  CHECK(q.to("Did it turn?") && told == "left " && q.to("Push right"));
  q.menu->nav(Nav::Accept);
  q.step();
  q.step();
  q.input.forces.playing = false;
  q.step();
  q.step();
  CHECK(q.to("Did it turn?") && told == "left right");
  // another visit begins afresh
  q.menu->nav(Nav::Back);
  q.step();
  told.clear();
  CHECK(q.to("Test the forces"));
  q.menu->nav(Nav::Accept);
  q.step();
  q.step();
  CHECK(told.empty() && !q.to("Did it turn?"));
}

int main() {
  test_old_top_lines();
  test_told_at_setup();
  test_capture();
  test_buttons();
  test_several_buttons();
  test_undo_and_the_question();
  test_forces();
  std::remove(kPath);
  std::printf("%d checks, %d failed\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
