// One key of a game's ini file read or changed in the file's text, every other byte left as it is.
//
// The line rules are the ones ports on the SDK read their file with, and they are not IniFile's (ports_menu.h): section and
// key names compare without case, a comment starts at the first # or ;, wherever it stands, and the last line that sets a
// key is the one that counts. An empty section name means the lines above the first [Section]: those the SDK reads by itself,
// as settings by name.
#pragma once

#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace pmenu::rexglue {

// Held from reading the file to having replaced it by everything that changes it: the menu's store does, and a game's own
// writers should (a fullscreen key that is remembered at once, a set-up window). They may run on two threads and share the
// temporary file.
std::mutex& IniFileMutex();

// The whole of the file as it is. False when it is not there or was not read in full; `exists` tells which.
bool ReadWholeFile(const std::filesystem::path& path, std::string& text, bool& exists);

// The value the file has for this key; nothing when no line sets it.
std::optional<std::string> IniGet(std::string_view text, std::string_view section, std::string_view key);

// Puts `value` in the key's line: only the value's own characters change, so the spacing, a comment after it and the line's
// end stay. A key the file does not have gets a line after the last setting of its section, in a new section at the end when
// there is none, or (empty section) above the first section, under the comment line `top_note`. `section` and `key` are
// written as given.
// Of a line above the first section the SDK reads the comment as part of the value, so there it moves to a line of its own
// above.
void IniSet(std::string& text, std::string_view section, std::string_view key, std::string_view value,
            std::string_view top_note = "# Changed in the in-game settings (read at startup)");

// Takes out every line above the first section that sets `key`, with a comment on that line; no other line changes, nor does a
// section's line with the same key. The first section is where the SDK stops reading settings by name: the first line that
// starts with a [. (With a byte order mark in front of it the SDK does not see that [ and reads on, and so does this.)
// Returns how many lines went.
int IniRemoveTop(std::string& text, std::string_view key);

}  // namespace pmenu::rexglue
