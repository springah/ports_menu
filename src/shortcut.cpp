// The one shortcut every game uses to open and close the menu. Change it here and every game follows.
#include "ports_menu/ports_menu.h"

namespace pmenu {
namespace {

Shortcut g_shortcut = {
    ImGuiKey_F4,     // key
    ImGuiKey_None,   // legacy_key (set_legacy_key)
    true,            // start_back: Start + Back together
    3.0f,            // start_back_quit_hold: held 3 s = asks whether to quit
    true,            // stick_clicks: L3 + R3 together
};

}  // namespace

const Shortcut& shortcut() { return g_shortcut; }

void set_legacy_key(ImGuiKey key) { g_shortcut.legacy_key = key; }

std::string shortcut_words() {
  std::string pad;
  if (g_shortcut.start_back && g_shortcut.stick_clicks) pad = ", Start+Back or L3+R3";
  else if (g_shortcut.start_back) pad = " or Start+Back";
  else if (g_shortcut.stick_clicks) pad = " or L3+R3";
  return std::string(ImGui::GetKeyName(g_shortcut.key)) + pad;
}

}  // namespace pmenu
