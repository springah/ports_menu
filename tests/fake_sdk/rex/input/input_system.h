// Stand-in, see cvar.h: a wheel that is what the test says it is, and counts what is asked of it.
#pragma once
#include <vector>

#include <rex/input/wheel.h>

namespace rex::input {

class InputSystem {
 public:
  bool GetWheelSetupInfo(uint32_t, WheelSetupInfo* out) { return found ? (*out = setup, true) : false; }
  bool WheelCaptureStart(uint32_t, WheelCaptureKind) {
    if (!found) return false;
    ++starts;
    capture = WheelCaptureResult();
    capture.status = WheelCaptureStatus::kWaiting;
    capture.seconds_left = kWheelCaptureSeconds;
    return true;
  }
  bool WheelCapturePoll(uint32_t, WheelCaptureResult* out) {
    ++polls;
    *out = capture;
    return true;
  }
  void WheelCaptureCancel(uint32_t) { ++cancels; }
  bool GetWheelFFTestInfo(uint32_t, WheelFFTestInfo* out) { return found ? (*out = forces, true) : false; }
  bool WheelFFTest(uint32_t, WheelFFTestKind kind) {
    tests.push_back(kind);
    forces.playing = kind != WheelFFTestKind::kStop;
    forces.playing_kind = kind;
    return true;
  }

  bool found = true;
  WheelSetupInfo setup;
  WheelCaptureResult capture;
  WheelFFTestInfo forces;
  int starts = 0, polls = 0, cancels = 0;
  std::vector<WheelFFTestKind> tests;
};

}  // namespace rex::input
