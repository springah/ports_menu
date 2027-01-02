// Rows, RowsPage, AskPage and ListPage.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "draw_util.h"

namespace pmenu {

using detail::col;

Row Row::setting(std::string id) {
  Row r;
  r.type = Type::Setting;
  r.setting_id = std::move(id);
  return r;
}
Row Row::text(std::string label, std::function<std::string()> value, Tone tone) {
  Row r;
  r.type = Type::Text;
  r.label = std::move(label);
  r.value = std::move(value);
  r.tone = tone;
  return r;
}
Row Row::action(std::string label, std::string button, std::function<void()> run) {
  Row r;
  r.type = Type::Action;
  r.label = std::move(label);
  r.value = [button] { return button; };
  r.run = std::move(run);
  return r;
}
Row Row::open_page(std::string label, std::function<std::unique_ptr<Page>()> make) {
  Row r;
  r.type = Type::Open;
  r.label = std::move(label);
  r.open = std::move(make);
  return r;
}
Row Row::heading(std::string label) {
  Row r;
  r.type = Type::Heading;
  r.label = std::move(label);
  return r;
}
Row Row::capturing(std::string label, std::function<std::string()> value, pmenu::Capture capture) {
  Row r;
  r.type = Type::Capture;
  r.label = std::move(label);
  r.value = std::move(value);
  r.capture = std::move(capture);
  return r;
}
Row Row::progress(std::string label, std::function<float()> fraction, std::function<std::string()> text) {
  Row r;
  r.type = Type::Progress;
  r.label = std::move(label);
  r.fraction = std::move(fraction);
  r.value = std::move(text);
  return r;
}

// ------------------------------------------------------------------------------------------------------------------
// RowsPage
// ------------------------------------------------------------------------------------------------------------------
RowsPage::RowsPage(std::string title, std::function<std::vector<Row>()> rows)
    : title_(std::move(title)), rows_(std::move(rows)) {}

bool RowsPage::focusable(const Menu& menu, const Row& r) const {
  if (r.type == Row::Type::Heading) return false;
  if ((r.type == Row::Type::Text || r.type == Row::Type::Progress) && !r.takes_cursor) return false;
  if (r.type == Row::Type::Setting && !const_cast<Menu&>(menu).model().find(r.setting_id)) return false;
  return !r.enabled || r.enabled();
}

bool RowsPage::can_take_cursor(const Menu& menu) const {
  const std::vector<Row> rows = rows_ ? rows_() : std::vector<Row>();
  for (const auto& r : rows)
    if (focusable(menu, r)) return true;
  return false;
}

// Rows can come, go and be disabled between frames, so the page remembers which row it was on, not only its number.
std::string RowsPage::row_key(const Row& r) {
  return r.type == Row::Type::Setting ? "s:" + r.setting_id : "r:" + r.label;
}

void RowsPage::put_cursor(int i) {
  cursor_ = i;
  cursor_key_ = row_key(cached_[i]);
}

void RowsPage::refresh() {
  cached_ = rows_ ? rows_() : std::vector<Row>();
  if (cursor_ < 0 || on_remembered_row()) return;
  for (int i = 0; i < (int)cached_.size(); ++i)
    if (row_key(cached_[i]) == cursor_key_) { cursor_ = i; break; }
}

bool RowsPage::on_remembered_row() const {
  return cursor_ >= 0 && cursor_ < (int)cached_.size() && row_key(cached_[cursor_]) == cursor_key_;
}

void RowsPage::on_leave(Menu& menu) {
  list_of_.clear();
  Page::on_leave(menu);
}

void RowsPage::open_list(Menu& menu, const std::string& setting_id) {
  const std::vector<Choice> all = menu.model().choices(setting_id);
  if (all.size() < 2) return;
  list_of_ = setting_id;
  list_by_click_ = false;
  list_cursor_ = 0;
  for (int i = 0; i < (int)all.size(); ++i)
    if (all[i].value == menu.model().get(setting_id)) list_cursor_ = i;
  list_value_ = all[list_cursor_].value;
  scroll_list_ = center_list_ = true;
  list_a_ = list_b_ = ImVec2(0.0f, 0.0f);
  menu.take_cursor();   // opened by the mouse as well: Esc closes the list, not the menu
  menu.log("list of " + setting_id);
}

bool RowsPage::follow_list(Menu& menu) {
  const std::vector<Choice> all = menu.model().choices(list_of_);
  const auto at = std::find_if(all.begin(), all.end(), [this](const Choice& c) { return c.value == list_value_; });
  if (all.size() < 2 || at == all.end()) {   // nothing left to choose, or what the cursor was on is gone
    list_of_.clear();
    return false;
  }
  const int i = int(at - all.begin());
  if (i != list_cursor_) scroll_list_ = true;
  list_cursor_ = i;
  return true;
}

void RowsPage::take_choice(Menu& menu, const std::string& value) {
  const std::string id = list_of_;
  list_of_.clear();
  if (menu.model().set(id, value)) menu.log("set " + id + " = " + menu.model().get(id));
}

bool RowsPage::list_nav(Menu& menu, Nav n) {
  if (!follow_list(menu)) return true;   // it was meant for the list
  switch (n) {
    case Nav::Up:
    case Nav::Down: {
      const std::vector<Choice> all = menu.model().choices(list_of_);
      list_cursor_ = std::clamp(list_cursor_ + (n == Nav::Up ? -1 : 1), 0, (int)all.size() - 1);
      list_value_ = all[list_cursor_].value;
      scroll_list_ = true;
      return true;
    }
    case Nav::Accept:
      take_choice(menu, list_value_);
      return true;
    case Nav::Back:
      list_of_.clear();
      return true;
    default:
      return true;   // nothing else gets past the list, so that it is never left open behind the cursor
  }
}

void RowsPage::enter(Menu& menu, bool from_below) {
  list_of_.clear();
  refresh();
  const int n = (int)cached_.size();
  // the row it was on; if that one is gone or disabled, the nearest one after it, else before it
  const int from = from_below ? n : std::clamp(cursor_, 0, n);
  int to = -1;
  for (int i = from; i < n && to < 0; ++i)
    if (focusable(menu, cached_[i])) to = i;
  for (int i = from - 1; i >= 0 && to < 0; --i)
    if (focusable(menu, cached_[i])) to = i;
  if (to >= 0) put_cursor(to);
  else cursor_ = -1;
  scroll_to_cursor_ = true;
}

std::string RowsPage::describe() const {
  if (cursor_ < 0 || cursor_ >= (int)cached_.size()) return title_;
  const Row& r = cached_[cursor_];
  return title_ + "/" + (r.type == Row::Type::Setting ? r.setting_id : r.label) + (list_open() ? "/list" : "");
}

std::string RowsPage::clear_word(const Menu& menu) const {
  if (menu.capturing() || cursor_ < 0 || cursor_ >= (int)cached_.size()) return std::string();
  const Row& r = cached_[cursor_];
  if (r.type == Row::Type::Capture) return r.capture.clear ? r.capture.clear_word : std::string();
  const Setting* s = r.type == Row::Type::Setting ? const_cast<Menu&>(menu).model().find(r.setting_id) : nullptr;
  return s && s->kind == Kind::KeyBind ? "clear" : std::string();
}

bool RowsPage::activate(Menu& menu, const Row& r, int dir) {
  Model& m = menu.model();
  switch (r.type) {
    case Row::Type::Setting: {
      const Setting* s = m.find(r.setting_id);
      if (!s) return false;
      if (s->kind == Kind::KeyBind) {
        menu.begin_capture(s->id);
        return true;
      }
      if (s->kind == Kind::Choice) {
        open_list(menu, s->id);
        return true;
      }
      if (m.step(s->id, dir == 0 ? 1 : dir)) menu.log("set " + s->id + " = " + m.get(s->id));
      return true;
    }
    case Row::Type::Action:
      if (r.run) {
        menu.log("action " + r.label);
        const auto run = r.run;   // a copy: it may close this page
        run();
      }
      return true;
    case Row::Type::Capture:
      menu.begin_capture(r.label, r.capture);
      return true;
    case Row::Type::Open:
      if (r.open) {
        menu.log("open page " + r.label);
        menu.push(r.open());
      }
      return true;
    default:
      return false;
  }
}

bool RowsPage::nav(Menu& menu, Nav n) {
  refresh();
  if (!on_remembered_row() || !focusable(menu, cached_[cursor_])) enter(menu, false);
  const int count = (int)cached_.size();
  if (cursor_ < 0) return false;
  const Row& r = cached_[cursor_];
  if (list_open()) return list_nav(menu, n);
  switch (n) {
    case Nav::Up:
    case Nav::Down: {
      const int d = n == Nav::Up ? -1 : 1;
      for (int i = cursor_ + d; i >= 0 && i < count; i += d)
        if (focusable(menu, cached_[i])) {
          put_cursor(i);
          scroll_to_cursor_ = true;
          return true;
        }
      return false;
    }
    case Nav::Left:
    case Nav::Right: {
      const int d = n == Nav::Left ? -1 : 1;
      if (r.type == Row::Type::Setting) {
        const Setting* s = menu.model().find(r.setting_id);
        if (s && s->kind == Kind::Toggle && menu.nav_is_repeat()) return true;
        if (s && s->kind != Kind::KeyBind) {
          if (menu.model().step(s->id, d)) menu.log("set " + s->id + " = " + menu.model().get(s->id));
          return true;   // at the end of its range the row keeps the cursor
        }
      }
      return n == Nav::Right;   // Left on a row with nothing to change goes to the list
    }
    case Nav::Accept:
      if (r.type == Row::Type::Setting) {
        const Setting* s = menu.model().find(r.setting_id);
        if (s && s->kind == Kind::Slider) return true;
        return activate(menu, r, 0);
      }
      return activate(menu, r, 1);
    case Nav::Clear:
      if (r.type == Row::Type::Capture && r.capture.clear) {
        menu.log("cleared " + r.label);
        const auto clear = r.capture.clear;
        clear();
      } else if (r.type == Row::Type::Setting) {
        const Setting* s = menu.model().find(r.setting_id);
        if (s && s->kind == Kind::KeyBind && menu.model().set(s->id, std::string())) menu.log("cleared " + s->id);
      }
      return true;
    default:
      return false;
  }
}

void RowsPage::draw(Menu& menu, const PaneContext& ctx) {
  const Theme& t = menu.theme();
  const float s = ctx.scale;
  Model& m = menu.model();
  refresh();
  if (ctx.focused && (!on_remembered_row() || !focusable(menu, cached_[cursor_]))) enter(menu, false);
  const int count = (int)cached_.size();

  // while a list is open a click is the list's: beside it, it only closes it
  if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) list_click_ = false;
  if (list_open() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) list_click_ = true;
  const bool rows_have_mouse = !list_open() && !list_click_;
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const bool on_list = mouse.x >= list_a_.x && mouse.x < list_b_.x && mouse.y >= list_a_.y && mouse.y < list_b_.y;
  if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    if (ImGui::GetMouseClickedCount(ImGuiMouseButton_Left) == 1) list_by_click_ = false;
    if (!on_list && !list_by_click_) list_of_.clear();
  }
  if (list_open()) follow_list(menu);
  bool list_row = false;       // its row is still there
  ImVec2 list_at, list_to;

  // the help of the row under the cursor, and the "next start" note, sit under the rows; the room for the help is that of
  // the longest one on the page (with its "next start" sentence, shown or not), so the rows do not move with the cursor
  static const char* const kNextStart = "Takes effect at the next start. ";
  constexpr int kMinHelp = 2, kMaxHelp = 6;
  const float fs = ImGui::GetFontSize();
  const float help_w = ImGui::GetContentRegionAvail().x;
  bool any_next_start = false;   // the line about the star has its place, also while no row has one (Setting::waits)
  bool any_star = false;
  int help_lines = kMinHelp;
  for (const auto& r : cached_) {
    const Setting* st = r.type == Row::Type::Setting ? m.find(r.setting_id) : nullptr;
    const bool next_start = st && (st->when == When::NextStart || st->waits);
    any_next_start |= next_start;
    const std::string text = (next_start ? kNextStart : "") + (st ? st->help : r.help);
    help_lines = std::max(help_lines, (int)(ImGui::CalcTextSize(text.c_str(), nullptr, false, help_w).y / fs + 0.5f));
  }
  help_lines = std::min(help_lines, kMaxHelp);
  const float line = ImGui::GetTextLineHeightWithSpacing();
  const float help_h = line * 2.0f + fs * float(help_lines - kMinHelp) + (any_next_start ? line : 0.0f) + t.item_spacing.y * s;

  ImGui::BeginChild("##rows", ImVec2(0.0f, -help_h), ImGuiChildFlags_None, ImGuiWindowFlags_NoNav);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 rows_at = ImGui::GetWindowPos(), rows_size = ImGui::GetWindowSize();
  const float row_h = t.row_height * s;
  const float label_w = t.label_width * s * ctx.columns;
  for (int i = 0; i < count; ++i) {
    const Row& r = cached_[i];
    ImGui::PushID(i);
    if (r.type == Row::Type::Heading) {
      ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
      ImGui::SeparatorText(r.label.c_str());
      ImGui::PopStyleColor();
      ImGui::PopID();
      continue;
    }
    const Setting* st = r.type == Row::Type::Setting ? m.find(r.setting_id) : nullptr;
    const bool enabled = !r.enabled || r.enabled();
    const bool is_cursor = i == cursor_;
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const ImVec2 b(a.x + w, a.y + row_h);
    ImGui::InvisibleButton("##row", ImVec2(w, row_h));
    const bool hovered = ImGui::IsItemHovered() && rows_have_mouse;
    bool click_l = ImGui::IsItemClicked() && rows_have_mouse;
    if (click_l) menu.cancel_capture();   // a click while a row waits ends the wait first
    if (!enabled) click_l = false;
    if (is_cursor && scroll_to_cursor_) {
      ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);
      scroll_to_cursor_ = false;
    }
    const float lit = is_cursor && ctx.focused ? 1.0f : hovered && focusable(menu, r) ? 0.5f : 0.0f;
    if (lit > 0.0f) dl->AddRectFilled(a, b, col(t.selected_bg, lit), t.frame_rounding * s);
    // what the marks of this row lie on: the row itself, and its value's frame
    const ImVec4 row_bg = detail::over(t.selected_bg, t.window_bg, lit), frame_bg = detail::over(t.frame_bg, row_bg);
    if (is_cursor && ctx.focused) detail::cursor_outline_at_edge(dl, a, b, t, s);

    // the label
    std::string label = st ? st->label : r.label;
    const bool to_read = r.type == Row::Type::Text || r.type == Row::Type::Progress;
    const ImU32 label_col = col(enabled && !to_read ? t.text : detail::seen_on(t.dim, row_bg));
    const float pad = 8.0f * s;
    detail::text_in(dl, ImVec2(a.x + pad, a.y), ImVec2(a.x + label_w - pad, b.y), label_col, label.c_str());
    if (st && (st->when == When::NextStart || m.waits_for_restart(st->id))) {
      any_star = true;
      const float lw = std::min(ImGui::CalcTextSize(label.c_str()).x, label_w - 2 * pad);
      dl->AddText(ImVec2(a.x + pad + lw + 3.0f * s, a.y + (row_h - fs) * 0.5f), col(detail::seen_on(t.marker, row_bg)), "*");
    }

    // the value
    const ImVec2 va(a.x + label_w, a.y + 2.0f * s), vb(b.x - pad, b.y - 2.0f * s);
    const ImVec2 ia(va.x + 8.0f * s, a.y), ib(vb.x - 8.0f * s, b.y);   // the words in the frame keep off its edges
    const float fr = t.frame_rounding * s;
    const ImU32 frame = col(t.frame_bg), txt = col(enabled ? t.text : detail::seen_on(t.dim, frame_bg));
    const auto bar = [&](float part, bool empty_too) {   // the slider's and the progress row's
      dl->AddRectFilled(va, vb, frame, fr);
      const ImVec4 fill(t.accent.x, t.accent.y, t.accent.z, t.accent.w * 0.55f);
      if (part > 0.0f || empty_too)
        dl->AddRectFilled(va, ImVec2(va.x + (vb.x - va.x) * part, vb.y), col(detail::seen_on(fill, frame_bg, detail::kFillContrast)), fr);
      detail::edge_if_lost(dl, va, vb, t, frame_bg, row_bg, s);
    };
    if (st) {
      const std::string& v = m.get(st->id);
      switch (st->kind) {
        case Kind::Toggle: {
          const float box = vb.y - va.y;
          const ImVec2 ba(va.x, va.y), bb(va.x + box, va.y + box);
          dl->AddRectFilled(ba, bb, frame, fr);
          detail::edge_if_lost(dl, ba, bb, t, frame_bg, row_bg, s);
          if (v == "true")
            ImGui::RenderCheckMark(dl, ImVec2(ba.x + box * 0.2f, ba.y + box * 0.2f), col(detail::seen_on(t.accent, frame_bg)), box * 0.6f);
          break;
        }
        case Kind::Choice: {
          dl->AddRectFilled(va, vb, frame, fr);
          const std::vector<Choice> all = m.choices(st->id);
          int at = 0;
          for (int c = 0; c < (int)all.size(); ++c)
            if (all[c].value == v) at = c;
          const float aw = ImGui::CalcTextSize("<").x + 10.0f * s;
          const ImU32 no_more = col(detail::seen_on(ImVec4(t.dim.x, t.dim.y, t.dim.z, t.dim.w * 0.4f), frame_bg, detail::kFaintContrast));
          dl->AddText(ImVec2(va.x + 6.0f * s, a.y + (row_h - fs) * 0.5f), at > 0 ? col(t.text) : no_more, "<");
          dl->AddText(ImVec2(vb.x - aw + 4.0f * s, a.y + (row_h - fs) * 0.5f), at + 1 < (int)all.size() ? col(t.text) : no_more, ">");
          detail::text_in(dl, ImVec2(va.x + aw, a.y), ImVec2(vb.x - aw, b.y), txt, m.shown(st->id).c_str(), 0.5f);
          if (click_l) {
            const float mx = ImGui::GetIO().MousePos.x;
            put_cursor(i);
            if (mx >= va.x && mx < va.x + aw) {
              if (m.step(st->id, -1)) menu.log("set " + st->id + " = " + m.get(st->id));
            } else if (mx >= vb.x - aw) {
              if (m.step(st->id, 1)) menu.log("set " + st->id + " = " + m.get(st->id));
            } else if (mx >= va.x) {
              activate(menu, r, 1);   // the middle: the list
              list_by_click_ = list_open();
            }
          }
          if (enabled && i == cursor_ && list_of_ == st->id) {
            list_row = true;
            list_at = va;
            list_to = vb;
          }
          break;
        }
        case Kind::Slider: {
          const float f = st->max > st->min ? float(m.get_int(st->id) - st->min) / float(st->max - st->min) : 0.0f;
          bar(f, true);
          detail::text_in(dl, ia, ib, txt, m.shown(st->id).c_str(), 0.5f);
          if ((click_l || (enabled && hovered && ImGui::IsMouseDragging(ImGuiMouseButton_Left))) && ImGui::GetIO().MousePos.x >= va.x) {
            put_cursor(i);
            const float k = std::clamp((ImGui::GetIO().MousePos.x - va.x) / (vb.x - va.x), 0.0f, 1.0f);
            if (m.set(st->id, std::to_string(st->min + (int)((st->max - st->min) * k + 0.5f)))) menu.log("set " + st->id + " = " + m.get(st->id));
          }
          break;
        }
        case Kind::KeyBind: {
          dl->AddRectFilled(va, vb, frame, fr);
          const bool capturing = menu.capturing_key() && is_cursor;
          if (capturing) detail::text_in(dl, ia, ib, col(detail::seen_on(t.marker, frame_bg)), "Press a key (Esc cancels, hold for Esc)");
          else detail::text_in(dl, ia, ib, txt, m.shown(st->id).c_str());
          break;
        }
      }
      if (st->kind != Kind::Choice && st->kind != Kind::Slider && click_l) {
        put_cursor(i);
        activate(menu, r, 1);
      }
    } else if (r.type == Row::Type::Text) {
      const std::string v = r.value ? r.value() : std::string();
      detail::text_in(dl, ImVec2(va.x, a.y), ImVec2(vb.x, b.y), col(detail::seen_on(detail::tone_colour(t, r.tone), row_bg)), v.c_str());
    } else if (r.type == Row::Type::Progress) {
      const float f = r.fraction ? r.fraction() : 0.0f;
      const float full = f > 0.0f ? std::min(f, 1.0f) : 0.0f;   // also for a NaN (0 of 0 bytes)
      bar(full, false);
      if (r.value) detail::text_in(dl, ia, ib, txt, r.value().c_str(), 0.5f);
    } else if (r.type == Row::Type::Capture) {   // looks like a key row
      dl->AddRectFilled(va, vb, frame, fr);
      const bool waiting = menu.capturing() && is_cursor;
      std::string v = waiting ? r.capture.prompt : r.value ? r.value() : std::string();
      if (v.empty()) v = "(none)";
      detail::text_in(dl, ia, ib, waiting ? col(detail::seen_on(t.marker, frame_bg)) : txt, v.c_str());
      if (click_l && enabled) {
        put_cursor(i);
        activate(menu, r, 1);
      }
    } else if (r.type == Row::Type::Action || r.type == Row::Type::Open) {
      std::string v = r.value ? r.value() : std::string();
      if (r.type == Row::Type::Open && v.empty()) v = "Open";
      if (r.type == Row::Type::Open) v += "  >";
      dl->AddRectFilled(va, vb, col(t.frame_bg, enabled ? 1.0f : 0.5f), fr);
      detail::text_in(dl, ia, ib, txt, v.c_str(), 0.5f);
      if (click_l && enabled) {
        put_cursor(i);
        activate(menu, r, 1);
      }
    }
    if (to_read && click_l && focusable(menu, r)) put_cursor(i);
    ImGui::PopID();
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
  }
  ImGui::EndChild();
  if (!list_row) list_of_.clear();   // also when its row has gone or can no longer be changed

  // help and note
  ImGui::Dummy(ImVec2(0.0f, t.item_spacing.y * s * 0.5f));
  std::string help;
  if (cursor_ >= 0 && cursor_ < count) {
    const Row& r = cached_[cursor_];
    if (const Setting* st = r.type == Row::Type::Setting ? m.find(r.setting_id) : nullptr) {
      help = st->help;
      if (m.waits_for_restart(st->id)) help = kNextStart + help;
    } else {
      help = r.help;
    }
  }
  const ImVec2 help_at = ImGui::GetCursorScreenPos();
  // A pixel more under the last line, for its letters that reach a little out of it. What comes after the most lines is not
  // drawn at all: the top of a high letter of the next line would show in that pixel.
  if (help.empty()) help = " ";
  ImGui::PushClipRect(help_at, ImVec2(help_at.x + help_w, help_at.y + fs * float(help_lines) + 1.0f), true);
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::PushTextWrapPos(0.0f);
  ImGui::TextUnformatted(help.c_str(), detail::end_of_lines(help, help_lines, help_w));
  ImGui::PopTextWrapPos();
  ImGui::PopStyleColor();
  ImGui::PopClipRect();
  if (any_star) {
    ImGui::SetCursorPosY(ImGui::GetWindowHeight() - line);
    ImGui::TextColored(detail::seen_on(t.marker, t.window_bg), "*");
    ImGui::SameLine();
    ImGui::TextColored(t.dim, "takes effect at the next start");
  }

  if (list_open()) {   // last: over the help as well, where ImGui may put a child's background on the page itself
    list_at.y = std::clamp(list_at.y, rows_at.y, rows_at.y + rows_size.y);   // (the rows may be scrolled under it)
    list_to.y = std::clamp(list_to.y, rows_at.y, rows_at.y + rows_size.y);
    draw_list(menu, ctx, list_at, list_to, rows_at.y);
  }
}

void RowsPage::draw_list(Menu& menu, const PaneContext& ctx, ImVec2 a, ImVec2 b, float top) {
  const Theme& t = menu.theme();
  const float s = ctx.scale;
  const std::vector<Choice> all = menu.model().choices(list_of_);
  const std::string now = menu.model().get(list_of_);
  const int count = (int)all.size();
  const auto words = [](const Choice& c) { return c.label.empty() ? c.value.c_str() : c.label.c_str(); };
  const float row_h = std::floor(t.row_height * s), pad = std::floor(4.0f * s), mark_w = row_h, gap = std::floor(2.0f * s);   // whole pixels: ImGui puts each row on one

  // as wide as the value, and to the left as much wider as its longest choice needs; under the row, or over it where there
  // is more room; one too long for that scrolls
  const ImVec2 pane_at = ImGui::GetWindowPos(), pane_size = ImGui::GetWindowSize();
  float text_w = 0.0f;
  for (const Choice& c : all) text_w = std::max(text_w, ImGui::CalcTextSize(words(c)).x);
  const float bar_w = ImGui::GetStyle().ScrollbarSize;
  const float need_w = mark_w + text_w + 8.0f * s + 2.0f * pad + bar_w;
  const auto high = [&](int rows) { return float(rows) * (row_h + gap) - gap + 2.0f * pad; };
  const float off = std::floor(5.0f * s);   // clear of the outline of the row
  const float foot = pane_at.y + pane_size.y;
  top = std::max(top, pane_at.y);
  const float below = foot - b.y - off, above = a.y - top - off;
  const bool under = high(count) <= below || below >= above;
  float room = under ? below : above;
  if (high(std::min(count, 3)) > room) room = foot - top;   // a very small window: over the row itself
  int rows = count;
  while (rows > 1 && high(rows) > room) --rows;
  const float x = std::max(std::min(a.x, b.x - need_w), pane_at.x), h = std::max(std::min(std::ceil(high(rows)), std::floor(room)), 1.0f);
  // (clamped: never outside the page, whose own edges cut off what is)
  list_a_ = ImVec2(std::floor(x), std::floor(std::clamp(under ? b.y + off : a.y - off - h, top, std::max(top, foot - h))));
  list_b_ = ImVec2(b.x, list_a_.y + h);

  ImGui::SetCursorScreenPos(list_a_);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, gap));
  ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, std::max(1.0f, std::floor(s)));
  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(t.window_bg.x, t.window_bg.y, t.window_bg.z, 1.0f));
  ImGui::PushStyleColor(ImGuiCol_Border, t.accent);
  ImGui::BeginChild("##choices", ImVec2(list_b_.x - list_a_.x, h), ImGuiChildFlags_Borders,
                    ImGuiWindowFlags_NoNav | (high(count) <= h ? ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse : 0));
  ImDrawList* dl = ImGui::GetWindowDrawList();
  int taken = -1;
  for (int i = 0; i < count; ++i) {
    ImGui::PushID(i);
    const ImVec2 ra = ImGui::GetCursorScreenPos();
    const ImVec2 rb(ra.x + ImGui::GetContentRegionAvail().x, ra.y + row_h);
    ImGui::InvisibleButton("##choice", ImVec2(rb.x - ra.x, row_h));
    if (ImGui::IsItemClicked() && !list_by_click_) taken = i;
    const bool cursor = i == list_cursor_;
    if (cursor && scroll_list_) {
      // the list alone scrolls: the page under it would take the list with it
      ImGui::ScrollToItem((center_list_ ? ImGuiScrollFlags_AlwaysCenterY : ImGuiScrollFlags_KeepVisibleEdgeY) | ImGuiScrollFlags_NoScrollParent);
      scroll_list_ = center_list_ = false;
    }
    const float lit = cursor ? 1.0f : ImGui::IsItemHovered() ? 0.5f : 0.0f;
    if (lit > 0.0f) dl->AddRectFilled(ra, rb, col(t.selected_bg, lit), t.frame_rounding * s);
    if (cursor) detail::cursor_outline(dl, ra, rb, t, s);
    if (all[i].value == now) {   // the one in force has the tick of a switch that is on
      const float mark = row_h * 0.5f;
      ImGui::RenderCheckMark(dl, ImVec2(ra.x + (mark_w - mark) * 0.5f, ra.y + (row_h - mark) * 0.5f),
                             col(detail::seen_on(t.accent, detail::over(t.selected_bg, t.window_bg, lit))), mark);
    }
    detail::text_in(dl, ImVec2(ra.x + mark_w, ra.y), ImVec2(rb.x - 4.0f * s, rb.y), col(t.text), words(all[i]));
    ImGui::PopID();
  }
  ImGui::EndChild();
  ImGui::PopStyleColor(2);
  ImGui::PopStyleVar(3);
  if (taken >= 0) take_choice(menu, all[taken].value);
}

// ------------------------------------------------------------------------------------------------------------------
// AskPage
// ------------------------------------------------------------------------------------------------------------------
AskPage::AskPage(std::string title, std::string text, std::vector<AskButton> buttons, int safe)
    : title_(std::move(title)), text_(std::move(text)), buttons_(std::move(buttons)) {
  safe_ = std::clamp(safe, 0, std::max(0, (int)buttons_.size() - 1));
  cursor_ = safe_;
}

void AskPage::on_show(Menu&) { cursor_ = safe_; }

void AskPage::enter(Menu&, bool) { cursor_ = safe_; }   // from below too: the others only by a step on the page itself

std::string AskPage::describe() const { return buttons_.empty() ? title_ : title_ + "/" + buttons_[cursor_].label; }

void AskPage::press(Menu& menu, int i) {
  const AskButton b = buttons_[i];   // a copy: the page goes away below
  menu.log("action " + b.label);
  if (!b.stays) menu.pop();
  if (b.run) b.run();
}

bool AskPage::nav(Menu& menu, Nav n) {
  if (buttons_.empty()) return false;
  switch (n) {
    case Nav::Up:
      if (cursor_ > 0) --cursor_;
      return true;
    case Nav::Down:
      if (cursor_ + 1 >= (int)buttons_.size()) return false;
      ++cursor_;
      return true;
    case Nav::Accept:
      press(menu, cursor_);
      return true;
    case Nav::Right: return true;
    default: return false;   // Back closes the page, Left goes to the list
  }
}

void AskPage::draw(Menu& menu, const PaneContext& ctx) {
  const Theme& t = menu.theme();
  const float s = ctx.scale;
  const ImVec2 avail = ImGui::GetContentRegionAvail();
  const float pad = 8.0f * s, row_h = t.row_height * s, gap = ImGui::GetStyle().ItemSpacing.y;
  const int count = (int)buttons_.size();

  // the text as high as it is, as long as the buttons still fit under it (a longer one scrolls with the mouse)
  const float text_h = ImGui::CalcTextSize(text_.c_str(), nullptr, false, avail.x - 2.0f * pad).y + 1.0f;
  const float buttons_h = (row_h + gap) * float(count) + 4.0f * gap;
  ImGui::Dummy(ImVec2(0.0f, 0.0f));
  ImGui::SetCursorPosX(ImGui::GetCursorPosX() + pad);
  ImGui::BeginChild("##text", ImVec2(avail.x - 2.0f * pad, std::clamp(avail.y - buttons_h, 1.0f, text_h)), ImGuiChildFlags_None,
                    ImGuiWindowFlags_NoNav);
  ImGui::PushTextWrapPos(0.0f);
  ImGui::TextUnformatted(text_.c_str());
  ImGui::PopTextWrapPos();
  ImGui::EndChild();
  ImGui::Dummy(ImVec2(0.0f, gap));

  ImDrawList* dl = ImGui::GetWindowDrawList();
  int pressed = -1;
  for (int i = 0; i < count; ++i) {
    ImGui::PushID(i);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + pad);
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const ImVec2 b(a.x + avail.x - 2.0f * pad, a.y + row_h);
    ImGui::InvisibleButton("##button", ImVec2(b.x - a.x, row_h));
    if (ImGui::IsItemClicked()) pressed = i;
    const bool cursor = ctx.focused && i == cursor_;
    dl->AddRectFilled(a, b, col(t.frame_bg, 1.0f), t.frame_rounding * s);
    if (cursor || ImGui::IsItemHovered()) dl->AddRectFilled(a, b, col(t.selected_bg, cursor ? 1.0f : 0.5f), t.frame_rounding * s);
    if (cursor) detail::cursor_outline(dl, a, b, t, s);
    detail::text_in(dl, ImVec2(a.x + pad, a.y), ImVec2(b.x - pad, b.y), col(t.text), buttons_[i].label.c_str(), 0.5f);
    ImGui::PopID();
  }
  if (pressed >= 0) {
    menu.cancel_capture();
    cursor_ = pressed;
    press(menu, pressed);   // the menu keeps a closed page until the next input, so this one still stands
  }
}

// ------------------------------------------------------------------------------------------------------------------
// ListPage
// ------------------------------------------------------------------------------------------------------------------
ListPage::ListPage(std::string title, std::function<std::string()> summary, std::function<std::vector<ListItem>()> items,
                   std::function<uint64_t()> version)
    : title_(std::move(title)), summary_(std::move(summary)), items_(std::move(items)), version_(std::move(version)) {}

void ListPage::on_show(Menu&) { refresh(); }

void ListPage::enter(Menu&, bool) { select(sel_); }

// The items can change between two shows, so the page remembers which item was selected, not only its number.
void ListPage::refresh() {
  if (version_) seen_version_ = version_();   // before the items: a change in between is then seen next time
  cached_ = items_ ? items_() : std::vector<ListItem>();
  scroll_ = true;
  const int count = (int)cached_.size();
  if (sel_title_.empty() || (sel_ < count && cached_[sel_].title == sel_title_)) return;
  for (int i = 0; i < count; ++i)
    if (cached_[i].title == sel_title_) { sel_ = i; break; }
}

void ListPage::select(int i) {
  sel_ = i;
  if (i >= 0 && i < (int)cached_.size()) sel_title_ = cached_[i].title;
}

std::string ListPage::describe() const {
  if (sel_ < 0 || sel_ >= (int)cached_.size()) return title_;
  return title_ + "/" + cached_[sel_].title;
}

bool ListPage::nav(Menu&, Nav n) {
  const int count = (int)cached_.size();
  if (n == Nav::Up && sel_ > 0) { select(sel_ - 1); scroll_ = true; return true; }
  if (n == Nav::Down && sel_ + 1 < count) { select(sel_ + 1); scroll_ = true; return true; }
  if (n == Nav::Up) return true;   // the top of the list keeps the cursor
  if (n == Nav::Right || n == Nav::Accept) return true;
  return false;
}

void ListPage::draw(Menu& menu, const PaneContext& ctx) {
  const Theme& t = menu.theme();
  const float s = ctx.scale;
  if (cached_.empty() && items_) {
    refresh();
  } else if (version_ && version_() != seen_version_) {
    const int was = sel_;
    const bool scroll = scroll_;
    refresh();
    scroll_ = scroll || sel_ != was;   // a list the mouse has scrolled stays where it is
  }
  const int count = (int)cached_.size();
  if (sel_ >= count) sel_ = count > 0 ? count - 1 : 0;
  if (summary_) ImGui::TextUnformatted(summary_().c_str());

  const auto has_room = [](const ListItem& it) { return it.icon.valid() || it.icon_room; };
  // the icon, or the plate that keeps its place
  const auto picture = [&](ImDrawList* on, const ListItem& it, ImVec2 a, float size, float locked) {
    const ImVec2 b(a.x + size, a.y + size);
    if (it.icon.valid()) {
      on->AddImage(ImTextureRef(it.icon.texture), a, b, it.icon.uv0, it.icon.uv1, col(ImVec4(1, 1, 1, it.done ? 1.0f : locked)));
    } else if (it.icon_room) {
      on->AddRectFilled(a, b, col(t.frame_bg, 0.5f), t.frame_rounding * s);
    }
  };
  bool any_icon = false, any_second = false;
  for (const auto& it : cached_) {
    any_icon |= has_room(it);
    any_second |= !it.second.empty();
  }
  const float two_lines = ImGui::GetFontSize() * 2.0f + 2.0f * s;
  float row_h = (any_icon ? 40.0f * ctx.rows : t.row_height) * s;   // with small text the icon gets smaller with its row
  if (any_second) row_h = std::max(row_h, two_lines + 10.0f * s);
  const float icon = 32.0f * ctx.rows * s, big = 64.0f * s;

  // the box under the list: as high as its longest item needs (a large text needs more than the usual height), so the list
  // keeps its height as the selection moves
  float desc_h = 92.0f * s;
  {
    const ImGuiStyle& st = ImGui::GetStyle();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    float need = 0.0f;
    for (const auto& it : cached_) {
      const float w = avail.x - 2.0f * st.WindowPadding.x - (has_room(it) ? big + st.ItemSpacing.x : 0.0f);
      auto height = [w](const std::string& text) { return ImGui::CalcTextSize(text.c_str(), nullptr, false, w).y; };
      need = std::max(need, height(it.title) + st.ItemSpacing.y + height(it.detail) +
                                (it.second.empty() ? 0.0f : height(it.second) + st.ItemSpacing.y));
    }
    desc_h = std::max(desc_h, std::min(need + 2.0f * st.WindowPadding.y + 1.0f, avail.y * 0.5f));
  }
  ImGui::BeginChild("##list", ImVec2(0.0f, -(desc_h + t.item_spacing.y * s)), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoNav);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float fs = ImGui::GetFontSize();
  const float box = std::floor(std::min(fs * 1.2f, row_h * 0.7f));   // goes with the text, and never touches the next one
  for (int i = 0; i < count; ++i) {
    const ListItem& it = cached_[i];
    ImGui::PushID(i);
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const ImVec2 b(a.x + w, a.y + row_h);
    ImGui::InvisibleButton("##item", ImVec2(w, row_h));
    if (ImGui::IsItemClicked()) select(i);
    if (i == sel_ && scroll_) {
      ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);
      scroll_ = false;
    }
    if (i == sel_) {
      dl->AddRectFilled(a, b, col(t.selected_bg), t.frame_rounding * s);
      if (ctx.focused) detail::cursor_outline(dl, a, b, t, s);
    }
    const ImVec4 row_bg = detail::over(t.selected_bg, t.window_bg, i == sel_ ? 1.0f : 0.0f);
    const float ty = a.y + (row_h - fs) * 0.5f;
    const ImU32 c = col(it.done ? t.text : detail::seen_on(ImVec4(0.72f, 0.72f, 0.72f, 1.0f), row_bg));
    detail::done_box(dl, ImVec2(std::floor(std::floor(a.x) + 6.0f * s), std::floor(a.y + (row_h - box) * 0.5f)), box, it.done, t, row_bg, s);
    float x = a.x + 46.0f * s;
    picture(dl, it, ImVec2(x, a.y + (row_h - icon) * 0.5f), icon, 0.45f);
    if (any_icon) x += icon + 10.0f * s;
    const float rw = it.right.empty() ? 0.0f : ImGui::CalcTextSize(it.right.c_str()).x + 8.0f * s;
    if (rw > 0.0f) dl->AddText(ImVec2(b.x - rw, ty), c, it.right.c_str());
    const float tx = b.x - rw - 8.0f * s;
    if (it.second.empty()) {
      detail::text_in(dl, ImVec2(x, a.y), ImVec2(tx, b.y), c, it.title.c_str());
    } else {
      const float top = a.y + (row_h - two_lines) * 0.5f, bot = top + two_lines;
      detail::text_in(dl, ImVec2(x, top), ImVec2(tx, top + fs), c, it.title.c_str());
      detail::text_in(dl, ImVec2(x, bot - fs), ImVec2(tx, bot), col(detail::seen_on(t.dim, row_bg)), it.second.c_str());
    }
    ImGui::PopID();
  }
  if (count == 0) ImGui::TextDisabled("Nothing here yet.");
  ImGui::EndChild();

  ImGui::BeginChild("##detail", ImVec2(0.0f, desc_h), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoNav);
  if (sel_ >= 0 && sel_ < count) {
    const ListItem& it = cached_[sel_];
    if (has_room(it)) {
      picture(ImGui::GetWindowDrawList(), it, ImGui::GetCursorScreenPos(), big, 0.5f);
      ImGui::Dummy(ImVec2(big, big));
      ImGui::SameLine();
    }
    ImGui::BeginGroup();
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(it.title.c_str());
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    if (!it.second.empty()) ImGui::TextUnformatted(it.second.c_str());
    ImGui::TextUnformatted(it.detail.c_str());
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();
  }
  ImGui::EndChild();
}

}  // namespace pmenu
