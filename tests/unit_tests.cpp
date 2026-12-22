// Unit tests for the model, the ini editing, the shortcut / input contract and what the menu remembers; no window,
// no picture.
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

int main() {
  ImGui::CreateContext();
  test_ini_text();
  test_model();
  test_store_roundtrip();
  test_input_contract();
  test_no_pause_hook();
  test_start_and_remember();
  test_reopen_after_action();
  test_mouse_remember();
  std::printf("%d checks, %d failed\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
