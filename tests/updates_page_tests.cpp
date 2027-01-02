// Tests for rexglue/src/updates_page.cpp in a real Menu: the switch for a game's check at every start, and the page without it.
// What a player reads is read back from the letters that are drawn. Nobody is asked: the answers are made up here.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h"

#include <rex/logging.h>

#include "ports_menu_rexglue/updates_page.h"

using namespace pmenu;
using namespace pmenu::rexglue;
using Status = UpdateAnswer::Status;

static int g_checks = 0, g_fails = 0;
#define CHECK(cond)                                               \
  do {                                                            \
    ++g_checks;                                                   \
    if (!(cond)) {                                                \
      ++g_fails;                                                  \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
    }                                                             \
  } while (0)

static const std::string kSwitch = "pane:Updates/updates_page_check_at_start";
static const std::string kOnlyAsks = "Asks GitHub for the newest release.";
static const std::string kUntilPressed = kOnlyAsks + " Nothing is asked until you press it.";
static const std::string kSwitchHelp = "Asks GitHub once at each start, for 3 seconds at most. Off: only when you press Check now.";

static std::string no_spaces(std::string text) {
  text.erase(std::remove(text.begin(), text.end(), ' '), text.end());
  return text;
}

struct Game {
  enum Functions { None = 0, Getter = 1, Setter = 2, Both = 3 };
  explicit Game(Functions has, bool at_start_now = true) : at_start(at_start_now) {
    fake_log.clear();
    menu = std::make_unique<Menu>(model, nullptr, Hooks());
    menu->add_page("Updates", MakeUpdatesPage(*menu, "Updates", host(has)));
    menu->open();
    menu->nav(Nav::Right);
  }
  UpdatesHost host(Functions has) {
    UpdatesHost h;
    h.version = "1.2.3";
    h.service = "GitHub";
    h.check = [this] {
      ++asked;
      return [this](UpdateAnswer& to) {
        if (!there) return false;
        to = answer;
        return true;
      };
    };
    h.quit_question = "Quit for {tag}?";
    h.quit_help = "Installs {tag}.";
    h.by_hand = "Get it by hand:";
    if (has & Getter) h.check_at_start = [this] { return at_start; };
    if (has & Setter) h.set_check_at_start = [this](bool on) {
      told.push_back(on);
      if (keeps) at_start = on;
    };
    return h;
  }
  // One picture; then `rows` is every letter of the rows and `help` of the lines under them, without the spaces.
  void picture() {
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(1280, 800);
    io.DeltaTime = 1.0f / 60.0f;
    Frame f;
    f.display = io.DisplaySize;
    ImGui::NewFrame();
    menu->draw(f);
    rows.clear();
    help.clear();
    ImFontBaked* baked = ImGui::GetFontBaked();
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    for (const ImGuiWindow* w : g.Windows) {
      if (w->LastFrameActive != g.FrameCount || std::strstr(w->Name, "##pane") == nullptr) continue;
      const bool in_rows = std::strstr(w->Name, "##rows") != nullptr;
      for (const ImDrawVert& v : w->DrawList->VtxBuffer)
        for (int c = '!'; c <= '~'; ++c) {
          const ImFontGlyph* glyph = baked->FindGlyph((ImWchar)c);
          if (v.uv.x != glyph->U0 || v.uv.y != glyph->V0) continue;
          (in_rows ? rows : help) += char(c);
          break;
        }
    }
    ImGui::Render();
  }
  bool shows(const std::string& want) {
    picture();
    if (rows != no_spaces(want)) std::printf("rows: %s\n", rows.c_str());
    return rows == no_spaces(want);
  }
  bool helps(const std::string& want) {   // the page's title may be in front of it
    picture();
    const std::string text = no_spaces(want);
    const bool ok = help == text || help == "Updates" + text;
    if (!ok) std::printf("help: %s\n", help.c_str());
    return ok;
  }
  std::string at() const { return menu->focus_description(); }
  void answers(Status status, const std::string& message, bool can_install = false) {
    answer.status = status;
    answer.tag = "v1.3.0";
    answer.page_url = "example.invalid/v1.3.0";
    answer.message = message;
    answer.can_install = can_install;
    there = true;
  }

  bool at_start, keeps = true, there = false;
  int asked = 0;
  std::vector<bool> told;
  UpdateAnswer answer;
  Model model;
  std::unique_ptr<Menu> menu;
  std::string rows, help;
};

static const std::string kTop = "This version v1.2.3 Check for updates Check now ";

// Without both functions: the rows and the words the page has always had.
static void test_no_switch() {
  for (const Game::Functions has : {Game::None, Game::Getter, Game::Setter}) {
    Game g(has);
    CHECK(g.model.settings().empty());
    CHECK(g.shows(kTop) && g.helps(kUntilPressed));
    CHECK(g.at() == "pane:Updates/Check for updates");
    g.menu->nav(Nav::Accept);
    CHECK(g.asked == 1 && g.shows(kTop + "Newest release Asking GitHub..."));
    g.answers(Status::UpToDate, "Up to date");
    CHECK(g.shows(kTop + "Newest release v1.3.0: you are up to date") && g.helps("Up to date."));
    CHECK(g.told.empty());
  }
}

// The switch is there in every state, in one place, and an answer moves neither it nor the cursor.
static void test_switch_in_every_state() {
  const std::string top = kTop + "Check at every start ";
  Game g(Game::Both);
  CHECK(g.shows(top));
  CHECK(g.at() == "pane:Updates/Check for updates");
  g.menu->nav(Nav::Accept);
  CHECK(g.asked == 1 && g.shows(top + "Newest release Asking GitHub..."));
  g.menu->nav(Nav::Down);
  CHECK(g.at() == kSwitch && g.helps(kSwitchHelp));
  g.answers(Status::Newer, "v1.3.0 is there", true);
  CHECK(g.shows(top + "Newest release v1.3.0: newer than yours Quit and update Open >"));
  CHECK(g.at() == kSwitch && g.helps(kSwitchHelp));
  g.menu->nav(Nav::Down);
  CHECK(g.at() == "pane:Updates/Quit and update" && g.helps("Installs v1.3.0."));
  g.menu->nav(Nav::Up);
  g.menu->nav(Nav::Up);
  CHECK(g.at() == "pane:Updates/Check for updates" && g.helps("v1.3.0 is there."));
  // asked again, with the other answers
  g.answers(Status::UpToDate, "Up to date");
  g.menu->nav(Nav::Accept);
  CHECK(g.shows(top + "Newest release v1.3.0: you are up to date"));
  g.answers(Status::Error, "Could not check: no connection");
  g.menu->nav(Nav::Accept);
  CHECK(g.shows(top + "Newest release Could not check"));
  CHECK(g.asked == 3 && g.told.empty());   // the page itself switches nothing
}

// The game is told the new value, and the row shows what the game says.
static void test_switching() {
  Game g(Game::Both);
  const std::string id = "updates_page_check_at_start";
  CHECK(g.model.get_bool(id) && g.helps(kOnlyAsks));
  g.menu->nav(Nav::Down);
  g.menu->nav(Nav::Accept);
  CHECK(g.told == std::vector<bool>{false} && !g.at_start && !g.model.get_bool(id));
  CHECK(fake_log.size() == 1 && fake_log.back() == "menu: the check for a newer release at every start is now off");
  g.menu->nav(Nav::Up);
  CHECK(g.helps(kUntilPressed));
  g.menu->nav(Nav::Down);
  g.menu->nav(Nav::Accept);
  CHECK(g.told == std::vector<bool>({false, true}) && g.at_start && g.model.get_bool(id));
  CHECK(fake_log.size() == 2 && fake_log.back() == "menu: the check for a newer release at every start is now on");
  g.menu->nav(Nav::Up);
  CHECK(g.helps(kOnlyAsks));
  // "Undo changes" tells the game too
  g.model.set(id, "false");
  CHECK(g.model.undo() == 1 && g.at_start && g.told.back());
  // changed by the game itself: the row follows, and the game is not told its own news
  const size_t told = g.told.size();
  g.at_start = false;
  CHECK(g.helps(kUntilPressed) && !g.model.get_bool(id) && g.told.size() == told);
  // one the game does not take: the row goes back to what the game says
  g.keeps = false;
  g.model.set(id, "true");
  g.picture();
  CHECK(g.told.size() == told + 1 && !g.model.get_bool(id));
  // it is in no file
  CHECK(!g.model.unsaved() && g.asked == 0);
}

// Off in the game's file from the start, and the page made a second time.
static void test_off_at_first_and_twice() {
  Game g(Game::Both, false);
  CHECK(!g.model.get_bool("updates_page_check_at_start") && g.helps(kUntilPressed));
  CHECK(g.told.empty() && fake_log.empty());
  const auto again = MakeUpdatesPage(*g.menu, "Updates", g.host(Game::Both));
  CHECK(again != nullptr && g.model.settings().size() == 1);
}

int main() {
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  unsigned char* pixels = nullptr;
  int w = 0, h = 0;
  io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);
  test_no_switch();
  test_switch_in_every_state();
  test_switching();
  test_off_at_first_and_twice();
  ImGui::DestroyContext();
  std::printf("%d checks, %d failed\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
