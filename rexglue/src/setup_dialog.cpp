// The set-up window's pages on the overlay (setup_dialog.h).
#include "ports_menu_rexglue/setup_dialog.h"

#include <optional>
#include <string>
#include <utility>

#include "imgui.h"

#include <rex/ui/imgui_drawer.h>

namespace pmenu::rexglue {

SetupDialog::SetupDialog(rex::ui::ImGuiDrawer* drawer, SetupHost host) : ImGuiDialog(drawer), pages_(std::move(host)) { current_ = this; }

SetupDialog::~SetupDialog() {
  if (current_ == this) current_ = nullptr;
  if (up_ != nullptr && *up_ == this) *up_ = nullptr;
}

void SetupDialog::OnDraw(ImGuiIO& io) {
  pages_.draw(io.DisplaySize);
  if (pages_.finished()) Close();   // behind this call the SDK deletes the dialog
}

// ------------------------------------------------------------------------------------------------------------------
// the frames
// ------------------------------------------------------------------------------------------------------------------

// The tick holds it as well, so that a function of the game's may stop the frames, or destroy them, while one of these runs.
struct SetupFrames::State {
  SetupFrames* owner = nullptr;   // there as long as `stopped` is false
  rex::ui::ImGuiDrawer* drawer = nullptr;
  std::optional<SetupHost> host;   // until the dialog is made
  std::function<bool()> show_frame;
  std::function<void(SetupHost&&)> gave_up;
  int failed = 0;
  bool busy = false;   // inside a tick
  bool stopped = false;

  // The game's functions go with the frames, not with the ticker's last hold on this, which may be in the UI thread's queue for longer.
  void LetGo() {
    host.reset();
    show_frame = nullptr;
    gave_up = nullptr;
  }

  void Tick() {
    busy = true;
    const bool shown = show_frame();
    if (!stopped && host) MakeDialog(shown);   // (else the dialog is up: that was its picture)
    busy = false;
    if (stopped) LetGo();
  }

  void MakeDialog(bool shown) {
    if (!shown && ++failed < kGiveUpAfter) return;
    SetupHost h = std::move(*host);
    host.reset();
    if (shown) {
      const auto up = owner->up_;
      auto* const dialog = new SetupDialog(drawer, std::move(h));
      dialog->up_ = up;
      *up = dialog;
      return;
    }
    if (h.log)   // (what comes next is the game's to say: gave_up)
      h.log("no picture could be shown after " + std::to_string(failed) + " tries; the set-up window is given up and the game decides how to go on");
    const auto tell = std::move(gave_up);
    owner->Stop();
    if (tell) tell(std::move(h));
  }
};

SetupFrames::~SetupFrames() { Stop(); }

bool SetupFrames::Start(rex::ui::WindowedAppContext& context, rex::ui::ImGuiDrawer* drawer, SetupHost host,
                        std::function<bool()> show_frame, std::function<void(SetupHost&&)> gave_up) {
  if (state_ != nullptr) return false;
  state_ = std::make_shared<State>();
  state_->owner = this;
  state_->drawer = drawer;
  state_->host = std::move(host);
  state_->show_frame = std::move(show_frame);
  state_->gave_up = std::move(gave_up);
  return ticker_.Start(context, [state = state_] { state->Tick(); });
}

void SetupFrames::Stop() {
  if (state_ == nullptr) return;
  ticker_.Stop();
  const auto state = std::move(state_);
  state->stopped = true;
  if (!state->busy) state->LetGo();
}

// ------------------------------------------------------------------------------------------------------------------
// while the game waits for an answer
// ------------------------------------------------------------------------------------------------------------------
namespace {

// The notice is a real one: of a menu that has no pages and is never opened.
class CheckingNotice final : public rex::ui::ImGuiDialog {
 public:
  CheckingNotice(rex::ui::ImGuiDrawer* drawer, const CheckingOptions& options)
      : ImGuiDialog(drawer), pick_font_(options.pick_font), text_size_(options.text_size), menu_(model_, nullptr, Hooks()) {
    menu_.notice_keep(options.at, "", options.words);
  }

 protected:
  void OnDraw(ImGuiIO& io) override {
    Frame frame;
    frame.display = io.DisplaySize;
    frame.font = pick_font_ ? pick_font_(io.DisplaySize) : pick_font(io.Fonts->Fonts.Data, io.Fonts->Fonts.Size, io.DisplaySize, text_size_);
    frame.time = ImGui::GetTime();
    frame.text_size = text_size_;
    menu_.draw(frame);
  }

 private:
  std::function<ImFont*(ImVec2)> pick_font_;
  TextSize text_size_;
  Model model_;
  Menu menu_;
};

}  // namespace

struct CheckingFrames::State {
  using Clock = std::chrono::steady_clock;

  CheckingFrames* owner = nullptr;   // there as long as `stopped` is false
  rex::ui::ImGuiDrawer* drawer = nullptr;
  std::function<bool()> waiting, show_frame;
  std::function<void()> done;
  CheckingOptions options;
  std::unique_ptr<rex::ui::ImGuiDialog> notice;
  Clock::time_point started = Clock::now(), seen_since;
  bool answered = false;
  bool pictures = false;   // one has been shown: the font is uploaded
  bool seen = false;       // one with the notice has been shown
  bool busy = false;       // inside a function of the game's
  bool stopped = false;

  void LetGo() {
    waiting = show_frame = nullptr;
    done = nullptr;
    options.pick_font = nullptr;
  }

  void Tick() {
    busy = true;
    const bool over = Step();
    busy = false;
    if (stopped) LetGo();
    if (stopped || !over) return;
    const auto tell = std::move(done);
    owner->Stop();
    if (tell) tell();   // last: the frames may be gone after it, or running again
  }

  // True: it is time for `done`.
  bool Step() {
    if (!answered) answered = !waiting();
    if (stopped) return false;
    const auto now = Clock::now();
    if (answered && (!seen || now - seen_since >= options.at_least)) {
      notice.reset();
      if (seen) show_frame();   // the window is clear again
      return true;
    }
    if (pictures && notice == nullptr && now - started >= options.show_after) notice = std::make_unique<CheckingNotice>(drawer, options);
    const bool shown = show_frame();
    if (!shown || stopped) return false;
    pictures = true;
    if (notice != nullptr && !seen) {
      seen = true;
      seen_since = Clock::now();
    }
    return false;
  }
};

CheckingFrames::~CheckingFrames() { Stop(); }

bool CheckingFrames::Start(rex::ui::WindowedAppContext& context, rex::ui::ImGuiDrawer* drawer, std::function<bool()> waiting,
                           std::function<bool()> show_frame, std::function<void()> done, CheckingOptions options) {
  if (state_ != nullptr) return false;
  state_ = std::make_shared<State>();
  state_->owner = this;
  state_->drawer = drawer;
  state_->waiting = std::move(waiting);
  state_->show_frame = std::move(show_frame);
  state_->done = std::move(done);
  state_->options = std::move(options);
  return ticker_.Start(context, [state = state_] { state->Tick(); });
}

void CheckingFrames::Stop() {
  if (state_ == nullptr) return;
  ticker_.Stop();
  const auto state = std::move(state_);
  state->stopped = true;
  state->notice.reset();
  if (!state->busy) state->LetGo();
}

}  // namespace pmenu::rexglue
