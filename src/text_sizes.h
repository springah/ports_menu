// The text sizes, in pixels: what the player's text size steps through, and what add_fonts bakes (internal).
#pragma once

namespace pmenu {
namespace detail {

// Large is one up on these.
inline constexpr float kSteps[] = {15.0f, 18.0f, 22.0f, 27.0f, 33.0f, 40.0f, 50.0f, 62.0f};
// The normal text goes up on these: the steps, and 16, 23, 30 and 45 for 800, 1080, 1440 and 2160 lines. So it is the same whether
// or not the sizes only Small and Tiny need are baked as well.
inline constexpr float kNormalSizes[] = {15.0f, 16.0f, 18.0f, 22.0f, 23.0f, 27.0f, 30.0f, 33.0f, 40.0f, 45.0f, 50.0f, 62.0f};
// Small and Tiny as shares of the normal text, and what they do not go under as long as that leaves them 2 and 3 pixels smaller than
// it: under 12 pixels the small letters are less than 5 pixels high and run together.
inline constexpr float kSmallPart = 0.825f, kTinyPart = 0.7f;
inline constexpr float kSmallLeast = 14.0f, kTinyLeast = 12.0f;
// In the order they go into the atlas. The normal text's come first, for the very first is ImGui's default font in an empty atlas,
// which the host may write with. (No text size asks for 76 any more. It keeps its place, and with it the texture its size and every
// letter in it where it was, for a host that writes with it.) Then what Small (14, 19, 25 and 37 at 800, 1080, 1440 and 2160
// lines) and Tiny (12, 16, 20 and 30) need besides; 13 is for windows of 720 and of 900 lines.
inline constexpr float kBakedSizes[] = {15.0f, 16.0f, 18.0f, 22.0f, 23.0f, 27.0f, 30.0f, 33.0f, 40.0f, 45.0f,
                                        50.0f, 62.0f, 76.0f, 12.0f, 13.0f, 14.0f, 19.0f, 20.0f, 25.0f, 37.0f};

template <int N>
constexpr bool all_are_baked(const float (&wanted)[N]) {
  for (const float step : wanted) {
    bool there = false;
    for (const float size : kBakedSizes) there = there || size == step;
    if (!there) return false;
  }
  return true;
}
static_assert(all_are_baked(kSteps) && all_are_baked(kNormalSizes), "a text size pick_font can ask for is not baked");

}  // namespace detail
}  // namespace pmenu
