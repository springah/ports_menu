// Tests for rexglue/src/wheel_pages.cpp in a real Menu, and for the store of cvar_settings.cpp, over tests/fake_sdk. What the
// SDK's own calls do with a device is not tested here, nor is anything drawn.
#include <cstdio>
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
}

int main() {
  test_old_top_lines();
  test_told_at_setup();
  test_capture();
  test_buttons();
  test_forces();
  std::remove(kPath);
  std::printf("%d checks, %d failed\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
