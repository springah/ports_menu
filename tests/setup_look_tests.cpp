// Tests of the set-up window's look (ports_menu/setup_look.h): it leaves ImGui's style as it was, takes nothing from the style it
// finds, stays inside the display with its buttons in sight, knows the height of a text beforehand, and puts the cursor where it is
// asked to. Where whole pages are drawn they are those of setup_pages.h over the test host's made-up game; no window.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h"
#include "ports_menu/fonts.h"
#include "ports_menu/setup_look.h"
#include "setup_window.h"
#include "soft_raster.h"

using namespace pmenu;

static int g_checks = 0, g_fails = 0;
#define CHECK(cond)                                                       \
  do {                                                                    \
    ++g_checks;                                                           \
    if (!(cond)) {                                                        \
      ++g_fails;                                                          \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);         \
    }                                                                     \
  } while (0)

static std::vector<ImFont*> g_fonts;
static const TextSize kTextSizes[] = {TextSize::Normal, TextSize::Large, TextSize::Small, TextSize::Tiny};
// the four that matter most first
static const ImVec2 kDisplays[] = {{1280, 800}, {1920, 1080}, {3440, 1440}, {3840, 2160}, {1280, 720}, {2560, 1440}};

static ImFont* font_for(ImVec2 display, TextSize size) { return pick_font(g_fonts.data(), (int)g_fonts.size(), display, size); }

static void frame(ImVec2 display, const std::function<void()>& draw) {
  ImGuiIO& io = ImGui::GetIO();
  io.DisplaySize = display;
  io.DeltaTime = 1.0f / 60.0f;
  ImGui::NewFrame();
  draw();
  ImGui::Render();
}

static SetupLook look_for(ImVec2 display, TextSize size, int page = 0) {
  SetupLook look;
  look.display = display;
  look.font = font_for(display, size);
  look.page = page;
  return look;
}

static ImGuiWindow* child_of(const char* window, const char* part) {
  const std::string start = std::string(window) + "/" + part + "_";
  for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
    if (w->WasActive && std::strncmp(w->Name, start.c_str(), start.size()) == 0) return w;
  return nullptr;
}

// What is left when it goes: every field of the style, the stacks and the font.
static void test_style_restored() {
  ImGuiContext& g = *ImGui::GetCurrentContext();
  const auto same = [&](const char* what, const std::function<void()>& draw) {
    frame(ImVec2(1280, 800), [&] {
      ImGuiStyle before;
      std::memcpy((void*)&before, (void*)&g.Style, sizeof before);
      const int colours = g.ColorStack.Size, vars = g.StyleVarStack.Size, fonts = g.FontStack.Size, windows = g.CurrentWindowStack.Size;
      ImFont* const font = ImGui::GetFont();
      const float size = ImGui::GetFontSize();
      draw();
      const bool ok = std::memcmp((void*)&before, (void*)&g.Style, sizeof before) == 0 && colours == g.ColorStack.Size && vars == g.StyleVarStack.Size &&
                      fonts == g.FontStack.Size && windows == g.CurrentWindowStack.Size && font == ImGui::GetFont() && size == ImGui::GetFontSize();
      CHECK(ok);
      if (!ok) std::printf("     after %s\n", what);
    });
  };
  same("a scope alone", [] { ThemeScope scope(Theme(), 2.5f); });
  same("a scope in a scope", [] {
    Theme other;
    other.good = ImVec4(0, 0, 1, 1);
    ThemeScope a(Theme(), 1.0f);
    ThemeScope b(other, 2.0f);
  });
  for (const TextSize size : kTextSizes) {
    same("an empty window", [&] { SetupWindow window("Empty", look_for(ImVec2(1280, 800), size)); });
    same("a page that returns before its foot", [&] {
      const auto page = [&] {
        SetupWindow window("Early", look_for(ImVec2(1280, 800), size));
        setup_text("One line.");
        if (setup_button_width("a") > 0.0f) return;
        setup_foot();
      };
      page();
    });
    same("a page that returns in its foot", [&] {
      SetupWindow window("Foot", look_for(ImVec2(1280, 800), size));
      setup_foot();
      setup_foot();   // twice does no harm
      setup_button("Quit");
      ImGui::SameLine();
    });
  }
  // without a scope the helpers still work
  same("the helpers alone", [] {
    ImGui::Begin("Alone");
    setup_foot();
    setup_text("Words.", Tone::Good);
    setup_button("Press");
    setup_progress(0.5f, "half");
    ImGui::End();
  });
}

// A host's own style, whatever it is, does not show in the window: two pictures of every page, over ImGui's style and over one in
// which every colour is purple and every size is off, are the same.
static void test_host_style_does_not_show() {
  const ImGuiStyle was = ImGui::GetStyle();
  const ImVec2 display(1280, 800);
  const std::vector<std::vector<const char*>> pages = {{"first"}, {"missing", "files", "in-place", "old-saves", "launcher", "damaged-game"},
                                                       {"working"}, {"done"}, {"done", "install-fails"}, {"updates", "newer"}, {"damaged"}};
  for (const auto& words : pages) {
    std::vector<uint32_t> pictures[2];
    for (int odd = 0; odd < 2; ++odd) {
      ImGuiStyle& style = ImGui::GetStyle();
      style = was;
      if (odd) {
        for (ImVec4& c : style.Colors) c = ImVec4(1.0f, 0.0f, 1.0f, 0.7f);
        style.WindowPadding = style.FramePadding = style.ItemSpacing = style.ItemInnerSpacing = ImVec2(1, 1);
        style.WindowRounding = style.ChildRounding = style.FrameRounding = style.GrabRounding = style.ScrollbarRounding = 0.0f;
        style.WindowBorderSize = style.ChildBorderSize = style.FrameBorderSize = 3.0f;
        style.WindowMinSize = ImVec2(1279, 799);
        style.WindowTitleAlign = style.SeparatorTextAlign = style.ButtonTextAlign = ImVec2(1, 1);
        style.IndentSpacing = style.ScrollbarSize = style.GrabMinSize = style.ScrollbarPadding = 1.0f;
        style.SeparatorTextBorderSize = 9.0f;
        style.SeparatorTextPadding = ImVec2(1, 1);
        style.Alpha = 0.5f;
        style.DisabledAlpha = 0.1f;
      }
      std::vector<std::string> log;
      testhost::SetupStand setup(log);
      for (const char* word : words) CHECK(setup.say(word));
      const auto draw = [&] { frame(display, [&] { setup.draw(display, font_for(display, TextSize::Normal)); }); };
      for (int i = 0; i < 5; ++i) draw();
      if (std::strcmp(words[0], "done") == 0) CHECK(setup.wait_for("done", draw));
      for (int i = 0; i < 3; ++i) draw();
      testhost::Canvas canvas((int)display.x, (int)display.y);
      canvas.render(ImGui::GetDrawData());
      pictures[odd] = canvas.pixels();
    }
    const bool same = pictures[0] == pictures[1];
    CHECK(same);
    if (!same) std::printf("     page \"%s\"\n", words[0]);
  }
  ImGui::GetStyle() = was;
}

static void test_window_size() {
  for (const ImVec2 display : kDisplays)
    for (const TextSize size : kTextSizes) {
      const SetupLook look = look_for(display, size);
      const float px = look.font->LegacySize, margin = look.theme.margin * layout_scale(display);
      const ImVec2 is = setup_window_size(look);
      CHECK(is.x <= display.x - 2.0f * margin && is.y <= display.y - 2.0f * margin);
      CHECK(is.x == std::floor(std::min(48.0f * px, display.x - 2.0f * margin)));
      CHECK(is.y == std::floor(std::min(33.0f * px, display.y - 2.0f * margin)));
      frame(display, [&] { SetupWindow window("Size", look); });
      const ImGuiWindow* const w = ImGui::FindWindowByName("Size");
      CHECK(w && w->Size.x == is.x && w->Size.y == is.y);
      CHECK(w && std::fabs(w->Pos.x + is.x * 0.5f - display.x * 0.5f) <= 1.0f && std::fabs(w->Pos.y + is.y * 0.5f - display.y * 0.5f) <= 1.0f);
    }
  CHECK(setup_window_size(look_for(ImVec2(0, 0), TextSize::Normal)).x == 1.0f);   // a minimised window
}

// Everything at once, in every size: the foot whole, and inside the window; the page scrolls when it has to.
static void test_buttons_in_sight() {
  const char* const kFull[] = {"missing", "damaged-game", "files", "in-place", "old-saves", "launcher"};
  for (const ImVec2 display : kDisplays)
    for (const TextSize size : kTextSizes) {
      std::vector<std::string> log;
      testhost::SetupStand setup(log);
      for (const char* word : kFull) CHECK(setup.say(word));
      const auto draw = [&] { setup.draw(display, font_for(display, size)); };
      for (int i = 0; i < 2; ++i) frame(display, draw);
      CHECK(setup.say("add-nothing"));   // and a line in the foot
      for (int i = 0; i < 4; ++i) frame(display, draw);
      CHECK(setup.all_buttons_seen());
      CHECK(setup.focus() == "Install");
      const char* const name = "Stand-in Game (test host) v0.1##setup_pages";
      const ImGuiWindow *const w = ImGui::FindWindowByName(name), *const page = child_of(name, "page"), *const foot = child_of(name, "foot");
      CHECK(w && page && foot);
      if (!w || !page || !foot) return;
      // (sideways under a pixel: ImGui rounds the width of a wrapped text up, and the page's room need not be a whole number)
      CHECK(foot->ScrollMax.y == 0.0f && page->ScrollMax.x < 1.0f && w->ScrollMax.y == 0.0f);
      CHECK(foot->Rect().Max.y <= w->Rect().Max.y && page->Rect().Max.y <= foot->Pos.y);
      CHECK(page->Scroll.y == 0.0f);   // a page comes up at its top
      // the first picture of a page with one row of buttons is right at once, also when the window or the text was another size
      testhost::SetupStand done(log);
      done.say("damaged");
      frame(display, [&] { done.draw(display, font_for(display, size)); });
      CHECK(done.all_buttons_seen());
    }
}

static void test_text_heights() {
  const std::string word = "stand-in", path = "D:\\" + std::string(300, 'x');
  std::string many = word;
  for (int i = 0; i < 150; ++i) many += " " + word;
  for (const ImVec2 display : {kDisplays[0], kDisplays[1], kDisplays[2], kDisplays[3]})
    for (const TextSize size : kTextSizes) {
      const SetupLook look = look_for(display, size);
      frame(display, [&] {
        SetupWindow window("Heights", look);
        const float line = ImGui::GetTextLineHeight(), gap = ImGui::GetStyle().ItemSpacing.y;
        CHECK(setup_text_height("") == 0.0f);
        CHECK(setup_text_height(word) == std::ceil(line + gap));
        CHECK(setup_text_height(word + "\n" + word) == std::ceil(2.0f * line + gap));
        CHECK(setup_text_height(many) >= 5.0f * line);
        for (const std::string& text : {word, word + "\n" + word, word + " " + path, many}) {
          const float said = setup_text_height(text), from = ImGui::GetCursorScreenPos().y;
          setup_text(text);
          const float drawn = ImGui::GetItemRectSize().y, moved = ImGui::GetCursorScreenPos().y - from;
          CHECK(std::ceil(drawn + gap) == said);
          CHECK(moved <= said && moved > said - 2.0f);
          CHECK(ImGui::GetItemRectMax().x <= ImGui::GetCurrentWindow()->WorkRect.Max.x + 1.0f);   // never past the edge
        }
      });
      // a list and two texts below it fill the page and do not make it scroll
      for (int i = 0; i < 3; ++i)
        frame(display, [&] {
          SetupWindow window("Fills", look);
          ImGui::BeginChild("list", ImVec2(0, setup_list_height(setup_text_height(many) + setup_text_height(word))), ImGuiChildFlags_Borders);
          ImGui::EndChild();
          setup_text(many);
          setup_text(word);
        });
      const ImGuiWindow* const page = child_of("Fills", "page");
      CHECK(page && page->ScrollMax.y == 0.0f);
      CHECK(page && page->InnerRect.Max.y - page->DC.CursorMaxPos.y < 2.0f * ImGui::GetStyle().ItemSpacing.y * layout_scale(display) + 3.0f);
    }
}

static void test_beside_or_below() {
  const ImVec2 display = kDisplays[0];
  frame(display, [&] {
    SetupWindow window("Beside", look_for(display, TextSize::Normal));
    const auto row = [] { return ImGui::GetItemRectMin().y; };
    setup_button("One");
    const float first = row(), left = ImGui::GetItemRectMin().x, width = ImGui::GetItemRectSize().x;
    CHECK(width == setup_button_width("One") && width == 120.0f * layout_scale(display));   // the menu's least width
    ImGui::SameLine();
    setup_text("fits beside it");
    CHECK(row() < first + ImGui::GetFrameHeight() && ImGui::GetItemRectMin().x > left);
    setup_button("Two");
    const float second = row();
    ImGui::SameLine();
    setup_text("A sentence that is far too long for what is left of the line. " + std::string(200, 'x'));
    CHECK(row() >= second + ImGui::GetFrameHeight() && ImGui::GetItemRectMin().x == left);
    float last = 0.0f;
    int rows = 0;
    for (int i = 0; i < 12; ++i) {
      if (i) ImGui::SameLine();
      setup_button(("Button number " + std::to_string(i)).c_str());
      CHECK(ImGui::GetItemRectMax().x <= ImGui::GetCurrentWindow()->WorkRect.Max.x);
      if (row() > last) ++rows;
      last = row();
    }
    CHECK(rows > 1);
    // the button of a list's row stays in the list, however long its text is
    const float edge = ImGui::GetCurrentWindow()->WorkRect.Max.x;
    for (const std::string& text : {std::string("short"), std::string(400, 'x')}) {
      ImGui::PushID(text.c_str());
      CHECK(!setup_list_row(text, "Remove"));
      CHECK(ImGui::GetItemRectMax().x <= edge && ImGui::GetItemRectSize().x > ImGui::CalcTextSize("Remove").x);
      ImGui::PopID();
    }
  });
}

static void test_focus() {
  ImGuiContext& g = *ImGui::GetCurrentContext();
  const ImVec2 display = kDisplays[0];
  for (int want = 0; want < 4; ++want) {   // two in the page, two in the foot, the third of all disabled
    bool pending = true;
    ImGuiID ids[4] = {};
    const auto draw = [&] {
      SetupLook look = look_for(display, TextSize::Normal, want);
      look.take_focus = pending;
      SetupWindow window("Focus", look);
      for (int i = 0; i < 4; ++i) {
        if (i == 2) setup_foot();
        ImGui::BeginDisabled(i == 2);
        if (i == want) setup_focus(pending);
        setup_button(std::to_string(i).c_str());
        ids[i] = ImGui::GetItemID();
        ImGui::EndDisabled();
      }
    };
    for (int i = 0; i < 3; ++i) frame(display, draw);
    CHECK(!pending);
    CHECK(g.NavId == ids[want == 2 ? 3 : want]);
    CHECK(g.NavCursorVisible);
    // the outline is in the picture, in the accent colour
    testhost::Canvas canvas((int)display.x, (int)display.y);
    canvas.render(ImGui::GetDrawData());
    int accent = 0;
    for (const uint32_t p : canvas.pixels()) accent += p == ImGui::ColorConvertFloat4ToU32(Theme().accent) ? 1 : 0;
    CHECK(accent > 200);
  }
}

static void test_tones() {
  const Theme t;
  const struct { Tone tone; ImVec4 colour; } all[] = {
      {Tone::Normal, t.text}, {Tone::Dim, t.dim}, {Tone::Marker, t.marker}, {Tone::Good, t.good}, {Tone::Bad, t.bad}};
  frame(kDisplays[0], [&] {
    SetupWindow window("Tones", look_for(kDisplays[0], TextSize::Normal));
    for (const auto& one : all) {
      const ImDrawList* const dl = ImGui::GetWindowDrawList();
      const int from = dl->VtxBuffer.Size;
      setup_text("Words", one.tone);
      CHECK(dl->VtxBuffer.Size > from && dl->VtxBuffer[from].col == ImGui::ColorConvertFloat4ToU32(one.colour));
    }
  });
}

// A colour the page has pushed stays under the plain tone, and gives way to any other.
static void test_pushed_colour() {
  const ImU32 pushed = IM_COL32(1, 2, 3, 255);
  frame(kDisplays[0], [&] {
    SetupWindow window("Pushed", look_for(kDisplays[0], TextSize::Normal));
    const ImDrawList* const dl = ImGui::GetWindowDrawList();
    const auto drawn = [&](const std::function<void()>& draw) {
      const int from = dl->VtxBuffer.Size;
      draw();
      return dl->VtxBuffer.Size > from ? dl->VtxBuffer[from].col : 0;
    };
    ImGui::PushStyleColor(ImGuiCol_Text, pushed);
    CHECK(drawn([] { setup_text("Words"); }) == pushed);
    CHECK(drawn([] { setup_line("Words"); }) == pushed);
    CHECK(drawn([] { setup_text("Words", Tone::Bad); }) == ImGui::ColorConvertFloat4ToU32(Theme().bad));
    ImGui::PopStyleColor();
    CHECK(drawn([] { setup_text("Words"); }) == ImGui::ColorConvertFloat4ToU32(Theme().text));
    for (const std::string& text : {std::string(), std::string("a\nb"), std::string(500, 'x')}) {   // always one line
      setup_line(text, Tone::Dim);
      CHECK(ImGui::GetItemRectSize().y == ImGui::GetTextLineHeight() && ImGui::GetItemRectMax().x <= ImGui::GetCurrentWindow()->WorkRect.Max.x);
    }
  });
}

// The two colours of its own, the menu's left alone, and none of it outside.
static void test_background_and_field() {
  const Theme t;
  const auto same = [](const ImVec4& a, const ImVec4& b) { return std::memcmp(&a, &b, sizeof a) == 0; };
  char text[8] = "";
  frame(kDisplays[0], [&] {
    const ImVec4 bg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg], field = ImGui::GetStyle().Colors[ImGuiCol_FrameBg];
    {
      SetupWindow window("Field", look_for(kDisplays[0], TextSize::Normal));
      const ImGuiStyle& style = ImGui::GetStyle();
      CHECK(same(style.Colors[ImGuiCol_WindowBg], t.setup_bg) && !same(t.setup_bg, t.window_bg));
      const ImDrawList* const dl = ImGui::GetWindowDrawList();
      const int from = dl->VtxBuffer.Size;
      setup_input("##field", text, sizeof text);
      CHECK(dl->VtxBuffer[from].col == ImGui::ColorConvertFloat4ToU32(t.setup_field));
      const ImU32 border = ImGui::ColorConvertFloat4ToU32(t.border_col);
      CHECK(std::any_of(dl->VtxBuffer.begin() + from, dl->VtxBuffer.end(), [&](const ImDrawVert& v) { return v.col == border; }));
      CHECK(same(style.Colors[ImGuiCol_FrameBg], t.frame_bg) && same(style.Colors[ImGuiCol_Button], t.frame_bg) && style.FrameBorderSize == 0.0f);
    }
    CHECK(same(ImGui::GetStyle().Colors[ImGuiCol_WindowBg], bg) && same(ImGui::GetStyle().Colors[ImGuiCol_FrameBg], field));
  });
  // solid, also for a host whose colour is see-through, and over a white screen
  for (int i = 0; i < 2; ++i)
    frame(kDisplays[0], [&] {
      ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), kDisplays[0], IM_COL32_WHITE);
      SetupLook look = look_for(kDisplays[0], TextSize::Normal);
      look.theme.setup_bg.w = 0.3f;
      SetupWindow window("Solid", look);
    });
  testhost::Canvas canvas((int)kDisplays[0].x, (int)kDisplays[0].y);
  canvas.render(ImGui::GetDrawData());
  CHECK(canvas.pixels()[(size_t)canvas.width() * (canvas.height() / 2) + canvas.width() / 2] == ImGui::ColorConvertFloat4ToU32(t.setup_bg));
}

// A line in the foot that goes from one line to two and back: after the first time the page stands still and nothing is cut.
static void test_foot_that_changes() {
  for (const ImVec2 display : {kDisplays[0], kDisplays[1], kDisplays[2], kDisplays[3]})
    for (const TextSize size : kTextSizes) {
      bool pending = true, seen = true;
      const auto draw = [&](bool two, int page) {
        SetupLook look = look_for(display, size, page);
        look.take_focus = pending;
        SetupWindow window("Changing", look);
        setup_text("A page.");
        setup_foot();
        setup_text(two ? "one\ntwo" : "one");
        setup_focus(pending);
        setup_button("Cancel");
        seen = ImGui::GetCurrentWindow()->ClipRect.Contains(ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()));
      };
      const auto room = [] {
        const ImGuiWindow* const page = child_of("Changing", "page");
        return page ? page->Size.y : 0.0f;
      };
      for (int i = 0; i < 3; ++i) frame(display, [&] { draw(true, 0); });
      const float with_two = room();
      int cut = 0, moved = 0;
      for (int i = 0; i < 24; ++i) {
        frame(display, [&] { draw(i / 3 % 2 == 0, 0); });
        cut += seen ? 0 : 1;
        moved += room() == with_two ? 0 : 1;
      }
      CHECK(cut == 0 && moved == 0);
      // the page comes up anew with one line, where it had two until then: its room is that of one line
      for (int i = 0; i < 2; ++i) frame(display, [&] { draw(true, 0); });
      pending = true;
      for (int i = 0; i < 2; ++i) frame(display, [&] { draw(false, 0); });
      CHECK(room() > with_two && seen);
    }
  // however much the foot takes, some lines of the page stay
  for (int i = 0; i < 3; ++i)
    frame(kDisplays[0], [&] {
      SetupWindow window("Tall", look_for(kDisplays[0], TextSize::Normal));
      setup_text("A page.");
      setup_foot();
      for (int line = 0; line < 60; ++line) setup_text("A line of the foot.");
    });
  const ImGuiWindow *const page = child_of("Tall", "page"), *const foot = child_of("Tall", "foot");
  CHECK(page && page->Size.y >= 3.0f * page->FontRefSize);
  CHECK(foot && foot->ScrollMax.y > 0.0f && foot->Rect().Max.y <= foot->RootWindow->Rect().Max.y);
}

// A page of text alone, higher than its room: read with the pad and the keyboard. And one that never takes the cursor can scroll.
static void test_text_page_scrolls() {
  const ImVec2 display = kDisplays[0];
  ImGuiIO& io = ImGui::GetIO();
  bool pending = true, with_button = false;
  const auto draw = [&] {
    SetupLook look = look_for(display, TextSize::Large, with_button ? 1 : 0);
    look.take_focus = pending;
    SetupWindow window("Long", look);
    if (with_button) setup_button("In the page");
    for (int i = 0; i < 80; ++i) setup_text("A line.");
    setup_foot();
    setup_focus(pending);
    setup_button("Back");
  };
  const auto frames = [&](int n) { for (int i = 0; i < n; ++i) frame(display, draw); };
  const auto at = [&](float* most = nullptr) {
    const ImGuiWindow* const page = child_of("Long", "page");
    if (page && most) *most = page->ScrollMax.y;
    return page ? page->Scroll.y : -1.0f;
  };
  frames(4);
  CHECK(at() == 0.0f);
  for (const std::pair<ImGuiKey, ImGuiKey>& keys : {std::pair{ImGuiKey_DownArrow, ImGuiKey_UpArrow}, std::pair{ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadDpadUp},
                                                    std::pair{ImGuiKey_GamepadLStickDown, ImGuiKey_GamepadLStickUp}}) {
    const auto hold = [&](ImGuiKey key, int n) {
      io.AddKeyAnalogEvent(key, true, 1.0f);
      frames(n);
      io.AddKeyAnalogEvent(key, false, 0.0f);
      frames(2);
    };
    float most = 0.0f;
    hold(keys.first, 5);
    const float some = at(&most);
    CHECK(some > 0.0f && some < most);
    hold(keys.first, 400);
    CHECK(at(&most) == most);
    hold(keys.second, 400);
    CHECK(at() == 0.0f);
  }
  pending = true;
  with_button = true;   // up and down are the cursor's there
  frames(4);
  io.AddKeyEvent(ImGuiKey_DownArrow, true);
  frames(5);
  io.AddKeyEvent(ImGuiKey_DownArrow, false);
  frames(2);
  CHECK(at() == 0.0f);

  const auto never_asks = [&](int page) {
    SetupLook look = look_for(display, TextSize::Large, page);
    look.take_focus = true;
    SetupWindow window("Long", look);
    for (int i = 0; i < 80; ++i) setup_text("A line.");
  };
  for (int i = 0; i < 3; ++i) frame(display, [&] { never_asks(2); });
  CHECK(at() == 0.0f);
  ImGui::SetScrollY(child_of("Long", "page"), 100.0f);
  for (int i = 0; i < 3; ++i) frame(display, [&] { never_asks(2); });
  CHECK(at() == 100.0f);
}

// A state without a foot between two that have one: the buttons are whole in the first picture of the next one, whether the page is
// said to come up anew with each state or not. A page that never has a foot has all the room there is.
static void test_state_without_foot() {
  for (const ImVec2 display : {kDisplays[0], kDisplays[1], kDisplays[2], kDisplays[3]})
    for (const TextSize size : kTextSizes)
      for (const bool anew : {false, true}) {
        bool seen = true;
        const auto draw = [&](const char* title, bool with_foot, bool first) {
          SetupLook look = look_for(display, size);
          look.take_focus = first && anew;
          SetupWindow window(title, look);
          setup_text("A page.");
          if (!with_foot) return;
          setup_foot();
          setup_button("Restart now");
          seen = ImGui::GetCurrentWindow()->ClipRect.Contains(ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()));
        };
        for (int i = 0; i < 3; ++i) frame(display, [&] { draw("Footless", true, i == 0); });
        for (int i = 0; i < 3; ++i) frame(display, [&] { draw("Footless", false, i == 0); });
        for (int i = 0; i < 3; ++i) {
          frame(display, [&] { draw("Footless", true, i == 0); });
          CHECK(seen);
        }
        for (int i = 0; i < 4; ++i) frame(display, [&] { draw("Never", false, i == 0); });
        const ImGuiWindow* const page = child_of("Never", "page");
        CHECK(page && page->Size.y >= page->RootWindow->WorkRect.GetHeight() - page->FontRefSize);
      }
}

// take_focus alone brings the window before another; a host's scale for all text counts for its size; a bar without an end moves.
static void test_small_things() {
  const ImVec2 display = kDisplays[0];
  const auto other = [] {
    ImGui::Begin("Another");
    ImGui::Button("Press");
    ImGui::End();
  };
  SetupLook look = look_for(display, TextSize::Normal);
  for (int i = 0; i < 2; ++i) frame(display, [&] { SetupWindow window("Before", look); });
  ImGui::SetWindowFocus("Another");
  for (int i = 0; i < 2; ++i)
    frame(display, [&] {
      { SetupWindow window("Before", look); }
      if (i == 0) ImGui::SetNextWindowFocus();
      other();
    });
  const ImGuiContext& g = *ImGui::GetCurrentContext();
  CHECK(g.NavWindow && std::strcmp(g.NavWindow->RootWindow->Name, "Another") == 0);
  look.take_focus = true;
  frame(display, [&] {
    { SetupWindow window("Before", look); }
    other();
  });
  CHECK(g.NavWindow && std::strcmp(g.NavWindow->RootWindow->Name, "Before") == 0);

  ImGui::GetStyle().FontScaleMain = 1.5f;
  look.take_focus = false;
  float px = 0.0f;
  frame(display, [&] {
    SetupWindow window("Scaled", look);
    px = ImGui::GetFontSize();
  });
  CHECK(px == 24.0f && setup_window_size(look).x == std::min(48.0f * px, display.x - 2.0f * look.theme.margin * layout_scale(display)));
  ImGui::GetStyle().FontScaleMain = 1.0f;

  std::vector<float> places[2];
  for (auto& place : places) {
    frame(display, [&] {
      SetupWindow window("Busy", look);
      const ImDrawList* const dl = ImGui::GetWindowDrawList();
      const int from = dl->VtxBuffer.Size;
      setup_progress(-1.0f, "working...");
      for (int i = from; i < dl->VtxBuffer.Size; ++i) place.push_back(dl->VtxBuffer[i].pos.x);
    });
    for (int i = 0; i < 10; ++i) frame(display, [] {});
  }
  CHECK(!places[0].empty() && places[0] != places[1]);
}

// Hosts that forget the cursor. A page of a few items, a foot with "One", "Two" and "Three"; each test changes what it needs.
struct Forgetful {
  const char* title;
  bool pending = true, clears = false;      // clears: take_focus for one picture only, as if setup_focus had been called
  int page = 0;
  bool path = false, list = false, combo = false, first = true, first_enabled = true, buttons = true, long_text = false;
  bool in_page = false, asks = false;       // asks: setup_focus before "Two"
  char typed[64] = "";
  std::string pressed;
  ImGuiID one = 0, two = 0, three = 0, at_path = 0, at_combo = 0, at_page = 0;
  ImVec2 at_two = ImVec2(0, 0);
  ImVec2 display = kDisplays[0];

  void draw() {
    SetupLook look = look_for(display, TextSize::Normal, page);
    look.take_focus = pending;
    if (clears) pending = false;
    SetupWindow window(title, look);
    if (in_page) {
      setup_button("In the page");
      at_page = ImGui::GetItemID();
    }
    if (path) {
      setup_input("##path", typed, sizeof typed);
      at_path = ImGui::GetItemID();
    }
    if (combo) {
      if (ImGui::BeginCombo("##combo", "a")) {
        for (const char* word : {"a", "b", "c"})
          if (ImGui::Selectable(word)) pressed += word;
        ImGui::EndCombo();
      }
      at_combo = ImGui::GetItemID();
    }
    if (list) {
      if (ImGui::BeginChild("##list", ImVec2(0, 100), ImGuiChildFlags_Borders)) ImGui::Text("in it");
      ImGui::EndChild();
    }
    if (long_text)
      for (int i = 0; i < 80; ++i) setup_text("A line.");
    setup_foot();
    if (!buttons) return;
    const auto button = [&](const char* label, ImGuiID& id) {
      if (setup_button(label)) pressed += label;
      id = ImGui::GetItemID();
      ImGui::SameLine();
    };
    ImGui::BeginDisabled(!first_enabled);
    if (first) button("One", one);
    ImGui::EndDisabled();
    if (asks) setup_focus(pending);
    button("Two", two);
    at_two = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()).GetCenter();
    button("Three", three);
  }
  void frames(int n) {
    for (int i = 0; i < n; ++i) frame(display, [&] { draw(); });
  }
  void key(ImGuiKey k, int held = 2) {
    ImGui::GetIO().AddKeyEvent(k, true);
    frames(held);
    ImGui::GetIO().AddKeyEvent(k, false);
    frames(2);
  }
  // Where the cursor is, if it shows.
  ImGuiID cursor() const {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    return g.NavCursorVisible ? g.NavId : 0;
  }
  float scrolled() const {
    const ImGuiWindow* const w = child_of(title, "page");
    return w ? w->Scroll.y : -1.0f;
  }
};

// Nobody says where the cursor goes: every button is reached with keys and pad, whichever way the host asks for the focus.
static void test_forgotten_cursor() {
  int n = 0;
  const char* const titles[] = {"Forgot 0", "Forgot 1", "Forgot 2"};
  for (const std::pair<bool, bool>& ask : {std::pair{true, false}, std::pair{true, true}, std::pair{false, false}}) {   // always, once, never
    Forgetful host{titles[n++]};
    host.pending = ask.first;
    host.clears = ask.second;
    host.in_page = host.list = true;   // the foot is first, not the page
    host.frames(4);
    CHECK(host.cursor() == host.one);
    host.key(ImGuiKey_RightArrow);
    CHECK(host.cursor() == host.two);
    host.key(ImGuiKey_Enter);
    CHECK(host.pressed == "Two");
    host.key(ImGuiKey_GamepadDpadRight);
    host.key(ImGuiKey_GamepadFaceDown);
    CHECK(host.pressed == "TwoThree");
    host.frames(30);
    CHECK(host.cursor() == host.three);   // once: it stays where the player put it
    // the next page, forgotten as well
    host.page = 1;
    if (ask.first) host.pending = true;
    host.frames(4);
    CHECK(host.cursor() == host.one);
    // Escape is ImGui's and takes the cursor away; the library does not bring it back, the arrows do
    host.key(ImGuiKey_Escape);
    host.frames(10);
    CHECK(ImGui::GetCurrentContext()->NavId == 0);
    host.key(ImGuiKey_RightArrow);
    host.pressed.clear();
    host.key(ImGuiKey_Enter);
    CHECK(host.cursor() != 0);
  }
}

static void test_forgotten_cursor_first_item() {
  Forgetful host{"First item"};   // nothing in the foot yet, then a disabled button first in it
  host.buttons = false;
  host.path = true;
  host.frames(4);
  CHECK(host.cursor() == host.at_path && ImGui::GetCurrentContext()->ActiveId == 0);   // there, and not typing by itself
  Forgetful other{"Disabled first"};
  other.first_enabled = false;
  other.frames(4);
  CHECK(other.cursor() == other.two);
  Forgetful late{"Late buttons"};   // as while something is asked for: no item at all
  late.buttons = false;
  late.frames(10);
  CHECK(late.cursor() == 0);
  late.buttons = true;
  late.frames(4);
  CHECK(late.cursor() == late.one);
}

// setup_focus wins, from the first picture on and also when it comes later; the net is not seen in between.
static void test_hosts_own_focus_wins() {
  for (const int later : {0, 1, 2, 5}) {
    Forgetful host{later == 0 ? "Wins 0" : later == 1 ? "Wins 1" : later == 2 ? "Wins 2" : "Wins 5"};
    host.in_page = true;
    host.frames(later);
    host.asks = true;
    bool first_had_it = false;
    for (int i = 0; i < 6; ++i) {
      host.frames(1);
      first_had_it = first_had_it || (i > 0 && host.cursor() == host.one);
    }
    CHECK(!first_had_it && !host.pending && host.cursor() == host.two);
  }
}

static void test_cursor_does_not_jump() {
  ImGuiIO& io = ImGui::GetIO();
  const ImGuiContext& g = *ImGui::GetCurrentContext();
  {   // typing, while the host goes on asking for the focus
    Forgetful host{"Typing"};
    host.path = true;
    host.frames(4);
    host.key(ImGuiKey_UpArrow);
    CHECK(host.cursor() == host.at_path);
    host.key(ImGuiKey_Enter);
    CHECK(g.ActiveId == host.at_path);
    for (const char* c = "some path"; *c; ++c) {
      io.AddInputCharacter((unsigned)*c);
      host.frames(3);
    }
    host.first = false;   // something else on the page changes meanwhile
    host.frames(5);
    CHECK(g.ActiveId == host.at_path && g.NavId == host.at_path);
    CHECK(std::strcmp(host.typed, "some path") == 0);
    host.key(ImGuiKey_Escape);
  }
  {   // the stick scrolls the page, and so do up and down where the page has nothing for the cursor
    Forgetful host{"Scrolling"};
    host.long_text = true;
    host.frames(4);
    CHECK(host.scrolled() == 0.0f && host.cursor() == host.one);
    for (const ImGuiKey key : {ImGuiKey_GamepadLStickDown, ImGuiKey_DownArrow}) {
      const float from = host.scrolled();
      io.AddKeyAnalogEvent(key, true, 1.0f);
      host.frames(10);
      io.AddKeyAnalogEvent(key, false, 0.0f);
      host.frames(3);
      const float to = host.scrolled();
      CHECK(to > from && host.cursor() == host.one);
      host.frames(10);
      CHECK(host.scrolled() == to);
    }
  }
  {   // the button under the cursor is disabled: the cursor stays; it goes: the first one that can be pressed, and the page stays
    Forgetful host{"Goes away"};
    host.long_text = true;
    host.frames(4);
    host.first_enabled = false;
    host.frames(10);
    CHECK(host.cursor() == host.one);
    host.key(ImGuiKey_RightArrow);
    CHECK(host.cursor() == host.two);
    host.key(ImGuiKey_LeftArrow);
    host.first_enabled = true;
    host.frames(2);
    host.key(ImGuiKey_LeftArrow);
    CHECK(host.cursor() == host.one);
    host.first = false;
    host.frames(5);
    CHECK(host.cursor() == host.two && host.scrolled() == 0.0f);
    host.key(ImGuiKey_RightArrow);
    host.first = true;
    host.frames(10);
    CHECK(host.cursor() == host.three);   // and only once
  }
  {   // minimised: nothing is drawn, and nothing moves
    Forgetful host{"Minimised"};
    host.frames(4);
    host.key(ImGuiKey_RightArrow);
    host.display = ImVec2(0, 0);
    host.frames(5);
    host.display = kDisplays[0];
    host.frames(5);
    CHECK(host.cursor() == host.two);
  }
}

static void test_popup_keeps_its_focus() {
  const ImGuiContext& g = *ImGui::GetCurrentContext();
  Forgetful host{"Pop-up"};
  host.combo = true;
  host.frames(4);
  host.key(ImGuiKey_UpArrow);
  CHECK(host.cursor() == host.at_combo);
  host.key(ImGuiKey_Enter);
  host.frames(10);
  CHECK(g.OpenPopupStack.Size == 1 && g.NavWindow && (g.NavWindow->Flags & ImGuiWindowFlags_Popup));
  host.key(ImGuiKey_DownArrow);
  host.key(ImGuiKey_Enter);
  CHECK(host.pressed == "b" || host.pressed == "a");
  host.frames(3);
  CHECK(g.OpenPopupStack.Size == 0 && host.cursor() == host.at_combo);
}

// A click counts, whether or not anything has the cursor yet, and the cursor does not come between press and release.
static void test_mouse_without_cursor() {
  ImGuiIO& io = ImGui::GetIO();
  for (const int before : {1, 2, 3, 10}) {
    Forgetful host{before == 1 ? "Mouse 1" : before == 2 ? "Mouse 2" : before == 3 ? "Mouse 3" : "Mouse 10"};
    host.frames(1);
    io.AddMousePosEvent(host.at_two.x, host.at_two.y);
    host.frames(before);
    io.AddMouseButtonEvent(0, true);
    host.frames(3);
    io.AddMouseButtonEvent(0, false);
    host.frames(3);
    CHECK(host.pressed == "Two");
    CHECK(ImGui::GetCurrentContext()->NavId == host.two);
    io.AddMousePosEvent(-1.0f, -1.0f);
    host.frames(2);
  }
}

// The net is for the window that has the focus: it takes none from another.
static void test_another_window_keeps_the_focus() {
  const ImGuiContext& g = *ImGui::GetCurrentContext();
  Forgetful host{"Behind"};
  host.pending = false;
  const auto draw = [&](bool to_front) {
    host.draw();
    if (to_front) ImGui::SetNextWindowFocus();
    ImGui::Begin("In front");
    ImGui::Button("Press");
    ImGui::End();
  };
  frame(host.display, [&] { draw(true); });
  host.page = 1;
  for (int i = 0; i < 10; ++i) frame(host.display, [&] { draw(false); });
  CHECK(g.NavWindow && std::strcmp(g.NavWindow->RootWindow->Name, "In front") == 0);
}

int main() {
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
  io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
  ImGui::StyleColorsDark();
  g_fonts = add_fonts(*io.Fonts);
  unsigned char* px = nullptr;
  int w = 0, h = 0;
  io.Fonts->GetTexDataAsRGBA32(&px, &w, &h);
  test_style_restored();
  test_window_size();
  test_text_heights();
  test_beside_or_below();
  test_tones();
  test_pushed_colour();
  test_background_and_field();
  test_focus();
  test_foot_that_changes();
  test_text_page_scrolls();
  test_state_without_foot();
  test_small_things();
  test_buttons_in_sight();
  test_host_style_does_not_show();
  test_forgotten_cursor();
  test_forgotten_cursor_first_item();
  test_hosts_own_focus_wins();
  test_cursor_does_not_jump();
  test_popup_keeps_its_focus();
  test_mouse_without_cursor();
  test_another_window_keeps_the_focus();
  ImGui::DestroyContext();
  std::printf("%d checks, %d failed\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
