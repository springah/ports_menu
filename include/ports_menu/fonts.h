// The library's own font, for a host that wants the look the games share: Noto Sans Regular, kept inside the program. Optional; a
// host may just as well hand fonts of its own to pick_font.
//
//   // once, where the host fills its ImGui font atlas, before the atlas is built or the first frame is drawn:
//   std::vector<ImFont*> fonts = pmenu::add_fonts(*io.Fonts);
//   // every frame:
//   frame.font = pmenu::pick_font(fonts.data(), (int)fonts.size(), display, pmenu::text_size_of(word));
//
// The font is under the SIL Open Font License 1.1, not under this library's own licence: a program that has it inside has to
// come with the text of licenses/NotoSans-OFL.txt. It is only inside a program that calls add_fonts.
#pragma once

#include <functional>
#include <vector>

#include "ports_menu/ports_menu.h"

namespace pmenu {

struct FontOptions {
  // Called once for each size, right after it was added, for a host that merges a face of its own into it (another script, or
  // signs of its own): an ImFontConfig with MergeMode on, DstFont = font and SizePixels = px.
  std::function<void(ImFontAtlas& atlas, ImFont* font, float px)> after_each;
};

// Adds the font to the host's atlas in every size the menu asks for (12, 13, 14, 15, 16, 18, 19, 20, 22, 23, 25, 27, 30, 33, 37, 40,
// 45, 50 and 62 pixels, and 76, which it once did) and returns the sizes, smallest first: for pick_font, and for whatever else the
// host writes in the menu's look. They live in the atlas, until it or its fonts are cleared, and are pushed at their LegacySize like
// any other font.
//
// It only adds fonts: the texture is made and uploaded by the host, as before. A host whose renderer cannot add letters later
// has to call it before it asks for the atlas's pixels. Fonts that are in the atlas already stay, and stay the default;
// in an empty atlas the one of 15 pixels becomes ImGui's default font. Call it on the thread that owns the atlas. Call it once for
// each atlas.
//
// The size is the height of a line, as with every font in ImGui. The letters are drawn larger in that line than the font file has
// them, as tall as those of Roboto Medium at the same size; tools/make_font.sh says how. At some sizes the tail of a "g" or a
// "|" reaches up to 0.7 pixels under the line: leave a pixel there in a clip box around it.
//
// Measured with ImGui 1.92.5, all sizes: its own rasteriser (stb_truetype), which the tests here use, and FreeType
// (IMGUI_ENABLE_FREETYPE) on Linux, by a script and not in the tests. The line, the baseline and the height of the letters are the
// same but for FreeType's rounding to whole pixels, which makes texts up to about 5 hundredths wider or narrower. Any other
// loader reads the same numbers from the font, but has not been looked at.
std::vector<ImFont*> add_fonts(ImFontAtlas& atlas, const FontOptions& options = {});

}  // namespace pmenu
