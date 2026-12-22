// The keyboard, the mouse and the pads as the menu reads them (input_reader.h).
#include "ports_menu_rexglue/input_reader.h"

#include <chrono>
#include <cstdlib>
#include <string_view>
#include <utility>

#include <rex/cvar.h>
#include <rex/input/pad_script.h>
#include <rex/logging.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/virtual_key.h>
#include <rex/ui/window.h>
#include <rex/ui/windowed_app_context.h>

#include "ports_menu_rexglue/keys_page.h"

namespace pmenu::rexglue {
namespace {

using rex::ui::VirtualKey;
using MouseButtonName = rex::ui::MouseEvent::Button;

// In front of an overlay drawer (64 in the ports) and of the app's key binds: while the menu is in use its key is nobody
// else's.
constexpr size_t kZOrder = 128;

std::string g_script_variable, g_script;

struct PadBind {
  const char* cvar;
  uint16_t button;   // XInput's bit
};
constexpr PadBind kPadBinds[] = {
    {"keybind_a", 0x1000},           {"keybind_b", 0x2000},
    {"keybind_x", 0x4000},           {"keybind_y", 0x8000},
    {"keybind_left_shoulder", 0x0100}, {"keybind_right_shoulder", 0x0200},
    {"keybind_lstick_press", 0x0040}, {"keybind_rstick_press", 0x0080},
    {"keybind_back", 0x0020},        {"keybind_start", 0x0010},
    {"keybind_dpad_up", 0x0001},     {"keybind_dpad_down", 0x0002},
    {"keybind_dpad_left", 0x0004},   {"keybind_dpad_right", 0x0008},
};

constexpr std::pair<std::string_view, uint16_t> kPadNames[] = {
    {"Up", 0x0001}, {"Down", 0x0002}, {"Left", 0x0004}, {"Right", 0x0008}, {"Start", 0x0010}, {"Back", 0x0020}, {"L3", 0x0040},
    {"R3", 0x0080}, {"LB", 0x0100},   {"RB", 0x0200},   {"A", 0x1000},     {"B", 0x2000},     {"X", 0x4000},    {"Y", 0x8000},
};

void add_buttons(Pad& pad, uint16_t buttons) {
  pad.up |= (buttons & 0x0001) != 0;
  pad.down |= (buttons & 0x0002) != 0;
  pad.left |= (buttons & 0x0004) != 0;
  pad.right |= (buttons & 0x0008) != 0;
  pad.start |= (buttons & 0x0010) != 0;
  pad.back |= (buttons & 0x0020) != 0;
  pad.l3 |= (buttons & 0x0040) != 0;
  pad.r3 |= (buttons & 0x0080) != 0;
  pad.lb |= (buttons & 0x0100) != 0;
  pad.rb |= (buttons & 0x0200) != 0;
  pad.a |= (buttons & 0x1000) != 0;
  pad.b |= (buttons & 0x2000) != 0;
  pad.x |= (buttons & 0x4000) != 0;
  pad.y |= (buttons & 0x8000) != 0;
}

// ImGui's number for the two buttons the menu knows.
int mouse_button(const rex::ui::MouseEvent& e) {
  return e.button() == MouseButtonName::kLeft ? 0 : e.button() == MouseButtonName::kRight ? 1 : -1;
}

// A key code that is a mouse button: its bit in InputReader::mouse_.
uint32_t mouse_bit(uint16_t vk) {
  switch (VirtualKey(vk)) {
    case VirtualKey::kLButton: return 1u << uint32_t(MouseButtonName::kLeft);
    case VirtualKey::kRButton: return 1u << uint32_t(MouseButtonName::kRight);
    case VirtualKey::kMButton: return 1u << uint32_t(MouseButtonName::kMiddle);
    default: return 0;
  }
}

}  // namespace

void SetScriptVariable(std::string name) {
  g_script_variable = std::move(name);
  const char* const v = g_script_variable.empty() ? nullptr : std::getenv(g_script_variable.c_str());
  g_script = v != nullptr ? v : "";
}

bool ScriptedRun() { return !g_script.empty(); }

InputReader::InputReader(rex::ui::Window* window, std::vector<std::string> window_binds)
    : window_(window), window_binds_(std::move(window_binds)) {
  ParseScript();
  if (window_ != nullptr) {
    window_->AddInputListener(this, kZOrder);
    window_->AddListener(this);
  }
}

InputReader::~InputReader() {
  if (window_ != nullptr) {
    window_->RemoveInputListener(this);
    window_->RemoveListener(this);
  }
}

void InputReader::OnClosing(rex::ui::UIEvent&) {
  if (window_ == nullptr) return;
  window_->RemoveInputListener(this);
  window_->RemoveListener(this);
  window_ = nullptr;
}

// Is it one of the window's own keys?
bool InputReader::IsWindowKey(uint16_t vk) const {
  for (const std::string& bind : window_binds_)
    for (const std::string& name : split_keys(rex::cvar::GetFlagByName(bind)))
      if (uint16_t(rex::ui::ParseVirtualKey(name)) == vk) return true;
  return false;
}

void InputReader::OnKeyDown(rex::ui::KeyEvent& e) {
  static const uint16_t menu_key = VkOf(shortcut().key);
  const uint16_t vk = uint16_t(e.virtual_key());
  if (vk == 0 || vk >= kKeys) return;
  if (vk == menu_key && e.is_alt_pressed()) return;   // Alt+F4 closes the window, it does not open the menu first
  down_[vk].store(true);
  if (!e.prev_state()) {
    kept_[vk] = waiting_.load(std::memory_order_acquire);
    pressed_[vk].store(true);
    news_.store(true, std::memory_order_release);
  }
  // A key that is held on repeats; the window's own keys take each repeat for a press and would switch to and fro for as long
  // as it is held.
  if (vk == menu_key || kept_[vk] || (e.prev_state() && IsWindowKey(vk))) e.set_handled(true);
}

void InputReader::OnKeyUp(rex::ui::KeyEvent& e) {
  const uint16_t vk = uint16_t(e.virtual_key());
  if (vk >= kKeys) return;
  down_[vk].store(false);
  kept_[vk] = false;
}

void InputReader::TapKey(rex::ui::KeyEvent& e, bool let_go) {
  OnKeyDown(e);
  if (let_go) OnKeyUp(e);
}

void InputReader::OnMouseDown(rex::ui::MouseEvent& e) {
  mouse_pressed_.fetch_or(1u << (uint32_t(e.button()) & 31));
  mouse_.fetch_or(1u << (uint32_t(e.button()) & 31));
  AddMouse(e, mouse_button(e), true, 0.0f);
}
void InputReader::OnMouseUp(rex::ui::MouseEvent& e) {
  mouse_.fetch_and(~(1u << (uint32_t(e.button()) & 31)));
  AddMouse(e, mouse_button(e), false, 0.0f);
}
void InputReader::OnMouseMove(rex::ui::MouseEvent& e) { AddMouse(e, -1, false, 0.0f); }
void InputReader::OnMouseWheel(rex::ui::MouseEvent& e) {
  AddMouse(e, -1, false, float(e.scroll_y()) / float(rex::ui::MouseEvent::kScrollPerDetent));
}

void InputReader::AddMouse(const rex::ui::MouseEvent& e, int button, bool down, float wheel) {
  MouseStep step;
  step.x = float(e.x());
  step.y = float(e.y());
  step.button = button;
  step.down = down;
  step.wheel = wheel;
  std::lock_guard<std::mutex> lock(mouse_mutex_);
  mouse_at_.x = step.x;
  mouse_at_.y = step.y;
  if (!mouse_steps_.empty()) {
    MouseStep& last = mouse_steps_.back();
    const bool moves = last.button < 0 && last.wheel == 0.0f && button < 0 && wheel == 0.0f;
    if (moves) {
      last = step;
      return;
    }
    if (mouse_steps_.size() >= 256) mouse_steps_.clear();   // nobody takes them: no menu on the overlay
  }
  mouse_steps_.push_back(step);
}

void InputReader::StartMouse() {
  std::lock_guard<std::mutex> lock(mouse_mutex_);
  mouse_steps_.assign(1, mouse_at_);
}

void InputReader::FeedMouse(ImGuiIO& io, float to_display) {
  std::vector<MouseStep> steps;
  {
    std::lock_guard<std::mutex> lock(mouse_mutex_);
    steps.swap(mouse_steps_);
  }
  for (const MouseStep& step : steps) {
    io.AddMousePosEvent(step.x * to_display, step.y * to_display);
    if (step.button >= 0) io.AddMouseButtonEvent(step.button, step.down);
    if (step.wheel != 0.0f) io.AddMouseWheelEvent(0.0f, step.wheel);
  }
}

void InputReader::OnLostFocus(rex::ui::UISetupEvent&) {
  // No key-up comes for what is let go while another window is in front.
  for (auto& key : down_) key.store(false);
  mouse_.store(0);
  std::lock_guard<std::mutex> lock(mouse_mutex_);
  for (int button : {0, 1}) mouse_steps_.push_back({mouse_at_.x, mouse_at_.y, button, false, 0.0f});
}

bool InputReader::HasNews() const {
  if (news_.load(std::memory_order_acquire)) return true;
  return !script_.empty();   // a scripted run reads at every picture
}

RawInput InputReader::Read(rex::input::InputSystem* input) {
  news_.store(false, std::memory_order_release);
  for (int i = 0; i < kKeys; ++i) held_[i] = pressed_[i].exchange(false) || down_[i].load();

  RawInput in;
  in.mouse_down = mouse_.load() != 0;
  in.key_down = [this](ImGuiKey key) {
    const uint16_t vk = VkOf(key);
    return vk != 0 && vk < kKeys && held_[vk];
  };

  // A mouse button may be a pad button too (keybind_a = LMB). One let go since the last Read counts as well, and so does a
  // click that comes only now, while the pads are read: this reader hears of both before the keyboard driver does.
  const uint32_t mouse_now = mouse_.load();
  const uint32_t mouse_held = mouse_now | mouse_before_ | mouse_pressed_.exchange(0);
  mouse_before_ = mouse_now;

  const uint32_t keyboard_user = uint32_t(rex::cvar::Query<int32_t>("mnk_user_index"));
  for (uint32_t user = 0; input != nullptr && user < 4; ++user) {
    rex::input::X_INPUT_STATE state = {};
    if (input->GetRawState(user, &state) != 0) continue;
    uint16_t buttons = static_cast<uint16_t>(state.gamepad.buttons);
    int x = static_cast<int16_t>(state.gamepad.thumb_lx);
    int y = static_cast<int16_t>(state.gamepad.thumb_ly);
    if (user == keyboard_user && (buttons != 0 || x != 0 || y != 0)) {
      // The keyboard's share of it goes: every button (and stick direction) with one of its keys held, seen before the pads
      // were read or since.
      const auto bound_key_held = [this, mouse_held](const char* cvar) {
        for (const std::string& name : split_keys(rex::cvar::GetFlagByName(cvar))) {
          const uint16_t vk = uint16_t(rex::ui::ParseVirtualKey(name));
          if (const uint32_t button = mouse_bit(vk); button != 0) {
            if (((mouse_held | mouse_pressed_.load()) & button) != 0) return true;
            continue;
          }
          if (vk != 0 && vk < kKeys && (held_[vk] || down_[vk].load() || pressed_[vk].load())) return true;
        }
        return false;
      };
      for (const PadBind& bind : kPadBinds)
        if ((buttons & bind.button) != 0 && bound_key_held(bind.cvar)) buttons &= uint16_t(~bind.button);
      if (x != 0 && bound_key_held(x < 0 ? "keybind_lstick_left" : "keybind_lstick_right")) x = 0;
      if (y != 0 && bound_key_held(y < 0 ? "keybind_lstick_down" : "keybind_lstick_up")) y = 0;
    }
    Pad& pad = in.pads[user];
    pad.connected = true;
    add_buttons(pad, buttons);
    pad.stick_x = float(x) / 32767.0f;
    pad.stick_y = -float(y) / 32767.0f;   // the menu's +y is down
  }

  RunScript(in);
  return in;
}

// ------------------------------------------------------------------------------------------------------------------
// the script
// ------------------------------------------------------------------------------------------------------------------
void InputReader::ParseScript() {
  if (g_script.empty()) return;
  std::string_view all(g_script);
  while (!all.empty()) {
    const size_t space = all.find(' ');
    const std::string_view item = all.substr(0, space);
    all = space == std::string_view::npos ? std::string_view{} : all.substr(space + 1);
    const size_t c1 = item.find(':');
    if (c1 == std::string_view::npos) continue;
    const size_t c2 = item.find(':', c1 + 1);
    const std::string_view what = item.substr(c1 + 1, c2 == std::string_view::npos ? std::string_view::npos : c2 - c1 - 1);
    Step step;
    step.at = std::atof(std::string(item.substr(0, c1)).c_str());
    step.hold = (c2 == std::string_view::npos ? 150.0 : std::atof(std::string(item.substr(c2 + 1)).c_str())) / 1000.0;
    step.name = std::string(what);
    bool known = false;
    if (what.starts_with("Pad.")) {
      std::string_view names = what.substr(4);
      while (!names.empty()) {
        const size_t plus = names.find('+');
        const std::string_view one = names.substr(0, plus);
        names = plus == std::string_view::npos ? std::string_view{} : names.substr(plus + 1);
        for (const auto& [name, button] : kPadNames)
          if (name == one) step.buttons |= button;
      }
      known = step.buttons != 0;
    } else if (what.starts_with("Click.")) {
      const std::string at(what.substr(6));
      const size_t by = at.find('x');
      if (by != std::string::npos) {
        step.mouse = known = true;
        step.x = std::atoi(at.c_str());
        step.y = std::atoi(at.c_str() + by + 1);
      }
    } else {
      step.vk = uint16_t(rex::ui::ParseVirtualKey(what));
      known = step.vk != 0 && step.vk < kKeys;
    }
    if (!known) {
      REXLOG_WARN("menu script: {} has nothing named {}", g_script_variable, what);
      continue;
    }
    script_.push_back(std::move(step));
  }
  REXLOG_WARN("menu script: {} presses from {}", script_.size(), g_script_variable);
}

void InputReader::RunScript(RawInput& in) {
  if (script_.empty()) return;
  const double t =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - rex::input::PadScriptClockStart()).count();
  for (Step& step : script_) {
    if (step.ended || t < step.at) continue;
    if (!step.started) {   // pressed for one read at least, however late that read comes
      step.started = true;
      REXLOG_WARN("menu script: {} at {:.1f} s", step.name, t);
      if (step.mouse) SendMouse(true, step.x, step.y);
    } else if (t >= step.at + step.hold) {
      step.ended = true;
      if (step.mouse) SendMouse(false, step.x, step.y);
      continue;
    }
    if (step.vk != 0) held_[step.vk] = true;
    if (step.mouse) in.mouse_down = true;
    if (step.buttons != 0) {
      in.pads[0].connected = true;
      add_buttons(in.pads[0], step.buttons);
    }
  }
}

// As the window would deliver it, on the thread its events come on.
void InputReader::SendMouse(bool down, int x, int y) {
  rex::ui::Window* const window = window_;
  if (window == nullptr) return;
  window->app_context().CallInUIThread([this, window, down, x, y] {
    rex::ui::MouseEvent e(window, MouseButtonName::kLeft, x, y);
    if (down) {
      OnMouseMove(e);
      OnMouseDown(e);
    } else {
      OnMouseUp(e);
    }
  });
}

}  // namespace pmenu::rexglue
