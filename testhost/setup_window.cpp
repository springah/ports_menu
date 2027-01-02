#include "setup_window.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <thread>

#include "imgui_internal.h"   // whether an item was drawn whole, and how far the page is scrolled

namespace testhost {

using namespace pmenu;
namespace fs = std::filesystem;

namespace {
const std::string kLongPath = here("D:\\Games\\Stand-in Collection\\a folder with a long name\\another folder under it\\unpacked\\stand-in game");
const std::string kPackage = here("D:\\Downloads\\0123456789ABCDEF"), kGame = here("D:\\Games\\Stand-in\\game");
constexpr int kSteps = 60;   // pictures: one second
constexpr uint64_t kMegabyte = 1ull << 20;
}  // namespace

std::string here(std::string text) {
#ifndef _WIN32
  for (const char* drive : {"C:\\", "D:\\"})
    for (size_t at; (at = text.find(drive)) != std::string::npos;) text.replace(at, 3, "/");
  std::replace(text.begin(), text.end(), '\\', '/');
#endif
  return text;
}

// The fake install goes one step with every picture, and the picture waits for it: so a script sees the same every time. Its own
// thread it has all the same, as a real one.
struct SetupStand::Work {
  std::mutex mutex;
  std::condition_variable moved;
  int asked = 0, done = 0;
  int begun = 0, ended = 0;   // runs: begun as the pages show it, ended as the worker says
  bool at_once = false, stands = false;   // stands: it stops half-way, until it is cancelled or told to go on
  std::string how = "ok";     // what becomes of it: ok, fails, throws, nothing, refused; set before it begins

  SetupResult run(bool no_copy, SetupProgress& progress) {
    struct Leave {
      Work& w;
      ~Leave() {
        const std::lock_guard<std::mutex> lock(w.mutex);
        w.asked = w.done = 0;
        ++w.ended;
        w.moved.notify_all();
      }
    } leave{*this};
    SetupResult result;
    progress.line("Read files\\ (694 file(s), 1.2 GB).");
    for (int i = 1; i <= kSteps && !at_once; ++i) {
      {
        std::unique_lock<std::mutex> lock(mutex);
        while (!progress.cancel && (asked < i || (stands && i > 25))) moved.wait_for(lock, std::chrono::milliseconds(1));
      }
      if (progress.cancel) {
        result.kind = SetupResult::Kind::Cancelled;
        result.headline = "Cancelled. Nothing was changed.";
        return result;
      }
      if (i == kSteps / 2 && how == "throws") throw std::runtime_error("the disk is full");
      progress.line("Copied data\\level" + std::to_string(i) + ".bin");
      progress.item("data\\level" + std::to_string(i + 1) + ".bin");
      if (i >= 5) progress.fraction(float(i) / kSteps);
      const std::lock_guard<std::mutex> lock(mutex);
      done = i;
      moved.notify_all();
    }
    if (how == "throws") throw std::runtime_error("the disk is full");
    if (how == "ok") {
      result.kind = SetupResult::Kind::Ok;
      result.headline = no_copy ? "Ready to play from " + kLongPath + ". Nothing was copied; that folder must stay where it is."
                                : "Stand-in Game is installed in " + kGame + " (694 files, 1.2 GB).";
      result.lines = {{Tone::Normal, "Read files\\ (694 file(s), 1.2 GB)."},
                      {Tone::Good, "Found the game's program, and it is the right version."},
                      {Tone::Marker, "2 files were not needed and stay where they are."},
                      {Tone::Good, result.headline}};
      result.game_root = no_copy ? kLongPath : kGame;
      result.remember = no_copy ? SetupResult::Remember::Set : SetupResult::Remember::Clear;
    } else if (how == "fails") {
      result.headline = "The install stopped: " + kPackage + " is damaged, it ends too early. Nothing was changed.";
      result.lines = {{Tone::Normal, "Read files\\ (694 file(s), 1.2 GB)."}, {Tone::Bad, kPackage + " ends too early."}};
    } else if (how == "nothing") {
      result.kind = SetupResult::Kind::Nothing;   // (without a headline: the library's own)
    } else {
      result.kind = SetupResult::Kind::Refused;
      result.headline = "These game files are another version than the one this program was made for. Nothing was installed.";
    }
    return result;
  }

  void step() {
    std::unique_lock<std::mutex> lock(mutex);
    if (ended >= begun) return;
    ++asked;
    moved.notify_all();
    const int want = std::min(asked, stands ? 25 : kSteps);
    while (ended < begun && done < want) moved.wait_for(lock, std::chrono::milliseconds(1));
  }
  void stand(bool still) {
    const std::lock_guard<std::mutex> lock(mutex);
    stands = still;
  }
};

SetupStand::SetupStand(std::vector<std::string>& log) : log_(log), work_(std::make_shared<Work>()) {
  host_.title = kTitle;
  host_.name = "Stand-in Game";
  host_.platform = "the console it is from";
  host_.version = "0.1";
  host_.size = "about 1.2 GB";
  host_.program = "standin.exe";
  host_.settings = "standin.ini";
  host_.game_root = host_.install_root = kGame;
  host_.drop_folder = here("D:\\Games\\Stand-in\\gamedata");
}

SetupStand::~SetupStand() {
  pages_.reset();
  if (!worker_gone()) log_.push_back("setup: a worker was left behind");
}

bool SetupStand::worker_gone() const {
  const std::lock_guard<std::mutex> lock(work_->mutex);
  return work_->ended == work_->begun;
}

void SetupStand::nap() { std::this_thread::sleep_for(std::chrono::milliseconds(5)); }

bool SetupStand::say(const std::string& word) {
  // the window: before the first picture
  if (word == "first") host_.reason = SetupReason::NoGame;
  else if (word == "asked") host_.reason = SetupReason::Asked;
  else if (word == "game") has_game_ = true;                       // there is one
  else if (word == "damaged-game") has_game_ = damaged_ = true;    // there is one, and `whole` says no
  else if (word == "missing") host_.reason = SetupReason::GameMissing, host_.missing_path = kLongPath;
  else if (word == "new-files") {
    host_.reason = SetupReason::NewFiles;
    for (int i = 1; i <= 8; ++i) host_.new_files.push_back("extra\\track " + std::to_string(i) + ".bin");
  } else if (word == "played-in-place") host_.game_in_place = true;
  else if (word == "damaged") {
    host_.reason = SetupReason::Asked;
    has_game_ = damaged_ = true;
    host_.damaged = here("Stand-in Game did not start: one of its files is damaged.\n\ndata\\level7.bin\nin D:\\Games\\Stand-in\\game\n\nAdd your "
                         "game files again with the button below, and install them: your game package, or the folder it was unpacked to. The "
                         "files that are there now are kept (in a folder named game.before, if they are replaced). Your settings and saves "
                         "stay.");
  } else if (word == "cannot-start") why_not_ = "Stand-in Game did not start: one of its files is missing.";   // asked at "Play"
  else if (word == "files") files_ = true;
  else if (word == "in-place") in_place_ = true;
  else if (word == "old-saves") host_.warning = here(
      "Your earlier saves are still in C:\\Users\\Player\\Documents\\stand-in, and this start uses D:\\Games\\Stand-in\\saves: to go on with them, "
      "quit, copy what is in the first folder into the second, and start again.");
  else if (word == "launcher") host_.updates.off = "The launcher started the game and updates it (the variable STAND_IN_LAUNCHER is set).";
  else if (word == "no-chooser") host_.choose = nullptr, chooser_ = "none", host_.opens_archives = false;
  else if (word == "working") host_.auto_source = kPackage, work_->stand(true);
  else if (word == "done") host_.auto_source = kPackage, host_.stay_on_result = true, work_->at_once = true;
  else if (word == "updates") host_.open_updates = true, host_.reason = SetupReason::Asked;
  // what the program asked at its start: "start" (the answer is release_, as with the button), and that the window is up for that alone
  else if (word == "start") start_ = true;
  else if (word == "for-update") host_.reason = SetupReason::Update, has_game_ = start_ = true;
  else if (word == "skipped") skipped_ = true;       // the player has skipped that release before
  else if (word == "cannot-skip") can_skip_ = false;
  else if (word == "keeps-previous") host_.updates.keeps_previous = true;
  else if (word == "by-hand") host_.updates.installs = false;
  else if (word == "no-browser") browser_ = false;
  // the system's own dialog
  else if (word == "chooser-waits") chooser_ = "waits";
  else if (word == "chosen") chooser_ = "chosen";
  else if (word == "chooser-closed") chooser_ = "closed";
  else if (word == "chooser-fails") chooser_ = "fails";
  else if (word == "add") pages_ ? pages_->add_source(kLongPath) : void();   // as if dropped on the window
  else if (word == "add-nothing") pages_ ? pages_->add_source(here("D:\\Downloads\\nothing here")) : void();
  else if (word == "look-again") pages_ ? pages_->look_again() : void();
  else if (word == "put-right") damaged_ = false, why_not_.clear();
  // the install
  else if (word == "install-ok") work_->how = "ok";
  else if (word == "install-fails") work_->how = "fails";
  else if (word == "install-throws") work_->how = "throws";
  else if (word == "install-nothing") work_->how = "nothing";
  else if (word == "install-refused") work_->how = "refused";
  else if (word == "install-stands") work_->stand(true);
  else if (word == "install-goes-on") work_->stand(false);
  // the updater: what the question is answered with (nothing: no answer yet), and how far the update is
  else if (word == "newer" || word == "up-to-date" || word == "no-answer" || word == "no-download") release_ = word;
  else if (word == "download") step_ = {SetupUpdateStep::Stage::Download, uint64_t(16.3 * kMegabyte), uint64_t(38.7 * kMegabyte)};
  else if (word == "checking") step_.stage = SetupUpdateStep::Stage::Check;
  else if (word == "unpacking") step_.stage = SetupUpdateStep::Stage::Unpack;
  else if (word == "exchanging") step_.stage = SetupUpdateStep::Stage::Exchange;
  else if (word == "updated" || word == "update-fails") outcome_ = word;
  else if (word == "update-mixed") outcome_ = "update-fails", mixed_ = true;   // and the files are not one version any more
  else if (word == "installs-update" || word == "restarts" || word == "says-yes") {   // as if "Download and install" was pressed, "Restart now"
    host_.test_press = [before = host_.test_press,                                     // and "Yes, update"; before the first picture
                        which = std::string(word == "restarts" ? "restart" : word == "says-yes" ? "yes" : "install")](const char* button) {
      return which == button || (before && before(button));
    };
  } else if (word == "restart-fails") restart_fails_ = true;
  else if (word == "will-close") pages_ ? pages_->will_close(true) : void();
  else return false;
  return true;
}

void SetupStand::fill_host() {
  const auto say = [this](const std::string& line) { log_.push_back("setup: " + line); };
  host_.log = say;
  host_.pick_font = [this](ImVec2) { return font_; };
  host_.quit = [this, say] {
    say("quit");
    wants_quit = true;
  };
  host_.play = [say](const fs::path& root) { say("play from " + root.string()); };
  host_.remember_game = [this, say](const fs::path& root) {   // (after an install that worked)
    say("remember \"" + root.string() + "\"");
    has_game_ = true;
    damaged_ = false;
  };
  host_.drop_folder_seen = [say] { say("the drop folder was seen"); };
  host_.has_game = [this](const fs::path&) { return has_game_; };
  host_.whole = [this](const fs::path&) { return !damaged_; };
  host_.why_not = [this](const fs::path&) { return why_not_; };
  host_.install = [work = work_](const std::vector<fs::path>&, bool no_copy, SetupProgress& progress) { return work->run(no_copy, progress); };
  host_.describe = [](const fs::path& path) {
    SetupSource row;
    const std::string name = path.string();
    if (name.find("nothing") == std::string::npos) row.text = name + (name == kLongPath ? "  (folder)" : "  (1.2 GB)");
    return row;
  };
  if (in_place_) host_.play_in_place = [](const std::vector<fs::path>&) { return fs::path(kLongPath); };
  if (chooser_ != "none") {
    host_.choose = [this, say](bool folder, const std::string& title) {
      say(std::string(folder ? "choose a folder: " : "choose a file: ") + title);
      if (chooser_.empty()) chooser_ = "chosen";
    };
    host_.chosen = [this](fs::path& path, std::string& error) {
      const std::string now = std::exchange(chooser_, chooser_ == "waits" ? "waits" : "");
      if (now == "waits") return SetupChoice::Waiting;
      if (now == "closed") return SetupChoice::Closed;
      if (now == "fails") {
        error = "The system could not open its dialog (code 5). Type the path instead.";
        return SetupChoice::Failed;
      }
      path = kPackage;
      return SetupChoice::Chosen;
    };
  }
  if (files_) {
    host_.sources.push_back({host_.drop_folder, "gamedata\\  (694 file(s), 1.2 GB)", true});
    for (const std::string& path : {kLongPath, kPackage}) {
      host_.sources.push_back(host_.describe(path));
      host_.sources.back().path = path;
    }
  }

  SetupUpdates& u = host_.updates;
  u.check = [say] { say("asks for the newest release"); };
  u.checked = [this](SetupRelease& release) {
    if (release_.empty()) return false;
    release.tag = "v0.2";
    release.page_url = "https://example.invalid/stand-in/releases/tag/v0.2";
    if (release_ == "up-to-date") {
      release.state = SetupRelease::State::UpToDate;
      release.message = "You are up to date (v0.1; the newest release is v0.1)";
    } else if (release_ == "no-answer") {
      release.message = "Could not check for updates: there is no connection";
    } else {
      release.state = SetupRelease::State::Newer;
      release.message = "v0.2 is available (this is v0.1)";
      release.installable = release_ == "newer";
    }
    return true;
  };
  if (start_)
    u.at_start = [this, answer = u.checked](SetupRelease& release) {
      release.skipped = skipped_;
      return answer(release);
    };
  if (can_skip_) u.skip = [say](const std::string& tag) { say("writes down to skip " + tag); };
  u.install = [this, say](const SetupRelease& release) {
    say("installs " + release.tag);
    cancelled_ = mixed_ = false;
    outcome_.clear();
    step_ = {SetupUpdateStep::Stage::Download, uint64_t(16.3 * kMegabyte), uint64_t(38.7 * kMegabyte)};
  };
  u.step = [this] { return step_; };
  u.cancel = [this, say] {
    say("cancels the update");
    cancelled_ = true;
  };
  u.installed = [this](SetupUpdateResult& result) {
    if (!cancelled_ && outcome_.empty()) return false;
    result.ok = !cancelled_ && outcome_ == "updated";
    result.message = cancelled_ ? "Cancelled; nothing was changed"
                     : result.ok ? "Updated to v0.2. Restart to use it."
                     : mixed_    ? "standin.exe could not be put in place (access denied); the next start puts the files right"
                                 : "Update failed: the connection was lost";
    return true;
  };
  u.files_changed = [this] { return !cancelled_ && (outcome_ == "updated" || mixed_); };
  u.restart = [this, say](std::string* why) {
    say("restarts");
    if (!restart_fails_) return true;
    outcome_ = "update-fails";
    *why = "The new version could not be started (a virus scanner may have blocked or removed it). The version from before is back in place.";
    return false;
  };
  if (browser_)
    u.open_page = [say](const std::string& url) {
      say("opens " + url);
      return false;   // as where no browser comes up; a script sees what is said then
    };

  host_.drawn = [this, say](const std::string& label, bool in_foot, bool pressed) {
    if (ImGui::IsItemFocused()) focus_ = label;
    if (pressed) say(label);
    const ImGuiWindow* const w = ImGui::GetCurrentWindow();
    if (in_foot && !w->ClipRect.Contains(ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()))) buttons_seen_ = false;
    if (!(ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) && label != "the list")
      items_.push_back({label, ImGui::GetItemID(), ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()).GetCenter()});
  };
}

void SetupStand::make_pages() {
  fill_host();
  pages_ = std::make_unique<SetupPages>(std::move(host_));
}

void SetupStand::draw(ImVec2 display, ImFont* font) {
  font_ = font;
  if (!pages_) make_pages();
  work_->step();
  focus_.clear();
  items_.clear();
  buttons_seen_ = true;
  const bool worked = page() == "working";
  pages_->draw(display);
  if (worked || page() != "working") return;
  const std::lock_guard<std::mutex> lock(work_->mutex);
  ++work_->begun;
}

std::string SetupStand::page() const {
  if (!pages_) return "none";
  if (pages_->finished()) return "finished";
  switch (pages_->page()) {
    case SetupPages::Page::Setup: return "setup";
    case SetupPages::Page::Working: return "working";
    case SetupPages::Page::Done: return "done";
    case SetupPages::Page::Updates: return "updates";
    case SetupPages::Page::Damaged: return "damaged";
  }
  return "none";
}

const char* SetupStand::page_at() const {
  const std::string start = std::string(kTitle) + "##setup_pages/page_";
  for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
    if (w->WasActive && std::strncmp(w->Name, start.c_str(), start.size()) == 0)
      return w->ScrollMax.y <= 0.0f ? "whole" : w->Scroll.y <= 0.0f ? "top" : w->Scroll.y >= w->ScrollMax.y ? "end" : "between";
  return "no page";
}

}  // namespace testhost
