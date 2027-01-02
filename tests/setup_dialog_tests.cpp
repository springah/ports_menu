// Tests for rexglue/src/setup_dialog.cpp over tests/fake_sdk: when the set-up window's dialog is made and when it goes, what happens
// where no picture can be shown, that nothing is called after Stop, and how the app reaches the pages. The window, the drawer, the
// UI thread's queue and the ticker are stand-ins on one thread, and each turn is asked for by the test: how the SDK's own fit together
// in time is not tested here. The same for the frames with the notice that come before it (CheckingFrames).
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h"

#include <rex/ui/imgui_drawer.h>
#include <rex/ui/ui_ticker.h>
#include <rex/ui/window.h>
#include <rex/ui/windowed_app_context.h>

#include "ports_menu_rexglue/setup_dialog.h"

static int g_checks = 0, g_fails = 0;
#define CHECK(cond)                                               \
  do {                                                            \
    ++g_checks;                                                   \
    if (!(cond)) {                                                \
      ++g_fails;                                                  \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
    }                                                             \
  } while (0)

using namespace pmenu;
using namespace pmenu::rexglue;
namespace fs = std::filesystem;
using rex::ui::UiTicker;

// A game on the SDK that shows the set-up window before it starts.
struct Game {
  ~Game() {
    frames.reset();
    delete SetupDialog::Current();   // (one that is still up; a program that ends leaves it)
    CHECK(!drawer.HasDialogs() && UiTicker::fake_running.empty());
  }

  SetupHost host() {
    SetupHost h;
    h.title = "A game";
    h.name = "A game";
    h.reason = SetupReason::Asked;
    h.game_root = h.install_root = "its folder";
    h.pick_font = [](ImVec2) { return ImGui::GetFont(); };
    h.log = [this](const std::string& line) { log.push_back(line); };
    h.has_game = [this](const fs::path&) {
      ++dialogs;   // asked once while the pages are made, as no install runs here
      return true;
    };
    h.whole = [this](const fs::path&) { return whole; };
    h.describe = [](const fs::path& path) { return SetupSource{path, path.string()}; };
    h.play = [this, token = token](const fs::path& root) {
      CHECK(!drawer.fake_drawing || SetupDialog::Current() != nullptr);   // not gone yet from inside its own drawing
      events.push_back("play \"" + root.string() + "\"");
      context.CallInUIThreadDeferred([this] {
        show();   // the window is clear while the game loads: the game's own picture, not the frames'
        if (frames) frames->Stop();
        events.push_back("the game starts");
      });
    };
    h.quit = [this] {
      events.push_back("quit");
      if (at_quit) at_quit();
    };
    h.drawn = [this](const std::string& label, bool, bool) {
      ++items;
      if (ImGui::IsItemFocused()) focus = label;
    };
    return h;
  }
  bool start(SetupHost h) {
    return frames->Start(context, &drawer, std::move(h), [this, token = token] { return show(); },
                         [this, token = token](SetupHost&& back) {
                           CHECK(!frames->IsRunning() && UiTicker::fake_running.empty());   // stopped before it is told
                           events.push_back("gave up on " + back.title);
                           back.play({});
                         });
  }
  // the game's own picture of the overlay alone
  bool show() {
    ++asked;
    CHECK(!drawer.fake_drawing);
    if (at_show) std::exchange(at_show, nullptr)();
    if (!can_show) return false;
    ++shown;
    with_dialog.push_back(drawer.HasDialogs());
    drawer.Draw(1.0f / 60.0f);
    return true;
  }
  // The ticker asks for its next tick, and the loop has a turn.
  void turns(int n) {
    for (int i = 0; i < n; ++i) {
      UiTicker::fake_ask();
      context.fake_turn();
    }
  }
  void key(ImGuiKey k) {
    ImGui::GetIO().AddKeyEvent(k, true);
    turns(2);
    ImGui::GetIO().AddKeyEvent(k, false);
    turns(3);
  }
  bool to(const std::string& label) {
    for (const ImGuiKey k : {ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadDpadRight})
      for (int i = 0; i < 6 && focus != label; ++i) key(k);
    return focus == label;
  }
  int logged(const std::string& words) const {
    int n = 0;
    for (const std::string& line : log) n += line.find(words) != std::string::npos ? 1 : 0;
    return n;
  }
  bool let_go() const { return token.use_count() == 1; }   // none of the functions it handed over is kept any more

  rex::ui::Window window;
  rex::ui::ImGuiDrawer drawer{&window, 64};
  rex::ui::WindowedAppContext context;
  std::shared_ptr<int> token = std::make_shared<int>(0);
  bool can_show = true, whole = true;
  int asked = 0, shown = 0;          // pictures
  std::vector<bool> with_dialog;     // ... and whether the overlay had one
  int dialogs = 0, items = 0;
  std::string focus;
  std::vector<std::string> log, events;
  std::function<void()> at_show, at_quit;
  std::unique_ptr<SetupFrames> frames = std::make_unique<SetupFrames>();
};
using Events = std::vector<std::string>;

static void test_first_picture() {
  Game game;
  CHECK(game.start(game.host()) && game.frames->IsRunning());
  CHECK(UiTicker::fake_period.count() == 16 && UiTicker::fake_rest.count() == 4);
  CHECK(game.asked == 0 && SetupDialog::Current() == nullptr && game.frames->pages() == nullptr);   // nothing from inside Start
  game.turns(1);
  // the picture came first, without the dialog, and then the dialog, which has not been drawn yet
  CHECK(game.shown == 1 && !game.with_dialog[0] && SetupDialog::Current() != nullptr && game.items == 0);
  SetupDialog* const dialog = SetupDialog::Current();
  CHECK(game.frames->pages() == &dialog->pages());
  game.turns(1);
  CHECK(game.shown == 2 && game.with_dialog[1] && game.items > 0);
  game.turns(100);
  CHECK(game.shown == 102 && game.dialogs == 1 && SetupDialog::Current() == dialog && game.frames->pages() == &dialog->pages());
  CHECK((ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_NavEnableGamepad) != 0 && (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_NavEnableKeyboard) != 0);
  CHECK(!game.start(game.host()) && game.frames->IsRunning());   // it is running already
  game.turns(10);
  CHECK(game.shown == 112 && game.dialogs == 1 && game.events.empty());
}

static void test_gives_up() {
  constexpr int kMost = SetupFrames::kGiveUpAfter;
  CHECK(kMost == 300);
  {
    Game game;
    game.can_show = false;
    game.start(game.host());
    game.turns(kMost - 1);
    CHECK(game.asked == kMost - 1 && game.events.empty() && game.frames->IsRunning());
    game.turns(1);
    CHECK((game.events == Events{"gave up on A game", "play \"\""}) && !game.frames->IsRunning());
    CHECK(game.logged("no picture could be shown after 300 tries; the set-up window is given up and the game decides how to go on") == 1);
    CHECK(game.logged("starting") == 0 && game.let_go());   // what comes next is the game's to say
    game.turns(kMost * 2);
    CHECK((game.events == Events{"gave up on A game", "play \"\"", "the game starts"}) && game.asked == kMost + 1);   // (one is the game's own)
    CHECK(game.dialogs == 0 && SetupDialog::Current() == nullptr && game.frames->pages() == nullptr);
  }
  {   // the last try works; from then on it may fail for as long as it likes, as in a minimised window
    Game game;
    game.can_show = false;
    game.start(game.host());
    game.turns(kMost - 1);
    game.can_show = true;
    game.turns(1);
    CHECK(SetupDialog::Current() != nullptr && game.events.empty());
    game.can_show = false;
    game.turns(kMost * 2);
    CHECK(game.events.empty() && game.frames->IsRunning() && SetupDialog::Current() != nullptr);
    game.can_show = true;
    game.turns(2);
    CHECK(game.items > 0 && game.dialogs == 1);
  }
  {   // what is told may let go of the frames altogether, and need not play
    Game game;
    game.can_show = false;
    game.frames->Start(game.context, &game.drawer, game.host(), [&] { return game.show(); }, [&](SetupHost&&) { game.frames.reset(); });
    game.turns(kMost + 2);
    CHECK(game.events.empty() && game.asked == kMost && game.let_go());
  }
}

static void test_stop() {
  {   // before the first picture, with a tick asked for already
    Game game;
    game.start(game.host());
    UiTicker::fake_ask();
    CHECK(game.context.fake_queue.size() == 1 && !game.let_go());
    game.frames->Stop();
    CHECK(!game.frames->IsRunning() && game.let_go());   // at once, not when the queue is done
    game.turns(400);
    CHECK(game.asked == 0 && game.dialogs == 0 && game.events.empty() && SetupDialog::Current() == nullptr);
    game.frames->Stop();
    CHECK(game.start(game.host()));   // and once more
    game.turns(2);
    CHECK(SetupDialog::Current() != nullptr && game.shown == 2);
  }
  for (const bool gone : {false, true}) {   // from inside the first picture: no dialog is made for a game that has no frames any more
    Game game;
    game.at_show = [&] { gone ? game.frames.reset() : game.frames->Stop(); };
    game.start(game.host());
    game.turns(10);
    CHECK(game.asked == 1 && game.dialogs == 0 && SetupDialog::Current() == nullptr && game.events.empty() && game.let_go());
  }
  {   // with the dialog up: it stays, there is no last picture, and its pages are still to be had until it goes
    Game game;
    game.start(game.host());
    game.turns(5);
    const int items = game.items;
    game.frames->Stop();
    game.turns(10);
    CHECK(SetupDialog::Current() != nullptr && game.items == items && game.shown == 5);
    CHECK(game.frames->pages() == &SetupDialog::Current()->pages());
    delete SetupDialog::Current();
    CHECK(game.frames->pages() == nullptr && SetupDialog::Current() == nullptr);
  }
  {   // the frames go before the dialog
    Game game;
    game.start(game.host());
    game.turns(5);
    game.frames.reset();
    CHECK(SetupDialog::Current() != nullptr);
  }
  {   // the loop has quit: no ticks, and Stop is as ever
    Game game;
    game.start(game.host());
    game.turns(3);
    game.context.fake_quit = true;
    game.turns(5);
    CHECK(game.shown == 3);
    game.frames->Stop();
    CHECK(!game.frames->IsRunning());
  }
}

static void test_play_and_quit() {
  {   // with the pad: "Play" is called in the drawing, then the dialog goes, then the game's own function runs, outside
    Game game;
    game.start(game.host());
    game.turns(4);
    CHECK(game.to("Play"));
    const int before = game.shown;
    ImGui::GetIO().AddKeyEvent(ImGuiKey_GamepadFaceDown, true);
    game.turns(2);
    CHECK(game.events.empty());   // (it acts when it is let go)
    ImGui::GetIO().AddKeyEvent(ImGuiKey_GamepadFaceDown, false);
    for (int i = 0; i < 5 && game.events.empty(); ++i) game.turns(1);
    CHECK((game.events == Events{"play \"its folder\""}));
    CHECK(SetupDialog::Current() == nullptr && !game.drawer.HasDialogs() && game.frames->pages() == nullptr && game.frames->IsRunning());
    CHECK(game.shown > before && game.with_dialog.back());
    const int then = game.shown;
    game.turns(1);
    CHECK((game.events == Events{"play \"its folder\"", "the game starts"}) && game.shown == then + 1 && !game.with_dialog.back());   // the window is clear
    CHECK(!game.frames->IsRunning() && UiTicker::fake_running.empty() && game.let_go());
    game.turns(50);
    CHECK(game.shown == then + 1 && game.dialogs == 1 && game.events.size() == 2);
  }
  {   // "Quit" does not close it: the program may say no. It may stop the frames from in there, though
    Game game;
    game.start(game.host());
    game.turns(4);
    CHECK(game.to("Quit"));
    game.key(ImGuiKey_GamepadFaceDown);
    CHECK((game.events == Events{"quit"}) && SetupDialog::Current() != nullptr && game.frames->IsRunning());
    game.at_quit = [&] { game.frames->Stop(); };
    game.key(ImGuiKey_GamepadFaceDown);
    CHECK((game.events == Events{"quit", "quit"}) && SetupDialog::Current() != nullptr && !game.frames->IsRunning());
    ImGui::GetIO().AddKeyEvent(ImGuiKey_GamepadFaceDown, false);
  }
  {   // where the SDK presents by itself: the dialog without the frames
    Game game;
    game.frames.reset();
    new SetupDialog(&game.drawer, [&] {
      SetupHost host = game.host();
      host.auto_source = "a file";
      host.install = [](const std::vector<fs::path>&, bool, SetupProgress&) {
        SetupResult result;
        result.kind = SetupResult::Kind::Ok;
        return result;
      };
      return host;
    }());
    for (int i = 0; i < 2000 && SetupDialog::Current() != nullptr; ++i) {
      game.drawer.Draw(1.0f / 60.0f);
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK((game.events == Events{"play \"its folder\""}) && !game.drawer.HasDialogs());
  }
}

// What the app hears from its window and hands on, as its OnFileDrop, OnWindowFocusChanged and its question whether it may end do.
static void test_what_the_app_hands_on() {
  Game game;
  game.whole = false;
  SetupHost host = game.host();
  host.damaged = "One of its files is damaged.";
  // an updater that is replacing files and then fails
  bool over = false;
  host.updates.check = [] {};
  host.updates.checked = [](SetupRelease& release) {
    release.state = SetupRelease::State::Newer;
    release.installable = true;
    return true;
  };
  host.updates.install = [](const SetupRelease&) {};
  host.updates.step = [] {
    SetupUpdateStep step;
    step.stage = SetupUpdateStep::Stage::Exchange;
    return step;
  };
  host.updates.installed = [&](SetupUpdateResult&) { return over; };
  host.test_press = [](const char* button) { return std::string(button) == "install"; };
  game.start(std::move(host));
  const auto drop = [&](const char* path) {
    if (SetupPages* const up = game.frames->pages()) up->add_source(path);
  };
  const auto focus = [&] {
    if (SetupPages* const up = game.frames->pages()) up->look_again();
  };
  drop("too early");   // nobody is there yet, and nothing falls over
  focus();
  game.turns(3);
  SetupPages& pages = *game.frames->pages();
  CHECK(pages.page() == SetupPages::Page::Damaged);
  focus();
  CHECK(pages.page() == SetupPages::Page::Damaged);
  game.whole = true;
  focus();   // put right by hand meanwhile
  CHECK(pages.page() == SetupPages::Page::Setup && game.logged("whole again") == 1);
  drop("a package");
  CHECK(game.logged("added source a package") == 1 && game.logged("too early") == 0);
  game.turns(2);
  // the program is asked to end
  CHECK(pages.exchange() == SetupExchange::None);
  CHECK(game.to("Check for updates"));
  game.key(ImGuiKey_GamepadFaceDown);
  game.turns(5);
  CHECK(pages.page() == SetupPages::Page::Updates);
  game.frames->pages()->will_close(true);
  CHECK(game.frames->pages()->exchange() == SetupExchange::GoesOn);
  game.frames->Stop();   // also while nothing is drawn
  over = true;
  CHECK(game.frames->pages() == &pages && pages.exchange() == SetupExchange::Failed && pages.exchange() == SetupExchange::None);
}

// Nothing but the letters is drawn with, and no texture is asked for, from the first picture to the last.
static void test_no_texture() {
  const ImTextureID letters = ImGui::GetIO().Fonts->TexRef.GetTexID();
  const int before = ImGui::GetPlatformIO().Textures.Size;
  Game game;
  game.start(game.host());
  bool only_letters = true;
  for (int i = 0; i < 20; ++i) {
    game.turns(1);
    if (i == 10) game.frames->pages()->add_source("a package");
    if (i == 0) continue;   // (no dialog, no picture of ImGui's)
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
      for (const ImDrawCmd& cmd : list->CmdBuffer) only_letters = only_letters && cmd.GetTexID() == letters;
  }
  CHECK(only_letters && ImGui::GetPlatformIO().Textures.Size == before);
}

// The wait for an answer before all that. Time is real here: a turn takes a millisecond, and nothing is expected to be early.
struct Check {
  using Clock = std::chrono::steady_clock;
  ~Check() { checking.Stop(); }
  bool start(int show_after, int at_least) {
    CheckingOptions options;
    CHECK(options.words == "Checking for updates..." && options.show_after.count() == 500 && options.at_least.count() == 500);
    options.show_after = std::chrono::milliseconds(show_after);
    options.at_least = std::chrono::milliseconds(at_least);
    return checking.Start(
        game.context, &game.drawer, [this, token = game.token] { return waiting; },
        [this, token = game.token] {
          const bool shown = game.show();
          if (shown && notices() > 0 && seen == Clock::time_point()) seen = Clock::now();
          return shown;
        },
        [this, token = game.token] {
          CHECK(!checking.IsRunning() && UiTicker::fake_running.empty() && !game.drawer.HasDialogs() && !game.drawer.fake_drawing);
          ++done;
          done_at = Clock::now();
        },
        options);
  }
  void turns_for(int ms) {
    for (const auto end = Clock::now() + std::chrono::milliseconds(ms); Clock::now() < end;) turn();
  }
  void turn() {
    game.turns(1);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  long long notices() const { return std::count(game.with_dialog.begin(), game.with_dialog.end(), true); }

  Game game;
  CheckingFrames checking;
  bool waiting = true;
  int done = 0;
  Clock::time_point seen, done_at;
};

static void test_checking() {
  {   // the answer is there in time: pictures, and never a notice
    Check check;
    CHECK(check.start(60000, 60000) && !check.start(1, 1));
    check.turns_for(20);
    CHECK(check.game.shown > 0 && check.done == 0);
    check.waiting = false;
    check.game.turns(5);
    CHECK(check.done == 1 && check.notices() == 0 && check.game.let_go());
  }
  {   // it is not: the notice comes, and stays for its time though the answer is there
    Check check;
    check.start(20, 100);
    for (int i = 0; i < 2000 && check.notices() == 0; ++i) check.turn();
    CHECK(check.notices() > 0 && !check.game.with_dialog[0]);
    const ImGuiWindow* const box = ImGui::FindWindowByName("##pmenu_notice0");   // the menu's own name for it
    CHECK(box != nullptr && box->Active && box->Pos.x > 640.0f && box->Pos.y > 360.0f);
    check.waiting = false;
    for (int i = 0; i < 2000 && check.done == 0; ++i) check.turn();
    CHECK(check.done == 1 && check.done_at - check.seen >= std::chrono::milliseconds(95));   // (`seen` is a little later than theirs)
    CHECK(!check.game.with_dialog.back() && check.game.let_go());   // the last picture is empty
    const int asked = check.game.asked;
    check.game.turns(20);
    CHECK(check.done == 1 && check.game.asked == asked);
  }
  {   // stopped while it waits, with the notice up
    Check check;
    check.start(0, 0);
    check.game.turns(5);
    CHECK(check.notices() > 0);
    check.checking.Stop();
    CHECK(!check.checking.IsRunning() && !check.game.drawer.HasDialogs() && check.game.let_go());
    const int asked = check.game.asked;
    check.waiting = false;
    check.game.turns(20);
    CHECK(check.done == 0 && check.game.asked == asked);
  }
  {   // no picture can be shown: the answer counts all the same
    Check check;
    check.game.can_show = false;
    check.start(0, 60000);
    check.game.turns(20);
    CHECK(check.done == 0 && check.game.asked == 20);
    check.waiting = false;
    check.game.turns(5);
    CHECK(check.done == 1 && check.game.shown == 0);
  }
}

int main() {
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  unsigned char* pixels = nullptr;
  int w = 0, h = 0;
  io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);
  io.Fonts->SetTexID((ImTextureID)1);
  test_first_picture();
  test_gives_up();
  test_stop();
  test_play_and_quit();
  test_what_the_app_hands_on();
  test_no_texture();
  test_checking();
  ImGui::DestroyContext();
  std::printf("%d checks, %d failed\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
