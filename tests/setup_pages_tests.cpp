// Tests of the set-up window's pages (ports_menu/setup_pages.h): every state of every page is reached, the pad alone and the keyboard
// alone reach and press every button in it, the cursor is somewhere after each change, the words are filled in, the install's thread
// is always waited for, and no texture is made. Over the test host's made-up game; no window.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h"
#include "ports_menu/fonts.h"
#include "ports_menu/setup_pages.h"
#include "setup_window.h"

using namespace pmenu;
using testhost::here;
using testhost::SetupStand;

static int g_checks = 0, g_fails = 0;
static std::string g_about;   // what is being looked at, for a failure
#define CHECK(cond)                                                                                     \
  do {                                                                                                  \
    ++g_checks;                                                                                         \
    if (!(cond)) {                                                                                      \
      ++g_fails;                                                                                        \
      std::printf("FAIL %s:%d  %s   [%s]\n", __FILE__, __LINE__, #cond, g_about.c_str());               \
    }                                                                                                   \
  } while (0)

static std::vector<ImFont*> g_fonts;
static ImVec2 g_display = ImVec2(1280, 800);
static TextSize g_size = TextSize::Normal;
static std::string g_text;       // every text of the last picture, when it was asked for
static std::set<std::string> g_seen_pages;

static void picture(const std::function<void(ImVec2, ImFont*)>& draw, bool text = false) {
  ImGuiIO& io = ImGui::GetIO();
  io.DisplaySize = g_display;
  io.DeltaTime = 1.0f / 60.0f;
  ImGui::NewFrame();
  if (text) ImGui::LogToBuffer();
  draw(g_display, pick_font(g_fonts.data(), (int)g_fonts.size(), g_display, g_size));
  if (text) {
    g_text = ImGui::GetCurrentContext()->LogBuffer.c_str();
    ImGui::LogFinish();
  }
  ImGui::Render();
}

struct Run {
  std::vector<std::string> log;
  SetupStand stand{log};

  Run() {
    for (int i = 0; i < 2; ++i) picture([](ImVec2, ImFont*) {});   // the window of the one before is gone
  }
  explicit Run(const std::vector<std::string>& words) : Run() {
    say(words);
    frames(3);
  }
  void say(const std::vector<std::string>& words) {
    for (const auto& word : words) CHECK(stand.say(word));
  }
  void frames(int n) {
    for (int i = 0; i < n; ++i) picture([this](ImVec2 display, ImFont* font) { stand.draw(display, font); });
  }
  void key(ImGuiKey k, int held = 2) {
    ImGui::GetIO().AddKeyEvent(k, true);
    frames(held);
    ImGui::GetIO().AddKeyEvent(k, false);
    frames(3);
  }
  bool wait_for(const char* page) {
    const bool there = stand.wait_for(page, [this] { frames(1); });
    frames(3);
    return there;
  }
  // To a button of the foot, with the arrows: down into the foot, to its left end, to its right end.
  bool to(const std::string& label) {
    for (const ImGuiKey k : {ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow})
      for (int i = 0; i < 6 && stand.focus() != label; ++i) key(k);
    return stand.focus() == label;
  }
  // The texts of the page. (Not what is written into a progress bar: ImGui's log does not have that.)
  const std::string& text() {
    picture([this](ImVec2 display, ImFont* font) { stand.draw(display, font); }, true);
    return g_text;
  }
  bool shows(const std::string& words) { return text().find(words) != std::string::npos; }
  bool logged(const std::string& line) const {
    return std::any_of(log.begin(), log.end(), [&](const std::string& l) { return l.find(line) != std::string::npos; });
  }
  int times(const std::string& line) const { return (int)std::count(log.begin(), log.end(), line); }
  bool has(const std::string& label) const {
    return std::any_of(stand.items().begin(), stand.items().end(), [&](const SetupStand::Item& i) { return i.label == label; });
  }
};

static ImGuiID cursor() {
  const ImGuiContext& g = *ImGui::GetCurrentContext();
  return g.NavCursorVisible ? g.NavId : 0;
}

// A state of a page: the words for the made-up game, what is said once it is up (or "!press": A on what has the cursor), and what it is.
struct State {
  const char* name;
  std::vector<std::string> words, then;
  const char* page;
  const char* cursor;   // where it starts; "": there is no button
  const char* says;     // a piece of what stands there
};
static const std::vector<State> kStates = {
    {"first run", {"first"}, {}, "setup", "Add a file...", "your own copy of Stand-in Game (the console it is from). Put it in the gamedata folder (D:\\Games\\Stand-in\\gamedata)"},
    {"first run, no choosers", {"first", "no-chooser"}, {}, "setup", "the path", "Type or paste the path"},
    {"first run, earlier saves", {"first", "old-saves"}, {}, "setup", "Add a file...", "Your earlier saves"},
    {"first run, a launcher", {"first", "launcher"}, {}, "setup", "Add a file...", "The launcher started the game"},
    {"files on the list", {"first", "files"}, {}, "setup", "Install", "Will be read:"},
    {"files that can be played where they are", {"first", "files", "in-place"}, {}, "setup", "Install", "copies the game (about 1.2 GB) into game and"},
    {"not there", {"first"}, {"add-nothing"}, "setup", "Add a file...", "Not found: D:\\Downloads\\nothing here"},
    {"twice", {"first", "files"}, {"add"}, "setup", "Install", "is in the list already."},
    {"the system's dialog is up", {"first", "chooser-waits"}, {"!press"}, "setup", "Add a file...", "Nothing to read yet."},
    {"the system's dialog failed", {"first", "chooser-fails"}, {"!press"}, "setup", "Add a file...", "could not open its dialog"},
    {"asked for, a game is there", {"asked", "game"}, {}, "setup", "Add a file...", "Set-up. Add your game files"},
    {"asked for, the game is damaged", {"asked", "damaged-game"}, {}, "setup", "Add a file...", "The game that is there now is damaged."},
    {"the folder is gone", {"missing"}, {}, "setup", "Add a file...", "is not there any more:"},
    {"the folder is gone, a copy is there", {"missing", "game"}, {}, "setup", "Add a file...", "is not there any more:"},
    {"the folder is gone, the copy is damaged", {"missing", "damaged-game"}, {}, "setup", "Add a file...", "There is an installed copy too"},
    {"new files", {"new-files", "files", "game"}, {}, "setup", "Install", "and 3 more"},
    {"new files for a game played where it is", {"new-files", "files", "game", "played-in-place", "in-place"}, {}, "setup", "Add the new files", "New or changed:"},
    {"working", {"working"}, {}, "working", "Cancel", "Installing your game files..."},
    {"done", {"done", "install-ok"}, {}, "done", "Play", "is installed in"},
    {"done, failed", {"done", "install-fails"}, {}, "done", "Add more files", "The install stopped: "},
    {"done, failed, a game is there", {"done", "install-fails", "game"}, {}, "done", "Play", "The install stopped: "},
    {"done, an error", {"done", "install-throws"}, {}, "done", "Add more files", "The install stopped on an error: the disk is full"},
    {"done, nothing found", {"done", "install-nothing"}, {}, "done", "Add more files", "No game files were found"},
    {"done, refused", {"done", "install-refused"}, {}, "done", "Add more files", "another version"},
    {"updates, asking", {"updates", "game"}, {}, "updates", "Back", "Asking GitHub"},
    {"updates, up to date", {"updates", "game", "up-to-date"}, {}, "updates", "Check again", "You are up to date"},
    {"updates, no answer", {"updates", "no-answer"}, {}, "updates", "Check again", "there is no connection"},
    {"updates, newer", {"updates", "game", "newer"}, {}, "updates", "Back", "replaces standin.exe and the files that came with it. Your game files, saved games and standin.ini"},
    {"updates, newer, no browser", {"updates", "newer", "no-browser"}, {}, "updates", "Back", "https://example.invalid/"},
    {"updates, nothing to install", {"updates", "game", "no-download"}, {}, "updates", "Open the release page", "has no download this program can install"},
    {"updates, by hand", {"updates", "game", "newer", "by-hand"}, {}, "updates", "Open the release page", "download the new version from the release page"},
    {"updates, by hand, no browser", {"updates", "game", "newer", "by-hand", "no-browser"}, {}, "updates", "Back", "https://example.invalid/"},
    {"updates, the browser did not open", {"updates", "no-download"}, {"!press"}, "updates", "Check again", "Could not open a browser: https://"},
    {"updates, downloading", {"updates", "game", "newer", "installs-update"}, {}, "updates", "Cancel", "Downloading v0.2..."},
    {"updates, checking the download", {"updates", "newer", "installs-update"}, {"checking"}, "updates", "Cancel", "Checking v0.2..."},
    {"updates, unpacking", {"updates", "newer", "installs-update"}, {"unpacking"}, "updates", "Cancel", "Unpacking v0.2..."},
    {"updates, replacing files", {"updates", "newer", "installs-update"}, {"exchanging"}, "updates", "", "The files are being put in place."},
    {"updates, replacing files, about to end", {"updates", "newer", "installs-update"}, {"exchanging", "will-close"}, "updates", "", "This window closes by itself"},
    {"updates, done", {"updates", "game", "newer", "installs-update"}, {"exchanging", "updated"}, "updates", "Restart now", "Updated to v0.2."},
    {"updates, failed", {"updates", "game", "newer", "installs-update"}, {"update-fails"}, "updates", "Back", "the connection was lost"},
    {"updates, failed half-way", {"updates", "game", "newer", "installs-update"}, {"exchanging", "update-mixed"}, "updates", "Quit", "the next start puts the files right"},
    {"updates, cancelled", {"updates", "game", "newer", "installs-update"}, {"!press"}, "updates", "Back", "Cancelled; nothing was changed"},
    {"updates, the new one does not start", {"updates", "game", "newer", "installs-update", "restarts", "restart-fails"}, {"updated"}, "updates", "Back", "could not be started"},
    {"question", {"for-update", "newer"}, {}, "updates", "Not now", "This is v0.1. Update now? The game restarts when it is done. Your game files, saved games and standin.ini are not touched."},
    {"question, the version before is kept", {"for-update", "newer", "keeps-previous"}, {}, "updates", "Not now", "This version's files are then put in a folder named previous version beside the program, if that can be done."},
    {"question, nowhere to write it down", {"for-update", "newer", "cannot-skip"}, {}, "updates", "Not now", "v0.2 is out"},
    {"question, over the first run", {"first", "start", "newer"}, {}, "updates", "Not now", "v0.2 is out"},
    {"question, yes", {"for-update", "newer", "says-yes"}, {}, "updates", "Cancel", "Downloading v0.2..."},
    {"question, yes and failed", {"for-update", "newer", "says-yes"}, {"update-fails"}, "updates", "Back", "the connection was lost"},
    {"question, yes, and the new one does not start", {"for-update", "newer", "says-yes", "restart-fails"}, {"updated"}, "updates", "Back", "could not be started"},
    {"a newer version, found while the window is up", {"first", "start"}, {"newer"}, "setup", "Add a file...", "v0.2 is out. This is v0.1."},
    {"damaged", {"damaged"}, {}, "damaged", "Add your game files", "one of its files is damaged"},
};

static void bring_up(Run& run, const State& state) {
  run.say(state.words);
  run.frames(3);
  if (std::string(state.page) == "done") CHECK(run.wait_for("done"));
  for (const auto& word : state.then) {
    if (word == "!press") run.key(ImGuiKey_GamepadFaceDown);
    else run.say({word});
    run.frames(3);
  }
  run.frames(4);   // (a button that an automatic press acts on, and the cursor after it)
}

static void test_every_state() {
  for (const State& state : kStates) {
    g_about = state.name;
    Run run;
    bring_up(run, state);
    g_seen_pages.insert(run.stand.page());
    CHECK(run.stand.page() == state.page);
    CHECK(run.stand.focus() == state.cursor);
    if (run.stand.focus() != state.cursor) std::printf("     the cursor is on \"%s\"\n", run.stand.focus().c_str());
    CHECK((cursor() != 0) == (state.cursor[0] != 0));
    CHECK(run.stand.all_buttons_seen());
    const std::string text = run.text();
    const bool says = text.find(here(state.says)) != std::string::npos;
    CHECK(says);
    if (!says) std::printf("---- %s\n----\n", text.c_str());
    bool filled = text.find("()") == std::string::npos;   // (the log writes a box as "{ what is in it }")
    for (size_t at = 0; (at = text.find('{', at)) != std::string::npos; ++at) filled = filled && text[at + 1] == ' ';
    CHECK(filled);
  }
  CHECK(g_seen_pages.size() == 5);
  g_about.clear();
}

// "Play" is there where the game can be played, and nowhere else.
static void test_where_play_is() {
  const std::map<std::string, std::string> wants = {
      {"asked for, a game is there", "Play"}, {"the folder is gone, a copy is there", "Play the installed copy"}, {"done", "Play"},
      {"done, failed, a game is there", "Play"}, {"updates, asking", "Play"}, {"updates, up to date", "Play"}, {"updates, newer", "Play"},
      {"updates, nothing to install", "Play"}, {"updates, by hand", "Play"}, {"updates, by hand, no browser", "Play"},
      {"updates, failed", "Play"}, {"updates, cancelled", "Play"}, {"updates, the new one does not start", "Play"},
      {"question, yes and failed", "Play"}, {"question, yes, and the new one does not start", "Play"}};
  for (const State& state : kStates) {
    g_about = state.name;
    Run run;
    bring_up(run, state);
    const auto want = wants.find(state.name);
    std::string got;
    for (const auto& item : run.stand.items())
      if (item.label == "Play" || item.label == "Play the installed copy") got += item.label;
    CHECK(got == (want == wants.end() ? std::string() : want->second));
  }
  g_about.clear();
}

// Every button of every state, with four directions and one key to press with: reached, and pressed by the first press.
struct Device {
  const char* name;
  ImGuiKey up, down, left, right, press;
};
static void test_every_button_by(const Device& device) {
  for (const State& state : kStates) {
    g_about = std::string(state.name) + ", " + device.name;
    using Way = std::vector<ImGuiKey>;
    // (a box that is being typed in is another place than the same box with the cursor on it: the arrows do other things there)
    using Place = std::pair<ImGuiID, bool>;
    const auto place = [] { return Place{cursor(), ImGui::GetCurrentContext()->ActiveId != 0}; };
    std::map<Place, Way> ways;
    const auto way_to = [&](const SetupStand::Item& i) {
      const auto at = ways.find({i.id, false});
      return at != ways.end() ? at : ways.find({i.id, true});
    };
    std::vector<SetupStand::Item> items;
    const auto go = [&](Run& run, const Way& way) {
      bring_up(run, state);
      for (const ImGuiKey k : way) run.key(k);
    };
    {
      Run run;
      go(run, {});
      items = run.stand.items();
      if (cursor()) ways[place()] = {};
      CHECK(ways.empty() == items.empty());
    }
    const bool rows = std::any_of(items.begin(), items.end(), [](const SetupStand::Item& i) { return i.label == "Remove"; });
    std::vector<Place> open;
    for (const auto& way : ways) open.push_back(way.first);
    const auto all = [&] { return std::all_of(items.begin(), items.end(), [&](const SetupStand::Item& i) { return way_to(i) != ways.end(); }); };
    while (!open.empty() && !all()) {
      const Place from = open.front();
      open.erase(open.begin());
      for (const ImGuiKey k : {device.down, device.right, device.left, device.up, device.press}) {
        Run run;
        go(run, ways[from]);
        if (k == device.press && !(rows && run.stand.focus() == "the list")) continue;   // (into the list)
        run.key(k);
        if (!cursor() || ways.count(place())) continue;
        Way way = ways[from];
        way.push_back(k);
        ways[place()] = way;
        open.push_back(place());
      }
    }
    for (const auto& item : items) {
      const auto way = way_to(item);
      CHECK(way != ways.end());
      if (way == ways.end()) {
        std::printf("     \"%s\" is not reached\n", item.label.c_str());
        continue;
      }
      if (item.label == "the path") continue;
      Run run;
      go(run, way->second);
      const int before = run.times("setup: " + item.label);
      run.key(device.press);
      CHECK(run.times("setup: " + item.label) == before + 1);
    }
  }
  g_about.clear();
}

static void test_install() {
  {   // it works: what is remembered, what is played, and that it is over then
    Run run({"first", "files", "in-place"});
    run.key(ImGuiKey_Enter);
    CHECK(run.stand.page() == "working" && run.stand.focus() == "Cancel");
    run.frames(20);
    CHECK(run.shows("Copied data\\level5.bin"));
    CHECK(run.wait_for("done") && run.stand.focus() == "Play");
    CHECK(run.logged("install finished: ok") && run.logged("remember \"\"") && run.logged("the drop folder was seen"));
    const int said = int(run.text().find("is installed in"));
    CHECK(said >= 0 && g_text.find("is installed in", size_t(said) + 1) == std::string::npos);   // the headline is not listed again
    run.key(ImGuiKey_GamepadFaceRight);   // B is not a way out of a game that is ready
    CHECK(run.stand.page() == "done");
    CHECK(run.to("Add more files"));
    run.key(ImGuiKey_Enter);   // a new list, and the game can be played from there
    CHECK(run.stand.page() == "setup" && run.shows("Nothing to read yet.") && run.has("Play"));
    CHECK(run.stand.focus() == "Add a file...");
    CHECK(run.to("Play"));
    run.key(ImGuiKey_Enter);
    CHECK(run.stand.page() == "finished" && run.times(here("setup: play from D:\\Games\\Stand-in\\game")) == 1);
  }
  {   // played from where it is
    Run run({"first", "files", "in-place"});
    run.key(ImGuiKey_RightArrow);
    run.key(ImGuiKey_Enter);
    CHECK(run.wait_for("done") && run.logged("set-up (play from where it is) started from 3 source(s)"));
    CHECK(run.logged(here("remember \"D:\\Games\\Stand-in Collection")));
    run.key(ImGuiKey_Enter);
    CHECK(run.logged(here("play from D:\\Games\\Stand-in Collection")));
  }
  for (const ImGuiKey way_out : {ImGuiKey_Enter, ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_Escape}) {   // cancelled
    Run run({"first", "files", "install-stands"});
    run.key(ImGuiKey_Enter);
    run.frames(30);
    CHECK(run.stand.page() == "working");
    run.key(way_out);
    CHECK(run.wait_for("done") && run.stand.worker_gone() && run.shows("Cancelled. Nothing was changed."));
    CHECK(run.stand.focus() == "Add more files" && !run.has("Play"));
    CHECK(!run.logged("the drop folder was seen") && !run.logged("remember"));
    run.key(ImGuiKey_GamepadFaceRight);   // Back, and the list is as it was
    CHECK(run.stand.page() == "setup" && run.stand.focus() == "Install" && run.shows("gamedata\\"));
  }
  for (const char* how : {"install-fails", "install-throws"}) {   // failed: with a game from before, "Play" is still there
    Run run({"asked", "game", "files", how});
    run.key(ImGuiKey_Enter);
    CHECK(run.wait_for("done") && run.stand.focus() == "Play" && run.logged("install finished: failed"));
    run.key(ImGuiKey_RightArrow);
    run.key(ImGuiKey_Enter);
    CHECK(run.stand.page() == "setup" && run.stand.focus() == "Install");
  }
  {   // by itself, from a source that was named
    Run run({"asked"});
    CHECK(run.stand.page() == "setup");
    Run named;
    named.stand.host().auto_source = here("D:\\Downloads\\0123456789ABCDEF");
    named.frames(3);
    CHECK(named.wait_for("finished") && named.logged("scripted set-up from") && named.logged("play from"));
    Run fails;
    fails.stand.host().auto_source = here("D:\\Downloads\\0123456789ABCDEF");
    fails.say({"install-refused"});
    fails.frames(3);
    CHECK(fails.wait_for("done") && fails.logged("did not produce a game (refused)") && !fails.logged("play from"));
  }
}

static void test_update() {
  {   // cancelled, by button and by B, then again and failed, then again and done
    Run run({"updates", "asked", "game", "newer"});
    CHECK(run.stand.focus() == "Back");   // never on what replaces files
    const auto begin = [&] {
      CHECK(run.to("Download and install"));
      run.key(ImGuiKey_Enter);
      CHECK(run.stand.focus() == "Cancel" && run.shows("Downloading v0.2..."));
    };
    const auto again = [&] {   // from the page that says so: "Back", "Check for updates"
      run.key(ImGuiKey_Enter);
      CHECK(run.stand.page() == "setup");
      CHECK(run.to("Check for updates"));
      run.key(ImGuiKey_Enter);
      CHECK(run.stand.page() == "updates" && run.stand.focus() == "Back");
    };
    begin();
    run.key(ImGuiKey_GamepadFaceDown);
    CHECK(run.logged("cancels the update") && run.shows("Cancelled; nothing was changed") && run.stand.focus() == "Back" && run.has("Play"));
    again();
    begin();
    run.key(ImGuiKey_GamepadFaceRight);
    CHECK(run.times("setup: cancels the update") == 2 && run.stand.focus() == "Back" && run.stand.page() == "updates");
    again();
    begin();
    run.say({"update-fails"});
    run.frames(4);
    CHECK(run.stand.focus() == "Back" && cursor() != 0 && run.shows("the connection was lost"));
    again();
    begin();
    run.say({"exchanging"});
    run.frames(4);
    CHECK(run.stand.items().empty() && run.stand.pages()->exchange() == SetupExchange::None);   // (nobody wants to end)
    run.key(ImGuiKey_GamepadFaceRight);   // too late
    CHECK(run.times("setup: cancels the update") == 2 && run.stand.page() == "updates");
    run.say({"updated"});
    run.frames(4);
    CHECK(run.stand.focus() == "Restart now" && run.has("Quit") && !run.has("Play") && !run.has("Back"));
    run.key(ImGuiKey_Escape);   // no way back to a page with a "Play"
    CHECK(run.stand.page() == "updates");
    run.say({"add"});   // nor by a file that is dropped
    run.frames(3);
    CHECK(run.stand.page() == "updates");
    CHECK(run.to("Restart now"));   // (Escape took the cursor: an arrow brings it back)
    run.key(ImGuiKey_Enter);
    CHECK(run.logged("restarts") && run.stand.wants_quit);
  }
  {   // not waiting for an answer: back and there again, asked once; the answer comes while another page is up
    Run run({"updates"});
    run.key(ImGuiKey_Escape);
    CHECK(run.stand.page() == "setup");
    run.say({"up-to-date"});
    run.frames(3);
    CHECK(run.logged("update check: You are up to date") && run.stand.page() == "setup" && run.times("setup: asks for the newest release") == 1);
  }
  {   // a test presses them all
    Run run;
    run.say({"updates", "game", "newer", "installs-update", "restarts"});
    run.frames(8);
    run.say({"updated"});
    run.frames(8);
    CHECK(run.times("setup: restarts") == 1 && run.stand.wants_quit);
  }
}

// What the program asked at its start: the question, its three answers, and that nobody is asked a second time.
static void test_question() {
  const char* const asks = "setup: asks for the newest release";
  const char* const plays = "setup: play from ";
  const auto click = [](Run& run, const char* label) {
    for (const auto& item : run.stand.items())
      if (item.label == label) {
        ImGui::GetIO().AddMousePosEvent(item.middle.x, item.middle.y);
        break;
      }
    run.frames(2);
    ImGui::GetIO().AddMouseButtonEvent(0, true);
    run.frames(2);
    ImGui::GetIO().AddMouseButtonEvent(0, false);
    run.frames(3);
    ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    run.frames(1);
  };
  const auto press = [&](Run& run, const char* how, const char* label) {   // the cursor is on "Not now"
    if (std::string(how) == "mouse") return click(run, label);
    const bool pad = std::string(how) == "pad";
    const std::string to = label;
    if (to == "Yes, update") run.key(pad ? ImGuiKey_GamepadDpadLeft : ImGuiKey_LeftArrow);
    if (to == "Skip this version") run.key(pad ? ImGuiKey_GamepadDpadRight : ImGuiKey_RightArrow);
    CHECK(run.stand.focus() == to);
    run.key(pad ? ImGuiKey_GamepadFaceDown : ImGuiKey_Enter);
  };
  for (const char* how : {"pad", "keys", "mouse"}) {
    g_about = how;
    {   // no, and straight into the game
      Run run({"for-update", "newer"});
      CHECK(run.stand.focus() == "Not now" && run.stand.items().size() == 3);
      CHECK(!run.shows("previous version") && !run.shows("This version"));   // a host that does not keep it: no word of the old one
      press(run, how, "Not now");
      CHECK(run.stand.page() == "finished" && run.logged(plays) && !run.logged("skip") && !run.logged("installs"));
    }
    {   // never again
      Run run({"for-update", "newer"});
      press(run, how, "Skip this version");
      CHECK(run.stand.page() == "finished" && run.logged(plays) && run.times("setup: writes down to skip v0.2") == 1);
    }
    {   // yes: and nothing more has to be pressed
      Run run({"for-update", "newer"});
      press(run, how, "Yes, update");
      CHECK(run.times("setup: installs v0.2") == 1 && run.stand.focus() == "Cancel" && !run.stand.wants_quit);
      run.say({"exchanging"});
      run.frames(3);
      CHECK(!run.logged("restarts"));
      run.say({"updated"});
      run.frames(3);
      CHECK(run.times("setup: restarts") == 1 && run.stand.wants_quit && !run.logged(plays) && !run.logged("skip") && run.times(asks) == 0);
    }
  }
  g_about.clear();
  for (const ImGuiKey key : {ImGuiKey_GamepadFaceRight, ImGuiKey_Escape}) {   // B and Escape: not now
    Run run({"for-update", "newer"});
    run.key(key);
    CHECK(run.stand.page() == "finished" && run.logged(plays) && !run.logged("skip"));
  }
  {   // over a window that is up for another reason: that one is behind it, the question comes once, and GitHub is not asked again
    Run run({"first", "start", "newer"});
    run.key(ImGuiKey_Enter);
    CHECK(run.stand.page() == "setup" && run.stand.focus() == "Add a file..." && run.shows("v0.2 is out. This is v0.1."));
    for (int i = 0; i < 2; ++i) {
      CHECK(run.to("Check for updates"));
      run.key(ImGuiKey_Enter);
      CHECK(run.stand.page() == "updates" && run.stand.focus() == "Back" && run.shows("v0.2 is available (this is v0.1)") && run.has("Download and install"));
      run.key(ImGuiKey_Enter);
      CHECK(run.stand.page() == "setup");
    }
    CHECK(run.times(asks) == 0);
    CHECK(run.to("Check for updates"));
    run.key(ImGuiKey_Enter);
    CHECK(run.to("Download and install"));   // this way it restarts when he says so
    run.key(ImGuiKey_Enter);
    run.say({"exchanging", "updated"});
    run.frames(6);
    CHECK(run.stand.focus() == "Restart now" && !run.logged("restarts"));
  }
  {   // ... Damaged, and skipped there
    Run run({"damaged", "start", "newer"});
    CHECK(run.stand.page() == "updates");
    run.key(ImGuiKey_RightArrow);
    run.key(ImGuiKey_Enter);
    CHECK(run.stand.page() == "damaged" && run.stand.focus() == "Add your game files" && run.logged("writes down to skip v0.2"));
    run.key(ImGuiKey_Enter);
    CHECK(run.stand.page() == "setup" && !run.shows("v0.2 is out."));
  }
  {   // skipped before: no question and no line, and the page installs it on request
    Run run({"asked", "game", "start", "newer", "skipped"});
    CHECK(run.stand.page() == "setup" && !run.shows("v0.2 is out."));
    CHECK(run.to("Check for updates"));
    run.key(ImGuiKey_Enter);
    CHECK(run.shows("v0.2 is available") && run.to("Download and install") && run.times(asks) == 0);
    run.key(ImGuiKey_Enter);
    CHECK(run.logged("installs v0.2"));
  }
  for (const std::vector<std::string>& words : std::vector<std::vector<std::string>>{   // nothing to ask: the game starts
           {"for-update", "newer", "skipped"}, {"for-update", "newer", "by-hand"}, {"for-update", "no-download"}, {"for-update", "up-to-date"},
           {"for-update", "no-answer"}, {"for-update"}}) {
    g_about = words.back();
    Run run(words);
    CHECK(run.stand.page() == "finished" && run.times(here("setup: play from D:\\Games\\Stand-in\\game")) == 1);
  }
  g_about.clear();
  {   // the game cannot start after all: the page says why
    Run run({"for-update", "newer", "cannot-start"});
    run.key(ImGuiKey_Enter);
    CHECK(run.stand.page() == "damaged" && !run.logged(plays));
  }
  {   // where nothing is installed: no question, only the line, and the page says where to get it
    Run run({"asked", "game", "start", "newer", "by-hand"});
    CHECK(run.stand.page() == "setup" && run.shows("v0.2 is out. This is v0.1."));
    CHECK(run.to("Check for updates"));
    run.key(ImGuiKey_Enter);
    CHECK(run.shows("download the new version from the release page") && run.times(asks) == 0);
  }
  {   // the answer comes while the page Updates waits for it, and while another one is up: nothing moves, one request
    Run run({"first", "start"});
    CHECK(run.to("Check for updates"));
    run.key(ImGuiKey_Enter);
    CHECK(run.shows("Asking GitHub") && run.times(asks) == 0);
    run.say({"newer"});
    run.frames(4);
    CHECK(run.shows("v0.2 is available") && run.has("Download and install") && run.stand.focus() == "Back" && run.times(asks) == 0);
    Run other({"first", "start"});
    other.key(ImGuiKey_RightArrow);
    other.say({"newer"});
    other.frames(4);
    CHECK(other.stand.page() == "setup" && other.stand.focus() == "Add a folder..." && other.shows("v0.2 is out. This is v0.1."));
  }
  {   // no answer at the start: the button asks as ever, and so does the page that waited
    Run run({"first", "start", "no-answer"});
    CHECK(run.stand.page() == "setup" && run.times(asks) == 0);
    CHECK(run.to("Check for updates"));
    run.key(ImGuiKey_Enter);
    CHECK(run.times(asks) == 1);
    Run waits({"first", "start"});
    CHECK(waits.to("Check for updates"));
    waits.key(ImGuiKey_Enter);
    waits.say({"no-answer"});
    waits.frames(4);
    CHECK(waits.times(asks) == 1 && waits.shows("there is no connection"));
  }
  {   // a release whose files are not there yet: not a word of it, and the button asks anew and sees them when they have come
    Run run({"first", "start", "no-download"});
    CHECK(run.stand.page() == "setup" && !run.shows("v0.2 is out.") && run.times(asks) == 0);
    run.say({"newer"});
    CHECK(run.to("Check for updates"));
    run.key(ImGuiKey_Enter);
    CHECK(run.times(asks) == 1 && run.has("Download and install"));
    Run by_hand({"first", "start", "no-download", "by-hand"});   // where nothing is installed it makes no difference
    CHECK(by_hand.shows("v0.2 is out. This is v0.1."));
  }
  {   // up to date: shown without a question to GitHub, until the player wants to know it anew
    Run run({"first", "start", "up-to-date"});
    CHECK(run.to("Check for updates"));
    run.key(ImGuiKey_Enter);
    CHECK(run.shows("You are up to date") && run.stand.focus() == "Check again" && run.times(asks) == 0);
    run.key(ImGuiKey_Enter);
    CHECK(run.times(asks) == 1);
  }
  {   // the player asked for the page Updates: no question, and no second request
    Run run({"updates", "start", "newer"});
    CHECK(run.stand.page() == "updates" && run.stand.focus() == "Back" && run.has("Download and install") && run.times(asks) == 0);
  }
  {   // a launcher updates the game: what the start found is not looked at
    Run run({"asked", "game", "start", "newer", "launcher"});
    CHECK(run.stand.page() == "setup" && !run.shows("v0.2 is out."));
  }
  {   // yes, then cancelled; and yes, then the window is closed while files are replaced: nothing is started by itself
    Run run({"for-update", "newer", "says-yes"});
    run.frames(3);
    run.key(ImGuiKey_Escape);
    CHECK(run.shows("Cancelled; nothing was changed") && run.stand.focus() == "Back" && run.has("Play") && !run.logged("restarts"));
    for (const bool drawn : {true, false}) {
      Run closed({"for-update", "newer", "says-yes"});
      closed.frames(3);
      closed.say({"exchanging"});
      closed.stand.pages()->will_close(true);
      CHECK(closed.stand.pages()->exchange() == SetupExchange::GoesOn);
      closed.say({"updated"});
      if (drawn) closed.frames(2);
      CHECK(closed.stand.pages()->exchange() == SetupExchange::Done);
      closed.frames(3);
      CHECK(!closed.logged("restarts") && !closed.stand.wants_quit);
    }
  }
  {   // the words: filled in, and one of them the game's own
    CHECK(setup_update_notice("v1.3.7", "1.3.6") == "v1.3.7 is out (this is v1.3.6). Settings, Updates says where to get it.");
    SetupWords own;
    own.update_notice = "{tag}!";
    CHECK(setup_update_notice("v1.3.7", "1.3.6", own) == "v1.3.7!");
    Run run;
    run.stand.host().words.question = "{name} {tag} for {version}?";
    run.stand.host().words.not_now = "Later";
    run.say({"for-update", "newer"});
    run.frames(3);
    CHECK(run.shows("Stand-in Game v0.2 for 0.1?") && run.stand.focus() == "Later" && run.has("Yes, update"));
  }
}

// The program wants to end: it waits only while its files are being replaced, and a second wish is never refused.
static void test_ending() {
  using Exchange = SetupExchange;
  const auto wish = [](Run& run) {   // what a program does that was asked to end
    run.stand.pages()->will_close(true);
    return run.stand.pages()->exchange();
  };
  const char* const cancels = "setup: cancels the update";
  {   // no update at all, and while GitHub is being asked
    Run run({"updates"});
    CHECK(wish(run) == Exchange::None && wish(run) == Exchange::None && run.times(cancels) == 0);
  }
  for (const char* stage : {"download", "checking", "unpacking"}) {   // cancelled, and it ends; also if it does not at once
    g_about = stage;
    Run run({"updates", "newer", "installs-update"});
    run.frames(4);
    run.say({stage});
    run.frames(1);
    CHECK(run.stand.pages()->exchange() == Exchange::None && run.times(cancels) == 0);   // nobody wants to end
    CHECK(wish(run) == Exchange::None && run.times(cancels) == 1);
    CHECK(wish(run) == Exchange::None);   // the updater's answer has come meanwhile
    run.frames(4);
    CHECK(run.shows("Cancelled; nothing was changed") && wish(run) == Exchange::None && run.times(cancels) == 1);
  }
  g_about.clear();
  for (const bool drawn : {true, false}) {   // while files are replaced, and that fails: seen by a picture first, or by the question
    Run run({"updates", "newer", "installs-update"});
    run.frames(4);
    run.say({"exchanging"});
    if (drawn) run.frames(1);
    CHECK(run.stand.pages()->exchange() == Exchange::None && !run.shows("closes by itself"));
    CHECK(wish(run) == Exchange::GoesOn && run.shows("closes by itself") && run.times(cancels) == 0);
    CHECK(run.stand.pages()->exchange() == Exchange::GoesOn && wish(run) == Exchange::GoesOn);
    run.say({"unpacking"});   // putting things back: it is not over
    CHECK(run.stand.pages()->exchange() == Exchange::GoesOn && run.times(cancels) == 0);
    run.say({"update-fails"});
    if (drawn) run.frames(1);
    CHECK(run.stand.pages()->exchange() == Exchange::Failed);
    run.frames(4);
    CHECK(run.stand.focus() == "Back" && run.shows("the connection was lost"));
    CHECK(run.stand.pages()->exchange() == Exchange::None);
    CHECK(wish(run) == Exchange::None && wish(run) == Exchange::None);   // the second wish
  }
  {   // ... and that works
    Run run({"updates", "newer", "installs-update"});
    run.frames(4);
    run.say({"exchanging"});
    CHECK(wish(run) == Exchange::GoesOn);
    run.say({"updated"});
    CHECK(run.stand.pages()->exchange() == Exchange::Done && run.stand.pages()->exchange() == Exchange::None);
    CHECK(wish(run) == Exchange::None);
  }
  {   // the files' turn comes in the same moment as the wish: no "can end" for the sake of a cancel that is too late
    SetupUpdateStep step;
    step.stage = SetupUpdateStep::Stage::Unpack;
    SetupHost host;
    host.title = "Too late";
    host.open_updates = true;
    host.updates.check = [] {};
    host.updates.checked = [](SetupRelease& r) { r.state = SetupRelease::State::Newer, r.installable = true; return true; };
    host.updates.install = [](const SetupRelease&) {};
    host.updates.step = [&] { return step; };
    host.updates.cancel = [&] { step.stage = SetupUpdateStep::Stage::Exchange; };
    host.updates.installed = [](SetupUpdateResult&) { return false; };
    host.test_press = [](const char* button) { return std::string(button) == "install"; };
    SetupPages pages(std::move(host));
    for (int i = 0; i < 4; ++i) picture([&](ImVec2 display, ImFont*) { pages.draw(display); });
    pages.will_close(true);
    CHECK(pages.exchange() == Exchange::GoesOn);
    pages.will_close(false);
    CHECK(pages.exchange() == Exchange::None);
  }
  for (const char* end : {"update-fails", "updated", "cancelled"}) {   // it was over before, and the page says so: the first wish does it
    g_about = end;
    Run run({"updates", "newer", "installs-update"});
    run.frames(4);
    if (std::string(end) == "cancelled") run.key(ImGuiKey_GamepadFaceRight);
    else run.say({"exchanging", end});
    run.frames(4);
    CHECK(run.stand.pages()->exchange() == Exchange::None && wish(run) == Exchange::None && wish(run) == Exchange::None);
  }
  {   // his own "Cancel", and the window closed before the updater's answer was taken
    Run run({"updates", "newer", "installs-update"});
    run.frames(4);
    ImGui::GetIO().AddKeyEvent(ImGuiKey_GamepadFaceRight, true);
    run.frames(1);
    CHECK(run.times(cancels) == 1 && wish(run) == Exchange::None);
    ImGui::GetIO().AddKeyEvent(ImGuiKey_GamepadFaceRight, false);
    run.frames(3);
  }
  g_about.clear();
}

// What is under the cursor goes away, without the page's going with it.
static void test_vanished_buttons() {
  const ImGuiContext& g = *ImGui::GetCurrentContext();
  {   // the rows of the list, one by one, by the pad
    Run run({"first", "files"});
    run.key(ImGuiKey_GamepadDpadUp);
    CHECK(run.stand.focus() == "the list");
    run.key(ImGuiKey_GamepadFaceDown);
    CHECK(run.stand.focus() == "Remove");
    run.key(ImGuiKey_GamepadFaceDown);
    run.frames(4);
    CHECK(cursor() != 0 && g.NavIdIsAlive);
    for (int i = 0; i < 4 && run.has("Remove"); ++i) {
      CHECK(run.stand.focus() == "Remove");   // the next one
      run.key(ImGuiKey_GamepadFaceDown);
      run.frames(4);
      CHECK(cursor() != 0 && g.NavIdIsAlive);
    }
    CHECK(!run.has("Remove") && run.has("Install"));   // what the drop folder holds stays on the list
    CHECK(run.stand.focus() == "Add");                 // never on "Install": another press must not begin it
    run.key(ImGuiKey_GamepadFaceDown);
    CHECK(run.stand.page() == "setup");
    CHECK(run.to("Install"));
  }
  {   // the last row first: the cursor goes to the one before it, which can also be left and gone to again
    Run run({"first", "files"});
    run.key(ImGuiKey_UpArrow);
    run.key(ImGuiKey_Enter);
    run.key(ImGuiKey_DownArrow);
    run.key(ImGuiKey_Enter);
    run.frames(6);
    CHECK(run.has("Remove") && run.stand.focus() == "Remove" && cursor() != 0);
    run.key(ImGuiKey_Escape);
    CHECK(run.stand.focus() == "the list");
    run.key(ImGuiKey_Enter);
    run.frames(6);
    CHECK(run.stand.focus() == "Remove");
    run.key(ImGuiKey_Enter);
    CHECK(!run.has("Remove"));
  }
  {   // the only source, which the player added himself
    Run run({"first"});
    run.say({"add"});
    run.frames(3);
    CHECK(run.stand.focus() == "Add a file...");   // (a list that has grown does not move the cursor)
    for (int i = 0; i < 4 && run.stand.focus() != "the list"; ++i) run.key(ImGuiKey_DownArrow);
    CHECK(run.stand.focus() == "the list");
    run.key(ImGuiKey_Enter);
    CHECK(run.stand.focus() == "Remove");
    run.key(ImGuiKey_Enter);
    run.frames(6);
    CHECK(run.shows("Nothing to read yet.") && cursor() != 0 && g.NavIdIsAlive);
    const std::string on = run.stand.focus();
    CHECK(!on.empty());
  }
  {   // "Play", while the page Setup is up: the game turns out not to start, and is put right
    Run run({"asked", "game", "cannot-start"});
    CHECK(run.to("Play"));
    run.key(ImGuiKey_Enter);
    CHECK(run.stand.page() == "damaged" && run.stand.focus() == "Add your game files" && !run.has("Play") && !run.logged("play from"));
    run.say({"look-again"});   // (why_not and whole are two questions: the made-up game says yes to the second)
    run.frames(4);
    CHECK(run.stand.page() == "setup" && run.has("Play") && cursor() != 0);
  }
  {   // the page Damaged: still so, then put right by hand while the window is up
    Run run({"damaged"});
    run.say({"look-again"});
    run.frames(3);
    CHECK(run.stand.page() == "damaged");
    run.say({"put-right", "look-again"});
    run.frames(4);
    CHECK(run.stand.page() == "setup" && run.has("Play") && run.logged("the game's files are whole again"));
    for (const bool damaged : {true, false}) {   // who says that it is damaged has read the files: they are not read again for that
      int asked = 0;
      bool whole = !damaged;
      SetupHost host;
      host.title = "Read once";
      host.reason = SetupReason::Asked;
      if (damaged) host.damaged = "One of its files is damaged.";
      host.has_game = [](const std::filesystem::path&) { return true; };
      host.whole = [&](const std::filesystem::path&) { ++asked; return whole; };
      host.play = [](const std::filesystem::path&) {};
      SetupPages pages(std::move(host));
      for (int i = 0; i < 3; ++i) picture([&](ImVec2 display, ImFont*) { pages.draw(display); });
      CHECK(asked == (damaged ? 0 : 1) && (pages.page() == SetupPages::Page::Damaged) == damaged);
      pages.look_again();
      CHECK(asked == 1 && (pages.page() == SetupPages::Page::Damaged) == damaged);   // asked now, and still so
      whole = true;
      pages.look_again();
      CHECK(asked == (damaged ? 2 : 1) && pages.page() == SetupPages::Page::Setup);
    }
    {   // a host that cannot say whether the files are whole: coming back to the window does not take the reason away
      std::vector<std::string> lines;
      SetupHost host;
      host.title = "No second look";
      host.reason = SetupReason::Asked;
      host.damaged = "One of its files is damaged.";
      host.has_game = [](const std::filesystem::path&) { return true; };
      host.why_not = [](const std::filesystem::path&) { return std::string("One of its files is damaged."); };
      host.play = [](const std::filesystem::path&) {};
      host.log = [&lines](const std::string& line) { lines.push_back(line); };
      SetupPages pages(std::move(host));
      for (int i = 0; i < 3; ++i) picture([&](ImVec2 display, ImFont*) { pages.draw(display); });
      CHECK(pages.page() == SetupPages::Page::Damaged);
      pages.look_again();
      for (int i = 0; i < 3; ++i) picture([&](ImVec2 display, ImFont*) { pages.draw(display); });
      CHECK(pages.page() == SetupPages::Page::Damaged);
      bool said_whole = false;
      for (const std::string& line : lines) said_whole = said_whole || line.find("whole again") != std::string::npos;
      CHECK(!said_whole);
    }
    {   // the same host on Setup, after a "Play" that was refused: "Play" is there again, and no word of files that nobody has read
      std::vector<std::string> lines, labels;
      std::string focus;
      SetupHost host;
      host.title = "Refused";
      host.reason = SetupReason::Asked;
      host.has_game = [](const std::filesystem::path&) { return true; };
      host.why_not = [](const std::filesystem::path&) { return std::string("One of its files is damaged."); };
      host.play = [](const std::filesystem::path&) {};
      host.log = [&](const std::string& line) { lines.push_back(line); };
      host.drawn = [&](const std::string& label, bool, bool) {
        labels.push_back(label);
        if (ImGui::IsItemFocused()) focus = label;
      };
      SetupPages pages(std::move(host));
      const auto frames = [&](int n) {
        for (int i = 0; i < n; ++i) {
          labels.clear();
          focus.clear();
          picture([&](ImVec2 display, ImFont*) { pages.draw(display); });
        }
      };
      const auto key = [&](ImGuiKey k) {
        ImGui::GetIO().AddKeyEvent(k, true);
        frames(2);
        ImGui::GetIO().AddKeyEvent(k, false);
        frames(3);
      };
      const auto offers_play = [&] { return std::count(labels.begin(), labels.end(), "Play") == 1; };
      frames(3);
      CHECK(offers_play());
      for (const ImGuiKey k : {ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow})
        for (int i = 0; i < 6 && focus != "Play"; ++i) key(k);
      CHECK(focus == "Play");
      key(ImGuiKey_Enter);
      CHECK(pages.page() == SetupPages::Page::Damaged && focus == "Add your game files");
      key(ImGuiKey_Enter);
      CHECK(pages.page() == SetupPages::Page::Setup && !offers_play());
      pages.look_again();
      frames(3);
      CHECK(pages.page() == SetupPages::Page::Setup && offers_play());
      CHECK(std::none_of(lines.begin(), lines.end(), [](const std::string& l) { return l.find("whole again") != std::string::npos; }));
    }
    Run drop({"damaged"});   // a file dropped there goes onto the list
    drop.say({"add"});
    drop.frames(4);
    CHECK(drop.stand.page() == "setup" && drop.stand.focus() == "Install");
    Run quits({"damaged"});
    quits.key(ImGuiKey_GamepadFaceRight);
    CHECK(quits.stand.wants_quit);
  }
}

static void test_choosing_and_typing() {
  {
    Run run({"first", "chooser-waits"});
    run.key(ImGuiKey_RightArrow);
    run.key(ImGuiKey_Enter);
    CHECK(run.logged("choose a folder: Pick the folder that holds your game files"));
    CHECK(!run.has("Add a file...") && !run.has("the path") && run.has("Quit"));
    run.say({"chooser-closed"});
    run.frames(3);
    CHECK(run.has("Add a file...") && run.shows("Nothing to read yet."));
    run.key(ImGuiKey_LeftArrow);
    run.key(ImGuiKey_Enter);
    run.frames(3);
    CHECK(run.logged("choose a file: Pick your Stand-in Game package (or an archive holding it)") && run.shows("0123456789ABCDEF  (1.2 GB)"));
  }
  Run run({"first"});
  run.key(ImGuiKey_DownArrow);
  CHECK(run.stand.focus() == "the path");
  run.key(ImGuiKey_Enter);
  ImGui::GetIO().AddInputCharactersUTF8("  \"D:\\some file\"  ");
  run.frames(2);
  run.key(ImGuiKey_Enter);
  CHECK(run.logged("added source D:\\some file") && run.shows("D:\\some file  (1.2 GB)"));
}

static void test_words() {
  const std::vector<std::pair<std::string, std::string>> values = {{"a", "one"}, {"b", ""}, {"c", "{a}"}};
  CHECK(setup_fill("{a} and {a}", values) == "one and one");
  CHECK(setup_fill("the game ({b}) into", values) == "the game into");
  CHECK(setup_fill("the game ({a}) into", values) == "the game (one) into");
  CHECK(setup_fill("({b})", values) == "" && setup_fill("x{b}y", values) == "xy");
  CHECK(setup_fill("{c}", values) == "{a}");   // once only: a folder may be called like that
  CHECK(setup_fill("{other} {a", values) == "{other} {a" && setup_fill("{{a}", values) == "{one" && setup_fill("", values).empty());

  Run run;
  run.stand.host().words.install = "Copy {name}";   // one sentence of the game's own, the others stay
  run.stand.host().words.damaged_own_change = "If you changed it yourself, say so.";
  run.stand.host().size.clear();
  run.stand.host().install_root = here("D:\\{name}");
  run.say({"asked", "damaged-game", "files", "in-place"});
  run.frames(3);
  CHECK(run.stand.focus() == "Copy Stand-in Game" && run.has("Play from where it is"));
  CHECK(run.shows("install them. If you changed it yourself, say so."));
  CHECK(run.shows("Install copies the game into {name} and plays from there."));
}

// The pages go in the middle of an install, at any step of it: the worker has been waited for when they are gone.
static void test_worker() {
  for (int after = 0; after < 66; after += after < 12 ? 1 : 9) {
    std::vector<std::string> log;
    {
      SetupStand stand(log);
      stand.say("first");
      stand.say("files");
      const auto draw = [&](int n) {
        for (int i = 0; i < n; ++i) picture([&](ImVec2 display, ImFont* font) { stand.draw(display, font); });
      };
      draw(3);
      ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true);
      draw(1);
      ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, false);
      draw(after);
      g_about = std::to_string(after) + " pictures into the install";
      CHECK(stand.page() == "working" && !stand.worker_gone());   // one was begun, and it runs
    }
    picture([](ImVec2, ImFont*) {});
    CHECK(std::count(log.begin(), log.end(), "setup: a worker was left behind") == 0);
  }
  g_about.clear();
  {   // one that says a lot and is through without waiting for a picture: its result is taken whole
    constexpr int kLines = 250;
    bool remembered = false;
    SetupHost host;
    host.title = "Quick";
    host.auto_source = "anything";
    host.stay_on_result = true;
    host.install = [](const std::vector<std::filesystem::path>&, bool, SetupProgress& progress) {
      SetupResult result;
      for (int i = 1; i <= kLines; ++i) {
        progress.line("line " + std::to_string(i));
        progress.fraction(float(i) / kLines);
        result.lines.push_back({Tone::Normal, "result " + std::to_string(i)});
      }
      result.kind = SetupResult::Kind::Ok;
      result.remember = SetupResult::Remember::Clear;
      return result;
    };
    host.has_game = [](const std::filesystem::path&) { return true; };
    host.play = [](const std::filesystem::path&) {};
    host.remember_game = [&](const std::filesystem::path& root) { remembered = root.empty(); };
    SetupPages pages(std::move(host));
    const auto draw = [&](ImVec2 display, ImFont*) { pages.draw(display); };
    for (int i = 0; i < 2000 && pages.page() != SetupPages::Page::Done; ++i) {
      picture(draw);
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    picture(draw, true);
    CHECK(pages.page() == SetupPages::Page::Done && remembered && g_text.find("Ready to play.") != std::string::npos);
    CHECK(g_text.find("result " + std::to_string(kLines)) != std::string::npos);
  }
  // A worker that does not wait for the pictures and talks all the time, and hosts that answer with nothing: cancelled, or let go of.
  // Every fourth round is let go of when the worker is surely inside, the others as it comes, also before it has begun.
  for (int round = 0; round < 40; ++round) {
    std::atomic<int> inside{0}, lines{0};
    SetupHost host;
    host.title = "Alone";
    host.pick_font = [](ImVec2 display) { return pick_font(g_fonts.data(), (int)g_fonts.size(), display, TextSize::Normal); };
    host.auto_source = "anything";
    host.install = [&](const std::vector<std::filesystem::path>&, bool, SetupProgress& progress) {
      ++inside;
      while (!progress.cancel) {
        progress.line("line " + std::to_string(++lines));
        progress.item("item");
        progress.fraction(0.5f);
      }
      --inside;
      SetupResult result;
      result.kind = SetupResult::Kind::Cancelled;   // and no word about it
      return result;
    };
    std::vector<std::string> said;
    host.log = [&](const std::string& line) { said.push_back(line); };
    auto pages = std::make_unique<SetupPages>(std::move(host));
    for (int i = 0; i < 3 + round % 7; ++i) picture([&](ImVec2 display, ImFont*) { pages->draw(display); });
    if (round % 4 == 0) {
      for (int i = 0; i < 2000 && inside == 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
      CHECK(inside == 1);
    }
    if (round % 2) {
      ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, true);
      for (int i = 0; i < 2000 && pages->page() != SetupPages::Page::Done; ++i) {
        picture([&](ImVec2 display, ImFont*) { pages->draw(display); });
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
      ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, false);
      CHECK(pages->page() == SetupPages::Page::Done && std::count(said.begin(), said.end(), "install finished: cancelled (Cancelled.)") == 1);
    }
    pages.reset();
    CHECK(inside == 0);
    picture([](ImVec2, ImFont*) {});
  }
}

// A host that gives next to nothing: what is missing is not offered, and nothing falls over. The disk is looked at for real.
static void test_bare_host(const char* self) {
  SetupHost host;
  host.title = "Bare";
  host.reason = SetupReason::Asked;
  std::vector<std::string> labels, said;
  host.drawn = [&](const std::string& label, bool, bool) { labels.push_back(label); };
  host.log = [&](const std::string& line) { said.push_back(line); };
  SetupPages pages(std::move(host));
  const auto frames = [&](int n, bool text = false) {
    for (int i = 0; i < n; ++i) {
      labels.clear();
      picture([&](ImVec2 display, ImFont*) { pages.draw(display); }, text);
    }
  };
  frames(3);
  CHECK((labels == std::vector<std::string>{"the path", "Add", "the list", "Install", "Quit"}));
  std::error_code ec;
  const std::filesystem::path file = std::filesystem::absolute(self, ec), folder = file.parent_path();
  pages.add_source(file);
  pages.add_source(folder);
  frames(3, true);
  CHECK(g_text.find("MB)") != std::string::npos || g_text.find("KB)") != std::string::npos);
  CHECK(g_text.find("(folder)") != std::string::npos);
  pages.add_source(folder / "no such file");
  frames(1, true);
  CHECK(g_text.find("Not found: ") != std::string::npos);
  pages.add_source(folder);
  frames(1, true);
  CHECK(g_text.find("is in the list already.") != std::string::npos);
  for (const ImGuiKey key : {ImGuiKey_DownArrow, ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_Enter}) {   // "Install", and there is no install
    ImGui::GetIO().AddKeyEvent(key, true);
    frames(2);
    ImGui::GetIO().AddKeyEvent(key, false);
    frames(2);
  }
  for (int i = 0; i < 200 && pages.page() != SetupPages::Page::Done; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    frames(1);
  }
  frames(2, true);
  CHECK(pages.page() == SetupPages::Page::Done && g_text.find("The install stopped.") != std::string::npos);
  CHECK(pages.exchange() == SetupExchange::None && !pages.finished());
  pages.look_again();
}

// Nothing but the letters is drawn with: no texture is asked for, and none is used that was not there before.
static void test_no_texture() {
  const ImTextureID letters = ImGui::GetIO().Fonts->TexRef.GetTexID();
  const int before = ImGui::GetPlatformIO().Textures.Size;
  const ImTextureData* const data = ImGui::GetIO().Fonts->TexData;
  for (const State& state : kStates) {
    g_about = state.name;
    Run run;
    bring_up(run, state);
    CHECK(ImGui::GetPlatformIO().Textures.Size == before && ImGui::GetIO().Fonts->TexData == data);
    bool only_letters = true;
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
      for (const ImDrawCmd& cmd : list->CmdBuffer) only_letters = only_letters && cmd.GetTexID() == letters;
    CHECK(only_letters);
  }
  g_about.clear();
}

// The four primary window sizes, at Normal: nothing of a foot is cut off, and the cursor is where it is at the first one.
static void test_sizes() {
  for (const ImVec2 display : {ImVec2(1920, 1080), ImVec2(3440, 1440), ImVec2(3840, 2160)}) {
    g_display = display;
    for (const State& state : kStates) {
      g_about = std::string(state.name) + " at " + std::to_string((int)display.x);
      Run run;
      bring_up(run, state);
      CHECK(run.stand.all_buttons_seen() && run.stand.focus() == state.cursor && run.stand.page() == state.page);
    }
  }
  g_display = ImVec2(1280, 800);
  g_about.clear();
}

// A state of the page Updates becomes another one: the buttons of the new one are there in its first picture, and whole.
static void test_buttons_in_every_picture() {
  struct Change {
    std::vector<std::string> words, then;
    const char* button;
  };
  const std::vector<Change> changes = {
      {{"updates", "game"}, {"newer"}, "Download and install"},
      {{"updates", "game"}, {"up-to-date"}, "Check again"},
      {{"updates", "game"}, {"no-answer"}, "Check again"},
      {{"updates", "game"}, {"no-download"}, "Open the release page"},
      {{"updates", "game", "start"}, {"newer"}, "Download and install"},
      {{"updates", "newer", "installs-update"}, {"update-fails"}, "Back"},
      {{"updates", "newer", "installs-update"}, {"exchanging", "updated"}, "Restart now"}};
  for (const ImVec2 display : {ImVec2(1280, 800), ImVec2(1920, 1080), ImVec2(3440, 1440), ImVec2(3840, 2160)})
    for (const TextSize size : {TextSize::Normal, TextSize::Large})
      for (const Change& change : changes) {
        g_display = display;
        g_size = size;
        g_about = std::string(change.button) + " at " + std::to_string((int)display.x);
        Run run(change.words);
        run.frames(6);
        for (const auto& word : change.then) {
          run.say({word});
          for (int i = 0; i < 6; ++i) {
            run.frames(1);
            if (word == "exchanging") continue;   // (it has no button)
            CHECK(run.has(change.button) && run.stand.all_buttons_seen());
            for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
              if (w->WasActive && std::strstr(w->Name, "##setup_pages")) CHECK(!w->Hidden);
          }
        }
      }
  g_display = ImVec2(1280, 800);
  g_size = TextSize::Normal;
  g_about.clear();
}

// The page Setup with more or fewer lines: where it is higher than its room, then by a line of text at least. For less than that the
// list gives way, and there is no scroll bar.
static void test_no_bar_for_a_sliver() {
  int whole = 0, scrolls = 0;
  for (const ImVec2 display : {ImVec2(1280, 800), ImVec2(1920, 1080), ImVec2(3440, 1440), ImVec2(3840, 2160)})
    for (const TextSize size : {TextSize::Normal, TextSize::Large})
      for (const std::vector<std::string>& why : std::vector<std::vector<std::string>>{
               {"first"}, {"missing", "game"}, {"missing", "damaged-game"}, {"new-files", "game"}})
        for (int lines = 0; lines < 16; ++lines) {
          std::vector<std::string> words = why;
          words.push_back("files");
          if (lines & 1) words.push_back("in-place");
          if (lines & 2) words.push_back("old-saves");
          if (lines & 4) words.push_back("launcher");
          g_display = display;
          g_size = size;
          g_about.clear();
          for (const auto& word : words) g_about += word + " ";
          g_about += (lines & 8 ? "and a status at " : "at ") + std::to_string((int)display.x) + (size == TextSize::Large ? ", large" : "");
          Run run(words);
          if (lines & 8) run.say({"add-nothing"});
          run.frames(4);
          const std::string page = std::string(SetupStand::kTitle) + "##setup_pages/page_";
          for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows) {
            if (!w->WasActive || std::strncmp(w->Name, page.c_str(), page.size()) != 0) continue;
            if (std::strstr(w->Name, "##sources")) {
              CHECK(w->InnerRect.GetHeight() >= w->FontRefSize + 2.0f * w->WindowPadding.y);   // a row can be read
              continue;
            }
            const float over = w->ScrollMax.y;
            CHECK(over == 0.0f || over >= w->FontRefSize);
            if (over > 0.0f && over < w->FontRefSize) std::printf("     %.0f px\n", over);
            ++(over > 0.0f ? scrolls : whole);
          }
        }
  CHECK(whole > 0 && scrolls > 0 && whole + scrolls == 4 * 2 * 4 * 16);
  g_display = ImVec2(1280, 800);
  g_size = TextSize::Normal;
  g_about.clear();
}

int main(int, char** argv) {
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.LogFilename = nullptr;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
  io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
  ImGui::StyleColorsDark();
  g_fonts = add_fonts(*io.Fonts);
  unsigned char* px = nullptr;
  int w = 0, h = 0;
  io.Fonts->GetTexDataAsRGBA32(&px, &w, &h);
  io.Fonts->SetTexID((ImTextureID)0x1234);
  test_words();
  test_every_state();
  test_where_play_is();
  test_install();
  test_update();
  test_question();
  test_ending();
  test_vanished_buttons();
  test_buttons_in_every_picture();
  test_no_bar_for_a_sliver();
  test_choosing_and_typing();
  test_worker();
  test_bare_host(argv[0]);
  test_no_texture();
  test_sizes();
  test_every_button_by({"pad", ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadFaceDown});
  test_every_button_by({"keys", ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_Enter});
  ImGui::DestroyContext();
  std::printf("%d checks, %d failed\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
