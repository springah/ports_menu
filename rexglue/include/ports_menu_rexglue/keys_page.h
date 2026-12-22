// The keyboard keys of a game on the SDK (its keybind_* and bind_* cvars) as key rows, and the SDK's names for keys.
#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "ports_menu/ports_menu.h"
#include "ports_menu_rexglue/cvar_settings.h"

namespace pmenu::rexglue {

// One row of the page. The cvar's name is its id in the menu, its line above the first section of the ini file and the SDK's
// setting, all three. The texts are the game's: what the key does in it, not which pad button it stands for.
struct KeyRow {
  const char* cvar;
  const char* label;
  const char* scope;   // Setting::key_scope
  const char* help;
};

// The rows as settings; a cvar this build does not have is left out. The keys keep the SDK's own names and format ("Left,
// A"), so the value in force, the file's text and what the row shows are the same words. The default is the one the cvar has
// in this run. `rows` must live as long as the program (a constant table).
std::vector<HostSetting> KeySettings(std::span<const KeyRow> rows);

// The page: the rows in their order, then a button that puts them all back to their defaults.
std::unique_ptr<Page> MakeKeysPage(Menu& menu, std::string title, std::span<const KeyRow> rows);

// The window's key code, 0 when it has none for this key.
uint16_t VkOf(ImGuiKey key);
// The name the keybind_* settings use ("Left", "Control"), empty when they have none: for Hooks::key_name.
std::string KeyName(ImGuiKey key);

}  // namespace pmenu::rexglue
