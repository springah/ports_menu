// Stand-in, see ../cvar.h: the UI thread's queue. The test runs it, one turn of the loop at a time.
#pragma once
#include <cstddef>
#include <deque>
#include <functional>
#include <utility>

namespace rex::ui {

class WindowedAppContext {
 public:
  bool CallInUIThreadDeferred(std::function<void()> function) {
    if (fake_quit) return false;
    fake_queue.push_back(std::move(function));
    return true;
  }

  // As the SDK's loop: what is queued now, not what comes while this runs.
  void fake_turn() {
    for (size_t n = fake_queue.size(); n > 0; --n) {
      const std::function<void()> f = std::move(fake_queue.front());
      fake_queue.pop_front();
      f();
    }
  }

  std::deque<std::function<void()>> fake_queue;
  bool fake_quit = false;   // the loop takes no more functions
};

}  // namespace rex::ui
