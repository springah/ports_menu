// Unit tests for the model, the ini editing, the shortcut / input contract, what the menu remembers and where things are
// drawn; no window. Whether the marks of a row can be seen is measured in pictures the software renderer makes.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>

#include "imgui.h"
#include "imgui_internal.h"   // the tests look up the library's windows to check their sizes and places
#include "ports_menu/ports_menu.h"
#include "soft_raster.h"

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
  // Start+Back held three seconds: toggles once, then quits once (this menu has no Quit entry to ask with)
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
  // the menu works: Right into the rows, A on the first one flips the toggle
  menu->nav(Nav::Right);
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
  // Start+Back held three seconds: toggles once, then quits once (this menu has no Quit entry to ask with)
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

// Where the cursor starts, and what is remembered over leaving a page and over close and open.
static void test_start_and_remember() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  bool show_c = true, show_t = true, n_enabled = true;
  std::vector<std::string> songs{"S1", "S2", "S3", "S4"};
  Menu menu(m, nullptr, Hooks());
  menu.add_action("Act", [] {});   // an action first: the first open must still land on a page
  menu.add_category("One", [&] {
    std::vector<Row> r;
    if (show_t) r.push_back(Row::setting("t"));
    if (show_c) r.push_back(Row::setting("c"));
    r.push_back(Row::setting("n"));
    r.back().enabled = [&] { return n_enabled; };
    r.push_back(Row::setting("k"));
    return r;
  });
  menu.add_category("Two", [] { return std::vector<Row>{Row::heading("H"), Row::setting("r"), Row::action("Go", "Go", [] {})}; });
  menu.add_page("Songs", std::make_unique<ListPage>("Songs", nullptr, [&] {
    std::vector<ListItem> items;
    for (const auto& s : songs) {
      items.emplace_back();
      items.back().title = s;
    }
    return items;
  }));
  auto at = [&](const char* where) {
    const std::string f = menu.focus_description();
    if (f != where) std::printf("     at %s, wanted %s\n", f.c_str(), where);
    return f == where;
  };
  auto reopen = [&] { menu.close(); menu.open(); };

  // the first open: the list, the first page entry; Right and A both go into the rows
  CHECK(menu.zone() == Menu::Zone::List);
  menu.open();
  CHECK(at("list:One"));
  menu.nav(Nav::Right);
  CHECK(at("pane:One/t"));
  menu.nav(Nav::Back);
  menu.nav(Nav::Accept);
  CHECK(at("pane:One/t"));
  // the row is kept over leaving and coming back, by the list and by LB / RB
  menu.nav(Nav::Down);
  menu.nav(Nav::Back);
  menu.nav(Nav::Down);
  menu.nav(Nav::Right);
  CHECK(at("pane:Two/r"));
  menu.nav(Nav::Down);
  menu.nav(Nav::PrevEntry);
  CHECK(at("pane:One/c"));
  menu.nav(Nav::NextEntry);
  CHECK(at("pane:Two/Go"));
  // ... and over close and open, from the rows and from the buttons
  reopen();
  CHECK(at("list:Two"));
  menu.nav(Nav::Right);
  CHECK(at("pane:Two/Go"));
  menu.nav(Nav::Down);
  CHECK(at("buttons:Close"));
  menu.nav(Nav::Accept);
  CHECK(!menu.is_open());
  menu.open();
  CHECK(at("list:Two"));
  menu.nav(Nav::PrevEntry);
  CHECK(at("list:One"));   // LB / RB from the list stay in the list
  menu.nav(Nav::Right);
  CHECK(at("pane:One/c"));
  // a row above goes away and comes back: still the same row
  reopen();
  show_t = false;
  menu.nav(Nav::Right);
  CHECK(at("pane:One/c"));
  reopen();
  show_t = true;
  menu.nav(Nav::Right);
  CHECK(at("pane:One/c"));
  // the row itself is hidden: its neighbour, not the top; hidden and back while away: the row again
  menu.nav(Nav::Back);
  show_c = false;
  menu.nav(Nav::Right);
  CHECK(at("pane:One/n"));
  show_c = true;
  menu.nav(Nav::Up);
  CHECK(at("pane:One/c"));
  menu.nav(Nav::Down);
  // the row is disabled: its neighbour
  menu.nav(Nav::Back);
  n_enabled = false;
  menu.nav(Nav::Right);
  CHECK(at("pane:One/k"));
  n_enabled = true;
  // the last row, hidden rows before it: past the end of what is left
  menu.nav(Nav::Back);
  show_t = show_c = false;
  menu.nav(Nav::Right);
  CHECK(at("pane:One/k"));
  show_t = show_c = true;
  // the list page: the item, also when another one comes in above it
  menu.nav(Nav::NextEntry);
  menu.nav(Nav::NextEntry);
  CHECK(at("pane:Songs/S1"));
  menu.nav(Nav::Down);
  menu.nav(Nav::Down);
  reopen();
  CHECK(at("list:Songs"));
  menu.nav(Nav::Right);
  CHECK(at("pane:Songs/S3"));
  songs.insert(songs.begin(), "S0");
  reopen();
  menu.nav(Nav::Right);
  CHECK(at("pane:Songs/S3"));
  // a sub page takes the cursor; closed inside it, the menu opens on the entry without it
  menu.push(std::make_unique<RowsPage>("Sub", [] { return std::vector<Row>{Row::setting("k")}; }));
  CHECK(at("pane:Sub/k"));
  reopen();
  CHECK(at("list:Songs"));
  menu.nav(Nav::Right);
  CHECK(at("pane:Songs/S3"));
  // closed on an action: the last page entry the cursor was on (here the first one, just under the action)
  menu.nav(Nav::Back);
  for (int i = 0; i < 3; ++i) menu.nav(Nav::Up);
  CHECK(at("list:Act"));
  reopen();
  CHECK(at("list:One"));
}

// Closed from an action entry, or by way of one: the next open is on the last page entry, on its own row.
static void test_reopen_after_action() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Menu menu(m, nullptr, Hooks());
  menu.add_category("One", [] { return std::vector<Row>{Row::setting("t")}; });
  menu.add_category("Two", [] { return std::vector<Row>{Row::setting("c"), Row::setting("n")}; });
  menu.add_action("Quit", [] {});
  RawInput in;
  bool f4 = false;
  in.key_down = [&](ImGuiKey k) { return f4 && k == shortcut().key; };
  auto press_f4 = [&] {
    f4 = true;
    menu.update_input(in, 1.0f / 60.0f);
    f4 = false;
    menu.update_input(in, 1.0f / 60.0f);
  };
  press_f4();
  CHECK(menu.focus_description() == "list:One");
  menu.nav(Nav::Down);
  menu.nav(Nav::Right);
  menu.nav(Nav::Down);
  menu.nav(Nav::Back);
  // the shortcut while on Quit
  menu.nav(Nav::Down);
  CHECK(menu.focus_description() == "list:Quit");
  press_f4();
  CHECK(!menu.is_open());
  press_f4();
  CHECK(menu.focus_description() == "list:Two");
  menu.nav(Nav::Right);
  CHECK(menu.focus_description() == "pane:Two/n");
  menu.nav(Nav::Back);
  // through Quit to the Close button
  menu.nav(Nav::Down);
  menu.nav(Nav::Down);
  CHECK(menu.focus_description() == "buttons:Close");
  menu.nav(Nav::Accept);
  CHECK(!menu.is_open());
  press_f4();
  CHECK(menu.focus_description() == "list:Two");
  menu.nav(Nav::Right);
  CHECK(menu.focus_description() == "pane:Two/n");
}

// The same with the mouse, through ImGui's own input queue and real draws (nothing is shown anywhere).
static void test_mouse_remember() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Menu menu(m, nullptr, Hooks());
  menu.add_category("One", [] { return std::vector<Row>{Row::setting("t"), Row::setting("c"), Row::setting("n")}; });
  menu.add_category("Two", [] { return std::vector<Row>{Row::setting("r")}; });
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.DisplaySize = ImVec2(1280, 720);
  unsigned char* px = nullptr;
  int w = 0, h = 0;
  io.Fonts->GetTexDataAsRGBA32(&px, &w, &h);
  auto frame = [&] {
    io.DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame();
    menu.draw(Frame());
    ImGui::Render();
  };
  auto click = [&](float x, float y) {
    io.AddMousePosEvent(x, y);
    frame();
    frame();
    io.AddMouseButtonEvent(0, true);
    frame();
    io.AddMouseButtonEvent(0, false);
    frame();
  };
  const float list_x = 250.0f, entry1 = 105.0f, entry2 = 141.0f;   // the default Theme at 1280 x 720
  menu.open();
  frame();
  click(450.0f, 155.0f);   // the label of the second row
  menu.nav(Nav::Right);
  CHECK(menu.focus_description() == "pane:One/c");
  click(list_x, entry2);
  CHECK(menu.focus_description() == "list:Two");
  click(list_x, entry1);
  CHECK(menu.focus_description() == "list:One");
  menu.nav(Nav::Right);
  CHECK(menu.focus_description() == "pane:One/c");
  click(list_x, entry2);
  menu.close();
  frame();
  menu.open();
  frame();
  CHECK(menu.focus_description() == "list:Two");
  click(list_x, entry1);
  menu.nav(Nav::Accept);
  CHECK(menu.focus_description() == "pane:One/c");
}

// Keys before the first [section]: read, changed in place, and where a new one goes.
static void test_ini_top_keys() {
  std::string v;
  std::string t = "# head\r\n\r\nfirst = 1   ; note\r\n; about display\r\n[display]\r\nfirst = 9\r\n";
  CHECK(IniFile::get(t, "", "FIRST", v) && v == "1");
  CHECK(!IniFile::get(t, "", "display", v));
  IniFile::set(t, "", "first", "2");
  CHECK(t.find("first = 2    ; note\r\n") != std::string::npos && t.find("first = 9\r\n") != std::string::npos);
  IniFile::set(t, "", "second", "3");   // after the last key up there, before the section's own comment
  CHECK(t.find("; note\r\nsecond = 3\r\n; about display\r\n[display]") != std::string::npos);
  std::string only_sec = "[display]\nfirst = 9\n";
  CHECK(!IniFile::get(only_sec, "", "first", v));
  IniFile::set(only_sec, "", "first", "1");
  CHECK(only_sec == "first = 1\n\n[display]\nfirst = 9\n");
  std::string head = "# head\n# more\n\n# about display\n[display]\n";
  IniFile::set(head, "", "k", "1");
  IniFile::set(head, "", "l", "2");
  CHECK(head == "# head\n# more\n\nk = 1\nl = 2\n\n# about display\n[display]\n");
  std::string glued = "# about display\n[display]\n";
  IniFile::set(glued, "", "k", "1");
  CHECK(glued == "k = 1\n\n# about display\n[display]\n");
  std::string empty;
  IniFile::set(empty, "", "k", "1");
  CHECK(empty == "k = 1\n");
  std::string no_section = "a = 1\n# end\n";
  IniFile::set(no_section, "", "b", "2");
  CHECK(no_section == "a = 1\nb = 2\n# end\n");
}

// An empty section through a Model, an ini file and a CallbackStore; an empty key is not stored.
static void test_top_keys_and_unstored() {
  const std::string path = "pmenu_unit_top.ini";
  {
    std::ofstream o(path, std::ios::binary);
    o << "lang = b\n\n[s]\nn = 5\n";
  }
  Model m;
  m.add({"lang", "L", "", Kind::Choice, "a", {{"a", "A"}, {"b", "B"}}, 0, 0, 1, "", When::Now, "", "lang", nullptr});
  m.add({"tips", "T", "", Kind::Toggle, "true", {}, 0, 0, 1, "", When::Now, "", "tips", nullptr});
  m.add({"loose", "X", "", Kind::Toggle, "false", {}, 0, 0, 1, "", When::Now, "", "", nullptr});
  m.add({"half", "Y", "", Kind::Toggle, "false", {}, 0, 0, 1, "", When::Now, "s", "", nullptr});
  IniFile f(path);
  m.load(f);
  CHECK(m.get("lang") == "b" && m.get("tips") == "true");
  m.set("loose", "true");
  m.set("half", "true");
  int n = -1;
  CHECK(!m.unsaved() && m.save(f, &n) && n == 0);
  m.set("lang", "a");
  m.set("tips", "false");
  CHECK(m.unsaved() && m.save(f, &n) && n == 2);
  CHECK(read_all(path) == "lang = a\ntips = false\n\n[s]\nn = 5\n");
  std::remove(path.c_str());

  std::vector<Change> got;
  std::vector<std::string> asked;
  CallbackStore cb(
      [&](const std::string& s, const std::string& k, std::string& v) {
        asked.push_back(s + "/" + k);
        v = "b";
        return k == "lang";
      },
      [&](const std::vector<Change>& c, std::string*) { got = c; return true; });
  m.load(cb);
  CHECK(asked == std::vector<std::string>({"/lang", "/tips"}));
  m.set("lang", "a");
  CHECK(m.save(cb) && got.size() == 1 && got[0].section.empty() && got[0].key == "lang" && got[0].value == "a");
}

// Loading writes nothing, whatever the library made of the values.
static void test_load_never_writes() {
  int writes = 0;
  std::map<std::string, std::string> file{{"t", "YES"}, {"c", "nonsense"}, {"n", "52"}, {"k", "Up, W"}, {"r", "Y"}};
  CallbackStore cb(
      [&](const std::string&, const std::string& k, std::string& v) { v = file[k]; return true; },
      [&](const std::vector<Change>& c, std::string*) {
        ++writes;
        for (const auto& x : c) file[x.key] = x.value;
        return true;
      });
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  m.load(cb);
  CHECK(m.get("t") == "true" && m.get("c") == "b" && m.get("n") == "50" && m.get("k") == "Up, W" && m.get("r") == "y");
  CHECK(!m.unsaved());
  Menu menu(m, &cb, Hooks());
  menu.add_category("One", [] { return std::vector<Row>{Row::setting("n")}; });
  menu.open();
  menu.close();
  CHECK(writes == 0 && file["n"] == "52");
  // changed and put back in one visit: nothing either
  menu.open();
  m.set("n", "55");
  m.undo();
  menu.close();
  CHECK(writes == 0);
  // one real change writes that one only
  menu.open();
  m.set("t", "false");
  menu.close();
  CHECK(writes == 1 && file["t"] == "false" && file["n"] == "52" && file["c"] == "nonsense" && file["k"] == "Up, W");
}

static void test_unlisted_choice() {
  std::string stored = " 100 ";
  CallbackStore cb([&](const std::string&, const std::string&, std::string& v) { v = stored; return true; },
                   [&](const std::vector<Change>& c, std::string*) { stored = c[0].value; return true; });
  auto make = [](bool keep, bool checked) {
    Setting s{"fps", "Rate", "", Kind::Choice, "60", {{"30", ""}, {"60", ""}}, 0, 0, 1, "", When::Now, "s", "fps", nullptr};
    s.keep_unlisted = keep;
    if (checked) s.accept_unlisted = [](const std::string& v) { return v.size() == 3; };
    if (checked) s.unlisted_label = [](const std::string& v) { return v + " typed"; };
    return s;
  };
  {
    Model m;   // not opted in: the fallback, as before
    m.add(make(false, false));
    m.load(cb);
    CHECK(m.get("fps") == "60" && m.choices("fps").size() == 2);
  }
  Model m;
  m.add(make(true, true));
  m.load(cb);
  CHECK(m.get("fps") == "100" && m.shown("fps") == "100 typed" && !m.unsaved());
  CHECK(m.choices("fps").size() == 3 && m.choices("fps").back().value == "100");
  CHECK(!m.step("fps", 1));                             // the end of the list
  CHECK(m.step("fps", -1) && m.get("fps") == "60");     // away ...
  CHECK(m.save(cb) && stored == "60");
  CHECK(m.step("fps", 1) && m.get("fps") == "100");     // ... and still there, also after a save
  CHECK(!m.set("fps", "7"));                            // refused by the host's function
  CHECK(!m.set("fps", ""));
  CHECK(m.set("fps", "144") && m.choices("fps").size() == 4);   // an accepted one from the host is kept too
  CHECK(m.step("fps", -1) && m.get("fps") == "100" && m.choices("fps").size() == 4);
  stored = "7";
  Model bad;
  bad.add(make(true, true));
  bad.load(cb);
  CHECK(bad.get("fps") == "60" && bad.choices("fps").size() == 2 && !bad.unsaved());
  // no functions given: any value but an empty one, shown as it is
  Model any;
  any.add(make(true, false));
  any.load(cb);
  CHECK(any.get("fps") == "7" && any.shown("fps") == "7" && !any.set("fps", " "));
}

static void test_defaults() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  m.set("t", "true");
  m.set("n", "70");
  m.set("k", "F5");
  m.begin_session();
  applied.clear();
  CHECK(m.reset("n") && m.get("n") == "50" && applied["n"] == "50" && applied.size() == 1);
  CHECK(!m.reset("n") && !m.reset("no such id"));
  CHECK(m.reset_some({"k", "c", "n"}) == 1 && m.get("k") == "Space" && m.get("t") == "true");
  CHECK(m.session_changed() && m.undo() == 2 && m.get("n") == "70" && applied["n"] == "70" && m.get("k") == "F5");
  m.set("r", "y");
  CHECK(m.reset_all() == 4 && m.get("t") == "false" && m.get("r") == "x" && applied.count("r") == 0);
  CHECK(m.reset_all() == 0);
}

// The host changed and stored a setting itself while the menu was open: not applied, not saved again, not undone.
static void test_adopt() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  m.begin_session();
  m.set("n", "70");
  applied.clear();
  CHECK(m.adopt("t", "yes") && m.get("t") == "true" && applied.empty());
  CHECK(!m.adopt("t", "maybe") && !m.adopt("no such id", "1") && m.get("t") == "true");
  CHECK(m.undo() == 1 && m.get("t") == "true" && m.get("n") == "50" && !m.session_changed() && !m.unsaved());
  std::string written;
  CallbackStore store(nullptr, [&](const std::vector<Change>& c, std::string*) {
    for (const auto& one : c) written += one.key + " ";
    return true;
  });
  m.set("n", "70");
  CHECK(m.save(store) && written == "n ");
  // changed in the menu first, then outside it: the later one stands
  m.begin_session();
  m.set("t", "false");
  CHECK(m.adopt("t", "true") && !m.session_changed() && !m.unsaved());
}

// A held direction repeats on a slider and does not flip a toggle again and again.
static void test_held_direction() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Menu menu(m, nullptr, Hooks());
  menu.add_category("One", [] { return std::vector<Row>{Row::setting("t"), Row::setting("n")}; });
  RawInput in;
  in.pads[0].connected = true;
  auto frames = [&](int n) {
    for (int i = 0; i < n; ++i) menu.update_input(in, 1.0f / 60.0f);
  };
  menu.open_at("One");
  frames(2);
  in.pads[0].right = true;
  frames(60);
  CHECK(m.get("t") == "true");
  in.pads[0].right = false;
  frames(2);
  in.pads[0].right = true;
  frames(59);
  CHECK(m.get("t") == "false");
  in.pads[0].right = false;
  frames(2);
  menu.nav(Nav::Down);
  in.pads[0].right = true;
  frames(60);
  CHECK(m.get_int("n") > 65);
}

static void test_wants_draw() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Menu menu(m, nullptr, Hooks());
  menu.add_category("One", [] { return std::vector<Row>{Row::setting("t")}; });
  auto frame = [&](double time) {
    Frame f;
    f.time = time;
    ImGui::NewFrame();
    menu.draw(f);
    ImGui::Render();
  };
  CHECK(!menu.wants_draw());
  menu.open();
  CHECK(menu.wants_draw());
  menu.close();
  CHECK(!menu.wants_draw());
  menu.notice("Hello", "", Icon(), 1.0f);
  CHECK(menu.wants_draw());
  frame(10.0);
  CHECK(menu.wants_draw());
  frame(11.5);
  CHECK(!menu.wants_draw());
}

static void test_keys_in_use() {
  Model m;
  auto bind = [&](const char* id, const char* label, const char* key) {
    m.add({id, label, "", Kind::KeyBind, key, {}, 0, 0, 1, "", When::Now, "keys", id, nullptr});
  };
  bind("up", "Go up", "UpArrow, W");
  bind("fire", "Fire", "Space");
  bind("none", "Nothing", "");
  CHECK(split_keys(" Up,W , ,X") == std::vector<std::string>({"Up", "W", "X"}) && split_keys("").empty());
  CHECK(m.key_user("w") == m.find("up") && m.key_user("UpArrow") == m.find("up"));
  CHECK(!m.key_user("W", "up") && !m.key_user("Q") && !m.key_user(""));

  Menu menu(m, nullptr, Hooks());
  menu.add_category("Keys", [] { return std::vector<Row>{Row::setting("up"), Row::setting("fire"), Row::setting("none")}; });
  RawInput in;
  in.pads[0].connected = true;
  ImGuiKey down = ImGuiKey_None;
  in.key_down = [&](ImGuiKey k) { return down != ImGuiKey_None && k == down; };
  auto press = [&](ImGuiKey k) {
    down = k;
    menu.update_input(in, 1.0f / 60.0f);
    down = ImGuiKey_None;
    menu.update_input(in, 1.0f / 60.0f);
  };
  menu.open();
  menu.update_input(in, 1.0f / 60.0f);
  menu.nav(Nav::Right);
  menu.nav(Nav::Down);
  press(ImGuiKey_Enter);   // on "fire": waits
  CHECK(menu.capturing_key() && menu.capturing());
  press(ImGuiKey_W);
  CHECK(!menu.capturing() && m.get("fire") == "Space" && menu.status_text() == "W is already used by Go up.");
  press(ImGuiKey_Enter);
  CHECK(menu.status_text().empty());
  press(ImGuiKey_Q);
  CHECK(m.get("fire") == "Q");
  // the shortcut and a legacy key are not taken
  set_legacy_key(ImGuiKey_F2);
  for (ImGuiKey k : {shortcut().key, ImGuiKey_F2}) {
    press(ImGuiKey_Enter);
    CHECK(menu.capturing());
    press(k);
    CHECK(!menu.capturing() && !menu.is_open() && m.get("fire") == "Q");
    menu.open();
    menu.update_input(in, 1.0f / 60.0f);
    menu.nav(Nav::Right);
  }
  set_legacy_key(ImGuiKey_None);
  // Delete and pad X clear; its key is free then
  press(ImGuiKey_Delete);
  CHECK(m.get("fire").empty() && m.shown("fire") == "(none)" && !m.key_user("Q"));
  menu.nav(Nav::Up);
  in.pads[0].x = true;
  menu.update_input(in, 1.0f / 60.0f);
  in.pads[0].x = false;
  menu.update_input(in, 1.0f / 60.0f);
  CHECK(m.get("up").empty());
  m.undo();
  CHECK(m.get("fire") == "Q" && m.get("up") == "UpArrow, W");
}

static void test_shared_keys_and_names() {
  Model m;
  auto bind = [&](const char* id, const char* label, const char* key, const char* scope) {
    Setting s{id, label, "", Kind::KeyBind, key, {}, 0, 0, 1, "", When::Now, "keys", id, nullptr};
    s.key_scope = scope;
    m.add(std::move(s));
  };
  bind("gas", "Accelerate", "Up", "driving");
  bind("brake", "Brake", "Down", "driving");
  bind("menu_up", "Menu up", "Up", "menus");
  bind("pause", "Pause", "Escape", "");
  const Setting &gas = *m.find("gas"), &brake = *m.find("brake"), &menu_up = *m.find("menu_up"), &pause = *m.find("pause");
  CHECK(may_share_key(gas, menu_up) && may_share_key(menu_up, gas));
  CHECK(!may_share_key(gas, brake) && !may_share_key(gas, pause) && !may_share_key(pause, menu_up) && !may_share_key(pause, pause));
  CHECK(!m.key_user("Up", "gas") && !m.key_user("Up", "menu_up") && !m.key_user("Down", "menu_up"));
  CHECK(m.key_user("Up", "brake") == &gas && m.key_user("Up", "pause") == &gas && m.key_user("Escape", "gas") == &pause);
  CHECK(m.key_user("Up") == &gas && m.key_user("Up", "no such id") == &gas);

  // the host's own key names: stored, compared and shown; no name = the key cannot be used
  Hooks hooks;
  hooks.key_name = [](ImGuiKey k) {
    return std::string(k == ImGuiKey_UpArrow ? "Up" : k == ImGuiKey_LeftCtrl ? "Control" : k == ImGuiKey_Escape ? "Escape" : "");
  };
  Menu menu(m, nullptr, hooks);
  menu.add_category("Keys", [] {
    return std::vector<Row>{Row::setting("gas"), Row::setting("brake"), Row::setting("menu_up"), Row::setting("pause")};
  });
  RawInput in;
  ImGuiKey down = ImGuiKey_None;
  in.key_down = [&](ImGuiKey k) { return down != ImGuiKey_None && k == down; };
  auto press = [&](ImGuiKey k) {
    down = k;
    menu.update_input(in, 1.0f / 60.0f);
    down = ImGuiKey_None;
    menu.update_input(in, 1.0f / 60.0f);
  };
  menu.open();
  menu.update_input(in, 1.0f / 60.0f);
  menu.nav(Nav::Right);
  menu.nav(Nav::Down);
  press(ImGuiKey_Enter);   // on "brake"
  press(ImGuiKey_UpArrow);
  CHECK(!menu.capturing() && m.get("brake") == "Down" && menu.status_text() == "Up is already used by Accelerate.");
  press(ImGuiKey_Enter);
  press(ImGuiKey_LeftCtrl);
  CHECK(m.get("brake") == "Control" && menu.status_text().empty());
  press(ImGuiKey_Enter);
  press(ImGuiKey_Q);
  CHECK(!menu.capturing() && m.get("brake") == "Control" && menu.status_text() == "This key cannot be used.");
  menu.nav(Nav::Down);
  press(ImGuiKey_Enter);   // on "menu_up": the brake's key, of the other scope
  press(ImGuiKey_LeftCtrl);
  CHECK(m.get("menu_up") == "Control" && m.get("brake") == "Control");
}

// Resetting some rows leaves no key on two of them: a row whose default key another one holds, one that is not reset, stays.
static void test_reset_of_some_keys() {
  Model m;
  auto bind = [&](const char* id, const char* key, const char* scope = "") {
    Setting s{id, id, "", Kind::KeyBind, key, {}, 0, 0, 1, "", When::Now, "keys", id, nullptr};
    s.key_scope = scope;
    m.add(std::move(s));
  };
  bind("fire", "Space");
  bind("jump", "J");
  bind("duck", "D, X");
  bind("gas", "W", "driving");
  bind("up", "U", "menus");
  auto keys = [&](const char* fire, const char* jump, const char* duck) {
    m.set("fire", fire);
    m.set("jump", jump);
    m.set("duck", duck);
  };
  std::vector<std::string> kept;
  // another row has the default key
  keys("Q", "Space", "D, X");
  CHECK(m.reset_some({"fire"}, &kept) == 0 && m.get("fire") == "Q" && kept == std::vector<std::string>({"fire"}));
  CHECK(!m.reset("fire") && m.get("fire") == "Q" && m.key_user("Space") == m.find("jump"));
  // both are reset: in either order
  for (const std::vector<std::string>& ids : {std::vector<std::string>{"fire", "jump"}, {"jump", "fire"}}) {
    keys("J", "Space", "D, X");
    CHECK(m.reset_some(ids, &kept) == 2 && m.get("fire") == "Space" && m.get("jump") == "J" && kept.empty());
  }
  // one that stays holds a key that the next one wants: it stays as well, in either order; one key of several counts
  for (const std::vector<std::string>& ids : {std::vector<std::string>{"fire", "jump"}, {"jump", "fire"}}) {
    keys("J", "Q", "x, Space");
    CHECK(m.reset_some(ids, &kept) == 0 && m.get("fire") == "J" && m.get("jump") == "Q" && kept.size() == 2);
  }
  keys("X", "Q", "B");
  CHECK(m.reset_some({"duck", "jump"}, &kept) == 1 && m.get("duck") == "B" && m.get("jump") == "J" && kept == std::vector<std::string>({"duck"}));
  // another scope's key is no obstacle; one without a scope is
  m.set("gas", "G");
  m.set("up", "W");
  CHECK(m.reset("gas") && m.get("gas") == "W" && m.get("up") == "W");
  m.set("gas", "G");
  m.set("up", "U");
  m.set("fire", "W");
  CHECK(!m.reset("gas") && m.get("gas") == "G");
  // all of them: always
  CHECK(m.reset_all() == 3 && m.get("fire") == "Space" && m.get("duck") == "D, X" && m.get("gas") == "W");
  // two rows that were declared with the same default, and one that is at it already: nothing to keep
  bind("twin", "Space");
  CHECK(m.reset_some({"fire", "twin"}, &kept) == 0 && kept.empty());
}

// Escape on a row that waits for a key: let go again it cancels, held for a second it is the key. And the ways out.
static void test_escape_for_a_row() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Menu menu(m, nullptr, Hooks());
  menu.add_category("One", [] { return std::vector<Row>{Row::setting("k"), Row::setting("t")}; });
  RawInput in;
  in.pads[0].connected = true;
  std::vector<ImGuiKey> held;
  in.key_down = [&](ImGuiKey k) { return std::find(held.begin(), held.end(), k) != held.end(); };
  float dt = 1.0f / 60.0f;
  auto seconds = [&](float s) {
    for (int i = 0; i < int(s * 60.0f + 0.5f); ++i) menu.update_input(in, dt);
  };
  auto wait = [&] {
    menu.nav(Nav::Accept);
    seconds(0.1f);
    CHECK(menu.capturing_key());
  };
  auto on_row = [&] { return menu.is_open() && !menu.capturing() && menu.focus_description() == "pane:One/k"; };
  menu.open_at("One");
  seconds(0.1f);
  // a tap, also a slow one: nothing is taken, and it is not Back either
  for (const float tap : {1.0f / 60.0f, 0.5f}) {
    wait();
    held = {ImGuiKey_Escape};
    seconds(tap);
    CHECK(menu.capturing() && m.get("k") == "Space");
    held.clear();
    seconds(0.1f);
    CHECK(on_row() && m.get("k") == "Space");
  }
  // a tap where the host knows no time
  wait();
  dt = 0.0f;
  held = {ImGuiKey_Escape};
  seconds(0.1f);
  held.clear();
  seconds(0.1f);
  dt = 1.0f / 60.0f;
  CHECK(on_row() && m.get("k") == "Space");
  // held: it is the key, and held on it does nothing else
  wait();
  held = {ImGuiKey_Escape};
  seconds(1.1f);
  CHECK(on_row() && m.get("k") == "Escape");
  seconds(2.0f);
  CHECK(on_row());
  held.clear();
  seconds(0.1f);
  CHECK(on_row());
  // it is Back again
  held = {ImGuiKey_Escape};
  seconds(0.1f);
  held.clear();
  seconds(0.1f);
  CHECK(menu.is_open() && menu.focus_description() == "list:One");
  menu.nav(Nav::Right);
  // pad B is the way out also while Escape is stuck, and so is the shortcut
  m.set("k", "Q");
  wait();
  held = {ImGuiKey_Escape};
  seconds(0.1f);
  in.pads[0].b = true;
  seconds(0.1f);
  CHECK(on_row() && m.get("k") == "Q");
  in.pads[0].b = false;
  held.clear();
  seconds(0.1f);
  wait();
  held = {ImGuiKey_Escape};
  seconds(0.1f);
  held = {ImGuiKey_Escape, shortcut().key};
  seconds(0.1f);
  CHECK(!menu.is_open() && !menu.capturing() && m.get("k") == "Q");
  held.clear();
  seconds(0.1f);
  // another key beside it is not taken; the next wait counts from the beginning
  menu.open_at("One");
  seconds(0.1f);
  wait();
  held = {ImGuiKey_Escape};
  seconds(0.8f);
  held = {ImGuiKey_Escape, ImGuiKey_J};
  seconds(0.1f);
  held.clear();
  seconds(0.1f);
  CHECK(on_row() && m.get("k") == "Q");
  wait();
  held = {ImGuiKey_Escape};
  seconds(0.5f);
  CHECK(menu.capturing());
  held.clear();
  seconds(0.1f);
  CHECK(on_row() && m.get("k") == "Q");
}

// A host's second key as a setting without a row and without a place in the store: refused on a row like any other key in use.
static void test_second_key_is_taken() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  m.add({"list_key", "Achievements", "", Kind::KeyBind, "F7", {}, 0, 0, 1, "", When::Now, "", "", nullptr});
  Menu menu(m, nullptr, Hooks());
  menu.add_category("One", [] { return std::vector<Row>{Row::setting("k")}; });
  RawInput in;
  ImGuiKey down = ImGuiKey_None;
  in.key_down = [&](ImGuiKey k) { return down != ImGuiKey_None && k == down; };
  menu.open_at("One");
  menu.update_input(in, 1.0f / 60.0f);
  menu.nav(Nav::Accept);
  menu.update_input(in, 1.0f / 60.0f);
  down = ImGuiKey_F7;
  menu.update_input(in, 1.0f / 60.0f);
  CHECK(!menu.capturing() && m.get("k") == "Space" && menu.status_text() == "F7 is already used by Achievements.");
}

static void test_capture_row() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  int begins = 0, polls = 0, cancels = 0, clears = 0;
  Capture::Poll answer = Capture::Poll::Waiting;
  std::string say;
  auto menu = std::make_unique<Menu>(m, nullptr, Hooks());
  Capture c;
  c.begin = [&] { ++begins; };
  c.poll = [&] {
    ++polls;
    if (!say.empty()) menu->status(say, true);
    return answer;
  };
  c.cancel = [&] { ++cancels; };
  c.clear = [&] { ++clears; };
  menu->add_category("One", [&] {
    return std::vector<Row>{Row::setting("t"), Row::capturing("Steering", [] { return std::string("axis 0"); }, c),
                            Row::capturing("Plain", nullptr, Capture())};
  });
  RawInput in;
  in.pads[0].connected = true;
  auto step = [&](int n = 1) { while (n-- > 0) menu->update_input(in, 1.0f / 60.0f); };
  auto at = [&] { return menu->focus_description(); };
  menu->open();
  step();
  menu->nav(Nav::Right);
  menu->nav(Nav::Down);
  CHECK(at() == "pane:One/Steering");
  // begin only once A is let go, then a poll per frame
  in.pads[0].a = true;
  step(5);
  CHECK(menu->capturing() && !menu->capturing_key() && begins == 0 && polls == 0);
  in.pads[0].a = false;
  step();
  CHECK(begins == 1 && polls == 0);
  step(3);
  CHECK(polls == 3 && menu->capturing());
  // navigation is held, and what ended the wait does not repeat into the menu
  in.pads[0].down = true;
  step();
  CHECK(at() == "pane:One/Steering");
  answer = Capture::Poll::Done;
  step();
  CHECK(!menu->capturing() && cancels == 0 && polls == 5);
  step(60);
  CHECK(at() == "pane:One/Steering" && polls == 5);
  in.pads[0].down = false;
  step();
  // gave up: the menu says so, or the host's own words stay
  answer = Capture::Poll::GaveUp;
  menu->nav(Nav::Accept);
  step(2);
  CHECK(!menu->capturing() && menu->status_text() == "Nothing detected.");
  say = "Not that one.";
  menu->nav(Nav::Accept);
  CHECK(menu->status_text().empty());
  step(2);
  CHECK(!menu->capturing() && menu->status_text() == "Not that one." && cancels == 0);
  say.clear();
  answer = Capture::Poll::Waiting;
  // cancelled by B, by Nav::Back, by closing, by open_at, by a second wait, by the destructor
  menu->nav(Nav::Accept);
  step(2);
  in.pads[0].b = true;
  step(2);
  in.pads[0].b = false;
  step();
  CHECK(!menu->capturing() && cancels == 1 && menu->is_open() && at() == "pane:One/Steering");
  menu->nav(Nav::Accept);
  step(2);
  menu->nav(Nav::Back);
  CHECK(!menu->capturing() && cancels == 2);
  menu->nav(Nav::Accept);
  step(2);
  menu->close();
  CHECK(!menu->capturing() && cancels == 3);
  menu->open_at("One");
  menu->nav(Nav::Accept);
  step(2);
  menu->open_at("One");
  CHECK(!menu->capturing() && cancels == 4);
  menu->nav(Nav::Accept);
  step(2);
  menu->begin_capture("k");
  CHECK(menu->capturing_key() && cancels == 5);
  menu->cancel_capture();
  // cancelled before the press was let go: it never began, so there is nothing to cancel
  const int before = begins;
  menu->nav(Nav::Accept);
  menu->nav(Nav::Back);
  CHECK(begins == before && cancels == 5);
  // clear, on the row only
  menu->nav(Nav::Clear);
  CHECK(clears == 1);
  menu->nav(Nav::Accept);
  menu->nav(Nav::Clear);
  CHECK(clears == 1 && menu->capturing());
  menu->nav(Nav::Back);
  // a row with no functions at all: gives up at once, no clear
  menu->nav(Nav::Down);
  menu->nav(Nav::Clear);
  menu->nav(Nav::Accept);
  step(2);
  CHECK(!menu->capturing() && at() == "pane:One/Plain");
  menu->nav(Nav::Up);
  menu->nav(Nav::Accept);
  step(2);
  menu.reset();
  CHECK(cancels == 6);
}

static void test_direct_open() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  int closed = 0;
  bool open_in_hook = true;
  Menu* self = nullptr;
  Hooks h;
  h.closed = [&] { ++closed; open_in_hook = self->is_open(); };
  Menu menu(m, nullptr, h);
  self = &menu;
  menu.add_category("One", [] { return std::vector<Row>{Row::setting("t")}; });
  menu.add_category("Two", [] { return std::vector<Row>{Row::setting("c"), Row::setting("n")}; });
  menu.add_category("Bare", [] { return std::vector<Row>{Row::text("x", nullptr)}; });
  menu.add_action("Quit", [] {});
  auto at = [&](const char* where) { return menu.focus_description() == where; };
  CHECK(!menu.open_at("Quit") && !menu.open_at("Nope") && !menu.is_open());
  CHECK(menu.open_at("Two") && menu.is_open() && at("pane:Two/c"));
  menu.nav(Nav::Down);
  menu.close();
  CHECK(closed == 1 && !open_in_hook);
  menu.close();
  CHECK(closed == 1);          // it was closed already
  menu.open();
  CHECK(at("list:One"));       // not remembered
  // while open: goes there, one session, one close
  m.set("t", "true");
  CHECK(menu.open_at("Two") && at("pane:Two/n") && m.session_changed());
  menu.close();
  CHECK(closed == 2);
  menu.open();
  CHECK(at("list:One"));
  menu.close();
  // the player goes on and comes back: remembered
  menu.open_at("Two");
  menu.nav(Nav::NextEntry);
  menu.nav(Nav::PrevEntry);
  menu.close();
  menu.open();
  CHECK(at("list:Two"));
  // from an action entry, then closed: as a plain close there
  menu.nav(Nav::Down);
  menu.nav(Nav::Down);
  CHECK(at("list:Quit"));
  menu.open_at("One");
  menu.close();
  menu.open();
  CHECK(at("list:Bare"));
  // a page with nothing to take the cursor: the list
  menu.close();
  CHECK(menu.open_at("Bare") && at("list:Bare"));
  // a sub page is dropped; toggle_at closes on its entry only
  menu.toggle_at("Two");
  CHECK(at("pane:Two/n"));
  menu.push(std::make_unique<RowsPage>("Sub", [] { return std::vector<Row>{Row::setting("k")}; }));
  menu.open_at("Two");
  CHECK(at("pane:Two/n"));
  const int before = closed;
  menu.toggle_at("Two");
  CHECK(!menu.is_open() && closed == before + 1);
  menu.toggle_at("Two");
  CHECK(menu.is_open() && at("pane:Two/n"));
}

// A click elsewhere while a row waits ends the wait; a sub page may be closed by a click on its own row.
static void test_mouse_wait_and_pop() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  int cancels = 0;
  Menu menu(m, nullptr, Hooks());
  Capture c;
  c.poll = [] { return Capture::Poll::Waiting; };
  c.cancel = [&] { ++cancels; };
  menu.add_category("One", [&] {
    return std::vector<Row>{Row::setting("t"), Row::capturing("Steering", [] { return std::string("axis 0"); }, c)};
  });
  menu.add_category("Two", [] { return std::vector<Row>{Row::setting("r")}; });
  ImGuiIO& io = ImGui::GetIO();
  RawInput in;
  auto frame = [&] {
    in.mouse_down = io.MouseDown[0];
    menu.update_input(in, 1.0f / 60.0f);
    ImGui::NewFrame();
    menu.draw(Frame());
    ImGui::Render();
  };
  auto click = [&](float x, float y) {
    io.AddMousePosEvent(x, y);
    frame();
    frame();
    io.AddMouseButtonEvent(0, true);
    frame();
    io.AddMouseButtonEvent(0, false);
    frame();
    frame();
  };
  const float row1 = 113.0f, row2 = 155.0f;
  menu.open();
  frame();
  click(700.0f, row2);
  CHECK(menu.capturing() && cancels == 0);
  click(250.0f, 141.0f);   // the second entry of the list
  CHECK(!menu.capturing() && cancels == 1 && menu.focus_description() == "list:Two");
  menu.open_at("One");
  click(700.0f, row2);
  CHECK(menu.capturing());
  click(700.0f, row1);     // the toggle: it flips as well
  CHECK(!menu.capturing() && cancels == 2 && applied["t"] == "true");
  int ran = 0;
  menu.push(std::make_unique<RowsPage>("Sub", [&] {
    return std::vector<Row>{Row::action("Go", "Go", [&] { ++ran; menu.pop(); ++ran; }), Row::setting("k")};
  }));
  frame();
  click(700.0f, row1);
  CHECK(ran == 2 && menu.focus_description() == "pane:One/t");
}

// A byte order mark at the start of the file: skipped when reading, kept when writing, never added.
static void test_ini_byte_order_mark() {
  const std::string bom = "\xEF\xBB\xBF";
  std::string v, t = bom + "[Display]\r\nvsync = on\r\n";
  CHECK(IniFile::get(t, "display", "vsync", v) && v == "on");
  IniFile::set(t, "display", "vsync", "off");
  CHECK(t == bom + "[Display]\r\nvsync = off\r\n");
  IniFile::set(t, "display", "size", "2");
  CHECK(t == bom + "[Display]\r\nvsync = off\r\nsize = 2\r\n");
  std::string top = bom + "first = 1\n\n[a]\nk = 1\n";   // a key on the marked line, before any section
  CHECK(IniFile::get(top, "", "first", v) && v == "1");
  IniFile::set(top, "", "first", "2");
  CHECK(top == bom + "first = 2\n\n[a]\nk = 1\n");
  std::string sec = bom + "[a]\nk = 1\n";                // a new top key goes after the mark
  IniFile::set(sec, "", "n", "5");
  CHECK(sec == bom + "n = 5\n\n[a]\nk = 1\n");
  std::string only = bom;
  IniFile::set(only, "a", "k", "1");
  CHECK(only == bom + "[a]\nk = 1\n");
  std::string plain = "[a]\nk = 1\n";
  IniFile::set(plain, "a", "k", "2");
  CHECK(plain == "[a]\nk = 2\n");
  const std::string path = "pmenu_unit_bom.ini";
  {
    std::ofstream o(path, std::ios::binary);
    o << bom << "[s]\nt = true\n";
  }
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  IniFile f(path);
  m.load(f);
  CHECK(m.get("t") == "true");
  m.set("t", "false");
  CHECK(m.save(f));
  CHECK(read_all(path) == bom + "[s]\nt = false\n");
  std::remove(path.c_str());
}

// Draws one frame, at 1280 x 720 or the size given.
static void draw_frame(Menu& menu, double time = 0.0, ImVec2 display = ImVec2(1280, 720)) {
  ImGuiIO& io = ImGui::GetIO();
  io.DisplaySize = display;
  io.DeltaTime = 1.0f / 60.0f;
  Frame f;
  f.display = display;
  f.time = time;
  ImGui::NewFrame();
  menu.draw(f);
  ImGui::Render();
}
// The library's window whose name holds this, among those drawn in the last frame; null when there is none.
static ImGuiWindow* drawn_window(const char* part) {
  ImGuiContext& g = *ImGui::GetCurrentContext();
  ImGuiWindow* found = nullptr;
  for (ImGuiWindow* w : g.Windows)
    if (w->LastFrameActive == g.FrameCount && std::strstr(w->Name, part)) found = w;
  return found;
}

static void test_text_and_progress_rows() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Menu menu(m, nullptr, Hooks());
  bool takes = false;
  float done = 0.0f;
  menu.add_category("One", [&] {
    Row path = Row::text("Path", [] { return std::string("C:/a/long/path"); });
    path.takes_cursor = takes;
    path.help = "C:/a/long/path in full";
    return std::vector<Row>{Row::setting("t"), path, Row::progress("Load", [&] { return done; }), Row::setting("c")};
  });
  menu.add_category("Only text", [&] {
    Row r = Row::text("Alone", nullptr);
    r.takes_cursor = takes;
    return std::vector<Row>{r};
  });
  menu.open();
  menu.nav(Nav::Right);
  menu.nav(Nav::Down);
  CHECK(menu.focus_description() == "pane:One/c");       // passed over, as ever
  menu.nav(Nav::NextEntry);
  CHECK(menu.focus_description() == "list:Only text");   // nothing there takes the cursor
  menu.nav(Nav::PrevEntry);
  menu.nav(Nav::Right);
  takes = true;
  menu.nav(Nav::Up);
  CHECK(menu.focus_description() == "pane:One/Path");    // the progress row did not ask for it
  menu.nav(Nav::Accept);
  menu.nav(Nav::Right);
  menu.nav(Nav::Clear);
  CHECK(menu.focus_description() == "pane:One/Path" && applied.empty());
  draw_frame(menu);
  menu.nav(Nav::Left);
  CHECK(menu.focus_description() == "list:One");
  menu.nav(Nav::Down);
  menu.nav(Nav::Right);
  CHECK(menu.focus_description() == "pane:Only text/Alone");
  menu.nav(Nav::PrevEntry);
  const float zero = 0.0f;
  for (float f : {-1.0f, 0.4f, 7.0f, zero / zero}) {     // drawn clamped, whatever the host answers
    done = f;
    draw_frame(menu);
  }
  CHECK(menu.focus_description() == "pane:One/Path");
}

static void test_ask_page() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Menu menu(m, nullptr, Hooks());
  std::string did;
  auto ask = [&](int safe) {
    return std::make_unique<AskPage>("Sure?", "A few lines.",
                                     std::vector<AskButton>{{"Keep", nullptr},
                                                            {"Do it", [&] { did += "d" + menu.focus_description() + ";"; }},
                                                            {"Look", [&] { did += "l"; }, true}},
                                     safe);
  };
  menu.add_category("One", [&] {
    return std::vector<Row>{Row::setting("t"), Row::open_page("Ask", [&] { return ask(0); }), Row::open_page("Ask 2", [&] { return ask(1); })};
  });
  menu.open();
  menu.nav(Nav::Right);
  menu.nav(Nav::Down);
  menu.nav(Nav::Accept);
  CHECK(menu.focus_description() == "pane:Sure?/Keep");
  draw_frame(menu);
  menu.nav(Nav::Up);
  CHECK(menu.focus_description() == "pane:Sure?/Keep");
  menu.nav(Nav::Accept);
  CHECK(menu.focus_description() == "pane:One/Ask" && did.empty());
  menu.nav(Nav::Accept);
  menu.nav(Nav::Down);
  menu.nav(Nav::Back);                                    // no answer
  CHECK(menu.focus_description() == "pane:One/Ask" && did.empty());
  menu.nav(Nav::Accept);
  menu.nav(Nav::Down);
  menu.nav(Nav::Accept);                                  // the page has closed when the function runs
  CHECK(did == "dpane:One/Ask;");
  did.clear();
  menu.nav(Nav::Accept);
  menu.nav(Nav::Down);
  menu.nav(Nav::Down);
  menu.nav(Nav::Accept);
  CHECK(did == "l" && menu.focus_description() == "pane:Sure?/Look");   // this one stays
  menu.nav(Nav::Left);
  CHECK(menu.focus_description() == "list:One");
  menu.nav(Nav::Right);
  CHECK(menu.focus_description() == "pane:Sure?/Keep");   // back on the safe one
  menu.nav(Nav::Back);
  menu.nav(Nav::Down);
  menu.nav(Nav::Accept);
  CHECK(menu.focus_description() == "pane:Sure?/Do it");  // the host's own choice of the safe button
  menu.nav(Nav::Down);
  menu.nav(Nav::Down);
  CHECK(menu.focus_description() == "buttons:Close");
  menu.nav(Nav::Up);
  CHECK(menu.focus_description() == "pane:Sure?/Do it");  // from below as well, not the last one
  menu.close();
  // a button may close the menu, and may ask again
  Menu other(m, nullptr, Hooks());
  other.add_category("One", [&] { return std::vector<Row>{Row::setting("t")}; });
  other.open();
  other.push(std::make_unique<AskPage>("A", "", std::vector<AskButton>{{"Next", [&] {
    other.push(std::make_unique<AskPage>("B", "", std::vector<AskButton>{{"Close", [&] { other.close(); }}}, 9));
  }}}));
  other.nav(Nav::Accept);
  CHECK(other.focus_description() == "pane:B/Close");
  other.nav(Nav::Accept);
  CHECK(!other.is_open());
  // the mouse
  other.open();
  int hit = 0;
  other.push(std::make_unique<AskPage>("C", "Text.", std::vector<AskButton>{{"One", nullptr}, {"Two", [&] { ++hit; }}}));
  draw_frame(other);
  draw_frame(other);
  const ImGuiWindow* text = drawn_window("##text");
  CHECK(text != nullptr);
  if (!text) return;
  ImGuiIO& io = ImGui::GetIO();
  io.AddMousePosEvent(text->Pos.x + 50.0f, text->Pos.y + text->Size.y + 18.0f + 36.0f + 15.0f);
  draw_frame(other);
  draw_frame(other);
  io.AddMouseButtonEvent(0, true);
  draw_frame(other);
  io.AddMouseButtonEvent(0, false);
  draw_frame(other);
  CHECK(hit == 1 && other.focus_description() == "pane:One/t");
  io.AddMousePosEvent(-100.0f, -100.0f);
}

// Up from the Close button comes into the question on the way back, whichever way the player got down there.
static void test_quit_from_below() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  int quits = 0;
  Menu menu(m, nullptr, Hooks());
  menu.add_category("One", [] { return std::vector<Row>{Row::setting("t")}; });
  menu.add_action("Quit", [&] { ++quits; }, "Quit the game?");
  auto at = [&](const char* where) { return menu.focus_description() == where; };
  menu.open();
  menu.nav(Nav::Down);
  for (const Nav first : {Nav::Down, Nav::Left}) {   // over the page's own buttons, or by the list
    menu.nav(Nav::Accept);
    menu.nav(first);
    menu.nav(Nav::Down);
    CHECK(at("buttons:Close"));
    menu.nav(Nav::Up);
    CHECK(at("pane:Are you sure?/Go back"));
    menu.nav(Nav::Accept);
    CHECK(at("list:Quit") && quits == 0);
  }
}

// Start + Back held: the question of the quit entry, or the host's quit at once where the menu cannot ask.
static void test_quit_held() {
  struct Game {
    std::map<std::string, std::string> applied;
    Model m = make_model(&applied);
    int hook = 0, entry = 0;      // which way it was told to quit
    bool draws = true;            // the host draws the menu
    bool gives_up = false;        // ... and closes one it has not drawn for a second
    int undrawn = 0;
    std::string why;              // the log's last line about the hold
    RawInput in;
    std::unique_ptr<Menu> menu;
    Game(const char* label, bool asks) {
      Hooks h;
      h.quit = [this] { ++hook; };
      h.log = [this](const std::string& l) {
        const std::string held = "shortcut: Start+Back held: ";
        if (l.compare(0, held.size(), held) == 0) why = l.substr(held.size());
      };
      menu = std::make_unique<Menu>(m, nullptr, h);
      menu->add_category("One", [] { return std::vector<Row>{Row::setting("t")}; });
      menu->add_action(label, [this] { ++entry; }, "Quit the game?", asks);
      in.pads[0].connected = true;
    }
    void run(float seconds) {
      for (int i = 0; i < int(seconds * 60.0f + 0.5f); ++i) {
        menu->update_input(in, 1.0f / 60.0f);
        if (draws) draw_frame(*menu);
        undrawn = draws || !menu->is_open() ? 0 : undrawn + 1;
        if (gives_up && undrawn >= 60) menu->close();
      }
    }
    void chord(bool down) { in.pads[0].start = in.pads[0].back = down; }
    bool at(const char* where) const { return menu->focus_description() == where; }
  };
  const char* const kAsks = "pane:Are you sure?/Go back";
  {
    Game g("Quit", true);
    g.chord(true);
    g.run(2.9f);
    CHECK(g.menu->is_open() && g.at("list:One"));
    g.run(0.2f);
    CHECK(g.at(kAsks) && g.hook == 0);
    g.run(5.0f);
    g.chord(false);
    g.run(0.1f);
    CHECK(g.menu->is_open() && g.at(kAsks) && g.hook == 0 && g.entry == 0);
    g.menu->nav(Nav::Down);
    g.menu->nav(Nav::Accept);
    CHECK(g.entry == 1 && g.hook == 0);
    // the question put up by hand while the two are held: the hold leaves it as it is
    g.menu->close();
    g.chord(true);
    g.run(1.0f);
    g.menu->nav(Nav::Down);
    g.menu->nav(Nav::Accept);
    g.menu->nav(Nav::Down);
    g.run(3.0f);
    CHECK(g.at("pane:Are you sure?/Quit") && g.hook == 0 && g.entry == 1);
    g.menu->nav(Nav::Back);
    CHECK(g.at("list:Quit") && g.menu->current_page() == nullptr);   // there was only the one
  }
  {   // an entry that does not ask, no entry of that name, another name
    Game off("Quit", false), other("Leave", true), named("Leave", true);
    named.menu->quit_entry = "Leave";
    for (Game* g : {&off, &other, &named}) {
      g->chord(true);
      g->run(5.0f);
    }
    CHECK(off.hook == 1 && off.entry == 0 && off.at("list:One"));
    CHECK(other.hook == 1 && other.entry == 0);
    CHECK(named.hook == 0 && named.at(kAsks));
    CHECK(off.why == "quit (the entry \"Quit\" does not ask)" && other.why == "quit (there is no entry \"Quit\")" && named.why == "asks");
  }
  {   // never drawn: quits on the same hold, also when the host has closed the menu again meanwhile
    Game open("Quit", true), closed("Quit", true);
    closed.gives_up = true;
    for (Game* g : {&open, &closed}) {
      g->draws = false;
      g->chord(true);
      g->run(2.9f);
      CHECK(g->hook == 0);
      g->run(3.0f);
      CHECK(g->hook == 1 && g->entry == 0);
    }
    CHECK(!closed.menu->is_open());
    CHECK(open.why == "quit (the menu is open and was not drawn for a second)");
    CHECK(closed.why == "quit (the menu was not drawn, and the host has closed it again)");
  }
  {   // the whole game stands still for five seconds, no update and no drawing: that is no menu that cannot be drawn
    Game g("Quit", true);
    g.chord(true);
    g.run(1.0f);
    g.menu->update_input(g.in, 5.0f);
    CHECK(g.hook == 0 && g.at(kAsks));
    g.run(3.0f);
    CHECK(g.hook == 0 && g.at(kAsks));
  }
  for (const bool gives_up : {false, true}) {   // the drawing stops with the menu open: held on a second longer, it quits
    Game g("Quit", true);
    g.gives_up = gives_up;
    g.menu->open();
    g.run(1.0f);
    g.draws = false;
    g.chord(true);
    g.run(3.5f);
    CHECK(g.hook == 0 && g.at(kAsks));
    g.run(3.0f);
    CHECK(g.hook == 1 && g.entry == 0 && g.why == "quit (the question was not drawn)");
  }
  {   // slow to come onto the screen, but there in the end
    Game g("Quit", true);
    g.draws = false;
    g.chord(true);
    g.run(0.9f);
    g.draws = true;
    g.run(2.0f);
    g.draws = false;
    g.run(0.9f);
    g.draws = true;
    g.run(3.0f);
    CHECK(g.hook == 0 && g.at(kAsks));
  }
}

// An action of the left list asks before it runs, on the same kind of page, unless the host says that it does not.
static void test_action_asks() {
  std::map<std::string, std::string> applied, file;
  Model m = make_model(&applied);
  CallbackStore store([&](const std::string& s, const std::string& k, std::string& v) {
                        const auto it = file.find(s + "/" + k);
                        if (it == file.end()) return false;
                        v = it->second;
                        return true;
                      },
                      [&](const std::vector<Change>& items, std::string*) {
                        for (const Change& i : items) file[i.section + "/" + i.key] = i.value;
                        return true;
                      });
  int quits = 0, others = 0, at_once = 0;
  bool open_when_run = false;
  Menu* self = nullptr;
  Menu menu(m, &store, Hooks());
  self = &menu;
  menu.add_category("One", [] { return std::vector<Row>{Row::setting("t")}; });
  menu.add_action("Quit", [&] { ++quits; open_when_run = self->is_open(); }, "Quit the game?");
  menu.add_action("Other", [&] { ++others; });                            // the question made of its label
  menu.add_action("At once", [&] { ++at_once; }, std::string(), false);   // the option that turns it off
  auto at = [&](const char* where) { return menu.focus_description() == where; };
  menu.open();
  m.set("t", "true");
  menu.nav(Nav::Down);
  menu.nav(Nav::Right);   // only A asks
  CHECK(at("list:Quit"));
  menu.nav(Nav::Accept);
  CHECK(at("pane:Are you sure?/Go back") && quits == 0);
  menu.nav(Nav::Accept);
  CHECK(at("list:Quit") && quits == 0 && menu.is_open());
  menu.nav(Nav::Accept);
  menu.nav(Nav::Down);
  CHECK(at("pane:Are you sure?/Quit"));
  menu.nav(Nav::Back);
  CHECK(at("list:Quit") && quits == 0 && menu.is_open());
  // Left to the list and back in, by A or Right: the same question, on the way back again
  for (const Nav in : {Nav::Accept, Nav::Right}) {
    menu.nav(Nav::Accept);
    menu.nav(Nav::Down);
    menu.nav(Nav::Left);
    CHECK(at("list:Quit"));
    menu.nav(in);
    CHECK(at("pane:Are you sure?/Go back"));
    menu.nav(Nav::Back);
    CHECK(at("list:Quit") && menu.current_page() == nullptr);
  }
  // closed while the question is up, on either button: no quit, the settings are saved, no question the next time
  menu.nav(Nav::Accept);
  menu.nav(Nav::Down);
  menu.close();
  CHECK(quits == 0 && file["s/t"] == "true");
  menu.open();
  CHECK(at("list:One"));
  menu.nav(Nav::Down);
  CHECK(at("list:Quit") && menu.current_page() == nullptr);
  // yes: once, and the menu is still open for the host, as it always was; what was changed is saved when it closes
  m.set("t", "false");
  menu.nav(Nav::Accept);
  menu.nav(Nav::Down);
  menu.nav(Nav::Accept);
  CHECK(quits == 1 && open_when_run && at("list:Quit") && m.unsaved());
  menu.close();
  CHECK(file["s/t"] == "false" && !m.unsaved());
  // the other two
  menu.open();
  menu.nav(Nav::Down);
  menu.nav(Nav::Down);
  menu.nav(Nav::Accept);
  CHECK(at("pane:Are you sure?/Go back") && others == 0);
  menu.nav(Nav::Down);
  CHECK(at("pane:Are you sure?/Other"));
  menu.nav(Nav::Accept);
  CHECK(others == 1);
  menu.nav(Nav::Down);
  menu.nav(Nav::Accept);
  CHECK(at("list:At once") && at_once == 1);
  // the mouse, in the list and on the buttons; the list's entries are 36 apart, a line between the page and the actions
  ImGuiIO& io = ImGui::GetIO();
  auto click = [&](float x, float y) {
    io.AddMousePosEvent(x, y);
    draw_frame(menu);
    draw_frame(menu);
    io.AddMouseButtonEvent(0, true);
    draw_frame(menu);
    io.AddMouseButtonEvent(0, false);
    draw_frame(menu);
  };
  draw_frame(menu);
  const ImGuiWindow* list = drawn_window("##entries");
  CHECK(list != nullptr);
  if (!list) return;
  const float x = list->Pos.x + 60.0f, bottom = list->DC.CursorMaxPos.y;   // under the last of the three actions
  const float quit_y = bottom - 2.0f * 36.0f - 15.0f, other_y = bottom - 36.0f - 15.0f;
  auto button = [&](int i) {
    const ImGuiWindow* text = drawn_window("##text");
    CHECK(text != nullptr);
    if (text) click(text->Pos.x + 50.0f, text->Pos.y + text->Size.y + 18.0f + 36.0f * float(i) + 15.0f);
  };
  click(x, quit_y);
  CHECK(at("pane:Are you sure?/Go back") && quits == 1);
  click(x, quit_y);   // again: still the question
  CHECK(at("pane:Are you sure?/Go back") && quits == 1);
  button(0);
  CHECK(at("list:Quit") && quits == 1);
  click(x, quit_y);
  click(x, other_y);   // from one question to the other: the first is gone
  CHECK(at("pane:Are you sure?/Go back") && menu.entry_label() == "Other");
  menu.nav(Nav::Left);
  menu.nav(Nav::Up);
  CHECK(at("list:Quit") && menu.current_page() == nullptr);
  click(x, quit_y);
  button(1);
  CHECK(at("list:Quit") && quits == 2 && others == 1);
  io.AddMousePosEvent(-100.0f, -100.0f);
}

// The room for the help is the page's, not the row's; two lines as before when nothing needs more.
static void test_help_room() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Menu menu(m, nullptr, Hooks());
  std::string help;
  menu.add_category("One", [&] {
    Row a = Row::action("A", "Go", [] {}), b = Row::action("B", "Go", [] {});
    a.help = "Short.";
    b.help = help;
    return std::vector<Row>{a, b};
  });
  menu.open();
  menu.nav(Nav::Right);
  auto rows_height = [&] {
    draw_frame(menu);
    const ImGuiWindow* w = drawn_window("##rows");
    return w ? w->Size.y : 0.0f;
  };
  const float two = rows_height();
  CHECK(two > 100.0f);
  help = "1\n2";
  CHECK(rows_height() == two);
  help = "1\n2\n3\n4";
  const float four = rows_height();
  CHECK(four < two);
  menu.nav(Nav::Down);
  CHECK(rows_height() == four);       // the same with the cursor on the long one
  help = "1\n2\n3\n4\n5\n6";
  const float six = rows_height();
  CHECK(six < four);
  help = "1\n2\n3\n4\n5\n6\n7\n8";
  CHECK(rows_height() == six);        // the most
}

static void test_two_line_list() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Menu menu(m, nullptr, Hooks());
  bool second = false;
  std::string detail = "Short.";
  int asked = 0;
  uint64_t version = 0;
  std::vector<std::string> titles{"a", "b", "c"};
  menu.add_page("List", std::make_unique<ListPage>("List", nullptr, [&] {
    ++asked;
    std::vector<ListItem> v;
    for (const auto& t : titles) {
      ListItem it;
      it.title = t;
      it.detail = detail;
      if (second && t == "b") it.second = "(second)";
      v.push_back(it);
    }
    return v;
  }, [&] { return version; }));
  menu.open();
  menu.nav(Nav::Right);
  menu.nav(Nav::Down);
  auto draw = [&](const char* part) {
    draw_frame(menu);
    draw_frame(menu);
    return drawn_window(part);
  };
  const ImGuiWindow* box = draw("##detail");
  CHECK(box && box->Size.y == 92.0f);
  const float content = drawn_window("##list")->ContentSize.y;
  CHECK(asked == 1);                                    // the version is the same: the items are not asked for again
  second = true;
  detail = "One line.\nAnother line.\nA third line.";
  ++version;
  box = draw("##detail");
  CHECK(asked == 2);
  CHECK(box && box->Size.y > 92.0f && box->ScrollMax.y == 0.0f);   // it all fits
  CHECK(drawn_window("##list")->ContentSize.y > content);
  const float height = box ? box->Size.y : 0.0f;
  menu.nav(Nav::Up);
  box = draw("##detail");
  CHECK(box && box->Size.y == height);                  // the same for an item without a second line
  menu.nav(Nav::Down);
  detail = std::string(60, '\n');
  ++version;
  box = draw("##detail");
  CHECK(box && box->Size.y < 300.0f);                   // about half of the page at the most
  // a change while the page is shown: the selection goes with its item
  detail.clear();
  titles = {"new", "a", "b", "c"};
  draw_frame(menu);
  CHECK(menu.focus_description() == "pane:List/b" && asked == 3);
  ++version;
  draw_frame(menu);
  CHECK(menu.focus_description() == "pane:List/b" && asked == 4);
  CHECK(static_cast<ListPage*>(menu.current_page())->selected() == 2);
  // without a version nothing changes until the page is shown again
  int plain = 0;
  Menu old(m, nullptr, Hooks());
  old.add_page("List", std::make_unique<ListPage>("List", nullptr, [&] { ++plain; return std::vector<ListItem>(1); }));
  old.open();
  draw_frame(old);
  draw_frame(old);
  CHECK(plain == 1);
  // no second lines at all: the box grows just the same when its text needs more than the usual height
  Menu tall(m, nullptr, Hooks());
  tall.add_page("List", std::make_unique<ListPage>("List", nullptr, [] {
    std::vector<ListItem> v(2);
    v[0].title = "a";
    v[1].title = "b";
    v[1].detail = "1\n2\n3\n4\n5\n6";
    return v;
  }));
  tall.open();
  tall.nav(Nav::Right);
  draw_frame(tall);
  draw_frame(tall);
  box = drawn_window("##detail");
  const float before = box ? box->Size.y : 0.0f;
  CHECK(before > 92.0f);
  tall.nav(Nav::Down);
  draw_frame(tall);
  draw_frame(tall);
  box = drawn_window("##detail");
  CHECK(box && box->Size.y == before && box->ScrollMax.y == 0.0f);
}

// An icon that comes later: with room kept for it nothing moves when it does; without, the rows are as high as they ever were.
static void test_list_icon_room() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Menu menu(m, nullptr, Hooks());
  std::vector<ListItem> items(3);
  for (ListItem& it : items) it.title = std::string(1, char('a' + (&it - items.data())));
  // long enough to be wrapped beside an icon, and not without one
  items[1].detail = "A description that takes a few lines of the box under the list, for the place of the big icon beside it "
                    "has to be kept as well, or the lines would break anew as it comes, and the box would grow under the list.";
  uint64_t version = 0;
  menu.add_page("List", std::make_unique<ListPage>("List", nullptr, [&] { return items; }, [&] { return version; }));
  menu.open();
  struct Seen {
    float list = 0.0f, box = 0.0f, text = 0.0f;
    int icons = 0;
  };
  const ImTextureID texture = (ImTextureID)0x1234;   // drawn by nobody here
  const auto look = [&] {
    ++version;
    draw_frame(menu);
    draw_frame(menu);
    Seen seen;
    const ImGuiWindow *list = drawn_window("##list"), *box = drawn_window("##detail");
    CHECK(list != nullptr && box != nullptr);
    if (list == nullptr || box == nullptr) return seen;
    seen.list = list->ContentSize.y;
    seen.box = box->Size.y;
    seen.text = box->DC.CursorStartPos.x + box->ContentSize.x;
    for (const ImGuiWindow* w : {list, box})
      for (const ImDrawCmd& cmd : w->DrawList->CmdBuffer)
        if (cmd.ElemCount != 0 && cmd.TexRef._TexID == texture) seen.icons += int(cmd.ElemCount) / 6;
    return seen;
  };
  const Seen none = look();
  for (ListItem& it : items) it.icon_room = true;
  const Seen room = look();
  CHECK(room.icons == 0 && room.list > none.list);
  items[0].icon.texture = texture;   // the selected one, so it is in the box as well
  const Seen one = look();
  CHECK(one.icons == 2 && one.list == room.list && one.box == room.box && one.text == room.text);
  for (ListItem& it : items) it.icon.texture = texture;
  const Seen all = look();
  CHECK(all.icons == 4 && all.list == room.list && all.box == room.box && all.text == room.text);
  for (ListItem& it : items) it.icon_room = false;   // icons alone: as it was before there was room to keep
  const Seen plain = look();
  CHECK(plain.icons == 4 && plain.list == room.list && plain.box == room.box);
  for (ListItem& it : items) it.icon = Icon();
  const Seen again = look();
  CHECK(again.icons == 0 && again.list == none.list && again.box == none.box);
}

// A list's rows go with the text size like all others. With icons they are higher, and the icon gets smaller with its row.
static void test_list_rows_of_small_text() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Menu menu(m, nullptr, Hooks());
  std::vector<ListItem> items(3);
  uint64_t version = 0;
  menu.add_page("List", std::make_unique<ListPage>("List", nullptr, [&] { return items; }, [&] { return version; }));
  menu.open();
  const ImTextureID texture = (ImTextureID)0x1234;   // drawn by nobody here
  struct Want { TextSize size; float row, icon_row, icon, gap; };
  for (const Want& want : {Want{TextSize::Tiny, 24.0f, 32.0f, 25.6f, 4.8f}, {TextSize::Small, 27.0f, 36.0f, 28.8f, 5.4f},
                           {TextSize::Normal, 30.0f, 40.0f, 32.0f, 6.0f}, {TextSize::Large, 30.0f, 40.0f, 32.0f, 6.0f}})
    for (const bool icons : {false, true}) {
      for (ListItem& it : items) it.icon.texture = icons ? texture : ImTextureID_Invalid;
      ++version;
      for (int i = 0; i < 2; ++i) {
        ImGui::GetIO().DisplaySize = ImVec2(1280, 720);   // scale 1
        Frame f;
        f.text_size = want.size;
        ImGui::NewFrame();
        menu.draw(f);
        ImGui::Render();
      }
      const ImGuiWindow* list = drawn_window("##list");
      CHECK(list != nullptr);
      if (list == nullptr) continue;
      const float row = icons ? want.icon_row : want.row;
      CHECK(std::fabs(list->ContentSize.y - (3.0f * row + 2.0f * want.gap)) <= 3.0f);   // (ImGui puts each on a whole pixel)
      int seen = 0;
      for (const ImDrawCmd& cmd : list->DrawList->CmdBuffer) {
        if (cmd.ElemCount == 0 || cmd.TexRef._TexID != texture) continue;
        for (unsigned quad = 0; quad < cmd.ElemCount / 6; ++quad, ++seen) {
          const ImDrawIdx* at = &list->DrawList->IdxBuffer[int(cmd.IdxOffset + quad * 6)];
          const ImVec2 a = list->DrawList->VtxBuffer[int(cmd.VtxOffset + at[0])].pos, b = list->DrawList->VtxBuffer[int(cmd.VtxOffset + at[2])].pos;
          CHECK(std::fabs(b.x - a.x - want.icon) < 0.1f && std::fabs(b.y - a.y - want.icon) < 0.1f);
        }
      }
      CHECK(seen == (icons ? 3 : 0));
    }
}

static void test_layout_scale() {
  for (ImVec2 d : {ImVec2(1280, 720), ImVec2(1280, 800), ImVec2(1920, 1080), ImVec2(3840, 2160), ImVec2(1024, 768), ImVec2(640, 480)})
    CHECK(layout_scale(d) == layout_scale(d.y));
  CHECK(layout_scale(ImVec2(720, 1280)) == 1.0f);
  CHECK(layout_scale(ImVec2(1080, 1920)) == 1.5f);
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Menu menu(m, nullptr, Hooks());
  menu.add_category("One", [] { return std::vector<Row>{Row::setting("t")}; });
  menu.open();
  auto list_width = [&](ImVec2 d) {
    draw_frame(menu, 0.0, d);
    const ImGuiWindow* w = drawn_window("##entries");
    return w ? w->Size.x : 0.0f;
  };
  CHECK(list_width(ImVec2(1280, 720)) == 210.0f);
  const float tall = list_width(ImVec2(720, 1280));
  CHECK(tall < 210.0f && tall > 150.0f);
  const ImGuiWindow* whole = drawn_window("Settings###ports_menu");
  CHECK(whole && whole->Size.x <= 720.0f && whole->Pos.y >= 0.0f);
  const float before = list_width(ImVec2(1000, 1000)), after = list_width(ImVec2(1000, 1002));
  CHECK(before - after >= 0.0f && before - after < 3.0f);   // no jump when a window is resized through a square
}

// The font for a window and the player's text size, with every step baked and with the fewer ones hosts baked before.
static void test_text_sizes() {
  std::vector<std::unique_ptr<ImFont>> made;
  const auto bake = [&](std::initializer_list<float> sizes) {
    std::vector<ImFont*> fonts;
    for (const float size : sizes) {
      made.push_back(std::make_unique<ImFont>());
      made.back()->LegacySize = size;
      fonts.push_back(made.back().get());
    }
    return fonts;
  };
  const std::vector<ImFont*> now = bake({12, 13, 14, 15, 16, 18, 19, 20, 22, 23, 25, 27, 30, 33, 37, 40, 45, 50, 62, 76}),
                             before = bake({15, 18, 22, 27, 33, 40, 50, 62, 76}), shorter = bake({15, 18, 22, 27, 33, 40, 50});
  const auto px = [](const std::vector<ImFont*>& fonts, float height, TextSize size) {
    const ImFont* f = pick_font(fonts.data(), (int)fonts.size(), ImVec2(height * 2.0f, height), size);
    return f ? (int)f->LegacySize : 0;
  };
  struct { float height; int tiny, small, normal, normal_before, large; } const table[] = {
      {720, 12, 13, 15, 15, 22},  {800, 12, 14, 16, 15, 22}, {900, 13, 15, 18, 18, 27},
      {1080, 16, 19, 23, 22, 33}, {1440, 20, 25, 30, 27, 40}, {2160, 30, 37, 45, 40, 62}};
  for (const auto& t : table) {
    CHECK(px(now, t.height, TextSize::Tiny) == t.tiny && px(now, t.height, TextSize::Small) == t.small);
    CHECK(px(now, t.height, TextSize::Normal) == t.normal && px(before, t.height, TextSize::Normal) == t.normal_before);
    CHECK(px(now, t.height, TextSize::Large) == t.large && px(before, t.height, TextSize::Large) == t.large);
  }
  // Four different sizes in every window. With the fewer fonts of before Small and Tiny may be the same as the next, never larger;
  // nor are they when a host has made its normal text very small.
  int mixed = 0;
  Theme low;
  low.text_px = 9.0f;
  const std::vector<ImFont*> lowest = bake({7, 8, 9, 11, 13, 15, 18});
  for (int height = 200; height <= 4400; ++height) {
    const float h = float(height);
    const int tiny = px(now, h, TextSize::Tiny), small = px(now, h, TextSize::Small), normal = px(now, h, TextSize::Normal);
    mixed += tiny < 12 || small * 10 > normal * 9 || tiny * 10 > normal * 8 || tiny >= small || small >= normal || normal >= px(now, h, TextSize::Large);
    mixed += px(before, h, TextSize::Tiny) > px(before, h, TextSize::Small) || px(before, h, TextSize::Small) > px(before, h, TextSize::Normal);
    const auto low_px = [&](TextSize size) { return pick_font(lowest.data(), (int)lowest.size(), ImVec2(h * 2.0f, h), size, low)->LegacySize; };
    mixed += low_px(TextSize::Tiny) > low_px(TextSize::Small) || low_px(TextSize::Small) > low_px(TextSize::Normal);
  }
  CHECK(mixed == 0);
  // Large as it always was, at every height: 18 pixels at 720 lines, then up among the fonts a host baked
  const auto old_rule = [](const std::vector<ImFont*>& fonts, float height, int up) {
    const float scale = layout_scale(height);
    size_t at = 0;
    while (at + 1 < fonts.size() && fonts[at + 1]->LegacySize <= 18.0f * scale + 0.5f) ++at;
    for (; up > 0 && at + 1 < fonts.size() && fonts[at + 1]->LegacySize <= 30.0f * scale * 0.92f; --up) ++at;
    return (int)fonts[at]->LegacySize;
  };
  int wrong = 0;
  for (int height = 200; height <= 4400; ++height) {
    const float h = float(height);
    for (const auto* fonts : {&now, &before, &shorter}) {
      const auto& old = fonts == &shorter ? shorter : before;
      const int normal = px(*fonts, h, TextSize::Normal), large = px(*fonts, h, TextSize::Large);
      wrong += large != old_rule(old, h, 1);
      wrong += normal < 15 || normal > old_rule(old, h, 0) || float(normal) > 15.0f * layout_scale(h) + 0.5f;
    }
  }
  CHECK(wrong == 0);
  // The normal text as it was before there were sizes for Small and Tiny, in every window: those are never taken for it.
  const std::vector<ImFont*> without = bake({15, 16, 18, 22, 23, 27, 30, 33, 40, 45, 50, 62, 76});
  int moved = 0;
  for (int height = 200; height <= 4400; ++height) {
    const float h = float(height), want = 15.0f * layout_scale(h) + 0.5f;
    int was = 15;
    for (const ImFont* f : without)
      if (f->LegacySize <= want) was = (int)f->LegacySize;
    moved += px(now, h, TextSize::Normal) != was || px(without, h, TextSize::Normal) != was;
    moved += pick_font(now.data(), (int)now.size(), h)->LegacySize != float(was);
  }
  CHECK(moved == 0);
  // (a host's own fonts: still the largest that fits)
  const std::vector<ImFont*> others = bake({14, 20, 28});
  CHECK(px(others, 960, TextSize::Normal) == 20 && px(others, 720, TextSize::Normal) == 14 && px(others, 720, TextSize::Tiny) == 14);
  // a window on end goes by its shorter side; a host with one font, or none
  const std::vector<ImFont*> one = bake({20});
  CHECK(pick_font(now.data(), (int)now.size(), ImVec2(1080, 1920), TextSize::Large)->LegacySize == 33.0f);
  CHECK(pick_font(now.data(), (int)now.size(), ImVec2(1080, 1920), TextSize::Tiny)->LegacySize == 16.0f);
  for (const TextSize size : {TextSize::Tiny, TextSize::Small, TextSize::Normal, TextSize::Large}) {
    CHECK(pick_font(one.data(), 1, ImVec2(1280, 720), size) == one[0]);
    CHECK(pick_font(nullptr, 0, ImVec2(1280, 720), size) == nullptr);
  }
}

static ImRect notice_box(int slot);
static bool about(float a, float b);

// With small text the rows get lower and the notices smaller; the window, its left list and the notice's place stay. Normal and Large
// have the rows of a host that says nothing, and with 1 in the theme so have all.
static void test_rows_of_small_text() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  struct Seen { ImVec2 window, list, notice; float row, gap, notice_y; };
  const auto look = [&](const Theme& theme, std::optional<TextSize> size, ImVec2 display) {
    Menu menu(m, nullptr, Hooks(), theme);
    menu.add_category("One", [] { return std::vector<Row>{Row::setting("t"), Row::setting("c")}; });
    menu.notice_keep(NoticeAt::BottomLeft, "H", "H");
    menu.open();
    ImGuiIO& io = ImGui::GetIO();
    for (int i = 0; i < 2; ++i) {
      io.DisplaySize = display;
      io.DeltaTime = 1.0f / 60.0f;
      Frame f;
      f.display = display;
      f.time = i;
      if (size) f.text_size = *size;
      ImGui::NewFrame();
      menu.draw(f);
      ImGui::Render();
    }
    const ImGuiWindow *const whole = ImGui::FindWindowByName("Settings###ports_menu"), *const list = drawn_window("##entries");
    CHECK(whole && list);
    const ImRect box = notice_box(0);
    return Seen{whole ? whole->Size : ImVec2(), list ? list->Size : ImVec2(), box.GetSize(), menu.theme().row_height,
                menu.theme().item_spacing.y, display.y - box.Max.y};
  };
  const auto same = [](const Seen& a, const Seen& b) {
    return a.window.x == b.window.x && a.window.y == b.window.y && a.list.x == b.list.x && a.list.y == b.list.y && a.notice.y == b.notice.y &&
           a.row == b.row && a.gap == b.gap && a.notice_y == b.notice_y;
  };
  Theme flat;
  flat.small_rows = flat.tiny_rows = 1.0f;
  for (const ImVec2 display : {ImVec2(1280, 800), ImVec2(1920, 1080), ImVec2(3440, 1440), ImVec2(3840, 2160)}) {
    const Seen plain = look(Theme(), std::nullopt, display);
    CHECK(plain.row == 30.0f && plain.gap == 6.0f);
    CHECK(same(look(Theme(), TextSize::Normal, display), plain) && same(look(Theme(), TextSize::Large, display), plain));
    CHECK(same(look(flat, TextSize::Small, display), plain) && same(look(flat, TextSize::Tiny, display), plain));
    const Seen small = look(Theme(), TextSize::Small, display), tiny = look(Theme(), TextSize::Tiny, display);
    CHECK(about(small.row, 27.0f) && about(small.gap, 5.4f) && about(tiny.row, 24.0f) && about(tiny.gap, 4.8f));
    for (const Seen* s : {&small, &tiny}) {
      CHECK(s->window.x == plain.window.x && s->window.y == plain.window.y && s->list.x == plain.list.x);
      CHECK(std::fabs(s->notice_y - plain.notice_y) <= 1.0f);
    }
    CHECK(small.notice.y < plain.notice.y && tiny.notice.y < small.notice.y);   // (its width: tests/font_tests.cpp)
    CHECK(small.notice.x <= plain.notice.x && look(Theme(), TextSize::Normal, display).notice.x == plain.notice.x);
  }
}

static void test_notice_places() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Hooks h;
  std::vector<std::string> shown;
  Menu* self = nullptr;
  h.notice_shown = [&](const std::string& title, const std::string& body) {
    shown.push_back(title + "/" + body);
    if (title == "1") self->notice("5");   // from inside the hook
  };
  Menu menu(m, nullptr, h);
  self = &menu;
  CHECK(menu.notice_at == NoticeAt::TopCentre);
  for (const char* n : {"1", "2", "3", "4"}) menu.notice(n, "b", Icon(), 1.0f);
  CHECK(shown.empty());                      // not before it is drawn
  draw_frame(menu, 10.0);
  CHECK((shown == std::vector<std::string>{"1/b", "2/b", "3/b"}));
  draw_frame(menu, 10.1);
  draw_frame(menu, 10.2);
  CHECK(shown.size() == 3);                  // once each, the fourth waits
  auto at = [&](NoticeAt place) {
    menu.notice_at = place;
    draw_frame(menu, 10.3);
    draw_frame(menu, 10.3);
  };
  auto win = [&](int i) { return drawn_window(("##pmenu_notice" + std::to_string(i)).c_str()); };
  auto left = [&](int i) { return win(i)->Pos.x; };
  auto right = [&](int i) { return win(i)->Pos.x + win(i)->Size.x; };
  auto top = [&](int i) { return win(i)->Pos.y; };
  auto bottom = [&](int i) { return win(i)->Pos.y + win(i)->Size.y; };
  at(NoticeAt::TopCentre);
  CHECK(win(0) && win(1) && win(2) && !win(3));
  CHECK(top(0) == 12.0f && left(0) == 390.0f && top(1) == bottom(0) + 8.0f && top(2) == bottom(1) + 8.0f);
  at(NoticeAt::TopLeft);
  CHECK(top(0) == 12.0f && left(0) == 12.0f && top(1) > top(0));
  at(NoticeAt::TopRight);
  CHECK(top(0) == 12.0f && right(0) == 1268.0f && top(1) > top(0));
  at(NoticeAt::BottomRight);
  CHECK(bottom(0) == 708.0f && right(0) == 1268.0f && bottom(1) == top(0) - 8.0f && bottom(2) == top(1) - 8.0f);
  at(NoticeAt::BottomLeft);
  CHECK(bottom(0) == 708.0f && left(2) == 12.0f && bottom(1) == top(0) - 8.0f);
  draw_frame(menu, 11.5);                    // the first three are over
  draw_frame(menu, 11.6);
  CHECK((shown == std::vector<std::string>{"1/b", "2/b", "3/b", "4/b", "5/"}));
}

// A notice's picture comes and goes with its box and its text: read from what is handed to the renderer.
static void test_notice_picture_fades() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Menu menu(m, nullptr, Hooks());
  Icon icon;
  icon.texture = (ImTextureID)0x1234;   // drawn by nobody here
  menu.notice("Title", "Body", icon, 2.0f);
  draw_frame(menu, 10.0);   // its first moment
  draw_frame(menu, 10.0);
  // the alpha of the picture's corners (-1: not there, or not all the same), and of the box: the first thing in the window
  auto alphas = [&](double time) {
    draw_frame(menu, time);
    std::pair<int, int> found(-1, -1);
    const ImGuiWindow* w = drawn_window("##pmenu_notice0");
    if (!w) return found;
    const ImDrawList& dl = *w->DrawList;
    for (const ImDrawCmd& cmd : dl.CmdBuffer) {
      if (cmd.TexRef._TexID != icon.texture || cmd.ElemCount == 0) continue;
      for (unsigned i = 0; i < cmd.ElemCount; ++i) {
        const int a = int(dl.VtxBuffer[int(cmd.VtxOffset) + dl.IdxBuffer[int(cmd.IdxOffset + i)]].col >> IM_COL32_A_SHIFT);
        if (i > 0 && a != found.first) return std::make_pair(-1, -1);
        found.first = a;
      }
    }
    if (dl.VtxBuffer.Size > 0) found.second = int(dl.VtxBuffer[dl.IdxBuffer[0]].col >> IM_COL32_A_SHIFT);
    return found;
  };
  auto near_to = [](int a, float want) { return std::fabs(float(a) - 255.0f * want) <= 1.5f; };
  const float box = menu.theme().window_bg.w;
  for (const auto& [time, want] : {std::pair<double, float>{10.05, 0.2f}, {10.125, 0.5f}, {11.0, 1.0f}, {11.8, 0.5f}, {11.9, 0.25f}}) {
    const auto a = alphas(time);
    CHECK(near_to(a.first, want) && near_to(a.second, want * box));
  }
}

// The text of a notice and its picture share one middle, whichever is the higher; the box is as high as that one needs.
static void test_notice_text_level() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Icon icon;
  icon.texture = (ImTextureID)0x1234;   // drawn by nobody here
  struct Seen {
    float box_y = 0, box_h = 0, picture = 0, picture_h = 0, text_top = 0, text = 0, text_h = 0;   // picture, text: the middles
  };
  ImVec2 display(1280, 720);
  // every line is of H's, so that the letters' own edges tell where the lines are
  auto look = [&](const char* body, const Icon& picture, float size) {
    Menu menu(m, nullptr, Hooks());
    menu.notice_at = NoticeAt::BottomRight;
    menu.notice("HHH", body, picture, 4.0f);
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = display;
    io.DeltaTime = 1.0f / 60.0f;
    ImFontGlyph h;
    for (const double time : {10.0, 10.0, 11.0, 11.0}) {   // (the box finds its size in the first ones)
      ImGui::NewFrame();
      ImGui::PushFont(nullptr, size);
      Frame f;
      f.time = time;
      f.display = display;
      menu.draw(f);
      h =*ImGui::GetFontBaked()->FindGlyph('H');
      const float k = size / ImGui::GetFontBaked()->Size;
      h.Y0 *= k;
      h.Y1 *= k;
      ImGui::PopFont();
      ImGui::Render();
    }
    Seen seen;
    const ImGuiWindow* w = drawn_window("##pmenu_notice0");
    CHECK(w != nullptr);
    if (!w) return seen;
    seen.box_y = w->Pos.y;
    seen.box_h = w->Size.y;
    const ImDrawList& dl = *w->DrawList;
    float p0 = 1e9f, p1 = -1e9f, t0 = 1e9f, t1 = -1e9f;
    const ImVec2 white = ImGui::GetIO().Fonts->TexUvWhitePixel;
    for (const ImDrawCmd& cmd : dl.CmdBuffer)
      for (unsigned i = 0; i < cmd.ElemCount; ++i) {
        const ImDrawVert& v = dl.VtxBuffer[int(cmd.VtxOffset) + dl.IdxBuffer[int(cmd.IdxOffset + i)]];
        if (cmd.TexRef._TexID == icon.texture) {
          p0 = std::min(p0, v.pos.y);
          p1 = std::max(p1, v.pos.y);
        } else if (v.pos.y > w->Pos.y + 4.0f && v.pos.y < w->Pos.y + w->Size.y - 4.0f && v.pos.x > w->Pos.x + 8.0f &&
                   v.pos.x < w->Pos.x + w->Size.x - 8.0f && (v.uv.x != white.x || v.uv.y != white.y)) {   // a letter
          t0 = std::min(t0, v.pos.y);
          t1 = std::max(t1, v.pos.y);
        }
      }
    CHECK(t1 > t0);
    t0 -= h.Y0;            // the first line's top, the last one's bottom
    t1 += size - h.Y1;
    seen.text_top = t0 - w->Pos.y;
    seen.text = (t0 + t1) * 0.5f;
    seen.text_h = t1 - t0;
    seen.picture = (p0 + p1) * 0.5f;
    seen.picture_h = p1 - p0;
    return seen;
  };
  // windows 720, 800 and 1080 lines high; in each the default size, the two larger ones of a player's choice, and the highest
  // that fits a row; texts lower and higher than the picture, the last one broken into lines by the menu
  int higher = 0;
  for (const float height : {720.0f, 800.0f, 1080.0f})
    for (const float at_720 : {15.0f, 18.0f, 20.0f, 22.0f, 27.0f})
      for (const char* body : {"", "HHH", "H\nH\nH", "HHHH HHHH HHHH HHHH HHHH HHHH HHHH HHHH HHHH HHHH HHHH HHHH HHHH HHHH HHHH HHHH HHHH HHHH"}) {
        display.y = height;
        const float scale = layout_scale(display), size = std::floor(at_720 * scale);
        const float icon_h = 56.0f * scale, pad = Theme().window_padding.y * 0.8f * scale;
        const Seen s = look(body, icon, size);
        CHECK(std::fabs(s.picture_h - icon_h) < 0.01f);
        CHECK(std::fabs(s.text - s.picture) <= 0.55f);   // half a pixel: both sit on whole ones
        CHECK(std::fabs(s.box_h - (std::max(icon_h, s.text_h) + 2.0f * pad)) < 2.5f);   // the higher of the two (ImGui rounds down three times)
        CHECK(std::fabs(s.box_y + s.box_h - (height - 12.0f * scale)) <= 1.0f);
        const float above = std::min(s.text_top, s.picture - 0.5f * s.picture_h - s.box_y);
        const float below = s.box_h - std::max(s.text_top + s.text_h, s.picture + 0.5f * s.picture_h - s.box_y);
        CHECK(std::fabs(above - below) <= 1.5f);
        const Seen bare = look(body, Icon(), size);   // without a picture: from the top, as ever
        CHECK(std::fabs(bare.text_top - pad) <= 1.0f && std::fabs(bare.box_h - (bare.text_h + 2.0f * pad)) < 2.0f);
        if (s.text_h > icon_h) {
          ++higher;
          CHECK(s.text_top == bare.text_top);   // the picture moves, not the text
          if (s.text_h == bare.text_h) CHECK(s.box_h == bare.box_h);   // (the same number of lines) and the box grows for it no more
        }
      }
  CHECK(higher >= 24);
}

// What a notice's box is drawn with, read from what is handed to the renderer: the colours (without their alpha) of its
// letters and of its plain areas and lines, and where the letters are, from the box's own top left corner.
struct NoticeInk {
  ImVec2 box = ImVec2(0, 0);
  std::vector<uint32_t> letters, areas;
  float left = 1e9f, right = -1e9f, top = 1e9f, bottom = -1e9f;
  static uint32_t rgb(const ImVec4& c) { return ImGui::ColorConvertFloat4ToU32(c) & 0x00FFFFFFu; }
  static bool has(const std::vector<uint32_t>& in, const ImVec4& c) { return std::count(in.begin(), in.end(), rgb(c)) != 0; }
};
static NoticeInk notice_ink(const char* window) {
  NoticeInk ink;
  const ImGuiWindow* w = drawn_window(window);
  CHECK(w != nullptr);
  if (!w) return ink;
  ink.box = w->Size;
  const ImVec2 white = ImGui::GetIO().Fonts->TexUvWhitePixel;
  const ImDrawList& dl = *w->DrawList;
  for (const ImDrawCmd& cmd : dl.CmdBuffer)
    for (unsigned i = 0; i + 2 < cmd.ElemCount; i += 3) {
      const ImDrawVert* v[3];
      for (unsigned k = 0; k < 3; ++k) v[k] = &dl.VtxBuffer[int(cmd.VtxOffset) + dl.IdxBuffer[int(cmd.IdxOffset + i + k)]];
      // (a line's ends come from the atlas too, but as strips far narrower than a letter)
      const bool letter = std::max({v[0]->uv.y, v[1]->uv.y, v[2]->uv.y}) - std::min({v[0]->uv.y, v[1]->uv.y, v[2]->uv.y}) > 0.0f &&
                          v[0]->uv.x != white.x && v[0]->pos.x > w->Pos.x + 4.0f && v[0]->pos.y > w->Pos.y + 4.0f &&
                          v[0]->pos.x < w->Pos.x + w->Size.x - 4.0f && v[0]->pos.y < w->Pos.y + w->Size.y - 4.0f;
      (letter ? ink.letters : ink.areas).push_back(v[0]->col & 0x00FFFFFFu);
      if (!letter) continue;
      for (const ImDrawVert* p : v) {
        ink.left = std::min(ink.left, p->pos.x - w->Pos.x);
        ink.right = std::max(ink.right, p->pos.x - w->Pos.x);
        ink.top = std::min(ink.top, p->pos.y - w->Pos.y);
        ink.bottom = std::max(ink.bottom, p->pos.y - w->Pos.y);
      }
    }
  return ink;
}

// Notices have the menu's look: its background, its blue for the outline and the heading, its text colour for the rest.
static void test_notice_look() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  const auto same = [](const ImVec4& a, const ImVec4& b) { return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w; };
  CHECK(same(Theme().notice_border, Theme().accent) && same(Theme().notice_title, Theme().accent));
  const auto look = [&](const char* title, const char* body, const Theme& theme) {
    Menu menu(m, nullptr, Hooks(), theme);
    menu.notice(title, body, Icon(), 4.0f);
    for (const double time : {10.0, 10.0, 11.0, 11.0}) draw_frame(menu, time);
    return notice_ink("##pmenu_notice0");
  };
  Theme theme;
  const NoticeInk both = look("HHH", "HHH", theme);
  CHECK(NoticeInk::has(both.letters, theme.notice_title) && NoticeInk::has(both.letters, theme.text));
  CHECK(NoticeInk::has(both.areas, theme.notice_border) && NoticeInk::has(both.areas, theme.window_bg));
  CHECK(!NoticeInk::has(both.letters, theme.marker) && !NoticeInk::has(both.areas, theme.marker));
  // a heading alone; a body alone, which is one clean line as high as that: no blank line over it
  const NoticeInk heading = look("HHH", "", theme), body = look("", "HHH", theme);
  CHECK(NoticeInk::has(heading.letters, theme.notice_title) && !NoticeInk::has(heading.letters, theme.text));
  CHECK(NoticeInk::has(body.letters, theme.text) && !NoticeInk::has(body.letters, theme.notice_title));
  CHECK(body.box.y == heading.box.y && body.top == heading.top && body.bottom == heading.bottom && body.box.y < both.box.y);
  CHECK(std::fabs(body.top - (body.box.y - body.bottom)) <= 3.0f);   // as much room over the letters as under them
  // a host's own two colours
  theme.notice_border = ImVec4(1.0f, 0.0f, 1.0f, 1.0f);
  theme.notice_title = ImVec4(0.0f, 1.0f, 0.0f, 1.0f);
  const NoticeInk own = look("HHH", "HHH", theme);
  CHECK(NoticeInk::has(own.letters, theme.notice_title) && NoticeInk::has(own.areas, theme.notice_border));
  // a heading too close to the background is moved until it can be read
  theme.notice_title = theme.window_bg;
  const NoticeInk lost = look("HHH", "", theme);
  CHECK(!lost.letters.empty() && !NoticeInk::has(lost.letters, theme.window_bg));
}

// The box a notice is in, by the number of its window; and how bright it is drawn (0 to 1; -1: it is not there).
static ImRect notice_box(int slot) {
  const ImGuiWindow* w = drawn_window(("##pmenu_notice" + std::to_string(slot)).c_str());
  return w ? w->Rect() : ImRect();
}
static float notice_alpha(int slot, const Menu& menu) {
  const ImGuiWindow* w = drawn_window(("##pmenu_notice" + std::to_string(slot)).c_str());
  if (!w || w->Hidden || w->DrawList->VtxBuffer.Size == 0) return -1.0f;
  const ImDrawList& dl = *w->DrawList;
  return float(dl.VtxBuffer[dl.IdxBuffer[0]].col >> IM_COL32_A_SHIFT) / 255.0f / menu.theme().window_bg.w;
}
static bool about(float a, float b) { return std::fabs(a - b) < 0.02f; }

// A notice that stays: from its handle to its end.
static void test_notice_stays() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Hooks h;
  std::vector<std::string> shown, log;
  int paused = 0;
  h.set_paused = [&](bool) { ++paused; };
  h.log = [&](const std::string& line) { log.push_back(line); };
  h.notice_shown = [&](const std::string& title, const std::string& body) { shown.push_back(title + "/" + body); };
  auto menu = std::make_unique<Menu>(m, nullptr, h);
  const int count = menu->notice_keep(NoticeAt::BottomLeft, "", "9 of 10");
  CHECK(count != 0 && menu->wants_draw() && !menu->owns_input());
  CHECK(shown.empty() && log.back() == "notice: 9 of 10 (stays)");
  draw_frame(*menu, 10.0);
  CHECK((shown == std::vector<std::string>{"/9 of 10"}));
  draw_frame(*menu, 10.125);
  CHECK(about(notice_alpha(0, *menu), 0.5f));   // comes as a timed one does
  draw_frame(*menu, 11.0);
  const ImRect nine = notice_box(0);
  CHECK(nine.Min.x == 12.0f && nine.Max.y == 708.0f && nine.GetWidth() < 200.0f);   // bottom left; as wide as its text
  // other words, also every frame: no fade, no hook, no line in the log; the box grows at once and does not shrink again
  const size_t lines = log.size();
  CHECK(menu->notice_text(count, "", "10000 of 10000"));
  draw_frame(*menu, 11.1);
  const ImRect wide = notice_box(0);
  CHECK(wide.GetWidth() > nine.GetWidth() && about(notice_alpha(0, *menu), 1.0f));
  for (int i = 0; i < 5; ++i) {
    CHECK(menu->notice_text(count, "", "1"));
    draw_frame(*menu, 12.0 + i);
    CHECK(notice_box(0).GetWidth() == wide.GetWidth() && notice_box(0).Min.x == wide.Min.x);
  }
  CHECK(log.size() == lines && shown.size() == 1);
  // it does not go by itself, and opening and closing the menu is nothing to it
  menu->open();
  draw_frame(*menu, 5000.0);
  menu->close();
  draw_frame(*menu, 5001.0);
  CHECK(menu->wants_draw() && about(notice_alpha(0, *menu), 1.0f));
  CHECK(paused == 2);   // the menu's own two
  // dropped: it fades, then nothing is left to draw; its handle is gone from the call on
  menu->notice_drop(count);
  CHECK(log.back() == "notice: 1 (taken down)");
  CHECK(menu->wants_draw() && !menu->notice_text(count, "", "again"));
  draw_frame(*menu, 5002.0);
  CHECK(about(notice_alpha(0, *menu), 1.0f));   // from now on, however long ago the last picture was
  menu->notice_drop(count);                      // twice: nothing
  draw_frame(*menu, 5002.2);
  CHECK(about(notice_alpha(0, *menu), 0.5f) && menu->wants_draw());
  draw_frame(*menu, 5002.5);
  CHECK(!menu->wants_draw());
  // handles nobody has
  const size_t before = log.size();
  for (const int none : {0, -1, count, 12345}) {
    menu->notice_drop(none);
    CHECK(!menu->notice_text(none, "a", "b"));
  }
  CHECK(log.size() == before && !menu->wants_draw());
  // dropped before anybody saw it: it was never there
  menu->notice_drop(menu->notice_keep(NoticeAt::BottomLeft, "", "gone"));
  CHECK(!menu->wants_draw());
  // dropped half way in: it goes from as bright as it is
  const int brief = menu->notice_keep(NoticeAt::BottomLeft, "", "brief");
  draw_frame(*menu, 6000.0);
  draw_frame(*menu, 6000.125);
  menu->notice_drop(brief);
  draw_frame(*menu, 6000.13);
  CHECK(about(notice_alpha(0, *menu), 0.5f));
  draw_frame(*menu, 6000.33);
  CHECK(about(notice_alpha(0, *menu), 0.25f));
  // a new one at once: another handle; it stands beside the old one, and is at the edge once that is gone
  const int next = menu->notice_keep(NoticeAt::BottomLeft, "", "next");
  CHECK(next != brief && next != 0);
  draw_frame(*menu, 6000.4);
  CHECK(notice_box(1).GetHeight() > 0.0f && notice_box(1).Max.y == notice_box(0).Min.y - 8.0f);
  draw_frame(*menu, 6001.0);
  CHECK(notice_box(1).Max.y == 708.0f && !drawn_window("##pmenu_notice0"));
  CHECK((shown == std::vector<std::string>{"/9 of 10", "/brief", "/next"}));
  // gone with the menu while it is up
  menu.reset();
  ImGui::NewFrame();
  ImGui::Render();
}

// Each place has a row of its own: the ones that stay first, whenever they came, then the timed ones, three at a time.
static void test_notice_own_places() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Hooks h;
  std::vector<std::string> shown;
  h.notice_shown = [&](const std::string& title, const std::string& body) { shown.push_back(title + body); };
  Menu menu(m, nullptr, h);
  menu.notice_at = NoticeAt::BottomRight;
  // the windows are numbered in the order the notices are shown in
  for (const char* n : {"a0", "a1", "a2", "a3"}) menu.notice(n, "text", Icon(), 5.0f);   // the fourth waits
  menu.notice_in(NoticeAt::BottomCentre, "", "b3", Icon(), 5.0f);
  menu.notice_in(NoticeAt::TopCentre, "", "c4", Icon(), 5.0f);
  menu.notice_keep(NoticeAt::BottomLeft, "", "d5");
  menu.notice_keep(NoticeAt::BottomRight, "d6", "with a heading");
  menu.notice_keep(NoticeAt::BottomRight, "", "d7\ntwo lines");
  menu.notice_keep(NoticeAt::BottomCentre, "", "d8");
  for (int i = 0; i < 6; ++i) menu.notice_keep(NoticeAt::TopLeft, "", "e");   // no end to those that stay
  draw_frame(menu, 10.0);
  draw_frame(menu, 11.0);
  CHECK(shown.size() == 15 && std::count(shown.begin(), shown.end(), "a3text") == 0);
  std::vector<ImRect> at;
  for (int i = 0; i < 15; ++i) at.push_back(notice_box(i));
  const auto middle = [](const ImRect& r) { return std::fabs(r.GetCenter().x - 640.0f) <= 1.0f; };
  // bottom right: d6 at the edge, d7 on it, then the timed a0, a1, a2
  CHECK(at[6].Max.y == 708.0f && at[6].Max.x == 1268.0f && at[7].Max.y == at[6].Min.y - 8.0f && at[7].Max.x == 1268.0f);
  CHECK(at[0].Max.y == at[7].Min.y - 8.0f && at[1].Max.y == at[0].Min.y - 8.0f && at[2].Max.y == at[1].Min.y - 8.0f);
  // the bottom's middle: the one that stays, and over it the timed one, which came first; the top's middle, bottom left, top left
  CHECK(at[8].Max.y == 708.0f && middle(at[8]) && at[3].Max.y == at[8].Min.y - 8.0f && middle(at[3]));
  CHECK(at[4].Min.y == 12.0f && middle(at[4]));
  CHECK(at[5].Min.x == 12.0f && at[5].Max.y == 708.0f);
  CHECK(at[9].Min.x == 12.0f && at[9].Min.y == 12.0f && at[14].Min.y > at[13].Max.y);
  for (size_t i = 0; i < at.size(); ++i)
    for (size_t k = 0; k < i; ++k) CHECK(at[i].GetArea() > 0.0f && !at[i].Overlaps(at[k]));
  // notice_at moves the ones without a place of their own, and only them; it may be the bottom's middle too
  menu.notice_at = NoticeAt::BottomCentre;
  draw_frame(menu, 11.5);
  CHECK(middle(notice_box(0)) && middle(notice_box(3)) && notice_box(6).Max.x == 1268.0f && notice_box(8).Max.y == 708.0f);
  for (int i = 0; i < 15; ++i)
    for (int k = 0; k < i; ++k) CHECK(!notice_box(i).Overlaps(notice_box(k)));
  // (a box at the bottom's middle that reaches as far as the one bottom right goes over it)
  CHECK(notice_box(0).Max.x > notice_box(6).Min.x && notice_box(0).Max.y <= notice_box(6).Min.y - 8.0f);
  // the timed ones go by themselves, the waiting one gets its turn, the others stay
  draw_frame(menu, 15.5);
  draw_frame(menu, 15.6);
  CHECK(shown.size() == 16 && shown.back() == "a3text");
  draw_frame(menu, 21.0);
  CHECK(notice_box(6).Max.y == 708.0f && notice_box(8).Max.y == 708.0f && !drawn_window("##pmenu_notice3"));
}

// Other words in a timed notice: its time starts again, without a new fade.
static void test_notice_text_again() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Hooks h;
  int shown = 0;
  h.notice_shown = [&](const std::string&, const std::string&) { ++shown; };
  Menu menu(m, nullptr, h);
  const int line = menu.notice_in(NoticeAt::BottomCentre, "", "one", Icon(), 2.0f);
  CHECK(line != 0 && menu.notice_text(line, "", "not shown yet"));
  draw_frame(menu, 10.0);
  draw_frame(menu, 11.0);
  CHECK(menu.notice_text(line, "", "two\nlines"));
  draw_frame(menu, 11.0);
  CHECK(about(notice_alpha(0, menu), 1.0f));
  draw_frame(menu, 12.5);                       // past its first two seconds
  CHECK(about(notice_alpha(0, menu), 1.0f));
  draw_frame(menu, 12.8);                       // half way out: it comes back from there
  CHECK(about(notice_alpha(0, menu), 0.5f));
  CHECK(menu.notice_text(line, "", "two\nlines"));   // the same words count as well
  draw_frame(menu, 12.8);
  CHECK(about(notice_alpha(0, menu), 0.5f));
  draw_frame(menu, 12.9);
  CHECK(about(notice_alpha(0, menu), 0.9f));
  draw_frame(menu, 14.3);
  CHECK(about(notice_alpha(0, menu), 1.0f) && shown == 1);
  draw_frame(menu, 14.9);
  CHECK(!menu.wants_draw() && !menu.notice_text(line, "", "too late") && !menu.wants_draw());
  // a timed one can be dropped too
  const int other = menu.notice("Heading", "text");
  draw_frame(menu, 20.0);
  draw_frame(menu, 21.0);
  menu.notice_drop(other);
  CHECK(!menu.notice_text(other, "a", "b"));
  draw_frame(menu, 21.0);
  draw_frame(menu, 21.2);
  CHECK(about(notice_alpha(0, menu), 0.5f));
  draw_frame(menu, 21.5);
  CHECK(!menu.wants_draw());
}

// Whether one is still there, asked without a change to its time; and the log hears once that a timed one is over.
static void test_notice_up() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Hooks h;
  std::vector<std::string> log;
  Menu* self = nullptr;
  h.log = [&](const std::string& line) {
    log.push_back(line);
    if (line == "notice: two lines (its time is over)")   // a host may send others from here
      for (int i = 0; i < 20; ++i) self->notice_keep(NoticeAt::TopLeft, "", "from the log");
  };
  Menu menu(m, nullptr, h);
  self = &menu;
  const auto said = [&](const char* what) { return std::count_if(log.begin(), log.end(), [&](const std::string& l) { return l.find(what) != std::string::npos; }); };
  const int timed = menu.notice_in(NoticeAt::BottomCentre, "", "one", Icon(), 2.0f), stays = menu.notice_keep(NoticeAt::BottomLeft, "", "stays");
  CHECK(menu.notice_up(timed) && menu.notice_up(stays) && !menu.notice_up(0) && !menu.notice_up(-1) && !menu.notice_up(12345));
  draw_frame(menu, 10.0);
  for (double time = 10.1; time < 11.95; time += 0.1) {
    draw_frame(menu, time);
    CHECK(menu.notice_up(timed));
  }
  CHECK(said("time is over") == 0);
  draw_frame(menu, 12.0);   // at its time, however often it was asked
  CHECK(!menu.notice_up(timed) && menu.notice_up(stays) && log.back() == "notice: one (its time is over)");
  draw_frame(menu, 13.0);
  CHECK(said("time is over") == 1);
  // other words many times over: one line at the end, with the last of them
  const int words = menu.notice_in(NoticeAt::BottomCentre, "", "0", Icon(), 1.0f);
  const size_t before = log.size();
  for (int i = 0; i < 50; ++i) {
    menu.notice_text(words, "", i < 49 ? std::to_string(i) : "two\nlines");
    draw_frame(menu, 20.0 + 0.1 * i);
  }
  CHECK(menu.notice_up(words) && log.size() == before);
  draw_frame(menu, 26.0);
  CHECK(!menu.notice_up(words) && log[before] == "notice: two lines (its time is over)" && said("time is over") == 2);
  // dropped: gone from the call on, and the log has its own line for that
  menu.notice_drop(stays);
  CHECK(!menu.notice_up(stays));
  const int dropped = menu.notice("Heading", "text");
  draw_frame(menu, 27.0);
  menu.notice_drop(dropped);
  for (const double time : {27.1, 28.0, 40.0}) draw_frame(menu, time);
  CHECK(!menu.notice_up(dropped) && said("time is over") == 2 && said("Heading (taken down)") == 1);
  // one that waits for its turn is there
  int waiting = 0;
  for (int i = 0; i < 4; ++i) waiting = menu.notice_in(NoticeAt::TopRight, "", "in turn", Icon(), 1.0f);
  draw_frame(menu, 50.0);
  draw_frame(menu, 51.5);
  CHECK(menu.notice_up(waiting) && said("in turn (its time is over)") == 3);
  draw_frame(menu, 51.6);   // its turn
  draw_frame(menu, 52.7);
  CHECK(!menu.notice_up(waiting) && said("in turn (its time is over)") == 4);
}

// Other words before every picture, from the first one on: it comes up all the same, and goes at its time after the last ones.
static void test_notice_text_every_picture() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  for (const double step : {1.0 / 60.0, 0.1, 0.3}) {   // also where a picture takes longer than the fade
    Menu menu(m, nullptr, Hooks());
    const int line = menu.notice("", "0", Icon(), 2.0f);
    double time = 10.0;
    float before = 0.0f;
    for (int i = 0; time < 15.0; ++i, time += step) {
      CHECK(menu.notice_text(line, "", std::to_string(i)));
      draw_frame(menu, time);
      const float now = std::max(notice_alpha(0, menu), 0.0f);
      CHECK(now >= before - 0.01f);   // never darker again
      if (time > 10.5) CHECK(about(now, 1.0f));
      before = now;
    }
    const double last = time - step;
    draw_frame(menu, last + 1.5);
    CHECK(about(notice_alpha(0, menu), 1.0f));
    draw_frame(menu, last + 1.8);
    CHECK(about(notice_alpha(0, menu), 0.5f));
    draw_frame(menu, last + 2.01);
    CHECK(!menu.wants_draw());
  }
}

// Calls as they were before notices had places: braces for the icon are no icon, and the notice is at notice_at.
static void test_notice_old_calls() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  for (int call = 0; call < 5; ++call) {
    Menu menu(m, nullptr, Hooks());
    menu.notice_at = NoticeAt::BottomRight;
    if (call == 0) menu.notice("a", "b", {});
    if (call == 1) menu.notice("a", "b", {}, 3.0f);
    if (call == 2) menu.notice("a", {}, {}, 3.0f);
    if (call == 3) menu.notice({}, "b");
    if (call == 4) menu.notice({}, "b", {}, 3.0f);
    draw_frame(menu, 10.0);
    draw_frame(menu, 11.0);
    CHECK(notice_box(0).Max.x == 1268.0f && notice_box(0).Max.y == 708.0f);
    CHECK(NoticeInk::has(notice_ink("##pmenu_notice0").letters, call < 3 ? menu.theme().notice_title : menu.theme().text));
    CHECK(notice_ink("##pmenu_notice0").left < 24.0f);   // no picture before the text
  }
}

// The host's clock goes back: nothing hides or hangs until it is where it was.
static void test_notice_clock_goes_back() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Menu menu(m, nullptr, Hooks());
  const int stays = menu.notice_keep(NoticeAt::BottomLeft, "", "stays");
  menu.notice_in(NoticeAt::TopLeft, "", "timed", Icon(), 2.0f);
  draw_frame(menu, 1000.0);
  draw_frame(menu, 1001.0);
  draw_frame(menu, 0.0);
  CHECK(about(notice_alpha(0, menu), 1.0f) && about(notice_alpha(1, menu), 1.0f));
  draw_frame(menu, 1.0);
  CHECK(about(notice_alpha(0, menu), 1.0f));
  draw_frame(menu, 2.1);   // the timed one had its time again
  CHECK(notice_alpha(1, menu) < 0.0f);
  menu.notice_drop(stays);
  draw_frame(menu, 500.0);
  draw_frame(menu, 500.2);
  CHECK(about(notice_alpha(0, menu), 0.5f));
  draw_frame(menu, 3.0);   // in the middle of the fade: on from there
  CHECK(about(notice_alpha(0, menu), 0.5f));
  draw_frame(menu, 3.5);
  CHECK(!menu.wants_draw());
}

// A log hook that raises a notice itself: each call answers with its own handle, and drops its own.
static void test_notice_from_the_log() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Hooks h;
  Menu* self = nullptr;
  bool more = true;
  h.log = [&](const std::string& line) {
    if (!more || line.find("mine") == std::string::npos) return;
    more = false;
    for (int i = 0; i < 40; ++i) self->notice("", "from the log");   // enough for the list to move in memory
    more = true;
  };
  Menu menu(m, nullptr, h);
  self = &menu;
  const int mine = menu.notice_keep(NoticeAt::BottomLeft, "", "mine");
  draw_frame(menu, 10.0);
  draw_frame(menu, 11.0);
  CHECK(notice_box(0).Min.x == 12.0f && notice_box(0).Max.y == 708.0f);
  CHECK(menu.notice_text(mine, "", "still mine"));
  menu.notice_drop(mine);
  CHECK(!menu.notice_text(mine, "", "gone"));
  draw_frame(menu, 11.1);
  draw_frame(menu, 11.6);
  CHECK(notice_alpha(0, menu) < 0.0f && notice_alpha(1, menu) > 0.0f);   // that one went, the others did not
  const int unseen = menu.notice_keep(NoticeAt::BottomLeft, "", "mine, never drawn");
  menu.notice_drop(unseen);
  CHECK(!menu.notice_text(unseen, "", "gone"));
}

// The size of the box: the fixed width with a heading, the text's own without one, up to that width; line breaks and long words.
static void test_notice_sizes() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  // the very first thing the menu is asked for, and it is never opened: nothing a notice needs waits for that
  const auto look = [&](const char* title, const std::string& body, ImVec2 display) {
    Menu menu(m, nullptr, Hooks());
    menu.notice_in(NoticeAt::TopCentre, title, body, Icon(), 10.0f);
    draw_frame(menu, 0.0, display);
    draw_frame(menu, 1.0, display);
    CHECK(!menu.is_open() && !menu.owns_input() && about(notice_alpha(0, menu), 1.0f));
    CHECK(std::fabs(notice_box(0).GetCenter().x - display.x * 0.5f) <= 1.0f);
    return notice_ink("##pmenu_notice0");
  };
  const std::string path = "C:\\" + std::string(500, 'H') + ".ogg", words = [] {
    std::string s;
    for (int i = 0; i < 100; ++i) s += "HHHH ";
    return s;
  }();
  for (const ImVec2 display : {ImVec2(1280, 720), ImVec2(1920, 1080), ImVec2(3840, 2160), ImVec2(400, 720)}) {
    const float s = layout_scale(display), pad = 16.0f * s, full = std::floor(std::min(500.0f * s, display.x - 24.0f * s));
    const float line = ImGui::GetStyle().FontSizeBase;   // draw_frame gives no font of its own
    CHECK(look("H", "", display).box.x == full && look("H", "H", display).box.x == full);
    const NoticeInk one = look("", "HHHH", display), two = look("", "HHHHHH\nHHHH", display), three = look("", "HH\n\nHHHH", display);
    CHECK(one.box.x < two.box.x && two.box.x < full);
    CHECK(std::fabs(one.left - pad) <= 2.5f);
    CHECK(std::fabs((one.box.x - one.right) - pad) <= 2.5f && std::fabs((two.box.x - two.right) - pad) <= 2.5f);
    CHECK(std::fabs(two.box.y - one.box.y - line) <= 1.0f && std::fabs(three.box.y - one.box.y - 2.0f * line) <= 1.0f);
    // a heading with a line break has its two lines, and the gap to the text grows with the window
    const NoticeInk tall = look("H\nH", "H", display), low = look("H", "H", display), bare = look("H", "", display);
    CHECK(std::fabs(tall.box.y - low.box.y - line) <= 1.0f && tall.bottom <= tall.box.y - 8.0f * s);
    CHECK(std::fabs(low.box.y - bare.box.y - line - std::floor(4.0f * s)) <= 1.0f);
    // too long for a line: more lines, and every letter inside the box; also when there is no space to break it at
    for (const std::string& text : {words, path, "The song could not be read: " + path}) {
      const NoticeInk ink = look("", text, display);
      CHECK(ink.box.x <= full && ink.box.x > full * 0.8f && ink.box.y >= one.box.y + line - 1.0f);
      CHECK(ink.left >= pad - 1.5f && ink.right <= ink.box.x - pad + 1.5f && ink.bottom <= ink.box.y - 8.0f * s);
    }
  }
}

// The status line by the buttons and the hint line under them, read back from the letters that are drawn: nothing past the
// window's edge, the end of a long sentence still there, and a clear gap before the footer text.
static void test_foot_fits() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  struct Line {
    std::string text;   // without its spaces: they are not drawn
    float left = 1e9f, right = -1e9f;
  };
  const std::string name = std::string(116, 'N') + ".mp3";   // a file name of 120 letters
  const std::string full = "Achoose|Bback|LB/RBpage|F4,Start+BackorL3+R3closes", footer = "v10.20.30";
  int whole = 0, shortened = 0, kept = 0, cut = 0;
  for (const ImVec2 display : {ImVec2(1280, 720), ImVec2(1280, 800), ImVec2(1920, 1080), ImVec2(720, 1280)})
    for (const float at_720 : {15.0f, 18.0f, 20.0f, 22.0f, 27.0f})
      for (const bool clears : {false, true})
        for (const std::string& status : {std::string("Installed."), "Import: " + name + ", from the next start.", name}) {
          const float scale = layout_scale(display), size = std::floor(at_720 * scale);
          Menu menu(m, nullptr, Hooks());
          menu.footer_text = footer;
          menu.add_category("One", [&] { return std::vector<Row>{Row::setting(clears ? "k" : "t")}; });
          menu.open();
          menu.nav(Nav::Right);
          ImGuiIO& io = ImGui::GetIO();
          io.DisplaySize = display;
          io.DeltaTime = 1.0f / 60.0f;
          Line good, hint, version;
          for (int frame = 0; frame < 2; ++frame) {
            menu.status(status, false);
            ImGui::NewFrame();
            ImGui::PushFont(nullptr, size);
            Frame f;
            f.display = display;
            menu.draw(f);
            if (frame == 1) {   // the letters, by the place of their pictures in the font's texture
              const ImGuiWindow* w = nullptr;
              for (const ImGuiWindow* each : ImGui::GetCurrentContext()->Windows)
                if (std::strcmp(each->Name, "Settings###ports_menu") == 0) w = each;
              CHECK(w != nullptr);
              if (!w) return;
              const float edge = w->Pos.x + w->Size.x - w->WindowPadding.x, footer_w = ImGui::CalcTextSize(footer.c_str()).x;
              ImFontBaked* baked = ImGui::GetFontBaked();
              for (const ImDrawVert& v : w->DrawList->VtxBuffer) {
                const bool is_good = v.col == ImGui::GetColorU32(menu.theme().good);
                if (!is_good && v.col != ImGui::GetColorU32(menu.theme().dim)) continue;
                for (int c = '!'; c <= '~'; ++c) {
                  const ImFontGlyph* g = baked->FindGlyph((ImWchar)c);
                  if (v.uv.x != g->U0 || v.uv.y != g->V0) continue;
                  Line& line = is_good ? good : v.pos.x >= edge - footer_w - 1.0f && (hint.text.empty() || v.pos.x > hint.right + 20.0f * scale) ? version : hint;
                  line.text += char(c);
                  line.left = std::min(line.left, v.pos.x);
                  line.right = std::max(line.right, v.pos.x + (g->X1 - g->X0) * size / baked->Size);
                  break;
                }
              }
              CHECK(good.right <= edge + 1.0f && hint.right <= edge + 1.0f && version.right <= edge + 1.0f);
            }
            ImGui::PopFont();
            ImGui::Render();
          }
          // the status line
          std::string want;
          for (const char c : status)
            if (c != ' ') want += c;
          if (good.text == want) {
            ++kept;
          } else {
            ++cut;
            const size_t dots = good.text.find("...");
            CHECK(status.size() > 100 && dots != std::string::npos && dots >= 3);
            const std::string tail = dots == std::string::npos ? std::string() : good.text.substr(dots + 3);
            CHECK(want.compare(0, dots, good.text, 0, dots) == 0);
            CHECK(tail.size() < want.size() && want.compare(want.size() - tail.size(), tail.size(), tail) == 0);
            CHECK(tail.size() >= (display.y > display.x ? 6u : 13u));   // "the next start."
          }
          // the hints and the version
          CHECK(hint.text.compare(0, 12, "AchooseBback") == 0);
          CHECK((hint.text.find("Xclear") != std::string::npos) == clears);
          std::string all;
          for (const char c : full) {
            if (c == '|') continue;
            all += c;
            if (all == "AchooseBback" && clears) all += "Xclear";
          }
          if (hint.text == all) ++whole;
          else ++shortened;
          CHECK(version.text == footer || display.y > display.x);
          if (!version.text.empty()) CHECK(version.left - hint.right >= 20.0f * scale);
        }
  CHECK(whole > 0 && shortened > 0 && kept > 0 && cut > 0);
}

// One press of a mouse button.
static void click_at(Menu& menu, float x, float y, int button = 0, ImVec2 display = ImVec2(1280, 720)) {
  ImGuiIO& io = ImGui::GetIO();
  io.AddMousePosEvent(x, y);
  draw_frame(menu, 0.0, display);
  draw_frame(menu, 0.0, display);
  io.AddMouseButtonEvent(button, true);
  draw_frame(menu, 0.0, display);
  io.AddMouseButtonEvent(button, false);
  draw_frame(menu, 0.0, display);
  draw_frame(menu, 0.0, display);
}

// The list of a Choice row's values: by the pad and the keys, by the mouse, and that nothing changes before one is taken.
static void test_choice_list() {
  std::map<std::string, std::string> file;
  std::vector<std::string> applied;
  Model m;
  m.add({"t", "Toggle", "", Kind::Toggle, "false", {}, 0, 0, 1, "", When::Now, "s", "t", nullptr});
  m.add({"c", "Choice", "", Kind::Choice, "b", {{"a", "A"}, {"b", "B"}, {"c", "C"}, {"d", "D"}}, 0, 0, 1, "", When::Now, "s", "c",
         [&](const std::string& v) { applied.push_back(v); }});
  m.add({"one", "Single", "", Kind::Choice, "x", {{"x", "X"}}, 0, 0, 1, "", When::Now, "s", "one", nullptr});
  m.add({"n", "Slider", "", Kind::Slider, "50", {}, 0, 100, 5, "", When::Now, "s", "n", nullptr});
  std::vector<Choice> many;
  for (int i = 1; i <= 60; ++i) many.push_back({std::to_string(i), "Number " + std::to_string(i)});
  m.add({"many", "Many", "", Kind::Choice, "40", many, 0, 0, 1, "", When::Now, "s", "many", nullptr});
  int writes = 0;
  CallbackStore store(nullptr, [&](const std::vector<Change>& items, std::string*) {
    ++writes;
    for (const Change& i : items) file[i.key] = i.value;
    return true;
  });
  Menu menu(m, &store, Hooks());
  bool enabled = true;
  menu.add_category("One", [&] {
    std::vector<Row> rows{Row::setting("t"), Row::setting("c"), Row::setting("one"), Row::setting("n"), Row::setting("many")};
    rows[1].enabled = [&] { return enabled; };
    return rows;
  });
  menu.add_category("Two", [] { return std::vector<Row>{Row::setting("t")}; });
  auto at = [&](const char* where) { return menu.focus_description() == where; };
  ImGui::GetIO().AddMousePosEvent(-100.0f, -100.0f);

  // the pad and the keys as they arrive
  RawInput in;
  in.pads[0].connected = true;
  std::vector<ImGuiKey> down;
  in.key_down = [&](ImGuiKey k) { return std::find(down.begin(), down.end(), k) != down.end(); };
  auto step = [&](int frames) {
    for (int i = 0; i < frames; ++i) {
      menu.update_input(in, 1.0f / 60.0f);
      draw_frame(menu);
    }
  };
  auto press = [&](bool Pad::*button) {
    in.pads[0].*button = true;
    step(2);
    in.pads[0].*button = false;
    step(2);
  };
  auto key = [&](ImGuiKey k) {
    down = {k};
    step(2);
    down.clear();
    step(2);
  };
  menu.open();
  step(1);
  press(&Pad::a);
  press(&Pad::down);
  CHECK(at("pane:One/c"));
  in.pads[0].a = true;   // held: the list opens and nothing is taken
  step(90);
  CHECK(at("pane:One/c/list") && m.get("c") == "b" && drawn_window("##choices") != nullptr);
  in.pads[0].a = false;
  step(2);
  press(&Pad::down);
  press(&Pad::left);     // these two do not go past the list
  press(&Pad::right);
  CHECK(at("pane:One/c/list") && m.get("c") == "b" && applied.empty() && !m.unsaved());
  press(&Pad::a);
  CHECK(at("pane:One/c") && m.get("c") == "c" && applied == std::vector<std::string>{"c"} && drawn_window("##choices") == nullptr);
  CHECK(writes == 0 && m.unsaved());
  press(&Pad::a);        // B: as it was, and the menu still open on the row
  press(&Pad::down);
  press(&Pad::b);
  CHECK(at("pane:One/c") && m.get("c") == "c" && menu.is_open());
  key(ImGuiKey_Enter);
  in.pads[0].up = true;  // a held direction goes on to the end and stays there
  step(120);
  in.pads[0].up = false;
  step(2);
  key(ImGuiKey_Escape);
  CHECK(at("pane:One/c") && m.get("c") == "c" && menu.is_open());
  key(ImGuiKey_Enter);
  key(ImGuiKey_DownArrow);
  key(ImGuiKey_DownArrow);
  key(ImGuiKey_DownArrow);
  CHECK(at("pane:One/c/list"));   // never on to the next row or the buttons
  key(ImGuiKey_Enter);
  CHECK(m.get("c") == "d" && applied.size() == 2);
  key(ImGuiKey_Enter);   // the one in force taken again: nothing happens
  key(ImGuiKey_Enter);
  CHECK(at("pane:One/c") && applied.size() == 2);
  press(&Pad::left);     // stepping is as it was
  CHECK(m.get("c") == "c");
  press(&Pad::right);
  press(&Pad::right);
  CHECK(m.get("c") == "d" && applied.size() == 4);
  press(&Pad::down);     // one value: nothing to open
  press(&Pad::a);
  CHECK(at("pane:One/one"));
  press(&Pad::up);

  // whatever takes the player elsewhere closes it, and takes nothing
  const auto open_c = [&] {
    menu.open_at("One");
    menu.nav(Nav::Up);
    menu.nav(Nav::Up);
    menu.nav(Nav::Up);
    menu.nav(Nav::Up);
    menu.nav(Nav::Down);
    menu.nav(Nav::Accept);
    menu.nav(Nav::Up);
    CHECK(at("pane:One/c/list"));
  };
  open_c();
  press(&Pad::rb);
  CHECK(at("pane:Two/t"));
  press(&Pad::lb);
  CHECK(at("pane:One/c"));
  open_c();
  key(shortcut().key);
  CHECK(!menu.is_open() && writes == 1 && file["c"] == "d");
  menu.open();
  menu.nav(Nav::Right);
  CHECK(at("pane:One/c"));
  open_c();
  menu.open_at("Two");
  menu.open_at("One");
  CHECK(at("pane:One/c"));
  open_c();
  enabled = false;
  step(2);
  CHECK(drawn_window("##choices") == nullptr && menu.focus_description().find("/list") == std::string::npos);
  enabled = true;
  CHECK(m.get("c") == "d" && applied.size() == 4);

  // the mouse: a click on the value opens it, one on a choice takes it, one beside it only closes it
  menu.close();
  menu.open();
  step(2);
  const ImGuiWindow* rows = drawn_window("##rows");
  CHECK(rows != nullptr);
  if (!rows) return;
  const float value_x = rows->Pos.x + rows->Size.x - 100.0f, label_x = rows->Pos.x + 40.0f;
  auto row_y = [&](int i) { return drawn_window("##rows")->Pos.y + 15.0f + 42.0f * float(i); };
  auto choice_y = [&](int i) { return drawn_window("##choices")->Pos.y + 4.0f + 15.0f + 32.0f * float(i); };
  click_at(menu, value_x, row_y(1));
  CHECK(at("pane:One/c/list"));
  click_at(menu, value_x, choice_y(0));
  CHECK(at("pane:One/c") && m.get("c") == "a" && applied.size() == 5);
  click_at(menu, value_x, row_y(1));
  click_at(menu, label_x, row_y(0));       // on a switch: only the list hears of it
  CHECK(at("pane:One/c") && m.get("t") == "false");
  click_at(menu, value_x, row_y(1));
  ImGuiIO& io = ImGui::GetIO();            // pressed on the slider and dragged along it: the same
  io.AddMousePosEvent(label_x, row_y(3));
  draw_frame(menu);
  io.AddMouseButtonEvent(0, true);
  draw_frame(menu);
  io.AddMousePosEvent(value_x + 60.0f, row_y(3));
  draw_frame(menu);
  draw_frame(menu);
  io.AddMouseButtonEvent(0, false);
  draw_frame(menu);
  CHECK(m.get("n") == "50" && at("pane:One/c"));
  click_at(menu, value_x, row_y(1));
  step(30);                                // (longer than a double click)
  click_at(menu, value_x, row_y(1));       // on its own row again
  CHECK(at("pane:One/c") && m.get("c") == "a");
  click_at(menu, value_x, row_y(1));
  click_at(menu, value_x, choice_y(2), 1);   // the right button
  CHECK(at("pane:One/c") && m.get("c") == "a" && menu.is_open());
  click_at(menu, value_x, row_y(1));
  key(ImGuiKey_Escape);                    // opened by the mouse, closed by a key: the list, not the menu
  CHECK(at("pane:One/c") && menu.is_open());
  click_at(menu, value_x, row_y(1), 1);    // the right button steps through nothing
  CHECK(m.get("c") == "a" && applied.size() == 5);

  // a long one, in windows of every shape: inside the page, whole rows, the value in force in view, and it scrolls
  for (const ImVec2 display : {ImVec2(1280, 720), ImVec2(1280, 800), ImVec2(1920, 1080), ImVec2(720, 1280), ImVec2(640, 360)}) {
    m.set("many", "40");
    menu.open_at("Two");
    menu.open_at("One");
    for (int i = 0; i < 5; ++i) menu.nav(Nav::Down);
    if (menu.zone() == Menu::Zone::Buttons) menu.nav(Nav::Up);
    CHECK(at("pane:One/many"));
    for (int i = 0; i < 3; ++i) draw_frame(menu, 0.0, display);
    menu.nav(Nav::Accept);
    const float scale = layout_scale(display), row_h = std::floor(30.0f * scale), pitch = row_h + std::floor(2.0f * scale);
    auto shows = [&](int i) {
      for (int k = 0; k < 3; ++k) draw_frame(menu, 0.0, display);
      const ImGuiWindow* w = drawn_window("##choices");
      const ImGuiWindow* pane = nullptr;
      for (const ImGuiWindow* each = w; each; each = each->ParentWindow) pane = std::strstr(each->Name, "##pane") ? each : pane;
      CHECK(w && pane);
      if (!w || !pane) return false;
      while (pane->ParentWindow && std::strstr(pane->ParentWindow->Name, "##pane")) pane = pane->ParentWindow;
      CHECK(w->Pos.x >= pane->Pos.x - 1.0f && w->Pos.x + w->Size.x <= pane->Pos.x + pane->Size.x + 1.0f);
      CHECK(w->Pos.y >= pane->Pos.y - 1.0f && w->Pos.y + w->Size.y <= pane->Pos.y + pane->Size.y + 1.0f);
      const float top = w->DC.CursorStartPos.y + pitch * float(i);   // (as it is scrolled)
      return top >= w->Pos.y - 1.0f && top + row_h <= w->Pos.y + w->Size.y + 1.0f;
    };
    CHECK(shows(39));
    for (int i = 0; i < 30; ++i) menu.nav(Nav::Up);
    CHECK(shows(9));
    for (int i = 0; i < 60; ++i) menu.nav(Nav::Down);
    CHECK(shows(59));
    menu.nav(Nav::Accept);
    CHECK(m.get("many") == "60");
  }
  menu.close();
}

// An open list in a window of any size: on the screen, inside the page.
static void test_choice_list_small_windows() {
  Model m;
  std::vector<Choice> many;
  for (int i = 1; i <= 25; ++i) many.push_back({std::to_string(i), "Number " + std::to_string(i)});
  const std::string help = "A help of a few lines, for the room it takes from the rows: in a small window next to nothing is left for them.";
  for (const char* id : {"a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "l"})
    m.add({id, id, help, Kind::Choice, "13", many, 0, 0, 1, "", When::NextStart, "", "", nullptr});
  ImGui::GetIO().AddMousePosEvent(-100.0f, -100.0f);
  auto draw = [&](Menu& menu, ImVec2 display, float text) {
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = display;
    io.DeltaTime = 1.0f / 60.0f;
    Frame f;
    f.display = display;
    ImGui::NewFrame();
    ImGui::PushFont(nullptr, text);
    menu.draw(f);
    ImGui::PopFont();
    ImGui::Render();
  };
  for (const float text : {13.0f, 15.0f, 18.0f, 27.0f})
    for (const ImVec2 display : {ImVec2(1280, 720), ImVec2(640, 360), ImVec2(480, 270), ImVec2(320, 240), ImVec2(240, 320), ImVec2(320, 200)}) {
      Menu menu(m, nullptr, Hooks());
      menu.add_category("One", [] {
        std::vector<Row> rows;
        for (const char* id : {"a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "l"}) rows.push_back(Row::setting(id));
        return rows;
      });
      menu.open();
      menu.nav(Nav::Right);
      for (int row = 0; row < 12; ++row) {
        for (int k = 0; k < 3; ++k) draw(menu, display, text);
        menu.nav(Nav::Accept);
        for (const int moves : {0, 12, -24}) {   // on the value in force, at the end, at the beginning
          for (int k = 0; k < std::abs(moves); ++k) menu.nav(moves > 0 ? Nav::Down : Nav::Up);
          for (int k = 0; k < 4; ++k) draw(menu, display, text);
          const ImGuiWindow* list = drawn_window("##choices");
          CHECK(list != nullptr);
          if (!list) return;
          const ImGuiWindow* pane = list->ParentWindow;
          CHECK(list->Pos.y >= std::max(pane->Pos.y, 0.0f) - 0.5f && list->Pos.y + list->Size.y <= std::min(pane->Pos.y + pane->Size.y, display.y) + 0.5f);
          CHECK(list->Pos.x >= std::max(pane->Pos.x, 0.0f) - 0.5f && list->Pos.x + list->Size.x <= std::min(pane->Pos.x + pane->Size.x, display.x) + 0.5f);
          const float at = list->DC.CursorStartPos.y + 32.0f * float(12 + (moves > 0 ? 12 : moves < 0 ? -12 : 0));
          CHECK(at + 15.0f >= list->Pos.y && at + 15.0f <= list->Pos.y + list->Size.y);   // the line the cursor is on can be seen
        }
        menu.nav(Nav::Back);
        menu.nav(Nav::Down);
      }
    }
}

// Nothing of the page shows through an open list: with other words in the help under it, the same picture.
static void test_choice_list_covers() {
  Model m;
  Setting& s = m.add({"c", "Choice", "", Kind::Choice, "a", {{"a", "A"}, {"b", "B"}, {"c", "C"}, {"d", "D"}, {"e", "E"}}, 0, 0, 1, "", When::Now, "", "", nullptr});
  Menu menu(m, nullptr, Hooks());
  menu.add_category("One", [] { return std::vector<Row>{Row::setting("c")}; });
  ImGui::GetIO().AddMousePosEvent(-100.0f, -100.0f);
  menu.open();
  menu.nav(Nav::Right);
  menu.nav(Nav::Accept);
  for (const ImVec2 display : {ImVec2(1280, 720), ImVec2(480, 270), ImVec2(480, 240), ImVec2(480, 220), ImVec2(480, 200)}) {
    std::vector<uint32_t> pictures[2];
    for (int i = 0; i < 2; ++i) {
      s.help.clear();
      for (int k = 0; k < 60; ++k) s.help += i ? "MMMM " : "iiii ";
      for (int k = 0; k < 4; ++k) draw_frame(menu, 0.0, display);
      testhost::Canvas c((int)display.x, (int)display.y);
      c.render(ImGui::GetDrawData());
      pictures[i] = c.pixels();
    }
    const ImGuiWindow* list = drawn_window("##choices");
    CHECK(list != nullptr);
    if (!list) return;
    int other = 0;
    for (int y = (int)list->Pos.y + 4; y < int(list->Pos.y + list->Size.y) - 4; ++y)
      for (int x = (int)list->Pos.x + 4; x < int(list->Pos.x + list->Size.x) - 4; ++x) {
        const size_t at = size_t(y) * size_t(display.x) + size_t(x);
        other += pictures[0][at] != pictures[1][at];
      }
    CHECK(pictures[0] != pictures[1] && other == 0);
  }
}

// The choices change while the list is open: the cursor stays on its value, or the list closes; and a double click.
static void test_choice_list_changes() {
  Model m;
  Setting& s = m.add({"c", "Choice", "", Kind::Choice, "b", {{"a", "A"}, {"b", "B"}, {"c", "C"}, {"d", "D"}}, 0, 0, 1, "", When::Now, "", "", nullptr});
  const std::vector<Choice> four = s.choices;
  Menu menu(m, nullptr, Hooks());
  menu.add_category("One", [] { return std::vector<Row>{Row::setting("c")}; });
  auto at = [&](const char* where) { return menu.focus_description() == where; };
  ImGui::GetIO().AddMousePosEvent(-100.0f, -100.0f);
  auto open_on_c = [&] {
    s.choices = four;
    m.set("c", "b");
    menu.nav(Nav::Accept);
    menu.nav(Nav::Down);
    draw_frame(menu);
    CHECK(at("pane:One/c/list"));
  };
  menu.open();
  menu.nav(Nav::Right);
  for (const bool drawn : {false, true}) {   // the press may come before the next picture, or after it
    open_on_c();                             // the first one goes: still on C
    s.choices.erase(s.choices.begin());
    if (drawn) draw_frame(menu);
    menu.nav(Nav::Accept);
    CHECK(at("pane:One/c") && m.get("c") == "c");
    open_on_c();                             // C itself goes: nothing is taken, and the press opens no other list
    s.choices.erase(s.choices.begin() + 2);
    if (drawn) draw_frame(menu);
    CHECK(at("pane:One/c") == drawn);
    if (!drawn) menu.nav(Nav::Accept);
    CHECK(at("pane:One/c") && m.get("c") == "b");
    open_on_c();                             // only C is left: no list
    s.choices = {four[2]};
    if (drawn) draw_frame(menu);
    CHECK(at("pane:One/c") == drawn);
    if (!drawn) menu.nav(Nav::Accept);
    CHECK(at("pane:One/c") && m.get("c") == "b");
    draw_frame(menu);
    CHECK(drawn_window("##choices") == nullptr);
  }

  s.choices = four;
  draw_frame(menu);
  const ImGuiWindow* rows = drawn_window("##rows");
  CHECK(rows != nullptr);
  if (!rows) return;
  const float x = rows->Pos.x + rows->Size.x - 100.0f, y = rows->Pos.y + 15.0f;
  click_at(menu, x, y);                      // a double click, and a third one: it is open and stays open
  CHECK(at("pane:One/c/list"));
  click_at(menu, x, y);
  CHECK(at("pane:One/c/list"));
  click_at(menu, x, y);
  CHECK(at("pane:One/c/list") && m.get("c") == "b");
  for (int i = 0; i < 40; ++i) draw_frame(menu);
  click_at(menu, x, y);                      // later: a click beside it, as before
  CHECK(at("pane:One/c") && m.get("c") == "b");
  for (int i = 0; i < 40; ++i) draw_frame(menu);
  click_at(menu, x, y);                      // opened, and at once a choice: taken
  click_at(menu, x, drawn_window("##choices")->Pos.y + 4.0f + 15.0f + 96.0f);
  CHECK(at("pane:One/c") && m.get("c") == "d");
  ImGui::GetIO().AddMousePosEvent(-100.0f, -100.0f);
}

// The mouse's way back out of sub pages: "Back" in the head line, the right button, and the entry one is in.
static void test_mouse_way_back() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Menu menu(m, nullptr, Hooks());
  int left = 0, answered = 0;
  const auto third = [&] {
    auto page = std::make_unique<RowsPage>("Third", [] { return std::vector<Row>{Row::setting("c"), Row::setting("k")}; });
    page->left = [&] { ++left; };
    return page;
  };
  const auto second = [&] {
    return std::make_unique<RowsPage>("Second", [&] { return std::vector<Row>{Row::setting("t"), Row::open_page("Third", third)}; });
  };
  menu.add_category("One", [&] {
    return std::vector<Row>{Row::setting("n"), Row::open_page("Second", second), Row::open_page("Ask", [&] {
                              return std::make_unique<AskPage>("Sure?", "Text.", std::vector<AskButton>{{"No", nullptr}, {"Yes", [&] { ++answered; }}});
                            })};
  });
  menu.add_category("Two", [] { return std::vector<Row>{Row::setting("t")}; });
  auto at = [&](const char* where) { return menu.focus_description() == where; };
  menu.open();
  draw_frame(menu);
  draw_frame(menu);
  const ImGuiWindow* rows = drawn_window("##rows");
  const ImGuiWindow* entries = drawn_window("##entries");
  CHECK(rows && entries);
  if (!rows || !entries) return;
  const float x = rows->Pos.x + rows->Size.x - 100.0f, y0 = rows->Pos.y + 15.0f, back_x = rows->Pos.x + 20.0f, back_y = rows->Pos.y - 14.0f;
  const float entry_x = entries->Pos.x + 60.0f, entry_y = entries->Pos.y + 30.0f;
  auto title = [&] { return menu.current_page()->title(); };
  auto deep = [&] {   // by the mouse alone
    click_at(menu, x, y0 + 42.0f);
    CHECK(title() == "Second");
    click_at(menu, x, y0 + 42.0f);
    CHECK(title() == "Third");
  };
  click_at(menu, back_x, back_y);          // the first page has none
  click_at(menu, x, y0, 1);
  CHECK(title() == "One" && menu.is_open() && m.get("n") == "50");
  deep();
  CHECK(std::fabs(drawn_window("##rows")->Pos.y + 15.0f - y0) < 0.01f);   // the rows start where they do without it
  click_at(menu, back_x, back_y);
  CHECK(title() == "Second" && left == 1);
  click_at(menu, back_x, back_y);
  CHECK(title() == "One" && menu.is_open());
  deep();
  click_at(menu, x, y0);                   // an open list goes first
  CHECK(at("pane:Third/c/list"));
  click_at(menu, x, y0, 1);
  CHECK(title() == "Third" && !static_cast<RowsPage*>(menu.current_page())->list_open());
  click_at(menu, x, y0 + 42.0f);           // then a row that waits
  CHECK(menu.capturing());
  click_at(menu, x, y0, 1);
  CHECK(title() == "Third" && !menu.capturing());
  click_at(menu, x, y0, 1);
  CHECK(title() == "Second" && m.get("c") == "b");
  click_at(menu, x, y0, 1);
  click_at(menu, x, y0, 1);
  CHECK(title() == "One" && menu.is_open());
  deep();
  click_at(menu, entry_x, entry_y);        // the entry it is in: its first page
  CHECK(title() == "One" && at("list:One") && left == 3);
  deep();
  click_at(menu, 5.0f, 5.0f, 1);           // beside the menu: not for it
  CHECK(title() == "Third");
  menu.nav(Nav::Right);
  menu.nav(Nav::Back);                     // B as ever
  CHECK(title() == "Second");
  menu.nav(Nav::Back);
  click_at(menu, x, y0 + 84.0f);           // a page that asks has its own button; the right one is no answer
  CHECK(title() == "Sure?" && menu.current_page()->has_own_way_back());
  click_at(menu, back_x, back_y);
  CHECK(title() == "Sure?");
  click_at(menu, x, y0, 1);
  CHECK(title() == "One" && answered == 0);
  ImGui::GetIO().AddMousePosEvent(-100.0f, -100.0f);
}

// The words in a row's frame keep off its edges, however long they are; short ones are where they were, in the middle.
static void test_long_values_in_frames() {
  Model m;
  const std::string longest(165, 'H');
  m.add({"n", " ", "", Kind::Slider, "50", {}, 0, 100, 5, longest, When::Now, "", "", nullptr});
  m.add({"k", " ", "", Kind::KeyBind, longest, {}, 0, 0, 1, "", When::Now, "", "", nullptr});
  std::string value;
  int kind = 0;
  Menu menu(m, nullptr, Hooks());
  menu.add_category("One", [&] {
    Row open = Row::open_page(" ", [] { return nullptr; });
    open.value = [&] { return value; };
    const Row all[] = {Row::action(" ", value, [] {}), open, Row::progress(" ", [] { return 0.0f; }, [&] { return value; }),
                       Row::capturing(" ", [&] { return value; }, Capture()), Row::setting("n"), Row::setting("k")};
    return std::vector<Row>{all[kind]};
  });
  menu.open();
  ImGuiIO& io = ImGui::GetIO();
  io.AddMousePosEvent(-100.0f, -100.0f);
  for (const ImVec2 display : {ImVec2(1280, 720), ImVec2(1280, 800), ImVec2(1920, 1080)})
    for (const float at_720 : {15.0f, 18.0f, 20.0f, 22.0f, 27.0f})
      for (kind = 0; kind < 6; ++kind)
        for (const std::string& words : {longest, std::string("HH")}) {
          const float s = layout_scale(display), size = std::floor(at_720 * s);
          value = words;
          float left = 1e9f, right = -1e9f;
          for (int i = 0; i < 2; ++i) {
            io.DisplaySize = display;
            io.DeltaTime = 1.0f / 60.0f;
            Frame f;
            f.display = display;
            ImGui::NewFrame();
            ImGui::PushFont(nullptr, size);
            menu.draw(f);
            const ImFontGlyph* h = ImGui::GetFontBaked()->FindGlyph('H');
            const float k = size / ImGui::GetFontBaked()->Size;
            if (i == 1) {
              for (const ImDrawVert& v : drawn_window("##rows")->DrawList->VtxBuffer)
                if (v.uv.x == h->U0 && v.uv.y == h->V0) {
                  left = std::min(left, v.pos.x - h->X0 * k);
                  right = std::max(right, v.pos.x + (h->X1 - h->X0) * k);
                }
            }
            ImGui::PopFont();
            ImGui::Render();
          }
          const ImGuiWindow* rows = drawn_window("##rows");
          const float from = rows->Pos.x + menu.theme().label_width * s, to = rows->Pos.x + rows->Size.x - 8.0f * s;   // the frame
          CHECK(left < right && left >= from + 8.0f * s - 1.5f && right <= to - 8.0f * s + 0.5f);
          if (words.size() == 2 && (kind == 0 || kind == 2)) CHECK(std::fabs((left + right - from - to) * 0.5f) <= size * 0.2f);
        }
}

// Setting::waits: the star follows the host's answer, apply runs both ways.
static void test_waits() {
  std::string applied;
  bool gone = false;
  Model m;
  Setting s{"d", "Device", "", Kind::Toggle, "true"};
  s.apply = [&](const std::string& v) {
    applied += v + ";";
    gone |= v == "false";
  };
  s.waits = [&](const std::string& v) { return v == "true" && gone; };
  m.add(s);
  Setting plain{"p", "Plain", "", Kind::Toggle, "true"};
  m.add(plain);
  CHECK(!m.waits_for_restart("d") && !m.waits_for_restart("p"));
  m.begin_session();
  CHECK(m.step("d", 1) && applied == "false;" && !m.waits_for_restart("d"));
  CHECK(m.step("d", 1) && applied == "false;true;" && m.waits_for_restart("d"));
  gone = false;                                    // the device came back
  CHECK(!m.waits_for_restart("d"));
  // the line about the star keeps its place whether or not the row has the star
  Menu menu(m, nullptr, Hooks());
  menu.add_category("One", [] { return std::vector<Row>{Row::setting("d")}; });
  menu.open();
  draw_frame(menu);
  draw_frame(menu);
  const float height = drawn_window("##rows")->Size.y;
  gone = true;
  draw_frame(menu);
  CHECK(drawn_window("##rows")->Size.y == height);
}

static void test_settle() {
  std::string applied;
  Model m;
  Setting s{"c", "Choice", "", Kind::Choice, "b", {{"a", ""}, {"b", ""}, {"c", ""}, {"d", ""}}};
  s.apply = [&](const std::string& v) { applied += v; };
  s.settle = 0.5f;
  m.add(s);
  CHECK(m.set("c", "c") && m.get("c") == "c" && applied.empty());
  m.settle(0.4f);
  CHECK(m.set("c", "d"));                          // starts the time again
  m.settle(0.4f);
  CHECK(applied.empty());
  m.settle(0.2f);
  CHECK(applied == "d");
  m.settle(9.0f);
  CHECK(applied == "d");                           // once
  m.set("c", "a");
  m.set("c", "d");
  m.settle(9.0f);
  CHECK(applied == "d");                           // back at what is in force
  m.set("c", "a");
  CHECK(m.adopt("c", "c"));                        // changed outside meanwhile: that is in force now
  m.settle(9.0f);
  CHECK(applied == "d" && m.get("c") == "c");
  m.begin_session();
  m.set("c", "a");
  CHECK(m.undo() == 1 && applied == "d");          // never applied, so nothing to put back
  m.settle(9.0f);
  CHECK(applied == "d");
  m.set("c", "a");
  m.settle_now();
  CHECK(applied == "da");
  CHECK(m.undo() == 1 && applied == "dac");        // at once
  CHECK(m.reset_all() == 1 && applied == "dac");
  m.apply_all();
  CHECK(applied == "dacb");
  m.settle(9.0f);
  CHECK(applied == "dacb");
  // the menu counts the time, and does not wait when it closes
  Menu menu(m, nullptr, Hooks());
  menu.add_category("One", [] { return std::vector<Row>{Row::setting("c")}; });
  menu.open();
  RawInput in;
  menu.update_input(in, 0.1f);
  m.set("c", "c");
  menu.update_input(in, 0.4f);
  CHECK(applied == "dacb");
  menu.update_input(in, 0.4f);
  CHECK(applied == "dacbc");
  m.set("c", "d");
  menu.close();
  CHECK(applied == "dacbcd");
}

// Each on_show is followed by one on_leave, whatever the way out.
static void test_page_left() {
  struct Told final : Page {
    Told(std::string n, std::string* l) : name(std::move(n)), log(l) {}
    std::string title() const override { return name; }
    void on_show(Menu&) override { *log += "+" + name; }
    void on_leave(Menu& m) override {
      *log += "-" + name;
      Page::on_leave(m);
    }
    bool nav(Menu&, Nav) override { return false; }
    void draw(Menu&, const PaneContext&) override {}
    std::string name;
    std::string* log;
  };
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  std::string log;
  auto took = [&] {
    std::string l;
    l.swap(log);
    return l;
  };
  auto page = [&](const char* n) { return std::make_unique<Told>(n, &log); };
  Hooks hooks;
  hooks.closed = [&] { log += "."; };
  auto menu = std::make_unique<Menu>(m, nullptr, hooks);
  menu->add_page("A", page("A"));
  menu->add_page("B", page("B"));
  menu->add_action("Go", [] {});
  menu->open();
  CHECK(took() == "+A");
  menu->nav(Nav::Down);
  CHECK(took() == "-A+B");
  menu->nav(Nav::Down);                            // an action has no page
  CHECK(took() == "-B");
  menu->nav(Nav::Up);
  CHECK(took() == "+B");
  menu->push(page("S"));
  menu->push(page("T"));
  CHECK(took() == "-B+S-S+T");
  menu->pop();
  CHECK(took() == "-T+S");
  menu->open_at("B");                              // the sub page goes
  CHECK(took() == "-S+B");
  menu->push(page("S"));
  took();
  menu->nav(Nav::PrevEntry);
  CHECK(took() == "-S+A");
  menu->close();
  CHECK(took() == "-A.");
  menu->close();
  menu->open_at("B");
  menu->push(page("S"));
  menu->close();
  CHECK(took() == "+B-B+S-S.");
  menu->open();
  took();
  menu.reset();                                    // destroyed while open
  CHECK(took() == "-A");
  // the library's pages: the host's own function, which may still change a setting that is saved with the rest
  CallbackStore store(nullptr, [&](const std::vector<Change>& c, std::string*) {
    log += "saved " + c.front().value;
    return true;
  });
  Menu other(m, &store, Hooks());
  auto rows = std::make_unique<RowsPage>("R", [] { return std::vector<Row>{Row::setting("t")}; });
  rows->left = [&] { m.set("t", "true"); };
  other.add_page("R", std::move(rows));
  other.open();
  other.close();
  CHECK(took() == "saved true");
}

// Capture::b_is_answer: B ends nothing by itself, and is not Back when the pad shows it later than the device.
static void test_b_is_answer() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  int cancels = 0;
  Capture::Poll answer = Capture::Poll::Waiting;
  Capture c;
  c.poll = [&] { return answer; };
  c.cancel = [&] { ++cancels; };
  c.b_is_answer = true;
  Menu menu(m, nullptr, Hooks());
  menu.add_category("One", [&] { return std::vector<Row>{Row::capturing("Button", nullptr, c), Row::setting("t")}; });
  RawInput in;
  bool escape = false;
  in.pads[0].connected = true;
  in.key_down = [&](ImGuiKey k) { return escape && k == ImGuiKey_Escape; };
  auto step = [&](int n = 1) { while (n-- > 0) menu.update_input(in, 1.0f / 60.0f); };
  menu.open();
  step();
  menu.nav(Nav::Right);
  menu.nav(Nav::Accept);
  step(2);
  in.pads[0].b = true;
  step(3);
  CHECK(menu.capturing() && cancels == 0);
  answer = Capture::Poll::Done;
  step(30);                                        // held on: no Back either
  CHECK(!menu.capturing() && cancels == 0 && menu.focus_description() == "pane:One/Button");
  in.pads[0].b = false;
  step(3);
  for (int late : {0, 1}) {                        // the device answers first, the pad shows the button after it
    answer = Capture::Poll::Waiting;
    menu.nav(Nav::Accept);
    step(2);
    answer = Capture::Poll::Done;
    step(1 + late);
    in.pads[0].b = true;
    step(5);
    CHECK(!menu.capturing() && menu.focus_description() == "pane:One/Button");
    in.pads[0].b = false;
    step(3);
  }
  in.pads[0].b = true;                             // and is Back again afterwards
  step();
  CHECK(menu.focus_description() == "list:One");
  in.pads[0].b = false;
  step();
  menu.nav(Nav::Right);
  answer = Capture::Poll::Waiting;
  menu.nav(Nav::Accept);
  step(2);
  escape = true;
  step();
  CHECK(!menu.capturing() && cancels == 1);
  escape = false;
  step();
  c.b_is_answer = false;                           // the default
  menu.nav(Nav::Accept);
  step(2);
  in.pads[0].b = true;
  step();
  CHECK(!menu.capturing() && cancels == 2);
}

// A direction (or any other button) that is down from before the menu opened does nothing in it until it is let go.
static void test_held_before_open() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Menu menu(m, nullptr, Hooks());
  menu.add_category("One", [] { return std::vector<Row>{Row::setting("n"), Row::setting("c")}; });
  menu.add_category("Two", [] { return std::vector<Row>{Row::setting("t")}; });
  RawInput in;
  in.pads[0].connected = true;
  bool f4 = false;
  in.key_down = [&](ImGuiKey k) { return f4 && k == ImGuiKey_F4; };
  auto frames = [&](int n) {
    for (int i = 0; i < n; ++i) menu.update_input(in, 1.0f / 60.0f);
  };
  menu.open_at("One");                             // the page's cursor is on the slider, and it was left there
  frames(2);
  menu.close();
  frames(2);
  for (int way = 0; way < 4; ++way) {              // held for long; for a moment; from the opening frame on; opened by the host
    in.pads[0].right = way != 2;
    frames(way == 1 ? 3 : 60);
    in.pads[0].right = true;
    if (way == 3) {
      menu.open();
    } else {
      f4 = true;
      frames(3);
      f4 = false;
    }
    CHECK(menu.is_open());
    frames(180);
    CHECK(menu.focus_description() == "list:One" && m.get("n") == "50" && applied.empty());
    in.pads[0].right = false;
    frames(2);
    in.pads[0].right = true;                       // pressed again it works, and repeats
    frames(1);
    CHECK(menu.focus_description() == "pane:One/n");
    frames(60);
    CHECK(m.get_int("n") > 50);
    in.pads[0].right = false;
    m.set("n", "50");
    applied.clear();
    menu.close();
    frames(2);
  }
  in.pads[0].stick_y = 1.0f;                       // the stick and the other way
  frames(60);
  menu.open();
  frames(120);
  CHECK(menu.focus_description() == "list:One");
}

// A stick that rests past half way, or a lever left on a button, is held back by itself: every other source works.
static void test_stuck_sources() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Menu menu(m, nullptr, Hooks());
  for (const char* name : {"One", "Two", "Three", "Four"})
    menu.add_category(name, [] { return std::vector<Row>{Row::setting("t"), Row::setting("c")}; });
  RawInput in;
  in.pads[0].connected = in.pads[1].connected = true;
  ImGuiKey pressed = ImGuiKey_None;
  in.key_down = [&](ImGuiKey k) { return k == pressed; };
  auto frames = [&](int n) {
    for (int i = 0; i < n; ++i) menu.update_input(in, 1.0f / 60.0f);
  };
  auto tap = [&](ImGuiKey k) {
    pressed = k;
    frames(2);
    pressed = ImGuiKey_None;
    frames(2);
  };
  in.pads[0].stick_y = 0.7f;
  frames(30);
  menu.open();
  frames(120);
  CHECK(menu.focus_description() == "list:One");       // does nothing by itself
  in.pads[0].down = true;                              // the D-pad of the same pad
  frames(2);
  in.pads[0].down = false;
  frames(2);
  CHECK(menu.focus_description() == "list:Two");
  tap(ImGuiKey_DownArrow);
  CHECK(menu.focus_description() == "list:Three");
  in.pads[1].stick_y = 1.0f;                           // another pad's stick
  frames(2);
  in.pads[1].stick_y = 0.0f;
  frames(2);
  CHECK(menu.focus_description() == "list:Four");
  in.pads[0].stick_y = -1.0f;                          // the bad stick the other way
  frames(2);
  CHECK(menu.focus_description() == "list:Three");
  in.pads[0].stick_y = 0.7f;                           // it was away in between: down is a push again
  frames(2);
  CHECK(menu.focus_description() == "list:Four");
  menu.close();
  menu.open();
  frames(10);
  CHECK(menu.focus_description() == "list:Four");
  for (float push : {0.45f, 0.55f, 0.4f, 0.7f}) {      // trembling about the half way is not letting go
    in.pads[0].stick_y = push;
    frames(3);
  }
  CHECK(menu.focus_description() == "list:Four");
  // a stick that rests at 0.4: pushed all the way while the menu is closed, as in any drive, and back to its rest
  menu.close();
  in.pads[0].stick_y = 0.4f;
  frames(30);
  in.pads[0].stick_y = 1.0f;
  frames(30);
  in.pads[0].stick_y = 0.4f;
  frames(10);
  menu.open();
  frames(2);
  in.pads[0].stick_y = -1.0f;                          // up to the first one
  for (int i = 0; i < 3; ++i) {
    in.pads[0].stick_y = -1.0f;
    frames(2);
    in.pads[0].stick_y = 0.4f;
    frames(2);
  }
  CHECK(menu.focus_description() == "list:One");
  menu.close();
  in.pads[0].stick_y = 1.0f;                           // held back, then at its rest for a quarter of a second
  frames(30);
  menu.open();
  frames(2);
  in.pads[0].stick_y = 0.4f;
  frames(10);
  in.pads[0].stick_y = 1.0f;                           // too soon: still the push from before
  frames(2);
  CHECK(menu.focus_description() == "list:One");
  in.pads[0].stick_y = 0.4f;
  frames(17);
  CHECK(menu.focus_description() == "list:One");
  in.pads[0].stick_y = 1.0f;
  frames(2);
  CHECK(menu.focus_description() == "list:Two");
  in.pads[0].stick_y = 0.4f;
  frames(2);
  menu.nav(Nav::Down);
  menu.nav(Nav::Down);
  CHECK(menu.focus_description() == "list:Four");
  in.pads[0].stick_y = 0.0f;
  frames(2);
  // two sources at once are one press
  in.pads[0].up = true;
  pressed = ImGuiKey_UpArrow;
  frames(2);
  CHECK(menu.focus_description() == "list:Three");
  in.pads[0].up = false;
  frames(2);
  CHECK(menu.focus_description() == "list:Three");
  pressed = ImGuiKey_None;
  frames(2);
  menu.close();
  frames(2);
  // a lever left on B: the keyboard still goes back
  in.pads[1].b = true;
  menu.open();
  frames(10);
  CHECK(menu.is_open());
  tap(ImGuiKey_Enter);
  CHECK(menu.zone() == Menu::Zone::Pane);
  tap(ImGuiKey_Escape);
  CHECK(menu.is_open() && menu.zone() == Menu::Zone::List);
  in.pads[0].b = true;                                 // and so does the other pad's B
  frames(2);
  CHECK(!menu.is_open());
}

// Rows that wait, with a lever left on the button that is B.
static void test_capture_with_lever() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  int begins = 0, cancels = 0;
  Capture c;
  c.begin = [&] { ++begins; };
  c.poll = [] { return Capture::Poll::Waiting; };
  c.cancel = [&] { ++cancels; };
  Menu menu(m, nullptr, Hooks());
  menu.add_category("One", [&] { return std::vector<Row>{Row::capturing("Axis", nullptr, c), Row::setting("k")}; });
  RawInput in;
  in.pads[0].connected = in.pads[1].connected = true;
  in.pads[1].b = true;
  ImGuiKey pressed = ImGuiKey_None;
  in.key_down = [&](ImGuiKey k) { return k == pressed; };
  auto seconds = [&](float s) {
    for (int i = 0; i < int(s * 60.0f + 0.5f); ++i) menu.update_input(in, 1.0f / 60.0f);
  };
  seconds(0.5f);
  menu.open_at("One");
  seconds(0.1f);
  menu.nav(Nav::Accept);                               // the axis row
  seconds(5.0f);
  CHECK(menu.capturing() && begins == 1 && cancels == 0);
  in.pads[0].b = true;                                 // B of a pad is still a cancel
  seconds(0.1f);
  CHECK(!menu.capturing() && cancels == 1);
  in.pads[0].b = false;
  seconds(0.1f);
  menu.nav(Nav::Accept);
  seconds(2.0f);
  in.pads[1].b = false;                                // the lever moves away, and back
  seconds(0.1f);
  CHECK(menu.capturing());
  in.pads[1].b = true;
  seconds(0.1f);
  CHECK(!menu.capturing() && cancels == 2);
  menu.nav(Nav::Down);                                 // the key row
  menu.nav(Nav::Accept);
  CHECK(menu.capturing_key());
  seconds(1.2f);
  pressed = ImGuiKey_J;
  seconds(0.1f);
  CHECK(!menu.capturing() && m.get("k") == "J");
  pressed = ImGuiKey_None;
  seconds(0.1f);
  menu.nav(Nav::Accept);
  seconds(0.1f);
  pressed = ImGuiKey_Escape;                           // also before the row listens
  seconds(0.1f);
  CHECK(!menu.capturing() && m.get("k") == "J" && menu.is_open());
  CHECK(menu.has_page("One") && !menu.has_page("Two"));
}

static void test_ini_unreadable() {
  std::string why;
  const std::vector<Change> change{{"s", "k", "1"}};
  IniFile folder(".", "[t]\ntemplate = 1\n");      // there, but no file that could be read
  CHECK(!folder.write(change, &why) && why.find("read") != std::string::npos);
  CHECK(read_all("..tmp").empty());
  const std::string path = "pmenu_unit_new.ini";
  std::remove(path.c_str());
  IniFile fresh(path, "[t]\ntemplate = 1\n");      // not there: the template
  CHECK(fresh.write(change, &why));
  CHECK(read_all(path).find("template = 1") != std::string::npos && read_all(path).find("k = 1") != std::string::npos);
  std::remove(path.c_str());
}

// A folder with letters outside ASCII, its name in UTF-8.
static void test_ini_utf8_path() {
  const std::filesystem::path folder = std::filesystem::u8path("pmenu_\xC3\xA9\xE3\x81\x82_\xC5\x82");
  std::error_code ec;
  std::filesystem::remove_all(folder, ec);
  CHECK(std::filesystem::create_directory(folder, ec));
  IniFile f("pmenu_\xC3\xA9\xE3\x81\x82_\xC5\x82/s\xC3\xA9t.ini");
  std::string why, v;
  CHECK(f.write({{"s", "k", "1"}}, &why));
  CHECK(f.write({{"s", "k", "2"}}, &why));         // over an existing one
  CHECK(f.read("s", "k", v) && v == "2");
  CHECK(std::filesystem::exists(folder / std::filesystem::u8path("s\xC3\xA9t.ini"), ec));
  CHECK(std::filesystem::remove_all(folder, ec) == 2);   // the file and the folder: no temporary one is left
}

static void test_disabled_setting() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  bool enabled = false;
  Menu menu(m, nullptr, Hooks());
  menu.add_category("One", [&] {
    std::vector<Row> rows{Row::setting("t"), Row::setting("c"), Row::setting("n"), Row::setting("k"), Row::action("A", "Go", [] {})};
    for (int i = 0; i < 4; ++i) rows[i].enabled = [&] { return enabled; };
    return rows;
  });
  ImGuiIO& io = ImGui::GetIO();
  bool list = false;   // the choices came up
  auto click_all = [&] {
    for (int button : {0, 1})
      for (int row = 0; row < 4; ++row)
        for (float x : {700.0f, 1040.0f}) {
          io.AddMousePosEvent(x, 113.0f + 42.0f * float(row));
          draw_frame(menu);
          draw_frame(menu);
          io.AddMouseButtonEvent(button, true);
          draw_frame(menu);
          io.AddMousePosEvent(x + 20.0f, 113.0f + 42.0f * float(row));   // a drag, for the slider
          draw_frame(menu);
          draw_frame(menu);
          io.AddMouseButtonEvent(button, false);
          draw_frame(menu);
          menu.cancel_capture();
          if (menu.focus_description() == "pane:One/c/list") {
            list = true;
            menu.nav(Nav::Back);
          }
        }
  };
  menu.open();
  click_all();
  CHECK(!list && applied.empty() && m.get("t") == "false" && m.get("c") == "b" && m.get("n") == "50");
  enabled = true;
  click_all();
  CHECK(applied.count("t") && list && applied.count("n"));
  io.AddMousePosEvent(-100.0f, -100.0f);
}

// A slider whose value in the file is not one of its steps.
static void test_off_step() {
  std::map<std::string, std::string> file{{"n", "52"}};
  int writes = 0;
  CallbackStore cb([&](const std::string&, const std::string& k, std::string& v) {
                     if (!file.count(k)) return false;
                     v = file[k];
                     return true;
                   },
                   [&](const std::vector<Change>& c, std::string*) {
                     ++writes;
                     for (const auto& x : c) file[x.key] = x.value;
                     return true;
                   });
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  m.load(cb);
  m.begin_session();
  CHECK(m.get("n") == "50" && !m.unsaved() && !m.session_changed());
  m.step("n", 1);
  m.step("n", -1);
  CHECK(applied["n"] == "50" && m.unsaved() && m.session_changed());
  CHECK(m.undo() == 1 && applied["n"] == "52" && !m.unsaved() && !m.session_changed());   // the file's own again
  CHECK(m.save(cb) && writes == 0);
  m.step("n", 1);
  m.step("n", -1);
  CHECK(m.save(cb) && writes == 1 && file["n"] == "50" && !m.unsaved());   // what is applied is what is written
  m.begin_session();
  m.step("n", 1);
  CHECK(m.undo() == 1 && applied["n"] == "50" && m.save(cb) && writes == 1);
  // not saved between two visits (SaveRule::SaveButton): Undo goes back to the visit before, not to the file
  file["n"] = "52";
  m.load(cb);
  m.begin_session();
  m.step("n", 1);
  m.begin_session();
  m.step("n", 1);
  CHECK(m.undo() == 1 && applied["n"] == "55" && m.unsaved());
  // shown as the fallback, and not there: a reset gives the setting its fallback, once
  file["n"] = "52";
  writes = 0;
  applied.clear();
  m.load(cb);
  m.begin_session();
  CHECK(m.get("n") == "50" && m.reset_all() == 1 && applied["n"] == "50" && m.unsaved() && m.session_changed());
  CHECK(m.reset_all() == 0);
  CHECK(m.undo() == 1 && applied["n"] == "52" && !m.unsaved());
  CHECK(m.reset("n") && m.save(cb) && writes == 1 && file["n"] == "50");
}

static void test_latch_limit() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Menu menu(m, nullptr, Hooks());
  bool began = false;
  Capture c;
  c.begin = [&] { began = true; };
  c.poll = [] { return Capture::Poll::Waiting; };
  c.b_is_answer = true;
  menu.add_category("One", [&] { return std::vector<Row>{Row::capturing("Button", nullptr, c)}; });
  RawInput in;
  in.pads[0].connected = in.pads[0].a = true;      // a lever that stays where it is
  auto seconds = [&](float s) {
    bool owns = true;
    for (int i = 0; i < int(s * 60.0f + 0.5f); ++i) owns = menu.update_input(in, 1.0f / 60.0f);
    return owns;
  };
  seconds(1.0f);
  menu.open_at("One");
  seconds(0.1f);
  menu.nav(Nav::Accept);
  seconds(0.5f);
  CHECK(menu.capturing() && !began);
  seconds(1.0f);
  CHECK(menu.capturing() && began);
  menu.close();
  CHECK(seconds(30.0f));                           // for ever, by default
  menu.latch_seconds = 1.0f;
  menu.open();
  menu.close();
  CHECK(seconds(0.9f));
  CHECK(!seconds(0.2f));
}

// A minimised window may say it has no size.
static void test_tiny_windows() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Menu menu(m, nullptr, Hooks());
  menu.add_category("One", [] { return std::vector<Row>{Row::setting("t"), Row::setting("c"), Row::setting("n")}; });
  menu.add_page("List", std::make_unique<ListPage>("List", nullptr, [] {
    ListItem it;
    it.title = "a";
    it.second = "b";
    return std::vector<ListItem>{it};
  }));
  menu.open();
  menu.notice("A notice", "with a body");
  for (ImVec2 d : {ImVec2(0, 0), ImVec2(10, 10), ImVec2(10, 400), ImVec2(400, 10), ImVec2(24, 24), ImVec2(1280, 720)}) {
    for (int page = 0; page < 2; ++page) {
      draw_frame(menu, 1.0, d);
      draw_frame(menu, 1.0, d);
      for (const char* part : {"Settings###ports_menu", "##entries", "##pane", "##pmenu_notice0"}) {
        const ImGuiWindow* w = drawn_window(part);
        if (w) CHECK(w->Size.x >= 0.0f && w->Size.x < 5000.0f && w->Size.y >= 0.0f && w->Size.y < 5000.0f && w->Pos.x == w->Pos.x);
      }
      menu.nav(Nav::NextEntry);
    }
  }
  CHECK(drawn_window("##entries")->Size.x == 210.0f);   // and is itself again afterwards
}

// The box in front of a list's item, in pixels: green with a tick in it where it is done, an empty grey one where it is not; on
// the selected row and off it, with icons and without, in large and small text and window. The edges are whole pixels.
static float light_of(uint32_t c);
static void test_done_boxes() {
  std::map<std::string, std::string> applied;
  Model m = make_model(&applied);
  Menu menu(m, nullptr, Hooks());
  std::vector<ListItem> items(4);   // done, not, done, not
  for (int i = 0; i < 4; ++i) items[i].done = i % 2 == 0;
  uint64_t version = 0;
  menu.add_page("List", std::make_unique<ListPage>("List", nullptr, [&] { return items; }, [&] { return version; }));
  menu.open();
  menu.nav(Nav::Right);
  ImGui::GetIO().AddMousePosEvent(-100.0f, -100.0f);
  ImFont* const font = ImGui::GetIO().Fonts->Fonts[0];
  const float font_size = font->LegacySize;
  struct Box {
    int x0 = 1 << 30, y0 = 1 << 30, x1 = -1, y1 = -1, count = 0;
    void add(int x, int y) {
      x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x + 1), y1 = std::max(y1, y + 1), ++count;
    }
    int w() const { return x1 - x0; }
    int h() const { return y1 - y0; }
  };
  const auto pixel = [](const ImVec4& c) { return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, 1.0f)); };
  const auto near_to = [](uint32_t a, uint32_t b) {
    for (int shift : {0, 8, 16})
      if (std::abs(int((a >> shift) & 0xFF) - int((b >> shift) & 0xFF)) > 2) return false;
    return true;
  };
  const uint32_t green = pixel(menu.theme().good), grey = pixel(menu.theme().dim);
  for (const bool icons : {false, true})
    for (const ImVec2 display : {ImVec2(1280, 800), ImVec2(1920, 1080), ImVec2(3840, 2160)})
      // ... and the last three as the player's own sizes have them at 800 lines, the small ones with their lower rows
      for (const auto& [px, size] : {std::pair{10.0f, TextSize::Normal}, {13.0f, TextSize::Normal}, {16.0f, TextSize::Normal},
                                     {24.0f, TextSize::Normal}, {30.0f, TextSize::Normal}, {12.0f, TextSize::Tiny},
                                     {14.0f, TextSize::Small}, {22.0f, TextSize::Large}})
        for (int selected = 1; selected < 3; ++selected) {   // one of each
          if (display.y > 800.0f && px != 16.0f) continue;   // large pictures take long
          for (ListItem& it : items) it.icon_room = icons;
          ++version;
          const float scale = layout_scale(display);
          font->LegacySize = std::floor(px * std::max(scale / 1.2f, 1.0f));
          while (static_cast<ListPage*>(menu.current_page())->selected() > selected) menu.nav(Nav::Up);
          while (static_cast<ListPage*>(menu.current_page())->selected() < selected) menu.nav(Nav::Down);
          for (int i = 0; i < 3; ++i) {
            ImGui::GetIO().DisplaySize = display;
            Frame f;
            f.display = display;
            f.font = font;
            f.text_size = size;
            ImGui::NewFrame();
            menu.draw(f);
            ImGui::Render();
          }
          testhost::Canvas c(int(display.x), int(display.y));
          c.render(ImGui::GetDrawData());
          const ImGuiWindow* list = drawn_window("##list");
          CHECK(list != nullptr);
          if (list == nullptr) continue;
          const float gap = menu.theme().item_spacing.y * scale;
          const float pitch = (list->ContentSize.y + gap) / 4.0f;   // a row and the gap under it
          int left = -1;
          for (int i = 0; i < 4; ++i) {
            const float top = list->DC.CursorStartPos.y + pitch * float(i);
            // clear of the cursor's outline, and of the column behind the box
            const int x0 = int(list->DC.CursorStartPos.x + 4.0f * scale), x1 = int(list->DC.CursorStartPos.x + 45.0f * scale);
            const int y0 = int(top + 2.0f * scale), y1 = int(top + pitch - gap - 3.0f * scale);
            const auto at = [&](int x, int y) { return c.pixels()[size_t(y) * size_t(c.width()) + size_t(x)]; };
            const uint32_t row = at(x0, (y0 + y1) / 2);
            Box ink, fill, dark;
            for (int y = y0; y < y1; ++y)
              for (int x = x0; x < x1; ++x) {
                if (!near_to(at(x, y), row)) ink.add(x, y);
                if (near_to(at(x, y), green)) fill.add(x, y);
              }
            CHECK(ink.count > 0 && ink.w() == ink.h() && ink.w() >= int(font->LegacySize * 0.6f) && float(ink.h()) < pitch - gap);
            CHECK(std::fabs(float(ink.y0 + ink.y1) * 0.5f - (top + (pitch - gap) * 0.5f)) <= 1.6f);   // in the row's middle
            if (left < 0) left = ink.x0;
            CHECK(ink.x0 == left);
            const uint32_t middle = at((ink.x0 + ink.x1) / 2, (ink.y0 + ink.y1) / 2);
            if (items[i].done) {
              // green out to the outermost pixels, and something dark inside
              CHECK(fill.w() == ink.w() && fill.h() == ink.h());
              for (int y = ink.y0; y < ink.y1; ++y)
                for (int x = ink.x0; x < ink.x1; ++x)
                  if (light_of(at(x, y)) * 4.0f < light_of(green)) dark.add(x, y);
              CHECK(dark.count > 3);
            } else {
              CHECK(fill.count == 0 && near_to(middle, row));   // empty
              const uint32_t edge = at(ink.x0, (ink.y0 + ink.y1) / 2);
              CHECK(std::abs(int(edge & 0xFF) - int((edge >> 8) & 0xFF)) < 40);
              CHECK(i == selected || near_to(edge, grey));      // on the highlight it is made lighter
              CHECK(std::max(light_of(edge), light_of(row)) / std::min(light_of(edge), light_of(row)) >= 2.4f);
            }
          }
        }
  font->LegacySize = font_size;
}

// Every mark of a row can be seen, on the highlighted row and off it, whatever colours the host gives.
static float light_of(uint32_t c) {
  const auto lin = [&](int shift) {
    const float v = float((c >> shift) & 0xFF) / 255.0f;
    return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
  };
  return 0.2126f * lin(0) + 0.7152f * lin(8) + 0.0722f * lin(16) + 0.05f;
}
// The strongest contrast to the pixel at `from` in a box of the picture.
static float strongest(const testhost::Canvas& c, ImVec2 from, ImVec2 a, ImVec2 b) {
  const auto at = [&](int x, int y) { return light_of(c.pixels()[size_t(y) * size_t(c.width()) + size_t(x)]); };
  const float row = at((int)from.x, (int)from.y);
  float best = 1.0f;
  for (int y = (int)a.y; y < (int)b.y; ++y)
    for (int x = (int)a.x; x < (int)b.x; ++x) best = std::max(best, std::max(at(x, y), row) / std::min(at(x, y), row));
  return best;
}
// The cursor's outline is whole on all four sides of a row, also at the page's edges: on the first row, in the middle, and on one that
// was scrolled to, at the lower edge, beside the scroll bar. Counted in the picture, in pixels of the outline's own colour.
static void test_outline_of_a_row() {
  ImGui::GetIO().AddMousePosEvent(-100.0f, -100.0f);
  for (const ImVec2 display : {ImVec2(1280, 800), ImVec2(1920, 1080), ImVec2(3440, 1440), ImVec2(3840, 2160)})
    for (const int count : {4, 30}) {
      Model m;
      for (int i = 0; i < count; ++i) m.add({"t" + std::to_string(i), " ", "", Kind::Toggle, "false", {}, 0, 0, 1, "", When::Now, "", "", nullptr});
      Menu menu(m, nullptr, Hooks());
      menu.add_category("One", [&] {
        std::vector<Row> rows;
        for (int i = 0; i < count; ++i) rows.push_back(Row::setting("t" + std::to_string(i)));
        return rows;
      });
      menu.open();
      menu.nav(Nav::Right);
      int row = 0;
      for (const int want : {0, 2, count - 1}) {
        for (; row < want; ++row) {
          menu.nav(Nav::Down);
          draw_frame(menu, 0.0, display);
        }
        for (int i = 0; i < 3; ++i) draw_frame(menu, 0.0, display);
        testhost::Canvas c(int(display.x), int(display.y));
        c.render(ImGui::GetDrawData());
        const ImGuiWindow* const rows = drawn_window("##rows");
        CHECK(rows != nullptr && (rows->ScrollMax.y > 0.0f) == (count == 30));
        if (!rows) return;
        const float s = layout_scale(display), row_h = menu.theme().row_height * s;
        const float x0 = rows->DC.CursorStartPos.x, x1 = rows->WorkRect.Max.x;
        // how much of a pixel is outline: its blue, between the highlighted row's and the accent's
        const float from = menu.theme().selected_bg.z * menu.theme().selected_bg.w + 0.06f, to = menu.theme().accent.z;
        const auto ink = [&](int x, int y) {
          const uint32_t p = c.pixels()[size_t(y) * size_t(c.width()) + size_t(x)];
          return std::clamp((float(p >> 16 & 0xFF) / 255.0f - from) / (to - from), 0.0f, 1.0f);
        };
        // down through the label column: where the upper and the lower line begin, and how thick they are
        const int room = int(3.0f * s) + 2, mid_x = int(x0 + 40.0f * s);
        std::vector<std::pair<int, float>> lines;
        bool on = false;
        for (int y = int(rows->Pos.y) - room; y < int(rows->Pos.y + rows->Size.y) + room; ++y) {
          const float here = ink(mid_x, y);
          if (here > 0.05f && !on) lines.push_back({y, 0.0f});
          on = here > 0.05f;
          if (on) lines.back().second += here;
        }
        const float whole = 2.0f * s - 0.8f;
        CHECK(lines.size() == 2);
        if (lines.size() != 2) {
          std::printf("     %d rows, row %d at %d: %d lines\n", count, want, int(display.x), int(lines.size()));
          continue;
        }
        const int mid_y = (lines[0].first + lines[1].first) / 2;
        float left = 0.0f, right = 0.0f;
        for (int x = int(x0) - room; x < int(x0) + room; ++x) left += ink(x, mid_y);
        for (int x = int(x1) - room; x < int(x1) + room; ++x) right += ink(x, mid_y);
        const bool all = lines[0].second >= whole && lines[1].second >= whole && left >= whole && right >= whole;
        CHECK(all && std::fabs(float(lines[1].first - lines[0].first) - (row_h + 2.0f)) <= 1.5f);
        if (!all)
          std::printf("     %d rows, row %d at %d: above %.1f, below %.1f, left %.1f, right %.1f of %.1f px\n", count, want, int(display.x),
                      lines[0].second, lines[1].second, left, right, 2.0f * s);
      }
    }
}

static void test_marks_seen() {
  std::vector<std::pair<const char*, Theme>> themes(4);
  themes[0].first = "default";
  themes[1].first = "light, the frames as the highlight";
  Theme& light = themes[1].second;
  light.window_bg = ImVec4(0.93f, 0.93f, 0.92f, 1.0f);
  light.frame_bg = light.selected_bg = ImVec4(0.74f, 0.80f, 0.88f, 1.0f);
  light.text = ImVec4(0.08f, 0.08f, 0.10f, 1.0f);
  themes[2].first = "dark, the frames as the window";
  themes[2].second.frame_bg = themes[2].second.window_bg;
  themes[3].first = "the frames, the highlight and the accent all one";
  Theme& one = themes[3].second;
  one.frame_bg = one.selected_bg = one.dim = one.accent;

  ImGui::GetIO().AddMousePosEvent(-100.0f, -100.0f);
  for (const auto& named : themes) {
    const char* const name = named.first;
    const Theme& theme = named.second;
    Model m;
    m.add({"off", "Off", "", Kind::Toggle, "false", {}, 0, 0, 1, "", When::Now, "", "", nullptr});
    m.add({"on", "On", "", Kind::Toggle, "true", {}, 0, 0, 1, "", When::Now, "", "", nullptr});
    m.add({"zero", "Zero", "", Kind::Slider, "0", {}, 0, 100, 5, "", When::Now, "", "", nullptr});
    m.add({"star", " ", "", Kind::Toggle, "false", {}, 0, 0, 1, "", When::NextStart, "", "", nullptr});
    m.add({"key", "Key", "", Kind::KeyBind, "Space", {}, 0, 0, 1, "", When::Now, "", "", nullptr});
    m.add({"one", "One", "", Kind::Choice, "a", {{"a", " "}}, 0, 0, 1, "", When::Now, "", "", nullptr});
    Menu menu(m, nullptr, Hooks(), theme);
    bool enabled = true;
    menu.add_category("One", [&] {
      std::vector<Row> rows;
      for (const char* id : {"off", "on", "zero", "star", "key", "one"}) {
        rows.push_back(Row::setting(id));
        rows.back().enabled = [&] { return enabled; };
      }
      return rows;
    });
    menu.open();
    // row `cursor` highlighted, -1: none, the cursor is in the list; -2: none, and every row disabled
    for (int cursor = -2; cursor < 6; ++cursor) {
      enabled = cursor != -2;
      if (cursor == 0) menu.nav(Nav::Right);
      if (cursor > 0) menu.nav(Nav::Down);
      if (cursor == 4) menu.begin_capture("key");
      draw_frame(menu);
      draw_frame(menu);
      testhost::Canvas c(1280, 720);
      c.render(ImGui::GetDrawData());
      const ImGuiWindow* rows = drawn_window("##rows");
      CHECK(rows != nullptr);
      if (!rows) return;
      const auto seen = [&](const char* mark, int row, float x0, float x1, float from, float least) {
        const float y = rows->Pos.y + 42.0f * float(row) + 4.0f;   // the default Theme's sizes at 1280 x 720
        const float got = strongest(c, ImVec2(rows->Pos.x + from, y + 11.0f), ImVec2(rows->Pos.x + x0, y), ImVec2(rows->Pos.x + x1, y + 22.0f));
        CHECK(got >= least);
        if (got < least) std::printf("     %s, theme \"%s\", cursor %d: contrast %.2f\n", mark, name, cursor, got);
      };
      const float va = theme.label_width, vb = rows->Size.x - 8.0f;
      seen("the empty box", 0, va, va + 3.0f, va - 5.0f, 1.3f);
      seen("the ticked box", 1, va, va + 3.0f, va - 5.0f, 1.3f);
      seen("the tick", 1, va + 5.0f, va + 21.0f, va + 3.0f, 2.0f);
      seen("the slider's empty track", 2, vb - 3.0f, vb, vb + 3.0f, 1.3f);
      seen("the star", 3, 9.0f, 30.0f, 200.0f, 2.0f);
      if (cursor == 4) seen("the key prompt", 4, va + 8.0f, va + 100.0f, vb - 10.0f, 2.0f);
      seen("the arrow at the end", 5, va + 4.0f, va + 14.0f, va + 40.0f, 1.3f);
      menu.cancel_capture();
    }
  }
}

int main() {
  ImGui::CreateContext();
  test_ini_byte_order_mark();
  test_ini_top_keys();
  test_top_keys_and_unstored();
  test_load_never_writes();
  test_unlisted_choice();
  test_defaults();
  test_adopt();
  test_held_direction();
  test_keys_in_use();
  test_shared_keys_and_names();
  test_reset_of_some_keys();
  test_escape_for_a_row();
  test_second_key_is_taken();
  test_capture_row();
  test_direct_open();
  test_ini_text();
  test_model();
  test_store_roundtrip();
  test_input_contract();
  test_no_pause_hook();
  test_start_and_remember();
  test_reopen_after_action();
  test_mouse_remember();
  test_mouse_wait_and_pop();
  test_wants_draw();   // draws: after test_mouse_remember has given ImGui a display and its font
  test_text_and_progress_rows();   // these draw as well
  test_ask_page();
  test_action_asks();
  test_quit_from_below();
  test_quit_held();
  test_help_room();
  test_two_line_list();
  test_list_icon_room();
  test_list_rows_of_small_text();
  test_notice_places();
  test_notice_picture_fades();
  test_notice_text_level();
  test_notice_look();
  test_notice_stays();
  test_notice_own_places();
  test_notice_text_again();
  test_notice_up();
  test_notice_text_every_picture();
  test_notice_old_calls();
  test_notice_clock_goes_back();
  test_notice_from_the_log();
  test_notice_sizes();
  test_foot_fits();
  test_long_values_in_frames();
  test_choice_list();
  test_choice_list_small_windows();
  test_choice_list_covers();
  test_choice_list_changes();
  test_mouse_way_back();
  test_layout_scale();
  test_text_sizes();
  test_rows_of_small_text();
  test_waits();
  test_settle();
  test_page_left();
  test_b_is_answer();
  test_held_before_open();
  test_stuck_sources();
  test_capture_with_lever();
  test_ini_unreadable();
  test_ini_utf8_path();
  test_disabled_setting();
  test_off_step();
  test_latch_limit();
  test_done_boxes();
  test_marks_seen();
  test_outline_of_a_row();
  test_tiny_windows();
  std::printf("%d checks, %d failed\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
