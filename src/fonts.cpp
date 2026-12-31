// The library's own font: Noto Sans Regular, added to the host's atlas in the menu's sizes.
#include "ports_menu/fonts.h"

#include <algorithm>
#include <cstdio>

#include "text_sizes.h"

namespace pmenu {

namespace {

// The font as it is baked: how high its line is, and by that how tall its letters are for a size, was set in the file by
// tools/make_font.sh, which says how and why.
#include "font_noto_sans.inc"

// Basic Latin and Latin-1, the dashes, the typographic quotes, the bullet and the ellipsis. The array has to outlive the atlas.
// tools/make_font.sh cuts the font down to the same letters (but for the control characters 0x7F to 0x9F, which it has not).
const ImWchar kRanges[] = {0x0020, 0x00FF, 0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2022, 0x2026, 0x2026, 0};

// Added to the width of every letter, as a share of the size. As tall as Roboto Medium's, Noto Sans's text is 3 to 4 hundredths
// wider, and some values no longer fitted their column at the text size Larger. With this it is about as wide.
constexpr float kLetterSpacing = -0.015f;

}  // namespace

std::vector<ImFont*> add_fonts(ImFontAtlas& atlas, const FontOptions& options) {
  std::vector<ImFont*> fonts;
  for (const float px : detail::kBakedSizes) {
    ImFontConfig config;
    config.OversampleH = 2;   // letters sit between whole pixels sideways, not up and down
    config.OversampleV = 1;
    config.GlyphRanges = kRanges;
    config.GlyphExtraAdvanceX = kLetterSpacing * px;
    std::snprintf(config.Name, sizeof config.Name, "Noto Sans Regular, %.0f px", px);
    ImFont* const font = atlas.AddFontFromMemoryCompressedTTF(kNotoSans_compressed_data, (int)kNotoSans_compressed_size, px, &config);
    if (!font) continue;
    fonts.push_back(font);
    if (options.after_each) options.after_each(atlas, font, px);
  }
  std::sort(fonts.begin(), fonts.end(), [](const ImFont* a, const ImFont* b) { return a->LegacySize < b->LegacySize; });
  return fonts;
}

}  // namespace pmenu
