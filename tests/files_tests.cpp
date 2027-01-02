// Tests for files/: SHA-1, the archive reader and the file chooser. (The chooser's window is never opened: see the README.)
// Usage: pmenu_files_tests <folder>; it works in a new folder inside that one and removes it.
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

#include "made_up_zip.h"
#include "ports_menu_files/file_picker.h"
#include "ports_menu_files/sha1.h"
#include "ports_menu_files/tar_extract.h"

namespace fs = std::filesystem;
using namespace pmenu::files;

static int g_checks = 0, g_fails = 0;
#define CHECK(cond)                                               \
  do {                                                            \
    ++g_checks;                                                   \
    if (!(cond)) {                                                \
      ++g_fails;                                                  \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
    }                                                             \
  } while (0)

static std::string hex(const Sha1::Digest& digest) {
  std::string text;
  for (const uint8_t byte : digest) {
    char two[3];
    std::snprintf(two, sizeof(two), "%02x", byte);
    text += two;
  }
  return text;
}

static std::string sha1(const std::string& text) {
  return hex(Sha1::Of(reinterpret_cast<const uint8_t*>(text.data()), text.size()));
}

// The examples of the standard (FIPS 180), and every length around the end of a block against the same text in pieces.
static void test_sha1() {
  CHECK(sha1("abc") == "a9993e364706816aba3e25717850c26c9cd0d89d");
  CHECK(sha1("") == "da39a3ee5e6b4b0d3255bfef95601890afd80709");
  CHECK(sha1("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") == "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
  CHECK(sha1(std::string(1000000, 'a')) == "34aa973cd4c4daa4f61eeb2bdbad27316534016f");
  for (size_t size = 50; size < 140; ++size) {
    const std::string text(size, 'x');
    Sha1 in_pieces;
    for (size_t i = 0; i < size; i += 7) {
      const std::string piece = text.substr(i, 7);
      in_pieces.Update(reinterpret_cast<const uint8_t*>(piece.data()), piece.size());
    }
    CHECK(hex(in_pieces.Finish()) == sha1(text));
  }
}

static void write(const fs::path& path, const std::string& data) { std::ofstream(path, std::ios::binary) << data; }

static std::string read(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), {});
}

static void test_archives(const fs::path& work) {
  const std::string a(300000, 'a'), b = "second file\n";
  write(work / "good.zip", MakeZip({{"folder/", ""}, {"folder/a.bin", a}, {"b.txt", b}}));
  fs::create_directories(work / "out");
  std::atomic<bool> go_on{false}, cancelled{true};
  uint64_t bytes = 1;
  std::string error;
#ifdef _WIN32
  CHECK(TarAvailable());
  CHECK(TarListBytes(work / "good.zip", bytes, error, go_on) && bytes == a.size() + b.size() && error.empty());
  CHECK(TarExtract(work / "good.zip", work / "out", error, go_on) && error.empty());
  CHECK(read(work / "out" / "folder" / "a.bin") == a && read(work / "out" / "b.txt") == b);
  CHECK(!TarExtract(work / "good.zip", work / "out", error, cancelled) && error == "cancelled");
  error.clear();
  write(work / "bad.zip", std::string(5000, 'z'));
  CHECK(!TarListBytes(work / "bad.zip", bytes, error, go_on) && !error.empty());
  error.clear();
  CHECK(!TarExtract(work / "bad.zip", work / "out", error, go_on) && !error.empty());
  error.clear();
  CHECK(!TarExtract(work / "none.zip", work / "out", error, go_on) && !error.empty());
#else
  CHECK(!TarAvailable());
  CHECK(!TarListBytes(work / "good.zip", bytes, error, go_on) && error == "archives are only opened on Windows");
  error.clear();
  CHECK(!TarExtract(work / "good.zip", work / "out", error, cancelled) && error == "archives are only opened on Windows");
#endif
}

static void test_picker() {
  FilePicker picker;
  fs::path picked;
  std::string error;
  CHECK(!picker.pending() && picker.Poll(picked, error) == PickState::kIdle);
#ifndef _WIN32
  picker.Open(nullptr, false, "A file");  // opens nothing here
  CHECK(!picker.pending() && picker.Poll(picked, error) == PickState::kFailed);
  CHECK(error == "no file dialog on this platform: type the path instead" && picked.empty());
  CHECK(picker.Poll(picked, error) == PickState::kIdle);  // answered once
#endif
}

int main(int argc, char** argv) {
  if (argc != 2) {
    std::printf("usage: pmenu_files_tests <folder>\n");
    return 2;
  }
  const fs::path work = fs::absolute(argv[1]) / "pmenu_files_tests_work";
  fs::remove_all(work);
  fs::create_directories(work);
  test_sha1();
  test_archives(work);
  test_picker();
  fs::remove_all(work);
  std::printf("%d checks, %d failed\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
