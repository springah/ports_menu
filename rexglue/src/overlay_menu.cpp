// The menu's life on the overlay (overlay_menu.h).
#include "ports_menu_rexglue/overlay_menu.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <thread>
#include <utility>

#include "imgui.h"
#include "imgui_internal.h"

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/window.h>

#include "ports_menu_rexglue/input_reader.h"
#include "ports_menu_rexglue/keys_page.h"
#include "achievement_icons.h"

namespace pmenu::rexglue {
namespace {

std::atomic<bool> g_input_claimed{false};
// The game asked for its achievements and the menu has not opened yet: the press that chose the entry is still held.
std::atomic<bool> g_game_asked{false};

constexpr const char* kFullscreen = "fullscreen";
constexpr const char* kWindowSize = "window_size";

// Inside an ImGui frame: did the last one, or does this one so far, have a window that wants input and is not the menu's? (The
// drawer tells only whether it has any dialog, the menu's own included.)
bool OthersInPicture() {
  for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows) {
    if ((!w->Active && !w->WasActive) || w->IsFallbackWindow) continue;   // the fallback: ImGui's own, in every frame
    if ((w->Flags & ImGuiWindowFlags_ChildWindow) != 0 || (w->Flags & ImGuiWindowFlags_NoInputs) == ImGuiWindowFlags_NoInputs) continue;
    if (std::strstr(w->Name, "ports_menu") == nullptr) return true;   // (a notice takes no input)
  }
  return false;
}

}  // namespace

bool InputClaimed() {
  return g_game_asked.load(std::memory_order_acquire) || g_input_claimed.load(std::memory_order_acquire);
}

bool SteamGamingMode() {
  static const bool on = std::getenv("SteamGamepadUI") != nullptr;
  return on;
}

// The menu as a dialog of the overlay's drawer. It asks for no ImGui navigation: the menu has its own.
class OverlayMenu::Dialog final : public rex::ui::ImGuiDialog {
 public:
  Dialog(rex::ui::ImGuiDrawer* drawer, OverlayMenu* owner) : ImGuiDialog(drawer), owner_(owner) {}

 protected:
  void OnDraw(ImGuiIO& io) override { owner_->Draw(io.DisplaySize.x, io.DisplaySize.y, ImGui::GetTime()); }

 private:
  OverlayMenu* owner_;
};

OverlayMenu::OverlayMenu(OverlayHost host) : host_(std::move(host)) {
  window_size_ = std::make_shared<WindowSize>(host_.later, Cvar("window_width") + "x" + Cvar("window_height"));
  if (host_.achievement_icon) icons_ = std::make_shared<AchievementIcons>(host_.achievement_icon);
  AchievementIcons::SetCurrent(icons_);
}

OverlayMenu::~OverlayMenu() {
  g_input_claimed.store(false, std::memory_order_release);
  g_game_asked.store(false, std::memory_order_release);
}

std::function<void(const std::string&)> OverlayMenu::FullscreenApply() {
  return [this](const std::string& v) {
    rex::cvar::SetFlagByName(kFullscreen, v);
    // Remembered as the menu's own change, so that a game that saves its fullscreen key's change at once leaves it alone.
    fullscreen_from_menu_ = v;
    if (host_.set_fullscreen) host_.set_fullscreen(v == "true");
  };
}

std::function<void(const std::string&)> OverlayMenu::WindowSizeApply() {
  if (!WindowSize::kLive) return nullptr;
  return [this](const std::string& size) { window_size_->Set(size); };
}

void OverlayMenu::SetUp(std::vector<HostSetting> settings, SettingsFile file, const std::function<void(Menu&)>& pages) {
  for (const HostSetting& s : settings) model_.add(s.setting);
  store_ = MakeStore(std::move(settings), std::move(file));
  model_.load(*store_);

  Hooks hooks;   // no set_paused: the game runs on behind the menu
  hooks.quit = [this] { host_.quit("Start+Back held"); };
  hooks.log = [](const std::string& line) { REXLOG_WARN("menu: {}", line); };
  hooks.closed = [this] { OnClosed(); };
  hooks.key_name = KeyName;
  menu_ = std::make_unique<Menu>(model_, store_.get(), std::move(hooks));
  menu_->footer_text = "v" + host_.version;
  menu_->notice_at = NoticeAt::BottomRight;   // where the SDK's own unlock notice is, clear of what games show at the top
  // The lever of a gear shifter can be a pad button that stays down: it must not keep the input from the game for ever. What
  // is still held when the claim ends the SDK goes on hiding, button by button, until it is up.
  menu_->latch_seconds = 1.0f;
  if (pages) pages(*menu_);

  input_ = std::make_unique<InputReader>(host_.window, host_.window_binds);
  {
    // Only here, not for all of SetUp: `pages` and what loading a setting does are the game's code, which may wait for the
    // renderer, and the thread that has the renderer may be waiting for this lock with a notice.
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    set_up_ = true;
  }
  REXLOG_WARN("menu: the new settings menu is in use ({}){}", shortcut_words(), host_.in_use_note);
}

// ------------------------------------------------------------------------------------------------------------------
// rows for a Debug page
// ------------------------------------------------------------------------------------------------------------------
Row OverlayMenu::MarkLogRow() {
  Row row = Row::action("Mark the log", "Write a mark", [this] {
    ++marks_;
    REXLOG_WARN("===== mark {} (pressed on the Debug page of the settings) =====", marks_);
    menu_->status("Mark " + std::to_string(marks_) + " written to the log.", false);
  });
  row.help = "Writes a numbered line into the log, to find this moment by.";
  return row;
}

Row OverlayMenu::LogFolderRow(std::string log_name, std::function<bool()> open) {
  Row row = Row::action("Log folder", log_name.empty() ? std::string("Open") : std::move(log_name), [this, open = std::move(open)] {
    if (ScriptedRun()) {
      REXLOG_WARN("menu: a scripted run: the logs folder is NOT opened");
      return;
    }
    const bool opened = open && open();
    menu_->status(opened ? "Logs folder opened." : "The logs folder could not be opened.", !opened);
  });
  row.help = "Opens the folder. The button shows the name of this run's log.";
  return row;
}

Row OverlayMenu::ResetAllRow() {
  Row row = Row::open_page("Reset all settings", [this] {   // the cursor starts on the way back
    return std::make_unique<AskPage>(
        "Reset all settings",
        "Every setting in this menu goes back to its default. \"Undo changes\" puts them back until the menu is closed.",
        std::vector<AskButton>{{"Keep my settings", nullptr}, {"Reset every setting", [this] {
                                 menu_->status(model_.reset_all() != 0 ? "All settings are back to their defaults."
                                                                       : "All settings are at their defaults already.",
                                               false);
                               }}});
  });
  row.help = "Asks first.";
  return row;
}

// ------------------------------------------------------------------------------------------------------------------
// its life on the overlay
// ------------------------------------------------------------------------------------------------------------------
void OverlayMenu::Frame() {
  std::lock_guard<std::recursive_mutex> lock(mutex_);

  // A fullscreen key, or anything else outside the menu, changed the window: the row follows.
  if (model_.find(kFullscreen) != nullptr) {
    if (const std::string now = Cvar(kFullscreen); now != model_.get(kFullscreen)) {
      fullscreen_from_menu_.clear();
      model_.adopt(kFullscreen, now);
    }
  }

  FollowWindow();

  if (open_requested_.exchange(false)) menu_->open();
  const bool game_asked = g_game_asked.load(std::memory_order_acquire);
  if (game_asked) {
    for_game_ = true;
    if (menu_->open_at(host_.achievements_entry)) {
      REXLOG_WARN("menu: opened on the achievements for the game");
    } else {   // (ShowAchievementsForGame has looked, so this does not happen; the game must never be left waiting)
      REXLOG_WARN("menu: there is no page \"{}\" to show the game", host_.achievements_entry);
      OnClosed();
    }
  }

  // While it is closed the pads are only read for the shortcut, twenty times a second: far below a deliberate press of two
  // buttons, and it keeps the reads (each takes the input drivers' locks) few. A key wakes it at once.
  const auto now = std::chrono::steady_clock::now();
  const bool busy = menu_->owns_input() || input_->HasNews();
  if (busy || now - last_read_ >= std::chrono::milliseconds(50)) {
    const float dt = last_read_ == std::chrono::steady_clock::time_point{}
                         ? 0.0f
                         : std::min(std::chrono::duration<float>(now - last_read_).count(), 0.5f);
    last_read_ = now;
    const bool owns = menu_->update_input(input_->Read(host_.input ? host_.input() : nullptr), dt);
    g_input_claimed.store(owns, std::memory_order_release);
    input_->SetWaitingForKey(menu_->capturing());
  }
  if (game_asked) g_game_asked.store(false, std::memory_order_release);   // the claim above has taken over

  if (menu_->is_open() != was_open_) {
    was_open_ = menu_->is_open();
    if (was_open_ && icons_ != nullptr) icons_->LookAhead();   // PrepareOverlay gets them
    // The game's own request has told the game already that a system screen is up; the SDK does that.
    if ((was_open_ ? !for_game_ : told_screen_up_) && host_.screen_up) host_.screen_up(was_open_);
    told_screen_up_ = was_open_ && !for_game_;
  }
  if (ScriptedRun()) {   // where the cursor is, for a run nobody watches
    const std::string focus = menu_->is_open() ? menu_->focus_description() : std::string("(closed)");
    if (focus != focus_logged_) {
      focus_logged_ = focus;
      REXLOG_WARN("menu script: cursor at {}", focus);
    }
  }

  const float since = last_frame_ == std::chrono::steady_clock::time_point{}
                          ? 0.0f
                          : std::chrono::duration<float>(now - last_frame_).count();
  last_frame_ = now;
  present_ms_.store(int(std::min(since, 1.0f) * 1000.0f));
  // Somebody else's dialog is up beside a notice and hears nothing: put right as an opening is, not by one try. (Once a second:
  // a window that belongs to no dialog of the drawer would ask for it with every picture.)
  const bool unheard = others_drawn_ && dialog_ != nullptr && !drawer_listens_ && !menu_->is_open() &&
                       now - others_asked_ >= std::chrono::seconds(1);
  const bool behind = DialogIsBehind();
  if ((behind || unheard || LookForOthers(now)) && !dialog_change_queued_.exchange(true)) {
    looked_ = now;
    if (unheard) others_asked_ = now;
    host_.later([this, once = !behind && !unheard, alive = std::weak_ptr<int>(alive_)] {
      if (alive.lock()) ChangeDialog(once);
    });
  }
  GiveUpWhenUnseen(since);
  if (dialog_ != nullptr && !drawer_listens_) {
    const float to_display = float(host_.window->GetMediumDpi()) / float(host_.window->GetDpi());
    input_->FeedMouse(host_.drawer->GetIO(), to_display);
  }

  // PMENU_TEST_SLOW_DRAW=<ms>: this present takes that much longer, as a slow graphics card's does (see ChangeDialog).
  static const int slow_ms = [] {
    const char* const v = std::getenv("PMENU_TEST_SLOW_DRAW");
    return v != nullptr ? std::atoi(v) : 0;
  }();
  if (slow_ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(slow_ms));
}

// Putting a dialog on the overlay registers the drawer with the window, and taking it off undoes that: the window's list of
// listeners belongs to the UI thread, which may be walking it, so it is done here and not in Frame. The renderer is kept from
// drawing meanwhile, but never waited for inside its lock: a thread that owns a window must not wait there for one that
// presents into it. It is asked again and again for longer than a present takes: Frame, which queued this, runs in the middle
// of one, and that one may hold the renderer until the graphics card is done with the picture. Fewer tries would start at the
// same point of every present and could miss each time (with 80 ms a picture half of the openings were never drawn). It ends
// with the first gap, so only a present that long costs this thread that much.
void OverlayMenu::ChangeDialog(bool once) {
  const auto started = std::chrono::steady_clock::now();
  const auto patience = std::chrono::milliseconds(std::clamp(2 * present_ms_.load(), 250, 500));
  bool done = host_.between_draws([this] { SettleDialog(); });
  while (!done && !once && std::chrono::steady_clock::now() - started < patience) {
    std::this_thread::yield();   // no sleep: a game that is behind lets go of its renderer for a few microseconds only
    done = host_.between_draws([this] { SettleDialog(); });
  }
  dialog_change_queued_ = false;
}

// Is what is on the overlay not what should be there?
bool OverlayMenu::DialogIsBehind() const {
  if (menu_->wants_draw() != (dialog_ != nullptr)) return true;
  return dialog_ != nullptr && menu_->is_open() != dialog_for_menu_;
}

// With only a notice up: once a second a look for a dialog of somebody else's that has come up or gone meanwhile. Worth one try
// and no waiting: asked from the middle of a present it often misses, but one that draws a window is found by that (Draw), so
// this is for one that draws none, and for when they have gone. Not needed while one is heard and seen. Else it is, however long
// the notice stays: the drawer tells only whether it has any dialog, so the menu's own has to come off for the answer.
bool OverlayMenu::LookForOthers(std::chrono::steady_clock::time_point now) const {
  return dialog_ != nullptr && !menu_->is_open() && !(drawer_listens_ && others_drawn_) && now - looked_ >= std::chrono::seconds(1);
}

// The menu has its own reader for the keys, and hands ImGui the mouse in Frame: the window's events are not to reach ImGui
// from this thread while the other one draws with it, so the drawer hears none of them. Unless there are other dialogs on it,
// which have nobody else to tell them: they lose the window's events only while the menu is open.
void OverlayMenu::SettleDialog() {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  const bool wanted = menu_->wants_draw(), open = menu_->is_open();
  if (!wanted && dialog_ == nullptr) return;

  const bool was_there = dialog_ != nullptr;
  const bool listened = was_there ? drawer_listens_ : host_.drawer->HasDialogs();
  ImGuiIO& io = host_.drawer->GetIO();
  const auto forget_mouse = [&io] {
    for (bool& down : io.MouseDown) down = false;
  };
  bool others = false;   // of no matter while the menu is open
  if (!was_there || !open) {
    // ImGui had the mouse from Frame, not from the window: the drawer must not find a button down and let go of a capture
    // it never took.
    if (!listened) forget_mouse();
    dialog_.reset();     // for this moment: the drawer only tells whether it has any
    others = host_.drawer->HasDialogs();
    if (wanted) dialog_ = std::make_unique<Dialog>(host_.drawer, this);
  }
  // (The drawer puts itself on the window's list with its first dialog and goes with its last.)
  const bool listens = others && !open;
  host_.window->RemoveInputListener(host_.drawer);
  if (listens) host_.window->AddInputListener(host_.drawer, host_.drawer_z_order);
  if (listened && !listens && wanted) {   // what is down it will not hear of again
    if (io.MouseDown[0] || io.MouseDown[1]) host_.window->ReleaseMouse();
    forget_mouse();
    io.ClearInputKeys();
  }
  if (wanted && !listens && (listened || !was_there)) input_->StartMouse();
  std::string line = std::string(!wanted ? "nothing" : open ? "the menu" : "a notice") + (others ? ", and other dialogs" : "") +
                     "; the window " + (listens ? "tells" : "does not tell") + " the overlay's drawer";
  if (line != dialog_logged_) {   // (a look for others mostly finds things as they were)
    REXLOG_DEBUG("menu: on the overlay: {}", line);
    dialog_logged_ = std::move(line);
  }
  drawer_listens_ = wanted && listens;
  dialog_for_menu_ = open;
}

// The menu is open and has all the input: is it really drawn, with each present?
void OverlayMenu::GiveUpWhenUnseen(float dt) {
  if (!menu_->is_open() || std::exchange(drawn_, false)) {
    unseen_ = 0.0f;
    unseen_presents_ = 0;
    if (!menu_->is_open()) seen_ = false;
    return;
  }
  if (++unseen_presents_ == 1) unseen_since_ = std::chrono::steady_clock::now();
  unseen_ += std::min(dt, 0.25f);   // a hitch of the game's is no failure of the menu's
  if (unseen_ < 1.0f) return;
  unseen_ = 0.0f;
  REXLOG_ERROR("menu: it has been open and not on the screen for a second ({}); it is closed again and the game has its input back",
               dialog_ != nullptr ? "nothing draws the overlay" : "the renderer was never free");
  if (!seen_) model_.undo();   // whatever was changed, nobody saw it
  menu_->close();
}

// A size picked while fullscreen goes to the window when it comes back, and the row says what the window really is.
void OverlayMenu::FollowWindow() {
  if (!WindowSize::kLive || model_.find(kWindowSize) == nullptr) return;
  uint32_t width = 0, height = 0;
  if (host_.window_pixels) host_.window_pixels(width, height);
  window_size_->Follow(width, height, Cvar(kFullscreen) == "true");
  if (!menu_->is_open()) return;
  for (const auto& setting : model_.settings())
    if (setting->id == kWindowSize) setting->help = window_size_->Help();
  if (std::string text; window_size_->TakeShortfall(text)) menu_->status(text, false);
}

void OverlayMenu::ShowUnlocked(std::vector<rex::system::AchievementEvent> unlocked) {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  unlocked_.insert(unlocked_.end(), std::make_move_iterator(unlocked.begin()), std::make_move_iterator(unlocked.end()));
  has_unlocked_.store(!unlocked_.empty(), std::memory_order_release);
  if (icons_ != nullptr) icons_->ListChanged();   // the list may be up
}

// The icons' textures are made here and nowhere else: this runs outside the overlay's pass. The notice comes with the next
// picture, and so do the icons that the achievements page waits for.
void OverlayMenu::PrepareOverlay() {
  const bool wanted = icons_ != nullptr && icons_->waiting();
  if (!wanted && !has_unlocked_.load(std::memory_order_acquire)) return;
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  if (wanted) {
    icons_->AskForSome();
    if (!icons_->waiting()) REXLOG_WARN("menu: the achievements' icons are there: {} of {}", icons_->pictures(), icons_->known());
  }
  for (const rex::system::AchievementEvent& event : unlocked_) {
    Icon icon;
    if (icons_ != nullptr) icon = icons_->AskNow(event.achievement);
    menu_->notice("Achievement unlocked", event.achievement.label + "  " + std::to_string(event.achievement.gamerscore) + "G", icon,
                  4.5f);
    REXLOG_WARN("menu: unlock notice, {} its icon", icon.valid() ? "with" : "WITHOUT");
  }
  unlocked_.clear();
  has_unlocked_.store(false, std::memory_order_release);
}

int OverlayMenu::NoticeIn(NoticeAt at, std::string title, std::string body, Icon icon, float seconds) {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  return set_up_ ? menu_->notice_in(at, std::move(title), std::move(body), icon, seconds) : 0;
}

int OverlayMenu::NoticeKeep(NoticeAt at, std::string title, std::string body, Icon icon) {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  return set_up_ ? menu_->notice_keep(at, std::move(title), std::move(body), icon) : 0;
}

bool OverlayMenu::NoticeText(int handle, const std::string& title, const std::string& body) {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  return set_up_ && menu_->notice_text(handle, title, body);
}

bool OverlayMenu::NoticeUp(int handle) const {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  return set_up_ && menu_->notice_up(handle);
}

void OverlayMenu::NoticeDrop(int handle) {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  if (set_up_) menu_->notice_drop(handle);
}

void OverlayMenu::ToggleAchievements() {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  if (!menu_->capturing()) menu_->toggle_at(host_.achievements_entry);
}

bool OverlayMenu::ShowAchievementsForGame(std::function<void()> on_closed) {
  if (menu_ == nullptr || !menu_->has_page(host_.achievements_entry)) {
    REXLOG_WARN("menu: the game asked for the achievements, and there is no page \"{}\"", host_.achievements_entry);
    return false;
  }
  std::lock_guard<std::mutex> lock(game_request_mutex_);
  if (game_waits_) return false;
  game_waits_ = true;
  tell_game_ = std::move(on_closed);
  g_game_asked.store(true, std::memory_order_release);
  REXLOG_WARN("menu: the game asked for the achievements");
  return true;
}

// From inside Menu::close. (A request that came after this visit's last look at it opens the menu again.)
void OverlayMenu::OnClosed() {
  if (!for_game_) return;
  for_game_ = false;
  std::function<void()> tell;
  {
    std::lock_guard<std::mutex> lock(game_request_mutex_);
    tell = std::move(tell_game_);
    tell_game_ = nullptr;
    game_waits_ = false;
  }
  REXLOG_WARN("menu: closed; the game is told");
  // It broadcasts to the game, which takes the kernel's global lock: not from here, under the renderer's mutex.
  if (tell) host_.later(std::move(tell));
}

bool OverlayMenu::SaveNow(std::string* why) {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  if (!model_.unsaved()) return true;
  int written = 0;
  std::string reason;
  if (model_.save(*store_, &written, &reason)) {
    REXLOG_WARN("menu: saved {} setting(s) because the game asked for it", written);
    return true;
  }
  REXLOG_ERROR("menu: the changed settings could not be saved: {}", reason);
  if (why != nullptr) *why = "Not saved: " + reason;
  return false;
}

void OverlayMenu::TapKey(rex::ui::KeyEvent& e, bool let_go) { input_->TapKey(e, let_go); }

void OverlayMenu::Draw(float width, float height, double time) {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  drawn_ = true;
  if (menu_->is_open() && !std::exchange(seen_, true) && unseen_presents_ > 3) {
    const auto took = std::chrono::steady_clock::now() - unseen_since_;
    REXLOG_WARN("menu: it took {} pictures, {} ms, to come onto the screen", unseen_presents_,
                std::chrono::duration_cast<std::chrono::milliseconds>(took).count());
  }
  pmenu::Frame frame;
  frame.display = ImVec2(width, height);
  frame.font = PickFont(frame.display);
  frame.time = time;
  if (host_.text_size) frame.text_size = text_size_of(host_.text_size());
  menu_->draw(frame);
  others_drawn_ = !menu_->is_open() && OthersInPicture();
}

// The library's rule for the window's size and the player's own text size (pick_font). The menu grows with the window, so this is the same picture at every size of it, and a window that is
// shown shrunk (a Steam Deck's screen) needs nothing extra.
ImFont* OverlayMenu::PickFont(ImVec2 display) {
  const std::string size = host_.text_size ? host_.text_size() : std::string("normal");
  ImFont* const font = pick_font(host_.fonts.data(), int(host_.fonts.size()), display, text_size_of(size), menu_->theme());
  if (font == nullptr) return nullptr;
  if (const int key = int(font->LegacySize) * 100000 + int(display.y); key != font_logged_) {
    font_logged_ = key;
    REXLOG_WARN("menu: text is {:.0f} px in a window {:.0f} lines high (menu text size {})", font->LegacySize, display.y, size);
  }
  return font;
}

}  // namespace pmenu::rexglue
