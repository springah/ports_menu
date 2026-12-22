// Tests for rexglue/src/ini_edit.cpp, the part of ports_menu_rexglue that needs nothing of the SDK.
#include <cstdio>
#include <fstream>
#include <string>

#include "ports_menu_rexglue/ini_edit.h"

using namespace pmenu::rexglue;

static int g_checks = 0, g_fails = 0;
#define CHECK(cond)                                               \
  do {                                                            \
    ++g_checks;                                                   \
    if (!(cond)) {                                                \
      ++g_fails;                                                  \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
    }                                                             \
  } while (0)

static std::string after(std::string text, const char* section, const char* key, const char* value) {
  IniSet(text, section, key, value, "# note");
  return text;
}

static void test_sections() {
  const std::string t = "# head\n[Display]\nsize = 1   # why\nempty =\n\n[Other]\nsize = 2\nsize = 3 ; last counts\n";
  CHECK(IniGet(t, "display", "SIZE") == "1" && IniGet(t, "Other", "size") == "3" && IniGet(t, "Display", "empty") == "");
  CHECK(!IniGet(t, "Display", "none") && !IniGet(t, "", "size"));
  CHECK(after(t, "Display", "size", "10") == "# head\n[Display]\nsize = 10   # why\nempty =\n\n[Other]\nsize = 2\nsize = 3 ; last counts\n");
  CHECK(after(t, "Other", "size", "4").find("size = 2\nsize = 4 ; last counts\n") != std::string::npos);
  CHECK(after(t, "Display", "empty", "x").find("empty = x\n") != std::string::npos);
  CHECK(after(t, "Display", "new", "5").find("empty =\nnew = 5\n\n[Other]") != std::string::npos);
  CHECK(after(t, "Third", "k", "v") == t + "\n[Third]\nk = v\n");
  CHECK(after("", "S", "k", "v") == "[S]\nk = v\n");
  CHECK(after("[S]\na = 1", "S", "k", "v") == "[S]\na = 1\nk = v");   // no end on the last line
}

// Above the first section the SDK takes all that follows the = for the value.
static void test_top_lines() {
  CHECK(after("key_a = J, Space   # confirm\n[S]\n", "", "key_a", "K") == "# confirm\nkey_a = K\n[S]\n");
  CHECK(after("x = 0\nkey_a=J ; c\r\ny = 1\r\n", "", "key_a", "K") == "x = 0\n; c\r\nkey_a=K\r\ny = 1\r\n");
  CHECK(after("key_a =   # none\n", "", "key_a", "K") == "# none\nkey_a =   K\n");
  CHECK(after("key_a =\n", "", "key_a", "K") == "key_a = K\n");
  CHECK(after("key_a = J", "", "key_a", "K") == "key_a = K");
  CHECK(after("key_a = J # c", "", "key_a", "") == "# c\nkey_a = ");
  CHECK(after("[S]\nkey_a = 1\n", "", "key_a", "K") == "# note\nkey_a = K\n\n[S]\nkey_a = 1\n");
  CHECK(after("a = 1\n\n[S]\n", "", "b", "2") == "a = 1\nb = 2\n\n[S]\n");
  CHECK(after("", "", "b", "2") == "# note\nb = 2\n");
}

// Both kinds of line end in one file: a new line takes the one most lines have, and no other line changes.
static void test_mixed_line_ends() {
  const std::string mostly_crlf = "[A]\r\na = 1\n[B]\r\nb = 1\r\n";
  CHECK(after(mostly_crlf, "A", "new", "2") == "[A]\r\na = 1\nnew = 2\r\n[B]\r\nb = 1\r\n");
  CHECK(after(mostly_crlf, "B", "new", "2") == mostly_crlf + "new = 2\r\n");
  const std::string mostly_lf = "[A]\na = 1\r\n[B]\nb = 1\n";
  CHECK(after(mostly_lf, "A", "new", "2") == "[A]\na = 1\r\nnew = 2\n[B]\nb = 1\n");
  CHECK(after(mostly_lf, "A", "a", "2") == "[A]\na = 2\r\n[B]\nb = 1\n");
  CHECK(after(mostly_crlf, "", "k", "v") == "# note\r\nk = v\r\n\r\n" + mostly_crlf);
  CHECK(after("[A]\r\n", "A", "k", "v") == "[A]\r\nk = v\r\n");
}

static void test_read_whole() {
  std::string text = "x";
  bool exists = true;
  CHECK(!ReadWholeFile("no_such_file_pmenu.ini", text, exists) && !exists && text.empty());
  CHECK(!ReadWholeFile(".", text, exists) && exists);   // there, but not to be read as a file
  const char* const path = "pmenu_ini_edit_test.ini";
  const std::string bytes("a = 1\r\n\0b\n", 10);
  {
    std::ofstream o(path, std::ios::binary);
    o << bytes;
  }
  CHECK(ReadWholeFile(path, text, exists) && exists && text == bytes);
  std::remove(path);
}

int main() {
  test_sections();
  test_top_lines();
  test_mixed_line_ends();
  test_read_whole();
  std::printf("%d checks, %d failed\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
