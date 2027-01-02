// Stand-in, see ../cvar.h: the ticker, without its thread and without any time. The test asks for the ticks (fake_ask); they go
// through the context's queue, one at a time, as the SDK's do. Kept of its promises: no tick after Stop, not even one that was asked
// for; Stop from inside the tick; the function lives until the tick that was asked for has left the queue.
#pragma once
#include <algorithm>
#include <chrono>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include <rex/ui/windowed_app_context.h>

namespace rex::ui {

class UiTicker {
 public:
  UiTicker() = default;
  ~UiTicker() { Stop(); }
  UiTicker(const UiTicker&) = delete;
  UiTicker& operator=(const UiTicker&) = delete;

  bool Start(WindowedAppContext& context, std::function<void()> tick,
             std::chrono::milliseconds period = std::chrono::milliseconds(16),
             std::chrono::milliseconds rest = std::chrono::milliseconds(4)) {
    if (state_ != nullptr) return false;
    state_ = std::make_shared<State>();
    state_->context = &context;
    state_->tick = std::move(tick);
    fake_period = period;
    fake_rest = rest;
    fake_running.push_back(this);
    return true;
  }
  void Stop() {
    if (state_ == nullptr) return;
    state_->stop = true;
    state_.reset();
    fake_running.erase(std::remove(fake_running.begin(), fake_running.end(), this), fake_running.end());
  }
  bool IsTicking() const { return state_ != nullptr && !state_->done; }

  // What the SDK's thread does once the period and the rest are over: asks for the next tick, unless the last has not ended.
  static void fake_ask() {
    for (UiTicker* ticker : fake_running) {
      const auto state = ticker->state_;
      if (state->queued || state->done) continue;
      state->queued = true;
      state->done = !state->context->CallInUIThreadDeferred([state] {
        if (!state->stop) state->tick();
        state->queued = false;
      });
    }
  }

  static inline std::vector<UiTicker*> fake_running;
  static inline std::chrono::milliseconds fake_period{0}, fake_rest{0};   // the last Start's

 private:
  struct State {
    WindowedAppContext* context = nullptr;
    std::function<void()> tick;
    bool queued = false, stop = false, done = false;
  };
  std::shared_ptr<State> state_;
};

}  // namespace rex::ui
