// Stand-in, see cvar.h: of the SDK's wheel types what the pages use, under the same names.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace rex::input {

inline constexpr uint32_t kWheelUserIndex = 0;
inline constexpr std::array<std::string_view, 22> kWheelButtonNames = {
    "a",  "b",    "x",    "y",     "start",    "back",       "lb",    "rb",    "ls",    "rs",    "up",
    "down", "left", "right", "shift_up", "shift_down", "gear1", "gear2", "gear3", "gear4", "gear5", "gear6"};
inline constexpr size_t kWheelButtonsPerName = 4;
inline constexpr float kWheelCaptureSeconds = 8.0f;

enum class WheelCaptureKind : uint8_t { kSteering, kPedal, kButton };
enum class WheelCaptureStatus : uint8_t { kNone, kWaiting, kDone, kTimedOut, kCancelled, kNotReleased, kOwnDpad };
struct WheelCaptureResult {
  WheelCaptureStatus status = WheelCaptureStatus::kNone;
  float seconds_left = 0.0f;
  int index = -1, direction = 0;
  bool half = false, on_wheel = true;
  uint16_t vendor = 0, product = 0;
  std::string device_name, setting;
};

struct WheelAxisInfo {
  bool automatic = true, mapped = false;
  int index = 0, direction = 0;
  bool half = false, centre_guess = false, on_wheel = true, device_connected = true;
  uint16_t vendor = 0, product = 0;
  std::string device_name;
};
struct WheelSetupInfo {
  std::string name;
  uint16_t vendor = 0, product = 0;
  float steering = 0.0f, accelerator = 0.0f, brake = 0.0f;
  WheelAxisInfo steering_axis, accelerator_axis, brake_axis;
  std::string buttons_map;
  bool buttons_auto = true;
  uint32_t names_held = 0;
  std::string buttons_held;
  std::string raw_held;
  std::vector<std::string> other_devices;
};

enum class WheelFFTestKind : uint8_t { kSpring, kPushLeft, kPushRight, kStop };
struct WheelFFTestInfo {
  bool available = false, dry_run = false;
  std::string why_not, effects;
  bool enabled = true, flip_push = false;
  int strength_percent = 100;
  bool playing = false;
  WheelFFTestKind playing_kind = WheelFFTestKind::kStop;
  float seconds_left = 0.0f;
  std::string last;
};

}  // namespace rex::input
