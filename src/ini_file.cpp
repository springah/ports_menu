// IniFile: an ini file edited in place. The line rules (sections, '=' pairs, '#' / ';' comments at the start of a
// line or after whitespace, first line wins, quotes stripped) are the usual ones, so a file written by hand reads the same.
#include "ports_menu/ports_menu.h"

#include <cctype>
#include <cstdio>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <share.h>
#include <windows.h>
#else
#include <cerrno>
#include <sys/stat.h>
#endif

namespace pmenu {
namespace {

size_t bom_length(const std::string& text) { return text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0; }

std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && std::isspace((unsigned char)s[a])) ++a;
  while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
  return s.substr(a, b - a);
}
std::string lower(std::string s) {
  for (auto& c : s) c = (char)std::tolower((unsigned char)c);
  return s;
}
std::vector<std::string> split_lines(const std::string& t) {
  std::vector<std::string> v;
  size_t p = 0;
  while (p <= t.size()) {
    size_t q = t.find('\n', p);
    if (q == std::string::npos) q = t.size();
    std::string l = t.substr(p, q - p);
    if (!l.empty() && l.back() == '\r') l.pop_back();
    v.push_back(l);
    p = q + 1;
  }
  if (!v.empty() && v.back().empty()) v.pop_back();
  return v;
}
size_t comment_start(const std::string& s) {
  for (size_t i = 0; i < s.size(); ++i)
    if ((s[i] == '#' || s[i] == ';') && (i == 0 || std::isspace((unsigned char)s[i - 1]))) return i;
  return std::string::npos;
}
std::string section_of(const std::string& line) {   // "[Display]" -> "display"; anything else -> ""
  std::string s = line;
  size_t c = comment_start(s);
  if (c != std::string::npos) s.resize(c);
  s = trim(s);
  if (s.size() >= 2 && s.front() == '[' && s.back() == ']') return lower(trim(s.substr(1, s.size() - 2)));
  return std::string();
}
bool key_of(const std::string& line, std::string& key, size_t& eq_pos) {
  size_t c = comment_start(line);
  std::string s = c == std::string::npos ? line : line.substr(0, c);
  size_t eq = s.find('=');
  if (eq == std::string::npos) return false;
  key = lower(trim(s.substr(0, eq)));
  eq_pos = eq;
  return !key.empty();
}
// Paths are UTF-8. Windows' narrow file calls take the system's own code page instead, so its wide ones are used. (A path
// that is not UTF-8 at all is taken to be in that code page, as it was before.)
#ifdef _WIN32
std::wstring wide(const std::string& s) {
  UINT page = CP_UTF8;
  int n = MultiByteToWideChar(page, MB_ERR_INVALID_CHARS, s.c_str(), (int)s.size(), nullptr, 0);
  if (n <= 0) n = MultiByteToWideChar(page = CP_ACP, 0, s.c_str(), (int)s.size(), nullptr, 0);
  std::wstring w((size_t)(n > 0 ? n : 0), L'\0');
  if (n > 0) MultiByteToWideChar(page, 0, s.c_str(), (int)s.size(), &w[0], n);
  return w;
}
#endif
FILE* open_file(const std::string& p, bool writing) {
#ifdef _WIN32
  return _wfsopen(wide(p).c_str(), writing ? L"wb" : L"rb", _SH_DENYNO);
#else
  return std::fopen(p.c_str(), writing ? "wb" : "rb");
#endif
}
void remove_file(const std::string& p) {
#ifdef _WIN32
  DeleteFileW(wide(p).c_str());
#else
  std::remove(p.c_str());
#endif
}
bool is_missing(const std::string& p) {   // nothing has this name: neither a file nor anything else
#ifdef _WIN32
  if (GetFileAttributesW(wide(p).c_str()) != INVALID_FILE_ATTRIBUTES) return false;
  const DWORD why = GetLastError();
  return why == ERROR_FILE_NOT_FOUND || why == ERROR_PATH_NOT_FOUND;
#else
  struct stat st;
  return stat(p.c_str(), &st) != 0 && (errno == ENOENT || errno == ENOTDIR);
#endif
}

// The whole of the file, or false.
bool read_file(const std::string& p, std::string& out) {
  out.clear();
  FILE* f = open_file(p, false);
  if (!f) return false;
  char buf[4096];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
  bool ok = std::ferror(f) == 0;
  ok = std::fseek(f, 0, SEEK_END) == 0 && std::ftell(f) == (long)out.size() && ok;
  std::fclose(f);
  return ok;
}
bool write_file_atomic(const std::string& p, const std::string& data) {
  const std::string tmp = p + ".tmp";
  FILE* f = open_file(tmp, true);
  if (!f) return false;
  bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
  ok = (std::fclose(f) == 0) && ok;
#ifdef _WIN32
  ok = ok && MoveFileExW(wide(tmp).c_str(), wide(p).c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
#else
  ok = ok && std::rename(tmp.c_str(), p.c_str()) == 0;
#endif
  if (!ok) remove_file(tmp);
  return ok;
}

}  // namespace

IniFile::IniFile(std::string path, std::string template_text) : path_(std::move(path)), template_(std::move(template_text)) {}

bool IniFile::get(const std::string& text, const std::string& section, const std::string& key, std::string& value) {
  const std::string want_s = lower(section), want_k = lower(key);
  std::string cur;
  for (auto& l : split_lines(text.substr(bom_length(text)))) {
    std::string sec = section_of(l);
    if (!sec.empty()) {
      cur = sec;
      continue;
    }
    std::string k;
    size_t eq = 0;
    if (!key_of(l, k, eq) || cur != want_s || k != want_k) continue;
    size_t c = comment_start(l);
    std::string v = trim(l.substr(eq + 1, c == std::string::npos ? std::string::npos : c - eq - 1));
    if (v.size() >= 2 && ((v.front() == '"' && v.back() == '"') || (v.front() == '\'' && v.back() == '\'')))
      v = v.substr(1, v.size() - 2);
    value = v;
    return true;   // the first line wins
  }
  return false;
}

void IniFile::set(std::string& text, const std::string& section, const std::string& key, const std::string& value) {
  const bool crlf = text.find("\r\n") != std::string::npos;
  const std::string want_s = lower(section), want_k = lower(key);
  const std::string bom = text.substr(0, bom_length(text));
  std::vector<std::string> L = split_lines(text.substr(bom.size()));
  std::string cur;
  long sec_last = -1;
  const bool top = want_s.empty();      // the lines before the first section
  long top_last = -1, first_sec = -1;   // the last key among them; where the first section starts
  bool in_sec = top, done = false;
  for (size_t i = 0; i < L.size() && !done; ++i) {
    std::string sec = section_of(L[i]);
    if (!sec.empty()) {
      if (first_sec < 0) first_sec = (long)i;
      if (top) break;
      cur = sec;
      in_sec = (cur == want_s);
      if (in_sec) sec_last = (long)i;
      continue;
    }
    if (!in_sec) continue;
    if (!trim(L[i]).empty()) sec_last = (long)i;
    std::string k;
    size_t eq = 0;
    if (!key_of(L[i], k, eq)) continue;
    if (top) top_last = (long)i;
    if (k != want_k) continue;
    size_t c = comment_start(L[i]);
    std::string tail = c == std::string::npos ? std::string() : std::string("    ") + L[i].substr(c);
    L[i] = L[i].substr(0, eq + 1) + " " + value + (value.empty() && tail.empty() ? "" : tail);
    while (!L[i].empty() && L[i].back() == ' ') L[i].pop_back();
    done = true;
  }
  if (!done) {
    const std::string line = key + " = " + value;
    if (top && top_last >= 0) {
      L.insert(L.begin() + top_last + 1, line);
    } else if (top && first_sec < 0) {
      L.push_back(line);   // no section at all
    } else if (top) {
      // the first key up here: under the file's opening comment (a comment right on the section belongs to that)
      long at = 0;
      for (long i = 0; i < first_sec && at == 0; ++i)
        if (trim(L[i]).empty()) at = i + 1;
      L.insert(L.begin() + at, {line, std::string()});
    } else if (sec_last >= 0) {
      L.insert(L.begin() + sec_last + 1, line);
    } else {
      if (!L.empty() && !trim(L.back()).empty()) L.push_back("");
      L.push_back("[" + section + "]");
      L.push_back(line);
    }
  }
  std::string out = bom;
  for (auto& l : L) {
    out += l;
    out += crlf ? "\r\n" : "\n";
  }
  text = out;
}

bool IniFile::read(const std::string& section, const std::string& key, std::string& value) {
  std::string text;
  if (!read_file(path_, text)) return false;
  return get(text, section, key, value);
}

bool IniFile::write(const std::vector<Change>& changes, std::string* why) {
  if (changes.empty()) return true;
  std::string text;
  if (!read_file(path_, text)) {
    // A file that is there and cannot be read, now or in full, must not be replaced by one that holds these keys alone.
    if (!is_missing(path_)) {
      if (why) *why = "Could not read " + path_;
      return false;
    }
    text = template_;   // no file yet: start from the game's template (may be empty)
  }
  for (const auto& c : changes) set(text, c.section, c.key, c.value);
  if (!write_file_atomic(path_, text)) {
    if (why) *why = "Could not write " + path_;
    return false;
  }
  return true;
}

}  // namespace pmenu
