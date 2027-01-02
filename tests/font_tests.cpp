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

static const std::vector<float> kWanted = {12, 13, 14, 15, 16, 18, 19, 20, 22, 23, 25, 27, 30, 33, 37, 40, 45, 50, 62, 76};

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
    CHECK(std::count(after.begin(), after.end(), std::pair<ImFont*, float>(fonts[i], kWanted[i])) == 1);
  }
  CHECK(atlas.Fonts[0]->LegacySize == 15.0f);   // ImGui's default font in an empty atlas: not the smallest

  struct { float w, h; int tiny, small, normal, large; } const table[] = {
      {1280, 720, 12, 13, 15, 22},  {1280, 800, 12, 14, 16, 22}, {1600, 900, 13, 15, 18, 27}, {1920, 1080, 16, 19, 23, 33},
      {2560, 1440, 20, 25, 30, 40}, {3440, 1440, 20, 25, 30, 40}, {3840, 2160, 30, 37, 45, 62}};
  for (const auto& t : table) {
    const auto px = [&](TextSize size) { return (int)pick_font(fonts.data(), (int)fonts.size(), ImVec2(t.w, t.h), size)->LegacySize; };
    CHECK(px(TextSize::Tiny) == t.tiny && px(TextSize::Small) == t.small && px(TextSize::Normal) == t.normal && px(TextSize::Large) == t.large);
  }
}

static void test_words() {
  const std::pair<const char*, TextSize> words[] = {
      {"tiny", TextSize::Tiny}, {"small", TextSize::Small}, {"normal", TextSize::Normal}, {"large", TextSize::Large}};
  for (const auto& [word, size] : words) CHECK(text_size_of(word) == size && std::strcmp(text_size_word(size), word) == 0);
  CHECK(text_size_of("larger") == TextSize::Large && std::strcmp(text_size_word(text_size_of("larger")), "large") == 0);   // of older files
  // as somebody may have typed them
  CHECK(text_size_of("Large") == TextSize::Large && text_size_of("LARGE") == TextSize::Large && text_size_of("Larger") == TextSize::Large);
  CHECK(text_size_of("Tiny") == TextSize::Tiny && text_size_of("sMALL") == TextSize::Small && text_size_of("Normal") == TextSize::Normal);
  for (const char* word : {"", "largest", "smaller", "Largest", " tiny", "x"}) CHECK(text_size_of(word) == TextSize::Normal);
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
  CHECK(second[9]->CalcTextSizeA(23.0f, FLT_MAX, 0.0f, "Frame rate").x == first[9]->CalcTextSizeA(23.0f, FLT_MAX, 0.0f, "Frame rate").x);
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
  CHECK(fonts[9]->LegacySize == 23.0f && std::fabs(letter_height(fonts[9], 'x') - 10.4f) < 0.2f);
  // the smallest there is: under 5 pixels a small letter is hard to read
  CHECK(letter_height(fonts[0], 'x') > 5.0f);
}

// All the sizes in one texture that every graphics card takes.
static void test_atlas_size() {
  ImFontAtlas atlas;
  add_fonts(atlas);
  CHECK(build(atlas));
  CHECK(atlas.TexData->Width <= 2048 && atlas.TexData->Height <= 2048);
  std::printf("the atlas is %d x %d\n", atlas.TexData->Width, atlas.TexData->Height);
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

// A notice is as wide as the header says, by the player's text size: at Normal what it always was, wider with Large but not past
// 0.45 of the window's width, narrower with Small and Tiny. And two on the same edge never lie on each other.
static ImRect notice_rect(int slot) {
  const ImGuiWindow* const w = ImGui::FindWindowByName(("##pmenu_notice" + std::to_string(slot)).c_str());
  return w && w->LastFrameActive == ImGui::GetFrameCount() ? w->Rect() : ImRect();
}

static void show(Menu& menu, ImVec2 display, TextSize size, int pictures = 3) {
  ImGuiIO& io = ImGui::GetIO();
  ImVector<ImFont*>& fonts = io.Fonts->Fonts;
  for (int i = 0; i < pictures; ++i) {
    io.DisplaySize = display;
    io.DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame();
    Frame frame;
    frame.display = display;
    frame.font = pick_font(fonts.Data, fonts.Size, display, size);
    frame.time = 1.0 + 0.3 * i;
    frame.text_size = size;
    menu.draw(frame);
    ImGui::Render();
  }
}

static void test_notice_width() {
  const std::string text =
      "The first of the lines says what the player has to know before the race begins, the second says it again in other words, and "
      "the third names the key for it: F4 opens the settings at any time.";
  const NoticeAt places[] = {NoticeAt::TopCentre, NoticeAt::TopLeft, NoticeAt::TopRight, NoticeAt::BottomLeft, NoticeAt::BottomRight, NoticeAt::BottomCentre};
  for (const ImVec2 display : {ImVec2(1280, 800), ImVec2(1920, 1080), ImVec2(3440, 1440), ImVec2(3840, 2160), ImVec2(1280, 720), ImVec2(720, 1280)}) {
    const float s = layout_scale(display), normal = std::floor(std::min(500.0f * s, display.x - 24.0f * s));
    float lines_before = 0.0f;
    for (const TextSize size : {TextSize::Normal, TextSize::Large, TextSize::Small, TextSize::Tiny}) {
      Model model;
      Menu menu(model, nullptr, Hooks());
      for (const NoticeAt at : places) menu.notice_keep(at, "", text);        // 0 to 5
      for (const NoticeAt at : places) menu.notice_keep(at, "Heading", "g");   // 6 to 11
      show(menu, display, size);
      const float px = pick_font(ImGui::GetIO().Fonts->Fonts.Data, ImGui::GetIO().Fonts->Fonts.Size, display, size)->LegacySize;
      const float wide = notice_rect(6).GetWidth(), as_text = normal * px / (15.0f * s);
      if (size == TextSize::Normal) CHECK(wide == normal);
      if (size == TextSize::Large) CHECK(wide >= normal && std::fabs(wide - std::max(normal, std::min(as_text, 0.45f * display.x))) <= 1.0f);
      if (size == TextSize::Small || size == TextSize::Tiny) CHECK(wide < normal && std::fabs(wide - as_text) <= 1.0f);
      std::vector<ImRect> all;
      for (int i = 0; i < 12; ++i) all.push_back(notice_rect(i));
      for (int i = 0; i < 12; ++i) {
        CHECK(all[i].GetArea() > 0.0f && all[i].GetWidth() <= wide && (i < 6 || all[i].GetWidth() == wide));   // one rule for all places
        CHECK(all[i].Min.x >= 0.0f && all[i].Max.x <= display.x);
        // (at the same edge never closer than two in a row are; here some at the top meet some at the bottom in the lowest windows)
        for (int k = 0; k < i; ++k) {
          const bool same_edge = ((int)places[i % 6] >= (int)NoticeAt::BottomLeft) == ((int)places[k % 6] >= (int)NoticeAt::BottomLeft);
          ImRect near_to = all[k];
          near_to.Expand(8.0f * s * (size == TextSize::Tiny ? 0.8f : size == TextSize::Small ? 0.9f : 1.0f) - 1.0f);
          CHECK(!same_edge || !all[i].Overlaps(near_to));
        }
      }
      // about as many lines at every size: the same words in a box that goes with them (Large may be held back by the window)
      const float lines = std::round(all[5].GetHeight() / px);
      if (size == TextSize::Normal) lines_before = lines;
      CHECK(lines <= lines_before + (size == TextSize::Large ? 2.0f : 1.0f));
    }
  }
  // the text size changes while one is up: it takes its new width at once, both ways
  Model model;
  Menu menu(model, nullptr, Hooks());
  menu.notice_keep(NoticeAt::BottomCentre, "", text);
  float before = 0.0f;
  for (const TextSize size : {TextSize::Normal, TextSize::Tiny, TextSize::Large, TextSize::Normal}) {
    show(menu, ImVec2(1920, 1080), size);
    const float wide = notice_rect(0).GetWidth();
    CHECK(size == TextSize::Tiny ? wide <= 750.0f * 16.0f / 22.5f : size == TextSize::Large ? wide > 750.0f : wide <= 750.0f && wide > 600.0f);
    CHECK(wide != before);
    before = wide;
  }
}

// A no-break space keeps the words beside it on one line, where a space lets them part: at every width a line may end at.
static void test_no_break_space() {
  const std::string nbsp = "\xC2\xA0";
  int parted = 0, kept = 0;
  for (ImFont* const font : ImGui::GetIO().Fonts->Fonts) {
    const float px = font->LegacySize;
    const std::string plain = "aaa bbb F4 settings", joined = "aaa bbb F4" + nbsp + "settings";
    const float least = font->CalcTextSizeA(px, FLT_MAX, 0.0f, "F4 settings").x + 2.0f, all = font->CalcTextSizeA(px, FLT_MAX, 0.0f, plain.c_str()).x;
    CHECK(font->GetFontBaked(px)->FindGlyphNoFallback(0xA0) != nullptr);
    for (float wrap = least; wrap < all; wrap += 1.0f) {
      const auto ends = [&](const std::string& s) { return size_t(font->CalcWordWrapPosition(px, s.c_str(), s.c_str() + s.size(), wrap) - s.c_str()); };
      parted += ends(plain) == plain.find(" settings");
      const size_t end = ends(joined);
      kept += end == joined.find(" F4");
      CHECK(end <= joined.find(" F4"));   // the two go to the next line together
    }
  }
  CHECK(parted > 0 && kept > 0);
  // and in a notice, read back from what is drawn: the "S" is in the line of the "F"
  for (const bool join : {false, true}) {
    int apart = 0;
    for (int fill = 20; fill < 60; ++fill) {
      Model model;
      Menu menu(model, nullptr, Hooks());
      menu.notice_keep(NoticeAt::BottomCentre, "", std::string((size_t)fill, 'n') + " F4" + (join ? nbsp : std::string(" ")) + "Settings");
      show(menu, ImVec2(1280, 800), TextSize::Large);
      ImFont* const font = pick_font(ImGui::GetIO().Fonts->Fonts.Data, ImGui::GetIO().Fonts->Fonts.Size, ImVec2(1280, 800), TextSize::Large);
      float box = 0.0f;
      const std::vector<float> f = lines_with(font, 'F', &box), s = lines_with(font, 'S', &box);
      CHECK(f.size() == 1 && s.size() == 1);
      apart += f.size() == 1 && s.size() == 1 && std::fabs(f[0] - s[0]) > 1.0f;
    }
    CHECK(join ? apart == 0 : apart > 0);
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
  test_atlas_size();
  test_nothing_is_cut();
  test_help_ends_with_its_last_line();   // (with the fonts of the test before it, and so the next two)
  test_notice_width();
  test_no_break_space();
  ImGui::DestroyContext();
  std::printf("%d checks, %d failed\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
