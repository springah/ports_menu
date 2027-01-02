// A page that looks for a newer release when a button is pressed. It asks nobody by itself; a game that checks at every start as
// well does that on its own, and can have the switch for it here. How to ask, to install and to open a page is the host's: this
// knows no address, no updater and no settings file.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "ports_menu/ports_menu.h"

namespace pmenu::rexglue {

struct UpdateAnswer {
  enum class Status { UpToDate, Newer, Error };
  Status status = Status::Error;
  std::string tag;            // "v1.2.3"
  std::string page_url;       // where a person can read about it and get it
  std::string message;        // one sentence, without its full stop
  bool can_install = false;   // Newer: its files are there and this system can install them
};

struct UpdatesHost {
  std::string version;        // this one, "1.2.3"
  std::string service;        // who is asked, "GitHub"
  // Starts the request and returns at once (it runs on a thread of the host's). What it returns is asked every frame the page
  // is shown until it gives the answer and says true.
  using Poll = std::function<bool(UpdateAnswer& answer)>;
  std::function<Poll()> check;
  // Ends the game and starts whatever downloads and installs. False with the reason when it could not be done, and the game
  // goes on.
  std::function<bool(std::string* why)> quit_and_update;
  std::string quit_question;      // on the page that asks first; {tag} is the release
  std::string quit_help;          // under the row that opens that page; {tag} as well
  std::string by_hand;            // a newer release that cannot be installed from here: what to do, the address follows
  std::function<bool(const std::string& url)> open_page;   // in a browser. Null: only the address is shown (there may be no
                                                           // browser, or it would open behind the game)
  bool pretend = false;           // a run nobody watches: open_page is not called, only logged
  // The check at every start, where the game has one. Both set: the page shows the switch. Either null: no such row.
  // The getter is asked every frame the page is shown, and has the new value as soon as the other one returns. That one is
  // called for "Undo changes" too, and for a reset of all settings, which switches the check on. Both on the thread that draws.
  std::function<bool()> check_at_start;            // what the switch says now
  std::function<void(bool)> set_check_at_start;    // the game keeps it (its settings file)
};

// `menu` outlives the page. Its model keeps `set_check_at_start`, in a setting of its own that is in no file.
std::unique_ptr<Page> MakeUpdatesPage(Menu& menu, std::string title, UpdatesHost host);

}  // namespace pmenu::rexglue
