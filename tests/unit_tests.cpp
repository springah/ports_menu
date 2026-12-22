// Unit tests for the model, the ini editing and the shortcut / input contract; no window, no picture.
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "ports_menu/ports_menu.h"

using namespace pmenu;

static int g_checks = 0, g_fails = 0;
#define CHECK(cond)                                                       \
  do {                                                                    \
    ++g_checks;                                                           \
    if (!(cond)) {                                                        \
      ++g_fails;                                                          \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);         \
    }                                                                     \
  } while (0)

static std::string read_all(const std::string& p) {
  std::ifstream f(p, std::ios::binary);
  std::stringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

static void test_ini_text() {
  std::string t = "# head\r\n[Display]\r\nvsync = on   ; keep this\r\nsize=1280x720\r\n\r\n[Other]\r\nx = 1\r\n";
  std::string v;
  CHECK(IniFile::get(t, "display", "VSYNC", v) && v == "on");
  CHECK(IniFile::get(t, "Display", "size", v) && v == "1280x720");
  CHECK(!IniFile::get(t, "display", "missing", v));
  IniFile::set(t, "display", "vsync", "off");
  CHECK(t.find("vsync = off    ; keep this\r\n") != std::string::npos);
  IniFile::set(t, "display", "new_key", "7");
  CHECK(t.find("size=1280x720\r\nnew_key = 7\r\n") != std::string::npos);   // at the end of its section
  IniFile::set(t, "sound", "volume", "50");
  CHECK(t.find("[sound]\r\nvolume = 50\r\n") != std::string::npos);        // a new section at the end
  CHECK(t.find("# head\r\n") == 0);
  CHECK(t.find("[Other]\r\nx = 1\r\n") != std::string::npos);
  CHECK(t.find('\n') != std::string::npos && t.find("\n\n") == std::string::npos);   // CRLF kept, no bare LF
  std::string q = "[a]\nname = \"two words\"\n";
  CHECK(IniFile::get(q, "a", "name", v) && v == "two words");
  std::string dup = "[a]\nk = 1\nk = 2\n";
  CHECK(IniFile::get(dup, "a", "k", v) && v == "1");   // first line wins
}

static Model make_model(std::map<std::string, std::string>* applied) {
  Model m;
  auto ap = [applied](const char* id) { return [applied, id](const std::string& v) { (*applied)[id] = v; }; };
  m.add({"t", "Toggle", "", Kind::Toggle, "false", {}, 0, 0, 1, "", When::Now, "s", "t", ap("t")});
  m.add({"c", "Choice", "", Kind::Choice, "b", {{"a", "A"}, {"b", "B"}, {"c", "C"}}, 0, 0, 1, "", When::Now, "s", "c", ap("c")});
  m.add({"n", "Slider", "", Kind::Slider, "50", {}, 0, 100, 5, " %", When::Now, "s", "n", ap("n")});
  m.add({"k", "Key", "", Kind::KeyBind, "Space", {}, 0, 0, 1, "", When::Now, "keys", "k", ap("k")});
  m.add({"r", "Restart", "", Kind::Choice, "x", {{"x", "X"}, {"y", "Y"}}, 0, 0, 1, "", When::NextStart, "s", "r", ap("r")});
  return m;
}

static void test_model() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  std::string out;
  CHECK(Model::normalise(*m.find("t"), "Yes", out) && out == "true");
  CHECK(!Model::normalise(*m.find("t"), "maybe", out));
  CHECK(Model::normalise(*m.find("c"), "C", out) && out == "c");
  CHECK(!Model::normalise(*m.find("c"), "d", out));
  CHECK(Model::normalise(*m.find("n"), "300", out) && out == "100");
  CHECK(Model::normalise(*m.find("n"), "52", out) && out == "50");
  CHECK(Model::normalise(*m.find("n"), "53", out) && out == "55");
  CHECK(!Model::normalise(*m.find("n"), "abc", out));

  m.begin_session();
  CHECK(m.set("t", "on") && applied["t"] == "true");        // applied at once
  CHECK(!m.set("t", "true"));                                // no change, no apply
  CHECK(m.step("c", 1) && m.get("c") == "c" && applied["c"] == "c");
  CHECK(!m.step("c", 1));                                    // the end of the choices
  CHECK(m.step("n", -1) && m.get("n") == "45");
  CHECK(m.set("r", "y") && applied.count("r") == 0);         // NextStart: not applied live
  CHECK(m.waits_for_restart("r"));
  CHECK(m.session_changed());
  applied.clear();
  CHECK(m.undo() == 4);
  CHECK(m.get("t") == "false" && applied["t"] == "false");   // undo applies the old value
  CHECK(m.get("c") == "b" && m.get("n") == "50" && m.get("r") == "x");
  CHECK(!m.waits_for_restart("r"));
  CHECK(!m.session_changed());
  CHECK(m.shown("c") == "B" && m.shown("n") == "50 %" && m.shown("t") == "Off");
}

static void test_store_roundtrip() {
  const std::string path = "pmenu_unit_test.ini";
  {
    std::ofstream o(path, std::ios::binary);
    o << "# keep\n[s]\nt = yes   # inline\nc = nonsense\n\n[x]\nother = 1\n";
  }
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  IniFile f(path);
  m.load(f);
  CHECK(m.get("t") == "true");          // "yes" read as true
  CHECK(m.get("c") == "b");             // an unusable value takes the fallback
  CHECK(applied.empty());               // load applies nothing
  CHECK(!m.unsaved());
  m.set("n", "70");
  m.set("k", "F5");
  CHECK(m.unsaved());
  int n = 0;
  std::string why;
  CHECK(m.save(f, &n, &why) && n == 2);
  CHECK(!m.unsaved());
  const std::string t = read_all(path);
  CHECK(t.find("# keep\n") == 0);
  CHECK(t.find("t = yes   # inline\n") != std::string::npos);   // untouched line kept as it was
  CHECK(t.find("n = 70\n") != std::string::npos);
  CHECK(t.find("[keys]\nk = F5\n") != std::string::npos);
  CHECK(t.find("[x]\nother = 1\n") != std::string::npos);
  CHECK(m.save(f, &n, &why) && n == 0);   // nothing new
  std::remove(path.c_str());
  IniFile bad("no_such_folder_pmenu/x.ini");
  m.set("n", "10");
  CHECK(!m.save(bad, &n, &why) && !why.empty());
  CHECK(m.unsaved());
}

static void test_input_contract() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  int pauses = 0, resumes = 0, quits = 0;
  bool paused = false;
  Hooks h;
  h.set_paused = [&](bool p) { paused = p; p ? ++pauses : ++resumes; };
  h.quit = [&] { ++quits; };
  Menu menu(m, nullptr, h);
  menu.add_category("One", [] { return std::vector<Row>{Row::setting("t"), Row::setting("c")}; });

  RawInput in;
  in.pads[0].connected = true;
  const float dt = 1.0f / 60.0f;
  auto step = [&](int frames) {
    bool owned = false;
    for (int i = 0; i < frames; ++i) owned = menu.update_input(in, dt);
    return owned;
  };
  CHECK(!step(1));
  // Start+Back: opens once, and the press is the menu's
  in.pads[0].start = in.pads[0].back = true;
  CHECK(step(1) && menu.is_open() && paused && pauses == 1);
  // L3+R3 pressed while Start+Back is still held: no second toggle
  in.pads[0].l3 = in.pads[0].r3 = true;
  step(5);
  CHECK(menu.is_open() && pauses == 1 && resumes == 0);
  in.pads[0] = Pad();
  in.pads[0].connected = true;
  step(2);
  // L3+R3 closes; the game gets nothing until the buttons are let go
  in.pads[0].l3 = in.pads[0].r3 = true;
  CHECK(step(1) && !menu.is_open() && !paused && resumes == 1);
  CHECK(step(10));   // still held: still the menu's
  in.pads[0].l3 = in.pads[0].r3 = false;
  CHECK(!step(1));
  // Start+Back held three seconds: toggles once, then asks to quit once
  in.pads[0].start = in.pads[0].back = true;
  step(200);
  CHECK(menu.is_open() && quits == 1 && pauses == 2);
  in.pads[0].start = in.pads[0].back = false;
  step(1);
  // the keyboard key
  bool f4 = true;
  in.key_down = [&](ImGuiKey k) { return f4 && k == shortcut().key; };
  CHECK(step(1) && !menu.is_open());
  f4 = false;
  CHECK(!step(1));
  f4 = true;
  CHECK(step(1) && menu.is_open());
  f4 = false;
  step(1);
  CHECK(shortcut_words() == "F4, Start+Back or L3+R3");
}

// No pause hook (the usual host: the game runs on behind the menu): the menu opens, closes and takes the input the
// same way.
static void test_no_pause_hook() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  int quits = 0;
  std::vector<std::string> lines;
  Hooks h;   // no set_paused
  h.quit = [&] { ++quits; };
  h.log = [&](const std::string& l) { lines.push_back(l); };
  auto menu = std::make_unique<Menu>(m, nullptr, h);
  menu->add_category("One", [] { return std::vector<Row>{Row::setting("t"), Row::setting("c")}; });

  RawInput in;
  in.pads[0].connected = true;
  const float dt = 1.0f / 60.0f;
  auto step = [&](int frames) {
    bool owned = false;
    for (int i = 0; i < frames; ++i) owned = menu->update_input(in, dt);
    return owned;
  };
  CHECK(!step(1));
  menu->open();
  CHECK(menu->is_open() && menu->owns_input());
  menu->close();
  CHECK(!menu->is_open());
  // Start+Back opens; the press and everything while open is the menu's
  in.pads[0].start = in.pads[0].back = true;
  CHECK(step(1) && menu->is_open());
  in.pads[0] = Pad();
  in.pads[0].connected = true;
  CHECK(step(3) && menu->is_open());   // open, nothing held: still the menu's
  // the menu works: A on the first row flips the toggle
  menu->nav(Nav::Accept);
  CHECK(m.get("t") == "true" && applied["t"] == "true");
  // L3+R3 closes; the latch holds until they are let go
  in.pads[0].l3 = in.pads[0].r3 = true;
  CHECK(step(1) && !menu->is_open());
  CHECK(step(10));
  in.pads[0].l3 = in.pads[0].r3 = false;
  CHECK(!step(1));
  // a notice with the menu closed takes no input
  menu->notice("Hello");
  CHECK(!step(1) && !menu->is_open());
  // Start+Back held three seconds: toggles once, then asks to quit once
  in.pads[0].start = in.pads[0].back = true;
  step(200);
  CHECK(menu->is_open() && quits == 1);
  in.pads[0].start = in.pads[0].back = false;
  step(1);
  // destroyed while open: nothing to resume, nothing crashes
  menu.reset();
  int opens = 0, closes = 0;
  for (const auto& l : lines) {
    if (l == "open") ++opens;
    if (l == "closed") ++closes;
  }
  CHECK(opens == 3 && closes == 2);
}

int main() {
  ImGui::CreateContext();   // key names only; nothing is drawn
  test_ini_text();
  test_model();
  test_store_roundtrip();
  test_input_contract();
  test_no_pause_hook();
  std::printf("%d checks, %d failed\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
