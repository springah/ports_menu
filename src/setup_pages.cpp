// The set-up window's pages: what they show, where the cursor goes, the install's thread, and how the updater is asked.
#include "ports_menu/setup_pages.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <exception>
#include <system_error>
#include <thread>

#include "imgui_internal.h"   // the raw state of a key

namespace pmenu {

namespace fs = std::filesystem;

namespace {

constexpr size_t kMostLogLines = 300;
constexpr size_t kMostNewFiles = 5;

std::string utf8(const fs::path& path) {
  try {
    const auto text = path.u8string();
    return std::string(text.begin(), text.end());
  } catch (const std::exception&) {   // Windows allows names that are no text
    return "?";
  }
}

fs::path path_from(const std::string& text) {
#ifdef __cpp_char8_t
  return fs::path(std::u8string(text.begin(), text.end()));
#else
  return fs::u8path(text);
#endif
}

std::string trimmed(std::string s) {
  const auto blank = [](char c) { return std::isspace((unsigned char)c) != 0; };
  while (!s.empty() && blank(s.back())) s.pop_back();
  while (!s.empty() && blank(s.front())) s.erase(s.begin());
  if (s.size() >= 2 && s.front() == '"' && s.back() == '"') s = s.substr(1, s.size() - 2);   // as Windows copies a path
  return s;
}

std::string bytes_in_words(uint64_t bytes) {
  char text[48];
  if (bytes >= (1ull << 30)) std::snprintf(text, sizeof text, "%.1f GB", double(bytes) / double(1ull << 30));
  else if (bytes >= (1ull << 20)) std::snprintf(text, sizeof text, "%.1f MB", double(bytes) / double(1ull << 20));
  else std::snprintf(text, sizeof text, "%.0f KB", double(bytes) / 1024.0);
  return text;
}

std::string megabytes(uint64_t bytes) {
  char text[32];
  std::snprintf(text, sizeof text, "%.1f", double(bytes) / double(1ull << 20));
  return text;
}

// ImGui's own navigation takes Escape and B for "cancel", and IsKeyPressed then says no to everyone else.
bool raw_down(ImGuiKey key) { return ImGui::GetIO().KeysData[key - ImGuiKey_NamedKey_BEGIN].Down; }

const char* kind_word(SetupResult::Kind kind) {   // for the log
  switch (kind) {
    case SetupResult::Kind::Ok: return "ok";
    case SetupResult::Kind::NoGame: return "no game";
    case SetupResult::Kind::Nothing: return "nothing found";
    case SetupResult::Kind::Refused: return "refused";
    case SetupResult::Kind::Cancelled: return "cancelled";
    case SetupResult::Kind::Failed: break;
  }
  return "failed";
}

}  // namespace

std::string setup_fill(const std::string& text, const std::vector<std::pair<std::string, std::string>>& values) {
  std::string out;
  size_t at = 0;
  while (at < text.size()) {
    const size_t open = text.find('{', at), close = open == std::string::npos ? open : text.find('}', open);
    if (close == std::string::npos) break;
    const std::string key = text.substr(open + 1, close - open - 1);
    const auto value = std::find_if(values.begin(), values.end(), [&](const auto& v) { return v.first == key; });
    if (value == values.end()) {   // not one of ours; one of ours may begin inside it
      out.append(text, at, open + 1 - at);
      at = open + 1;
      continue;
    }
    out.append(text, at, open - at);
    at = close + 1;
    if (value->second.empty() && !out.empty() && out.back() == '(' && at < text.size() && text[at] == ')') {
      out.pop_back();
      if (!out.empty() && out.back() == ' ') out.pop_back();
      ++at;
    }
    out += value->second;
  }
  return out.append(text, at, std::string::npos);
}

std::string setup_update_notice(const std::string& tag, const std::string& version, const SetupWords& words) {
  return setup_fill(words.update_notice, {{"tag", tag}, {"version", version}});
}

void SetupProgress::line(std::string text) {
  const std::lock_guard<std::mutex> lock(mutex_);
  lines_.push_back(std::move(text));
}
void SetupProgress::item(std::string text) {
  const std::lock_guard<std::mutex> lock(mutex_);
  item_ = std::move(text);
}
void SetupProgress::fraction(float done) {
  const std::lock_guard<std::mutex> lock(mutex_);
  fraction_ = std::min(done, 1.0f);
}

struct SetupPages::Impl {
  using Values = std::vector<std::pair<std::string, std::string>>;
  using Kind = SetupResult::Kind;

  SetupHost host;
  Page page = Page::Setup;
  bool finished = false, auto_started = false, updates_opened = false;
  bool focus_pending = true;
  bool in_foot = false;
  std::function<void()> after_release;
  bool back = false, back_was_down = false;
  // The game that "Play" would start: is there one, and is it all right as well? From when the window opened, the last install or
  // look_again, not from every picture: the host may read all of its files.
  bool there = false, whole = false;

  // Setup
  std::vector<SetupSource> sources;
  char typed[1024] = {};
  std::string status;
  bool choosing = false;                // the system's dialog is up
  bool sources_changed = true;
  int cursor_row = -1;                  // the row whose button gets the cursor, because the one that had it is gone ...
  bool cursor_owed = false;             // ... with the next picture; -1: no row has one
  fs::path playable_source;             // the game on the list that can be played where it is

  // The install. What the worker touches is in the Job and nowhere else; `done` is the last thing it sets, and the result is read
  // only after that.
  struct Job {
    SetupProgress progress;
    std::function<SetupResult(const std::vector<fs::path>&, bool, SetupProgress&)> install;
    std::vector<fs::path> from;
    bool no_copy = false;
    SetupResult result;
    bool threw = false;
    std::string error;
    std::atomic<bool> done{false};
  };
  std::unique_ptr<Job> job;
  std::thread worker;
  bool reads_drop_folder = false;
  std::vector<std::string> log_lines;
  std::string item;
  float fraction = -1.0f;
  SetupResult result;

  // Updates
  enum class View { Nothing, Question, Asking, UpToDate, Newer, ByHand, NoAnswer, Fetching, Exchanging, Installed, Failed };
  bool asking = false, answered = false, installing = false, installed = false;
  SetupRelease release;
  SetupUpdateStep step;
  SetupUpdateResult update_result;
  bool files_changed = false;           // the program's files are not all the running program's: no way into the game
  bool closes = false;                  // will_close: the program ends as soon as the exchange is over
  bool exchanging = false;              // this update has begun to replace files; from then on until its answer
  bool given_up = false;                // it was cancelled before that
  bool owed = false;                    // its end came while the program waited for it: exchange() has yet to say so
  View view = View::Nothing;
  bool tested_install = false, tested_restart = false, tested_quit = false;

  // What the program asked at its start
  bool start_waits = false;             // at_start has not answered yet
  bool drew = false;                    // there was a picture: too late for a question
  SetupRelease start_release;           // its answer, for as long as it is good; Failed: there is none
  bool question = false;
  Page behind = Page::Setup;            // the page the question is in front of
  bool for_update = false;              // SetupReason::Update: behind it is the game
  bool restarts = false;                // the player has said yes: the new program starts by itself when it is there

  explicit Impl(SetupHost h) : host(std::move(h)) {
    if (host.reason == SetupReason::GameMissing && !host.install_root.empty()) host.game_root = host.install_root;
    start_waits = host.updates.at_start && host.updates.off.empty();
    for_update = host.reason == SetupReason::Update && host.damaged.empty();
    if (host.reason == SetupReason::Update) host.reason = SetupReason::Asked;   // for the pages he may come to
    if (for_update) {
      there = whole = true;   // the program was about to start it
    } else if (host.damaged.empty()) {
      look_at_game();
    } else {   // the host has read the files just now and says what is wrong: they are not read again for the same answer
      page = Page::Damaged;
      there = true;
    }
    if (host.auto_source.empty()) sources = host.sources;   // (a run nobody watches has a list of its own)
  }

  ~Impl() {
    if (!worker.joinable()) return;
    job->progress.cancel.store(true);
    worker.join();
  }

  // ---- words -------------------------------------------------------------------------------------------------------

  std::string words(const std::string& text, Values more = {}) const {
    if (text.find('{') == std::string::npos) return text;
    for (const auto& v : {std::make_pair("name", &host.name), std::make_pair("platform", &host.platform), std::make_pair("version", &host.version),
                          std::make_pair("size", &host.size), std::make_pair("program", &host.program), std::make_pair("settings", &host.settings)})
      more.emplace_back(v.first, *v.second);
    more.emplace_back("drop_folder", utf8(host.drop_folder));
    more.emplace_back("folder", utf8(host.install_root.filename()));
    return setup_fill(text, more);
  }
  void log(const std::string& line) const {
    if (host.log) host.log(line);
  }

  // ---- the cursor, the buttons -------------------------------------------------------------------------------------

  void go_to(Page to) {
    page = to;
    focus_pending = true;
  }
  void focus_here() { setup_focus(focus_pending); }
  void foot() {
    setup_foot();
    in_foot = true;
  }
  void drawn(const std::string& label, bool pressed = false) {
    if (host.drawn) host.drawn(label, in_foot, pressed);
  }
  bool button(const std::string& word) {
    const std::string label = words(word);
    // Which of the words it is: two buttons with the same text are two buttons all the same.
    ImGui::PushID(int(reinterpret_cast<const char*>(&word) - reinterpret_cast<const char*>(&host.words)));
    const bool pressed = setup_button(label.c_str());
    ImGui::PopID();
    drawn(label, pressed);
    return pressed;
  }
  bool back_pressed() const { return !after_release && back; }
  // A press acts when the button has been let go, so that what comes next does not take it for its own. One at a time.
  void later(std::function<void()> action) {
    if (host.log_input)
      log("input: a button was pressed (frame " + std::to_string(ImGui::GetFrameCount()) + ")" +
          (after_release ? "; ignored, an earlier action is still waiting" : ""));
    if (!after_release) after_release = std::move(action);
  }
  bool test(const char* name, bool* once = nullptr) const {
    if (!host.test_press || (once && *once) || !host.test_press(name)) return false;
    if (once) *once = true;
    return true;
  }
  void quit() {
    if (host.quit) host.quit();
  }

  // ---- every picture ------------------------------------------------------------------------------------------------

  void draw(ImVec2 display) {
    if (finished) return;
    if (!auto_started && !host.auto_source.empty()) {
      auto_started = true;
      log("scripted set-up from " + utf8(host.auto_source));
      std::error_code ec;   // (one that reads the drop folder has read what is in it)
      const bool is_drop_folder = fs::equivalent(host.auto_source, host.drop_folder, ec) && !ec;
      start_install({host.auto_source}, is_drop_folder, host.auto_no_copy);
    }
    if (host.open_updates && !updates_opened && host.auto_source.empty()) {
      updates_opened = true;
      go_to(Page::Updates);
      ask_for_release();
    }
    poll_start();
    if (finished) return;
    poll_chooser();
    poll_worker();
    if (finished) return;
    poll_updates();
    look_at_keys();
    if (after_release && !held()) {
      const auto action = std::move(after_release);
      after_release = nullptr;
      action();
      if (finished) return;
    }
    see_to_view();

    in_foot = false;
    SetupLook look;
    look.theme = host.theme;
    look.display = display;
    look.font = host.pick_font ? host.pick_font(display) : nullptr;
    look.page = (int)page;
    look.take_focus = focus_pending;
    const std::string title = host.title + "##setup_pages";
    SetupWindow window(title.c_str(), look);
    switch (page) {
      case Page::Setup: draw_setup(); break;
      case Page::Working: draw_working(); break;
      case Page::Done: draw_done(); break;
      case Page::Updates: draw_updates(); break;
      case Page::Damaged: draw_damaged(); break;
    }
  }

  static bool held() {
    for (const ImGuiKey key : {ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_Space,
                               ImGuiKey_Escape})
      if (raw_down(key)) return true;
    return false;
  }

  void look_at_keys() {
    const bool down = raw_down(ImGuiKey_GamepadFaceRight) || raw_down(ImGuiKey_Escape);
    back = down && !back_was_down && !ImGui::IsAnyItemActive();
    back_was_down = down;
    if (!host.log_input) return;
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const std::string where = " at " + std::to_string((int)mouse.x) + "," + std::to_string((int)mouse.y) + " (frame " +
                              std::to_string(ImGui::GetFrameCount()) + ")";
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) log("input: mouse down" + where);
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) log("input: mouse up" + where + (after_release ? ", an action is waiting" : ""));
  }

  // ---- the game -----------------------------------------------------------------------------------------------------

  const fs::path& play_root() const { return host.game_root.empty() ? host.install_root : host.game_root; }

  void look_at_game() {
    there = host.has_game && host.has_game(play_root());
    whole = there && (!host.whole || host.whole(play_root()));
  }
  bool can_play() const { return whole && host.play && !files_changed; }

  void look_again() {
    if (finished || whole || worker.joinable() || installing || files_changed) return;
    // A host without `whole` cannot say that the files are all right again, and look_at_game would take the game's being there for
    // that: the page Damaged stays with its reason until the player leaves it. From Setup, "Play" asks `why_not` anew.
    if (page == Page::Damaged && !host.whole) return;
    look_at_game();
    if (!whole) return;
    if (host.whole) log("the game's files are whole again");   // (else nobody has read them: "Play" is there to ask `why_not` once more)
    if (page == Page::Damaged) go_to(Page::Setup);
  }

  void play() {
    if (files_changed) {   // from whichever page: not this program with another version's files
      log("the program's files have changed; it is not started before a restart");
      go_to(Page::Updates);
      return;
    }
    if (!host.play) return;
    if (host.why_not) {
      host.damaged = host.why_not(play_root());
      if (!host.damaged.empty()) {
        whole = false;
        go_to(Page::Damaged);
        return;
      }
    }
    finished = true;
    const auto start = std::move(host.play);
    host.play = nullptr;
    start(play_root());
  }

  // ---- Setup --------------------------------------------------------------------------------------------------------

  SetupSource row_for(const fs::path& path) const {
    if (host.describe) return host.describe(path);
    SetupSource row;
    std::error_code ec;
    if (!fs::exists(path, ec)) return row;
    if (fs::is_directory(path, ec)) {
      row.text = utf8(path) + "  " + words(host.words.is_folder);
      return row;
    }
    const uintmax_t size = fs::file_size(path, ec);
    row.text = utf8(path) + (ec ? std::string() : "  (" + bytes_in_words(size) + ")");
    return row;
  }

  void add_source(const fs::path& path) {
    if (finished || page == Page::Working || path.empty()) return;
    if (page == Page::Damaged) go_to(Page::Setup);   // as with that page's button
    SetupSource row = row_for(path);
    if (row.text.empty()) {
      status = words(host.words.not_found, {{"path", utf8(path)}});
      return;
    }
    row.path = path;
    for (const auto& other : sources)
      if (other.path == path) {
        status = words(host.words.in_list, {{"path", utf8(path)}});
        return;
      }
    sources.push_back(std::move(row));
    status.clear();
    sources_changed = true;
    log("added source " + utf8(path));
    if (page == Page::Done) go_to(Page::Setup);
  }

  void add_typed() {
    const std::string text = trimmed(typed);
    if (text.empty()) return;
    typed[0] = 0;
    add_source(path_from(text));
  }

  void poll_chooser() {
    if (!choosing) return;
    fs::path path;
    std::string error;
    const SetupChoice choice = host.chosen(path, error);
    if (choice == SetupChoice::Waiting) return;
    choosing = false;
    if (choice == SetupChoice::Chosen) add_source(path);
    if (choice == SetupChoice::Failed) status = error;
  }

  void choose(bool folder) {
    choosing = (bool)host.chosen;
    host.choose(folder, words(folder ? host.words.choose_folder_title : host.words.choose_file_title));
  }

  std::vector<fs::path> paths() const {
    std::vector<fs::path> out;
    for (const auto& row : sources) out.push_back(row.path);
    return out;
  }

  void say_what_it_is_about() {
    const SetupWords& w = host.words;
    const auto damaged = [&](const std::string& sentence) {
      const std::string own = words(w.damaged_own_change);
      setup_text(words(sentence) + (own.empty() ? "" : " " + own), Tone::Marker);
    };
    switch (host.reason) {
      case SetupReason::NewFiles: setup_text(words(w.new_files)); break;
      case SetupReason::Asked:
        setup_text(words(w.asked));
        if (there && !whole) damaged(w.damaged_here);
        break;
      case SetupReason::GameMissing:
        setup_text(words(w.game_missing, {{"path", utf8(host.missing_path)}}), Tone::Marker);
        if (there && !whole) damaged(w.damaged_copy);
        break;
      case SetupReason::NoGame: setup_text(words(host.opens_archives ? w.no_game : w.no_game_plain)); break;
      case SetupReason::Update: break;   // (the constructor makes another one of it)
    }
    if (!host.warning.empty()) {
      ImGui::Spacing();
      setup_text(host.warning, Tone::Marker);
    }
    ImGui::Spacing();
    if (host.reason != SetupReason::NewFiles || host.new_files.empty()) return;
    setup_text(words(w.new_or_changed), Tone::Dim);
    const size_t shown = std::min(host.new_files.size(), kMostNewFiles);
    for (size_t i = 0; i < shown; ++i) ImGui::BulletText("%s", host.new_files[i].c_str());
    if (host.new_files.size() > shown) setup_text(words(w.and_more, {{"count", std::to_string(host.new_files.size() - shown)}}), Tone::Dim);
    ImGui::Spacing();
  }

  void draw_setup() {
    const SetupWords& w = host.words;
    say_what_it_is_about();
    if (sources_changed) {
      sources_changed = false;
      playable_source = sources.empty() || !host.play_in_place ? fs::path() : host.play_in_place(paths());
    }

    const bool busy = choosing;
    ImGui::BeginDisabled(busy);
    if (sources.empty()) focus_here();
    if (host.choose) {
      if (button(w.add_file)) choose(false);
      ImGui::SameLine();
      if (button(w.add_folder)) choose(true);
      ImGui::SameLine();
      setup_text(words(w.or_drop), Tone::Dim);
      setup_text(words(w.or_type));
    } else {
      setup_text(words(w.type_path));
    }
    ImGui::SetNextItemWidth(-setup_button_width(words(w.add).c_str()) - ImGui::GetStyle().ItemSpacing.x);
    const bool entered = setup_input("##path", typed, sizeof typed, ImGuiInputTextFlags_EnterReturnsTrue);
    drawn("the path");
    ImGui::SameLine();
    if (cursor_row < 0) setup_focus(cursor_owed);
    if (button(w.add) || entered) add_typed();
    ImGui::EndDisabled();
    ImGui::Spacing();

    setup_text(words(sources.empty() ? w.nothing_yet : w.will_be_read));
    const bool in_place = !playable_source.empty() && !sources.empty();
    // Which way is asked for the first game only; what comes to it later goes the same way.
    const bool keeps_way = host.reason == SetupReason::NewFiles && host.game_in_place;
    const std::string only_read = words(w.only_read);
    const std::string which_way = in_place && !keeps_way ? words(w.which_way, {{"path", utf8(playable_source)}}) : std::string();
    if (ImGui::BeginChild("##sources", ImVec2(0, setup_list_height(setup_text_height(only_read) + setup_text_height(which_way))),
                          ImGuiChildFlags_Borders)) {
      // A press on the list goes back to the row ImGui remembers from last time. When that one has been removed since, the cursor
      // would have nowhere to be and leave again, every time: so it always begins with the first row.
      ImGuiWindow* const list = ImGui::GetCurrentWindow();
      if (ImGui::GetCurrentContext()->NavWindow != list) list->NavLastIds[0] = 0;
      const std::string remove = words(w.remove);
      int gone = -1;
      for (int i = 0; i < (int)sources.size(); ++i) {
        ImGui::PushID(i);
        if (i == cursor_row) setup_focus(cursor_owed);
        if (setup_list_row(sources[i].text, sources[i].automatic ? nullptr : remove.c_str())) gone = i;
        if (!sources[i].automatic) drawn(remove, gone == i);
        ImGui::PopID();
      }
      if (gone >= 0) {
        sources.erase(sources.begin() + gone);
        sources_changed = true;
        // The next row's button has the place of this one, and the cursor with it. Without a next one it goes to the row before, or to
        // "Add": left to itself it would go to the foot, where the first button is "Install" and another press would begin that.
        cursor_row = std::min(gone, (int)sources.size() - 1);
        while (cursor_row >= 0 && sources[cursor_row].automatic) --cursor_row;
        cursor_owed = !sources.empty() && cursor_row != gone;
      }
    }
    ImGui::EndChild();
    drawn("the list");
    setup_text(only_read, Tone::Dim);
    setup_text(which_way, Tone::Dim);

    foot();
    setup_text(status, Tone::Marker);   // in the foot, so that it is always seen
    ImGui::BeginDisabled(sources.empty() || busy);
    if (!sources.empty()) focus_here();
    if (keeps_way) {
      if (button(w.add_new_files)) start_from_list(true);
    } else {
      if (button(w.install)) start_from_list(false);
      if (in_place) {
        ImGui::SameLine();
        if (button(w.play_in_place)) start_from_list(true);
      }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (host.reason == SetupReason::GameMissing && can_play()) {
      if (button(w.play_installed)) {
        log("the remembered game path is missing; playing the installed copy");
        later([this] { play(); });
      }
      ImGui::SameLine();
    }
    if (host.reason == SetupReason::Asked && can_play()) {
      if (button(w.play)) later([this] { play(); });
      ImGui::SameLine();
    }
    if (host.reason == SetupReason::NewFiles) {
      if (button(w.skip)) {
        if (host.drop_folder_seen) host.drop_folder_seen();
        log("new files skipped; recorded as seen");
        later([this] { play(); });
      }
      ImGui::SameLine();
    }
    if (host.updates.off.empty() && host.updates.check) {
      if (button(w.check_updates))
        later([this] {
          go_to(Page::Updates);
          ask_for_release();
        });
      ImGui::SameLine();
    }
    if (button(w.quit)) quit();
    setup_text(host.updates.off, Tone::Dim);   // under the buttons, on a line of its own
    if (start_release.state == SetupRelease::State::Newer && !start_release.skipped)
      setup_text(words(w.found_at_start, {{"tag", start_release.tag}}), Tone::Good);
  }

  // ---- Working ------------------------------------------------------------------------------------------------------

  void start_from_list(bool no_copy) {
    bool drop_folder = false;
    for (const auto& row : sources) drop_folder = drop_folder || row.automatic;
    start_install(paths(), drop_folder, no_copy);
  }

  void start_install(std::vector<fs::path> from, bool drop_folder, bool no_copy) {
    if (worker.joinable()) return;
    log(std::string(no_copy ? "set-up (play from where it is)" : "install") + " started from " + std::to_string(from.size()) + " source(s); game " +
        (no_copy ? std::string("stays where it is") : "into " + utf8(host.install_root)));
    reads_drop_folder = drop_folder;
    result = {};
    log_lines.clear();
    item.clear();
    fraction = -1.0f;
    go_to(Page::Working);
    job = std::make_unique<Job>();
    job->install = host.install;
    job->from = std::move(from);
    job->no_copy = no_copy;
    const auto run = [job = job.get()] {
      try {
        if (job->install) job->result = job->install(job->from, job->no_copy, job->progress);
      } catch (const std::exception& e) {
        job->threw = true;
        job->error = e.what();
      } catch (...) {
        job->threw = true;
      }
      job->done.store(true);
    };
    try {
      worker = std::thread(run);
    } catch (const std::system_error& e) {   // no thread to be had
      job.reset();
      result.headline = words(host.words.stopped_on_error, {{"error", e.what()}});
      take_result();
    }
  }

  void poll_worker() {
    if (!worker.joinable()) return;
    const bool done = job->done.load();   // before the lines: they are all there then
    {
      const std::lock_guard<std::mutex> lock(job->progress.mutex_);
      for (auto& line : job->progress.lines_) log_lines.push_back(std::move(line));
      job->progress.lines_.clear();
      item = job->progress.item_;
      fraction = job->progress.fraction_;
    }
    if (log_lines.size() > kMostLogLines) log_lines.erase(log_lines.begin(), log_lines.end() - kMostLogLines);
    if (!done) return;
    worker.join();
    const SetupWords& w = host.words;
    result = std::move(job->result);
    if (job->threw) {
      result = {};
      result.headline = job->error.empty() ? words(w.stopped_on_unknown) : words(w.stopped_on_error, {{"error", job->error}});
    }
    job.reset();
    if (result.headline.empty())
      result.headline = words(result.kind == Kind::Ok                                       ? w.done_ok
                              : result.kind == Kind::Cancelled                              ? w.done_cancelled
                              : result.kind == Kind::NoGame || result.kind == Kind::Nothing ? w.done_no_game
                                                                                            : w.done_failed);
    log(std::string("install finished: ") + kind_word(result.kind) + " (" + result.headline + ")");
    take_result();
  }

  void take_result() {
    const bool ok = result.kind == Kind::Ok, was_read = ok || result.kind == Kind::NoGame || result.kind == Kind::Nothing;
    if (!result.game_root.empty()) host.game_root = result.game_root;
    if (reads_drop_folder && was_read && host.drop_folder_seen) host.drop_folder_seen();
    if (ok && host.remember_game) {
      if (result.remember == SetupResult::Remember::Set) host.remember_game(result.game_root);
      if (result.remember == SetupResult::Remember::Clear) host.remember_game({});
    }
    if (was_read) {   // done with: "Add more files" begins a new list, one that failed or was cancelled keeps it
      sources.clear();
      sources_changed = true;
      host.reason = SetupReason::Asked;
      host.game_in_place = result.remember == SetupResult::Remember::Set ||
                           (result.remember == SetupResult::Remember::Keep && host.game_in_place);
    }
    look_at_game();
    go_to(Page::Done);
    if (host.auto_source.empty()) return;
    if (!ok || !there) log(std::string("the scripted set-up did not produce a game (") + kind_word(result.kind) + "); staying on the result page");
    else if (host.stay_on_result) log("the scripted set-up stays on the result page");
    else play();
  }

  void draw_working() {
    const SetupWords& w = host.words;
    setup_text(words(w.installing));
    ImGui::Spacing();
    if (ImGui::BeginChild("##log", ImVec2(0, setup_list_height(0.0f)), ImGuiChildFlags_Borders)) {
      for (const auto& line : log_lines) setup_text(line);
      if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - ImGui::GetTextLineHeight() * 2.0f) ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();
    drawn("the list");
    foot();
    setup_line(item, Tone::Dim);   // one line always: the button under it must not move
    char percent[16];
    std::snprintf(percent, sizeof percent, "%.0f%%", fraction * 100.0f);
    setup_progress(fraction, fraction < 0.0f ? words(w.working).c_str() : percent);
    focus_here();
    if ((button(w.cancel) || back_pressed()) && job) job->progress.cancel.store(true);
  }

  // ---- Done ---------------------------------------------------------------------------------------------------------

  void draw_done() {
    const SetupWords& w = host.words;
    setup_text(result.headline, result.kind == Kind::Ok                                             ? Tone::Good
                                : result.kind == Kind::Refused || result.kind == Kind::Failed ? Tone::Bad
                                                                                                    : Tone::Marker);
    ImGui::Spacing();
    if (ImGui::BeginChild("##summary", ImVec2(0, setup_list_height(0.0f)), ImGuiChildFlags_Borders))
      for (const auto& [tone, line] : result.lines)
        if (line != result.headline) setup_text(line, tone);
    ImGui::EndChild();
    drawn("the list");
    foot();
    focus_here();
    const bool plays = can_play();
    if (plays) {
      if (button(w.play)) later([this] { play(); });
      ImGui::SameLine();
    }
    if (button(w.add_more) || (!plays && back_pressed())) {
      status.clear();
      go_to(Page::Setup);
    }
    ImGui::SameLine();
    if (button(w.quit)) quit();
  }

  // ---- Updates ------------------------------------------------------------------------------------------------------

  // `anew`: the player wants to know how it is now, whatever was answered at the start.
  void ask_for_release(bool anew = false) {
    if (asking || installing || files_changed || !host.updates.check) return;   // (files_changed: it goes on saying what became of it)
    answered = installed = false;
    if (anew) start_release = {};
    if (start_release.state != SetupRelease::State::Failed) {
      release = start_release;
      answered = true;
      return;
    }
    asking = true;
    if (!start_waits) host.updates.check();   // (else its answer is on the way already: poll_start)
  }

  bool can_install(const SetupRelease& r) const { return host.updates.installs && r.installable && host.updates.install; }

  void poll_start() {
    const bool first = !std::exchange(drew, true);
    SetupRelease answer;
    if (start_waits && host.updates.at_start(answer)) {
      start_waits = false;
      start_release = std::move(answer);
      // One that this program could install, but for its files, which are not there yet: nobody is told, and the button asks anew.
      if (start_release.state == SetupRelease::State::Newer && !start_release.installable && host.updates.installs && host.updates.install)
        start_release = {};
      const bool newer = start_release.state == SetupRelease::State::Newer;
      question = first && newer && !start_release.skipped && can_install(start_release) && !host.open_updates && host.auto_source.empty();
      if (question) {
        log("update question: " + start_release.tag);
        release = start_release;
        answered = true;
        behind = page;
        go_to(Page::Updates);
      } else if (asking) {   // the page Updates waits for it
        asking = false;
        if (newer || start_release.state == SetupRelease::State::UpToDate) {
          release = start_release;
          answered = true;
          log("update check: " + release.message);
        } else {
          ask_for_release();   // the start had little time; here the player asks, and may wait
        }
      }
    }
    if (first && for_update && !question && !host.open_updates && host.auto_source.empty()) {
      log("there is no update to ask about; the game starts");
      play();
    }
  }

  // "Not now": to where the program was going.
  void leave_question() {
    question = false;
    go_to(behind == Page::Damaged && whole ? Page::Setup : behind);
    if (for_update) play();
  }

  void poll_updates() {
    if (asking && !start_waits) {
      SetupRelease answer;
      if (!host.updates.checked || host.updates.checked(answer)) {
        asking = false;
        answered = true;
        release = std::move(answer);
        log("update check: " + release.message);
      }
    }
    poll_install();
    look_at_step();
    if (installing || !std::exchange(restarts, false) || !update_result.ok || !host.updates.restart) return;
    tested_restart = true;   // (a test need not press that button as well)
    restart();
  }

  void look_at_step() {
    if (!installing || !host.updates.step) return;
    step = host.updates.step();
    if (step.stage != SetupUpdateStep::Stage::Exchange) return;
    exchanging = true;
    given_up = false;   // (too late)
  }

  void give_up_update() {
    given_up = true;
    if (host.updates.cancel) host.updates.cancel();
  }

  void poll_install() {
    if (!installing) return;
    SetupUpdateResult answer;
    if (host.updates.installed && !host.updates.installed(answer)) return;
    installing = false;
    installed = true;
    update_result = std::move(answer);
    owed = closes && !given_up;
    restarts = restarts && !closes;   // he has said that the program is to end: then that, and no new one
    files_changed = host.updates.files_changed ? host.updates.files_changed() : update_result.ok;
    focus_pending = true;
    log("update install: " + update_result.message + (files_changed ? " (the files are not this program's: no Play from here)" : ""));
  }

  SetupExchange exchange() {
    poll_install();
    if (!closes) return SetupExchange::None;
    look_at_step();
    if (installing && !exchanging) {   // the program need not wait for a download
      give_up_update();
      look_at_step();   // unless the files' turn has just come
    }
    if (installing && exchanging) return SetupExchange::GoesOn;
    // Each of these answers is the last one to this wish to end: what the player has been told once holds no second one up.
    closes = false;
    if (!std::exchange(owed, false)) return SetupExchange::None;
    return update_result.ok ? SetupExchange::Done : SetupExchange::Failed;
  }

  void will_close(bool will) {
    closes = will;
    if (!will) owed = false;
  }

  void install_update() {
    if (installing || !host.updates.install) return;
    step = {};
    exchanging = given_up = owed = false;
    installing = true;
    host.updates.install(release);
  }

  void restart() {
    std::string why;
    if (host.updates.restart && host.updates.restart(&why)) {
      log("the updated program was started; closing this one");
      quit();
      return;
    }
    update_result.ok = false;
    update_result.message = why;
    if (host.updates.files_changed) files_changed = host.updates.files_changed();
    log("update restart: " + why);
  }

  View view_now() const {
    if (question) return View::Question;
    if (asking) return View::Asking;
    if (installing) return step.stage == SetupUpdateStep::Stage::Exchange ? View::Exchanging : View::Fetching;
    if (installed) return update_result.ok ? View::Installed : View::Failed;
    if (!answered) return View::Nothing;
    if (release.state == SetupRelease::State::UpToDate) return View::UpToDate;
    if (release.state == SetupRelease::State::Failed) return View::NoAnswer;
    return can_install(release) ? View::Newer : View::ByHand;
  }

  // The page's buttons come and go with its state, and each state says where the cursor is. None may be forgotten: after a download
  // that failed or was cancelled the button that had it is gone.
  void see_to_view() {
    const View now = view_now();
    if (now != view && page == Page::Updates) focus_pending = true;
    view = now;
  }

  // Behind the last button of every state from which there is a way back. `cursor`: it starts on "Back".
  void back_and_play(bool cursor) {
    if (cursor) focus_here();
    if (button(host.words.back) || back_pressed()) later([this] { go_to(Page::Setup); });
    if (host.reason != SetupReason::Asked || !can_play()) return;
    ImGui::SameLine();   // nothing to install, or not now: straight into the game that is there
    if (button(host.words.play)) later([this] { play(); });
  }

  void open_page_button() {
    if (!host.updates.open_page) return;
    if (button(host.words.release_page)) {
      const bool opened = host.updates.open_page(release.page_url);
      log("update check: the release page " + release.page_url + (opened ? " was handed to the browser" : " could not be opened"));
      if (!opened) {
        release.state = SetupRelease::State::Failed;
        release.message = words(host.words.browser_failed, {{"url", release.page_url}});
      }
    }
    ImGui::SameLine();
  }

  void draw_updates() {
    const SetupWords& w = host.words;
    const Values tag = {{"tag", release.tag}};
    setup_heading((view == View::Question ? words(w.question_title, tag) : words(w.updates)).c_str());
    switch (view) {
      case View::Question:
        setup_text(words(w.question, tag));
        if (host.updates.keeps_previous) setup_text(words(w.question_kept, tag));
        foot();
        if (button(w.yes_update) || test("yes"))
          later([this] {
            question = false;
            restarts = true;
            install_update();
          });
        ImGui::SameLine();
        focus_here();   // a stray Enter starts the game and replaces nothing
        if (button(w.not_now) || back_pressed() || test("not now")) later([this] { leave_question(); });
        if (!host.updates.skip) break;
        ImGui::SameLine();
        if (button(w.skip_version) || test("skip"))
          later([this] {
            log("the player skips " + release.tag);
            start_release.skipped = true;
            host.updates.skip(release.tag);
            leave_question();
          });
        break;
      case View::Nothing:
        foot();
        back_and_play(true);
        break;
      case View::Asking:
        setup_text(words(w.asking));
        setup_progress(-1.0f, words(w.checking).c_str());
        foot();
        back_and_play(true);
        break;
      case View::UpToDate:
      case View::NoAnswer:
        setup_text(release.message, view == View::UpToDate ? Tone::Normal : Tone::Marker);
        foot();
        focus_here();
        if (button(w.check_again)) later([this] { ask_for_release(true); });
        ImGui::SameLine();
        back_and_play(false);
        break;
      case View::Newer:
        setup_text(release.message, Tone::Good);
        ImGui::Spacing();
        setup_text(words(w.replaces));
        if (!host.updates.open_page) setup_text(release.page_url, Tone::Dim);
        foot();
        // The cursor starts on "Back": this window can come to the front while the player types somewhere else, and a stray Enter must
        // not begin to replace files.
        if (button(w.download_install) || test("install", &tested_install)) later([this] { install_update(); });
        ImGui::SameLine();
        open_page_button();
        back_and_play(true);
        break;
      case View::ByHand:
        setup_text(release.message, Tone::Good);
        ImGui::Spacing();
        setup_text(words(host.updates.installs ? w.no_download : w.by_hand));
        // To be read where no browser comes up.
        if (!host.updates.installs || !host.updates.open_page) setup_text(release.page_url, Tone::Dim);
        foot();
        focus_here();
        open_page_button();
        back_and_play(false);
        break;
      case View::Fetching: {
        using Stage = SetupUpdateStep::Stage;
        setup_text(words(step.stage == Stage::Download ? w.stage_download : step.stage == Stage::Check ? w.stage_check
                         : step.stage == Stage::Unpack ? w.stage_unpack : w.stage_other, tag));
        const bool known = step.stage == Stage::Download && step.total > 0;
        setup_progress(known ? float(double(step.done) / double(step.total)) : -1.0f,
                       (known ? words(w.megabytes, {{"done", megabytes(step.done)}, {"total", megabytes(step.total)}}) : words(w.working)).c_str());
        foot();
        focus_here();
        const bool press = button(w.cancel) || back_pressed() || (known && step.done > 0 && test("cancel"));
        if (press) give_up_update();
        break;
      }
      case View::Exchanging:   // too late to cancel; the program's end waits for it (exchange)
        setup_text(words(w.stage_exchange, tag));
        setup_progress(-1.0f, words(w.working).c_str());
        setup_text(words(closes ? w.exchanging_closes : w.exchanging));
        if (!closes && test("quit", &tested_quit)) quit();
        break;
      case View::Installed:
      case View::Failed: {
        const bool ok = view == View::Installed;
        setup_text(update_result.message, ok ? Tone::Good : Tone::Bad);
        foot();
        focus_here();
        if (ok) {
          if (button(w.restart) || test("restart", &tested_restart)) later([this] { restart(); });
          ImGui::SameLine();
        }
        if (!files_changed) back_and_play(false);
        else if (button(w.quit)) quit();   // no way from here into the game: "Back" leads to pages with a "Play"
        break;
      }
    }
  }

  // ---- Damaged ------------------------------------------------------------------------------------------------------

  void draw_damaged() {
    setup_text(host.damaged);
    foot();
    focus_here();
    if (button(host.words.add_your_files)) later([this] { go_to(Page::Setup); });
    ImGui::SameLine();
    if (button(host.words.quit) || back_pressed()) quit();
  }
};

SetupPages::SetupPages(SetupHost host) : impl_(std::make_unique<Impl>(std::move(host))) {}
SetupPages::~SetupPages() = default;
void SetupPages::draw(ImVec2 display) { impl_->draw(display); }
bool SetupPages::finished() const { return impl_->finished; }
SetupPages::Page SetupPages::page() const { return impl_->page; }
void SetupPages::add_source(const fs::path& path) { impl_->add_source(path); }
void SetupPages::look_again() { impl_->look_again(); }
void SetupPages::will_close(bool will) { impl_->will_close(will); }
SetupExchange SetupPages::exchange() { return impl_->exchange(); }

}  // namespace pmenu
