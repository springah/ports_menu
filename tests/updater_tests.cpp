// Tests for the updater (files/src/self_update.cpp), from outside, through its header alone.
//
// Nothing here reaches the real release service or a real program: a small server in this process (local_server.h, on 127.0.0.1)
// stands in for the one, and a folder of made-up files for the other. The made-up program is the first 4 KB of this test
// program with filler behind them, which is all the updater looks at; only two groups start one, a copy of this test program:
// "running", where it updates itself while it runs, and "start_check", where it asks from a kept folder. No window is opened and no
// message box shown.
//
// Usage: pmenu_updater_tests <group> <folder>; it works in a new folder inside that one and removes it.
// (child-install, child-start, child-keep, child-start-check and as-game are for the processes the tests start themselves.)
#include "local_server.h"
#include "made_up_zip.h"
#include "ports_menu_files/self_update.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>

#include <bcrypt.h>
#include <shellapi.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

namespace fs = std::filesystem;
using namespace pmenu::update;

static int g_checks = 0, g_fails = 0;
static std::string g_case;
#define CHECK(cond)                                                                            \
  do {                                                                                         \
    ++g_checks;                                                                                \
    if (!(cond)) {                                                                             \
      ++g_fails;                                                                               \
      std::printf("FAIL %s:%d  [%s] %s\n", __FILE__, __LINE__, g_case.c_str(), #cond);         \
    }                                                                                          \
  } while (0)
#define CHECK_HAS(text, part)                                                                                       \
  do {                                                                                                              \
    ++g_checks;                                                                                                     \
    const std::string has_text = (text);                                                                            \
    if (has_text.find(part) == std::string::npos) {                                                                 \
      ++g_fails;                                                                                                    \
      std::printf("FAIL %s:%d  [%s] not in \"%s\": %s\n", __FILE__, __LINE__, g_case.c_str(), has_text.c_str(), part); \
    }                                                                                                               \
  } while (0)

static const char* const kUrl = "RECOMP_UPDATE_TEST_URL";
static const char* const kSwap = "RECOMP_UPDATE_TEST_SWAP";
static const char* const kNoBoxes = "RECOMP_NO_BOXES";

static void set_env(const char* name, const std::string& value) {
#ifdef _WIN32
  _putenv_s(name, value.c_str());  // for getenv and for the system's own call, and for the processes started from here
#else
  setenv(name, value.c_str(), 1);
#endif
}

static Config config_of(const std::string& version) {
  Config c;
  c.owner = "made-up-owner";
  c.repo = "made_up_game";
  c.product = "made_up_game";
  c.title = "Made-up game";
  c.current_version = version;
  c.asset_prefix = "Made-Up-Game-PC-";
  c.exe_name = "game.exe";
  c.keep = {"game.ini"};
  return c;
}

static const std::string kTag = "v9.9.9";
static const std::string kList = "/repos/made-up-owner/made_up_game/releases";

static std::string file_name(const std::string& tag) { return "Made-Up-Game-PC-" + tag + ".zip"; }
static std::string asset_path(const std::string& tag, const std::string& name) {
  return "/made-up-owner/made_up_game/releases/download/" + tag + "/" + name;
}

// One release as the service lists it, as far as the updater reads it.
static std::string release_json(const std::string& base, const std::string& tag, const std::vector<std::string>& names, bool pre = false,
                                bool draft = false) {
  std::string assets;
  for (const std::string& name : names) {
    assets += (assets.empty() ? "" : ",") + std::string("{\"name\":\"") + name + "\",\"browser_download_url\":\"" + base +
              asset_path(tag, name) + "\"}";
  }
  return "{\"tag_name\":\"" + tag + "\",\"target_commitish\":\"prerelease\",\"name\":\"draft\",\"draft\":" + (draft ? "true" : "false") +
         ",\"prerelease\": " + (pre ? "true" : "false") + ",\"assets\":[" + assets + "],\"body\":\"words\"}";
}

static LocalServer::Answer text(const std::string& body, int status = 200) {
  LocalServer::Answer a;
  a.body = body;
  a.status = status;
  return a;
}

// ---- everywhere: versions and the check

static void versions() {
  const auto cmp = [](const char* a, const char* b) { return CompareVersions(a, b); };
  const char* const in_order[] = {"0.0.9",  "v0.4.2-alpha", "0.4.2",      "v0.4.10",    "1.0.0-rc1", "1.0.0-rc2",
                                  "1.0.0-rc10", "1.0.0",    "v1.2.9",     "1.2.10",     "1.10.0b2",  "1.10.0",  "v2.0.0", "10.0.0"};
  for (size_t i = 0; i < std::size(in_order); ++i) {
    for (size_t j = 0; j < std::size(in_order); ++j) {
      g_case = std::string(in_order[i]) + " and " + in_order[j];
      CHECK(cmp(in_order[i], in_order[j]) == (i < j ? -1 : i > j ? 1 : 0));
    }
  }
  g_case = "the same";
  CHECK(cmp("v1.5.6", "1.5.6") == 0 && cmp("1.5", "1.5.0") == 0 && cmp("v1.3.0rc1", "v1.3.0-rc1") == 0);
}

static Release check(const std::string& version = "1.0.0") { return Check(config_of(version)).get(); }

static void checks() {
  LocalServer server;
  CHECK(server.port() != 0);
  set_env(kUrl, server.url());
  const std::string base = server.url();
  const auto list = [&](const std::string& entries) { server.set(kList, text("[" + entries + "]")); };
  const std::vector<std::string> both = {file_name(kTag), file_name(kTag) + ".sha256"};

  g_case = "a newer release: this system's file among all of them";
  {
    // What a release really holds: a file for each system, each with its checksum, and things with names nearly the same.
    list(release_json(base, kTag,
                      {"Made-Up-Game-Deck-v9.9.9.AppImage", "Made-Up-Game-Deck-v9.9.9.AppImage.sha256", "Made-Up-Game-macOS-v9.9.9.zip",
                       "Made-Up-Game-macOS-v9.9.9.zip.sha256", "Made-Up-Game-PC-v9.9.8.zip", "Made-Up-Game-PC-v9.9.9.zip.sig",
                       file_name(kTag) + ".sha256", file_name(kTag), "Source-Made-Up-Game-PC-v9.9.9.zip"}));
    const Release r = check();
    CHECK(r.status == Release::Status::kNewer && r.tag == kTag);
    CHECK(r.message == "v9.9.9 is available (this is v1.0.0)");
    CHECK(r.page_url == "https://github.com/made-up-owner/made_up_game/releases/tag/v9.9.9");
#ifdef _WIN32
    CHECK(r.zip_url == base + asset_path(kTag, file_name(kTag)) && r.sha_url == r.zip_url + ".sha256");
#else
    CHECK(r.zip_url.empty() && r.sha_url.empty());  // only Windows installs; the player is sent to the page
#endif
    const auto requests = server.requests();
    CHECK(requests.size() == 1);
    CHECK_HAS(requests.back(), "GET /repos/made-up-owner/made_up_game/releases?per_page=20 ");
    CHECK_HAS(requests.back(), "User-Agent: made_up_game/1.0.0\r\n");
    CHECK_HAS(requests.back(), "Accept: application/vnd.github+json\r\n");
    CHECK(requests.back().find("Cookie") == std::string::npos && requests.back().find("Authorization") == std::string::npos);
  }
  g_case = "a file of the right name at another address is not taken";
  {
    std::string json = release_json("http://127.0.0.1:1", kTag, both);
    list(json);
    const Release r = check();
    CHECK(r.status == Release::Status::kNewer && r.zip_url.empty() && r.sha_url.empty());
  }
  g_case = "no checksum, no file";
  {
    list(release_json(base, kTag, {both[0]}));
    Release r = check();
    CHECK(r.status == Release::Status::kNewer && r.sha_url.empty());
    list(release_json(base, kTag, {}));
    r = check();
    CHECK(r.status == Release::Status::kNewer && r.zip_url.empty() && r.sha_url.empty());
  }
  g_case = "up to date";
  {
    list(release_json(base, kTag, both));
    Release r = check("9.9.9");
    CHECK(r.status == Release::Status::kUpToDate && r.message == "You are up to date (v9.9.9; the newest release is v9.9.9)");
    r = check("10.0.0");
    CHECK(r.status == Release::Status::kUpToDate && r.tag == kTag);
  }
  g_case = "the highest version counts, not the first in the list";
  {
    list(release_json(base, "v1.2.9", {}) + "," + release_json(base, "v1.10.0", {}) + "," + release_json(base, "v1.3.0", {}));
    CHECK(check().tag == "v1.10.0");
  }
  g_case = "drafts, pre-releases and tags that are no version";
  {
    list(release_json(base, "v5.0.0", {}, true) + "," + release_json(base, "v6.0.0", {}, false, true) + "," +
         release_json(base, "v7.0.0-rc1", {}) + "," + release_json(base, "v8.0.0rc1", {}) + "," + release_json(base, "nightly.2026", {}) +
         "," + release_json(base, "v9.9", {}) + "," + release_json(base, "v20261231235959.1.1", {}) + "," +
         release_json(base, "v9.9.9/../x", {}) + "," + release_json(base, "v2.0.0", {}));
    const Release r = check();
    CHECK(r.status == Release::Status::kNewer && r.tag == "v2.0.0");
    list(release_json(base, "v5.0.0", {}, true));
    CHECK(check().message == "Could not check for updates: no release is published yet");
    list("");
    CHECK(check().message == "Could not check for updates: no release is published yet");
  }
  g_case = "answers that are no list";
  for (const auto& [status, words] : std::vector<std::pair<int, std::string>>{{404, "this project's releases are not public"},
                                                                             {403, "GitHub refused for now (rate limit); try again later"},
                                                                             {429, "GitHub refused for now (rate limit); try again later"},
                                                                             {500, "the server answered HTTP 500"}}) {
    server.set(kList, text("no", status));
    const Release r = check();
    CHECK(r.status == Release::Status::kError && r.message == "Could not check for updates: " + words);
  }
  g_case = "an answer that is too long";
  {
    server.set(kList, text(std::string(5 * 1024 * 1024, ' ')));
    const Release r = check();
    CHECK(r.status == Release::Status::kError && r.message == "Could not check for updates: the answer is larger than expected");
  }
  g_case = "an answer that breaks off";
  {
    LocalServer::Answer a = text("[" + release_json(base, kTag, both) + "]");
    a.cut_after = a.body.size() / 2;
    server.set(kList, a);
    const Release r = check();
#ifdef _WIN32
    // Windows' HTTP calls take the early end for the end: what came is read, and here it is not enough to install anything.
    CHECK(r.zip_url.empty() || r.sha_url.empty());
#else
    CHECK(r.status == Release::Status::kError);
#endif
  }
  g_case = "a config without a proper repository asks nobody";
  {
    server.clear();
    Config c = config_of("1.0.0");
    c.repo = "a/b";
    CHECK(Check(c).get().message == "Could not check for updates: this build names no repository");
    CHECK(server.requests().empty());
  }
  g_case = "the switches for unattended runs";
  {
    CHECK(HasStandIn() && BoxesOff());
    CHECK(!OpenInBrowser(config_of("1.0.0"), "https://github.com/made-up-owner/made_up_game/releases"));  // never while it is set
    CHECK(!OpenInBrowser(config_of("1.0.0"), "https://example.invalid/"));
    CHECK(!OpenFolder("no such folder of the updater's tests"));
  }
  g_case = "a stand-in that is spelled wrong: an error, and the real service is not asked instead";
  for (const std::string& wrong : {"http://localhost:" + std::to_string(server.port()), std::string("http://127.0.0.1:"),
                                   std::string("http://127.0.0.1:80a"), base + "/", "https://127.0.0.1:" + std::to_string(server.port())}) {
    server.clear();
    set_env(kUrl, wrong);
    const Release r = check();
    CHECK(r.message == "Could not check for updates: RECOMP_UPDATE_TEST_URL is not http://127.0.0.1:<port>");
    CHECK(!HasStandIn() && BoxesOff() && server.requests().empty());
  }
  g_case = "nobody there";
  {
    int port = 0;
    {
      LocalServer gone;
      port = gone.port();
    }
    set_env(kUrl, "http://127.0.0.1:" + std::to_string(port));
    const Release r = check();
    CHECK(r.status == Release::Status::kError);
    CHECK_HAS(r.message, "Could not check for updates: cannot connect to ");
  }
}

// ---- everywhere: the check a program makes by itself at its start

using Found = StartCheck::Found;
using Clock = std::chrono::steady_clock;
static int ms_since(Clock::time_point from) { return int(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - from).count()); }
static void nap(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

// Later than the limit by this much at the most is still at the limit: room for a busy machine. What must not happen is that the caller
// waits for the request itself, whose own limits are 10 to 15 s for each step, or for a server that never ends.
static const int kTolerance = 2000;

// Where this program is; "" when the system does not say.
static fs::path own_path() {
#if defined(_WIN32)
  std::wstring path(32768, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), DWORD(path.size())));
  return path;
#elif defined(__APPLE__)
  std::string path(1024, '\0');
  uint32_t size = static_cast<uint32_t>(path.size());
  if (_NSGetExecutablePath(path.data(), &size) != 0) {  // too short: `size` now says how much it takes
    path.assign(size, '\0');
    if (_NSGetExecutablePath(path.data(), &size) != 0) {
      return {};
    }
  }
  return path.c_str();  // up to its end, not the whole buffer
#else
  std::error_code ec;
  return fs::read_symlink("/proc/self/exe", ec);
#endif
}

// This test program once more, or the copy of it at `program`, as a process of its own. Answers with its exit code; `ms` is how long it
// lived.
static int run_self(const std::string& what, const std::string& how, int& ms, const fs::path& program = own_path()) {
  const auto from = Clock::now();
  int code = -1;
#ifdef _WIN32
  const std::wstring self = program.wstring();
  std::wstring command = L"\"" + self + L"\" " + std::wstring(what.begin(), what.end()) + L" " + std::wstring(how.begin(), how.end());
  STARTUPINFOW startup = {};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process = {};
  if (CreateProcessW(self.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
    DWORD ended = 0;
    if (WaitForSingleObject(process.hProcess, 20000) != WAIT_OBJECT_0) {
      TerminateProcess(process.hProcess, 99);
      WaitForSingleObject(process.hProcess, 5000);
    }
    GetExitCodeProcess(process.hProcess, &ended);
    code = int(ended);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
  }
#else
  const std::string self = program.string();
  if (self.empty()) {
    std::printf("  this program cannot find out where it is itself, and so cannot start itself\n");
    return code;  // no child's: the caller's CHECK fails
  }
  const pid_t child = fork();
  if (child == 0) {
    execl(self.c_str(), self.c_str(), what.c_str(), how.c_str(), static_cast<char*>(nullptr));
    _exit(98);
  }
  int status = 0;
  if (child > 0 && waitpid(child, &status, 0) == child) {
    code = WIFEXITED(status) ? WEXITSTATUS(status) : 97;
  }
#endif
  ms = ms_since(from);
  return code;
}

// What it does: a program that asks at its start and then ends, in the middle of the question or after the limit.
static StartCheck g_kept;  // one that is still there when the program's own objects go
static const int kLeftOut = 10, kAsked = 11;  // what the two below answer with
static int start_child(const std::string& how) {
  StartOptions options;
  if (how == "by-hand") {
    return Check(config_of("1.0.0")).get().status == Release::Status::kNewer ? kAsked : 1;
  }
  if (how == "from-here") {
    std::vector<std::string> lines;
    options.log = [&lines](const std::string& line) { lines.push_back(line); };
    const StartCheck check(config_of("1.0.0"), options);
    if (check.Look() == Found::kNothing) {  // at once, and for good
      const std::string line =
          "update check at start: this program runs from the kept folder \"previous version\", so the check at start is left out";
      const bool right = check.Wait() == Found::kNothing && lines == std::vector<std::string>{line} && check.release().tag.empty() &&
                         check.release().status == Release::Status::kError;
      return right ? kLeftOut : 1;
    }
    return check.Wait() == Found::kNewer && lines.size() == 1 ? kAsked : 1;
  }
  options.limit = std::chrono::milliseconds(how == "wait" ? 700 : 15000);
  g_kept = StartCheck(config_of("1.0.0"), options);
  if (how == "wait" && g_kept.Wait() != Found::kNothing) {
    return 1;
  }
  nap(200);  // the request is surely out
  if (how == "drop") {
    g_kept = {};
  }
  return HoldExit() ? 0 : 1;  // what a program asks before it ends: a check is no reason to wait
}

static void start_check(const fs::path& work) {
  LocalServer server;
  CHECK(server.port() != 0);
  set_env(kUrl, server.url());
  const std::string base = server.url();
  const auto list = [&](const std::string& entries) { return text("[" + entries + "]"); };
  const std::vector<std::string> both = {file_name(kTag), file_name(kTag) + ".sha256"};
  const LocalServer::Answer newer = list(release_json(base, kTag, both));

  std::vector<std::string> lines;
  const auto ask = [&](const std::string& version = "1.0.0", int limit = 3000, const std::string& skip = "") {
    lines.clear();
    StartOptions options;
    options.skip = skip;
    options.limit = std::chrono::milliseconds(limit);
    options.log = [&lines](const std::string& line) { lines.push_back(line); };
    return StartCheck(config_of(version), options);
  };
  const auto said = [&](const std::string& line) {
    const bool so = lines == std::vector<std::string>{"update check at start: " + line};
    if (!so) {
      std::printf("  [%s] %d line(s): %s\n", g_case.c_str(), int(lines.size()), lines.empty() ? "" : lines.front().c_str());
    }
    return so;
  };

  g_case = "a newer release";
  {
    CHECK(StartOptions().limit == std::chrono::seconds(3));
    server.set(kList, newer);
    const auto from = Clock::now();
    const StartCheck check = ask();
    const Found found = check.Wait();
    std::printf("  an answer in time took %d ms\n", ms_since(from));
    const Release r = check.release();
    CHECK(found == Found::kNewer && r.status == Release::Status::kNewer && r.tag == kTag);
    CHECK(r.message == "v9.9.9 is available (this is v1.0.0)" && said(r.message));
#ifdef _WIN32
    CHECK(r.zip_url == base + asset_path(kTag, file_name(kTag)) && r.sha_url == r.zip_url + ".sha256");
#endif
    // Asked again in the same start, by it or by a copy of it: one request and one line.
    const StartCheck copy = check;
    CHECK(check.Look() == Found::kNewer && copy.Look() == Found::kNewer && copy.Wait() == Found::kNewer && copy.release().tag == kTag);
    CHECK(server.requests().size() == 1 && lines.size() == 1);
    CHECK_HAS(server.requests().back(), "GET /repos/made-up-owner/made_up_game/releases?per_page=5 ");
    CHECK_HAS(server.requests().back(), "User-Agent: made_up_game/1.0.0\r\n");
  }
  g_case = "looked at now and then";
  {
    LocalServer::Answer a = newer;
    a.after_ms = 300;
    server.set(kList, a);
    const StartCheck check = ask();
    CHECK(check.Look() == Found::kWaiting && lines.empty());
    int looks = 0;
    while (check.Look() == Found::kWaiting && looks < 1000) {
      ++looks;
      nap(10);
    }
    CHECK(check.Look() == Found::kNewer && looks > 5 && lines.size() == 1);
  }
  g_case = "two threads wait for the same one";
  {
    server.clear();
    LocalServer::Answer a = newer;
    a.after_ms = 200;
    server.set(kList, a);
    const StartCheck check = ask();
    auto other = std::async(std::launch::async, [check] { return check.Wait(); });
    CHECK(check.Wait() == Found::kNewer && other.get() == Found::kNewer && lines.size() == 1 && server.requests().size() == 1);
  }
  g_case = "the release the player skipped, and the next one";
  {
    server.set(kList, newer);
    for (const char* skip : {"v9.9.9", "9.9.9"}) {
      const StartCheck check = ask("1.0.0", 3000, skip);
      CHECK(check.Wait() == Found::kSkipped && said("v9.9.9 is out, and the player skipped it"));
      CHECK(check.release().status == Release::Status::kNewer && check.release().tag == kTag);  // for a page that shows it all the same
    }
    CHECK(ask("1.0.0", 3000, "v9.9.8").Wait() == Found::kNewer && ask("1.0.0", 3000, "nonsense").Wait() == Found::kNewer);
  }
  g_case = "the same, older, pre-releases, nothing, nonsense";
  {
    server.set(kList, newer);
    CHECK(ask("9.9.9").Wait() == Found::kNothing && said("v9.9.9 is the newest release"));
    CHECK(ask("10.0.0").Wait() == Found::kNothing && said("v10.0.0 is newer than the newest release, v9.9.9"));
    server.set(kList, list(release_json(base, kTag, both, true) + "," + release_json(base, "v9.9.10-rc1", both)));
    CHECK(ask().Wait() == Found::kNothing && said("no full release among the five newest"));
    server.set(kList, text("[]"));
    CHECK(ask().Wait() == Found::kNothing && said("no release is published yet"));
    for (const char* nonsense : {"<html>log in to this network</html>", "", "{}"}) {
      server.set(kList, text(nonsense));
      CHECK(ask().Wait() == Found::kNothing && said("the answer makes no sense"));
    }
  }
  g_case = "a release whose files are not there yet";
  {
    for (const std::vector<std::string>& files : {std::vector<std::string>{}, {both[0]}, {both[1]}, {"Made-Up-Game-Deck-v9.9.9.AppImage"}}) {
      server.set(kList, list(release_json(base, kTag, files)));
      const StartCheck check = ask();
#ifdef _WIN32
      CHECK(check.Wait() == Found::kNothing && said("v9.9.9 is out but its files are not there yet"));
      CHECK(check.release().status == Release::Status::kError && check.release().tag.empty());  // no page keeps it
#else
      CHECK(check.Wait() == Found::kNewer && said("v9.9.9 is available (this is v1.0.0)"));  // the player gets it from its page
#endif
    }
    server.set(kList, newer);
    CHECK(ask().Wait() == Found::kNewer);  // and then they are there
  }
  g_case = "answers that are no list";
  for (const auto& [status, words] : std::vector<std::pair<int, std::string>>{{404, "this project's releases are not public"},
                                                                             {403, "GitHub refused for now (rate limit); try again later"},
                                                                             {429, "GitHub refused for now (rate limit); try again later"},
                                                                             {500, "the server answered HTTP 500"}}) {
    server.set(kList, text("no", status));
    const StartCheck check = ask();
    CHECK(check.Wait() == Found::kNothing && said(words) && check.release().status == Release::Status::kError);
  }

  LocalServer::Answer never = newer;
  never.never = true;
  g_case = "a server that takes the request and never answers";
  for (const int limit : {3000, 500}) {
    server.set(kList, never);
    const auto from = Clock::now();
    const StartCheck check = ask("1.0.0", limit);
    const int made = ms_since(from);
    CHECK(check.Wait() == Found::kNothing);
    const int took = ms_since(from);
    std::printf("  limit %d ms: back after %d ms (made in %d ms)\n", limit, took, made);
    CHECK(made < kTolerance && took >= limit && took < limit + kTolerance);
    CHECK(said(limit == 3000 ? "no answer within 3 s" : "no answer within 500 ms"));
    CHECK(check.release().message == "Could not check for updates: no answer within " + std::string(limit == 3000 ? "3 s" : "500 ms"));
    CHECK(HoldExit());
    ReleaseExit();
  }
  g_case = "just in time, and just too late";
  {
    LocalServer::Answer a = newer;
    a.after_ms = 1100;
    server.set(kList, a);
    CHECK(ask("1.0.0", 1100 + kTolerance).Wait() == Found::kNewer);
    a.after_ms = 1700;
    server.set(kList, a);
    const auto from = Clock::now();
    const StartCheck check = ask("1.0.0", 1500);
    CHECK(check.Wait() == Found::kNothing && ms_since(from) < 1500 + kTolerance && said("no answer within 1500 ms"));
    nap(600);  // it comes now, and changes nothing any more
    CHECK(check.Look() == Found::kNothing && check.release().tag.empty() && lines.size() == 1);
    const StartCheck unseen = ask("1.0.0", 1500);
    nap(2200);  // nobody looked until long after it: the limit holds all the same
    CHECK(unseen.Look() == Found::kNothing && said("no answer within 1500 ms"));
  }
  g_case = "a server that trickles";
  for (const bool head : {false, true}) {
    LocalServer trickling;
    set_env(kUrl, trickling.url());
    LocalServer::Answer a = text(std::string(1000000, ' '));
    a.slow = !head;
    a.slow_head = head;
    a.piece = 10;
    trickling.set(kList, a);
    const auto from = Clock::now();
    CHECK(ask("1.0.0", 1000).Wait() == Found::kNothing && ms_since(from) < 1000 + kTolerance && said("no answer within 1 s"));
    if (!head) {  // the request ends by itself. (With a slow head it goes on, on Windows: nothing there limits that.)
      while (trickling.busy() > 0 && ms_since(from) < 20000) {
        nap(10);
      }
      std::printf("  limit 1000 ms, the request itself was gone after %d ms\n", ms_since(from));
      CHECK(trickling.busy() == 0);  // within 20 s; the whole answer would take 5000 s
    }
  }
  g_case = "nobody there";
  {
    int port = 0;
    {
      LocalServer gone;
      port = gone.port();
    }
    set_env(kUrl, "http://127.0.0.1:" + std::to_string(port));
    CHECK(ask("1.0.0", 15000).Wait() == Found::kNothing && lines.size() == 1);  // Windows may take 2 s to say no
    CHECK_HAS(lines.front(), "update check at start: cannot connect to ");
  }
  g_case = "a name that is not found (imitated: no name is looked up, on any system)";
  {
    set_env(kUrl, "http://127.0.0.1:0");
    const auto from = Clock::now();
    CHECK(ask().Wait() == Found::kNothing && lines.size() == 1);
    std::printf("  not found after %d ms: %s\n", ms_since(from), lines.front().c_str());
#ifdef _WIN32
    const std::string whom = "127.0.0.1";
#else
    const std::string whom = "the test server";
#endif
    CHECK(said("cannot reach " + whom + " (offline?)"));
    CHECK(check().message == "Could not check for updates: cannot reach " + whom + " (offline?)");
  }
  set_env(kUrl, base);
  g_case = "one that asks nobody";
  {
    server.clear();
    const StartCheck off;
    CHECK(off.Look() == Found::kNothing && off.Wait() == Found::kNothing && off.release().tag.empty() && server.requests().empty());
  }
  // A copy of this program in a folder of that name: what counts is where the running program lies.
  {
    struct Place {
      const char* folder;
      bool list;
      bool kept;
    };
    const std::vector<Place> places = {
#ifdef __APPLE__
        {"a/previous version", true, false},  // nothing is kept there, and the folder is not looked up
#else
        {"a/previous version", true, true},
#endif
#ifdef _WIN32
        {"b/Previous Version", true, true},  // the same name to Windows
#endif
        {"c/previous version", false, false},
        {"d/game", true, false},
        {"e/previous version/game", true, false},
    };
    for (const Place& place : places) {
      g_case = std::string("started from \"") + place.folder + "\", " + (place.list ? "with" : "without") + " the list";
      const fs::path folder = work / place.folder, program = folder / "game.exe";
      fs::create_directories(folder);
      fs::copy_file(own_path(), program);
      if (place.list) {
        std::ofstream(folder / kPreviousList) << "v 1.0.0 v9.9.9\n";
      }
      server.clear();
      server.set(kList, newer);
      int ms = 0;
      CHECK(run_self("child-start-check", "from-here", ms, program) == (place.kept ? kLeftOut : kAsked));
      CHECK(server.requests().size() == (place.kept ? 0u : 1u));
      if (place.kept) {  // the button asks from there as from anywhere
        CHECK(run_self("child-start-check", "by-hand", ms, program) == kAsked && server.requests().size() == 1);
      }
    }
  }
  g_case = "begun and dropped, again and again";
  for (int round = 0; round < 150; ++round) {
    LocalServer::Answer a = newer;
    a.never = round % 3 == 1;
    a.after_ms = round % 3 == 2 ? round % 20 : 0;
    server.set(kList, a);
    std::string own = "a line of the program's own, which goes with it " + std::to_string(round);
    StartOptions options;
    options.limit = std::chrono::milliseconds(300);
    options.log = [&own](const std::string&) { own.clear(); };  // must not be called once the object is gone
    StartCheck check(config_of("1.0.0"), options);
    if (round % 2) {
      nap(round % 15);
    }
    check = {};
    CHECK(!own.empty());
  }
  g_case = "the program ends in the middle of it";
  server.set(kList, never);
  for (const char* how : {"leave", "drop", "wait"}) {
    int ms = 0;
    CHECK(run_self("child-start-check", how, ms) == 0);
    std::printf("  \"%s\": the program had ended after %d ms\n", how, ms);
    CHECK(ms < 7000);  // with "leave" and "drop" the request would go on for 15 s
  }
}

#ifndef _WIN32

// Nothing is downloaded or exchanged on the other systems, and the code says so.
static void not_here(const fs::path& work) {
  LocalServer server;
  set_env(kUrl, server.url());
  std::ofstream(work / "game.exe") << "program";
  Release r;
  r.tag = kTag;
  r.zip_url = server.url() + asset_path(kTag, file_name(kTag));
  r.sha_url = r.zip_url + ".sha256";
  const InstallResult result = DownloadAndInstall(config_of("1.0.0"), r, work, std::make_shared<Progress>()).get();
  CHECK(!result.ok && result.message == "Updates are not available in this build");
  CHECK(server.requests().empty());
  CHECK(!Relaunch(config_of("1.0.0"), work));
  const Recovery found = FinishInterrupted(config_of("1.0.0"), work);
  CHECK(found.next == Recovery::Next::kGoOn && found.log.empty());
  CHECK(CleanUp(config_of("1.0.0"), work).empty() && !Waiting(work));
  CHECK(HoldExit());
  ReleaseExit();
  CHECK(std::distance(fs::directory_iterator(work), fs::directory_iterator()) == 1);
}

#else

// ---- a made-up program folder

static std::string read(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), {});
}

static void write(const fs::path& path, const std::string& data) {
  fs::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary | std::ios::trunc) << data;
}

static std::string sha256(const std::string& data) {
  unsigned char digest[32] = {};
  BCRYPT_ALG_HANDLE algorithm = nullptr;
  BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
  BCryptHash(algorithm, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(data.data())), ULONG(data.size()), digest, sizeof(digest));
  BCryptCloseAlgorithmProvider(algorithm, 0);
  std::string text;
  for (const unsigned char byte : digest) {
    char two[3];
    std::snprintf(two, sizeof(two), "%02x", byte);
    text += two;
  }
  return text;
}

using Folder = std::map<std::string, std::string>;  // name (forward slashes, UTF-8) and content

// The files of the bundle, in its order; a replaced one takes two steps, a new one one, and the program comes last whatever the order.
static const std::vector<std::string> kFiles = {"RUN.txt", "docs/notes.txt", "game.exe", "part_a.dll", "part_b.dll", "part_new.dll"};
static const int kSteps = 11;  // 1, 2 RUN.txt; 3, 4 notes.txt; 5, 6 part_a; 7, 8 part_b; 9 part_new; 10 the old program aside, 11 the new one in

static std::string content(const std::string& name, const std::string& version) {
  std::string line = name + " of version " + version + "\n", all;
  for (int i = 0; i < 200; ++i) {
    all += line;
  }
  if (name == "game.exe") {
    static const std::string head = read(own_path()).substr(0, 4096);
    all = head + all + std::string(1300000, version.back());
  }
  return all;
}

static Folder version_files(const std::string& version) {
  Folder files;
  for (const std::string& name : kFiles) {
    if (version != "old" || name != "part_new.dll") {
      files[name] = content(name, version);
    }
  }
  return files;
}

static std::string bundle(const std::map<std::string, std::string>& more = {}) {
  const std::string root = "Made-Up-Game-PC-" + kTag + "/";
  std::vector<std::pair<std::string, std::string>> files = {{root + "assets/", ""}, {root + "game.ini", "# the bundle's own\n"}};
  for (const std::string& name : kFiles) {
    files.push_back({root + name, content(name, "new")});
  }
  for (const auto& [name, data] : more) {
    files.push_back({root + name, data});
  }
  return MakeZip(files);
}

static Folder look(const fs::path& folder) {
  Folder found;
  for (const auto& entry : fs::recursive_directory_iterator(folder)) {
    if (entry.is_regular_file()) {
      const auto name = fs::relative(entry.path(), folder).generic_u8string();
      found[std::string(name.begin(), name.end())] = read(entry.path());
    }
  }
  return found;
}

static bool has(const Folder& folder, const std::string& name, const std::string& data) {
  const auto it = folder.find(name);
  return it != folder.end() && it->second == data;
}

// The updater's own names: the work folder, the lists, the lock, and old or new files beside their places.
static std::vector<std::string> left_over(const Folder& folder) {
  std::vector<std::string> found;
  for (const auto& [name, data] : folder) {
    const std::string end = name.size() > 4 ? name.substr(name.size() - 4) : name;
    if (end == ".old" || end == ".new" || name.rfind("_update_", 0) == 0) {
      found.push_back(name);
    }
  }
  return found;
}

static const Folder& players_files() {
  static const Folder files = {{"game.ini", "# the player's own\nvolume = 3\n"}, {"saves/slot.bin", "a saved game"}, {"my notes.txt", "mine"}};
  return files;
}

// All of one version, the player's files as they were, nothing else.
static bool whole(const fs::path& folder, const std::string& version) {
  Folder wanted = version_files(version);
  wanted.insert(players_files().begin(), players_files().end());
  const Folder found = look(folder);
  if (found == wanted) {
    return true;
  }
  for (const auto& [name, data] : found) {
    if (!has(wanted, name, data)) {
      std::printf("  [%s] not as in the %s version: %s\n", g_case.c_str(), version.c_str(), name.c_str());
    }
  }
  for (const auto& [name, data] : wanted) {
    if (!found.count(name)) {
      std::printf("  [%s] missing for the %s version: %s\n", g_case.c_str(), version.c_str(), name.c_str());
    }
  }
  return false;
}

// Every old file is still there whole, in its place or beside it.
static bool old_files_are_there(const fs::path& folder) {
  const Folder found = look(folder);
  for (const auto& [name, data] : version_files("old")) {
    if (!has(found, name, data) && !has(found, name + ".old", data)) {
      std::printf("  [%s] the old %s is nowhere\n", g_case.c_str(), name.c_str());
      return false;
    }
  }
  return true;
}

// The made-up install and the release that waits for it on the stand-in.
struct Install {
  fs::path dir;
  LocalServer& server;
  Config config = config_of("1.0.0");
  bool keeps = false;  // the started program asks for Config::keep_previous

  Install(const fs::path& work, LocalServer& s, const std::string& name) : dir(work / "game"), server(s) {
    g_case = name;
    std::printf("-- %s\n", name.c_str());
    std::fflush(stdout);
    fresh();
  }

  void fresh() {
    set_env(kSwap, "");
    if (fs::exists(dir)) {
      for (const auto& entry : fs::recursive_directory_iterator(dir)) {
        fs::permissions(entry.path(), fs::perms::owner_write, fs::perm_options::add);
      }
      fs::remove_all(dir);
    }
    put("old");
    for (const auto& [name, data] : players_files()) {
      write(dir / name, data);
    }
    release(bundle());
  }

  void put(const std::string& version) {
    for (const auto& [name, data] : version_files(version)) {
      write(dir / name, data);
    }
  }

  void release(const std::string& zip) { release(text(zip), text(sha256(zip) + "  bundle.zip\n")); }
  void release(const LocalServer::Answer& zip, const LocalServer::Answer& sha) {
    server.clear();
    server.set(kList, text("[" + release_json(server.url(), kTag, {file_name(kTag), file_name(kTag) + ".sha256"}) + "]"));
    server.set(asset_path(kTag, file_name(kTag)), zip);
    server.set(asset_path(kTag, file_name(kTag) + ".sha256"), sha);
  }

  std::future<InstallResult> begin(const std::string& swap = "", std::shared_ptr<Progress> progress = std::make_shared<Progress>()) {
    set_env(kSwap, swap);
    return DownloadAndInstall(config, Check(config).get(), dir, std::move(progress));
  }
  InstallResult install(const std::string& swap = "") { return begin(swap).get(); }

  // The next start of the program, as it calls the updater: of the version that is in the program's place.
  Recovery start(const std::string& version) {
    set_env(kSwap, "");
    Config c = config_of(version);
    c.keep_previous = keeps;
    const Recovery found = FinishInterrupted(c, dir);
    if (found.next == Recovery::Next::kGoOn) {
      CHECK(CleanUp(c, dir).empty());
    }
    return found;
  }

  // A process of its own, this test program, that works on the folder. Answers with its exit code.
  PROCESS_INFORMATION spawn(const std::string& what, const std::string& swap) {
    set_env(kSwap, swap);
    std::wstring command = L"\"" + own_path().wstring() + L"\" " + std::wstring(what.begin(), what.end()) + L" \"" + dir.wstring() + L"\"";
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};
    CHECK(CreateProcessW(own_path().c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process));
    set_env(kSwap, "");
    return process;
  }
  DWORD ended(const PROCESS_INFORMATION& process) {
    DWORD code = 0;
    if (WaitForSingleObject(process.hProcess, 60000) != WAIT_OBJECT_0) {
      TerminateProcess(process.hProcess, 99);
      WaitForSingleObject(process.hProcess, 5000);
    }
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return code;
  }
  // An update whose process dies inside the exchange after `steps` steps.
  void die_at(int steps, const std::string& more = "") {
    CHECK(ended(spawn("child-install", more + "die:" + std::to_string(steps))) == 77);
    CHECK(fs::exists(dir / "_update_swap.txt"));
  }
};

// Another program that has a file open, and lets others read it but not rename or remove it (or nothing at all).
struct Held {
  HANDLE h;
  explicit Held(const fs::path& path, DWORD share = FILE_SHARE_READ)
      : h(CreateFileW(path.c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, 0, nullptr)) {
    CHECK(h != INVALID_HANDLE_VALUE);
  }
  void let_go() {
    if (h != INVALID_HANDLE_VALUE) {
      CloseHandle(h);
    }
    h = INVALID_HANDLE_VALUE;
  }
  ~Held() { let_go(); }
};

static bool wait_for(const std::function<bool()>& what, int seconds = 20) {
  for (int i = 0; i < seconds * 50; ++i) {
    if (what()) {
      return true;
    }
    Sleep(20);
  }
  return false;
}

// ---- the download: whatever goes wrong with it, nothing in the folder changes

static void download(const fs::path& work) {
  LocalServer server;
  set_env(kUrl, server.url());
  const std::string zip = bundle();
  const LocalServer::Answer good_sha = text(sha256(zip));
  const auto refused = [&](Install& it, const std::string& words) {
    const InstallResult r = it.install();
    CHECK(!r.ok);
    CHECK_HAS(r.message, words.c_str());
    CHECK(whole(it.dir, "old"));
    CHECK(!Waiting(it.dir));
  };
  {
    Install it(work, server, "the whole download");
    const auto progress = std::make_shared<Progress>();
    const InstallResult r = it.begin("", progress).get();
    CHECK(r.ok && r.message == "Updated to v9.9.9. Restart to use it.");
    CHECK(progress->total == zip.size() && progress->done == zip.size());
    CHECK(server.asked_for(".zip.sha256") == 1 && server.asked_for(".zip ") == 1);
  }
  {
    Install it(work, server, "no such file (404)");
    it.release(text("", 404), good_sha);
    refused(it, "The download failed: HTTP 404");
  }
  {
    Install it(work, server, "a server that is in trouble (500)");
    it.release(text("sorry", 500), good_sha);
    refused(it, "The download failed: HTTP 500");
  }
  {
    Install it(work, server, "no such checksum (404): the file itself is not asked for");
    it.release(text(zip), text("", 404));
    refused(it, "The checksum could not be downloaded: HTTP 404");
    CHECK(server.asked_for(".zip ") == 0);
  }
  {
    Install it(work, server, "a checksum that is none");
    it.release(text(zip), text("<html>not found</html>"));
    refused(it, "The release's checksum file is not a SHA-256");
    it.release(text(zip), text(sha256(zip).substr(0, 63)));
    refused(it, "The release's checksum file is not a SHA-256");
    CHECK(server.asked_for(".zip ") == 0);
  }
  {
    Install it(work, server, "the wrong checksum");
    it.release(text(zip), text(std::string(64, '0')));
    refused(it, "The download does not match its checksum; nothing was changed");
  }
  {
    Install it(work, server, "cut short, and the length was told");
    LocalServer::Answer a = text(zip);
    a.cut_after = zip.size() / 2;
    it.release(a, good_sha);
    // Not "the download broke off": Windows' HTTP calls take the early end for the end. The checksum is what stops it.
    refused(it, "The download does not match its checksum; nothing was changed");
  }
  {
    Install it(work, server, "cut short, and nobody can tell but by the checksum");
    LocalServer::Answer a = text(zip);
    a.cut_after = zip.size() / 2;
    a.say_length = false;
    it.release(a, good_sha);
    refused(it, "The download does not match its checksum; nothing was changed");
  }
  {
    Install it(work, server, "cancelled half-way");
    LocalServer::Answer a = text(zip);
    a.slow = true;
    it.release(a, good_sha);
    const auto progress = std::make_shared<Progress>();
    auto result = it.begin("", progress);
    CHECK(wait_for([&] { return progress->done > 0; }));
    CHECK(fs::exists(it.dir / "_update_tmp" / "bundle.zip"));
    progress->cancel = true;
    const InstallResult r = result.get();
    CHECK(!r.ok && r.message == "Cancelled; nothing was changed");
    CHECK(progress->done < zip.size());
    CHECK(whole(it.dir, "old"));
  }
  {
    Install it(work, server, "cancelled before it begins");
    const auto progress = std::make_shared<Progress>();
    progress->cancel = true;
    const InstallResult r = it.begin("", progress).get();
    CHECK(!r.ok && r.message == "Cancelled; nothing was changed");
    CHECK(whole(it.dir, "old"));
  }
  {
    Install it(work, server, "the right checksum of something that is no zip");
    it.release(std::string(100000, 'x'));
    refused(it, "Update failed: the download could not be unpacked");
  }
  {
    Install it(work, server, "an address that is not this project's releases");
    Release r = Check(it.config).get();
    r.zip_url = server.url() + "/somebody/else/releases/download/v9.9.9/" + file_name(kTag);
    server.clear();
    const InstallResult result = DownloadAndInstall(it.config, r, it.dir, nullptr).get();
    CHECK(!result.ok);
    CHECK_HAS(result.message, "This release has no download with a checksum for this build");
    CHECK(server.requests().empty() && whole(it.dir, "old"));
  }
  {
    Install it(work, server, "a bundle without the program, and one whose program is none");
    it.release(MakeZip({{"x/part_a.dll", "new"}}));
    refused(it, "The download holds no game.exe; nothing was changed");
    it.release(MakeZip({{"x/game.exe", "MZ but far too short"}}));
    refused(it, "The download holds no game.exe; nothing was changed");
    it.release(MakeZip({{"x/game.exe", std::string(1300000, 'x')}}));
    refused(it, "The download holds no game.exe; nothing was changed");
  }
  for (const char* name : {"PART_A.dll", "_update_swap.txt", "part_a.dll.old", "part_z.dll.new"}) {
    Install it(work, server, std::string("a bundle with a name that cannot be used: ") + name);
    it.release(bundle({{name, "new"}}));
    refused(it, "; nothing was changed");
  }
  {
    Install it(work, server, "a bundle with a name that leads out of the folder");
    it.release(bundle({{"../../out_of_it.dll", "new"}}));
    const InstallResult r = it.install();
    CHECK(!r.ok && whole(it.dir, "old") && !fs::exists(work / "out_of_it.dll"));
  }
  {
    Install it(work, server, "an unpacked file that is taken away at once");
    const InstallResult r = it.install("lose:5");  // folders do not count
    CHECK(!r.ok);
    CHECK_HAS(r.message, "The download did not unpack whole (Made-Up-Game-PC-v9.9.9/part_a.dll is missing or damaged;");
    CHECK(whole(it.dir, "old"));
  }
}

// ---- the exchange of the files

static void exchange(const fs::path& work) {
  LocalServer server;
  set_env(kUrl, server.url());
  for (const char* how : {"", "nolink", "copy", "stuck:4"}) {
    Install it(work, server, std::string("an update as it should be, ") + (*how ? how : "the usual way"));
    const InstallResult r = it.install(how);
    CHECK(r.ok && r.message == "Updated to v9.9.9. Restart to use it.");
    // All new; the old files beside them, and the two lists, until the next start.
    Folder found = look(it.dir);
    for (const auto& [name, data] : version_files("new")) {
      CHECK(has(found, name, data));
    }
    CHECK(old_files_are_there(it.dir));
    for (const auto& [name, data] : players_files()) {
      CHECK(has(found, name, data));
    }
    CHECK(left_over(found) == std::vector<std::string>({"RUN.txt.old", "_update_old.txt", "_update_swap.txt", "docs/notes.txt.old",
                                                        "game.exe.old", "part_a.dll.old", "part_b.dll.old"}));
    CHECK(found["_update_old.txt"] == "RUN.txt.old\ndocs/notes.txt.old\npart_a.dll.old\npart_b.dll.old\ngame.exe.old\n");
    CHECK_HAS(found["_update_swap.txt"], "v 1.0.0 v9.9.9\nr RUN.txt\nh ");
    CHECK_HAS(found["_update_swap.txt"], "\nn part_new.dll\n");
    CHECK(found["_update_swap.txt"].substr(found["_update_swap.txt"].size() - 5) == "\nend\n");
    CHECK(Waiting(it.dir));
    // A second update has to wait for that start.
    const InstallResult again = it.install();
    CHECK(!again.ok && again.message == "The last update is waiting for the game to be started again; do that first. Nothing was changed");
    CHECK(look(it.dir) == found);
    const Recovery next = it.start("9.9.9");
    CHECK(next.next == Recovery::Next::kGoOn && next.log == "the update to v9.9.9 is whole: 4 program file(s) checked, finished");
    CHECK(whole(it.dir, "new") && !Waiting(it.dir));
    CHECK(it.start("9.9.9").log.empty());  // and that was all
    CHECK(whole(it.dir, "new"));
  }
  {
    Install it(work, server, "without an ini of the player's the bundle's own comes in");
    fs::remove(it.dir / "game.ini");
    CHECK(it.install().ok);
    CHECK(read(it.dir / "game.ini") == "# the bundle's own\n");
    write(it.dir / "game.ini", players_files().at("game.ini"));
    CHECK(it.start("9.9.9").next == Recovery::Next::kGoOn && whole(it.dir, "new"));
  }
  {
    Install it(work, server, "write-protected files");
    for (const char* name : {"RUN.txt", "part_a.dll", "game.exe"}) {
      SetFileAttributesW((it.dir / name).c_str(), FILE_ATTRIBUTE_READONLY);
    }
    CHECK(it.install("onestep").ok);
    CHECK(it.start("9.9.9").next == Recovery::Next::kGoOn && whole(it.dir, "new"));
  }
  {
    Install it(work, server, "a folder with letters of other languages");
    it.dir = work / fs::path(L"game \u65e5\u672c \u0416");
    it.fresh();
    CHECK(it.install().ok);
    CHECK(it.start("9.9.9").next == Recovery::Next::kGoOn && whole(it.dir, "new"));
    fs::remove_all(it.dir);
  }

  // A step that fails: everything goes back, in the same call.
  const struct {
    const char* held;
    const char* words;
  } locked[] = {{"RUN.txt", "RUN.txt could not be "}, {"part_b.dll", "part_b.dll could not be "}, {"game.exe", "game.exe could not be "}};
  for (const auto& [name, words] : locked) {
    Install it(work, server, std::string("held by another program: ") + name);
    SetFileAttributesW((it.dir / "part_a.dll").c_str(), FILE_ATTRIBUTE_READONLY);
    Held other(it.dir / name);
    const InstallResult r = it.install();
    CHECK(!r.ok);
    CHECK_HAS(r.message, words);
    CHECK_HAS(r.message, "(is another program using it?); the old files are back, nothing was changed");
    CHECK(whole(it.dir, "old") && !Waiting(it.dir));
    CHECK((GetFileAttributesW((it.dir / "part_a.dll").c_str()) & FILE_ATTRIBUTE_READONLY) != 0);  // protected again
    other.let_go();
    CHECK(it.install().ok);  // and then it works
    CHECK(it.start("9.9.9").next == Recovery::Next::kGoOn && whole(it.dir, "new"));
  }
  for (int n = 1; n <= 6; ++n) {
    Install it(work, server, "file " + std::to_string(n) + " of 6 cannot be put in place");
    const InstallResult r = it.install("onestep,stuck:" + std::to_string(n));
    CHECK(!r.ok);
    CHECK_HAS(r.message, " could not be put in place (");
    CHECK_HAS(r.message, "the old files are back, nothing was changed");
    CHECK(whole(it.dir, "old") && !Waiting(it.dir));
  }
  for (const auto& [wish, name] : {std::pair("gone", "game.exe"), std::pair("harm", "game.exe"), std::pair("harmdll", "part_new.dll")}) {
    Install it(work, server, std::string("a new file taken away or changed right after: ") + wish);
    const InstallResult r = it.install(wish);
    CHECK(!r.ok);
    CHECK_HAS(r.message, (std::string(name) + " was gone or changed right after it had been put in place").c_str());
    CHECK_HAS(r.message, "the old files are back, nothing was changed");
    CHECK(whole(it.dir, "old") && !Waiting(it.dir));
  }
  {
    Install it(work, server, "the case that is NOT put back: an old file is gone as well");
    const InstallResult r = it.install("gone,lostold");
    CHECK(!r.ok);
    CHECK_HAS(r.message, "not every old file could be put back; start the game again, it tries once more or says what to do");
    CHECK(Waiting(it.dir));  // the caller must not go on into the game
    CHECK(read(it.dir / "game.exe") == content("game.exe", "old"));
    const Folder before = look(it.dir);
    const Recovery next = it.start("1.0.0");
    CHECK(next.next == Recovery::Next::kStop);
    CHECK_HAS(next.player, "Unpack the game's download (the zip) over this folder and let it replace every file except game.ini");
    CHECK(look(it.dir) == before);  // nothing is touched
    it.put("new");  // what the player is told to do
    CHECK(it.start("9.9.9").next == Recovery::Next::kGoOn && whole(it.dir, "new"));
  }
  {
    Install it(work, server, "the new program is gone when it is to be started: the old version comes back");
    CHECK(it.install("late").ok);
    CHECK(!fs::exists(it.dir / "game.exe"));
    std::string words;
    CHECK(!Relaunch(it.config, it.dir, {}, &words));
    CHECK_HAS(words, "The version from before the update is back in its place.");
    CHECK(whole(it.dir, "old") && !Waiting(it.dir));
  }

  // The exchange and the program's end shut each other out; two installs as well.
  {
    Install it(work, server, "asked to end during the exchange");
    auto result = it.begin("hold:2500");
    CHECK(wait_for([&] { return fs::exists(it.dir / "_update_swap.txt"); }));
    CHECK(!HoldExit());
    const InstallResult second = DownloadAndInstall(it.config, Check(it.config).get(), it.dir, nullptr).get();
    CHECK(!second.ok && second.message == "Another copy of the game is installing an update; nothing was changed");
    CHECK(!HoldExit());
    CHECK(result.get().ok);
    CHECK(HoldExit());
    CHECK(it.start("9.9.9").next == Recovery::Next::kGoOn && whole(it.dir, "new"));
    it.fresh();
    const InstallResult closing = it.install();
    CHECK(!closing.ok && closing.message == "The program is closing; nothing was changed");
    CHECK(whole(it.dir, "old"));
    ReleaseExit();
    CHECK(it.install().ok);
  }
  {
    Install it(work, server, "a start of the program during the exchange waits, and is told to start again");
    auto result = it.begin("hold:2500");
    CHECK(wait_for([&] { return fs::exists(it.dir / "_update_swap.txt"); }));
    const Recovery meanwhile = FinishInterrupted(config_of("1.0.0"), it.dir);
    CHECK(meanwhile.next == Recovery::Next::kRestart);
    CHECK(result.get().ok);
    CHECK(it.start("9.9.9").next == Recovery::Next::kGoOn && whole(it.dir, "new"));
  }
  {
    Install it(work, server, "the message boxes' way, none of them shown");
    set_env(kNoBoxes, "1");
    CHECK(!RunPrompt(it.config, it.dir));  // the question is answered with No
    CHECK(server.asked_for(".zip") == 0 && whole(it.dir, "old"));
    set_env(kNoBoxes, "yes");
    it.release(text(bundle()), text(std::string(64, '0')));
    CHECK(!RunPrompt(it.config, it.dir));
    CHECK(server.asked_for(".zip ") == 1 && whole(it.dir, "old"));
    it.release(bundle());
    set_env(kSwap, "late");  // so that there is nothing to start at its end
    CHECK(!RunPrompt(it.config, it.dir));
    CHECK(whole(it.dir, "old"));
    set_env(kNoBoxes, "1");
  }
}

// ---- an exchange that was cut off, and the start after it

static void cut_short(const fs::path& work) {
  LocalServer server;
  set_env(kUrl, server.url());
  for (const std::string& how : {std::string(), std::string("nolink,")}) {
    for (int n = 1; n <= kSteps; ++n) {
      Install it(work, server, how + "the process dies after step " + std::to_string(n));
      it.die_at(n, how);
      CHECK(old_files_are_there(it.dir) && Waiting(it.dir));
      const bool no_program = !how.empty() && n == kSteps - 1;  // without second names: for a moment there is none
      CHECK(fs::exists(it.dir / "game.exe") == !no_program);
      if (no_program) {
        fs::rename(it.dir / "game.exe.old", it.dir / "game.exe");  // by hand: nothing can do it for the player
      }
      const Recovery next = it.start(n == kSteps ? "9.9.9" : "1.0.0");
      CHECK(next.next == Recovery::Next::kGoOn);
      CHECK_HAS(next.log, n == kSteps ? "the update to v9.9.9 is whole" : "this is the version from before it");
      CHECK(whole(it.dir, n == kSteps ? "new" : "old"));
    }
  }
  {
    Install it(work, server, "the repair dies too");
    it.die_at(9);
    CHECK(it.ended(it.spawn("child-start", "back:3")) == 78);  // the two texts and part_a.dll
    CHECK(old_files_are_there(it.dir) && Waiting(it.dir));
    CHECK(it.start("1.0.0").next == Recovery::Next::kGoOn && whole(it.dir, "old"));
  }
  {
    Install it(work, server, "a file is held when it is to be put back");
    it.die_at(8);
    const Folder before = look(it.dir);
    Held other(it.dir / "part_a.dll.old", 0);
    const Recovery next = it.start("1.0.0");
    CHECK(next.next == Recovery::Next::kStop);
    CHECK_HAS(next.log, "part_a.dll.old is held by another program; nothing was removed, the next start tries again");
    CHECK_HAS(next.player, "Close other programs, wait a moment and start the game again");
    other.let_go();
    CHECK(look(it.dir) == before);
    CHECK(it.start("1.0.0").next == Recovery::Next::kGoOn && whole(it.dir, "old"));
  }
  for (const auto& [name, refuse] : {std::pair("part_a.dll", ""), std::pair("game.exe", ""), std::pair("part_a.dll", "refuse")}) {
    Install it(work, server, std::string("a new file did not reach the disk whole: ") + name + " " + refuse);
    it.die_at(kSteps);
    write(it.dir / name, read(it.dir / name) + "damage");
    set_env(kSwap, refuse);
    const Recovery next = FinishInterrupted(config_of("9.9.9"), it.dir);
    CHECK(next.next == Recovery::Next::kStop);  // this process is the new program: the old one has to be started
    CHECK_HAS(next.log, (std::string("did not reach the disk whole (") + name + "): undone").c_str());
    CHECK_HAS(next.player, "The version from before it is back: start the game again.");
    CHECK(it.start("1.0.0").next == Recovery::Next::kGoOn && whole(it.dir, "old"));
  }
  {
    Install it(work, server, "the case that CANNOT be put right: neither the old nor the new file is whole");
    it.die_at(8);
    fs::remove(it.dir / "part_a.dll.old");
    write(it.dir / "part_a.dll", "torn");
    const Folder before = look(it.dir);
    const Recovery next = it.start("1.0.0");
    CHECK(next.next == Recovery::Next::kStop);
    CHECK_HAS(next.log, "part_a.dll is there neither whole and new nor whole and old");
    CHECK(look(it.dir) == before);
    it.put("new");  // what the player is told to do
    CHECK(it.start("9.9.9").next == Recovery::Next::kGoOn && whole(it.dir, "new"));
  }
  {
    Install it(work, server, "the list is torn, and a file has moved");
    it.die_at(8);
    const std::string list = read(it.dir / "_update_swap.txt");
    write(it.dir / "_update_swap.txt", list.substr(0, list.size() - 30));
    const Folder before = look(it.dir);
    CHECK(it.start("1.0.0").next == Recovery::Next::kStop);
    CHECK(look(it.dir) == before);
  }
  {
    Install it(work, server, "the list is torn, and no file has moved");
    write(it.dir / "_update_swap.txt", "v 1.0.0 v9.9.9\nr RUN.txt\n");
    const Recovery next = it.start("1.0.0");
    CHECK(next.next == Recovery::Next::kGoOn && next.log == "an update was cut short before it had moved a file: nothing to do");
    CHECK(whole(it.dir, "old"));
  }
  {
    Install it(work, server, "a third version put over it by hand, all of it or its program alone");
    it.die_at(3);
    it.put("third");
    Recovery next = it.start("8.8.8");
    CHECK(next.next == Recovery::Next::kGoOn && whole(it.dir, "third"));
    it.fresh();
    it.die_at(6);
    write(it.dir / "game.exe", content("game.exe", "third"));
    const Folder before = look(it.dir);
    next = it.start("8.8.8");
    CHECK(next.next == Recovery::Next::kStop);
    CHECK_HAS(next.player, "the files in this folder are no longer one whole version");
    CHECK(look(it.dir) == before);
  }
  {
    Install it(work, server, "texts the player has changed meanwhile stay his");
    it.die_at(8);
    write(it.dir / "RUN.txt", "my own words");
    CHECK(it.start("1.0.0").next == Recovery::Next::kGoOn);
    Folder found = look(it.dir);
    CHECK(has(found, "RUN.txt", "my own words") && has(found, "part_a.dll", content("part_a.dll", "old")) && left_over(found).empty());
  }
  {
    Install it(work, server, "what an updater without the list has left behind");
    it.put("new");
    for (const char* name : {"RUN.txt", "part_a.dll", "part_b.dll"}) {
      write(it.dir / (std::string(name) + ".old"), content(name, "old"));
    }
    write(it.dir / "_update_old.txt", "RUN.txt.old\npart_a.dll.old\npart_b.dll.old\n../my notes.txt.old\nmy notes.txt\n");
    write(it.dir / "part_a.dll", "");
    fs::remove(it.dir / "part_b.dll");
    const std::string log = CleanUp(config_of("9.9.9"), it.dir);
    CHECK_HAS(log, "an update left an empty file for one of its .old files, put back: part_a.dll");
    CHECK_HAS(log, "an update left no file for one of its .old files, put back: part_b.dll");
    Folder found = look(it.dir);
    CHECK(has(found, "part_a.dll", content("part_a.dll", "old")) && has(found, "part_b.dll", content("part_b.dll", "old")));
    CHECK(has(found, "RUN.txt", content("RUN.txt", "new")) && has(found, "my notes.txt", "mine") && left_over(found).empty());
  }
}

// ---- the version before, kept in a folder of its own (Config::keep_previous)

static const std::string kPrevious = "previous version/";

// What is in that folder, and everything else.
static std::pair<Folder, Folder> apart(const fs::path& dir) {
  Folder in, out;
  for (const auto& [name, data] : look(dir)) {
    if (name.rfind(kPrevious, 0) == 0) {
      in[name.substr(kPrevious.size())] = data;
    } else {
      out[name] = data;
    }
  }
  return {in, out};
}

// The folder holds this version and its list, and nothing more; beside it is all of the other one with the player's files as they were.
static bool kept_is(const fs::path& dir, const std::string& previous, const std::string& now) {
  auto [in, out] = apart(dir);
  const std::string list = in["_update_previous.txt"];
  in.erase("_update_previous.txt");
  Folder wanted = version_files(now);
  wanted.insert(players_files().begin(), players_files().end());
  for (const auto& [name, data] : in) {
    if (!has(version_files(previous), name, data)) {
      std::printf("  [%s] not of the %s version: %s\n", g_case.c_str(), previous.c_str(), name.c_str());
    }
  }
  for (const auto& [name, data] : out) {
    if (!has(wanted, name, data)) {
      std::printf("  [%s] beside the folder, not as in the %s version: %s\n", g_case.c_str(), now.c_str(), name.c_str());
    }
  }
  return in == version_files(previous) && out == wanted && list.size() > 5 && list.substr(list.size() - 5) == "\nend\n";
}

// As if an update from a version before the old one had left its backup: with a file that no later version has.
static Folder earlier_backup(const fs::path& dir) {
  Folder files;
  std::string list = "v 0.9.0 v1.0.0\n";
  for (const std::string name : {"RUN.txt", "docs/gone.txt", "part_gone.dll", "game.exe"}) {
    const std::string data = content(name, "zero"), fresh = content(name, "old");
    files[name] = data;
    list += "r " + name + "\nh " + std::to_string(fresh.size()) + " " + sha256(fresh) + " " + name + "\no " + std::to_string(data.size()) + " " +
            sha256(data) + " " + name + "\n";
  }
  files["_update_previous.txt"] = list + "end\n";
  for (const auto& [name, data] : files) {
    write(dir / (kPrevious + name), data);
  }
  return files;
}

static void keep_previous(const fs::path& work) {
  LocalServer server;
  set_env(kUrl, server.url());
  const std::string whole_log = "the update to v9.9.9 is whole: 4 program file(s) checked, finished";
  const std::string kept_log = whole_log + "; v1.0.0 is kept in \"previous version\"";
  for (const char* how : {"", "nolink"}) {
    Install it(work, server, std::string("kept, and by the next update replaced ") + how);
    it.keeps = true;
    CHECK(it.install(how).ok && !fs::exists(it.dir / kPrevious));  // not before the new version has been found whole
    const std::string swap_list = read(it.dir / "_update_swap.txt");
    CHECK(it.start("9.9.9").log == kept_log);
    CHECK(kept_is(it.dir, "old", "new") && !Waiting(it.dir));
    CHECK(read(it.dir / kPrevious / "_update_previous.txt") == swap_list);  // the versions, the checksums, and what is new since
    CHECK(it.start("9.9.9").log.empty() && kept_is(it.dir, "old", "new"));

    // The next update, from the new version to one after it.
    std::vector<std::pair<std::string, std::string>> files;
    for (const auto& [name, data] : version_files("next")) {
      files.push_back({"bundle/" + name, data});
    }
    const std::string zip = MakeZip(files), tag = "v10.0.0";
    server.clear();
    server.set(kList, text("[" + release_json(server.url(), tag, {file_name(tag), file_name(tag) + ".sha256"}) + "]"));
    server.set(asset_path(tag, file_name(tag)), text(zip));
    server.set(asset_path(tag, file_name(tag) + ".sha256"), text(sha256(zip)));
    it.config = config_of("9.9.9");
    CHECK(it.install(how).ok);
    CHECK(has(apart(it.dir).first, "game.exe", content("game.exe", "old")));  // still the one from before
    CHECK_HAS(it.start("10.0.0").log, "the update to v10.0.0 is whole: 4 program file(s) checked, finished; v9.9.9 is kept in");
    CHECK(kept_is(it.dir, "new", "next"));  // one, and not two
    it.fresh();
  }
  {
    Install it(work, server, "the switch is off: no folder, and one that is there is left alone");
    CHECK(it.install().ok && it.start("9.9.9").log == whole_log && whole(it.dir, "new"));
    it.fresh();
    const Folder before = earlier_backup(it.dir);
    CHECK(it.install().ok && it.start("9.9.9").log == whole_log && apart(it.dir).first == before);
  }
  {
    Install it(work, server, "write-protected files, here and in the one from before");
    it.keeps = true;
    earlier_backup(it.dir);
    for (const std::string name : {"RUN.txt", "part_a.dll", "game.exe", "previous version/game.exe", "previous version/part_gone.dll"}) {
      SetFileAttributesW((it.dir / name).c_str(), FILE_ATTRIBUTE_READONLY);
    }
    CHECK(it.install().ok && it.start("9.9.9").log == kept_log && kept_is(it.dir, "old", "new"));
  }
  {
    Install it(work, server, "a text that the player has removed meanwhile, and one he has written anew");
    it.keeps = true;
    CHECK(it.install().ok);
    fs::remove(it.dir / "RUN.txt.old");
    write(it.dir / "docs/notes.txt", "mine");
    CHECK(it.start("9.9.9").log == kept_log);
    const auto [in, out] = apart(it.dir);
    CHECK(!in.count("RUN.txt") && in.size() == 5 && has(in, "docs/notes.txt", content("docs/notes.txt", "old")) && has(out, "docs/notes.txt", "mine"));
  }

  // An exchange that fails or is cut off, with a backup there: that one is neither used nor touched.
  {
    Install it(work, server, "an update that is undone at once");
    it.keeps = true;
    const Folder before = earlier_backup(it.dir);
    Held other(it.dir / "part_b.dll");
    CHECK(!it.install().ok && apart(it.dir).first == before);
    other.let_go();
  }
  for (int n = 1; n <= kSteps; ++n) {
    Install it(work, server, "with a backup there the process dies after step " + std::to_string(n));
    it.keeps = true;
    const Folder before = earlier_backup(it.dir);
    it.die_at(n);
    CHECK(apart(it.dir).first == before);
    CHECK(it.start(n == kSteps ? "9.9.9" : "1.0.0").next == Recovery::Next::kGoOn);
    if (n == kSteps) {
      CHECK(kept_is(it.dir, "old", "new"));
    } else {
      CHECK(apart(it.dir).first == before);
      fs::remove_all(it.dir / kPrevious);
      CHECK(whole(it.dir, "old"));
    }
  }

  // The start that moves the old files is cut off itself.
  for (int n = 1; n <= 5; ++n) {
    for (const bool earlier : {false, true}) {
      Install it(work, server, "the process dies after " + std::to_string(n) + " old file(s) went into the folder" + (earlier ? ", one was there" : ""));
      it.keeps = true;
      if (earlier) {
        earlier_backup(it.dir);
      }
      CHECK(it.install().ok);
      CHECK(it.ended(it.spawn("child-keep", "keep:" + std::to_string(n))) == 79);
      CHECK(Waiting(it.dir) && apart(it.dir).first.size() == size_t(n) + 1);
      CHECK(it.start("9.9.9").log == kept_log);
      CHECK(kept_is(it.dir, "old", "new") && !Waiting(it.dir));
    }
  }
  {
    Install it(work, server, "cut off before the first file, with the folder's list torn");
    it.keeps = true;
    CHECK(it.install().ok);
    write(it.dir / kPrevious / "_update_previous.txt", read(it.dir / "_update_swap.txt").substr(0, 300));
    CHECK(it.start("9.9.9").log == kept_log && kept_is(it.dir, "old", "new"));
  }
  {
    Install it(work, server, "cut off there, and then a new file is damaged: the folder is not taken for the old files");
    it.keeps = true;
    CHECK(it.install().ok);
    CHECK(it.ended(it.spawn("child-keep", "keep:5")) == 79);
    write(it.dir / "part_a.dll", "torn");
    const Folder before = look(it.dir);
    const Recovery next = it.start("9.9.9");
    CHECK(next.next == Recovery::Next::kStop);
    CHECK_HAS(next.log, "part_a.dll is there neither whole and new nor whole and old");
    CHECK(look(it.dir) == before);
  }

  // It cannot be kept: the update is done all the same, and the old files go as without it.
  for (const char* in_its_place : {"something", ""}) {
    Install it(work, server, std::string("a file has the folder's name") + (*in_its_place ? "" : ", an empty one"));
    it.keeps = true;
    write(it.dir / "previous version", in_its_place);
    CHECK(it.install().ok);
    const Recovery next = it.start("9.9.9");
    CHECK(next.next == Recovery::Next::kGoOn);
    CHECK(next.log == whole_log + "; the version before could not be kept in \"previous version\" (something else has that name)");
    CHECK(fs::is_regular_file(it.dir / "previous version") && read(it.dir / "previous version") == in_its_place && !Waiting(it.dir));
    fs::remove(it.dir / "previous version");
    CHECK(whole(it.dir, "new"));
  }
  {
    Install it(work, server, "a folder of that name that is the player's own");
    it.keeps = true;
    write(it.dir / kPrevious / "photo.jpg", "his");
    CHECK(it.install().ok);
    CHECK_HAS(it.start("9.9.9").log, "(something else has that name)");
    CHECK((apart(it.dir).first == Folder{{"photo.jpg", "his"}}) && left_over(look(it.dir)).empty());
  }
  {
    Install it(work, server, "a file the player has put beside the one from before stays");
    it.keeps = true;
    earlier_backup(it.dir);
    write(it.dir / kPrevious / "docs/mine.txt", "his");
    CHECK(it.install().ok && it.start("9.9.9").log == kept_log);
    Folder in = apart(it.dir).first;
    CHECK(has(in, "docs/mine.txt", "his") && in.size() == 7 && !in.count("docs/gone.txt") && !in.count("part_gone.dll"));
  }
  {
    Install it(work, server, "somebody's file in the folder, and then a move that fails: the next update keeps its version again");
    it.keeps = true;
    earlier_backup(it.dir);
    write(it.dir / kPrevious / "run.log", "his");
    CHECK(it.install().ok);
    Held other(it.dir / "part_b.dll.old");
    CHECK_HAS(it.start("9.9.9").log, "could not be kept in \"previous version\" (part_b.dll: is another program using it?)");
    other.let_go();
    CHECK((apart(it.dir).first == Folder{{"run.log", "his"}, {"_update_previous.txt", ""}}));  // nothing of a version, and the mark
    for (const auto& [name, data] : version_files("old")) {  // and the next update
      write(it.dir / name, data);
    }
    fs::remove(it.dir / "part_new.dll");
    CHECK(it.start("1.0.0").log.empty() && it.install().ok && it.start("9.9.9").log == kept_log);
    CHECK(read(it.dir / kPrevious / "run.log") == "his");
    fs::remove(it.dir / kPrevious / "run.log");
    CHECK(kept_is(it.dir, "old", "new"));
  }
  {
    Install it(work, server, "somebody's file where an old one would go: it is not written over, and the log names it");
    it.keeps = true;
    earlier_backup(it.dir);
    write(it.dir / kPrevious / "part_a.dll", "his");
    CHECK(it.install().ok);
    CHECK(it.start("9.9.9").log ==
          whole_log + "; the version before could not be kept in \"previous version\" (there is a part_a.dll in it that is not from an update)");
    CHECK((apart(it.dir).first == Folder{{"part_a.dll", "his"}, {"_update_previous.txt", ""}}) && left_over(apart(it.dir).second).empty());
  }
  {
    Install it(work, server, "the one from before is in use: it stays whole");
    it.keeps = true;
    const Folder before = earlier_backup(it.dir);
    CHECK(it.install().ok);
    Held other(it.dir / kPrevious / "game.exe");
    CHECK_HAS(it.start("9.9.9").log, "could not be kept in \"previous version\" (the one from the update before it is in use: is another program using it?)");
    other.let_go();
    CHECK(apart(it.dir).first == before && left_over(look(it.dir)).empty() && !Waiting(it.dir));
  }
  {
    Install it(work, server, "an old file is held when it is to be moved");
    it.keeps = true;
    earlier_backup(it.dir);
    CHECK(it.install().ok);
    Held other(it.dir / "part_b.dll.old");
    const Recovery next = it.start("9.9.9");
    CHECK(next.next == Recovery::Next::kGoOn);
    CHECK_HAS(next.log, "could not be kept in \"previous version\" (part_b.dll: is another program using it?)");
    CHECK(!fs::exists(it.dir / "previous version") && !Waiting(it.dir));  // no half a version
    CHECK(left_over(look(it.dir)) == std::vector<std::string>({"_update_old.txt", "part_b.dll.old"}));
    other.let_go();
    CHECK(it.start("9.9.9").log.empty() && whole(it.dir, "new"));
  }
}

// ---- a program that replaces its own file while it runs

// Copies of this test program, told apart by what is behind their end.
static std::string running_copy(const std::string& version) {
  std::string data = read(own_path());
  if (data.size() < 1100000) {
    data.resize(1100000, '\0');  // a smaller one is not taken for a program
  }
  if (version != "1.0.0") {
    // Two builds have two times in their headers, and that is what Waiting tells them apart by.
    uint32_t at = 0;
    std::memcpy(&at, &data[offsetof(IMAGE_DOS_HEADER, e_lfanew)], sizeof(at));
    data[at + offsetof(IMAGE_NT_HEADERS, FileHeader.TimeDateStamp)] ^= 1;
  }
  return data + "version " + version;
}

// The program in the folder, with these arguments; until it has ended. Answers with its exit code.
static DWORD run_program(const fs::path& dir, const std::wstring& arguments) {
  const fs::path exe = dir / "game.exe";
  std::wstring command = L"\"" + exe.wstring() + L"\" as-game" + arguments;
  STARTUPINFOW startup = {};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process = {};
  if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
    return 98;
  }
  DWORD code = 0;
  if (WaitForSingleObject(process.hProcess, 60000) != WAIT_OBJECT_0) {
    TerminateProcess(process.hProcess, 99);
    WaitForSingleObject(process.hProcess, 5000);
  }
  GetExitCodeProcess(process.hProcess, &code);
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return code;
}

static void running(const fs::path& work) {
  LocalServer server;
  set_env(kUrl, server.url());
  Install it(work, server, "a program updates itself while it runs, with a library of its own loaded, and starts the new one");
  Folder old_files = version_files("old"), new_files = version_files("new");
  for (const char* name : {"game.exe", "part_a.dll"}) {
    old_files[name] = running_copy("1.0.0");
    new_files[name] = running_copy("9.9.9");
  }
  std::vector<std::pair<std::string, std::string>> files;
  for (const auto& [name, data] : new_files) {
    files.push_back({"bundle/" + name, data});
  }
  it.release(MakeZip(files));
  for (const auto& [name, data] : old_files) {
    write(it.dir / name, data);
  }
  const fs::path log = work / "running.txt";
  set_env("PMENU_UPDATER_TEST_LOG", log.string());
  // "onestep": the install fails if Windows does not let the place of the running program, or of its library, be taken in one step.
  set_env(kSwap, "onestep");
  CHECK(run_program(it.dir, L" --update --from=here --from there \"--word=a \\\"quoted\\\" one\\\\\" --empty=") == 0);
  CHECK(wait_for([&] { return read(log).find("9.9.9 ends") != std::string::npos; }, 30));
  const std::string said = read(log);
  CHECK(said ==
        "1.0.0 starts [as-game][--update][--from=here][--from][there][--word=a \"quoted\" one\\][--empty=]\n"
        "1.0.0 found: 0 \n"
        "1.0.0 has its library loaded\n"
        "1.0.0 can have a second name: 1\n"
        "1.0.0 installs: 1 Updated to v9.9.9. Restart to use it.\n"
        "1.0.0 waiting: 1\n"
        "1.0.0 starts the new one: 1\n"
        "1.0.0 ends\n"
        "9.9.9 starts [as-game][--word=a \"quoted\" one\\][--empty=][--after the update]\n"
        "9.9.9 found: 0 the update to v9.9.9 is whole: 4 program file(s) checked, finished\n"
        "9.9.9 ends\n" ||
        (std::printf("%s", said.c_str()), false));
  new_files.insert(players_files().begin(), players_files().end());
  const Folder found = look(it.dir);
  CHECK(found == new_files);
  for (const std::string& name : left_over(found)) {
    std::printf("  left: %s\n", name.c_str());
  }

  // Another start checks the files and removes the list while the old program still runs: that one is still not to go on.
  g_case = "another start has finished the update meanwhile";
  std::printf("-- %s\n", g_case.c_str());
  CHECK(wait_for([&] { return DeleteFileW((it.dir / "game.exe").c_str()) != 0; }));  // the program of before has ended
  for (const auto& [name, data] : old_files) {
    write(it.dir / name, data);
  }
  fs::remove(it.dir / "part_new.dll");
  fs::remove(log);
  CHECK(run_program(it.dir, L" --update --other-start") == 0);
  const std::string then = read(log);
  CHECK(then ==
        "1.0.0 starts [as-game][--update][--other-start]\n"
        "1.0.0 found: 0 \n"
        "1.0.0 has its library loaded\n"
        "1.0.0 can have a second name: 1\n"
        "1.0.0 installs: 1 Updated to v9.9.9. Restart to use it.\n"
        "1.0.0 waiting: 1\n"
        "9.9.9 starts [as-game]\n"
        "9.9.9 found: 0 the update to v9.9.9 is whole: 4 program file(s) checked, finished\n"
        "9.9.9 ends\n"
        "1.0.0 the other start: 0, the list is there: 0, waiting: 1\n"
        "1.0.0 ends\n" ||
        (std::printf("%s", then.c_str()), false));
  // What the old program still had open went onto the list of old files, and goes with the next start.
  CHECK(left_over(look(it.dir)) == std::vector<std::string>({"_update_old.txt", "game.exe.old", "part_a.dll.old"}));
  CHECK(run_program(it.dir, L"") == 0);
  CHECK(look(it.dir) == new_files);

  // The same with the version before kept: a program that still runs cannot be removed, but it can be moved.
  g_case = "the old program still runs when it is moved into \"previous version\"";
  std::printf("-- %s\n", g_case.c_str());
  CHECK(wait_for([&] { return DeleteFileW((it.dir / "game.exe").c_str()) != 0; }));
  for (const auto& [name, data] : old_files) {
    write(it.dir / name, data);
  }
  fs::remove(it.dir / "part_new.dll");
  fs::remove(log);
  set_env("PMENU_UPDATER_TEST_KEEP", "1");
  CHECK(run_program(it.dir, L" --update --other-start") == 0);
  set_env("PMENU_UPDATER_TEST_KEEP", "");
  CHECK_HAS(read(log), "checked, finished; v1.0.0 is kept in \"previous version\"\n9.9.9 ends\n1.0.0 the other start: 0, the list is there: 0, waiting: 1\n");
  auto [in, out] = apart(it.dir);
  in.erase("_update_previous.txt");
  CHECK(in == old_files && out == new_files);
  set_env(kSwap, "");
  fs::remove(log);
}

// What the started copies do: a program's start, and with --update an update.
static int as_game(int argc, wchar_t** argv) {
  const fs::path exe = own_path(), dir = exe.parent_path();
  const std::string own = read(exe), version = own.substr(own.size() - 5);
  const char* const log_name = std::getenv("PMENU_UPDATER_TEST_LOG");
  const auto say = [&](const std::string& line) {
    std::ofstream(log_name != nullptr ? log_name : "", std::ios::binary | std::ios::app) << version << " " << line << "\n";
  };
  std::string arguments;
  bool update = false, other_start = false;
  for (int i = 1; i < argc; ++i) {
    const auto a = fs::path(argv[i]).u8string();
    arguments += "[" + std::string(a.begin(), a.end()) + "]";
    update = update || std::wcscmp(argv[i], L"--update") == 0;
    other_start = other_start || std::wcscmp(argv[i], L"--other-start") == 0;
  }
  if (!update) {
    Sleep(300);  // after the old one's last line
  }
  say("starts " + arguments);
  Config config = config_of(version);
  const char* const keep = std::getenv("PMENU_UPDATER_TEST_KEEP");
  config.keep_previous = keep != nullptr && *keep != '\0';
  const Recovery found = FinishInterrupted(config, dir);
  say("found: " + std::to_string(int(found.next)) + " " + found.log);
  if (found.next != Recovery::Next::kGoOn) {
    return 1;
  }
  const std::string left = CleanUp(config, dir);
  if (!left.empty()) {
    say(left);
  }
  if (update) {
    // mapped as a program's library is: Windows does not let it be overwritten or removed
    if (LoadLibraryExW((dir / "part_a.dll").c_str(), nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE) != nullptr &&
        !DeleteFileW((dir / "part_a.dll").c_str())) {
      say("has its library loaded");
    }
    // With that and with "onestep" the updater has no other way than the one step: it takes two without asking only where the disk
    // has no second names.
    const fs::path second = dir.parent_path() / "second name";
    say("can have a second name: " +
        std::to_string(CreateHardLinkW(second.c_str(), exe.c_str(), nullptr) != 0 && DeleteFileW(second.c_str()) != 0));
    const InstallResult result = DownloadAndInstall(config, Check(config).get(), dir, nullptr).get();
    say("installs: " + std::to_string(result.ok) + " " + result.message);
    say("waiting: " + std::to_string(Waiting(dir)));
    if (other_start) {
      const DWORD code = run_program(dir, L"");
      say("the other start: " + std::to_string(code) + ", the list is there: " + std::to_string(fs::exists(dir / "_update_swap.txt")) +
          ", waiting: " + std::to_string(Waiting(dir)));
    } else {
      std::string why;
      const bool started = result.ok && Relaunch(config, dir, {"--update", "--from="}, &why, {"--after the update"});
      say("starts the new one: " + std::to_string(started) + why);
    }
  }
  say("ends");
  return 0;
}

#endif  // _WIN32

static int run(const std::string& group, const fs::path& folder) {
  // From the first line on nobody but this machine can be asked, and no message box be shown.
  set_env(kUrl, "http://127.0.0.1:1");
  set_env(kNoBoxes, "1");
  const fs::path work = fs::absolute(folder) / ("pmenu_updater_tests_" + group);
  fs::remove_all(work);
  fs::create_directories(work);
  if (group == "versions") {
    versions();
  } else if (group == "check") {
    checks();
  } else if (group == "start_check") {
    start_check(work);
#ifdef _WIN32
  } else if (group == "download") {
    download(work);
  } else if (group == "exchange") {
    exchange(work);
  } else if (group == "cut_short") {
    cut_short(work);
  } else if (group == "keep_previous") {
    keep_previous(work);
  } else if (group == "running") {
    running(work);
#else
  } else if (group == "not_here") {
    not_here(work);
#endif
  } else {
    std::printf("no such group: %s\n", group.c_str());
    ++g_fails;
  }
  std::error_code ec;
  for (int i = 0; i < 50 && (fs::remove_all(work, ec), ec); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));  // a program that has just ended may still hold its file
  }
  CHECK(!fs::exists(work));
  std::printf("%d checks, %d failed\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}

#ifdef _WIN32
int main() {
  int argc = 0;
  wchar_t** const argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);  // no box of Windows' own either
  const std::wstring what = argc > 1 ? argv[1] : L"";
  if ((what == L"as-game" || what.rfind(L"child-", 0) == 0) && !HasStandIn()) {
    return 2;  // started by hand, without the tests' server: these would ask the real service
  }
  if (what == L"as-game") {
    return as_game(argc, argv);
  }
  if (what == L"child-install" && argc == 3) {
    const Config config = config_of("1.0.0");
    return DownloadAndInstall(config, Check(config).get(), argv[2], nullptr).get().ok ? 0 : 1;
  }
  if (what == L"child-keep" && argc == 3) {
    Config config = config_of("9.9.9");
    config.keep_previous = true;
    return FinishInterrupted(config, argv[2]).next == Recovery::Next::kGoOn ? 0 : 1;
  }
  if (what == L"child-start" && argc == 3) {
    return FinishInterrupted(config_of("1.0.0"), argv[2]).next == Recovery::Next::kGoOn ? 0 : 1;
  }
#else
int main(int argc, char** argv) {
  const std::string what = argc > 1 ? argv[1] : "";
  if (what == "child-start-check" && !HasStandIn()) {
    return 2;
  }
#endif
  if (argc == 3 && fs::path(what) == "child-start-check") {
    return start_child(fs::path(argv[2]).string());
  }
  if (argc != 3) {
    std::printf("usage: pmenu_updater_tests <group> <folder>\n");
    return 2;
  }
  return run(fs::path(argv[1]).string(), argv[2]);
}
