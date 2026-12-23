// Small drawing helpers shared by the menu and its pages (internal).
#pragma once

#include <algorithm>
#include <cmath>

#include "imgui.h"
#include "imgui_internal.h"
#include "ports_menu/ports_menu.h"

namespace pmenu {
namespace detail {

inline ImU32 col(const ImVec4& c, float alpha = 1.0f) {
  return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * alpha));
}
inline const ImVec4& tone_colour(const Theme& t, Tone tone) {
  switch (tone) {
    case Tone::Dim: return t.dim;
    case Tone::Marker: return t.marker;
    case Tone::Good: return t.good;
    case Tone::Bad: return t.bad;
    default: return t.text;
  }
}
// Colours that have to be seen. A theme's colours are the host's, and some are half transparent, so whether a mark shows up
// depends on what it lies on: these work out the colour that is really there and compare by contrast (1: the same, 21: black
// on white). The window's own background counts as opaque.
inline ImVec4 mix(const ImVec4& a, const ImVec4& b, float k) {
  return ImVec4(a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, a.z + (b.z - a.z) * k, 1.0f);
}
inline ImVec4 over(const ImVec4& top, const ImVec4& under, float alpha = 1.0f) { return mix(under, top, top.w * alpha); }
inline float contrast(const ImVec4& a, const ImVec4& b) {
  const auto light = [](const ImVec4& c) {
    const auto lin = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * lin(c.x) + 0.7152f * lin(c.y) + 0.0722f * lin(c.z) + 0.05f;
  };
  const float la = light(a), lb = light(b);
  return la > lb ? la / lb : lb / la;
}
constexpr float kMarkContrast = 2.5f;   // a mark or a word
constexpr float kFaintContrast = 1.5f;  // one that is faint on purpose: the arrow at the end of a choice's range
constexpr float kFillContrast = 1.3f;   // a filled area
// `c` as it is where it shows up on `on` (an opaque colour); else moved towards white or black until it does.
inline ImVec4 seen_on(const ImVec4& c, const ImVec4& on, float least = kMarkContrast) {
  const ImVec4 there = over(c, on);
  if (contrast(there, on) >= least) return c;
  const ImVec4 white(1, 1, 1, 1), black(0, 0, 0, 1);
  const ImVec4 end = contrast(white, on) > contrast(black, on) ? white : black;
  for (float k = 0.1f; k < 0.95f; k += 0.1f)
    if (contrast(mix(there, end, k), on) >= least) return mix(there, end, k);
  return end;
}
// The outline of a filled box or track, for a row whose own colour is too close to the fill (the highlight, in the default
// theme); where the fill shows up by itself there is none.
inline void edge_if_lost(ImDrawList* dl, ImVec2 a, ImVec2 b, const Theme& t, const ImVec4& fill, const ImVec4& row, float s) {
  if (contrast(fill, row) < kFillContrast) dl->AddRect(a, b, col(seen_on(t.dim, row)), t.frame_rounding * s, 0, s);
}
// Text in a box, clipped to it, with "..." when it does not fit.
inline void text_in(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 c, const char* s, float align_x = 0.0f) {
  const float fs = ImGui::GetFontSize();
  const ImVec2 sz = ImGui::CalcTextSize(s);
  const float y = a.y + ((b.y - a.y) - fs) * 0.5f;
  if (sz.x <= b.x - a.x) {
    const float x = a.x + ((b.x - a.x) - sz.x) * align_x;
    dl->AddText(ImVec2(x, y), c, s);
    return;
  }
  ImGui::PushStyleColor(ImGuiCol_Text, c);
  ImGui::RenderTextEllipsis(dl, ImVec2(a.x, y), ImVec2(b.x, y + fs), b.x, s, nullptr, &sz);
  ImGui::PopStyleColor();
}
// The pad cursor's outline around a rectangle.
inline void cursor_outline(ImDrawList* dl, ImVec2 a, ImVec2 b, const Theme& t, float s) {
  dl->AddRect(ImVec2(a.x - 1, a.y - 1), ImVec2(b.x + 1, b.y + 1), col(t.accent), t.frame_rounding * s, 0, 2.0f * s);
}

}  // namespace detail
}  // namespace pmenu
