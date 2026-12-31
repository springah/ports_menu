// The text sizes, in pixels: what the player's text size steps through, and what add_fonts bakes (internal).
#pragma once

namespace pmenu {
namespace detail {

// Large and Larger go up on these.
inline constexpr float kSteps[] = {15.0f, 18.0f, 22.0f, 27.0f, 33.0f, 40.0f, 50.0f, 62.0f, 76.0f};
// The steps, and 16, 23, 30 and 45: the normal text at 800, 1080, 1440 and 2160 lines.
inline constexpr float kBakedSizes[] = {15.0f, 16.0f, 18.0f, 22.0f, 23.0f, 27.0f, 30.0f, 33.0f, 40.0f, 45.0f, 50.0f, 62.0f, 76.0f};

constexpr bool every_step_is_baked() {
  for (const float step : kSteps) {
    bool there = false;
    for (const float size : kBakedSizes) there = there || size == step;
    if (!there) return false;
  }
  return true;
}
static_assert(every_step_is_baked(), "a text size pick_font can ask for is not baked");

}  // namespace detail
}  // namespace pmenu
