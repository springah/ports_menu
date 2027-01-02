// Menu: the left list, the pane, the buttons, notices, the shortcut and the menu's own navigation.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <utility>

#include "draw_util.h"
#include "text_sizes.h"

namespace pmenu {

using detail::col;

float layout_scale(float display_height) { return std::clamp(display_height / 720.0f, 1.0f, 3.0f); }

float layout_scale(ImVec2 display) { return layout_scale(std::min(display.x, display.y)); }

// How far a window stands on end: 0 when it is not higher than wide, 1 from 5:4 on, so that nothing jumps when a window
// is resized through a square.
static float on_end(ImVec2 display) {
  return display.x > 0.0f ? std::clamp((display.y / display.x - 1.0f) * 4.0f, 0.0f, 1.0f) : 0.0f;
}

ImFont* pick_font(ImFont* const* fonts, int count, ImVec2 display, const Theme& theme) {
  return pick_font(fonts, count, std::min(display.x, display.y), theme);
}

// The largest one that is not over `want` (by more than half a pixel), or the smallest there is.
static ImFont* font_up_to(ImFont* const* fonts, int count, float want) {
  ImFont* best = nullptr;
  ImFont* smallest = nullptr;
  for (int i = 0; i < count; ++i) {
    ImFont* f = fonts[i];
    if (!f) continue;
    if (!smallest || f->LegacySize < smallest->LegacySize) smallest = f;
    if (f->LegacySize <= want + 0.5f && (!best || f->LegacySize > best->LegacySize)) best = f;
  }
  return best ? best : smallest;
}

ImFont* pick_font(ImFont* const* fonts, int count, float display_height, const Theme& theme) {
  const float want = theme.text_px * layout_scale(display_height);
  // The library's own size for it, where that is baked; the ones between, which are there for Small and Tiny, would else make the
  // normal text larger in some windows. Fonts of another host's own: the largest that fits.
  float own = 0.0f;
  for (const float size : detail::kNormalSizes)
    if (size <= want + 0.5f) own = size;
  for (int i = 0; i < count; ++i)
    if (fonts[i] && fonts[i]->LegacySize == own) return fonts[i];
  return font_up_to(fonts, count, want);
}

ImFont* pick_font(ImFont* const* fonts, int count, ImVec2 display, TextSize size, const Theme& theme) {
  if (size == TextSize::Normal) return pick_font(fonts, count, display, theme);
  if (size == TextSize::Small || size == TextSize::Tiny) {
    // from the size the normal text really has, so that the three are as far apart in every window
    ImFont* const normal = pick_font(fonts, count, display, theme);
    if (!normal) return nullptr;
    const float px = normal->LegacySize;
    return font_up_to(fonts, count, size == TextSize::Small ? std::max(px * detail::kSmallPart, std::min(detail::kSmallLeast, px - 2.0f))
                                                            : std::max(px * detail::kTinyPart, std::min(detail::kTinyLeast, px - 3.0f)));
  }
  using detail::kSteps;
  constexpr int kCount = (int)std::size(kSteps);
  const float scale = layout_scale(display), limit = theme.row_height * scale * 0.92f;
  int at = 0;
  while (at + 1 < kCount && kSteps[at + 1] <= theme.large_from_px * scale + 0.5f) ++at;
  if (at + 1 < kCount && kSteps[at + 1] <= limit) ++at;
  return font_up_to(fonts, count, kSteps[at]);
}

TextSize text_size_of(std::string_view word) {
  const auto is = [word](std::string_view small) {   // in any case: a word in a file may have been typed by hand
    return std::equal(word.begin(), word.end(), small.begin(), small.end(), [](char a, char b) { return (a >= 'A' && a <= 'Z' ? a + 32 : a) == b; });
  };
  if (is("tiny")) return TextSize::Tiny;
  if (is("small")) return TextSize::Small;
  if (is("large") || is("larger")) return TextSize::Large;
  return TextSize::Normal;
}

const char* text_size_word(TextSize size) {
  switch (size) {
    case TextSize::Tiny: return "tiny";
    case TextSize::Small: return "small";
    case TextSize::Large: return "large";
    default: return "normal";
  }
}

static float rows_part(const Theme& theme, TextSize size) {
  return size == TextSize::Tiny ? theme.tiny_rows : size == TextSize::Small ? theme.small_rows : 1.0f;
}

Menu::Menu(Model& model, Store* store, Hooks hooks, Theme theme)
    : model_(model), store_(store), hooks_(std::move(hooks)), theme_(theme), drawn_theme_(theme) {}

Menu::~Menu() {
  if (capture_ && capture_armed_ && capture_->cancel) capture_->cancel();
  leave_page();
  if (paused_ && hooks_.set_paused) hooks_.set_paused(false);
}

void Menu::log(const std::string& line) const {
  if (hooks_.log) hooks_.log(line);
}

void Menu::add_category(std::string label, std::function<std::vector<Row>()> rows) {
  Entry e;
  e.type = Entry::Type::Page;
  e.label = label;
  e.page = std::make_unique<RowsPage>(std::move(label), std::move(rows));
  entries_.push_back(std::move(e));
}
void Menu::add_page(std::string label, std::unique_ptr<Page> page, std::function<std::string()> badge) {
  Entry e;
  e.type = Entry::Type::Page;
  e.label = std::move(label);
  e.page = std::move(page);
  e.badge = std::move(badge);
  entries_.push_back(std::move(e));
}
void Menu::add_action(std::string label, std::function<void()> run, std::string question, bool asks) {
  Entry e;
  e.type = Entry::Type::Action;
  if (asks) e.question = question.empty() ? label + "?" : std::move(question);
  e.label = std::move(label);
  e.run = std::move(run);
  entries_.push_back(std::move(e));
}

void Menu::leave_page() {
  Page* const p = shown_;
  shown_ = nullptr;
  if (p) p->on_leave(*this);
}
void Menu::show_page() {
  leave_page();
  shown_ = current_page();
  if (shown_) shown_->on_show(*this);
}

Page* Menu::current_page() const {
  if (entry_ < 0 || entry_ >= (int)entries_.size()) return nullptr;
  const Entry& e = entries_[entry_];
  if (!e.stack.empty()) return e.stack.back().get();
  return e.page.get();
}
std::string Menu::entry_label() const {
  return entry_ >= 0 && entry_ < (int)entries_.size() ? entries_[entry_].label : std::string();
}

std::string Menu::focus_description() const {
  switch (zone_) {
    case Zone::List: return "list:" + entry_label();
    case Zone::Pane: {
      Page* p = current_page();
      return "pane:" + (p ? p->describe() : std::string());
    }
    case Zone::Buttons: {
      auto b = const_cast<Menu*>(this)->buttons();
      return "buttons:" + (button_ < (int)b.size() ? b[button_].label : std::string());
    }
  }
  return std::string();
}

// ------------------------------------------------------------------------------------------------------------------
// opening and closing; the optional pause hook
// ------------------------------------------------------------------------------------------------------------------
void Menu::start_session() {
  model_.begin_session();
  open_ = true;
  opened_this_frame_ = true;
  just_opened_ = true;
  undrawn_for_ = 0.0f;
  if (!paused_ && hooks_.set_paused) {
    paused_ = true;
    hooks_.set_paused(true);
  }
  log("open");
}

void Menu::open() {
  if (open_) return;
  // never on an action: the last page entry instead, or the first one when there is none yet
  auto is_page = [this](int i) { return i >= 0 && i < (int)entries_.size() && entries_[i].type == Entry::Type::Page; };
  if (!is_page(entry_)) entry_ = page_entry_;
  if (!is_page(entry_)) {
    entry_ = 0;
    while (entry_ < (int)entries_.size() && !is_page(entry_)) ++entry_;
  }
  page_entry_ = entry_;
  start_session();
  zone_ = Zone::List;   // always from the left list, on the page entry it was last on
  show_page();
}

bool Menu::open_at(const std::string& entry_label) {
  int to = -1;
  for (int i = 0; i < (int)entries_.size() && to < 0; ++i)
    if (entries_[i].type == Entry::Type::Page && entries_[i].label == entry_label) to = i;
  if (to < 0) return false;
  cancel_capture();
  leave_page();
  if (!direct_) {   // where a plain open goes back to, unless the player moves on from here
    direct_ = true;
    before_entry_ = entry_;
    before_page_entry_ = page_entry_;
  }
  if (entry_ >= 0 && entry_ < (int)entries_.size()) drop_sub_pages(entries_[entry_]);
  entry_ = page_entry_ = to;
  if (!open_) start_session();
  log("at " + entry_label);
  zone_ = Zone::List;
  show_page();
  enter_pane(false);
  return true;
}

bool Menu::has_page(const std::string& entry_label) const {
  return std::any_of(entries_.begin(), entries_.end(),
                     [&](const Entry& e) { return e.type == Entry::Type::Page && e.label == entry_label; });
}

void Menu::toggle_at(const std::string& entry_label) {
  if (open_ && entry_label == this->entry_label()) close();
  else open_at(entry_label);
}

void Menu::close() {
  if (!open_) return;
  cancel_capture();
  leave_page();
  model_.settle_now();
  if (save_rule == SaveRule::OnClose && store_ && model_.unsaved()) {
    int n = 0;
    std::string why;
    if (model_.save(*store_, &n, &why)) {
      log("saved " + std::to_string(n) + " setting(s)");
    } else {
      log("save failed: " + why);
      notice("Settings not saved", why);
    }
  }
  open_ = false;
  latch_ = true;
  latched_for_ = 0.0f;
  for (auto& e : entries_) drop_sub_pages(e);
  if (direct_) {
    direct_ = false;
    entry_ = before_entry_;
    page_entry_ = before_page_entry_;
    zone_ = Zone::List;
  }
  if (paused_) {
    paused_ = false;
    hooks_.set_paused(false);
  }
  log("closed");
  if (hooks_.closed) hooks_.closed();
}

void Menu::drop_sub_pages(Entry& e) {
  for (auto& p : e.stack) dropped_.push_back(std::move(p));
  e.stack.clear();
}

bool Menu::owns_input() const { return open_ || latch_ || opened_this_frame_; }

// What the log calls a notice: its heading, or its text on one line.
static std::string notice_name(const std::string& title, const std::string& body) {
  std::string name = title.empty() ? body : title;
  std::replace(name.begin(), name.end(), '\n', ' ');
  return name;
}

int Menu::add_notice(NoticeItem n) {
  last_notice_ = last_notice_ < 0x7FFFFFFF ? last_notice_ + 1 : 1;
  const int handle = n.handle = last_notice_;
  const std::string line = "notice: " + notice_name(n.title, n.body) + (n.stays ? " (stays)" : "");
  notices_.push_back(std::move(n));
  log(line);   // last: the host may send another one from there
  return handle;
}

int Menu::notice(std::string title, std::string body, Icon icon, float seconds) {
  NoticeItem n;
  n.title = std::move(title);
  n.body = std::move(body);
  n.icon = icon;
  n.seconds = seconds > 0.0f ? seconds : theme_.notice_seconds;
  return add_notice(std::move(n));
}

int Menu::notice_in(NoticeAt at, std::string title, std::string body, Icon icon, float seconds) {
  NoticeItem n;
  n.title = std::move(title);
  n.body = std::move(body);
  n.icon = icon;
  n.placed = true;
  n.at = at;
  n.seconds = seconds > 0.0f ? seconds : theme_.notice_seconds;
  return add_notice(std::move(n));
}

int Menu::notice_keep(NoticeAt at, std::string title, std::string body, Icon icon) {
  NoticeItem n;
  n.title = std::move(title);
  n.body = std::move(body);
  n.icon = icon;
  n.placed = true;
  n.at = at;
  n.stays = true;
  return add_notice(std::move(n));
}

// One that was dropped does not count, though it may be fading out still.
Menu::NoticeItem* Menu::find_notice(int handle) {
  for (auto& n : notices_)
    if (n.handle == handle && !n.dropped) return &n;
  return nullptr;
}

bool Menu::notice_up(int handle) const {
  return std::any_of(notices_.begin(), notices_.end(), [handle](const NoticeItem& n) { return n.handle == handle && !n.dropped; });
}

bool Menu::notice_text(int handle, const std::string& title, const std::string& body) {
  NoticeItem* n = find_notice(handle);
  if (!n) return false;
  if (n->title != title) n->title = title;
  if (n->body != body) n->body = body;
  n->again = !n->stays;
  return true;
}

void Menu::notice_drop(int handle) {
  NoticeItem* n = find_notice(handle);
  if (!n) return;
  const std::string line = "notice: " + notice_name(n->title, n->body) + " (taken down)";
  n->dropped = true;
  if (n->slot < 0) notices_.erase(notices_.begin() + (n - notices_.data()));   // nobody has seen it
  log(line);   // last, as above
}

void Menu::status(std::string text, bool error) {
  status_ = std::move(text);
  status_error_ = error;
  status_until_ = now_ + (error ? 12.0 : 4.0);
}

void Menu::push(std::unique_ptr<Page> page) {
  if (!page || entry_ < 0 || entry_ >= (int)entries_.size()) return;
  Entry& e = entries_[entry_];
  e.stack.push_back(std::move(page));
  Page* p = e.stack.back().get();
  show_page();
  if (p->can_take_cursor(*this)) {
    zone_ = Zone::Pane;
    p->enter(*this, false);
  }
}

void Menu::pop() {
  if (entry_ < 0 || entry_ >= (int)entries_.size()) return;
  Entry& e = entries_[entry_];
  if (e.stack.empty()) return;
  leave_page();
  dropped_.push_back(std::move(e.stack.back()));
  e.stack.pop_back();
  log("page closed");
  show_page();
  if (zone_ != Zone::Pane) return;
  if (Page* p = current_page()) p->enter(*this, false);
  else zone_ = Zone::List;   // the question of an action: there is no page under it
}

void Menu::select_entry(int i, bool keep_zone) {
  if (i < 0 || i >= (int)entries_.size()) return;
  if (i != entry_) {
    leave_page();
    if (entry_ >= 0 && entry_ < (int)entries_.size()) drop_sub_pages(entries_[entry_]);
    entry_ = i;
    direct_ = false;   // the player went on from where open_at came in: remembered as usual from here
    if (entries_[i].type == Entry::Type::Page) page_entry_ = i;
    show_page();
  }
  if (!keep_zone) return;
  if (zone_ == Zone::Pane) {
    Page* p = current_page();
    if (p && p->can_take_cursor(*this)) p->enter(*this, false);
    else zone_ = Zone::List;
  }
}

// The question of the action the list is on, the cursor on the way back.
void Menu::ask() {
  const Entry& e = entries_[entry_];
  push(std::make_unique<AskPage>("Are you sure?", e.question, std::vector<AskButton>{{"Go back", nullptr}, {e.label, e.run}}));
}

// Open and not drawn: for a second, or, if the host has closed it again since, for half of one.
bool Menu::unseen() const { return undrawn_for_ >= (open_ ? 1.0f : 0.5f); }

// Start + Back held long enough: the question of the quit entry, or, where there is none or nobody could see it, the host's
// own way out at once.
void Menu::quit_held() {
  if (!hooks_.quit) return;
  int to = -1;
  for (int i = 0; i < (int)entries_.size() && to < 0; ++i)
    if (entries_[i].type == Entry::Type::Action && entries_[i].label == quit_entry) to = i;
  const std::string why = to < 0                         ? "there is no entry \"" + quit_entry + "\""
                          : entries_[to].question.empty() ? "the entry \"" + quit_entry + "\" does not ask"
                          : !unseen()                     ? std::string()
                          : open_                         ? "the menu is open and was not drawn for a second"
                                                          : "the menu was not drawn, and the host has closed it again";
  if (!why.empty()) {
    log("shortcut: Start+Back held: quit (" + why + ")");
    hooks_.quit();
    return;
  }
  log("shortcut: Start+Back held: asks");
  if (open_ && entry_ == to && !entries_[to].stack.empty()) return;   // it is up already
  cancel_capture();
  if (!open_) open();
  select_entry(to, false);
  ask();
  just_opened_ = true;   // what is held now is no answer
  hold_asked_ = true;
}

void Menu::enter_pane(bool from_below) {
  Page* p = current_page();
  if (!p || !p->can_take_cursor(*this)) return;
  zone_ = Zone::Pane;
  p->enter(*this, from_below);
}

void Menu::take_cursor() {
  if (open_) zone_ = Zone::Pane;
}

void Menu::back_by_mouse() {
  Page* const p = current_page();
  if (p && p->nav(*this, Nav::Back)) return;
  if (p && !entries_[entry_].stack.empty()) pop();
}

void Menu::leave_pane(Nav why) {
  if (why == Nav::Down) {
    zone_ = Zone::Buttons;
    button_ = 0;
  } else {
    zone_ = Zone::List;
  }
}

std::vector<Menu::Button> Menu::buttons() {
  std::vector<Button> b;
  const bool changed = model_.session_changed();
  if (save_rule == SaveRule::SaveButton) {
    b.push_back({"Save", [this] {
                   int n = 0;
                   std::string why;
                   if (!store_) return;
                   if (model_.save(*store_, &n, &why)) status(n ? "Saved." : "Nothing to save.", false);
                   else status(why, true);
                 },
                 store_ && model_.unsaved()});
  }
  b.push_back({"Close", [this] { close(); }, true});
  b.push_back({"Undo changes", [this] {
                 const int n = model_.undo();
                 log("undo: " + std::to_string(n) + " setting(s) put back");
                 status(n ? "Changes undone." : "Nothing to undo.", false);
               },
               changed});
  return b;
}

// ------------------------------------------------------------------------------------------------------------------
// navigation
// ------------------------------------------------------------------------------------------------------------------
void Menu::begin_capture(const std::string& setting_id) {
  cancel_capture();
  capture_id_ = setting_id;
  capture_armed_ = false;   // the key that started it must be let go first
  capture_unarmed_for_ = capture_escape_for_ = 0.0f;
  std::fill(std::begin(capture_b_up_), std::end(capture_b_up_), false);
  status_.clear();          // what the last one was refused for
  log("waiting for a key for " + setting_id);
}

void Menu::begin_capture(const std::string& label, const Capture& capture) {
  cancel_capture();
  capture_ = std::make_shared<Capture>(capture);
  capture_label_ = label;
  capture_armed_ = false;   // begin() runs once the press that started it has been let go
  capture_unarmed_for_ = 0.0f;
  std::fill(std::begin(capture_b_up_), std::end(capture_b_up_), false);
  status_.clear();
  log("waiting for " + label);
}

void Menu::cancel_capture() {
  if (capturing_key()) finish_capture(std::string());
  if (!capture_) return;
  const auto c = std::move(capture_);
  capture_.reset();
  if (capture_armed_ && c->cancel) c->cancel();
  log("cancelled " + capture_label_);
}

void Menu::poll_capture() {
  const auto c = capture_;   // held: the host may close the menu from inside poll()
  const Capture::Poll r = c->poll ? c->poll() : Capture::Poll::GaveUp;
  if (capture_ != c || r == Capture::Poll::Waiting) return;
  capture_.reset();
  if (c->b_is_answer) after_answer_ = 2;
  if (r == Capture::Poll::Done) {
    log("detected " + capture_label_);
    return;
  }
  log("nothing detected for " + capture_label_);
  if (status_.empty()) status("Nothing detected.", true);   // unless the host has said why
}

void Menu::take_key(ImGuiKey key_id) {
  const std::string name = hooks_.key_name ? hooks_.key_name(key_id) : std::string(ImGui::GetKeyName(key_id));
  if (!name.empty()) return finish_capture(name);
  log(std::string("refused ") + ImGui::GetKeyName(key_id) + " for " + capture_id_ + ": the host has no name for it");
  capture_id_.clear();
  status("This key cannot be used.", true);
}

void Menu::finish_capture(const std::string& key_name) {
  const std::string id = capture_id_;
  capture_id_.clear();
  if (key_name.empty()) {
    log("key capture cancelled");
    return;
  }
  if (const Setting* other = model_.key_user(key_name, id)) {
    log("refused " + key_name + " for " + id + ": used by " + other->id);
    status(key_name + " is already used by " + other->label + ".", true);
    return;
  }
  if (model_.set(id, key_name)) log("set " + id + " = " + key_name);
}

void Menu::nav(Nav n) {
  if (!open_) return;
  if (capturing()) {
    if (n == Nav::Back) cancel_capture();
    return;
  }
  // LB / RB: the previous / next page entry of the list, from anywhere
  if (n == Nav::PrevEntry || n == Nav::NextEntry) {
    const int count = (int)entries_.size();
    const int d = n == Nav::PrevEntry ? -1 : 1;
    int i = entry_;
    for (int k = 0; k < count; ++k) {
      i = (i + d + count) % count;
      if (entries_[i].type == Entry::Type::Page) break;
    }
    if (zone_ == Zone::Buttons) zone_ = Zone::Pane;
    select_entry(i, true);
    return;
  }
  switch (zone_) {
    case Zone::List: {
      Entry* e = entry_ >= 0 && entry_ < (int)entries_.size() ? &entries_[entry_] : nullptr;
      switch (n) {
        case Nav::Up:
          if (entry_ > 0) select_entry(entry_ - 1, false);
          break;
        case Nav::Down:
          if (entry_ + 1 < (int)entries_.size()) select_entry(entry_ + 1, false);
          else { zone_ = Zone::Buttons; button_ = 0; }
          break;
        case Nav::Right:
        case Nav::Accept:
          if (!e) break;
          if (e->type == Entry::Type::Page || !e->stack.empty()) {   // (or an action whose question is up already)
            enter_pane(false);
          } else if (n == Nav::Accept) {
            if (!e->question.empty()) {
              ask();
            } else {
              log("action " + e->label);
              if (e->run) e->run();
            }
          }
          break;
        case Nav::Back:
          close();
          break;
        default: break;
      }
      break;
    }
    case Zone::Pane: {
      Page* p = current_page();
      if (p && p->nav(*this, n)) break;
      if (n == Nav::Back) {
        if (entry_ >= 0 && !entries_[entry_].stack.empty()) pop();
        else zone_ = Zone::List;
      } else if (n == Nav::Left) {
        zone_ = Zone::List;
      } else if (n == Nav::Down) {
        leave_pane(Nav::Down);
      }
      break;
    }
    case Zone::Buttons: {
      auto b = buttons();
      const int count = (int)b.size();
      switch (n) {
        case Nav::Left:
          for (int i = button_ - 1; i >= 0; --i)
            if (b[i].enabled) { button_ = i; break; }
          break;
        case Nav::Right:
          for (int i = button_ + 1; i < count; ++i)
            if (b[i].enabled) { button_ = i; break; }
          break;
        case Nav::Accept:
          if (button_ < count && b[button_].enabled) {
            log("button " + b[button_].label);
            b[button_].run();
          }
          break;
        case Nav::Up: {
          Page* p = current_page();
          if (p && p->can_take_cursor(*this)) enter_pane(true);
          else zone_ = Zone::List;
          break;
        }
        case Nav::Back:
          zone_ = Zone::List;
          break;
        default: break;
      }
      break;
    }
  }
}

// ------------------------------------------------------------------------------------------------------------------
// input: the shortcut, the release latch, navigation events with repeat, key capture
// ------------------------------------------------------------------------------------------------------------------
namespace {
bool key(const RawInput& in, ImGuiKey k) { return k != ImGuiKey_None && in.key_down && in.key_down(k); }
bool any_keyboard_key(const RawInput& in) {
  if (!in.key_down) return false;
  for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_GamepadStart; ++k)
    if (in.key_down((ImGuiKey)k)) return true;
  return false;
}
bool any_pad_button(const Pad& p) {
  return p.up || p.down || p.left || p.right || p.a || p.b || p.x || p.y || p.lb || p.rb || p.start || p.back || p.l3 ||
         p.r3 || std::fabs(p.stick_x) > 0.5f || std::fabs(p.stick_y) > 0.5f;
}
}  // namespace

void Menu::make_navs(const RawInput& in, float dt) {
  constexpr int kNavs = (int)Nav::Clear + 1;
  bool down[kSources][kNavs] = {};
  bool (&keys)[kNavs] = down[0];
  keys[(int)Nav::Up] = key(in, ImGuiKey_UpArrow);
  keys[(int)Nav::Down] = key(in, ImGuiKey_DownArrow);
  keys[(int)Nav::Left] = key(in, ImGuiKey_LeftArrow);
  keys[(int)Nav::Right] = key(in, ImGuiKey_RightArrow);
  keys[(int)Nav::Accept] = key(in, ImGuiKey_Enter) || key(in, ImGuiKey_KeypadEnter) || key(in, ImGuiKey_Space);
  keys[(int)Nav::Back] = key(in, ImGuiKey_Escape) || key(in, ImGuiKey_Backspace);
  keys[(int)Nav::PrevEntry] = key(in, ImGuiKey_PageUp);
  keys[(int)Nav::NextEntry] = key(in, ImGuiKey_PageDown) || key(in, ImGuiKey_Tab);
  keys[(int)Nav::Clear] = key(in, ImGuiKey_Delete);
  for (int i = 0; i < 4; ++i) {
    const Pad& p = in.pads[i];
    if (!p.connected) continue;
    bool (&buttons)[kNavs] = down[1 + 2 * i];
    buttons[(int)Nav::Up] = p.up;
    buttons[(int)Nav::Down] = p.down;
    buttons[(int)Nav::Left] = p.left;
    buttons[(int)Nav::Right] = p.right;
    buttons[(int)Nav::Accept] = p.a;
    buttons[(int)Nav::Back] = p.b;
    buttons[(int)Nav::PrevEntry] = p.lb;
    buttons[(int)Nav::NextEntry] = p.rb;
    buttons[(int)Nav::Clear] = p.x;
    // One that is held back has to come well back, not only to tremble about the half way; or to stay below it for a quarter
    // of a second, for a stick whose own rest is not in the middle.
    const int s = 2 + 2 * i;
    const auto stick = [&](Nav n, float push) {
      float& below = below_half_way_[i][(int)n];
      below = push > 0.5f || !held_back_[s][(int)n] ? 0.0f : below + std::min(dt, 0.1f);
      down[s][(int)n] = push > 0.5f || (held_back_[s][(int)n] && push > 0.35f && below < 0.25f);
    };
    stick(Nav::Up, -p.stick_y);
    stick(Nav::Down, p.stick_y);
    stick(Nav::Left, -p.stick_x);
    stick(Nav::Right, p.stick_x);
  }

  // What a source holds while a row waits, while the menu is closed or as it opens does nothing, until that source has let it
  // go. All that counts is one press, whichever sources it is on.
  const bool emit = open_ && !opened_this_frame_ && !just_opened_ && !suppress_navs_;
  bool held[kNavs] = {};
  for (int s = 0; s < kSources; ++s)
    for (int i = 0; i < kNavs; ++i) {
      bool& back = held_back_[s][i];
      back = down[s][i] && (back || !emit);
      held[i] |= down[s][i] && !back;
    }

  for (int i = 0; i < kNavs; ++i) {
    const bool was = was_down_[i];
    was_down_[i] = held[i];
    if (!held[i]) {
      repeat_[i] = 0.0f;
      continue;
    }
    bool fire = !was;
    if (was && i <= (int)Nav::Right) {   // the four directions repeat while held
      const float before = repeat_[i];
      repeat_[i] += dt;
      const float first = 0.4f, every = 0.09f;
      if (repeat_[i] >= first && (before < first || std::floor((repeat_[i] - first) / every) != std::floor((before - first) / every)))
        fire = true;
    }
    if (fire && !capturing()) {
      nav_repeat_ = was;
      nav((Nav)i);
      nav_repeat_ = false;
    }
  }
}

bool Menu::update_input(const RawInput& in, float dt) {
  opened_this_frame_ = false;
  dropped_.clear();
  model_.settle(dt);
  const Shortcut& sc = shortcut();
  bool toggled = false;

  // the key (and a former key, for one release)
  const bool k = key(in, sc.key), lk = key(in, sc.legacy_key);
  if ((k && !key_was_down_) || (lk && !legacy_was_down_)) {
    log(std::string("shortcut: ") + ImGui::GetKeyName(k ? sc.key : sc.legacy_key));
    toggle();
    toggled = true;
  }
  key_was_down_ = k;
  legacy_was_down_ = lk;

  // the pad chords: one toggle per press of either; no new toggle until all four buttons are up
  bool sb = false, sk = false, any_chord_button = false;
  for (const Pad& p : in.pads) {
    if (!p.connected) continue;
    sb |= sc.start_back && p.start && p.back;
    sk |= sc.stick_clicks && p.l3 && p.r3;
    any_chord_button |= p.start || p.back || p.l3 || p.r3;
  }
  if ((sb || sk) && chord_armed_ && !toggled) {
    chord_armed_ = false;
    chord_held_ = 0.0f;
    quit_sent_ = false;
    log(std::string("shortcut: ") + (sb ? "Start+Back" : "L3+R3"));
    toggle();
    toggled = true;
  }
  if (!any_chord_button) chord_armed_ = true;
  if (sb && !chord_armed_) {
    chord_held_ += dt;
    if (sc.start_back_quit_hold > 0.0f && chord_held_ >= sc.start_back_quit_hold && !quit_sent_) {
      quit_sent_ = true;
      quit_held();
    } else if (hold_asked_ && unseen()) {   // held on, and the question never came onto the screen: still the way out
      hold_asked_ = false;
      log("shortcut: Start+Back held: quit (the question was not drawn)");
      if (hooks_.quit) hooks_.quit();
    }
  } else {
    chord_held_ = 0.0f;
    hold_asked_ = false;
  }
  if (toggled && open_) opened_this_frame_ = true;

  // a row that waits: for a key-binding row the first key pressed after every key was let go; a capture row asks the
  // host, once what chose the row (a key, A, the mouse) was let go
  suppress_navs_ = capturing() || after_answer_ > 0;
  if (after_answer_ > 0) --after_answer_;
  if (capturing()) {
    bool pad_a = false, pad_b = false, b_pressed = false;
    for (int i = 0; i < 4; ++i) {
      const Pad& p = in.pads[i];
      const bool b = p.connected && p.b;
      pad_a |= p.connected && p.a;
      pad_b |= b;
      b_pressed |= b && capture_b_up_[i];
      capture_b_up_[i] |= !b;
    }
    if (!capture_armed_) {
      // (a pad button that stays down for ever, a lever that is a button say, holds up a row for a second and no longer)
      capture_unarmed_for_ += dt;
      const bool pad_held = capture_unarmed_for_ < 1.0f && (capture_ ? pad_a || pad_b : pad_b);
      if (key(in, ImGuiKey_Escape)) {
        cancel_capture();
      } else if (!any_keyboard_key(in) && !pad_held && !(capture_ && in.mouse_down)) {
        capture_armed_ = true;
        if (const auto c = capture_)
          if (c->begin) c->begin();
      }
    } else if ((capture_ && key(in, ImGuiKey_Escape)) || (b_pressed && !(capture_ && capture_->b_is_answer))) {
      cancel_capture();
    } else if (capture_) {
      poll_capture();
    } else if (key(in, ImGuiKey_Escape)) {   // a key like any other once it has been held for a second; let go before that, it cancels
      capture_escape_for_ += std::clamp(dt, 0.001f, 0.1f);
      if (capture_escape_for_ >= 1.0f) take_key(ImGuiKey_Escape);
    } else if (capture_escape_for_ > 0.0f) {
      cancel_capture();
    } else if (in.key_down) {
      for (int kk = ImGuiKey_NamedKey_BEGIN; kk < ImGuiKey_GamepadStart; ++kk) {
        const ImGuiKey key_id = (ImGuiKey)kk;
        if (key_id == sc.key || key_id == sc.legacy_key) continue;
        if (in.key_down(key_id)) {
          take_key(key_id);
          break;
        }
      }
    }
  }

  make_navs(in, dt);
  just_opened_ = false;
  if (open_) undrawn_for_ += std::min(dt, 0.25f);   // until the next draw(); one hitch of the game's does not count for much

  // after closing, the game gets nothing until every key and button that was down is up
  bool anything = in.mouse_down || any_keyboard_key(in);
  for (const Pad& p : in.pads) anything |= p.connected && any_pad_button(p);
  latched_for_ = latch_ && !open_ ? latched_for_ + dt : 0.0f;
  if (latch_ && !open_ && (!anything || (latch_seconds > 0.0f && latched_for_ > latch_seconds))) latch_ = false;
  return owns_input();
}

// ------------------------------------------------------------------------------------------------------------------
// drawing
// ------------------------------------------------------------------------------------------------------------------
void Menu::draw(const Frame& f) {
  now_ = f.time;
  scale_ = layout_scale(f.display);
  const float part = rows_part(theme_, f.text_size);
  drawn_theme_.row_height = theme_.row_height * part;
  drawn_theme_.item_spacing.y = theme_.item_spacing.y * part;
  if (!status_.empty() && now_ >= status_until_) status_.clear();
  const bool pushed = f.font != nullptr;
  if (pushed) ImGui::PushFont(f.font, f.font->LegacySize);
  if (open_) {
    undrawn_for_ = 0.0f;
    hold_asked_ = false;
    draw_menu(f);
  }
  draw_notices(f);
  if (pushed) ImGui::PopFont();
}

void Menu::draw_menu(const Frame& f) {
  const Theme& t = drawn_theme_;
  const float s = scale_;
  detail::push_menu_style(t, s);

  const float margin = t.margin * s;
  // (a minimised window may say it is 0 wide)
  const float w = std::max(std::min(t.width * s, f.display.x - 2.0f * margin), 1.0f);
  // on end the window is narrower than the theme asks for: it gets as much higher, the label column gives way with it, the
  // left list (its words do not get shorter) half as much
  const float narrow = t.width > 0.0f ? w / (t.width * s) : 1.0f, end = on_end(f.display);
  const float h =
      std::max(std::min(t.max_height * s * (1.0f + (1.0f / narrow - 1.0f) * end), f.display.y - 2.0f * margin), 1.0f);
  const float columns = 1.0f + (narrow - 1.0f) * end, list_part = 1.0f + (std::sqrt(narrow) - 1.0f) * end;
  ImGui::SetNextWindowPos(ImVec2(f.display.x * 0.5f, f.display.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
  ImGui::Begin("Settings###ports_menu", nullptr,
               ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  // the right mouse button goes one step back inside an entry, as B does; from its first page it goes nowhere
  if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)) {
    if (capturing()) cancel_capture();
    else back_by_mouse();
  }
  const float line = ImGui::GetTextLineHeightWithSpacing();
  const float footer = ImGui::GetFrameHeightWithSpacing() + line + t.item_spacing.y * s * 2.0f;
  const float row_h = t.row_height * s;

  // the left list
  ImGui::BeginChild("##entries", ImVec2(t.list_width * s * list_part, -footer), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoNav);
  {
    ImDrawList* ldl = ImGui::GetWindowDrawList();
    bool actions_started = false;
    for (int i = 0; i < (int)entries_.size(); ++i) {
      Entry& e = entries_[i];
      if (e.type == Entry::Type::Action && !actions_started) {
        actions_started = true;
        ImGui::Dummy(ImVec2(0.0f, 2.0f * s));
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0.0f, 2.0f * s));
      }
      ImGui::PushID(i);
      const ImVec2 a = ImGui::GetCursorScreenPos();
      const float ew = ImGui::GetContentRegionAvail().x;
      const ImVec2 b(a.x + ew, a.y + row_h);
      ImGui::InvisibleButton("##entry", ImVec2(ew, row_h));
      if (ImGui::IsItemClicked()) {
        cancel_capture();
        if (i == entry_ && e.type == Entry::Type::Page && !e.stack.empty()) {   // the one it is in: back to its first page
          leave_page();
          drop_sub_pages(e);
          show_page();
        }
        select_entry(i, false);
        zone_ = Zone::List;
        if (e.type == Entry::Type::Action) nav(Nav::Accept);
      }
      const bool sel = i == entry_;
      if (sel) ldl->AddRectFilled(a, b, col(t.selected_bg), t.frame_rounding * s);
      else if (ImGui::IsItemHovered()) ldl->AddRectFilled(a, b, col(t.selected_bg, 0.5f), t.frame_rounding * s);
      if (sel && zone_ == Zone::List) detail::cursor_outline(ldl, a, b, t, s);
      const std::string badge = e.badge ? e.badge() : std::string();
      const float bw = badge.empty() ? 0.0f : ImGui::CalcTextSize(badge.c_str()).x + 8.0f * s;
      detail::text_in(ldl, ImVec2(a.x + 8.0f * s, a.y), ImVec2(b.x - bw - 4.0f * s, b.y), col(t.text), e.label.c_str());
      if (bw > 0.0f) ldl->AddText(ImVec2(b.x - bw, a.y + (row_h - ImGui::GetFontSize()) * 0.5f), col(t.marker), badge.c_str());
      ImGui::PopID();
    }
  }
  ImGui::EndChild();
  ImGui::SameLine();

  // the pane
  ImGui::BeginChild("##pane", ImVec2(0.0f, -footer), ImGuiChildFlags_None, ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar);
  // a sub page has the mouse's way back in its head line
  const auto has_way_back = [this] { return current_page() && !entries_[entry_].stack.empty() && !current_page()->has_own_way_back(); };
  float back_w = 0.0f;
  if (has_way_back()) {
    const char* const words = "<  Back";
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const ImVec2 size(ImGui::CalcTextSize(words).x + 20.0f * s, ImGui::GetFontSize() + 2.0f * ImGui::GetStyle().SeparatorTextPadding.y);
    ImGui::InvisibleButton("##back", size);
    if (ImGui::IsItemClicked()) {
      cancel_capture();
      pop();
    }
    ImGui::SetCursorScreenPos(at);
    if (has_way_back()) {
      const ImVec2 to(at.x + size.x, at.y + size.y);
      ImDrawList* pdl = ImGui::GetWindowDrawList();
      pdl->AddRectFilled(at, to, col(ImGui::IsItemHovered() ? t.frame_hot : t.frame_bg), t.frame_rounding * s);
      detail::text_in(pdl, at, to, col(t.text), words, 0.5f);
      back_w = size.x + 4.0f * s;
    }
  }
  if (Page* p = current_page()) {
    std::string crumb = entry_label();
    for (auto& sub : entries_[entry_].stack) crumb += "  >  " + sub->title();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + back_w);
    crumb = detail::middle_out(crumb, ImGui::GetContentRegionAvail().x - 2.0f * ImGui::GetStyle().SeparatorTextPadding.x);   // the end says where one is
    ImGui::SeparatorText(crumb.c_str());
    PaneContext ctx;
    ctx.scale = s;
    ctx.columns = columns;
    ctx.rows = rows_part(theme_, f.text_size);
    ctx.focused = zone_ == Zone::Pane;
    p->draw(*this, ctx);
  } else if (entry_ >= 0 && entry_ < (int)entries_.size()) {   // an action: say what A does
    const Entry& e = entries_[entry_];
    ImGui::SeparatorText(e.label.c_str());
    ImGui::TextColored(t.dim, "%s", ("A: " + e.label).c_str());
  }
  ImGui::EndChild();

  // the buttons and the hint line
  ImGui::Separator();
  auto b = buttons();
  if (button_ >= (int)b.size()) button_ = 0;
  if (zone_ == Zone::Buttons && !b[button_].enabled)
    for (int i = 0; i < (int)b.size(); ++i)
      if (b[i].enabled) { button_ = i; break; }
  for (int i = 0; i < (int)b.size(); ++i) {
    if (i) ImGui::SameLine();
    if (!b[i].enabled) ImGui::BeginDisabled();
    const bool hit = ImGui::Button(b[i].label.c_str(), ImVec2(std::max(120.0f * s, ImGui::CalcTextSize(b[i].label.c_str()).x + 24.0f * s), 0.0f));
    if (!b[i].enabled) ImGui::EndDisabled();
    if (zone_ == Zone::Buttons && i == button_) detail::cursor_outline(dl, ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), t, s);
    if (hit) {
      cancel_capture();
      log("button " + b[i].label);
      b[i].run();
      if (!open_) break;
    }
  }
  if (!status_.empty()) {
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    const std::string shown = detail::middle_out(status_, ImGui::GetContentRegionAvail().x);
    ImGui::TextColored(status_error_ ? t.bad : t.good, "%s", shown.c_str());
  }
  {
    const Page* page = zone_ == Zone::Pane ? current_page() : nullptr;
    const std::string clears = page ? page->clear_word(*this) : std::string();
    const std::string keys = "A choose   B back" + (clears.empty() ? "" : "   X " + clears), pages = "   LB / RB page";
    const Shortcut& sc = shortcut();
    const std::string one_chord = std::string(ImGui::GetKeyName(sc.key)) + (sc.start_back ? " or Start+Back" : sc.stick_clicks ? " or L3+R3" : "");
    // where the line is too short for all of it, what is needed least goes first: the second pad shortcut, the pages, the
    // shortcut (B gets out as well)
    const std::string hints[] = {keys + pages + "   " + shortcut_words() + " closes", keys + pages + "   " + one_chord + " closes",
                                 keys + "   " + one_chord + " closes", keys};
    const float line_w = ImGui::GetContentRegionAvail().x, fw = ImGui::CalcTextSize(footer_text.c_str()).x;
    const auto pick = [&](float beside) {   // the first that leaves this much beside it
      return std::find_if(std::begin(hints), std::end(hints), [&](const std::string& h) { return ImGui::CalcTextSize(h.c_str()).x + beside <= line_w; });
    };
    const float beside = footer_text.empty() ? 0.0f : fw + 24.0f * s;
    const std::string* hint = pick(beside);
    // the footer text is left out where not even the shortest fits beside it; on end already before a hint is shortened
    const bool room = hint == std::begin(hints) || (hint != std::end(hints) && end <= 0.0f);
    if (!room) hint = pick(0.0f);
    if (hint == std::end(hints)) --hint;
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    ImGui::TextUnformatted(hint->c_str());
    if (!footer_text.empty() && room) {
      ImGui::SameLine(ImGui::GetWindowWidth() - t.window_padding.x * s - fw);
      ImGui::TextUnformatted(footer_text.c_str());
    }
    ImGui::PopStyleColor();
  }
  ImGui::End();
  ImGui::PopStyleColor(detail::kMenuStyleColours);
  ImGui::PopStyleVar(detail::kMenuStyleVars);
}

void Menu::draw_notices(const Frame& f) {
  if (notices_.empty()) return;
  const Theme& t = theme_;
  const float s = scale_ * rows_part(t, f.text_size);   // the padding, the gaps and the picture: as the menu's rows
  constexpr float kWidest = 0.45f;   // of the window's width, for a box that large text makes wider
  constexpr int kMaxShown = 3, kPlaces = (int)NoticeAt::BottomCentre + 1;   // the timed ones up at a time, in each place
  constexpr float kFadeIn = 0.25f, kFadeOut = 0.4f;
  const auto place = [this](const NoticeItem& n) { return n.placed ? n.at : notice_at; };
  const auto brightness = [&](const NoticeItem& n) {
    const float age = float(now_ - n.t0);
    const float b = n.leaving                                ? n.alpha0 * (1.0f - age / kFadeOut)
                    : age < kFadeIn                          ? n.alpha0 + age / kFadeIn
                    : !n.stays && age > n.seconds - kFadeOut ? (n.seconds - age) / kFadeOut
                                                             : 1.0f;
    return std::clamp(b, 0.0f, 1.0f);
  };

  int live[kPlaces] = {};
  for (const auto& n : notices_)
    if (n.slot >= 0 && !n.stays) ++live[(int)place(n)];
  std::vector<std::pair<std::string, std::string>> first_shown;
  for (auto& n : notices_) {
    if (n.slot < 0) {
      int& up = live[(int)place(n)];
      if (!n.stays && up >= kMaxShown) continue;
      if (!n.stays) ++up;
      do ++n.slot; while (std::any_of(notices_.begin(), notices_.end(), [&](const NoticeItem& o) { return &o != &n && o.slot == n.slot; }));
      n.t0 = now_;
      if (hooks_.notice_shown) first_shown.emplace_back(n.title, n.body);
    } else {
      if (n.t0 > now_) {   // the host's clock went back: on from here, as bright as it was
        n.t0 = now_;
        n.alpha0 = n.alpha;
      }
      if ((n.dropped && !n.leaving) || n.again) {   // from as bright as it is
        // (It goes on getting brighter while its text is set anew for every picture, which would else keep it at nothing.)
        const double age = now_ - n.t0;
        if (!n.dropped && (age < kFadeIn || age <= n.seconds - kFadeOut)) n.alpha = brightness(n);
        n.t0 = now_;
        n.alpha0 = n.alpha;
        n.leaving = n.dropped;
      }
    }
    n.again = false;
  }
  const auto is_over = [&](const NoticeItem& n) {
    return n.slot >= 0 && (n.leaving ? now_ - n.t0 >= kFadeOut : !n.stays && now_ - n.t0 >= n.seconds);
  };
  std::vector<std::string> over;   // for the log: those whose time it was, not those that were dropped
  if (hooks_.log)
    for (const auto& n : notices_)
      if (!n.leaving && is_over(n)) over.push_back("notice: " + notice_name(n.title, n.body) + " (its time is over)");
  notices_.erase(std::remove_if(notices_.begin(), notices_.end(), is_over), notices_.end());

  // The width goes with the text (the header says how): what it is for the normal text, times how much larger or smaller this one is.
  const float edge = 12.0f * scale_, normal = std::min(t.notice_width * scale_, f.display.x - 2.0f * edge);
  const float as_text = ImGui::GetFontSize() / std::max(t.text_px * scale_, 1.0f);
  const float wide = f.text_size == TextSize::Normal  ? normal
                     : f.text_size == TextSize::Large ? std::clamp(normal * as_text, normal, std::max(normal, kWidest * f.display.x))
                                                      : normal * std::clamp(as_text, 0.5f, 1.0f);
  const float full = std::floor(std::max(wide, 1.0f));
  const ImVec2 pad(t.window_padding.x * s, t.window_padding.y * s * 0.8f);
  const ImVec2 gap(std::floor(8.0f * s), std::floor(4.0f * s));   // between the picture and the text, the heading and the text
  struct Taken { bool bottom; float x0, x1, y0, y1; };   // y: from the edge on, with the gap to the next one
  std::vector<Taken> taken;
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, t.window_rounding * s);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, pad);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, gap);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, t.border);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, t.window_bg);
  ImGui::PushStyleColor(ImGuiCol_Border, t.notice_border);
  ImGui::PushStyleColor(ImGuiCol_Text, t.text);
  const ImVec4 heading = detail::seen_on(t.notice_title, t.window_bg);
  const auto box = [&](NoticeItem& n) {
    const NoticeAt at = place(n);
    const bool bottom = at == NoticeAt::BottomLeft || at == NoticeAt::BottomRight || at == NoticeAt::BottomCentre;
    const bool left = at == NoticeAt::TopLeft || at == NoticeAt::BottomLeft;
    const bool right = at == NoticeAt::TopRight || at == NoticeAt::BottomRight;
    n.alpha = brightness(n);

    // Its size is worked out here and not left to ImGui, which would have it one picture late when the text changes.
    const float icon = 56.0f * s, beside = n.icon.valid() ? icon + gap.x : 0.0f;
    const float room = std::max(full - 2.0f * pad.x - beside, 1.0f);   // for the text
    const bool titled = !n.title.empty() || n.body.empty();   // without a heading the text begins at the top
    const ImVec2 body = n.body.empty() ? ImVec2(0.0f, 0.0f) : ImGui::CalcTextSize(n.body.c_str(), nullptr, false, room);
    const float text_h = (titled ? ImGui::CalcTextSize(n.title.c_str()).y : 0.0f) + (titled && !n.body.empty() ? gap.y : 0.0f) + body.y;
    const float fits = titled ? full : std::min(std::ceil(body.x + beside + 2.0f * pad.x), full);
    const bool as_before = n.widest_font == ImGui::GetFontSize() && n.widest_full == full;
    n.widest = as_before ? std::max(n.widest, fits) : fits;
    n.widest_font = ImGui::GetFontSize();
    n.widest_full = full;

    const float height = std::floor(std::floor(std::max(text_h, n.icon.valid() ? icon : 0.0f)) + 2.0f * pad.y);
    // As near to the edge as the ones before it leave room: those of its own place, and a wide one of the place beside it.
    const float x = left ? edge : right ? f.display.x - edge : f.display.x * 0.5f, align = left ? 0.0f : right ? 1.0f : 0.5f;
    Taken here{bottom, x - n.widest * align, x + n.widest * (1.0f - align), edge, edge + height + 8.0f * s};
    for (size_t i = 0; i < taken.size();) {
      const Taken& o = taken[i++];
      const float apart = 8.0f * s;   // side by side only with as much between them as there is between two in a row
      if (o.bottom != bottom || o.x1 + apart <= here.x0 || o.x0 >= here.x1 + apart || o.y1 <= here.y0 || o.y0 >= here.y1) continue;
      here.y1 += o.y1 - here.y0;
      here.y0 = o.y1;
      i = 0;   // it may reach one now that it was clear of
    }
    taken.push_back(here);
    ImGui::SetNextWindowPos(ImVec2(x, bottom ? f.display.y - here.y0 : here.y0), ImGuiCond_Always, ImVec2(align, bottom ? 1.0f : 0.0f));
    ImGui::SetNextWindowSize(ImVec2(n.widest, height));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, n.alpha);
    char name[40];
    std::snprintf(name, sizeof name, "##pmenu_notice%d", n.slot);
    ImGui::Begin(name, nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());   // over the menu too
    if (n.icon.valid()) {
      // the picture and the text share one middle: the lower of the two moves down, by whole pixels
      const float picture_down = std::round(std::max(text_h - icon, 0.0f) * 0.5f);
      const float text_down = std::round(std::max(icon - text_h, 0.0f) * 0.5f);
      ImVec2 p = ImGui::GetCursorScreenPos();
      p.y = std::floor(p.y) + picture_down;   // on a whole pixel, as ImGui puts the text
      ImGui::GetWindowDrawList()->AddImage(ImTextureRef(n.icon.texture), p, ImVec2(p.x + icon, p.y + icon), n.icon.uv0, n.icon.uv1,
                                             col(ImVec4(1, 1, 1, 1)));   // comes and goes with the box
      ImGui::Dummy(ImVec2(icon, icon));
      ImGui::SameLine();
      ImGui::SetCursorPosY(ImGui::GetCursorPosY() + text_down);
    }
    ImGui::BeginGroup();
    if (titled) ImGui::TextColored(heading, "%s", n.title.c_str());
    if (!n.body.empty()) {
      ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + room);
      ImGui::TextUnformatted(n.body.c_str());
      ImGui::PopTextWrapPos();
    }
    ImGui::EndGroup();
    ImGui::End();
    ImGui::PopStyleVar();
  };
  for (const bool stays : {true, false})
    for (auto& n : notices_)
      if (n.slot >= 0 && n.stays == stays) box(n);
  ImGui::PopStyleColor(3);
  ImGui::PopStyleVar(5);
  // last: the host may send another one from either
  for (const std::string& line : over) log(line);
  for (const auto& n : first_shown) hooks_.notice_shown(n.first, n.second);
}

}  // namespace pmenu
