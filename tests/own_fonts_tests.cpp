// A host that keeps its own fonts: it asks the library for the text size, and the library's font is not in its program. The
// menu for games on the ReXGlue SDK is such a program too, as long as the game does not call add_fonts.
//
//   pmenu_own_fonts_tests <font_noto_sans.inc> <a program with the font> <programs without it>...
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

#include "imgui.h"
#include "ports_menu/ports_menu.h"

static std::string read_all(const char* path) {
  std::ifstream f(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

// The numbers between the braces, as bytes.
static std::string bytes_of(const std::string& source) {
  std::string out;
  const size_t from = source.find('{');
  if (from == std::string::npos) return out;
  for (const char* p = source.c_str() + from + 1; *p && *p != '}';) {
    if (*p < '0' || *p > '9') {
      ++p;
      continue;
    }
    char* end = nullptr;
    out += (char)std::strtol(p, &end, 10);
    p = end;
  }
  return out;
}

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  int fails = 0;
  const auto check = [&](bool ok, const char* what, const char* where) {
    if (!ok) ++fails;
    std::printf("%s %s: %s\n", ok ? "ok  " : "FAIL", what, where);
  };

  ImFont small, large;   // stand-ins for the host's own
  small.LegacySize = 15.0f;
  large.LegacySize = 22.0f;
  ImFont* const fonts[] = {&small, &large};
  check(pmenu::pick_font(fonts, 2, ImVec2(1280, 720), pmenu::text_size_of("large")) == &large, "the text size", "large");

  const std::string font = bytes_of(read_all(argv[1]));
  check(font.size() > 1000, "the font's bytes", argv[1]);
  for (int i = 2; i < argc; ++i) {
    const std::string program = read_all(argv[i]);
    const bool inside = std::search(program.begin(), program.end(), font.begin(), font.end()) != program.end();
    if (i == 2) check(inside, "the font is in", argv[i]);
    else check(!program.empty() && !inside, "the font is not in", argv[i]);
  }
  return fails ? 1 : 0;
}
