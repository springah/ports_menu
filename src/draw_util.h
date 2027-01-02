// Small drawing helpers shared by the menu and its pages (internal).
#pragma once

#include <algorithm>
#include <cmath>
#include <string>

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
// Whether an item of a list is done: a box in the theme's green with a tick in it, or an empty grey one. `at` and `size` are whole
// pixels, and so is the line, so that the edges are sharp.
inline void done_box(ImDrawList* dl, ImVec2 at, float size, bool done, const Theme& t, const ImVec4& row, float s) {
  const ImVec2 to(at.x + size, at.y + size);
  const float round = std::min(t.frame_rounding * s, size * 0.25f);
  if (done) {
    const ImVec4 green = over(seen_on(t.good, row), row);
    dl->AddRectFilled(at, to, col(green), round);
    ImGui::RenderCheckMark(dl, ImVec2(at.x + size * 0.2f, at.y + size * 0.2f), col(seen_on(over(t.window_bg, t.window_bg), green)), size * 0.6f);
  } else {
    const float line = std::max(1.0f, std::round(1.25f * s)), in = line * 0.5f;
    dl->PathRect(ImVec2(at.x + in, at.y + in), ImVec2(to.x - in, to.y - in), std::max(round - in, 0.0f));
    dl->PathStroke(col(seen_on(t.dim, row)), ImDrawFlags_Closed, line);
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
  // (a pixel more below: a letter may reach a little out of the line, and is cut off there)
  ImGui::RenderTextEllipsis(dl, ImVec2(a.x, y), ImVec2(b.x, y + fs + 1.0f), b.x, s, nullptr, &sz);
  ImGui::PopStyleColor();
}
// A sentence made to fit `room`: "..." in place of its middle, for its end often says what matters ("from the next start") and
// what makes it long is a name in the middle of it. The end gets a little more than the beginning.
inline std::string middle_out(const std::string& s, float room) {
  const auto width = [&s](size_t from, size_t to) { return ImGui::CalcTextSize(s.c_str() + from, s.c_str() + to).x; };
  if (width(0, s.size()) <= room) return s;
  const float letters = room - ImGui::CalcTextSize("...").x;
  if (letters < 0.0f) return std::string();
  const auto inside = [&s](size_t i) { return i < s.size() && (s[i] & 0xC0) == 0x80; };   // in the middle of a UTF-8 letter
  size_t tail = s.size(), head = 0;
  for (size_t i = tail; i > 0;) {
    do --i; while (i > 0 && inside(i));
    if (width(i, s.size()) > letters * 0.6f) break;
    tail = i;
  }
  while (tail < s.size() && s[tail] == ' ') ++tail;
  const float left = letters - width(tail, s.size());
  for (size_t i = 0; i < tail;) {
    do ++i; while (inside(i));
    if (width(0, i) > left) break;
    head = i;
  }
  while (head > 0 && s[head - 1] == ' ') --head;
  return s.substr(0, head) + "..." + s.substr(tail);
}
// Where the first `lines` lines of a text end when ImGui wraps it at `wrap`: the end of the text when it has no more of them.
inline const char* end_of_lines(const std::string& s, int lines, float wrap) {
  const char* at = s.c_str();
  const char* const end = at + s.size();
  for (;;) {
    at = ImGui::GetFont()->CalcWordWrapPosition(ImGui::GetFontSize(), at, end, wrap);
    if (--lines <= 0 || at >= end) return at;
    while (at < end && (*at == ' ' || *at == '\t')) ++at;   // as ImGui goes on to the next line
    if (at < end && *at == '\n') ++at;
  }
}
// The style the menu's window is drawn in (setup_look.cpp has it, for the set-up window begins with the same); the caller pops this many.
constexpr int kMenuStyleColours = 9, kMenuStyleVars = 9;
void push_menu_style(const Theme& t, float scale);
// The pad cursor's outline around a rectangle.
inline void cursor_outline(ImDrawList* dl, ImVec2 a, ImVec2 b, const Theme& t, float s) {
  dl->AddRect(ImVec2(a.x - 1, a.y - 1), ImVec2(b.x + 1, b.y + 1), col(t.accent), t.frame_rounding * s, 0, 2.0f * s);
}
// The same for one that lies at the edge of its window, which would cut the outline there: it gets its room on every side that is in
// sight. On a side that is scrolled out of sight the window goes on cutting.
inline void cursor_outline_at_edge(ImDrawList* dl, ImVec2 a, ImVec2 b, const Theme& t, float s) {
  const float room = s + 2.0f;   // half the line, the pixel it stands off, and its soft edge
  ImVec2 from = dl->GetClipRectMin(), to = dl->GetClipRectMax();
  if (a.x > from.x - 1.0f) from.x = std::min(from.x, a.x - room);
  if (a.y > from.y - 1.0f) from.y = std::min(from.y, a.y - room);
  if (b.x < to.x + 1.0f) to.x = std::max(to.x, b.x + room);
  if (b.y < to.y + 1.0f) to.y = std::max(to.y, b.y + room);
  dl->PushClipRect(from, to);
  cursor_outline(dl, a, b, t, s);
  dl->PopClipRect();
}

}  // namespace detail
}  // namespace pmenu
