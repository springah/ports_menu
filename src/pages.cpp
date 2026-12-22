// Rows, RowsPage and ListPage.
#include <algorithm>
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

// ------------------------------------------------------------------------------------------------------------------
// RowsPage
// ------------------------------------------------------------------------------------------------------------------
RowsPage::RowsPage(std::string title, std::function<std::vector<Row>()> rows)
    : title_(std::move(title)), rows_(std::move(rows)) {}

bool RowsPage::focusable(const Menu& menu, const Row& r) const {
  if (r.type == Row::Type::Text || r.type == Row::Type::Heading) return false;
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

void RowsPage::enter(Menu& menu, bool from_below) {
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
  return title_ + "/" + (r.type == Row::Type::Setting ? r.setting_id : r.label);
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
      bool changed = false;
      if (s->kind == Kind::Choice && dir > 0) {
        changed = m.step(s->id, 1);
        if (!changed) {   // comes round
          const std::vector<Choice> all = m.choices(s->id);
          if (!all.empty()) changed = m.set(s->id, all.front().value);
        }
      } else if (s->kind == Kind::Toggle || dir != 0) {
        changed = m.step(s->id, dir == 0 ? 1 : dir);
      }
      if (changed) menu.log("set " + s->id + " = " + m.get(s->id));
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
        return activate(menu, r, s && s->kind == Kind::Choice ? 1 : 0);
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

  // the help of the row under the cursor, and the "next start" note, sit under the rows
  bool any_next_start = false;
  for (const auto& r : cached_)
    if (r.type == Row::Type::Setting)
      if (const Setting* st = m.find(r.setting_id)) any_next_start |= st->when == When::NextStart;
  const float line = ImGui::GetTextLineHeightWithSpacing();
  const float help_h = line * 2.0f + (any_next_start ? line : 0.0f) + t.item_spacing.y * s;

  ImGui::BeginChild("##rows", ImVec2(0.0f, -help_h), ImGuiChildFlags_None, ImGuiWindowFlags_NoNav);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float row_h = t.row_height * s;
  const float label_w = t.label_width * s;
  const float fs = ImGui::GetFontSize();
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
    ImGui::InvisibleButton("##row", ImVec2(w, row_h), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const bool hovered = ImGui::IsItemHovered();
    const bool click_l = ImGui::IsItemClicked(ImGuiMouseButton_Left), click_r = ImGui::IsItemClicked(ImGuiMouseButton_Right);
    if (click_l || click_r) menu.cancel_capture();   // a click while a row waits ends the wait first
    if (is_cursor && scroll_to_cursor_) {
      ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);
      scroll_to_cursor_ = false;
    }
    if (is_cursor && ctx.focused) dl->AddRectFilled(a, b, col(t.selected_bg), t.frame_rounding * s);
    else if (hovered && focusable(menu, r)) dl->AddRectFilled(a, b, col(t.selected_bg, 0.5f), t.frame_rounding * s);
    if (is_cursor && ctx.focused) detail::cursor_outline(dl, a, b, t, s);

    // the label
    std::string label = st ? st->label : r.label;
    const ImU32 label_col = col(enabled ? (r.type == Row::Type::Text ? t.dim : t.text) : t.dim);
    const float pad = 8.0f * s;
    detail::text_in(dl, ImVec2(a.x + pad, a.y), ImVec2(a.x + label_w - pad, b.y), label_col, label.c_str());
    if (st && st->when == When::NextStart) {
      const float lw = std::min(ImGui::CalcTextSize(label.c_str()).x, label_w - 2 * pad);
      dl->AddText(ImVec2(a.x + pad + lw + 3.0f * s, a.y + (row_h - fs) * 0.5f), col(t.marker), "*");
    }

    // the value
    const ImVec2 va(a.x + label_w, a.y + 2.0f * s), vb(b.x - pad, b.y - 2.0f * s);
    const float fr = t.frame_rounding * s;
    const ImU32 frame = col(t.frame_bg), txt = col(enabled ? t.text : t.dim);
    if (st) {
      const std::string& v = m.get(st->id);
      switch (st->kind) {
        case Kind::Toggle: {
          const float box = vb.y - va.y;
          const ImVec2 ba(va.x, va.y), bb(va.x + box, va.y + box);
          dl->AddRectFilled(ba, bb, frame, fr);
          if (v == "true") ImGui::RenderCheckMark(dl, ImVec2(ba.x + box * 0.2f, ba.y + box * 0.2f), col(t.accent), box * 0.6f);
          break;
        }
        case Kind::Choice: {
          dl->AddRectFilled(va, vb, frame, fr);
          const std::vector<Choice> all = m.choices(st->id);
          int at = 0;
          for (int c = 0; c < (int)all.size(); ++c)
            if (all[c].value == v) at = c;
          const float aw = ImGui::CalcTextSize("<").x + 10.0f * s;
          dl->AddText(ImVec2(va.x + 6.0f * s, a.y + (row_h - fs) * 0.5f), col(at > 0 ? t.text : t.dim, at > 0 ? 1.0f : 0.4f), "<");
          dl->AddText(ImVec2(vb.x - aw + 4.0f * s, a.y + (row_h - fs) * 0.5f),
                      col(at + 1 < (int)all.size() ? t.text : t.dim, at + 1 < (int)all.size() ? 1.0f : 0.4f), ">");
          detail::text_in(dl, ImVec2(va.x + aw, a.y), ImVec2(vb.x - aw, b.y), txt, m.shown(st->id).c_str(), 0.5f);
          if (click_l || click_r) {
            const float mx = ImGui::GetIO().MousePos.x;
            put_cursor(i);
            if (click_r || (mx >= va.x && mx < va.x + aw)) {
              if (m.step(st->id, -1)) menu.log("set " + st->id + " = " + m.get(st->id));
            } else if (mx >= vb.x - aw) {
              if (m.step(st->id, 1)) menu.log("set " + st->id + " = " + m.get(st->id));
            } else if (mx >= va.x) {
              activate(menu, r, 1);   // the middle: the next choice, coming round
            }
          }
          break;
        }
        case Kind::Slider: {
          dl->AddRectFilled(va, vb, frame, fr);
          const float f = st->max > st->min ? float(m.get_int(st->id) - st->min) / float(st->max - st->min) : 0.0f;
          dl->AddRectFilled(va, ImVec2(va.x + (vb.x - va.x) * f, vb.y), col(t.accent, 0.55f), fr);
          detail::text_in(dl, ImVec2(va.x, a.y), ImVec2(vb.x, b.y), txt, m.shown(st->id).c_str(), 0.5f);
          if ((click_l || (hovered && ImGui::IsMouseDragging(ImGuiMouseButton_Left))) && ImGui::GetIO().MousePos.x >= va.x) {
            put_cursor(i);
            const float k = std::clamp((ImGui::GetIO().MousePos.x - va.x) / (vb.x - va.x), 0.0f, 1.0f);
            if (m.set(st->id, std::to_string(st->min + (int)((st->max - st->min) * k + 0.5f)))) menu.log("set " + st->id + " = " + m.get(st->id));
          }
          break;
        }
        case Kind::KeyBind: {
          dl->AddRectFilled(va, vb, frame, fr);
          const bool capturing = menu.capturing_key() && is_cursor;
          if (capturing) detail::text_in(dl, ImVec2(va.x + 8.0f * s, a.y), ImVec2(vb.x, b.y), col(t.marker), "Press a key (Esc cancels)");
          else detail::text_in(dl, ImVec2(va.x + 8.0f * s, a.y), ImVec2(vb.x, b.y), txt, m.shown(st->id).c_str());
          break;
        }
      }
      if (st->kind != Kind::Choice && st->kind != Kind::Slider && click_l) {
        put_cursor(i);
        activate(menu, r, 1);
      }
      if (st->kind == Kind::Toggle && click_r) put_cursor(i);
    } else if (r.type == Row::Type::Text) {
      const std::string v = r.value ? r.value() : std::string();
      detail::text_in(dl, ImVec2(va.x, a.y), ImVec2(vb.x, b.y), col(detail::tone_colour(t, r.tone)), v.c_str());
    } else if (r.type == Row::Type::Capture) {   // looks like a key row
      dl->AddRectFilled(va, vb, frame, fr);
      const bool waiting = menu.capturing() && is_cursor;
      std::string v = waiting ? r.capture.prompt : r.value ? r.value() : std::string();
      if (v.empty()) v = "(none)";
      detail::text_in(dl, ImVec2(va.x + 8.0f * s, a.y), ImVec2(vb.x, b.y), waiting ? col(t.marker) : txt, v.c_str());
      if (click_l && enabled) {
        put_cursor(i);
        activate(menu, r, 1);
      }
    } else if (r.type == Row::Type::Action || r.type == Row::Type::Open) {
      std::string v = r.value ? r.value() : std::string();
      if (r.type == Row::Type::Open && v.empty()) v = "Open";
      if (r.type == Row::Type::Open) v += "  >";
      dl->AddRectFilled(va, vb, col(t.frame_bg, enabled ? 1.0f : 0.5f), fr);
      detail::text_in(dl, va, vb, txt, v.c_str(), 0.5f);
      if (click_l && enabled) {
        put_cursor(i);
        activate(menu, r, 1);
      }
    }
    ImGui::PopID();
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
  }
  ImGui::EndChild();

  // help and note
  ImGui::Dummy(ImVec2(0.0f, t.item_spacing.y * s * 0.5f));
  std::string help;
  if (cursor_ >= 0 && cursor_ < count) {
    const Row& r = cached_[cursor_];
    if (const Setting* st = r.type == Row::Type::Setting ? m.find(r.setting_id) : nullptr) {
      help = st->help;
      if (m.waits_for_restart(st->id)) help = "Takes effect at the next start. " + help;
    } else {
      help = r.help;
    }
  }
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::PushTextWrapPos(0.0f);
  ImGui::TextUnformatted(help.empty() ? " " : help.c_str());
  ImGui::PopTextWrapPos();
  ImGui::PopStyleColor();
  if (any_next_start) {
    ImGui::SetCursorPosY(ImGui::GetWindowHeight() - line);
    ImGui::TextColored(t.marker, "*");
    ImGui::SameLine();
    ImGui::TextColored(t.dim, "takes effect at the next start");
  }
}

// ------------------------------------------------------------------------------------------------------------------
// ListPage
// ------------------------------------------------------------------------------------------------------------------
ListPage::ListPage(std::string title, std::function<std::string()> summary, std::function<std::vector<ListItem>()> items)
    : title_(std::move(title)), summary_(std::move(summary)), items_(std::move(items)) {}

void ListPage::on_show(Menu&) { refresh(); }

void ListPage::enter(Menu&, bool) { select(sel_); }

// The items can change between two shows, so the page remembers which item was selected, not only its number.
void ListPage::refresh() {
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
  if (cached_.empty() && items_) refresh();
  const int count = (int)cached_.size();
  if (sel_ >= count) sel_ = count > 0 ? count - 1 : 0;
  if (summary_) ImGui::TextUnformatted(summary_().c_str());

  const float desc_h = 92.0f * s;
  bool any_icon = false;
  for (const auto& it : cached_) any_icon |= it.icon.valid();
  const float row_h = (any_icon ? 40.0f : t.row_height) * s, icon = 32.0f * s;
  ImGui::BeginChild("##list", ImVec2(0.0f, -(desc_h + t.item_spacing.y * s)), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoNav);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float fs = ImGui::GetFontSize();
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
    const float ty = a.y + (row_h - fs) * 0.5f;
    const ImU32 c = col(it.done ? t.text : ImVec4(0.72f, 0.72f, 0.72f, 1.0f));
    dl->AddText(ImVec2(a.x + 6.0f * s, ty), col(it.done ? t.good : t.dim), it.done ? "[x]" : "[ ]");
    float x = a.x + 46.0f * s;
    if (it.icon.valid()) {
      dl->AddImage(ImTextureRef(it.icon.texture), ImVec2(x, a.y + (row_h - icon) * 0.5f), ImVec2(x + icon, a.y + (row_h + icon) * 0.5f),
                   it.icon.uv0, it.icon.uv1, col(ImVec4(1, 1, 1, it.done ? 1.0f : 0.45f)));
    }
    if (any_icon) x += icon + 10.0f * s;
    const float rw = it.right.empty() ? 0.0f : ImGui::CalcTextSize(it.right.c_str()).x + 8.0f * s;
    if (rw > 0.0f) dl->AddText(ImVec2(b.x - rw, ty), c, it.right.c_str());
    detail::text_in(dl, ImVec2(x, a.y), ImVec2(b.x - rw - 8.0f * s, b.y), c, it.title.c_str());
    ImGui::PopID();
  }
  if (count == 0) ImGui::TextDisabled("Nothing here yet.");
  ImGui::EndChild();

  ImGui::BeginChild("##detail", ImVec2(0.0f, desc_h), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoNav);
  if (sel_ >= 0 && sel_ < count) {
    const ListItem& it = cached_[sel_];
    const float big = 64.0f * s;
    if (it.icon.valid()) {
      const ImVec2 p = ImGui::GetCursorScreenPos();
      ImGui::GetWindowDrawList()->AddImage(ImTextureRef(it.icon.texture), p, ImVec2(p.x + big, p.y + big), it.icon.uv0, it.icon.uv1,
                                           col(ImVec4(1, 1, 1, it.done ? 1.0f : 0.5f)));
      ImGui::Dummy(ImVec2(big, big));
      ImGui::SameLine();
    }
    ImGui::BeginGroup();
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(it.title.c_str());
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    ImGui::TextUnformatted(it.detail.c_str());
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();
  }
  ImGui::EndChild();
}

}  // namespace pmenu
