// The set-up window's pages: what a game that runs from the player's own copy shows before it starts. Setup (what will be read, a
// file, a folder, a typed path), Working (the install, with Cancel), Done (how it went, "Play"), Updates, and Damaged (why the game
// that is there does not start; no "Play"). They are drawn in the look of setup_look.h.
//
// The pages know no file format, no network and no game. The game fills in a SetupHost; what it leaves out is not there: without
// `choose` there is no "Add a file...", without `whole` nobody looks whether the files are damaged, and so on. Every sentence is in
// SetupWords, which has a whole set to begin with.
//
//   pmenu::SetupHost host;
//   host.title = "A game v1.0";
//   host.name = "A game";
//   host.pick_font = [](ImVec2 display) { return ...; };
//   host.install = [](const std::vector<std::filesystem::path>& from, bool no_copy, pmenu::SetupProgress& progress) { ... };
//   host.has_game = ...;  host.play = ...;  host.quit = ...;
//   auto pages = std::make_unique<pmenu::SetupPages>(std::move(host));
//   // every frame, inside the host's ImGui frame:
//   pages->draw(io.DisplaySize);
//   if (pages->finished()) pages.reset();     // "Play" was pressed, and host.play has been called
//
// Threads. Everything here is for the thread that draws, and every function of the host's is called on it, with one exception:
// SetupHost::install runs on a worker thread of the pages' own. It reports through its SetupProgress and touches nothing else of the
// pages'. The updater works on threads of its own and is asked once a frame how it stands. The library holds no lock while it calls
// the host. A function of the host's must not destroy the pages, nor draw them: it notes that they can go, and the host lets them go
// after draw().
//
// Pad and keyboard go through ImGui's own navigation, which the host switches on (ImGuiConfigFlags_NavEnable...). Nothing here makes
// a texture.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "ports_menu/setup_look.h"

namespace pmenu {

// ------------------------------------------------------------------------------------------------------------------
// The words
// ------------------------------------------------------------------------------------------------------------------

// Every text of the pages. A game changes single ones: host.words.install = "Copy". In each of them the library puts
//   {name} {platform} {version} {size} {program} {settings}   what SetupHost says under these names
//   {drop_folder}   the whole path of SetupHost::drop_folder       {folder}   the name of the folder Install copies into
// and, where it says so beside the text, one or two more. A value that is empty takes the brackets around it away as well:
// "the game ({size}) into" becomes "the game into". An unknown {word} stays as it is.
// A text that is empty is not shown; a button always needs one.
struct SetupWords {
  // Setup: what it is about, by SetupHost::reason. no_game_plain is no_game for a host that opens no archives.
  std::string no_game =
      "This program runs from your own copy of {name} ({platform}). Put it in the gamedata folder ({drop_folder}), or add it here: the "
      "game package copied off your console (a file with a long hexadecimal name), a folder it was unpacked to, or a zip / 7z / rar "
      "file holding either. Files are recognised by what they hold, not by name.";
  std::string no_game_plain =
      "This program runs from your own copy of {name} ({platform}). Put it in the gamedata folder ({drop_folder}), or add it here: the "
      "game package copied off your console (a file with a long hexadecimal name) or a folder it was unpacked to. Files are recognised "
      "by what they hold, not by name.";
  std::string new_files = "New files were found in the gamedata folder since the last set-up. Install them now?";
  std::string asked =
      "Set-up. Add your game files, then press Install (puts the game where this program looks for it) or Play from where it is.";
  std::string game_missing =   // {path}
      "The game you chose to play from is not there any more:\n{path}\nPut it back where it was and start again, or add your game files "
      "below.";
  std::string damaged_here = "The game that is there now is damaged. Add your game files again and install them.";
  std::string damaged_copy = "There is an installed copy too, but it is damaged. Add your game files again and install them.";
  std::string damaged_own_change;   // behind both of these: what a player does who changed a file himself

  // Setup: the list and what goes onto it.
  std::string new_or_changed = "New or changed:";
  std::string and_more = "   and {count} more";   // {count}
  std::string add_file = "Add a file...";
  std::string add_folder = "Add a folder...";
  std::string choose_file_title = "Pick your {name} package (or an archive holding it)";   // for the system's own dialogs
  std::string choose_folder_title = "Pick the folder that holds your game files";
  std::string or_drop = "or drop a file on this window";
  std::string or_type = "Or type a path:";
  std::string type_path = "Type or paste the path of your game package, or of the folder it was unpacked to:";   // without choosers
  std::string add = "Add";
  std::string nothing_yet = "Nothing to read yet.";
  std::string will_be_read = "Will be read:";
  std::string remove = "Remove";
  std::string is_folder = "(folder)";
  std::string not_found = "Not found: {path}";                   // {path}
  std::string in_list = "{path} is in the list already.";        // {path}
  std::string only_read = "Your files are only read, never changed or moved.";
  std::string which_way =   // {path}: the game that can be played where it is
      "Install copies the game ({size}) into {folder} and plays from there. Play from where it is copies nothing and plays from {path}, "
      "which must stay where it is.";

  // Buttons.
  std::string install = "Install";
  std::string play_in_place = "Play from where it is";
  std::string add_new_files = "Add the new files";
  std::string play_installed = "Play the installed copy";
  std::string play = "Play";
  std::string skip = "Skip";
  std::string check_updates = "Check for updates";
  std::string quit = "Quit";
  std::string cancel = "Cancel";
  std::string back = "Back";
  std::string add_more = "Add more files";
  std::string add_your_files = "Add your game files";

  // Working, and the results that the install says nothing about itself.
  std::string installing = "Installing your game files...";
  std::string working = "working...";
  std::string done_ok = "Ready to play.";
  std::string done_failed = "The install stopped.";
  std::string done_cancelled = "Cancelled.";
  std::string done_no_game = "No game files were found in what you added.";
  std::string stopped_on_error = "The install stopped on an error: {error}";   // {error}: what it threw
  std::string stopped_on_unknown = "The install stopped on an unknown error.";

  // Updates. {tag}: the release's name, as "v1.1".
  std::string updates = "Updates";
  std::string asking = "Asking GitHub for the newest release...";
  std::string checking = "checking...";
  std::string replaces =
      "Download and install replaces {program} and the files that came with it. Your game files, saved games and {settings} are not touched.";
  std::string no_download = "That release has no download this program can install by itself.";
  std::string by_hand =   // where SetupUpdates::installs is false
      "This program does not install it by itself on this system: download the new version from the release page.";
  std::string browser_failed = "Could not open a browser: {url}";   // {url}
  std::string stage_download = "Downloading {tag}...";
  std::string stage_check = "Checking {tag}...";
  std::string stage_unpack = "Unpacking {tag}...";
  std::string stage_exchange = "Installing {tag}...";
  std::string stage_other = "Preparing {tag}...";
  std::string megabytes = "{done} of {total} MB";   // {done} {total}
  std::string exchanging = "The files are being put in place.";
  std::string exchanging_closes = "The files are being put in place. This window closes by itself as soon as that is done.";
  std::string download_install = "Download and install";
  std::string release_page = "Open the release page";
  std::string check_again = "Check again";
  std::string restart = "Restart now";

  // While the program waits for that answer at its start, before there are pages: a notice alone on the empty window. The pages do not
  // show it; CheckingFrames (ports_menu_rexglue/setup_dialog.h) does, as it is: nothing is put in for a {word}.
  std::string checking_at_start = "Checking for updates...";
  // The question about a newer version that was found at the program's start (SetupUpdates::at_start). {tag} as above.
  std::string question_title = "{tag} is out";
  std::string question =
      "This is v{version}. Update now? The game restarts when it is done. Your game files, saved games and {settings} are not touched.";
  // Only where SetupUpdates::keeps_previous is true. It must not promise more: whether it can be done shows at the new version's first start.
  std::string question_kept =
      "This version's files are then put in a folder named previous version beside the program, if that can be done.";
  std::string yes_update = "Yes, update";
  std::string not_now = "Not now";
  std::string skip_version = "Skip this version";
  std::string found_at_start = "{tag} is out. This is v{version}.";   // on the Setup page, when the answer comes while it is up
  // In the running game, where nothing is installed by itself: see setup_update_notice.
  std::string update_notice = "{tag} is out (this is v{version}). Settings, Updates says where to get it.";
};

// The sentence for a game that shows a notice in place of the question (its Menu::notice), as on a system where SetupUpdates::installs is
// false. `tag` is the release's name, "v1.1", and `version` this one's, "1.0". It needs no pages and no window.
std::string setup_update_notice(const std::string& tag, const std::string& version, const SetupWords& words = {});

// What the library fills its words in with: {key} by its value, once and from left to right, so that a value which itself holds
// a {key} (a folder's name may) stays as it is. Brackets around an empty value go with it, and the blank before them.
std::string setup_fill(const std::string& text, const std::vector<std::pair<std::string, std::string>>& values);

// ------------------------------------------------------------------------------------------------------------------
// The install
// ------------------------------------------------------------------------------------------------------------------

// The one thing that the worker and the drawing thread share. The worker calls line, item and fraction whenever it likes, until `install`
// returns: after that it is gone, also for threads that the install began itself.
class SetupProgress {
 public:
  // True: stop as soon as possible, and answer Cancelled. Set by "Cancel", and when the pages go, which then wait for the worker: an
  // install that does not look at it keeps the window.
  std::atomic<bool> cancel{false};

  void line(std::string text);    // one more line of the log on the page
  void item(std::string text);    // what it is at now, one line under the log
  void fraction(float done);      // 0 to 1; below 0: not known, as at the start

 private:
  friend class SetupPages;
  std::mutex mutex_;
  std::vector<std::string> lines_;   // those the page has not taken yet
  std::string item_;
  float fraction_ = -1.0f;
};

struct SetupResult {
  enum class Kind {
    Ok,         // the game is in place
    NoGame,     // what was read holds no game
    Nothing,    // nothing in it was recognised
    Refused,    // a game, but not one for this program
    Failed,
    Cancelled,
  };
  Kind kind = Kind::Failed;
  std::string headline;                               // empty: the words' own for this kind
  std::vector<std::pair<Tone, std::string>> lines;    // what the page lists; one that is the headline is left out
  std::filesystem::path game_root;                    // from where "Play" plays after this, whatever the kind; empty: as before
  enum class Remember { Keep, Clear, Set };           // for SetupHost::remember_game, after Ok: nothing, an empty path, game_root
  Remember remember = Remember::Keep;
};

// ------------------------------------------------------------------------------------------------------------------
// The updates
// ------------------------------------------------------------------------------------------------------------------

struct SetupRelease {
  enum class State { UpToDate, Newer, Failed };
  State state = State::Failed;
  std::string message;        // a line for the player: what came of the question
  std::string tag;            // "v1.1"
  std::string page_url;
  bool installable = false;   // it has a download that `install` can install
  bool skipped = false;       // the player does not want to be asked about it (at_start alone); the Updates page shows it all the same
};

struct SetupUpdateStep {
  enum class Stage { Other, Download, Check, Unpack, Exchange };   // Exchange: files are being replaced, it cannot be cancelled now
  Stage stage = Stage::Other;
  uint64_t done = 0, total = 0;   // bytes, while it is Download; total 0: not known
};

struct SetupUpdateResult {
  bool ok = false;
  std::string message;
};

// The updater. Each function is called on the drawing thread and has to return at once. Those that start something are answered by
// the one below them, which is asked once a frame until it says true.
struct SetupUpdates {
  std::string off;        // not empty: said at the foot of the Setup page in place of the button, such as who updates the game
  bool installs = true;   // false: on this system the player installs it by hand
  std::function<void()> check;                              // empty: no "Check for updates"
  std::function<bool(SetupRelease&)> checked;
  std::function<void(const SetupRelease&)> install;         // download and install
  std::function<SetupUpdateStep()> step;                    // how far it is; without it nobody knows when files are being replaced
  std::function<void()> cancel;
  std::function<bool(SetupUpdateResult&)> installed;
  // The program's files are another version's than the running program's, or a mixture: no "Play" then, and no "Back". Asked after an
  // install and after a restart that failed. Empty: they are after an install that worked.
  std::function<bool()> files_changed;
  std::function<bool(std::string* why)> restart;            // starts the new program; true: SetupHost::quit is called next
  std::function<bool(const std::string& url)> open_page;    // empty: no such button, and the address is shown instead

  // What the program asked by itself when it started, before there were pages. Called once a frame until it says true, as `checked` is.
  // What it answers is not asked for again: the Updates page shows it until the player presses "Check again". Failed: no answer, and then
  // "Check for updates" asks as ever.
  // A newer release that can be installed here and is not skipped is a question, if it is known by the first picture: "Yes, update" goes
  // on with install and, when that has worked, with restart, by itself; "Not now", Escape and B leave it at that; "Skip this version"
  // calls `skip` first. It is asked once. Where nothing can be installed there is none (setup_update_notice is for that), nor with
  // open_updates, auto_source or `off`. An answer that comes later is a line on the Setup page: nothing moves under the player's hands.
  // A newer one that is not `installable`, where others are installed, has no files yet: it counts as Failed.
  std::function<bool(SetupRelease&)> at_start;
  std::function<void(const std::string& tag)> skip;         // not to be asked about this one again: the game writes it down; empty: no button
  bool keeps_previous = false;                              // the updater keeps the version before (its Config::keep_previous): says so
};

// ------------------------------------------------------------------------------------------------------------------
// The game
// ------------------------------------------------------------------------------------------------------------------

enum class SetupReason {
  NoGame,        // there is none yet
  NewFiles,      // there is one, and the drop folder has files that were not there before
  Asked,         // the player asked for the set-up
  GameMissing,   // the folder he chose to play from is gone
  Update,        // nothing but a newer version (SetupUpdates::at_start): the game was about to start, and does after "Not now". has_game
                 // and whole are not asked for that, why_not is. Should there be nothing to ask, the game starts with the first picture
};

struct SetupSource {
  std::filesystem::path path;
  std::string text;         // its row; "" from `describe`: there is no such thing
  bool automatic = false;   // the drop folder: without "Remove", and drop_folder_seen is called once it has been read
};

// What a `chosen` may answer: the system's dialog is still up, it has an answer, it was closed, or it did not work.
enum class SetupChoice { Waiting, Chosen, Closed, Failed };

// It is handed over by moving it, and can always be moved. That it can be copied is no promise.
struct SetupHost {
  SetupWords words;
  std::string title;                       // of the window
  std::string name, platform, version;     // "A game", "the console it is from", "1.0": for the words
  std::string size;                        // "about 230 MB": what Install copies
  std::string program, settings;           // "game.exe", "game.ini": what an update replaces, and what it leaves alone
  std::function<ImFont*(ImVec2 display)> pick_font;   // never leave it out: see SetupLook::font
  Theme theme;

  // Why the window is up.
  SetupReason reason = SetupReason::NoGame;
  std::filesystem::path missing_path;      // GameMissing: that folder
  std::string damaged;                     // not empty: the window opens on the page Damaged, with this text. There is a game then, and it is
                                           // damaged: has_game and whole are not asked until an install has run or look_again is called
  std::string warning;                     // one more sentence on the Setup page, such as about saved games in another place
  std::filesystem::path game_root;         // the game that is there, or the place for it
  std::filesystem::path install_root;      // where Install puts the game
  bool game_in_place = false;              // game_root is a folder of the player's ("Play from where it is")

  // The folder that is read by itself.
  std::filesystem::path drop_folder;
  std::vector<SetupSource> sources;        // what is on the list from the start
  std::vector<std::string> new_files;      // NewFiles: their names
  std::function<void()> drop_folder_seen;  // its files have been read, or the player skipped them

  // Adding files.
  bool opens_archives = true;              // the install can open a zip and the like: says so
  std::function<void(bool folder, const std::string& title)> choose;   // opens the system's dialog, returns at once; empty: no buttons for it
  // How that dialog stands, asked once a frame until it is not Waiting; the page is greyed out meanwhile. Empty: the host calls
  // add_source when it has an answer, and nothing is greyed out.
  std::function<SetupChoice(std::filesystem::path& chosen, std::string& error)> chosen;
  std::function<SetupSource(const std::filesystem::path&)> describe;   // the row for a source; empty: its path and its size
  std::function<std::filesystem::path(const std::vector<std::filesystem::path>&)> play_in_place;   // quick: the game among these that
                                                                       // can be played where it is, or ""; empty: no such button

  // The worker thread. It must never wait for the thread that draws (a message box on it, a call into it whose end is waited for): when
  // the window closes, that thread waits for the install, and the program would hang for good.
  std::function<SetupResult(const std::vector<std::filesystem::path>& sources, bool no_copy, SetupProgress&)> install;

  // The game.
  std::function<bool(const std::filesystem::path& root)> has_game;         // is there one? Without this there is no "Play"
  std::function<bool(const std::filesystem::path& root)> whole;            // are its files all right? It may read them: asked when the
                                                                           // window opens, after an install and by look_again
  std::function<std::string(const std::filesystem::path& root)> why_not;   // before "Play": why it cannot start, for Damaged; "": it can
  std::function<void(const std::filesystem::path& root)> remember_game;    // the folder to play from next time; "": its own
  // Both are called from inside draw(), and either may end the process there and then and never return: nothing of the library's needs
  // its destructor to have run. An install that was going on is cut off in the middle then; the next start has to clear up after it.
  std::function<void(const std::filesystem::path& root)> play;             // once; finished() is true after it
  std::function<void()> quit;

  SetupUpdates updates;
  bool open_updates = false;               // the window opens on Updates and asks at once

  // Runs that nobody watches.
  std::filesystem::path auto_source;       // install from this at once, then play
  bool auto_no_copy = false;
  bool stay_on_result = false;             // but do not play by itself
  std::function<void(const std::string& line)> log;   // what the program's log should have
  bool log_input = false;                  // the mouse and the presses as well
  // A test presses a button of the Updates page: asked for "install", "cancel", "restart" and "quit" (while files are being
  // replaced) while that button could be pressed; true presses it, install, restart and quit once only. The question asks for "yes",
  // "not now" and "skip".
  std::function<bool(const char* button)> test_press;
  // Called behind every button, box and list as it is drawn (ImGui::IsItemFocused and the like are about it), with its label; the
  // box is "the path" and every list "the list". For scripts that follow the cursor.
  std::function<void(const std::string& label, bool in_foot, bool pressed)> drawn;
};

// How an update stands, for a program that wants to end: see SetupPages::exchange.
enum class SetupExchange { None, GoesOn, Done, Failed };

// ------------------------------------------------------------------------------------------------------------------
// The pages
// ------------------------------------------------------------------------------------------------------------------
class SetupPages {
 public:
  enum class Page { Setup, Working, Done, Updates, Damaged };

  explicit SetupPages(SetupHost host);
  ~SetupPages();   // an install that runs is told to stop, and waited for
  SetupPages(const SetupPages&) = delete;
  SetupPages& operator=(const SetupPages&) = delete;

  void draw(ImVec2 display);
  bool finished() const;      // "Play": nothing is drawn any more
  Page page() const;

  void add_source(const std::filesystem::path& path);   // a file or folder that was dropped on the window or chosen. Only on the thread
                                                        // that draws: the list has no lock
  void look_again();          // the window has the focus again: a damaged game may have been put right

  // For a program that was asked to end, by "Quit" or by its window's close button: it must not end while an update is replacing its
  // files, and nothing else here holds it up. Every time it is asked: will_close(true), then exchange(), and while that says GoesOn
  // again and again, a tenth of a second apart and with an end to the patience (15 seconds, say). Three cases: not yet over (GoesOn),
  // over and well or nothing was going on (Done, None), over and failed and not yet seen (Failed).
  //   None     it can end: nothing is going on, or what ended has been answered already. A download that was going on, or the check or
  //            the unpacking behind it, has been cancelled by this question.
  //   GoesOn   the files are being replaced at this moment. The page says that the window closes by itself as soon as that is done.
  //   Done     that is over, and it can end.
  //   Failed   that is over and went wrong, and the page says why: it should stay this time, for the player to see it.
  // Done and Failed are only for an update whose end came while the program waited for it, and each is said once. With any answer but
  // GoesOn the wish to end is over as well, and the next one is asked about anew: so the second "Quit" always ends the program, and so
  // does the first when the player has the failure or his own "Cancel" in front of him already.
  // Without will_close(true) the answer is always None. will_close(false): the program does not end after all.
  // It takes the updater's answer as draw does, so it also works while nothing is drawn.
  //
  // KEEP THE UPDATER'S OWN HOLD. The pages only know what the updater last told them. An updater on a thread of its own could begin
  // to replace files right after a None, and the pages cannot prevent that: a program whose updater has a lock against ending (one
  // that is taken while files are replaced) asks that lock as well, every time, and ends only when both agree.
  // And ASK IN THIS ORDER EVERY TIME, also when it tries again a tenth of a second later: will_close(true), then exchange(). A retry
  // that calls exchange() alone gets None from then on, since with any answer but GoesOn the wish to end is over: an update that has
  // failed meanwhile would then close the window without the player being told why.
  void will_close(bool will);
  SetupExchange exchange();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace pmenu
