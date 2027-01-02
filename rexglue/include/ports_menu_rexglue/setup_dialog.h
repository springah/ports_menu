// The set-up window's pages (ports_menu/setup_pages.h) on the overlay of a game on the SDK, before the game runs.
//
// SetupDialog is the window as a dialog of the game's ImGuiDrawer. SetupFrames shows it where nothing presents yet: a game that
// draws the overlay itself (see overlay_menu.h) has no picture to put it on before its own first one. CheckingFrames, at the end, is for
// the moment before that, while the game waits for the answer whether there is a newer version.
//
//   setup_frames_.Start(app_context(), overlay_drawer, std::move(host), [this] { return ShowOverlayOnly(); },
//                       [](pmenu::SetupHost&& host) { host.play({}); });
//
// How a game takes it:
//   1. It fills a pmenu::SetupHost. `play` is called from inside the overlay's drawing: it must only note the folder and leave the
//      start to WindowedAppContext::CallInUIThreadDeferred. That function shows one more picture, now without the dialog, if the window
//      is to be clear while the game loads (nothing here does it), calls SetupFrames::Stop() and starts the game.
//   2. It starts the frames once the window and the drawer exist. Where the SDK has a presenter of its own, which repaints by itself,
//      it needs no frames and makes the dialog itself: new SetupDialog(drawer, std::move(host)).
//   3. It hands on what the app hears, while there are pages (SetupFrames::pages): a file that was dropped to add_source, that the
//      window has the focus again to look_again, and that the program is asked to end to will_close and exchange. For the last: ask
//      will_close(true) and then exchange() EVERY time, a retry included, and ask the updater's own lock against ending as well (an
//      updater on a thread of its own could begin to replace files right after the pages said "none"); the rule is at
//      SetupPages::exchange.
//   4. SetupFrames::Stop() first thing in the app's destructor, as the frames use what the app is made of.
//
// UI thread throughout, but for SetupHost::install. Nothing here makes a texture. `play`, `quit` and what the app does when its window
// closes may end the process from in here and never return: nothing here needs its destructor to have run.
// Needs an SDK with rex/ui/ui_ticker.h; built with PMENU_REXGLUE_SETUP.
#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <string>

#include <rex/ui/imgui_dialog.h>
#include <rex/ui/ui_ticker.h>

#include "ports_menu/setup_pages.h"

namespace rex::ui {
class ImGuiDrawer;
class WindowedAppContext;
}  // namespace rex::ui

namespace pmenu::rexglue {

// Made with `new`, as every dialog of the SDK's: after "Play" it closes and deletes itself, at the end of the drawing in which `play`
// was called. One that is still up when the program ends may simply be left. Who deletes it earlier does so while nothing draws and
// the drawer and its window are still there, and waits for an install that runs (SetupPages).
class SetupDialog final : public rex::ui::ImGuiDialog {
 public:
  SetupDialog(rex::ui::ImGuiDrawer* drawer, SetupHost host);
  ~SetupDialog() override;

  // The one that is up, or null, however it was made. As with SetupFrames::pages: ask each time, never keep it.
  static SetupDialog* Current() { return current_; }
  SetupPages& pages() { return pages_; }

  // The pad and the keyboard through ImGui's navigation; the dialog has all the input while it is up.
  bool WantsGamepadNavigation() const override { return true; }

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  friend class SetupFrames;
  SetupPages pages_;
  std::shared_ptr<SetupDialog*> up_;   // what the SetupFrames that made it have of it
  static inline SetupDialog* current_ = nullptr;
};

// Shows a picture of the overlay about sixty times a second, each on the UI thread and each after the last one has ended and the
// window had a moment for its own events (rex::ui::UiTicker).
class SetupFrames {
 public:
  // So many pictures in a row that could not be shown, about five seconds: it gives up.
  static constexpr int kGiveUpAfter = 300;

  SetupFrames() = default;
  ~SetupFrames();   // Stop
  SetupFrames(const SetupFrames&) = delete;
  SetupFrames& operator=(const SetupFrames&) = delete;

  // `show_frame` shows one picture of the overlay alone and says whether it did. It also does what the game's own hooks would do
  // before a picture, such as telling the renderer which display the window is on. The drawer's Draw has to run in it even while
  // there is no dialog: that is when the SDK uploads the font's texture.
  //
  // So the dialog is made by the first picture that was shown, and is on the next one. Once it is there nothing is counted any more: a
  // minimised window may show nothing for as long as it likes.
  //
  // If none can be shown (a window that has no size yet, no device at all), `gave_up` is called after kGiveUpAfter tries: once, when the
  // frames have been stopped already, so that no show_frame comes after it and another Stop does nothing. It gets the host back, whose
  // functions nobody has called but `log`, and has to start the game some other way, with host.play({}) say (an empty path: not from
  // the window), or to end the program. It need not return.
  //
  // False, and nothing is changed, while it is running already.
  bool Start(rex::ui::WindowedAppContext& context, rex::ui::ImGuiDrawer* drawer, SetupHost host, std::function<bool()> show_frame,
             std::function<void(SetupHost&& host)> gave_up);

  // Ends the ticks, and that is all: no show_frame is called after this, and the renderer is the game's alone. It shows no last picture
  // and leaves a dialog that is up where it is. May be called from anywhere on the UI thread, also from inside a picture (a function of
  // the host's, `show_frame`), and when nothing is running; but not from an SDL event watch or filter (see UiTicker::Stop).
  void Stop();

  // The pages of the dialog that these frames made: null before it is there, and again by itself as soon as it has gone, also after
  // Stop. Good until the next picture, so ask each time.
  SetupPages* pages() const { return *up_ != nullptr ? &(*up_)->pages() : nullptr; }

  bool IsRunning() const { return state_ != nullptr; }

 private:
  struct State;
  std::shared_ptr<State> state_;   // while it is running; the tick has it too
  const std::shared_ptr<SetupDialog*> up_ = std::make_shared<SetupDialog*>(nullptr);   // the dialog clears it when it goes
  rex::ui::UiTicker ticker_;
};

struct CheckingOptions {
  std::string words = SetupWords().checking_at_start;   // "Checking for updates..."
  std::chrono::milliseconds show_after{500};   // an answer that is there by then: no notice at all
  std::chrono::milliseconds at_least{500};     // how long the notice stays once it is on the screen
  NoticeAt at = NoticeAt::BottomRight;         // where OverlayMenu has its notices
  TextSize text_size = TextSize::Normal;       // the player's own, as for the menu
  // As SetupHost::pick_font, and called from inside the drawing. Empty: pmenu::pick_font from all fonts of the overlay's atlas, which is
  // right for a game that has called add_fonts.
  std::function<ImFont*(ImVec2 display)> pick_font;
};

// Before the game or the set-up window: waits for an answer, such as the one to "is there a newer version?" (pmenu::update::StartCheck),
// and shows pictures meanwhile, so that the window is not just black. They are empty at first, and then have one notice, drawn by
// Menu itself. It ticks as SetupFrames does, in place of a ticker of the game's own.
//
//   checking_.Start(app_context(), overlay_drawer, [this] { return start_.Look() == Found::kWaiting; },
//                   [this] { return ShowOverlayOnly(); }, [this] { /* the set-up window with its question, or the game */ });
class CheckingFrames {
 public:
  CheckingFrames() = default;
  ~CheckingFrames();   // Stop
  CheckingFrames(const CheckingFrames&) = delete;
  CheckingFrames& operator=(const CheckingFrames&) = delete;

  // `waiting` is asked with every tick until it says false for the first time. `show_frame` is the function SetupFrames gets. Where it
  // shows nothing there is no notice, and all else is the same. There is no giving up: `waiting` has to say false some day.
  //
  // `done` is called once, when the answer is there and the notice, if it was seen, has had its time. The frames have been stopped
  // by then, the notice is gone, and if it was seen one more empty picture has been shown, so that it does not stand there while the
  // game loads. `done` runs on the UI thread, inside the last tick but outside the overlay's drawing. It may start SetupFrames or the
  // game, start or destroy these frames, end the program, and never return.
  //
  // False, and nothing is changed, while it is running already.
  bool Start(rex::ui::WindowedAppContext& context, rex::ui::ImGuiDrawer* drawer, std::function<bool()> waiting,
             std::function<bool()> show_frame, std::function<void()> done, CheckingOptions options = {});

  // Before the answer: no `done` and no show_frame after this, and the notice is gone. For where it may be called from see
  // SetupFrames::Stop; and not from inside the overlay's drawing (pick_font). The drawer has to be there still.
  void Stop();

  bool IsRunning() const { return state_ != nullptr; }

 private:
  struct State;
  std::shared_ptr<State> state_;   // while it is running; the tick has it too
  rex::ui::UiTicker ticker_;
};

}  // namespace pmenu::rexglue
