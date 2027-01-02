// ports_menu test host.
//
//   pmenu_host --script <file> --out <folder> [--font <ttf>]   run a script; pictures and settings.ini go to <folder>
//   pmenu_host --window [--font <ttf>]                         an SDL3 window (only when built with SDL3)
//
// The text is in the library's own font, or in the one --font names.
//
// The scripted mode feeds the library's own input structures from the script (no key or mouse events are sent to
// any window) and draws each picture with a small software renderer.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "host.h"
#include "imgui.h"
#include "ports_menu/fonts.h"
#include "soft_raster.h"

#ifdef PMENU_HAVE_SDL3
int run_window(const std::string& font_path, const std::string& ini_path);
#endif

namespace {

using namespace testhost;

std::vector<ImFont*> g_fonts;

std::vector<std::string> words(const std::string& line) {
  std::vector<std::string> out;
  size_t i = 0;
  while (i < line.size()) {
    while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
    if (i >= line.size()) break;
    std::string w;
    if (line[i] == '"') {
      ++i;
      while (i < line.size() && line[i] != '"') w += line[i++];
      ++i;
    } else {
      while (i < line.size() && line[i] != ' ' && line[i] != '\t') w += line[i++];
    }
    out.push_back(w);
  }
  return out;
}

ImGuiKey key_by_name(const std::string& n) {
  for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; ++k)
    if (n == ImGui::GetKeyName((ImGuiKey)k)) return (ImGuiKey)k;
  return ImGuiKey_None;
}

bool read_text(const std::string& p, std::string& out) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return false;
  std::stringstream ss;
  ss << f.rdbuf();
  out = ss.str();
  return true;
}

struct Runner {
  Host* host = nullptr;
  std::string out_dir;
  ImVec2 display = ImVec2(1280, 720);
  int shot_no = 0;
  int fails = 0, checks = 0;
  long long mark = 0;
  std::string mark_file;
  // what the script holds down now
  pmenu::Pad pad;
  std::vector<ImGuiKey> keys;
  std::map<std::string, int> notices;   // the handles, by the script's own names

  pmenu::Icon icon(const std::string& word) const {   // "icon": a picture for a notice; anything else: none
    pmenu::Icon i;
    if (word != "icon") return i;
    i.texture = (ImTextureID)(uintptr_t)&host->icons;
    i.uv0 = ImVec2(0.25f, 0.0f);
    i.uv1 = ImVec2(0.375f, 0.125f);
    return i;
  }
  // "\n" in a script is a line break.
  static std::string broken(std::string s) {
    for (size_t at; (at = s.find("\\n")) != std::string::npos;) s.replace(at, 2, "\n");
    return s;
  }

  pmenu::RawInput input() {
    pmenu::RawInput in;
    in.pads[0] = pad;
    in.pads[0].connected = true;
    const std::vector<ImGuiKey> held = keys;
    in.key_down = [held](ImGuiKey k) {
      for (ImGuiKey h : held)
        if (h == k) return true;
      return false;
    };
    return in;
  }
  void frames(int n) {
    for (int i = 0; i < n; ++i) host->frame(input(), 1.0f / 60.0f, display, g_fonts.data(), (int)g_fonts.size());
  }
  void shot(const std::string& name) {
    frames(1);
    Canvas c((int)display.x, (int)display.y);
    c.render(ImGui::GetDrawData());
    char fn[512];
    std::snprintf(fn, sizeof fn, "%s/%02d_%s.png", out_dir.c_str(), ++shot_no, name.c_str());
    if (!c.write_png(fn)) {
      std::printf("FAIL could not write %s\n", fn);
      ++fails;
    } else {
      std::printf("shot %s\n", fn);
    }
  }
  void check(bool ok, const std::string& what, const std::string& got) {
    ++checks;
    if (!ok) ++fails;
    std::printf("%s %s%s%s\n", ok ? "ok  " : "FAIL", what.c_str(), ok ? "" : "   got: ", ok ? "" : got.c_str());
  }
  bool set_pad(const std::string& combo, bool down) {
    std::stringstream ss(combo);
    std::string b;
    bool known = true;
    while (std::getline(ss, b, '+')) {
      if (b == "a") pad.a = down;
      else if (b == "b") pad.b = down;
      else if (b == "x") pad.x = down;
      else if (b == "y") pad.y = down;
      else if (b == "lb") pad.lb = down;
      else if (b == "rb") pad.rb = down;
      else if (b == "start") pad.start = down;
      else if (b == "back") pad.back = down;
      else if (b == "l3") pad.l3 = down;
      else if (b == "r3") pad.r3 = down;
      else if (b == "up") pad.up = down;
      else if (b == "down") pad.down = down;
      else if (b == "left") pad.left = down;
      else if (b == "right") pad.right = down;
      else known = false;
    }
    return known;
  }

  void run_line(const std::vector<std::string>& w, int line_no) {
    const std::string& c = w[0];
    auto arg = [&](size_t i) { return i < w.size() ? w[i] : std::string(); };
    auto yes = [&](size_t i) { return arg(i) == "yes" || arg(i) == "true"; };
    if (c == "size") {
      display = ImVec2((float)std::atoi(arg(1).c_str()), (float)std::atoi(arg(2).c_str()));
      frames(1);
    } else if (c == "open") {
      host->menu->open();
      frames(1);
    } else if (c == "close") {
      host->menu->close();
      frames(1);
    } else if (c == "open-at") {   // open-at <entry label>
      const bool found = host->menu->open_at(arg(1));
      host->log.push_back(found ? "open-at: found" : "open-at: no such page");
      frames(1);
    } else if (c == "nav") {
      static const char* const names[] = {"up", "down", "left", "right", "a", "b", "lb", "rb", "x"};
      const int n = w.size() > 2 ? std::atoi(arg(2).c_str()) : 1;
      int which = -1;
      for (int i = 0; i < 9; ++i)
        if (arg(1) == names[i]) which = i;
      if (which < 0) {
        check(false, "line " + std::to_string(line_no) + ": nav " + arg(1), "unknown");
        return;
      }
      for (int i = 0; i < n; ++i) {
        host->menu->nav((pmenu::Nav)which);
        frames(1);
      }
    } else if (c == "press") {   // press <pad combo> [frames held]: the buttons down, then up again
      const int held = w.size() > 2 ? std::atoi(arg(2).c_str()) : 2;
      if (!set_pad(arg(1), true)) check(false, "line " + std::to_string(line_no) + ": pad " + arg(1), "unknown button");
      frames(held);
      set_pad(arg(1), false);
      frames(2);
    } else if (c == "hold") {   // hold <pad combo>: down until release
      set_pad(arg(1), true);
      frames(1);
    } else if (c == "release") {
      set_pad(arg(1), false);
      frames(1);
    } else if (c == "key") {   // key <ImGui key name> [frames held]
      const ImGuiKey k = key_by_name(arg(1));
      if (k == ImGuiKey_None) {
        check(false, "line " + std::to_string(line_no) + ": key " + arg(1), "unknown key");
        return;
      }
      keys.push_back(k);
      frames(w.size() > 2 ? std::atoi(arg(2).c_str()) : 2);
      keys.clear();
      frames(2);
    } else if (c == "click") {   // click <x> <y> [right]: the mouse goes there, and a button is pressed and let go
      ImGuiIO& io = ImGui::GetIO();
      const int button = arg(3) == "right" ? 1 : 0;
      io.AddMousePosEvent((float)std::atof(arg(1).c_str()), (float)std::atof(arg(2).c_str()));
      frames(2);
      io.AddMouseButtonEvent(button, true);
      frames(2);
      io.AddMouseButtonEvent(button, false);
      frames(2);
    } else if (c == "frames") {
      frames(std::atoi(arg(1).c_str()));
    } else if (c == "wait") {
      frames((int)(std::atof(arg(1).c_str()) * 60.0));
    } else if (c == "notice") {
      host->menu->notice(arg(1), broken(arg(2)), icon(arg(3)));
      frames(20);
    } else if (c == "notice-at") {   // notice-at <place> <name> <title> <text> [seconds] [icon]: the name is for text and drop
      notices[arg(2)] = host->menu->notice_in(testhost::notice_place(arg(1)), arg(3), broken(arg(4)), icon(arg(6)), (float)std::atof(arg(5).c_str()));
      frames(20);
    } else if (c == "keep") {   // keep <place> <name> <title> <text> [icon]: one that stays
      notices[arg(2)] = host->menu->notice_keep(testhost::notice_place(arg(1)), arg(3), broken(arg(4)), icon(arg(5)));
      frames(20);
    } else if (c == "text") {   // text <name> <title> <text>: other words in it
      const bool there = host->menu->notice_text(notices[arg(1)], arg(2), broken(arg(3)));
      host->log.push_back("text of " + arg(1) + (there ? ": changed" : ": no such notice"));
      frames(1);
    } else if (c == "drop") {   // drop <name>
      host->menu->notice_drop(notices[arg(1)]);
      frames(1);
    } else if (c == "legacy-key") {
      pmenu::set_legacy_key(key_by_name(arg(1)));
    } else if (c == "icons") {
      host->use_icons = yes(1) || arg(1) == "on";
    } else if (c == "pause-hook") {   // pause-hook on|off: the menu is built again with or without the pause hook
      if (host->menu->is_open()) host->menu->close();
      host->pause_hook = yes(1) || arg(1) == "on";
      host->build_menu();
      frames(1);
    } else if (c == "extras") {   // extras on|off: the menu is built again with or without the Extra entry
      if (host->menu->is_open()) host->menu->close();
      host->use_extras = yes(1) || arg(1) == "on";
      host->build_menu();
      frames(1);
    } else if (c == "theme") {   // theme light|default: the menu is built again with a host's own colours, or the library's
      if (host->menu->is_open()) host->menu->close();
      host->light_theme = arg(1) == "light";
      host->build_menu();
      frames(1);
    } else if (c == "status") {   // status <text>: what a host says by the buttons
      host->menu->status(arg(1), false);
      frames(1);
    } else if (c == "text-size") {  // text-size tiny|small|normal|large: the size of all text
      host->text_size = pmenu::text_size_of(arg(1));
      if (arg(1) != pmenu::text_size_word(host->text_size)) check(false, "line " + std::to_string(line_no) + ": text-size " + arg(1), "unknown word");
      frames(2);
    } else if (c == "rows") {   // rows same|lower: the menu is built again, with small text in the rows of the normal one or in lower ones
      if (host->menu->is_open()) host->menu->close();
      host->same_rows = arg(1) == "same";
      host->build_menu();
      frames(1);
    } else if (c == "setup") {   // setup <word>...: the set-up window comes up anew with these; setup off: it is gone
      host->setup.reset();
      if (arg(1) != "off") host->setup = std::make_unique<testhost::SetupStand>(host->log);
      for (size_t i = 1; host->setup && i < w.size(); ++i)
        if (!host->setup->say(w[i])) check(false, "line " + std::to_string(line_no) + ": setup " + w[i], "unknown word");
      frames(3);
    } else if (c == "setup-say") {   // setup-say <word>...: in the one that is up
      for (size_t i = 1; host->setup && i < w.size(); ++i)
        if (!host->setup->say(w[i])) check(false, "line " + std::to_string(line_no) + ": setup-say " + w[i], "unknown word");
      frames(3);
    } else if (c == "setup-wait") {   // setup-wait <page>: until it is there, for the install's thread has its own time
      const bool there = host->setup && host->setup->wait_for(arg(1), [&] { frames(1); });
      check(there, "line " + std::to_string(line_no) + ": setup-wait " + arg(1), host->setup ? host->setup->page() : "no set-up window");
      frames(3);
    } else if (c == "type") {   // type <text>: into the box that is being typed in
      ImGui::GetIO().AddInputCharactersUTF8(arg(1).c_str());
      frames(2);
    } else if (c == "rule") {
      host->menu->save_rule = arg(1) == "savebutton" ? pmenu::SaveRule::SaveButton : pmenu::SaveRule::OnClose;
    } else if (c == "shot") {
      shot(arg(1));
    } else if (c == "mark") {
      mark = host->ticks;
      read_text(host->store->path(), mark_file);
    } else if (c == "expect") {
      const std::string what = "line " + std::to_string(line_no) + ": expect";
      std::string all;
      for (size_t i = 1; i < w.size(); ++i) all += " " + w[i];
      const std::string k = arg(1);
      if (k == "open") check(host->menu->is_open() == yes(2), what + all, host->menu->is_open() ? "open" : "closed");
      else if (k == "paused") check(host->paused == yes(2), what + all, host->paused ? "paused" : "running");
      else if (k == "owns") check(host->menu->owns_input() == yes(2), what + all, host->menu->owns_input() ? "yes" : "no");
      else if (k == "draws") check(host->menu->wants_draw() == yes(2), what + all, host->menu->wants_draw() ? "yes" : "no");
      else if (k == "quit") check(host->quit == yes(2), what + all, host->quit ? "yes" : "no");
      else if (k == "value") check(host->model.get(arg(2)) == arg(3), what + all, host->model.get(arg(2)));
      else if (k == "applied") check(host->applied[arg(2)] == arg(3), what + all, host->applied[arg(2)]);
      else if (k == "focus") {
        const std::string f = host->setup ? host->setup->focus() : host->menu->focus_description();
        check(f == arg(2), what + all, f);
      } else if (k == "buttons-seen") {   // the set-up window's: none of its foot is cut off
        const bool seen = host->setup && host->setup->all_buttons_seen();
        check(seen == yes(2), what + all, seen ? "yes" : "no");
      } else if (k == "setup-page") {   // which one is up
        const std::string at = host->setup ? host->setup->page() : "no set-up window";
        check(at == arg(2), what + all, at);
      } else if (k == "page-at") {   // its page: whole, or scrolled to its top, its end, or between
        const std::string at = host->setup ? host->setup->page_at() : "no set-up window";
        check(at == arg(2), what + all, at);
      } else if (k == "ticks-same") {
        check(host->ticks == mark, what + all, std::to_string(host->ticks) + " vs " + std::to_string(mark));
      } else if (k == "ticks-moved") {
        check(host->ticks > mark, what + all, std::to_string(host->ticks) + " vs " + std::to_string(mark));
      } else if (k == "game-input") {
        check(host->game_input_frames == std::atoi(arg(2).c_str()), what + all, std::to_string(host->game_input_frames));
      } else if (k == "ini") {
        std::string text, v;
        read_text(host->store->path(), text);
        const bool found = pmenu::IniFile::get(text, arg(2), arg(3), v);
        check(arg(4) == "-" ? !found : (found && v == arg(4)), what + all, found ? v : "(missing)");
      } else if (k == "shown") {
        check(host->model.shown(arg(2)) == arg(3), what + all, host->model.shown(arg(2)));
      } else if (k == "waiting") {
        check(host->menu->capturing() == yes(2), what + all, host->menu->capturing() ? "yes" : "no");
      } else if (k == "status") {
        check(host->menu->status_text() == arg(2), what + all, host->menu->status_text());
      } else if (k == "file-same") {
        std::string text;
        read_text(host->store->path(), text);
        check(text == mark_file, what + all, "(the file changed)");
      } else if (k == "file-has") {
        std::string text;
        read_text(host->store->path(), text);
        check(text.find(arg(2)) != std::string::npos, what + all, "(not in the file)");
      } else if (k == "log") {
        bool found = false;
        for (auto& l : host->log) found |= l.find(arg(2)) != std::string::npos;
        check(found, what + all, "(not in the log)");
      } else if (k == "log-count") {
        int n = 0;
        for (auto& l : host->log) n += l.find(arg(2)) != std::string::npos ? 1 : 0;
        check(n == std::atoi(arg(3).c_str()), what + all, std::to_string(n));
      } else {
        check(false, what + all, "unknown expectation");
      }
    } else {
      check(false, "line " + std::to_string(line_no) + ": " + c, "unknown command");
    }
  }
};

}  // namespace

int main(int argc, char** argv) {
  std::string script, out_dir = ".", font, ini_template = PMENU_SAMPLE_INI;
  bool window = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
    if (a == "--script") script = next();
    else if (a == "--out") out_dir = next();
    else if (a == "--font") font = next();
    else if (a == "--window") window = true;
  }
  if (!font.empty() && !std::ifstream(font, std::ios::binary)) {
    std::printf("cannot read %s\n", font.c_str());
    return 2;
  }
  const std::string ini_path = out_dir + "/settings.ini";
  {
    std::string tpl;
    read_text(ini_template, tpl);
    std::ofstream o(ini_path, std::ios::binary);
    o << tpl;
  }
  if (window) {
#ifdef PMENU_HAVE_SDL3
    return run_window(font, ini_path);
#else
    std::printf("this build has no window mode (configure with PMENU_SDL3_DIR)\n");
    return 2;
#endif
  }
  if (script.empty()) {
    std::printf("usage: pmenu_host --script <file> --out <folder> [--font <ttf>]  |  --window\n");
    return 2;
  }

  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.LogFilename = nullptr;
  ImGui::StyleColorsDark();
  g_fonts = host_fonts(*io.Fonts, font);
  unsigned char* px = nullptr;
  int fw = 0, fh = 0;
  io.Fonts->GetTexDataAsRGBA32(&px, &fw, &fh);   // the atlas is built once, here, before any frame

  Host host(ini_path);
  host.make_icons();
  host.build_menu();
  Runner r;
  r.host = &host;
  r.out_dir = out_dir;

  std::ifstream in(script);
  if (!in) {
    std::printf("cannot read %s\n", script.c_str());
    return 2;
  }
  std::string line;
  int line_no = 0;
  r.frames(2);
  while (std::getline(in, line)) {
    ++line_no;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const size_t hash = line.find('#');
    if (hash == 0) continue;
    const auto w = words(line);
    if (w.empty()) continue;
    r.run_line(w, line_no);
  }
  {
    std::ofstream lg(out_dir + "/log.txt", std::ios::binary);
    for (auto& l : host.log) lg << l << "\n";
  }
  std::printf("%d checks, %d failed\n", r.checks, r.fails);
  ImGui::DestroyContext();
  return r.fails ? 1 : 0;
}
