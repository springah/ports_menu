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

}  // namespace pmenu::rexglue
