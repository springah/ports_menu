// The menu's life on the overlay of a game on the SDK: one object that owns the model, the store, the input and the menu, and
// puts the menu on the game's ImGui drawer while there is something to draw.
//
// For a game that draws the SDK's overlay itself (an ImGuiDrawer of its own on its renderer's ImmediateDrawer, drawn at every
// present). The game runs on behind the menu and gets no input from pads, keyboard and mouse while it is open, nor after it
// closed until what was held then has been let go, one second at the most (InputClaimed).
//
// How a game takes it:
//   1. SetScriptVariable("MYGAME_MENU_SCRIPT") (input_reader.h), for its unattended test runs.
//   2. OverlayMenu menu(host); then menu.SetUp(settings, file, pages): the settings from cvar_settings.h and keys_page.h, the
//      pages added to the pmenu::Menu it is given. On the UI thread, once the drawer and the window exist and every setting
//      has its value.
//   3. From the overlay's hook before each draw: Frame(). From a hook OUTSIDE the overlay's pass, where a texture may be made
//      and filled (at a frame's end, before the swap chain's next picture is acquired): PrepareOverlay().
//   4. InputClaimed() in the SDK's claims (InputSystem::SetGamepadsClaimedCallback, SetKeyboardClaimedCallback) and wherever
//      the game reads a device past the SDK.
//   5. SaveNow() before the program ends; ToggleAchievements, ShowAchievementsForGame and ShowUnlocked for the achievements;
//      ChangedFullscreen where the game remembers its fullscreen key.
//
// An open menu that is not drawn for a second (the window's thread is stuck, the renderer never lets go) closes again, with a
// line in the log: it must not hold the game's input unseen. The second is counted in pictures, a quarter of it for each at the
// most, so it is longer where a picture takes longer than that. If the menu had not been drawn at all since it opened, what
// was changed meanwhile is undone; otherwise it is kept and saved as on any close. A menu that took more than three pictures
// to appear says how long.
// PMENU_TEST_SLOW_DRAW=<ms> in the environment makes every present that much longer, as a slow graphics card does.
//
// Settings with these ids are looked after when the game has them (common_settings.h declares both):
//   "fullscreen"    follows the cvar of that name, however it was changed; its apply is FullscreenApply()
//   "window_size"   its apply is WindowSizeApply(), and the row's help says what the window really is (window_size.h)
#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <rex/system/achievement_manager.h>

#include "ports_menu/ports_menu.h"
#include "ports_menu_rexglue/cvar_settings.h"
#include "ports_menu_rexglue/window_size.h"

namespace rex::ui {
class ImGuiDrawer;
class KeyEvent;
class Window;
}  // namespace rex::ui
namespace rex::input {
class InputSystem;
}

namespace pmenu::rexglue {

class AchievementIcons;
class InputReader;

struct OverlayHost {
  rex::ui::Window* window = nullptr;
  rex::ui::ImGuiDrawer* drawer = nullptr;
  std::function<rex::input::InputSystem*()> input;     // null once the game shuts down
  std::vector<ImFont*> fonts;                          // baked in the drawer's atlas, smallest first: add_fonts (fonts.h)
  std::function<void(std::function<void()>)> later;    // runs it on the UI thread, not from inside this call
  // Runs a function while the renderer draws nothing, or answers false at once when it is busy. One call must not wait:
  // the UI thread must not wait inside the renderer's lock for a present into its own window. (To open and to close, the menu
  // asks again and again on that thread, without a pause, until the renderer is free; as a rule that is the end of the present
  // it began in. It goes on for a quarter of a second at least, two presents if that is longer, half a second at the most, and
  // begins again with the next Frame.)
  std::function<bool(const std::function<void()>&)> between_draws;
  std::function<void(uint32_t& width, uint32_t& height)> window_pixels;   // the window as the renderer has it; 0 = not yet

  // Quits. The game's own "Quit" entry calls it once the player has said yes. Start+Back held asks on that entry's page, and
  // calls this at once only where it cannot (Menu::quit_entry).
  std::function<void(const char* source)> quit;
  std::function<void(bool up)> screen_up;              // the menu opened / closed (on the thread that presents). Optional
  std::function<void(bool on)> set_fullscreen;         // to the window, not from inside this call
  std::function<std::string()> text_size;              // "tiny", "small", "normal", "large": see TextSize. Optional
  std::string version;                                 // "1.2.3", at the right of the hint line
  std::string in_use_note;                             // ends the log line that says the menu is in use

  // The entry of the left list that the game's achievements key and its own achievements entry open: the label it was added
  // with. A menu without one is fine: the game is then told at once that its list has closed.
  std::string achievements_entry = "Achievements";
  // The picture of an achievement, kept for the run; made when first asked for, which is only from PrepareOverlay. Optional.
  // For the unlock notice and for the rows of the achievements page (achievements_page.h), which are asked for eight at a time
  // with each PrepareOverlay from when the menu opens, each once for the run. No picture: ImTextureID_Invalid.
  std::function<ImTextureID(const rex::system::AchievementInfo&)> achievement_icon;

  // The cvars that hold the window's own keys: what a held one repeats is not a new press. (The SDK's binds do not look.)
  std::vector<std::string> window_binds = {"bind_achievements", "bind_fullscreen"};

  // The z order the drawer was made with (ImGuiDrawer does not tell it). Other dialogs may be on the same drawer: they get
  // the window's keys and mouse as ever, but for the time the menu is open. (One that comes up while a notice of the menu's is
  // showing gets them a moment after its window is first drawn, however long the notice stays. One that draws no window of its
  // own is only looked for once a second, with one try each, and may have to wait for longer.)
  size_t drawer_z_order = 64;
};

// True while the game must not see any input because of the menu. Any thread.
bool InputClaimed();
// Steam's Gaming Mode on a Deck: another program's window would open behind the game.
bool SteamGamingMode();

class OverlayMenu {
 public:
  explicit OverlayMenu(OverlayHost host);
  ~OverlayMenu();
  OverlayMenu(const OverlayMenu&) = delete;
  OverlayMenu& operator=(const OverlayMenu&) = delete;

  // Setting::apply for the two settings above, for SetUp's list. WindowSizeApply is empty where the size cannot be changed on
  // the running game: the setting waits for the next start then.
  std::function<void(const std::string&)> FullscreenApply();
  std::function<void(const std::string&)> WindowSizeApply();

  void SetUp(std::vector<HostSetting> settings, SettingsFile file, const std::function<void(Menu&)>& pages);

  // From the overlay's hook before each draw: reads the input, opens and closes, and has the menu put on the overlay while
  // there is something to draw. Draws nothing itself.
  void Frame();
  // What needs a texture is got ready here, outside the overlay's pass. Costs nothing when there is nothing to do.
  void PrepareOverlay();

  // Opens it at the next Frame, as its key would.
  void RequestOpen() { open_requested_ = true; }

  // These were unlocked: a notice for each, bottom right, with its picture. Before Frame, on its thread.
  void ShowUnlocked(std::vector<rex::system::AchievementEvent> unlocked);

  // Notices from the game's own code: Menu's calls of the same names, under this object's lock. For the thread that presents,
  // before, after or inside Frame, once SetUp is through (before that, and from `pages`, nothing happens: 0, or false, whichever
  // thread asks). Another thread may make them too if it holds no lock that the presenting thread, or what a setting's apply
  // does, waits for; it may have to wait for a picture to be drawn. `icon`: its texture exists already, made outside the
  // overlay's pass, and lasts until the notice is gone.
  // A notice takes no input from the game or from other dialogs, but it is drawn over them: one that stays can hide a button
  // that is still there to be clicked, so pick its place with that in mind. While it is up the overlay is drawn with every
  // picture.
  // menu().notice... directly, without that lock, is only for code that runs inside SetUp, Frame or the menu's drawing: `pages`,
  // a page, a row, a setting's apply, OverlayHost::input. Anywhere else, also on the presenting thread, it is a race: the UI
  // thread may be looking at the notices (ChangeDialog).
  int NoticeIn(NoticeAt at, std::string title, std::string body = std::string(), Icon icon = Icon(), float seconds = 0.0f);
  int NoticeKeep(NoticeAt at, std::string title, std::string body = std::string(), Icon icon = Icon());
  bool NoticeText(int handle, const std::string& title, const std::string& body = std::string());
  bool NoticeUp(int handle) const;
  void NoticeDrop(int handle);

  // The achievements key: opens the menu on that page, or closes it there. Before Frame, on its thread.
  void ToggleAchievements();
  // The game's own achievements entry (KernelState::set_show_achievements_ui): opens that page at the next Frame; the game gets
  // no input from this moment. `on_closed` runs on the UI thread once the menu has closed, whichever page it was on by then:
  // the game waits for it. False when a request is still open, or when the menu has no such page: it is not kept then, and the
  // SDK tells the game itself. Any thread, after SetUp.
  bool ShowAchievementsForGame(std::function<void()> on_closed);

  // What was changed is written now, not when the menu closes: the game is about to end with the menu open, or it has changed a
  // setting itself with the menu closed. False with the reason when it could not be. UI thread.
  bool SaveNow(std::string* why = nullptr);

  // The fullscreen cvar has this value because of the menu, which saves it itself when it closes.
  bool ChangedFullscreen(const std::string& now) const { return fullscreen_from_menu_ == now; }

  // For a test: a key pressed (and let go), as the window would deliver it to the menu. UI thread.
  void TapKey(rex::ui::KeyEvent& e, bool let_go = true);

  // Rows for a Debug page. LogFolderRow's `open` shows the folder in the system's file manager; a scripted run does not call
  // it.
  Row MarkLogRow();
  Row LogFolderRow(std::string log_name, std::function<bool()> open);
  Row ResetAllRow();   // opens a page that asks first

  Menu& menu() { return *menu_; }
  Model& model() { return model_; }

 private:
  class Dialog;
  void Draw(float width, float height, double time);   // inside the drawer's ImGui frame
  void OnClosed();
  void FollowWindow();
  bool DialogIsBehind() const;
  bool LookForOthers(std::chrono::steady_clock::time_point now) const;
  void ChangeDialog(bool once);   // UI thread. once: one try, no waiting for the renderer
  void SettleDialog();        // ... while the renderer draws nothing
  void GiveUpWhenUnseen(float dt);
  ImFont* PickFont(ImVec2 display);

  OverlayHost host_;
  mutable std::recursive_mutex mutex_;   // Frame and Draw on the presenting thread; SaveNow on the UI thread
  Model model_;
  std::unique_ptr<Store> store_;
  std::unique_ptr<InputReader> input_;
  std::unique_ptr<Menu> menu_;
  bool set_up_ = false;              // SetUp is through: from here on other code may ask for notices
  std::string dialog_logged_;        // the last line about what is on the overlay
  std::unique_ptr<Dialog> dialog_;   // on the overlay only while there is something to draw (ChangeDialog)
  bool dialog_for_menu_ = false;     // it is there for the open menu, not only for a notice
  bool drawer_listens_ = false;      // while dialog_ is there: the window gives the drawer its events, for other dialogs
  std::chrono::steady_clock::time_point looked_{};   // when a change of the dialog, or a look for others, was last asked for
  bool others_drawn_ = false;        // the last picture had a window of somebody else's, and the menu was closed
  std::chrono::steady_clock::time_point others_asked_{};   // when that last led to a change
  bool drawn_ = false;               // Draw ran since the last Frame
  bool seen_ = false;                // the menu was drawn since it opened
  float unseen_ = 0.0f;              // seconds, and presents, that it has been open and not drawn
  int unseen_presents_ = 0;
  std::chrono::steady_clock::time_point unseen_since_{};
  std::atomic<int> present_ms_{0};   // from one Frame to the next
  std::chrono::steady_clock::time_point last_frame_{};
  std::atomic<bool> dialog_change_queued_{false};
  const std::shared_ptr<int> alive_ = std::make_shared<int>(0);   // for what is still queued when this goes
  std::chrono::steady_clock::time_point last_read_{};
  bool was_open_ = false;
  std::atomic<bool> open_requested_{false};
  bool told_screen_up_ = false;   // OverlayHost::screen_up(true) was called for this visit
  bool for_game_ = false;         // this visit answers the game's request
  std::mutex game_request_mutex_;
  bool game_waits_ = false;       // under game_request_mutex_, both
  std::function<void()> tell_game_;
  std::shared_ptr<WindowSize> window_size_;   // shared with what it leaves for the UI thread
  std::vector<rex::system::AchievementEvent> unlocked_;   // waiting for PrepareOverlay
  std::atomic<bool> has_unlocked_{false};
  std::shared_ptr<AchievementIcons> icons_;   // under mutex_; shared with the achievements page. Null without achievement_icon
  std::string fullscreen_from_menu_;
  std::string focus_logged_;
  int font_logged_ = 0;
  int marks_ = 0;
};

}  // namespace pmenu::rexglue
