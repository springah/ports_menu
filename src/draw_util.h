// Small drawing helpers shared by the menu and its pages (internal).
#pragma once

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
