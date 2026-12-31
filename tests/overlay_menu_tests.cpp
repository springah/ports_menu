// Tests for rexglue/src/overlay_menu.cpp over tests/fake_sdk: the menu's dialog on the overlay while a notice is up, who hears
// the window then, the calls for notices, and when the achievements' icons are asked for. The window, the drawer, the renderer's
// lock and the UI thread are stand-ins on one thread, and so is the reader of the devices (below): what the SDK's own do is not
// tested here.
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h"

#include <rex/logging.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/window.h>

#include "ports_menu_rexglue/achievements_page.h"
#include "ports_menu_rexglue/input_reader.h"
#include "ports_menu_rexglue/keys_page.h"
#include "ports_menu_rexglue/overlay_menu.h"

static int g_checks = 0, g_fails = 0;
#define CHECK(cond)                                               \
  do {                                                            \
    ++g_checks;                                                   \
    if (!(cond)) {                                                \
      ++g_fails;                                                  \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
    }                                                             \
  } while (0)

// The parts of the library that need the SDK for real: nothing is held, and the window has the size it has.
namespace pmenu::rexglue {
bool ScriptedRun() { return false; }
std::string KeyName(ImGuiKey key) { return ImGui::GetKeyName(key); }

InputReader::InputReader(rex::ui::Window* window, std::vector<std::string> binds) : window_(window), window_binds_(std::move(binds)) {}
InputReader::~InputReader() = default;
bool InputReader::HasNews() const { return false; }
RawInput InputReader::Read(rex::input::InputSystem*) { return RawInput(); }
void InputReader::FeedMouse(ImGuiIO&, float) {}
void InputReader::StartMouse() {}
void InputReader::TapKey(rex::ui::KeyEvent&, bool) {}
void InputReader::OnKeyDown(rex::ui::KeyEvent&) {}
void InputReader::OnKeyUp(rex::ui::KeyEvent&) {}
void InputReader::OnMouseDown(rex::ui::MouseEvent&) {}
void InputReader::OnMouseUp(rex::ui::MouseEvent&) {}
void InputReader::OnMouseMove(rex::ui::MouseEvent&) {}
void InputReader::OnMouseWheel(rex::ui::MouseEvent&) {}
void InputReader::OnLostFocus(rex::ui::UISetupEvent&) {}
void InputReader::OnClosing(rex::ui::UIEvent&) {}

WindowSize::WindowSize(std::function<void(std::function<void()>)> later, const std::string&) : later_(std::move(later)) {}
void WindowSize::Set(const std::string&) {}
void WindowSize::Follow(uint32_t, uint32_t, bool) {}
std::string WindowSize::Help() const { return std::string(); }
bool WindowSize::TakeShortfall(std::string&) { return false; }
}  // namespace pmenu::rexglue

using namespace pmenu;
using namespace pmenu::rexglue;

// Somebody else's dialog, with a window of its own or without.
class OtherDialog final : public rex::ui::ImGuiDialog {
 public:
  OtherDialog(rex::ui::ImGuiDrawer* drawer, bool window, ImGuiWindowFlags flags = 0)
      : ImGuiDialog(drawer), window_(window), flags_(flags) {}

 private:
  void OnDraw(ImGuiIO&) override {
    if (!window_) return;
    ImGui::Begin("Somebody else's", nullptr, flags_);
    ImGui::End();
  }
  bool window_;
  ImGuiWindowFlags flags_;
};

enum class Icons { NoPage, NotHandedOver, HandedOver };

struct Game {
  explicit Game(Icons icons = Icons::NoPage) : awards(icons != Icons::NoPage) {
    fake_log.clear();
    OverlayHost host;
    if (icons == Icons::HandedOver) {
      host.achievement_icon = [this](const rex::system::AchievementInfo& a) {
        CHECK(in_prepare && !drawer.fake_drawing);   // a texture is made here: never inside the overlay's pass, nor in Frame
        asked.push_back(a.id);
        return without.count(a.id) != 0 ? ImTextureID_Invalid : TextureOf(a.id);
      };
    }
    for (uint32_t id = 101; id <= 120; ++id) {
      rex::system::AchievementInfo a;
      a.id = id;
      a.label = "Award " + std::to_string(id);
      a.description = "Done.";
      a.unachieved_description = "To do.";
      a.gamerscore = 10;
      manager.fake_list.push_back(std::move(a));
    }
    host.window = &window;
    host.drawer = &drawer;
    host.later = [this](std::function<void()> f) { ui.push_back(std::move(f)); };
    host.between_draws = [this](const std::function<void()>& f) {
      ++tries;
      std::this_thread::sleep_for(std::exchange(stall, std::chrono::milliseconds(0)));
      if (busy > 0) {
        --busy;
        return false;
      }
      f();
      return true;
    };
    host.quit = [](const char*) {};
    host.text_size = [this] { return text_size; };
    host.input = [this] {   // Frame asks for it under the menu's lock
      if (in_frame) std::exchange(in_frame, nullptr)();
      return nullptr;
    };
    menu = std::make_unique<OverlayMenu>(std::move(host));
  }
  void set_up() {
    menu->SetUp({}, SettingsFile(), [this](Menu& m) {
      m.add_category("One", [] { return std::vector<Row>(); });
      // not yet, though the menu is there: from this thread, and from another, which does not wait for SetUp
      CHECK(menu->NoticeKeep(NoticeAt::BottomLeft, "too early") == 0);
      std::thread([this] {
        CHECK(menu->NoticeIn(NoticeAt::TopLeft, "too early") == 0 && !menu->NoticeText(1, "too early"));
      }).join();
      CHECK(!m.wants_draw());
      if (awards) m.add_page("Achievements", MakeAchievementsPage("Achievements", [this] { return running ? &manager : nullptr; }));
    });
  }
  static ImTextureID TextureOf(uint32_t id) { return (ImTextureID)(0x1000 + id); }   // drawn by nobody here
  // what the renderer does outside the overlay's pass, at the end of a frame
  void prepare() {
    in_prepare = true;
    menu->PrepareOverlay();
    in_prepare = false;
  }
  void unlock(uint32_t id) {
    manager.fake_unlocked.insert(id);
    for (const rex::system::AchievementInfo& a : manager.fake_list)
      if (a.id == id) menu->ShowUnlocked({rex::system::AchievementEvent{a}});
  }
  struct Shown {
    std::set<uint32_t> icons;        // of the last picture, in the rows
    std::set<uint32_t> full;         // ... those that are not dimmed
    float height = 0.0f;             // all rows
  };
  Shown shown() const {
    Shown s;
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    for (const ImGuiWindow* w : g.Windows) {
      if (w->LastFrameActive != g.FrameCount || std::strstr(w->Name, "##list") == nullptr) continue;
      s.height = w->ContentSize.y;
      for (const ImDrawCmd& cmd : w->DrawList->CmdBuffer)
        for (const rex::system::AchievementInfo& a : manager.fake_list) {
          if (cmd.ElemCount == 0 || cmd.TexRef._TexID != TextureOf(a.id)) continue;
          s.icons.insert(a.id);
          const ImDrawVert& v = w->DrawList->VtxBuffer[int(cmd.VtxOffset + w->DrawList->IdxBuffer[int(cmd.IdxOffset)])];
          if ((v.col >> IM_COL32_A_SHIFT) == 255) s.full.insert(a.id);
        }
    }
    return s;
  }
  // a second and a bit goes by, with a picture now and then
  void second() {
    for (int i = 0; i < 11; ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      picture();
    }
  }
  void until_heard(std::chrono::seconds at_most) {
    const auto end = std::chrono::steady_clock::now() + at_most;
    while (!hears() && std::chrono::steady_clock::now() < end) {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
      picture();
    }
  }
  static int logged(const char* what) {
    int n = 0;
    for (const std::string& line : fake_log) n += line.find(what) != std::string::npos ? 1 : 0;
    return n;
  }
  // one present, and then what the UI thread was asked for meanwhile
  void picture() {
    menu->Frame();
    drawer.Draw(1.0f / 60.0f);
    while (!ui.empty()) {
      const std::function<void()> f = std::move(ui.front());
      ui.pop_front();
      f();
    }
  }
  bool hears() const { return window.Tells(&drawer); }
  static const ImGuiWindow* box() {
    const ImGuiWindow* w = ImGui::FindWindowByName("##pmenu_notice0");
    return w != nullptr && w->LastFrameActive == ImGui::GetFrameCount() ? w : nullptr;
  }

  rex::ui::Window window;
  rex::ui::ImGuiDrawer drawer{&window, 64};
  std::deque<std::function<void()>> ui;
  std::string text_size = "normal";
  int busy = 0;    // the next so many tries find the renderer drawing
  int tries = 0;
  std::chrono::milliseconds stall{0};   // the next try takes this long
  std::function<void()> in_frame;   // runs once, inside Frame
  const bool awards;                // there is an achievements page
  bool running = true;              // ... and a game that has achievements
  rex::system::AchievementManager manager;
  std::set<uint32_t> without;       // the game has no picture for these
  std::vector<uint32_t> asked;      // every call of achievement_icon
  bool in_prepare = false;
  std::unique_ptr<OverlayMenu> menu;
};

static void test_calls() {
  Game game;
  // before SetUp there is no menu: nothing, and no crash
  CHECK(game.menu->NoticeIn(NoticeAt::TopCentre, "a", "b") == 0 && game.menu->NoticeKeep(NoticeAt::BottomLeft, "a") == 0);
  CHECK(!game.menu->NoticeText(1, "a") && !game.menu->NoticeUp(1));
  game.menu->NoticeDrop(1);
  game.set_up();
  game.picture();
  CHECK(!game.drawer.HasDialogs());
  // outside Frame, the menu never opened: on the overlay after the next picture, and off it once it is dropped and faded out
  const int count = game.menu->NoticeKeep(NoticeAt::BottomLeft, "", "Preparing: 0 of 10");
  CHECK(count != 0);
  game.picture();
  CHECK(game.drawer.HasDialogs() && !game.hears());
  CHECK(game.menu->NoticeText(count, "", "Preparing: 1 of 10"));
  for (int i = 0; i < 30; ++i) game.picture();
  CHECK(Game::box() != nullptr && Game::box()->Pos.x == 12.0f && !InputClaimed() && !game.menu->menu().is_open());
  game.menu->NoticeDrop(count);
  CHECK(!game.menu->NoticeText(count, "", "too late"));
  for (int i = 0; i < 30; ++i) game.picture();
  CHECK(!game.drawer.HasDialogs() && !game.hears());
  // a timed one at a place of its own
  const int line = game.menu->NoticeIn(NoticeAt::TopCentre, "", "One line", Icon(), 0.5f);
  CHECK(line != 0 && game.menu->NoticeUp(line) && !game.menu->NoticeUp(count));
  for (int i = 0; i < 10; ++i) game.picture();
  CHECK(Game::box() != nullptr && Game::box()->Pos.y == 12.0f && game.menu->NoticeUp(line));
  for (int i = 0; i < 40; ++i) game.picture();   // (asked all the while, its time goes on)
  CHECK(!game.drawer.HasDialogs() && !game.menu->NoticeUp(line));
  CHECK(Game::logged("notice: One line (its time is over)") == 1);
}

// The game's word for the text size reaches the menu, which has lower rows for small text; "larger" is an old word for Large.
static void test_text_size() {
  Game game;
  game.set_up();
  game.menu->NoticeKeep(NoticeAt::BottomLeft, "", "A line");
  game.picture();   // on the overlay from the next one on
  for (const auto& [word, row] : {std::pair{"tiny", 24.0f}, {"small", 27.0f}, {"normal", 30.0f}, {"large", 30.0f}, {"larger", 30.0f}, {"", 30.0f}}) {
    game.text_size = word;
    game.picture();
    CHECK(std::fabs(game.menu->menu().theme().row_height - row) < 0.01f);
  }
}

// A dialog of somebody else's that comes up while a notice stays hears the window at once, also where the renderer is busy at
// first; one try a second would not do for a notice that is up for minutes.
static void test_others_hear() {
  Game game;
  game.set_up();
  const int line = game.menu->NoticeKeep(NoticeAt::BottomCentre, "", "A line for the length of a race");
  for (int i = 0; i < 5; ++i) game.picture();
  CHECK(game.drawer.HasDialogs() && !game.hears());
  const int quiet = game.tries;
  for (int i = 0; i < 100; ++i) game.picture();
  CHECK(game.tries - quiet <= 1);   // nobody else: nothing to do with each picture
  {
    game.busy = 20;
    OtherDialog other(&game.drawer, true);
    game.picture();   // drawn, after the notice
    game.picture();   // seen
    game.picture();   // asked for, again and again until the renderer is free
    // (A PC that stands still for a quarter of a second in there makes it give up, and ask again a second later. One try a second
    // would need twenty seconds.)
    game.until_heard(std::chrono::seconds(10));
    CHECK(game.hears() && game.busy == 0);
    const int settled = game.tries;
    for (int i = 0; i < 100; ++i) game.picture();
    CHECK(game.hears() && game.tries == settled);
    // the open menu takes the window's events, and gives them back when it closes
    game.menu->menu().open();
    game.picture();
    CHECK(!game.hears());
    game.menu->menu().close();
    game.picture();
    CHECK(game.hears());
  }
  game.menu->NoticeDrop(line);
  for (int i = 0; i < 40; ++i) game.picture();
  CHECK(!game.drawer.HasDialogs() && !game.hears());
}

// The renderer is not free for longer than the UI thread may wait: it gives up, and gets there at the next asking.
static void test_asks_again() {
  Game game;
  game.set_up();
  game.menu->NoticeKeep(NoticeAt::BottomLeft, "", "A line");
  for (int i = 0; i < 5; ++i) game.picture();
  OtherDialog other(&game.drawer, true);
  game.picture();
  game.picture();
  game.busy = 20;
  game.stall = std::chrono::milliseconds(600);   // more than the half second it waits at the most
  game.picture();
  CHECK(!game.hears() && game.busy == 19);
  const int given_up = game.tries;
  for (int i = 0; i < 20; ++i) game.picture();
  CHECK(game.tries - given_up <= 1);   // not with every picture
  game.until_heard(std::chrono::seconds(10));
  CHECK(game.hears());
}

// One that was there before the notice goes on hearing; one that wants no input is no reason to do anything.
static void test_others_first() {
  Game game;
  game.set_up();
  {
    OtherDialog other(&game.drawer, true);
    CHECK(game.hears());
    game.menu->NoticeKeep(NoticeAt::BottomLeft, "", "A line");
    for (int i = 0; i < 5; ++i) {
      game.picture();
      CHECK(game.hears());
    }
  }
  Game second;
  second.set_up();
  second.menu->NoticeKeep(NoticeAt::BottomLeft, "", "A line");
  for (int i = 0; i < 5; ++i) second.picture();
  OtherDialog counter(&second.drawer, true, ImGuiWindowFlags_NoInputs);
  const int before = second.tries;
  for (int i = 0; i < 20; ++i) second.picture();
  CHECK(second.tries - before <= 1);
}

// A notice that is up for seconds: the look for others once a second writes nothing while it finds things as they were, is left
// out while another dialog is heard and seen, and finds one that draws no window, and that they have gone.
static void test_second_by_second() {
  Game game;
  game.set_up();
  game.menu->NoticeKeep(NoticeAt::BottomLeft, "", "A line");
  for (int i = 0; i < 5; ++i) game.picture();
  const int lines = Game::logged("on the overlay"), tries = game.tries;
  CHECK(lines == 1);
  game.second();
  game.second();
  CHECK(game.tries > tries && Game::logged("on the overlay") == lines);
  {
    OtherDialog other(&game.drawer, true);
    for (int i = 0; i < 3; ++i) game.picture();
    CHECK(game.hears() && Game::logged("on the overlay") == lines + 1);
    const int heard = game.tries;
    game.second();
    game.second();
    CHECK(game.tries == heard && game.hears());
  }
  game.second();
  CHECK(!game.hears());
  OtherDialog no_window(&game.drawer, false);
  game.second();
  CHECK(game.hears());
}

// Each call waits for the menu's lock: made on another thread while Frame has it, none comes back before Frame lets go.
static void test_calls_take_the_lock() {
  Game game;
  game.set_up();
  const int line = game.menu->NoticeKeep(NoticeAt::BottomLeft, "", "A line"), other = game.menu->NoticeKeep(NoticeAt::BottomLeft, "", "Other");
  constexpr int kCalls = 4;
  std::atomic<int> begun{0};
  std::atomic<bool> back[kCalls] = {};
  std::vector<std::thread> callers;
  const std::function<void()> calls[kCalls] = {
      [&] { game.menu->NoticeIn(NoticeAt::TopLeft, "", "timed"); },
      [&] { game.menu->NoticeKeep(NoticeAt::TopRight, "", "stays"); },
      [&] { game.menu->NoticeText(line, "", "changed"); },
      [&] { game.menu->NoticeDrop(other); },
  };
  bool ran = false;
  game.in_frame = [&] {
    ran = true;
    for (int i = 0; i < kCalls; ++i)
      callers.emplace_back([&, i] {
        ++begun;
        calls[i]();
        back[i] = true;
      });
    while (begun.load() < kCalls) std::this_thread::yield();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));   // without the lock they are back long before
    for (const std::atomic<bool>& b : back) CHECK(!b.load());
  };
  game.menu->Frame();
  for (std::thread& t : callers) t.join();
  CHECK(ran);
  for (const std::atomic<bool>& b : back) CHECK(b.load());
}

// The calls from one thread while another one presents: that it ends, with nothing left over. (That the calls take the lock is
// the test above; this one would mostly go well without.)
static void test_two_threads() {
  Game game;
  game.set_up();
  std::atomic<bool> stop{false};
  std::thread caller([&] {
    int kept = 0;
    for (int i = 0; !stop.load(); ++i) {
      if (i % 50 == 0) {
        game.menu->NoticeDrop(kept);
        kept = game.menu->NoticeKeep(NoticeAt::BottomLeft, "", "0");
      }
      game.menu->NoticeText(kept, "", std::to_string(i));
      if (i % 200 == 0) game.menu->NoticeIn(NoticeAt::TopRight, "Timed", "text", Icon(), 0.1f);
      std::this_thread::yield();
    }
    game.menu->NoticeDrop(kept);
  });
  for (int i = 0; i < 500; ++i) game.picture();
  stop = true;
  caller.join();
  for (int i = 0; i < 20000 && game.menu->menu().wants_draw(); ++i) game.picture();
  game.picture();
  CHECK(!game.menu->menu().wants_draw() && !game.drawer.HasDialogs());
}

// The list is up before any icon is there, as with its own key: it is drawn as often as you like and asks for nothing, then
// PrepareOverlay gets the icons, a few with each call and each one once, and nothing moves as they come. (That no call comes
// from anywhere else is checked in each of them.)
static void test_icons_come_later() {
  Game game(Icons::HandedOver);
  game.without = {107};
  game.set_up();
  game.prepare();
  CHECK(game.asked.empty());   // the menu has not been open
  game.menu->ToggleAchievements();
  for (int i = 0; i < 10; ++i) game.picture();
  const Game::Shown before = game.shown();
  CHECK(game.asked.empty() && before.icons.empty() && before.height > 20 * 40.0f);
  size_t had = 0;
  int calls = 0;
  for (; calls < 100 && had < 20; ++calls) {
    game.prepare();
    CHECK(game.asked.size() > had && game.asked.size() <= had + 8);
    had = game.asked.size();
    game.picture();
    const Game::Shown now = game.shown();
    CHECK(now.icons.size() == had - (had >= 7 ? 1 : 0) && now.height == before.height);
  }
  CHECK(calls == 3);
  for (int i = 0; i < 20; ++i) {
    game.prepare();
    game.picture();
  }
  CHECK(game.asked.size() == 20 && std::set<uint32_t>(game.asked.begin(), game.asked.end()).size() == 20);
  const Game::Shown after = game.shown();
  CHECK(after.icons.size() == 19 && after.icons.count(107) == 0 && after.full.empty() && after.height == before.height);
  CHECK(Game::logged("icons are there: 19 of 20") == 1);
  // closed and opened again: they are kept
  game.menu->ToggleAchievements();
  for (int i = 0; i < 5; ++i) game.picture();
  CHECK(!game.menu->menu().is_open());
  game.menu->ToggleAchievements();
  game.picture();   // the dialog goes onto the overlay
  game.picture();
  game.prepare();
  CHECK(game.shown().icons.size() == 19 && game.asked.size() == 20);
}

// The menu opened on another page: the icons are there before the list is.
static void test_icons_ahead() {
  Game game(Icons::HandedOver);
  game.running = false;   // no game yet, so no list
  game.set_up();
  game.menu->RequestOpen();
  for (int i = 0; i < 3; ++i) {
    game.picture();
    game.prepare();
  }
  CHECK(game.asked.empty());
  game.menu->menu().close();
  game.picture();
  game.running = true;
  game.menu->RequestOpen();
  for (int i = 0; i < 3; ++i) {
    game.picture();
    game.prepare();
  }
  CHECK(game.menu->menu().entry_label() == "One" && game.asked.size() == 20);
  game.menu->ToggleAchievements();
  game.picture();
  CHECK(game.shown().icons.size() == 20);   // with its first picture
}

// One is unlocked while the list is up: its row changes, with its icon, and the notice asks for none that is there.
static void test_icons_and_unlocks() {
  Game game(Icons::HandedOver);
  game.set_up();
  game.menu->ToggleAchievements();
  game.picture();
  game.unlock(120);   // the last of the list, before its turn: once, for both
  game.prepare();
  game.picture();
  CHECK(game.asked.size() == 9 && game.shown().full == std::set<uint32_t>{120});
  for (int i = 0; i < 5; ++i) {
    game.prepare();
    game.picture();
  }
  CHECK(game.asked.size() == 20 && game.shown().icons.size() == 20 && game.shown().full == std::set<uint32_t>{120});
  game.unlock(103);
  game.picture();   // the row does not wait for PrepareOverlay
  CHECK((game.shown().full == std::set<uint32_t>{103, 120}));
  game.prepare();
  CHECK(game.asked.size() == 20 && Game::logged("unlock notice, with its icon") == 2);
}

// A game that hands no icons over: no room for them, nothing asked for, and a list that is read when it is shown, as before.
static void test_no_icons() {
  Game with(Icons::HandedOver);   // one that has them, at the same time: they are not for the other one
  with.set_up();
  Game game(Icons::NotHandedOver);
  game.set_up();
  game.menu->ToggleAchievements();
  for (int i = 0; i < 5; ++i) {
    game.picture();
    game.prepare();
  }
  const Game::Shown rows = game.shown();
  CHECK(rows.icons.empty() && rows.height > 20 * 30.0f && rows.height < 20 * 40.0f);
  game.unlock(103);
  game.prepare();
  game.picture();
  CHECK(game.shown().height == rows.height && with.asked.empty() && Game::logged("unlock notice, WITHOUT its icon") == 1);
  // a game that would hand them over and has not one: no room for them either, once that is known
  Game none(Icons::HandedOver);
  for (uint32_t id = 101; id <= 120; ++id) none.without.insert(id);
  none.set_up();
  none.menu->ToggleAchievements();
  for (int i = 0; i < 5; ++i) {
    none.picture();
    none.prepare();
  }
  CHECK(none.asked.size() == 20 && none.shown().icons.empty() && none.shown().height == rows.height);
  // the same where the only one still waited for is one that its notice has asked for already
  std::vector<float> heights;
  size_t asked = 0;
  for (const Icons icons : {Icons::HandedOver, Icons::NotHandedOver}) {
    const auto g = std::make_unique<Game>(icons);
    g->manager.fake_list.resize(17);   // two calls and one more
    for (uint32_t id = 101; id <= 117; ++id) g->without.insert(id);
    g->set_up();
    g->menu->ToggleAchievements();
    g->picture();
    g->unlock(117);
    for (int i = 0; i < 5; ++i) {
      g->prepare();
      g->picture();
    }
    heights.push_back(g->shown().height);
    asked += g->asked.size();
  }
  CHECK(asked == 17 && heights[0] == heights[1]);
}

// Gone with icons still to come: nothing is asked for afterwards, and the next menu begins anew.
static void test_gone_with_icons_to_come() {
  {
    Game game(Icons::HandedOver);
    game.set_up();
    game.menu->ToggleAchievements();
    game.picture();
    game.prepare();
    CHECK(game.asked.size() == 8);
    game.menu.reset();
    game.drawer.Draw(1.0f / 60.0f);
    CHECK(game.asked.size() == 8 && !game.drawer.HasDialogs());
    game.ui.clear();
  }
  Game next(Icons::HandedOver);
  next.set_up();
  next.menu->ToggleAchievements();
  for (int i = 0; i < 5; ++i) {
    next.picture();
    next.prepare();
  }
  CHECK(next.asked.size() == 20);
}

int main() {
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  unsigned char* pixels = nullptr;
  int w = 0, h = 0;
  io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);
  test_calls();
  test_text_size();
  test_others_hear();
  test_asks_again();
  test_others_first();
  test_second_by_second();
  test_calls_take_the_lock();
  test_two_threads();
  test_icons_come_later();
  test_icons_ahead();
  test_icons_and_unlocks();
  test_no_icons();
  test_gone_with_icons_to_come();
  ImGui::DestroyContext();
  std::printf("%d checks, %d failed\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
