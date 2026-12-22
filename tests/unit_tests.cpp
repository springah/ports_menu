// Unit tests for the model, the ini editing, the shortcut / input contract, what the menu remembers and where things are
// drawn; no window, no picture.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

#include "imgui.h"
#include "imgui_internal.h"   // the tests look up the library's windows to check their sizes and places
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
  test_help_room();
  test_two_line_list();
  test_notice_places();
  test_layout_scale();
  std::printf("%d checks, %d failed\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
