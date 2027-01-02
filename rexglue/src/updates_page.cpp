// The updates page (updates_page.h).
#include "ports_menu_rexglue/updates_page.h"

#include <utility>
#include <vector>

#include <rex/logging.h>

namespace pmenu::rexglue {
namespace {

using Status = UpdateAnswer::Status;

const char* const kAtStart = "updates_page_check_at_start";   // the switch's setting: no key, so no store ever has it

// Lives as long as the page, that is, the menu: closing and opening it neither loses the answer nor asks again.
struct Updates {
  Menu& menu;
  UpdatesHost host;
  UpdatesHost::Poll pending;         // while the request is on its way
  UpdateAnswer answer;
  bool answered = false;
  bool leaving = false;              // the other program has been started; this one is on its way out

  void ask() {
    if (pending || !host.check) return;
    answered = false;
    REXLOG_WARN("menu: Check now pressed -- asking {} for the newest release", host.service);
    pending = host.check();
  }

  void poll() {
    if (!pending || !pending(answer)) return;
    pending = nullptr;
    answered = true;
    REXLOG_WARN("menu: update check: {}", answer.message);
  }

  bool has_switch() const { return host.check_at_start && host.set_check_at_start; }

  // An on/off row is a row of a setting. This one's value is the game's: see at_start.
  void add_switch() {
    if (!has_switch() || menu.model().find(kAtStart) != nullptr) return;   // there already: the page is made a second time
    Setting s;
    s.id = kAtStart;
    s.label = "Check at every start";
    s.help = "Asks " + host.service + " once at each start, for 3 seconds at most. Off: only when you press Check now.";
    s.kind = Kind::Toggle;
    s.fallback = "true";
    s.apply = [set = host.set_check_at_start](const std::string& value) {
      REXLOG_WARN("menu: the check for a newer release at every start is now {}", value == "true" ? "on" : "off");
      set(value == "true");
    };
    menu.model().add(std::move(s));
    at_start();
  }

  // Whether the game checks at every start; the row shows what the game says.
  bool at_start() {
    if (!has_switch()) return false;
    const bool on = host.check_at_start();
    if (menu.model().get_bool(kAtStart) != on) menu.model().adopt(kAtStart, on ? "true" : "false");
    return on;
  }

  std::string with_tag(std::string text) const {
    if (const size_t at = text.find("{tag}"); at != std::string::npos) text.replace(at, 5, answer.tag);
    return text;
  }

  void leave() {
    if (leaving) return;
    REXLOG_WARN("menu: Quit and update accepted -- starting the Updates page, then quitting");
    std::string why;
    leaving = host.quit_and_update && host.quit_and_update(&why);
    if (!leaving) {
      REXLOG_WARN("menu: Quit and update not done: {}", why);
      menu.status(why, true);
    }
  }

  void open_page() {
    if (host.pretend) {
      REXLOG_WARN("menu: a scripted run: the release page {} is NOT opened", answer.page_url);
      return;
    }
    const bool opened = host.open_page(answer.page_url);
    REXLOG_WARN("menu: the release page {} {}", answer.page_url, opened ? "was handed to the browser" : "could not be opened");
    menu.status(opened ? "Release page opened." : "Could not open a browser.", !opened);
  }
};

// Asks before the game ends. The cursor starts on the way back.
std::unique_ptr<Page> confirm_page(const std::shared_ptr<Updates>& u) {
  return std::make_unique<AskPage>("Quit and update", u->with_tag(u->host.quit_question),
                                   std::vector<AskButton>{{"Stay in the game", nullptr}, {"Quit and update", [u] { u->leave(); }}});
}

std::vector<Row> make_rows(const std::shared_ptr<Updates>& u) {
  u->poll();
  const bool at_start = u->at_start();
  const bool newer = u->answered && u->answer.status == Status::Newer;
  std::vector<Row> rows;
  rows.push_back(Row::text("This version", [u] { return "v" + u->host.version; }));
  rows.push_back(Row::action("Check for updates", "Check now", [u] { u->ask(); }));
  const size_t check_row = rows.size() - 1;
  if (u->has_switch()) rows.push_back(Row::setting(kAtStart));   // above all that comes and goes with an answer
  if (u->pending) {
    rows.push_back(Row::text("Newest release", [u] { return "Asking " + u->host.service + "..."; }, Tone::Dim));
    return rows;
  }
  if (!u->answered) {
    rows[check_row].help = "Asks " + u->host.service + " for the newest release.";
    if (!at_start) rows[check_row].help += " Nothing is asked until you press it.";
    return rows;
  }
  // The answer's whole sentence is the help of the row the cursor is on; the row below has the short of it.
  std::string help = u->answer.message + ".";
  switch (u->answer.status) {
    case Status::UpToDate:
      rows.push_back(Row::text("Newest release", [u] { return u->answer.tag + ": you are up to date"; }, Tone::Good));
      break;
    case Status::Newer:
      rows.push_back(Row::text("Newest release", [u] { return u->answer.tag + ": newer than yours"; }, Tone::Good));
      break;
    case Status::Error:
      rows.push_back(Row::text("Newest release", [] { return std::string("Could not check"); }, Tone::Bad));
      if (u->answer.message.rfind("Could not check", 0) == 0) help += " Check the internet connection and try again.";
      break;
  }
  if (newer && u->answer.can_install) {
    rows.push_back(Row::open_page("Quit and update", [u] { return confirm_page(u); }));
    rows.back().help = u->with_tag(u->host.quit_help);
  } else if (newer) {
    help = u->host.by_hand + "\n" + u->answer.page_url;   // the row above already says which release it is
    if (u->host.open_page) {
      rows.push_back(Row::action("Release page", "Open release page", [u] { u->open_page(); }));
    } else {
      rows.push_back(Row::text("Release page", [] { return std::string("See below"); }));
      rows.back().takes_cursor = true;
    }
    rows.back().help = help;
  }
  rows[check_row].help = std::move(help);
  return rows;
}

}  // namespace

std::unique_ptr<Page> MakeUpdatesPage(Menu& menu, std::string title, UpdatesHost host) {
  const auto u = std::shared_ptr<Updates>(new Updates{menu, std::move(host), {}, {}});
  u->add_switch();
  return std::make_unique<RowsPage>(std::move(title), [u] { return make_rows(u); });
}

}  // namespace pmenu::rexglue
