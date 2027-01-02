// The menu's look for the set-up window: the style scope, the window with its scrolling page and its foot, and small helpers.
#include "ports_menu/setup_look.h"

#include <algorithm>
#include <cmath>

#include "draw_util.h"

namespace pmenu {

namespace detail {

void push_menu_style(const Theme& t, float s) {
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, t.window_rounding * s);
  ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, t.frame_rounding * s);
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, t.frame_rounding * s);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, t.border);
  ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, t.border);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(t.window_padding.x * s, t.window_padding.y * s));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(t.item_spacing.x * s, t.item_spacing.y * s));
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4.0f * s, 3.0f * s));
  ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 10.0f * s);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, t.window_bg);
  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_TitleBg, t.title_bg);
  ImGui::PushStyleColor(ImGuiCol_TitleBgActive, t.title_bg);
  ImGui::PushStyleColor(ImGuiCol_Border, t.border_col);
  ImGui::PushStyleColor(ImGuiCol_Text, t.text);
  ImGui::PushStyleColor(ImGuiCol_Button, t.frame_bg);
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, t.frame_hot);
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, t.accent);
}

}  // namespace detail

namespace {

// ImGui's contexts are for one thread each, and so are these.
thread_local ThemeScope* g_scope = nullptr;
thread_local SetupWindow* g_window = nullptr;

const Theme& theme_now() {
  static const Theme plain;
  return g_scope ? g_scope->theme() : plain;
}
float scale_now() { return g_scope ? g_scope->scale() : 1.0f; }
ImVec4 text_colour(Tone tone) {   // Normal: the one in force, which the page may have pushed
  return tone == Tone::Normal ? ImGui::GetStyleColorVec4(ImGuiCol_Text) : detail::tone_colour(theme_now(), tone);
}

ImVec4 faded(const ImVec4& c, float alpha) { return ImVec4(c.x, c.y, c.z, c.w * alpha); }

// After SameLine(): on to a new line, unless `width` more fits on this one.
void new_line_unless(float width) {
  if (ImGui::GetCurrentWindow()->DC.IsSameLine && width > ImGui::GetContentRegionAvail().x) ImGui::NewLine();
}

}  // namespace

// The first half is the menu's own (draw_menu). The rest is what the menu has no use for, or draws by itself.
ThemeScope::ThemeScope(const Theme& theme, float scale) : theme_(theme), scale_(scale), outer_(g_scope) {
  const Theme& t = theme_;
  const float s = scale_;
  detail::push_menu_style(t, s);
  colours_ = detail::kMenuStyleColours;
  vars_ = detail::kMenuStyleVars;
  const auto var = [this](ImGuiStyleVar which, auto value) {
    ImGui::PushStyleVar(which, value);
    ++vars_;
  };
  const auto colour = [this](ImGuiCol which, const ImVec4& value) {
    ImGui::PushStyleColor(which, value);
    ++colours_;
  };
  var(ImGuiStyleVar_Alpha, 1.0f);
  var(ImGuiStyleVar_DisabledAlpha, 0.6f);
  var(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
  var(ImGuiStyleVar_WindowTitleAlign, ImVec2(0.0f, 0.5f));
  var(ImGuiStyleVar_PopupRounding, t.frame_rounding * s);
  var(ImGuiStyleVar_PopupBorderSize, t.border);
  var(ImGuiStyleVar_FrameBorderSize, 0.0f);
  var(ImGuiStyleVar_ItemInnerSpacing, ImVec2(4.0f * s, 4.0f * s));
  var(ImGuiStyleVar_IndentSpacing, 21.0f * s);
  var(ImGuiStyleVar_ScrollbarRounding, 5.0f * s);
  var(ImGuiStyleVar_ScrollbarPadding, 2.0f * s);
  var(ImGuiStyleVar_GrabMinSize, 12.0f * s);
  var(ImGuiStyleVar_GrabRounding, t.frame_rounding * s);
  var(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.5f, 0.5f));
  var(ImGuiStyleVar_SeparatorTextBorderSize, 3.0f);
  var(ImGuiStyleVar_SeparatorTextAlign, ImVec2(0.0f, 0.5f));
  var(ImGuiStyleVar_SeparatorTextPadding, ImVec2(20.0f * s, 3.0f * s));

  colour(ImGuiCol_WindowBg, t.setup_bg);   // in place of the menu's
  colour(ImGuiCol_TextDisabled, t.dim);
  colour(ImGuiCol_PopupBg, detail::over(t.setup_bg, ImVec4(0, 0, 0, 1)));
  colour(ImGuiCol_BorderShadow, ImVec4(0, 0, 0, 0));
  colour(ImGuiCol_FrameBg, t.frame_bg);
  colour(ImGuiCol_FrameBgHovered, t.frame_hot);
  colour(ImGuiCol_FrameBgActive, t.frame_hot);
  colour(ImGuiCol_ScrollbarBg, ImVec4(0, 0, 0, 0));
  colour(ImGuiCol_ScrollbarGrab, faded(t.dim, 0.6f));
  colour(ImGuiCol_ScrollbarGrabHovered, t.dim);
  colour(ImGuiCol_ScrollbarGrabActive, t.accent);
  colour(ImGuiCol_CheckMark, t.accent);
  colour(ImGuiCol_SliderGrab, faded(t.accent, 0.55f));
  colour(ImGuiCol_SliderGrabActive, t.accent);
  colour(ImGuiCol_Header, t.selected_bg);
  colour(ImGuiCol_HeaderHovered, t.frame_hot);
  colour(ImGuiCol_HeaderActive, t.selected_bg);
  colour(ImGuiCol_Separator, t.border_col);
  colour(ImGuiCol_InputTextCursor, t.text);
  colour(ImGuiCol_TextSelectedBg, faded(t.accent, 0.5f));
  colour(ImGuiCol_PlotHistogram, faded(t.accent, 0.55f));   // as full as the menu's own bars
  colour(ImGuiCol_PlotHistogramHovered, faded(t.accent, 0.55f));
  colour(ImGuiCol_NavCursor, t.accent);
  g_scope = this;
}

ThemeScope::~ThemeScope() {
  g_scope = outer_;
  ImGui::PopStyleColor(colours_);
  ImGui::PopStyleVar(vars_);
}

ImVec2 setup_window_size(const SetupLook& look) {
  const ImGuiStyle& style = ImGui::GetStyle();   // the host's scales for all text count as well
  const float px = look.font ? ImGui::GetRoundedFontSize(look.font->LegacySize * style.FontScaleMain * style.FontScaleDpi) : ImGui::GetFontSize();
  const float margin = look.theme.margin * layout_scale(look.display);
  // (a minimised window may say it is 0 wide)
  return ImVec2(std::max(std::floor(std::min(look.size_in_letters.x * px, look.display.x - 2.0f * margin)), 1.0f),
                std::max(std::floor(std::min(look.size_in_letters.y * px, look.display.y - 2.0f * margin)), 1.0f));
}

SetupWindow::FontInUse::FontInUse(ImFont* font) : pushed(font != nullptr) {
  if (pushed) ImGui::PushFont(font, font->LegacySize);
}
SetupWindow::FontInUse::~FontInUse() {
  if (pushed) ImGui::PopFont();
}

namespace {
// What the window remembers from picture to picture, in ImGui's own store of the window.
ImGuiID kept(const ImGuiWindow* window, const char* what) { return ImHashStr(what, 0, window->ID); }

// Where the next picture gives the cursor to the first item, because nothing has it.
enum : int { kNotDue, kInFoot, kInPage };

// ImGui's own request for a first item: the first enabled one after this call gets the cursor with the next picture. Unlike
// SetKeyboardFocusHere it does not begin typing in an input box.
void ask_for_first_item(ImGuiWindow* window) {
  ImGui::SetNavWindow(window);
  ImGui::NavInitWindow(window, true);
}
}  // namespace

SetupWindow::SetupWindow(const char* title, const SetupLook& look)
    : font_(look.font), scope_(look.theme, layout_scale(look.display)), outer_(g_window) {
  const ImGuiContext& g = *ImGui::GetCurrentContext();
  // A page comes up in one picture only, though the host may go on asking for the focus.
  ImGuiWindow* const was = ImGui::FindWindowByName(title);
  const bool was_up = was && was->WasActive, same_page = was_up && was->StateStorage.GetInt(kept(was, "page")) == look.page;
  arrives_ = look.take_focus && !(same_page && was->StateStorage.GetBool(kept(was, "fresh")));
  // The buttons are in child windows: a window that takes the focus again while one of them has it takes the cursor off the button.
  const bool has_focus = was_up && g.NavWindow && ImGui::IsWindowChildOf(g.NavWindow, was, true);
  ImGui::SetNextWindowPos(ImVec2(look.display.x * 0.5f, look.display.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(setup_window_size(look), ImGuiCond_Always);
  ImGui::SetNextWindowBgAlpha(1.0f);   // there is no game behind it
  if (arrives_ || (look.take_focus && !has_focus)) ImGui::SetNextWindowFocus();
  ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0, 0, 0, 0));   // draw_cursor draws the menu's
  ImGui::Begin(title, nullptr,
               ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  window_ = ImGui::GetCurrentWindow();
  ImGuiStorage& store = window_->StateStorage;
  store.SetBool(kept(window_, "fresh"), look.take_focus);
  store.SetInt(kept(window_, "page"), look.page);
  if (arrives_ || !same_page) {
    store.SetBool(kept(window_, "cursor_owed"), true);
    store.SetInt(kept(window_, "cursor_due"), kNotDue);
  }
  ImGui::PushID(look.page);
  const float s = scope_.scale(), gap = ImGui::GetStyle().ItemSpacing.y;
  // The room for the foot is the most it took while the page has been up, so that a line that comes and goes in it does not move the
  // page each time; a page that comes up begins with what the foot took last.
  // Kept as what it is more than a line and a row of buttons, in heights of the text, so that it holds in another size as well.
  one_row_ = std::ceil(ImGui::GetFrameHeight() + gap + 1.0f);
  if (arrives_) store.SetFloat(ImGui::GetID("foot_most"), store.GetFloat(ImGui::GetID("foot"), 0.0f));
  const float all = ImGui::GetContentRegionAvail().y;
  const float foot = std::max(std::ceil(one_row_ + store.GetFloat(ImGui::GetID("foot_most"), 0.0f) * ImGui::GetFontSize() - 0.01f), 0.0f);
  // (the `s` below: what the foot holds is never cut for a rounding)
  // The page keeps a few lines of its room, however high the foot gets; that scrolls then.
  const float least = std::min(3.0f * ImGui::GetTextLineHeightWithSpacing(), all * 0.5f);
  if (arrives_) ImGui::SetNextWindowScroll(ImVec2(0.0f, 0.0f));
  ImGui::BeginChild("page", ImVec2(0.0f, std::max(all - foot - gap - s, least)), ImGuiChildFlags_NavFlattened);
  page_ = ImGui::GetCurrentWindow();
  g_window = this;
  // (a move is the player's, who is on the way to an item already)
  const bool can = g.NavWindow && g.NavWindow->RootWindow == window_ && !g.ActiveId && !g.NavMoveSubmitted;
  cursor_due_ = can ? store.GetInt(kept(window_, "cursor_due")) : kNotDue;
  if (cursor_due_ == kInPage) ask_for_first_item(page_);
}

void SetupWindow::foot() {
  if (foot_ || ImGui::GetCurrentWindow() != page_) return;
  ImGui::EndChild();
  if (arrives_) ImGui::SetNextWindowScroll(ImVec2(0.0f, 0.0f));
  ImGui::BeginChild("foot", ImVec2(0.0f, 0.0f), ImGuiChildFlags_NavFlattened);
  foot_ = ImGui::GetCurrentWindow();
  ImGui::Separator();
  const ImGuiContext& g = *ImGui::GetCurrentContext();
  if (cursor_due_ == kInFoot && !g.NavMoveSubmitted && !g.ActiveId) ask_for_first_item(foot_);   // (else: setup_focus, or a click)
}

SetupWindow::~SetupWindow() {
  g_window = outer_;
  float height = 0.0f;
  if (foot_) height = std::ceil(foot_->DC.CursorMaxPos.y - foot_->DC.CursorStartPos.y);
  ImGui::EndChild();
  ImGuiStorage& store = window_->StateStorage;
  const float took = (height - one_row_) / ImGui::GetFontSize();
  // (A state without a foot, on a page that had one, keeps its room: the buttons of the next state are whole in its first picture.)
  if (foot_ || store.GetFloat(ImGui::GetID("foot"), -1.0f) < -0.5f) {
    store.SetFloat(ImGui::GetID("foot"), took);
    store.SetFloat(ImGui::GetID("foot_most"), foot_ && !arrives_ ? std::max(took, store.GetFloat(ImGui::GetID("foot_most"), took)) : took);
  }
  see_to_cursor();
  follow_cursor();
  scroll_from_foot();
  draw_cursor();
  ImGui::PopID();
  ImGui::End();
  ImGui::PopStyleColor();
}

// Every item of this picture is known here. The cursor is "owed" from when a page comes up, or the item that had it is gone, until
// something has it; it is "due" with the next picture if the host has not said where it goes, and there is an item to have it. A
// cursor that ImGui or the player took away from an item that is still there (Escape) is not owed: the arrows bring it back.
void SetupWindow::see_to_cursor() {
  ImGuiContext& g = *ImGui::GetCurrentContext();
  ImGuiStorage& store = window_->StateStorage;
  if (cursor_due_ != kNotDue && (g.NavMoveSubmitted || g.ActiveId)) g.NavInitResult.ID = 0;   // setup_focus has been called, or an item clicked
  const bool given = cursor_due_ != kNotDue && g.NavInitResult.ID;
  if (given) {
    ImGui::SetNavCursorVisible(true);
    if (g.NavInitResult.Window == foot_) store.SetInt(kept(window_, "cursor"), 0);   // the page stays where it is
  }
  store.SetInt(kept(window_, "cursor_due"), kNotDue);
  ImGuiWindow* const w = g.NavWindow;
  if (!w || w->RootWindow != window_ || page_->SkipItems || (foot_ && foot_->SkipItems)) return;   // (a pop-up; a minimised window)

  bool gone = false;
  if (g.NavId && !g.NavIdIsAlive) {
    // A list out of sight has no items either. And the item that was clicked just now is only seen with the next picture.
    const bool out_of_sight = w->Active && w->SkipItems;
    gone = !w->Active || (!out_of_sight && (ImGuiID)store.GetInt(kept(window_, "cursor_missed")) == g.NavId);
    store.SetInt(kept(window_, "cursor_missed"), out_of_sight ? 0 : (int)g.NavId);
  } else {
    store.SetInt(kept(window_, "cursor_missed"), 0);
  }
  const bool in_use = g.NavId && g.ActiveId == g.NavId;
  if (in_use || (g.NavId && g.NavIdIsAlive && g.NavCursorVisible)) store.SetBool(kept(window_, "cursor_owed"), false);
  else if (gone) store.SetBool(kept(window_, "cursor_owed"), true);

  const bool navigates = (g.IO.ConfigFlags & (ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad)) != 0;
  const bool items = page_->DC.NavLayersActiveMaskNext || (foot_ && foot_->DC.NavLayersActiveMaskNext);
  const bool idle = !given && !g.NavMoveSubmitted && !g.ActiveId && g.NavLayer == ImGuiNavLayer_Main;
  if (idle && navigates && items && store.GetBool(kept(window_, "cursor_owed")))
    store.SetInt(kept(window_, "cursor_due"), cursor_due_ == kInFoot ? kInPage : kInFoot);   // the foot had none: the page then
}

// ImGui brings the item the cursor goes to into sight, not the words around it. With a pad alone the first lines of a page would
// stay out of sight above its first button, and its last ones below the last. So on the way up the page goes to its top, as soon as
// the item can be seen from there, and on the way down, or into the foot, to its end.
void SetupWindow::follow_cursor() {
  ImGuiContext& g = *ImGui::GetCurrentContext();
  ImGuiStorage& store = window_->StateStorage;
  const ImGuiID was_id = store.GetInt(kept(window_, "cursor"));
  const float was_y = store.GetFloat(kept(window_, "cursor_y"));
  const bool in_page = g.NavWindow == page_, in_foot = foot_ && g.NavWindow == foot_;
  if (arrives_ || !g.NavId || (!in_page && !in_foot)) {
    if (arrives_) store.SetInt(kept(window_, "cursor"), 0);
    return;
  }
  const ImRect& item = g.NavWindow->NavRectRel[g.NavLayer];   // counted from the window's corner, without its scroll
  const float top = in_foot ? 1.0e9f : item.Min.y, bottom = item.Max.y;
  store.SetInt(kept(window_, "cursor"), (int)g.NavId);
  store.SetFloat(kept(window_, "cursor_y"), top);
  if (!was_id || was_id == g.NavId || page_->ScrollMax.y <= 0.0f) return;
  const float seen = page_->InnerRect.GetHeight(), content = seen + page_->ScrollMax.y;
  if (top > was_y && (in_foot || top >= content - seen)) ImGui::SetScrollY(page_, page_->ScrollMax.y);
  else if (top < was_y && bottom <= seen) ImGui::SetScrollY(page_, 0.0f);
}

// While the cursor is in the foot the pad's left stick scrolls the page, and so do up and down when the page has nothing for the
// cursor to go to: else a long text by itself could only be read with a mouse.
void SetupWindow::scroll_from_foot() {
  const ImGuiContext& g = *ImGui::GetCurrentContext();
  if (!foot_ || g.NavWindow != foot_ || g.ActiveId || page_->ScrollMax.y <= 0.0f) return;
  float down = ImGui::GetKeyData(ImGuiKey_GamepadLStickDown)->AnalogValue - ImGui::GetKeyData(ImGuiKey_GamepadLStickUp)->AnalogValue;
  if (page_->DC.NavLayersActiveMaskNext == 0) {
    if (ImGui::IsKeyDown(ImGuiKey_DownArrow) || ImGui::IsKeyDown(ImGuiKey_GamepadDpadDown)) down += 1.0f;
    if (ImGui::IsKeyDown(ImGuiKey_UpArrow) || ImGui::IsKeyDown(ImGuiKey_GamepadDpadUp)) down -= 1.0f;
  }
  if (down == 0.0f) return;
  const float lines_a_second = 30.0f;
  ImGui::SetScrollY(page_, std::clamp(page_->Scroll.y + down * lines_a_second * ImGui::GetFontSize() * g.IO.DeltaTime, 0.0f, page_->ScrollMax.y));
}

// ImGui's own outline is two pixels thick in every window. This is the menu's, for whatever item has the cursor.
void SetupWindow::draw_cursor() {
  const ImGuiContext& g = *ImGui::GetCurrentContext();
  ImGuiWindow* const w = g.NavWindow;
  if (!g.NavCursorVisible || !w || w->RootWindow != window_ || w->SkipItems) return;
  ImRect item = g.NavId ? ImGui::WindowRectRelToAbs(w, w->NavRectRel[g.NavLayer]) : w->Rect();   // (a list that only scrolls)
  if (!g.NavId && (w == window_ || w == page_ || w == foot_)) return;
  if (g.NavId) {
    if (!w->ClipRect.Overlaps(item)) return;
    item.ClipWith(w->ClipRect);
  }
  const float s = scope_.scale(), room = 2.0f * s + 1.0f;
  ImDrawList* const dl = w->DrawList;
  dl->PushClipRect(ImVec2(item.Min.x - room, item.Min.y - room), ImVec2(item.Max.x + room, item.Max.y + room));
  detail::cursor_outline(dl, item.Min, item.Max, scope_.theme(), s);
  dl->PopClipRect();
}

void setup_foot() {
  if (g_window) g_window->foot();
}

void setup_heading(const char* text) { ImGui::SeparatorText(text); }

void setup_text(const std::string& text, Tone tone) {
  if (text.empty()) return;
  new_line_unless(text.find('\n') == std::string::npos ? ImGui::CalcTextSize(text.c_str()).x : 1.0e9f);
  ImGui::PushStyleColor(ImGuiCol_Text, text_colour(tone));
  ImGui::PushTextWrapPos(0.0f);
  ImGui::TextUnformatted(text.c_str(), text.c_str() + text.size());
  ImGui::PopTextWrapPos();
  ImGui::PopStyleColor();
}

void setup_line(const std::string& text, Tone tone) {
  std::string line = text;
  std::replace(line.begin(), line.end(), '\n', ' ');
  ImGui::PushStyleColor(ImGuiCol_Text, text_colour(tone));
  ImGui::TextUnformatted(detail::middle_out(line, ImGui::GetContentRegionAvail().x).c_str());
  ImGui::PopStyleColor();
}

// Its own fill and the lists' border: in the colour of the buttons an empty one would look like a wide button.
bool setup_input(const char* label, char* text, size_t size, ImGuiInputTextFlags flags) {
  const Theme& t = theme_now();
  ImGui::PushStyleColor(ImGuiCol_FrameBg, t.setup_field);
  ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, t.border);
  const bool entered = ImGui::InputText(label, text, size, flags);
  ImGui::PopStyleVar();
  ImGui::PopStyleColor();
  return entered;
}

float setup_text_height(const std::string& text) {
  if (text.empty()) return 0.0f;
  const float wrap = std::max(ImGui::GetContentRegionAvail().x, 1.0f);
  return std::ceil(ImGui::CalcTextSize(text.c_str(), text.c_str() + text.size(), false, wrap).y + ImGui::GetStyle().ItemSpacing.y);
}

float setup_list_height(float below, float least_lines) {
  const ImGuiStyle& style = ImGui::GetStyle();
  const float line = ImGui::GetTextLineHeightWithSpacing(), frame = 2.0f * style.WindowPadding.y - style.ItemSpacing.y;
  // (the gap between the list and what is below it)
  const float room = ImGui::GetContentRegionAvail().y - below - (below > 0.0f ? style.ItemSpacing.y : 0.0f);
  // where little is missing the list gives way: a page that scrolls by a few pixels helps nobody (a half line more than a line, for
  // the gap under the last text is counted here and not by the scroll bar)
  const bool gives_way = room >= line * std::max(least_lines - 1.5f, 1.0f) + frame;
  return std::floor(gives_way ? room : std::max(room, line * least_lines + frame));
}

bool setup_list_row(const std::string& text, const char* button) {
  const ImGuiStyle& style = ImGui::GetStyle();
  const float beside = button ? ImGui::CalcTextSize(button, nullptr, true).x + 2.0f * style.FramePadding.x + style.ItemSpacing.x : 0.0f;
  ImGui::TextUnformatted(detail::middle_out(text, ImGui::GetContentRegionAvail().x - beside).c_str());
  if (!button) return false;
  ImGui::SameLine();
  return ImGui::SmallButton(button);
}

float setup_button_width(const char* label) {
  const float s = scale_now();
  return std::max(120.0f * s, ImGui::CalcTextSize(label, nullptr, true).x + 24.0f * s);
}

bool setup_button(const char* label) {
  const float width = setup_button_width(label);
  new_line_unless(width);
  return ImGui::Button(label, ImVec2(width, 0.0f));
}

void setup_progress(float fraction, const char* text) {
  ImGui::ProgressBar(fraction < 0.0f ? -1.0f * float(ImGui::GetTime()) : fraction, ImVec2(-1.0f, 0.0f), "");
  const float pad = 8.0f * scale_now();
  const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
  if (text) detail::text_in(ImGui::GetWindowDrawList(), ImVec2(a.x + pad, a.y), ImVec2(b.x - pad, b.y), detail::col(theme_now().text), text, 0.5f);
}

void setup_focus(bool& pending) {
  if (!pending) return;
  pending = false;
  ImGui::SetKeyboardFocusHere();
  ImGui::SetNavCursorVisible(true);   // ImGui presses an item with Enter or A only once its cursor shows
}

}  // namespace pmenu
