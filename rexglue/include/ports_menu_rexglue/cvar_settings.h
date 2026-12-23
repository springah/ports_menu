// Settings that live in the SDK's cvars, or in a port's own variables, and are kept in the port's ini file.
//
// The menu's model starts from the values in force, not from the file's text: the file was read when the game started, and
// the command line or the environment may have had the last word since. The file is only written to, and only for a value the
// player changed in the menu.
#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ports_menu/ports_menu.h"

namespace pmenu::rexglue {

struct HostSetting {
  Setting setting;                                          // section and key as the ini file has them
  std::function<std::string()> now;                         // the value in force, as the model keeps it
  std::function<std::string(const std::string&)> to_file;   // as the file spells it; null = the same
  // Optional: the setting's name to the SDK, for a setting that is kept in a [Section] and may also stand above the first one
  // under that name, from an older version of the game ("wheel_rotation = 900"). The SDK reads those lines after the game has
  // read its sections, so an old one would undo at every start what the menu saves. Whenever the menu writes this setting to
  // its section it takes the old line out, in the same save (IniRemoveTop). Loading writes nothing. Empty = nothing is removed.
  std::string old_top_line = {};
};

std::string Cvar(const char* name);   // its value as text; empty when there is no such cvar

// A setting in one expression: Toggle(Base("mute", "Mute", "No sound at all.", "Audio", "mute"), "false").
Setting Base(const char* id, const char* label, const char* help, const char* section, const char* key);
Setting Toggle(Setting s, const char* fallback, When when = When::Now);
Setting Pick(Setting s, std::vector<Choice> choices, const std::string& fallback, When when = When::Now);
Setting Slide(Setting s, int min, int max, int step, const char* unit, const char* fallback);
// A setting that is a cvar holding the same text as the file. Without an apply of its own a change sets the cvar.
HostSetting OfCvar(Setting s, const char* cvar);
// A toggle the SDK looks at when it finds a device: off works at once, on works at once as long as the device is in use, but
// switched on after it has been off it may need the next start. The row says so for as long as that is so. `works`: it is in
// use now (null = always).
HostSetting DeviceSwitch(Setting s, const char* cvar, std::function<bool()> works);

struct SettingsFile {
  std::filesystem::path path;
  std::string name;       // what messages and the log call it ("game.ini")
  std::string top_note;   // the comment line above settings that are kept before the first [Section]
  // Puts this text in the file in one step; false with the reason in `why`, the old file untouched.
  std::function<bool(const std::filesystem::path&, const std::string& text, std::string* why)> replace;
};

// Loads from the values in force, saves the changed keys to the file, each in its place (ini_edit.h).
std::unique_ptr<Store> MakeStore(std::vector<HostSetting> settings, SettingsFile file);

}  // namespace pmenu::rexglue
