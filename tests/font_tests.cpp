// The library's own font: the sizes add_fonts makes, what it leaves to the host, and how tall the letters come out.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h"
#include "ports_menu/fonts.h"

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

static const std::vector<float> kWanted = {15, 16, 18, 22, 23, 27, 30, 33, 40, 45, 50, 62, 76};

// Everything the font is cut down to (tools/make_font.sh).
static std::vector<ImWchar> letters() {
  std::vector<ImWchar> all = {0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026};
  for (int c = 0x20; c <= 0xFF; ++c)
    if (c < 0x7F || c > 0x9F) all.push_back((ImWchar)c);
  return all;
}

static bool build(ImFontAtlas& atlas) {
  unsigned char* pixels = nullptr;
  int w = 0, h = 0;
  atlas.GetTexDataAsRGBA32(&pixels, &w, &h);
  return pixels && w > 0 && h > 0;
}

// How far a letter with a flat top reaches over the baseline, in pixels with a fraction: the top row counts for as much as its
// strongest pixel covers. (Up and down a letter always starts on a whole pixel, at the baseline.)
static float letter_height(ImFont* font, ImWchar letter) {
  ImFontBaked* const baked = font->GetFontBaked(font->LegacySize);
  const ImFontGlyph* const g = baked->FindGlyphNoFallback(letter);
  ImTextureData* const tex = font->OwnerAtlas->TexData;
  if (!g || !tex) return 0.0f;
  const int x0 = (int)std::lround(g->U0 * tex->Width), x1 = (int)std::lround(g->U1 * tex->Width), y0 = (int)std::lround(g->V0 * tex->Height);
  int top = 0;
  for (int x = x0; x < x1; ++x) top = std::max(top, (int)((unsigned char*)tex->GetPixelsAt(x, y0))[tex->BytesPerPixel - 1]);
  return baked->Ascent - g->Y0 - 1.0f + top / 255.0f;
}

static void test_sizes() {
  ImFontAtlas atlas;
  std::vector<std::pair<ImFont*, float>> after;
  FontOptions options;
  options.after_each = [&](ImFontAtlas& a, ImFont* font, float px) {
    CHECK(&a == &atlas && a.Fonts.back() == font);
    after.push_back({font, px});
  };
  const std::vector<ImFont*> fonts = add_fonts(atlas, options);
  CHECK(fonts.size() == kWanted.size() && after.size() == kWanted.size() && atlas.Fonts.Size == (int)kWanted.size());
  for (size_t i = 0; i < fonts.size() && i < kWanted.size(); ++i) {
    CHECK(fonts[i]->LegacySize == kWanted[i]);
    CHECK(i < after.size() && after[i].first == fonts[i] && after[i].second == kWanted[i]);
  }

  struct { float w, h; int normal, large, larger; } const table[] = {{1280, 720, 15, 22, 27},  {1280, 800, 16, 22, 27},  {1600, 900, 18, 27, 33},
                                                                     {1920, 1080, 23, 33, 40}, {2560, 1440, 30, 40, 50}, {3840, 2160, 45, 62, 76}};
  for (const auto& t : table) {
    const auto px = [&](TextSize size) { return (int)pick_font(fonts.data(), (int)fonts.size(), ImVec2(t.w, t.h), size)->LegacySize; };
    CHECK(px(TextSize::Normal) == t.normal && px(TextSize::Large) == t.large && px(TextSize::Larger) == t.larger);
  }
}

static void test_words() {
  CHECK(text_size_of("large") == TextSize::Large && text_size_of("larger") == TextSize::Larger);
  for (const char* word : {"normal", "", "Large", "largest", "x"}) CHECK(text_size_of(word) == TextSize::Normal);
}

// The atlas stays the host's: nothing is built or handed to a renderer, the host's font stays first, and all of it can be used.
static void test_atlas_is_the_hosts() {
  ImFontAtlas atlas;
  ImFont* const own = atlas.AddFontDefault();
  const std::vector<ImFont*> first = add_fonts(atlas);
  CHECK(atlas.Fonts[0] == own && !atlas.TexIsBuilt && !atlas.Locked);
  for (const ImTextureData* tex : atlas.TexList) CHECK(tex->TexID == ImTextureID_Invalid && tex->Status != ImTextureStatus_OK);
  // a second time: another set, and the first one is still good
  const std::vector<ImFont*> second = add_fonts(atlas);
  CHECK(second.size() == first.size() && atlas.Fonts.Size == 1 + 2 * (int)first.size());
  CHECK(build(atlas));
  for (const auto* set : {&first, &second})
    for (ImFont* font : *set) {
      int missing = 0, empty = 0;
      for (const ImWchar c : letters()) {
        const ImFontGlyph* const g = font->GetFontBaked(font->LegacySize)->FindGlyphNoFallback(c);
        missing += g == nullptr;
        empty += g != nullptr && !g->Visible && c != 0x20 && c != 0xA0 && c != 0xAD;   // the spaces and the soft hyphen
      }
      CHECK(missing == 0 && empty == 0);
    }
  CHECK(second[4]->CalcTextSizeA(23.0f, FLT_MAX, 0.0f, "Frame rate").x == first[4]->CalcTextSizeA(23.0f, FLT_MAX, 0.0f, "Frame rate").x);
}

// A host's own face goes into each size through after_each, and what is then added is in that size alone.
static void test_merging() {
  ImFontAtlas atlas;
  FontOptions options;
  static const ImWchar kOne[] = {0x2021, 0x2021, 0};   // not among the letters the library bakes
  options.after_each = [&](ImFontAtlas& a, ImFont* font, float px) {
    ImFontConfig config;
    config.MergeMode = true;
    config.DstFont = font;
    config.SizePixels = px;
    config.GlyphRanges = kOne;
    a.AddFontDefault(&config);
  };
  const std::vector<ImFont*> fonts = add_fonts(atlas, options);
  CHECK(atlas.Fonts.Size == (int)kWanted.size() && build(atlas));
  for (ImFont* font : fonts) CHECK(font->Sources.Size == 2 && font->LegacySize == font->Sources[1]->SizePixels);
}

// The three pairs of numbers a rasteriser may take the line's height from are the same (tools/make_font.sh).
static void test_line_in_the_font() {
  ImFontAtlas atlas;
  const std::vector<ImFont*> fonts = add_fonts(atlas);
  for (ImFont* font : fonts) {
    const unsigned char* const ttf = (const unsigned char*)font->Sources[0]->FontData;
    const auto number = [&](size_t at) { return (int)(short)(ttf[at] << 8 | ttf[at + 1]); };
    const auto table = [&](const char* tag) {
      for (size_t i = 0; i < (size_t)number(4); ++i)
        if (const unsigned char* e = ttf + 12 + 16 * i; std::memcmp(e, tag, 4) == 0) return (size_t)e[8] << 24 | (size_t)e[9] << 16 | (size_t)e[10] << 8 | e[11];
      return (size_t)0;
    };
    const size_t hhea = table("hhea"), os2 = table("OS/2");
    CHECK(hhea && os2);
    if (!hhea || !os2) return;
    CHECK(number(hhea + 4) == 941 && number(hhea + 6) == -248 && number(hhea + 8) == 0);   // ascent, descent, line gap
    CHECK(number(os2 + 68) == 941 && number(os2 + 70) == -248 && number(os2 + 72) == 0);   // the same, "typo"
    CHECK(number(os2 + 74) == 941 && number(os2 + 76) == 248);                             // "win", without a sign
  }
}

// The letters are as tall as Roboto Medium's at the same size, and the line, with the baseline in it, is as high as its: the
// shares are Roboto Medium's own (1082, 1456 and 1900 of 2400). A font file with other letters or
// another line fails here (tools/make_font.sh makes it).
static void test_letter_height() {
  ImFontAtlas atlas;
  const std::vector<ImFont*> fonts = add_fonts(atlas);
  CHECK(build(atlas));
  for (ImFont* font : fonts) {
    const float px = font->LegacySize;
    const float small = letter_height(font, 'x'), capital = letter_height(font, 'E');
    const bool as_tall = std::fabs(small - px * 1082.0f / 2400.0f) < 0.1f + 0.002f * px && std::fabs(capital - px * 1456.0f / 2400.0f) < 0.1f + 0.008f * px;
    if (!as_tall) std::printf("at %.0f px: small letters %.2f, capitals %.2f\n", px, small, capital);
    CHECK(as_tall);
    const ImFontBaked* const baked = font->GetFontBaked(px);
    CHECK(baked->Size == px && baked->Ascent == std::ceil(px * 1900.0f / 2400.0f));
    CHECK(font->CalcTextSizeA(px, FLT_MAX, 0.0f, "one\ntwo").y == 2.0f * px);
  }
  // and text is about as wide as in Roboto Medium at every size (these two at 23 pixels: 249 and 295), the digits all alike, so
  // that a count does not move while it runs
  for (ImFont* font : fonts) {
    const float px = font->LegacySize;
    const auto width = [&](const char* text) { return font->CalcTextSizeA(px, FLT_MAX, 0.0f, text).x; };
    CHECK(std::fabs(width("Auto (no tearing, no waiting)") / px - 249.0f / 23.0f) < 0.12f);
    CHECK(std::fabs(width("Check for a newer version at start") / px - 295.0f / 23.0f) < 0.12f);
    int other = 0;
    for (const char* digit : {"1", "2", "3", "4", "5", "6", "7", "8", "9"}) other += width(digit) != width("0");
    CHECK(other == 0);
    CHECK(font->Sources[0]->OversampleH == 2 && font->Sources[0]->OversampleV == 1 && !font->Sources[0]->PixelSnapH);
  }
  // what the letters were measured at when the font was chosen
  CHECK(std::fabs(letter_height(fonts[4], 'x') - 10.4f) < 0.2f);
}

// The tail of a "g" and of a "|" may reach a little out of the line. Nothing of it is cut off: in a help text as long as its
// room, in names and values shortened with dots, in the list of choices, on a page that asks, in a list and in a notice.
static int letters_cut(ImFont* font, int* seen) {
  int cut = 0;
  ImFontBaked* const baked = font->GetFontBaked(font->LegacySize);
  for (const ImWchar letter : {ImWchar('g'), ImWchar('|')}) {
    const ImFontGlyph* const g = baked->FindGlyphNoFallback(letter);
    if (!g) return 1;
    const auto near_to = [](float a, float b) { return std::fabs(a - b) < 1e-5f; };
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
      for (const ImDrawCmd& cmd : list->CmdBuffer)
        for (unsigned i = 0; i + 5 < cmd.ElemCount; i += 3) {
          const ImDrawVert& a = list->VtxBuffer[(int)(cmd.VtxOffset + list->IdxBuffer[(int)(cmd.IdxOffset + i)])];       // its corners: top left
          const ImDrawVert& c = list->VtxBuffer[(int)(cmd.VtxOffset + list->IdxBuffer[(int)(cmd.IdxOffset + i + 2)])];   // and bottom right
          if (!near_to(a.uv.x, g->U0) || !near_to(a.uv.y, g->V0) || !near_to(c.uv.x, g->U1) || c.uv.y <= a.uv.y) continue;
          if (a.pos.y >= cmd.ClipRect.w) continue;   // a line that is not to be seen at all
          ++*seen;
          cut += !near_to(c.uv.y, g->V1) || c.pos.y > cmd.ClipRect.w;
        }
  }
  return cut;
}

static void test_nothing_is_cut() {
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  const std::vector<ImFont*> fonts = add_fonts(*io.Fonts);
  CHECK(build(*io.Fonts));
  const std::string many(200, 'g');
  for (ImFont* font : fonts) {
    // the window this size is the normal text of, or one a little lower
    const float height = std::max(720.0f, font->LegacySize * 48.0f);
    const ImVec2 display(height * 16.0f / 9.0f, height);
    for (const int lines : {2, 4, 6, 8}) {   // of help (it shows six at the most), each of them full of what reaches low
      std::string help = "g|";
      for (int i = 1; i < lines; ++i) help += "\ng|";
      Model model;
      model.add({"c", many, help, Kind::Choice, "a", {{"a", many}, {"b", "g|"}}, 0, 0, 1, "", When::Now, "s", "c", nullptr});
      Menu menu(model, nullptr, Hooks());
      menu.add_category("g|", [&] {
        return std::vector<Row>{Row::setting("c"), Row::open_page("g|", [&] {
                                  return std::make_unique<AskPage>("g|", "g|\ng|", std::vector<AskButton>{{"g|", nullptr}, {many, nullptr}});
                                })};
      });
      menu.add_page("List", std::make_unique<ListPage>("List", [] { return std::string("g|"); }, [&] {
        ListItem item, longer;
        item.title = item.second = "g|";
        item.detail = "g|\ng|";
        longer.title = longer.second = many;
        return std::vector<ListItem>{item, longer};
      }));
      double time = 0.0;
      const auto shown = [&] {
        int seen = 0, cut = 0;
        for (int i = 0; i < 4; ++i) {
          io.DisplaySize = display;
          io.DeltaTime = 1.0f / 60.0f;
          ImGui::NewFrame();
          Frame frame;
          frame.display = display;
          frame.font = font;
          frame.time = time += 0.1;
          menu.draw(frame);
          ImGui::Render();
          seen = 0;
          cut = letters_cut(font, &seen);
        }
        if (cut) std::printf("at %.0f px, %d lines of help: %d of %d letters are cut\n", font->LegacySize, lines, cut, seen);
        CHECK(seen > 0 && cut == 0);
      };
      menu.notice_keep(NoticeAt::BottomLeft, "g|", "g|\ng|");
      menu.notice_keep(NoticeAt::TopRight, "", "g|");
      menu.open();
      menu.nav(Nav::Right);
      shown();
      menu.nav(Nav::Accept);      // the list of choices
      shown();
      menu.nav(Nav::Back);
      menu.nav(Nav::Down);
      menu.nav(Nav::Accept);      // the page that asks
      shown();
      menu.open_at("List");
      shown();
    }
  }
}

// The tops of the lines in which this letter is seen, also a single pixel of it; the bottom of the box that cuts it in `box`.
static std::vector<float> lines_with(ImFont* font, ImWchar letter, float* box) {
  std::vector<float> tops;
  const ImFontGlyph* const g = font->GetFontBaked(font->LegacySize)->FindGlyphNoFallback(letter);
  if (!g) return tops;
  const auto near_to = [](float a, float b) { return std::fabs(a - b) < 1e-5f; };
  for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
    for (const ImDrawCmd& cmd : list->CmdBuffer)
      for (unsigned i = 0; i + 5 < cmd.ElemCount; i += 3) {
        const ImDrawVert& a = list->VtxBuffer[(int)(cmd.VtxOffset + list->IdxBuffer[(int)(cmd.IdxOffset + i)])];
        const ImDrawVert& c = list->VtxBuffer[(int)(cmd.VtxOffset + list->IdxBuffer[(int)(cmd.IdxOffset + i + 2)])];
        if (!near_to(a.uv.x, g->U0) || !near_to(a.uv.y, g->V0) || !near_to(c.uv.x, g->U1) || c.uv.y <= a.uv.y) continue;
        if (a.pos.y >= cmd.ClipRect.w) continue;
        const float top = a.pos.y - g->Y0;
        if (std::none_of(tops.begin(), tops.end(), [&](float t) { return std::fabs(t - top) < 0.5f; })) tops.push_back(top);
        *box = cmd.ClipRect.w;
      }
  return tops;
}

// A help text of more than six lines: the first six are seen, tails and all, and of the seventh nothing, however high its
// letters. With line breaks of its own, and wrapped.
static void test_help_ends_with_its_last_line() {
  ImGuiIO& io = ImGui::GetIO();
  const std::string high = "\xC3\x85\xC3\x89\xC3\x91\xC3\x82\xC3\x8A" "g";   // capitals with a ring, an acute, a tilde, two circumflexes
  std::string wrapped, typed = high;
  for (int i = 0; i < 300; ++i) wrapped += high + " ";
  for (int i = 1; i < 6; ++i) typed += "\n" + high;
  const struct { std::string help; size_t lines; } texts[] = {
      {typed, 6}, {typed + "\n" + high, 6}, {typed + "  \n\n" + high, 6}, {wrapped, 6}, {high + "\n\n" + high, 2}};
  for (int i = 0; i < io.Fonts->Fonts.Size; ++i) {
    ImFont* const font = io.Fonts->Fonts[i];
    const float height = std::max(720.0f, font->LegacySize * 48.0f);
    for (const auto& text : texts) {
      Model model;
      model.add({"c", "Row", text.help, Kind::Toggle, "false", {}, 0, 0, 1, "", When::Now, "s", "c", nullptr});
      Menu menu(model, nullptr, Hooks());
      menu.add_category("Page", [] { return std::vector<Row>{Row::setting("c")}; });
      menu.open();
      menu.nav(Nav::Right);
      for (int n = 0; n < 4; ++n) {
        io.DisplaySize = ImVec2(height * 16.0f / 9.0f, height);
        io.DeltaTime = 1.0f / 60.0f;
        ImGui::NewFrame();
        Frame frame;
        frame.display = io.DisplaySize;
        frame.font = font;
        frame.time = 0.1 * n;
        menu.draw(frame);
        ImGui::Render();
      }
      float box = 0.0f, other = 0.0f;
      const std::vector<float> low = lines_with(font, 'g', &other);
      for (const ImWchar letter : {ImWchar(0xC5), ImWchar(0xC9), ImWchar(0xD1), ImWchar(0xC2), ImWchar(0xCA)}) {
        const std::vector<float> tops = lines_with(font, letter, &box);
        if (tops.size() != text.lines) std::printf("at %.0f px: %d lines of help are seen, not %d\n", font->LegacySize, (int)tops.size(), (int)text.lines);
        CHECK(tops.size() == text.lines);
        for (const float top : tops) {
          CHECK(top + font->LegacySize <= box);
          CHECK(std::any_of(low.begin(), low.end(), [&](float l) { return std::fabs(l - top) < 0.5f; }));   // with its "g"
        }
      }
      int seen = 0;
      CHECK(letters_cut(font, &seen) == 0 && seen > 0);
    }
  }
}

int main() {
  ImGui::CreateContext();
  test_sizes();
  test_words();
  test_atlas_is_the_hosts();
  test_merging();
  test_line_in_the_font();
  test_letter_height();
  test_nothing_is_cut();
  test_help_ends_with_its_last_line();   // (with the fonts of the test before it)
  ImGui::DestroyContext();
  std::printf("%d checks, %d failed\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
