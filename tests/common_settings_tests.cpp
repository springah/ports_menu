// Tests for rexglue/src/common_settings.cpp: the rows as players' files need them, through the real store and model, over
// tests/fake_sdk. Two made-up games take them, each with its own way to read a file. Nothing is drawn.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "ports_menu_rexglue/common_settings.h"
#include "ports_menu_rexglue/ini_edit.h"

using namespace pmenu;
using namespace pmenu::rexglue;
using Strings = std::vector<std::string>;

static int g_checks = 0, g_fails = 0;
#define CHECK(cond)                                               \
  do {                                                            \
    ++g_checks;                                                   \
    if (!(cond)) {                                                \
      ++g_fails;                                                  \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
    }                                                             \
  } while (0)

static void check_same(const std::string& what, const std::string& is, const std::string& should_be) {
  ++g_checks;
  if (is == should_be) return;
  ++g_fails;
  std::printf("FAIL %s:\n  is        %s\n  should be %s\n", what.c_str(), is.c_str(), should_be.c_str());
}

static const char* const kPath = "pmenu_common_settings_test.ini";

// What the games hold themselves, and what they were told to apply, in order.
struct Held {
  std::string vsync = "true", rate = "60", scale = "1", samples = "off", filtering = "app", text = "normal";
  Strings applied;
  Live live(const char* name, std::string Held::*value) {
    return {[this, value] { return this->*value; }, [this, name, value](const std::string& v) {
              applied.push_back(std::string(name) + "=" + v);
              this->*value = v;
            }};
  }
  ApplyValue apply(const char* name) {
    return [this, name](const std::string& v) { applied.push_back(std::string(name) + "=" + v); };
  }
};

static const std::vector<Choice> kRatesOfOne = {{"60", "60 (as on the console)"}, {"display", "Match the display"}};
static const std::vector<Choice> kRatesOfOther = {{"game", "30 (as on the console)"}, {"60", "60"},
                                                  {"display", "Match the display"}};

static std::vector<HostSetting> every_row(Held& held) {
  std::vector<HostSetting> all;
  all.push_back(FullscreenSetting(held.apply("fullscreen")));
  all.push_back(WindowSizeSetting("1920x1080", held.apply("window_size")));
  all.push_back(MonitorSetting(2));
  all.push_back(VsyncSetting(held.live("vsync", &Held::vsync)));
  all.push_back(FrameRateSetting(kRatesOfOne, "60", "Pictures drawn per second.", held.live("rate", &Held::rate)));
  all.push_back(InternalResolutionSetting(held.live("scale", &Held::scale)));
  all.push_back(AntialiasingSetting(held.live("samples", &Held::samples)));
  all.push_back(TextureFilteringSetting([&held] { return held.filtering; }));
  all.push_back(MuteSetting());
  all.push_back(StickSpeedSetting());
  all.push_back(KeyRampSetting());
  all.push_back(MenuTextSizeSetting(held.live("text", &Held::text)));
  all.push_back(KeyHintsSetting());
  all.push_back(LogDetailSetting());
  all.push_back(StickLogSetting());
  return all;
}

// The SDK's settings as a first start has them.
static void fresh_sdk() {
  fake_log.clear();
  rex::cvar::fake_sets.clear();
  rex::cvar::fake_values = {{"fullscreen", "false"}, {"window_width", "1920"}, {"window_height", "1080"}, {"monitor", "0"},
                            {"vsync", "true"}, {"audio_mute", "false"}, {"stick_speed", "game"}, {"mnk_stick_ramp_ms", "120"},
                            {"show_startup_hints", "true"}, {"log_level", "warn"}, {"stick_log", "false"}};
}

// ------------------------------------------------------------------------------------------------------------------
// The guard. Players have files with these sections, keys and values, written by games that are out: if a line here fails, it
// is common_settings.cpp that is wrong, not the line.
struct Declared {
  const char* id;
  const char* where;     // [section] key = default
  const char* values;    // the choices with their labels, a slider's range, or "toggle"; "+ any" = a typed one is kept
  const char* when;
  const char* label;
  const char* help;
};
static const Declared kDeclared[] = {
    {"fullscreen", "[Display] fullscreen = false", "toggle", "now", "Fullscreen",
     "Fullscreen or a window. There is a key for it too: see Keyboard keys under Controls."},
    {"window_size", "[Display] resolution = 1920x1080",
     "1280x720 | 1600x900 | 1920x1080 | 2560x1080 | 2560x1440 | 3440x1440 | 3840x2160 | + any", "now, after 0.6 s",
     "Window size", "The size of the window."},
    {"monitor", "[Display] monitor = 0", "0: Default | 1 | 2 | + any", "next start", "Monitor",
     "Which screen the game opens on."},
    {"vsync", "[Display] vsync = true", "toggle", "now", "V-Sync",
     "No tearing, where the screen can do that without waiting."},
    {"frame_rate", "[Display] refresh_rate = 60", "60: 60 (as on the console) | display: Match the display | + any", "now",
     "Frame rate", "Pictures drawn per second."},
    {"internal_resolution", "[Graphics] internal_resolution_scale = 1",
     "window: Window size | 1: 1x (720p) | 2: 2x (1440p) | 3: 3x (4K) | 4: 4x | 5: 5x | 6: 6x", "now", "Internal resolution",
     "How sharply the game is drawn. Higher needs a faster graphics card. Window size draws it for the window's own pixels."},
    {"antialiasing", "[Graphics] antialiasing = off", "off: Off | 2: 2x | 4: 4x (as on the console) | 8: 8x", "now",
     "Antialiasing", "Smooths the edges of the 3D picture. Higher needs a faster graphics card."},
    {"texture_filtering", "[Graphics] anisotropic_filtering = app",
     "app: Game | off: Off | 2: 2x | 4: 4x | 8: 8x | 16: 16x | + any", "next start", "Texture filtering",
     "How sharp the road stays in the distance. Game is what the game asks for."},
    {"mute", "[] audio_mute = false", "toggle", "now", "Mute", "No sound at all."},
    {"stick_speed", "[Controller] stick_speed = game",
     "slower: Slower | game: Game | faster: Faster | fastest: Fastest", "now", "Stick speed",
     "How fast the steering follows the stick."},
    {"key_ramp", "[] mnk_stick_ramp_ms = 120", "0 to 1000 by 10 ms", "now", "Key steering ramp",
     "How long a held steering key takes to reach full lock."},
    {"menu_text_size", "[Display] settings_text_size = normal", "tiny: Tiny | small: Small | normal: Normal | large: Large", "now",
     "Menu text size", "The size of the text in this menu, the notices and the set-up window."},
    {"key_hints", "[Display] startup_hint = true", "toggle", "next start", "Key hints at start",
     "Shows the useful keys for ten seconds when the game starts."},
    {"log_level", "[Diagnostics] log_level = warn",
     "off: Off | critical: Critical | error: Errors | warn: Warnings | info: Info | debug: Debug | trace: Trace", "now",
     "Log detail", "How much is written to the log."},
    {"stick_log", "[Diagnostics] stick_log = false", "toggle", "now", "Stick log",
     "Logs what the game makes of the stick, and what the stick settings did."},
};

static std::string values_of(const Setting& s) {
  if (s.kind == Kind::Toggle) return "toggle";
  if (s.kind == Kind::Slider)
    return std::to_string(s.min) + " to " + std::to_string(s.max) + " by " + std::to_string(s.step) + s.unit;
  if (s.kind != Kind::Choice) return "?";
  std::string all;
  for (const Choice& c : s.choices) all += (all.empty() ? "" : " | ") + c.value + (c.label.empty() ? "" : ": " + c.label);
  return all + (s.keep_unlisted ? " | + any" : "");
}

static std::string when_of(const Setting& s) {
  if (s.when == When::NextStart) return "next start";
  char text[32];
  std::snprintf(text, sizeof text, ", after %.1f s", s.settle);
  return s.settle > 0.0f ? "now" + std::string(text) : "now";
}

static void test_declared() {
  Held held;
  fresh_sdk();
  const std::vector<HostSetting> all = every_row(held);
  CHECK(all.size() == std::size(kDeclared));
  for (size_t i = 0; i < std::min(all.size(), std::size(kDeclared)); ++i) {
    const Setting& s = all[i].setting;
    const Declared& d = kDeclared[i];
    const std::string id = d.id;
    check_same(id + ", id", s.id, d.id);
    check_same(id + ", where", "[" + s.section + "] " + s.key + " = " + s.fallback, d.where);
    check_same(id + ", values", values_of(s), d.values);
    check_same(id + ", when", when_of(s), d.when);
    check_same(id + ", label", s.label, d.label);
    check_same(id + ", help", s.help, d.help);
    CHECK(!all[i].to_file && all[i].old_top_line.empty());   // the file has the values as they are here
    CHECK(!s.accept_unlisted && !s.waits && s.key_scope.empty());
    CHECK(all[i].now && bool(s.apply) == (s.when == When::Now));
    // the default is one of the values, and a game that has just made its file is at it
    std::string kept;
    CHECK(Model::normalise(s, s.fallback, kept) && kept == s.fallback);
    check_same(id + ", at a first start", all[i].now(), s.fallback);
  }
}

// ------------------------------------------------------------------------------------------------------------------
// A game with its file: `read_file` puts what the file says in force, as a game does before there is a menu.
struct Game {
  Game(const std::string& text, std::vector<HostSetting> rows) : settings(std::move(rows)) {
    put(text);
    for (const HostSetting& s : settings) model.add(s.setting);
    SettingsFile file;
    file.path = kPath;
    file.name = "game.ini";
    file.top_note = "# by name";
    file.replace = [this](const std::filesystem::path&, const std::string& now, std::string*) {
      ++writes;
      put(now);
      return true;
    };
    store = MakeStore(settings, file);
    model.load(*store);
    model.begin_session();
  }
  static void put(const std::string& text) { std::ofstream(kPath, std::ios::binary) << text; }
  static std::string file() {
    std::ifstream in(kPath, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
  }
  bool save() { return model.save(*store); }

  std::vector<HostSetting> settings;
  Model model;
  std::unique_ptr<Store> store;
  int writes = 0;
};

static std::string lower(std::string s) {
  for (char& c : s) c = char(std::tolower((unsigned char)c));
  return s;
}

// The spellings that games on this SDK take from a file and turn into the rows' own words.
static void read_file(const std::string& text, Held& held) {
  const auto get = [&text](const char* section, const char* key) { return IniGet(text, section, key); };
  if (const auto v = get("Graphics", "antialiasing")) {
    std::string word = lower(*v);
    if (word.size() == 2 && word[1] == 'x') word.pop_back();
    held.samples = word == "none" || word == "0" || word == "1" ? "off" : word;
  }
  if (const auto v = get("Graphics", "internal_resolution_scale"))
    held.scale = lower(*v) == "window" ? "window" : std::to_string(std::min(std::atoi(v->c_str()), 6));
  if (const auto v = get("Graphics", "anisotropic_filtering")) {
    std::string word = lower(*v);
    if (word == "auto" || word == "default") word = "app";
    if (word == "none") word = "off";
    if (word.size() > 1 && word.back() == 'x') word.pop_back();
    held.filtering = word;
  }
  if (const auto v = get("Display", "settings_text_size")) held.text = lower(*v);
  if (const auto v = get("Display", "refresh_rate")) held.rate = lower(*v);
  bool on = false;
  if (const auto v = get("Display", "vsync"); v && parse_bool(*v, on)) held.vsync = on ? "true" : "false";
  for (const auto& [section, key, cvar] :
       {std::tuple{"Display", "fullscreen", "fullscreen"}, {"Display", "startup_hint", "show_startup_hints"},
        {"", "audio_mute", "audio_mute"}, {"Diagnostics", "stick_log", "stick_log"}})
    if (const auto v = get(section, key); v && parse_bool(*v, on)) rex::cvar::fake_values[cvar] = on ? "true" : "false";
  for (const auto& [section, key, cvar] :
       {std::tuple{"Display", "monitor", "monitor"}, {"Controller", "stick_speed", "stick_speed"},
        {"Diagnostics", "log_level", "log_level"}, {"", "mnk_stick_ramp_ms", "mnk_stick_ramp_ms"}})
    if (const auto v = get(section, key)) rex::cvar::fake_values[cvar] = lower(*v);
  if (const auto v = get("Display", "resolution")) {
    const size_t x = lower(*v).find('x');
    rex::cvar::fake_values["window_width"] = v->substr(0, x);
    rex::cvar::fake_values["window_height"] = v->substr(x + 1);
  }
}

static std::string in_place_of(std::string text, const std::string& line, const std::string& with) {
  const size_t at = text.find(line);
  CHECK(at != std::string::npos && text.find(line, at + 1) == std::string::npos);
  return at == std::string::npos ? text : text.replace(at, line.size(), with);
}

// A file as nobody's game writes it: every row in a spelling of its own.
static const char* const kOldFile =
    "# head\r\n"
    "audio_mute = Yes\r\n"
    "mnk_stick_ramp_ms = 125\r\n"
    "[display]\r\n"
    "Resolution = 1366X768   ; mine\r\n"
    "fullscreen = on\r\n"
    "monitor = 7\r\n"
    "vsync = 0\r\n"
    "refresh_rate = 144\r\n"
    "settings_text_size = Larger\r\n"
    "startup_hint = no\r\n"
    "\r\n"
    "[Graphics]\r\n"
    "internal_resolution_scale = 8\r\n"
    "antialiasing = 4x  # as before\r\n"
    "anisotropic_filtering = 12x\r\n"
    "hud_position = edge\r\n"
    "[Controller]\r\n"
    "stick_speed = Fastest\r\n"
    "[Diagnostics]\r\n"
    "log_level = INFO\r\n"
    "stick_log = 1\r\n"
    "unknown = 5\r\n";

static void test_old_file() {
  Held held;
  fresh_sdk();
  read_file(kOldFile, held);
  Game g(kOldFile, every_row(held));
  // shown
  const std::pair<const char*, const char*> shown[] = {
      {"fullscreen", "On"}, {"window_size", "1366x768"}, {"monitor", "7"}, {"vsync", "Off"},
      {"frame_rate", "144 pictures a second"}, {"internal_resolution", "6x"}, {"antialiasing", "4x (as on the console)"},
      {"texture_filtering", "12x"}, {"mute", "On"}, {"stick_speed", "Fastest"}, {"key_ramp", "130 ms"},
      {"menu_text_size", "Large"}, {"key_hints", "Off"}, {"log_level", "Info"}, {"stick_log", "On"}};
  CHECK(std::size(shown) == std::size(kDeclared));
  for (const auto& [id, text] : shown) check_same(std::string(id) + ", shown", g.model.shown(id), text);
  // opened and closed: nothing is applied, nothing is written
  CHECK(g.save() && g.writes == 0 && Game::file() == kOldFile);
  CHECK(held.applied.empty() && rex::cvar::fake_sets.empty());

  // One row changed: its value alone, in the row's own word; the comment and the other spellings stay.
  CHECK(g.model.step("antialiasing", 1) && g.save());
  std::string now = in_place_of(kOldFile, "antialiasing = 4x  #", "antialiasing = 8  #");
  check_same("one changed", Game::file(), now);
  // Every other row changed, each on its own line.
  const struct { const char *id, *to, *line, *with; } changes[] = {
      {"fullscreen", "false", "fullscreen = on", "fullscreen = false"},
      {"window_size", "2560x1440", "Resolution = 1366X768", "Resolution = 2560x1440"},
      {"monitor", "2", "monitor = 7", "monitor = 2"},
      {"vsync", "true", "vsync = 0", "vsync = true"},
      {"frame_rate", "display", "refresh_rate = 144", "refresh_rate = display"},
      {"internal_resolution", "window", "internal_resolution_scale = 8", "internal_resolution_scale = window"},
      {"texture_filtering", "16", "anisotropic_filtering = 12x", "anisotropic_filtering = 16"},
      {"mute", "false", "audio_mute = Yes", "audio_mute = false"},
      {"stick_speed", "slower", "stick_speed = Fastest", "stick_speed = slower"},
      {"key_ramp", "200", "mnk_stick_ramp_ms = 125", "mnk_stick_ramp_ms = 200"},
      {"menu_text_size", "tiny", "settings_text_size = Larger", "settings_text_size = tiny"},
      {"key_hints", "true", "startup_hint = no", "startup_hint = true"},
      {"log_level", "trace", "log_level = INFO", "log_level = trace"},
      {"stick_log", "false", "stick_log = 1", "stick_log = false"}};
  CHECK(std::size(changes) + 1 == std::size(kDeclared));
  for (const auto& c : changes) {
    CHECK(g.model.set(c.id, c.to) && g.save());
    now = in_place_of(now, c.line, c.with);
    check_same(std::string(c.id) + ", changed", Game::file(), now);
  }
  // and back at a typed value, which is still one of the choices
  CHECK(g.model.set("window_size", "1366x768") && g.model.set("frame_rate", "144") && g.save());
  now = in_place_of(in_place_of(now, "2560x1440", "1366x768"), "refresh_rate = display", "refresh_rate = 144");
  check_same("typed ones again", Game::file(), now);
}

// The text size had "larger" once. A file with it is shown as Large and stays as it is, until the player picks another size.
static void test_text_size_words() {
  const std::string old = "[Display]\r\nsettings_text_size = larger  # mine\r\n";
  Held held;
  fresh_sdk();
  read_file(old, held);
  CHECK(held.text == "larger");   // the game holds it as it was typed
  Game g(old, every_row(held));
  check_same("larger, shown", g.model.shown("menu_text_size"), "Large");
  CHECK(!g.model.set("menu_text_size", "large"));   // it is that already
  CHECK(!g.model.step("menu_text_size", 1));        // and the last one of the list
  CHECK(g.save() && g.writes == 0 && Game::file() == old && held.applied.empty());
  CHECK(g.model.step("menu_text_size", -1) && g.model.undo() == 1);   // tried and taken back
  CHECK(g.save() && g.writes == 0 && Game::file() == old);
  CHECK(g.model.step("menu_text_size", -1) && g.model.step("menu_text_size", -1) && g.save());
  check_same("small picked", Game::file(), "[Display]\r\nsettings_text_size = small  # mine\r\n");
  CHECK(g.model.step("menu_text_size", -1) && !g.model.step("menu_text_size", -1) && g.model.get("menu_text_size") == "tiny");

  for (const auto& [word, shown] : {std::pair{"tiny", "Tiny"}, {"small", "Small"}, {"normal", "Normal"}, {"large", "Large"}, {"huge", "Normal"},
                                    {"Tiny", "Tiny"}, {"SMALL", "Small"}, {"Normal", "Normal"}, {"Large", "Large"}, {"Larger", "Large"}}) {
    const std::string text = std::string("[Display]\r\nsettings_text_size = ") + word + "\r\n";
    Held one;
    fresh_sdk();
    read_file(text, one);
    one.text = word;   // a game that holds it as it was typed, capitals and all
    Game game(text, every_row(one));
    check_same(word, game.model.shown("menu_text_size"), shown);
    CHECK(game.save() && game.writes == 0 && Game::file() == text);
  }
}

// A file that has none of the keys: each goes where a game looks for it.
static void test_keys_that_are_missing() {
  Held held;
  fresh_sdk();
  Game g("", every_row(held));
  CHECK(g.model.set("mute", "true") && g.model.set("key_ramp", "0") && g.model.set("window_size", "1280x720"));
  CHECK(g.model.set("internal_resolution", "3") && g.model.set("log_level", "off") && g.save());
  const std::string text = Game::file();
  const auto has = [&text](const char* section, const char* key, const char* value) {
    return IniGet(text, section, key) == std::string(value);
  };
  CHECK(has("", "audio_mute", "true") && has("", "mnk_stick_ramp_ms", "0") && has("Display", "resolution", "1280x720"));
  CHECK(has("Graphics", "internal_resolution_scale", "3") && has("Diagnostics", "log_level", "off"));
  CHECK(!IniGet(text, "Display", "vsync"));   // not changed, so not written
}

// ------------------------------------------------------------------------------------------------------------------
static void test_apply() {
  Held held;
  fresh_sdk();
  Game g("", every_row(held));
  auto& sets = rex::cvar::fake_sets;
  // What one change does: the game's calls and the SDK's settings, in order.
  const auto change = [&](const char* id, const char* to) {
    held.applied.clear();
    sets.clear();
    const bool changed = g.model.set(id, to);
    g.model.settle_now();
    std::string said = changed ? "" : "no change";
    for (const auto& a : held.applied) said += "game " + a + " ";
    for (const auto& s : sets) said += "sdk " + s + " ";
    return said;
  };
  check_same("fullscreen", change("fullscreen", "true"), "game fullscreen=true ");
  check_same("window_size", change("window_size", "1600x900"), "game window_size=1600x900 ");
  check_same("monitor", change("monitor", "2"), "");   // next start
  check_same("vsync", change("vsync", "false"), "game vsync=false sdk vsync=false ");
  check_same("frame_rate", change("frame_rate", "display"), "game rate=display ");
  check_same("internal_resolution", change("internal_resolution", "window"), "game scale=window ");
  check_same("antialiasing", change("antialiasing", "8"), "game samples=8 ");
  check_same("texture_filtering", change("texture_filtering", "16"), "");   // next start
  check_same("mute", change("mute", "true"), "sdk audio_mute=true ");
  check_same("stick_speed", change("stick_speed", "faster"), "sdk stick_speed=faster ");
  check_same("key_ramp", change("key_ramp", "250"), "sdk mnk_stick_ramp_ms=250 ");
  check_same("menu_text_size", change("menu_text_size", "large"), "game text=large ");
  check_same("key_hints", change("key_hints", "false"), "");   // next start
  check_same("log_level", change("log_level", "debug"), "sdk log_level=debug ");
  check_same("stick_log", change("stick_log", "true"), "sdk stick_log=true ");
  // the value it has already, one that is none, and another spelling of the present one
  CHECK(change("vsync", "false") == "no change" && change("vsync", "off") == "no change");
  CHECK(change("antialiasing", "8") == "no change" && change("antialiasing", "16") == "no change");
  CHECK(change("internal_resolution", "7") == "no change" && change("stick_speed", "warp") == "no change");
  CHECK(change("frame_rate", "Display") == "no change" && change("log_level", "loud") == "no change");
  for (const char* id : {"monitor", "texture_filtering", "key_hints"}) CHECK(g.model.waits_for_restart(id));
  for (const char* id : {"vsync", "antialiasing", "window_size"}) CHECK(!g.model.waits_for_restart(id));

  // Undo puts all of it back, through the same calls
  held.applied.clear();
  sets.clear();
  CHECK(g.model.undo() == int(std::size(kDeclared)));
  CHECK((held.applied == Strings{"fullscreen=false", "window_size=1920x1080", "vsync=true", "rate=60", "scale=1", "samples=off",
                                 "text=normal"}));
  CHECK((sets == Strings{"vsync=true", "audio_mute=false", "stick_speed=game", "mnk_stick_ramp_ms=120", "log_level=warn",
                         "stick_log=false"}));

  // V-Sync: the SDK's setting has the value by the time the renderer is told
  std::string sdk_had;
  const HostSetting vsync =
      VsyncSetting({[] { return std::string("true"); }, [&](const std::string&) { sdk_had = Cvar("vsync"); }});
  vsync.setting.apply("false");
  CHECK(sdk_had == "false");

  // A window that is stepped through its sizes is resized once
  held.applied.clear();
  CHECK(g.model.step("window_size", 1) && g.model.step("window_size", 1));
  g.model.settle(0.5f);
  CHECK(held.applied.empty());
  g.model.settle(0.2f);
  CHECK((held.applied == Strings{"window_size=2560x1440"}));

  // ... or waits for the next start where it cannot be
  const HostSetting later = WindowSizeSetting("1280x800", nullptr);
  CHECK(later.setting.when == When::NextStart && !later.setting.apply && later.setting.fallback == "1280x800");
}

static void test_monitors() {
  for (const auto& [count, values] : {std::pair{0, "0: Default | 1 | + any"}, {1, "0: Default | 1 | + any"},
                                      {3, "0: Default | 1 | 2 | 3 | + any"}})
    check_same("monitors", values_of(MonitorSetting(count).setting), values);
}

// A game takes what it has, in its own order, beside rows of its own.
static void test_some_rows() {
  Held held;
  fresh_sdk();
  std::vector<HostSetting> rows;
  rows.push_back(LogDetailSetting());
  rows.push_back(OfCvar(Toggle(Base("rain", "Rain", "", "Weather", "rain"), "false"), "rain"));
  rows.push_back(AntialiasingSetting(held.live("samples", &Held::samples)));
  rows.back().setting.help = "Its own words.";
  Game g("[Display]\nvsync = maybe\n[Graphics]\nantialiasing = off\n", std::move(rows));
  CHECK(g.model.settings().size() == 3 && g.model.find("vsync") == nullptr);
  CHECK(g.model.settings()[0]->id == "log_level" && g.model.settings()[2]->id == "antialiasing");
  CHECK(g.model.find("antialiasing")->help == "Its own words.");
  CHECK(g.model.set("antialiasing", "2") && g.save());
  CHECK(Game::file() == "[Display]\nvsync = maybe\n[Graphics]\nantialiasing = 2\n");   // a line it has no row for stays
  CHECK((held.applied == Strings{"samples=2"}) && rex::cvar::fake_sets.empty());
}

// Two games with rates, defaults and words of their own, the same line in their files.
static void test_two_frame_rates() {
  Held one, other;
  fresh_sdk();
  other.rate = "game";
  const HostSetting a = FrameRateSetting(kRatesOfOne, "display", "The one's help.", one.live("rate", &Held::rate));
  const HostSetting b = FrameRateSetting(kRatesOfOther, "game", "The other's help.", other.live("rate", &Held::rate));
  for (const HostSetting* s : {&a, &b})
    CHECK(s->setting.id == "frame_rate" && s->setting.section == "Display" && s->setting.key == "refresh_rate");
  CHECK(a.setting.help == "The one's help." && b.setting.help == "The other's help.");
  check_same("the one's rates", values_of(a.setting), "60: 60 (as on the console) | display: Match the display | + any");
  check_same("the other's rates", values_of(b.setting),
             "game: 30 (as on the console) | 60: 60 | display: Match the display | + any");
  Game g("[Display]\nrefresh_rate = 60\n", {a});
  CHECK(g.model.shown("frame_rate") == "60 (as on the console)");
  CHECK(g.model.reset("frame_rate") && one.rate == "display" && g.save());
  CHECK(Game::file() == "[Display]\nrefresh_rate = display\n");
  Game h("[Display]\nrefresh_rate = game\n", {b});
  CHECK(h.model.shown("frame_rate") == "30 (as on the console)");
  CHECK(h.model.step("frame_rate", 1) && h.model.shown("frame_rate") == "60" && h.save());
  CHECK(Game::file() == "[Display]\nrefresh_rate = 60\n");
  CHECK((other.applied == Strings{"rate=60"}) && (one.applied == Strings{"rate=display"}));
}

// ------------------------------------------------------------------------------------------------------------------
static std::vector<Row> page(std::initializer_list<const char*> ids) {
  std::vector<Row> rows;
  for (const char* id : ids) rows.push_back(Row::setting(id));
  return rows;
}
static std::string in_words(const std::vector<Row>& rows) {
  std::string all;
  for (const Row& r : rows)
    all += (all.empty() ? "" : " / ") + (r.type == Row::Type::Setting ? r.setting_id : r.label + ": " + r.value());
  return all;
}

// A game that leaves out a function: every row behaves the same way, and none ends the game.
static void test_functions_left_out() {
  using Make = std::function<HostSetting(Live)>;
  const std::pair<Make, std::pair<const char*, const char*>> rows[] = {   // the default, and another value
      {VsyncSetting, {"true", "false"}},
      {[](Live live) { return FrameRateSetting(kRatesOfOne, "60", "", std::move(live)); }, {"60", "display"}},
      {InternalResolutionSetting, {"1", "3"}},
      {AntialiasingSetting, {"off", "4"}},
      {MenuTextSizeSetting, {"normal", "large"}}};
  for (const auto& [make, values] : rows)
    for (const bool has_now : {true, false})
      for (const bool has_apply : {true, false}) {
        fresh_sdk();
        const std::string other = values.second;
        Strings applied;
        Live live;
        if (has_now) live.now = [other] { return other; };
        if (has_apply) live.apply = [&applied](const std::string& v) { applied.push_back(v); };
        HostSetting row = make(std::move(live));
        const std::string id = row.setting.id;
        CHECK(row.now() == (has_now ? other : values.first));
        // without `now` it says so, once, and names the row
        CHECK(fake_log.size() == (has_now ? 0u : 1u));
        CHECK(has_now || (fake_log[0].rfind("error: ", 0) == 0 && fake_log[0].find("\"" + row.setting.label + "\"") != std::string::npos));
        CHECK(row.setting.when == (has_apply ? When::Now : When::NextStart));
        Model model;
        model.add(row.setting);
        const std::string to = model.get(id) == other ? values.first : other;
        CHECK(model.set(id, to) && model.get(id) == to);
        CHECK(applied == (has_apply ? Strings{to} : Strings{}));
        CHECK(has_apply || rex::cvar::fake_sets.empty());
      }
  fake_log.clear();
  CHECK(TextureFilteringSetting(nullptr).now() == "app" && fake_log.size() == 1);
  fake_log.clear();
  Held held;
  every_row(held);
  CHECK(fake_log.empty());   // nothing to say of rows that have it
  CHECK(WindowSizeSetting("1920x1080", nullptr).setting.when == When::NextStart);
}

static void test_now_rows() {
  const std::pair<VsyncGives, const char*> vsync[] = {
      {VsyncGives::WhatItSays, ""},
      {VsyncGives::OffNoTearing, " / V-Sync now: No wait, but this screen never tears"},
      {VsyncGives::OffWaiting, " / V-Sync now: Still on: this screen always waits"},
      {VsyncGives::OnMayTear, " / V-Sync now: May tear on this screen"},
      {VsyncGives::OnWaiting, " / V-Sync now: Waits for the screen"}};
  int number = 0;
  for (const auto& [gives, row] : vsync) {
    CHECK(int(gives) == number++);   // a renderer may cast its own list
    std::vector<Row> rows = page({"monitor", "vsync", "frame_rate"});
    AddVsyncNow(rows, gives);
    check_same("V-Sync now", in_words(rows), std::string("monitor / vsync") + row + " / frame_rate");
    for (const Row& r : rows) CHECK(!r.takes_cursor && r.tone == Tone::Normal && r.help.empty());
  }
  const std::pair<uint32_t, const char*> samples[] = {{0, ""},
                                                      {1, " / Antialiasing now: Off: not possible here"},
                                                      {2, " / Antialiasing now: 2x: no more is possible here"},
                                                      {4, " / Antialiasing now: 4x: no more is possible here"}};
  for (const auto& [count, row] : samples) {
    std::vector<Row> rows = page({"vsync", "antialiasing", "aspect_ratio"});
    AddAntialiasingNow(rows, count);
    check_same("Antialiasing now", in_words(rows), std::string("vsync / antialiasing") + row + " / aspect_ratio");
    for (const Row& r : rows) CHECK(!r.takes_cursor && r.tone == Tone::Normal && r.help.empty());
  }
  // both, whichever comes first, on a page in another order, its setting the last row
  for (const bool vsync_first : {true, false}) {
    std::vector<Row> rows = page({"antialiasing", "mute", "vsync"});
    if (vsync_first) AddVsyncNow(rows, VsyncGives::OnWaiting);
    AddAntialiasingNow(rows, 2);
    if (!vsync_first) AddVsyncNow(rows, VsyncGives::OnWaiting);
    check_same("both", in_words(rows),
               "antialiasing / Antialiasing now: 2x: no more is possible here / mute / vsync / V-Sync now: Waits for the screen");
  }
  // a row of another kind that carries the setting's id is not the setting's row
  std::vector<Row> with_text = page({"mute"});
  with_text.insert(with_text.begin(), Row::text("Said of V-Sync", nullptr));
  with_text.front().setting_id = "vsync";
  AddVsyncNow(with_text, VsyncGives::OnWaiting);
  CHECK(with_text.size() == 2);
  // a page without the row
  std::vector<Row> rows = page({"mute"});
  AddVsyncNow(rows, VsyncGives::OnMayTear);
  AddAntialiasingNow(rows, 1);
  CHECK(in_words(rows) == "mute");
}

int main() {
  test_declared();
  test_old_file();
  test_text_size_words();
  test_keys_that_are_missing();
  test_apply();
  test_monitors();
  test_some_rows();
  test_two_frame_rates();
  test_functions_left_out();
  test_now_rows();
  std::remove(kPath);
  std::printf("%d checks, %d failed\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
