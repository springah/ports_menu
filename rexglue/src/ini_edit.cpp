// One key of an ini file, in the file's text (ini_edit.h). Needs nothing of the SDK.
#include "ports_menu_rexglue/ini_edit.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <fstream>

namespace pmenu::rexglue {
namespace {

bool is_space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }

std::string_view trim(std::string_view s) {
  while (!s.empty() && is_space(s.front())) s.remove_prefix(1);
  while (!s.empty() && is_space(s.back())) s.remove_suffix(1);
  return s;
}

bool same_name(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i)
    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
  return true;
}

constexpr size_t kNone = std::string_view::npos;

// Where things are in the text, by position.
struct Found {
  size_t value_at = kNone;          // the last line that sets the key: its value ...
  size_t value_end = 0;             // ... and where that ends (before spaces and a comment)
  size_t eq = 0;                    // ... and its '='
  size_t last_in_section = kNone;   // the start of the line after the section's last setting, or after its header while it
                                    // has none
  size_t first_header = kNone;      // the start of the first [Section] line
};

// The line end most lines have; a file may hold both kinds.
std::string line_end(std::string_view text) {
  size_t crlf = 0, lf = 0;
  for (size_t at = text.find('\n'); at != kNone; at = text.find('\n', at + 1)) ++(at > 0 && text[at - 1] == '\r' ? crlf : lf);
  return crlf > lf ? "\r\n" : "\n";
}

Found look(std::string_view text, std::string_view section, std::string_view key) {
  Found f;
  bool in_section = section.empty();
  for (size_t at = 0; at < text.size();) {
    size_t next = text.find('\n', at);
    size_t end = next == kNone ? text.size() : next;
    next = next == kNone ? text.size() : next + 1;
    if (end > at && text[end - 1] == '\r') --end;
    const std::string_view line = text.substr(at, end - at);
    const size_t comment = line.find_first_of("#;");
    const std::string_view body = trim(line.substr(0, comment));
    if (body.size() >= 2 && body.front() == '[' && body.back() == ']') {
      if (f.first_header == kNone) f.first_header = at;
      in_section = !section.empty() && same_name(trim(body.substr(1, body.size() - 2)), section);
      if (in_section) f.last_in_section = next;
    } else if (const size_t eq = line.find('='); in_section && !body.empty() && eq < comment && eq != kNone) {
      f.last_in_section = next;
      if (same_name(trim(line.substr(0, eq)), key)) {
        size_t from = eq + 1;
        size_t to = comment == kNone ? line.size() : comment;
        while (from < to && is_space(line[from])) ++from;
        while (to > from && is_space(line[to - 1])) --to;
        f.eq = at + eq;
        f.value_at = at + from;
        f.value_end = at + to;
      }
    }
    at = next;
  }
  return f;
}

}  // namespace

std::mutex& IniFileMutex() {
  static std::mutex mutex;
  return mutex;
}

bool ReadWholeFile(const std::filesystem::path& path, std::string& text, bool& exists) {
  text.clear();
  std::error_code ec;
  exists = std::filesystem::exists(path, ec) || ec;   // what cannot even be asked about counts as there
  if (!exists) return false;
  const auto size = std::filesystem::file_size(path, ec);
  std::ifstream in(path, std::ios::binary);
  if (ec || !in) return false;
  text.resize(size_t(size));
  in.read(text.data(), std::streamsize(size));
  if (size_t(in.gcount()) == size && in.peek() == std::ifstream::traits_type::eof()) return true;
  text.clear();
  return false;
}

std::optional<std::string> IniGet(std::string_view text, std::string_view section, std::string_view key) {
  const Found f = look(text, section, key);
  if (f.value_at == kNone) return std::nullopt;
  return std::string(text.substr(f.value_at, f.value_end - f.value_at));
}

void IniSet(std::string& text, std::string_view section, std::string_view key, std::string_view value, std::string_view top_note) {
  const Found f = look(text, section, key);
  if (f.value_at != kNone && section.empty()) {
    const size_t start = text.rfind('\n', f.eq) + 1;   // (none before it: npos + 1 is 0)
    size_t end = std::min(text.find('\n', f.eq), text.size());
    const std::string eol = end > start && text[end - 1] == '\r' ? "\r\n" : "\n";
    if (eol.size() == 2) --end;
    const std::string comment(trim(std::string_view(text).substr(f.value_end, end - f.value_end)));
    const size_t gap = f.value_at > f.eq + 1 ? f.value_at - f.eq - 1 : 0;   // the spaces before the value stay
    text.replace(f.eq + 1 + gap, end - f.eq - 1 - gap, (gap == 0 && f.value_at == f.value_end ? " " : "") + std::string(value));
    if (!comment.empty()) text.insert(start, comment + eol);
    return;
  }
  if (f.value_at != kNone) {
    if (f.value_at == f.value_end) {   // "key =", perhaps with a comment after it
      const bool comment_after = f.value_at < text.size() && (text[f.value_at] == '#' || text[f.value_at] == ';');
      text.replace(f.eq + 1, f.value_at - f.eq - 1, " " + std::string(value) + (comment_after ? "  " : ""));
    } else {
      text.replace(f.value_at, f.value_end - f.value_at, value);
    }
    return;
  }
  const std::string eol = line_end(text);
  const std::string line = std::string(key) + " = " + std::string(value);
  if (f.last_in_section != kNone) {   // a line of its own after that one, whose own end is left as it is
    const bool ended = f.last_in_section > 0 && text[f.last_in_section - 1] == '\n';
    text.insert(f.last_in_section, ended ? line + eol : eol + line);
    return;
  }
  if (section.empty() && f.first_header != kNone) {
    text.insert(f.first_header, std::string(top_note) + eol + line + eol + eol);
    return;
  }
  if (!text.empty() && text.back() != '\n') text += eol;
  if (section.empty()) {
    text += std::string(top_note) + eol + line + eol;
    return;
  }
  if (!text.empty()) text += eol;
  text += "[" + std::string(section) + "]" + eol + line + eol;
}

int IniRemoveTop(std::string& text, std::string_view key) {
  int removed = 0;
  for (size_t at = 0; at < text.size();) {
    const size_t next = std::min(text.find('\n', at), text.size() - 1) + 1;
    const std::string_view line = trim(std::string_view(text).substr(at, next - at));
    if (!line.empty() && line.front() == '[') break;
    const size_t eq = line.find('=');
    if (eq != kNone && eq < line.find_first_of("#;") && same_name(trim(line.substr(0, eq)), key)) {
      text.erase(at, next - at);
      ++removed;
    } else {
      at = next;
    }
  }
  return removed;
}

}  // namespace pmenu::rexglue
