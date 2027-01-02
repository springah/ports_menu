// ports_menu: an in-game settings menu drawn with Dear ImGui, shared by several game ports.
//
// The library draws one screen: a flat list of entries on the left (categories, pages such as an achievements
// list or an updates page, and plain actions such as "Quit"), and the rows of the highlighted entry on the right.
// It is driven by a pad alone (D-pad / stick, A, B, LB / RB), by the keyboard, or by the mouse.
//
// What a host (a game) does:
//   1. Describes its settings once (Setting), each with the function that applies a new value at once.
//   2. Loads them from its store (IniFile, or a CallbackStore over its own config system) into a Model.
//   3. Builds a Menu: entries, and the rows of each category.
//   4. Every frame, open or not:  menu.update_input(raw, dt)  then, inside its ImGui frame,  menu.draw(frame), with the
//      font from pick_font(fonts, count, display) for the window's whole size, not only its height.
//      update_input returns true when the game must not see this frame's input (see "Input" below).
//   5. Lets its game run on behind the menu (the usual case), or, if it wants to hold the game while the menu is
//      open, gives Hooks::set_paused (optional; see "Pausing" below).
//
// The rules the library keeps, and a host can rely on:
//   - It never creates, updates or uploads a texture. Text is drawn with the font the host passes in Frame, pushed
//     at that font's own baked size only (fonts.h can add one to the host's atlas). Icons are textures the host
//     uploaded earlier, outside its overlay pass, and handed over as an ImTextureID (Icon); every page works without them.
//   - It uses ImGui windows of its own with ImGuiWindowFlags_NoNav: the host's ImGui navigation flags do not
//     matter, and the menu's focus is its own (see Nav).
//   - One shortcut opens and closes it in every game (Shortcut, defined once in shortcut.cpp).
//   - It opens with the cursor in the left list, on the page entry it was last on (the first one the first time);
//     never on an action, also when it was closed from one or by way of one. Each page remembers its own row. Both
//     last as long as the Menu object; nothing of it is stored. The one exception is Menu::open_at, for a host's
//     second key: it opens on the entry the host names, with the cursor in that page. The next plain open is again
//     where the player was before, unless the player went to another entry during that visit.
//   - Loading never writes. The file is written only when a value was changed from the one that was loaded: a value
//     the library reads in its own form ("yes" as true, a slider off its step, an unusable value) stays in the file
//     as it is until then. (A slider off its step shows the nearest one. Once the player has moved it, what the row
//     shows is what is applied and written, also when it is that nearest step; Undo puts back the value of the file.)
//
// A host's second key (optional): on its press call menu.toggle_at("Achievements") before that frame's
// update_input(), and not while menu.capturing() (the key is then the answer to the waiting row). So that no key row can take
// it, it is a KeyBind setting of the Model as well: with a row if the player may change it, else without one and with an empty
// `key`, which keeps it out of the store.
//
// Pausing (contract):
//   Pausing is not required and is not the expected default. The game normally keeps running behind the open menu
//   (its own time, its picture and its sound go on); what it does not get while the menu is open is input (see
//   "Input" below). The menu opens and works the same with or without a pause hook.
//   A host that wants to hold its game may give hooks.set_paused. The menu then calls set_paused(true) when it opens
//   and set_paused(false) when it has closed (and from its destructor if it is destroyed open); sub pages are part
//   of the menu and do not call it again. Notices (Menu::notice) never call it. Without the hook nothing is called.
//   While paused that host STOPS: the game's own time (its frame / tick function), and all input to the game.
//   While paused that host KEEPS RUNNING: presenting (the last game picture, redrawn every frame with the menu on
//   it), the menu itself, the audio device (playing silence or the game's paused state, never stopping the device),
//   and the window's message / event pump. A setting applied while paused should take effect on that last picture
//   where it can (aspect ratio, scaling, brightness); a setting that only shows once the game draws again simply
//   shows when the menu closes.
//
// Input (contract):
//   update_input() is the only way the shortcut reaches the menu, and its answer is the only thing a host asks.
//   true means: this frame's keyboard, pad and mouse belong to the menu, the game gets a neutral pad, no keys and
//   no mouse. It is true while the menu is open, on the frame the shortcut opened it, and after it closed until
//   nothing of what the menu can be driven with is held any more (so neither the shortcut press nor the B / Esc that
//   closed the menu reaches the game): the keys, the mouse buttons, and in RawInput the pads' buttons, D-pad and left
//   stick (past half way). Menu::latch_seconds can put an end to that wait.
//   The triggers, the right stick and whatever else a host has (pedals, paddles) are not in RawInput and hold up
//   nothing: the menu has no use for them, so none of them can be a press that was meant for the menu, and a player who
//   closes it with the accelerator down wants to drive on. A host that sees it otherwise keeps them back itself.
//   What was held before the menu opened, or as it opened, does not navigate: it has to be let go and pressed again. That
//   goes for each source by itself (the keyboard, and of each pad the stick and the rest): a stick that never comes back to
//   its middle, or a lever left on a button, does not navigate and does not stand in the way of another source. What a host
//   merges into one Pad is one source: where a wheel's buttons and a gamepad's arrive as the same pad, a lever left on B
//   takes that gamepad's B with it. Esc, the shortcut and the mouse still work.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "imgui.h"

namespace pmenu {

// ------------------------------------------------------------------------------------------------------------------
// The shortcut: ONE definition for every game (src/shortcut.cpp). A host forwards input; it does not pick keys.
// ------------------------------------------------------------------------------------------------------------------
struct Shortcut {
  ImGuiKey key;                 // keyboard: opens and closes
  ImGuiKey legacy_key;          // keyboard: a former key that still works for one release (ImGuiKey_None = none)
  bool start_back;              // pad: Start and Back pressed together open and close
  float start_back_quit_hold;   // pad: Start + Back held this many seconds asks whether to quit (Menu::quit_entry; 0 = never)
  bool stick_clicks;            // pad: both stick clicks (L3 + R3) together open and close
};
const Shortcut& shortcut();
// The words a hint line uses for the shortcut, e.g. "F4, Start+Back or L3+R3".
std::string shortcut_words();
// For a game's transition release only: the key it used before (F2 in one port). Call once at start.
void set_legacy_key(ImGuiKey key);

// ------------------------------------------------------------------------------------------------------------------
// Raw input, as the host reads it this frame. Every field is "held now"; the library finds the presses.
// ------------------------------------------------------------------------------------------------------------------
struct Pad {
  bool connected = false;
  bool up = false, down = false, left = false, right = false;   // D-pad
  float stick_x = 0.0f, stick_y = 0.0f;                         // left stick, -1..1, +y = down
  bool a = false, b = false, x = false, y = false;
  bool lb = false, rb = false, start = false, back = false, l3 = false, r3 = false;
};
struct RawInput {
  Pad pads[4];
  // Is this key held? The host answers from its own keyboard state. Null = no keyboard.
  std::function<bool(ImGuiKey)> key_down;
  // Any mouse button held (for the release latch after closing). Optional.
  bool mouse_down = false;
};

// The menu's own navigation events. update_input() makes them from RawInput; a test can send them with Menu::nav().
// Clear (pad X, keyboard Delete) empties a key row, or sets a capture row back to automatic.
enum class Nav { Up, Down, Left, Right, Accept, Back, PrevEntry, NextEntry, Clear };

// ------------------------------------------------------------------------------------------------------------------
// Settings
// ------------------------------------------------------------------------------------------------------------------
enum class Kind { Toggle, Choice, Slider, KeyBind };
// When a change takes effect. Now is the rule; NextStart is for the rare setting a game truly cannot change while
// it runs, and the row says so.
enum class When { Now, NextStart };

struct Choice {
  std::string value;   // as stored ("auto")
  std::string label;   // as shown ("Auto (no tearing, no waiting)")
};

// Values are text, in the form the store keeps them: "true" / "false", a choice's value, a whole number, a key name.
// A KeyBind value holds ImGui's key names: one, several separated by commas ("UpArrow, W"), or none (empty). It is
// kept and shown as it was stored; a key pressed in the menu replaces the whole value. A host whose settings use other
// key names gives Hooks::key_name.
struct Setting {
  std::string id;             // unique, stable; also the name in logs and test scripts
  std::string label;          // what the row says
  std::string help;           // one or two sentences under the rows when the row has the cursor (optional)
  Kind kind = Kind::Toggle;
  std::string fallback;       // the value when the store has none
  std::vector<Choice> choices;              // Choice
  int min = 0, max = 100, step = 1;         // Slider
  std::string unit;                         // Slider: shown after the number ("%", " ms")
  When when = When::Now;
  // Where the store keeps it. An empty section = the lines at the top of the file, before any [section]. An empty
  // key = not stored at all: the setting starts at its fallback and is never read or written.
  std::string section, key;
  // Runs at once on every change (and on Undo), on the thread that draws the menu. Null = nothing to apply live.
  std::function<void(const std::string& value)> apply;

  // Choice only, off by default: keep a value that is not in `choices` (one typed into the file by hand) instead of
  // taking the fallback. It becomes one more choice at the end of the list, for as long as the Model lives, and is
  // saved as it was. With no `choices` at all this makes a free-text setting, e.g. what a capture row found.
  bool keep_unlisted = false;
  std::function<bool(const std::string& value)> accept_unlisted;          // null = any value but an empty one
  std::function<std::string(const std::string& value)> unlisted_label;    // null = the value itself

  // KeyBind only: the part of the game in which the key counts, in a word of the host's own ("driving", "menus"). Two
  // settings with different scopes are never in use at the same time, so they may hold the same key. Empty (the
  // default) = everywhere: such a key is shared with no other setting.
  std::string key_scope;

  // For a When::Now setting whose change does not always act at once, such as a device that switches off at once but on
  // only at the next start: asked with the present value, every frame the row is shown, whether that value still waits
  // for the next start. While it answers true the row has the star and the note of a NextStart setting; `apply` runs on
  // every change either way. Null = never.
  std::function<bool(const std::string& value)> waits;

  // Seconds a new value must stand before `apply` gets it, for a change that is no pleasure to go through one by one on
  // the way to the wanted value (the size of the window, say). The row shows the new value at once; the values passed on
  // the way are never applied, nor is one that comes back to what is in force. Undo, and closing the menu, do not wait.
  // 0 (the default) = at once. Menu::update_input counts the time (Model::settle, for a host without a Menu).
  float settle = 0.0f;
};
bool may_share_key(const Setting& a, const Setting& b);   // both have a scope, and not the same one

bool parse_bool(const std::string& text, bool& out);   // true/false, on/off, yes/no, 1/0 (any case)
std::vector<std::string> split_keys(const std::string& value);   // a KeyBind value's key names: "Up, W" -> "Up", "W"

struct Change {
  std::string section, key, value;
};

// Where settings live. A store need not be an ini file: a game with its own config system wraps it in a
// CallbackStore.
class Store {
 public:
  virtual ~Store() = default;
  virtual bool read(const std::string& section, const std::string& key, std::string& value) = 0;
  // Writes these values; everything else in the store stays as it is. `why` says what went wrong.
  virtual bool write(const std::vector<Change>& changes, std::string* why) = 0;
};

// An ini file edited in place: comments, blank lines, unknown keys and the line ends survive; a changed key keeps
// its line and its trailing comment; a new key goes at the end of its section, a new section at the end of the file.
// An empty section name means the lines before the first [section]; a new key there goes after the last such key, or,
// when there is none, under the comment the file starts with.
// Section and key names compare without case. Written through a temporary file and a rename. A UTF-8 byte order mark at
// the start of the file is skipped when reading and stays where it was; a file without one gets none.
// The template is for a file that does not exist yet. One that is there but cannot be read in full is never written over:
// write() fails and says so.
class IniFile final : public Store {
 public:
  // The path is UTF-8, on Windows too.
  explicit IniFile(std::string path, std::string template_text = std::string());
  bool read(const std::string& section, const std::string& key, std::string& value) override;
  bool write(const std::vector<Change>& changes, std::string* why) override;
  const std::string& path() const { return path_; }
  // The text-only halves, for tests and for hosts that hold the text themselves.
  static bool get(const std::string& text, const std::string& section, const std::string& key, std::string& value);
  static void set(std::string& text, const std::string& section, const std::string& key, const std::string& value);

 private:
  std::string path_, template_;
};

class CallbackStore final : public Store {
 public:
  using Reader = std::function<bool(const std::string& section, const std::string& key, std::string& value)>;
  using Writer = std::function<bool(const std::vector<Change>& changes, std::string* why)>;
  CallbackStore(Reader r, Writer w) : read_(std::move(r)), write_(std::move(w)) {}
  bool read(const std::string& s, const std::string& k, std::string& v) override { return read_ && read_(s, k, v); }
  bool write(const std::vector<Change>& c, std::string* why) override { return write_ && write_(c, why); }

 private:
  Reader read_;
  Writer write_;
};

class Model {
 public:
  // Before load(). The Setting stays where it is as long as the Model lives; its `help` may be changed at any time.
  Setting& add(Setting s);
  const Setting* find(const std::string& id) const;
  const std::vector<std::unique_ptr<Setting>>& settings() const { return settings_; }

  // Reads every setting from the store (a missing or unusable value takes its fallback). Applies nothing: the game
  // starts with these values its own way; apply_all() runs every apply function once if it wants that instead.
  void load(Store& store);
  void apply_all();

  const std::string& get(const std::string& id) const;
  bool get_bool(const std::string& id) const;
  int get_int(const std::string& id) const;

  // The new value, checked and put in its stored form; runs the setting's apply at once (When::Now), or once it has
  // settled (Setting::settle). False when the value is not valid for the setting or is what it already was.
  bool set(const std::string& id, const std::string& value);
  // Time passes for the values that have not settled yet; settle_now applies them all. A Menu calls both.
  void settle(float dt);
  void settle_now();
  // The host changed this setting itself, outside the menu, and has stored it (a fullscreen key that is remembered at
  // once, say): takes the value without applying it, and with nothing to save or to undo for it. False when the value
  // is not valid for the setting.
  bool adopt(const std::string& id, const std::string& value);
  // One step of a row: a toggle flips, a choice moves to its neighbour, a slider moves by its step (dir -1 / +1).
  bool step(const std::string& id, int dir);
  // The value in its stored form, or false when it is not valid for the setting.
  static bool normalise(const Setting& s, const std::string& in, std::string& out);
  std::string shown(const std::string& id) const;   // a choice's label, a slider's number with its unit, ...
  // A Choice setting's choices, with any kept unlisted value at the end (Setting::keep_unlisted).
  std::vector<Choice> choices(const std::string& id) const;
  // The KeyBind setting that uses this key, `except_id` and those that may share a key with it aside; null when the
  // key is free (for `except_id`).
  const Setting* key_user(const std::string& key, const std::string& except_id = std::string()) const;

  // Back to the fallback, applying each value that changes. Part of the open menu's session: Undo puts them back.
  // (A slider that only shows its fallback as the step nearest to what the store has gets it now.)
  // A KeyBind setting whose fallback holds a key that a setting uses which is not reset with it stays as it is, as if that key
  // had been pressed for it: no key is on two rows afterwards. `kept` gets the ids of those.
  bool reset(const std::string& id);                      // false when it was at its fallback already, or stays as it is
  int reset_some(const std::vector<std::string>& ids, std::vector<std::string>* kept = nullptr);   // how many changed
  int reset_all();

  // The menu opened: the values to go back to.
  void begin_session();
  bool session_changed() const;
  // Puts back every value from when the menu opened, applying each one that changes. Returns how many.
  int undo();
  // Writes the values that differ from what the store last had. Returns false on a write error (why says it).
  bool save(Store& store, int* written = nullptr, std::string* why = nullptr);
  bool unsaved() const;
  // A NextStart setting whose value is not the one this run started with, or one whose Setting::waits says so.
  bool waits_for_restart(const std::string& id) const;

 private:
  bool put_back(const std::string& id);   // to its fallback, whoever has its key
  void take(const Setting& s, const std::string& v);   // the new value, already checked
  void hand_over(const Setting& s, bool at_once);   // the present value to apply, now or when it has settled
  void apply_settled(const Setting& s);
  // A slider whose value in the store is not one of its steps: what the store has (`raw`), and the step it is shown as.
  struct OffStep {
    std::string raw, shown;
    bool touched = false, touched_before = false;   // changed since it was loaded; ... when this session began
  };
  Setting* find_mut(const std::string& id);
  bool usable(const Setting& s, const std::string& in, std::string& out) const;   // normalise, or a kept value
  void keep_if_unlisted(const Setting& s, const std::string& value);
  std::vector<std::unique_ptr<Setting>> settings_;
  std::map<std::string, std::string> value_, stored_, session_, started_;
  std::map<std::string, OffStep> off_step_;
  std::map<std::string, std::string> in_force_; // settings with a settle time: the value apply last had
  std::map<std::string, float> settling_;         // ... and the seconds left for a new one
  std::map<std::string, std::vector<Choice>> unlisted_;   // per setting: the values kept beside its choices
};

// ------------------------------------------------------------------------------------------------------------------
// Rows and pages
// ------------------------------------------------------------------------------------------------------------------
class Menu;
class Page;

enum class Tone { Normal, Dim, Marker, Good, Bad };

// An icon is a texture the host has already uploaded (outside its overlay pass) and the part of it to draw.
struct Icon {
  ImTextureID texture = ImTextureID_Invalid;
  ImVec2 uv0 = ImVec2(0, 0), uv1 = ImVec2(1, 1);
  bool valid() const { return texture != ImTextureID_Invalid; }
};

// A row that waits for something only the host can detect: which axis moved, which button of some device was pressed.
// It looks and works like a key row: A starts it, the menu's navigation is held while it waits, B or Esc cancels (a press of
// B: one that is down as the row is chosen, such as a lever that is that button, says nothing until it has been up).
// The host does the detecting and keeps the value itself. A value that should follow Undo and the menu's save can be
// kept in a Setting without a row of its own (see Setting::keep_unlisted).
//   begin   the press that chose the row has been let go: start looking (take the rest position of the axes now)
//   poll    every update_input() from the next one on, until it answers Done (the host has taken the new value) or
//           GaveUp (nothing came in time, no device). For GaveUp the menu says "Nothing detected."; a host that knows
//           better calls Menu::status() before it answers.
//   cancel  B, Esc, a mouse click, or the menu closed while it waited: stop looking, keep the old value
// Each begin is followed by exactly one of Done, GaveUp or cancel.
struct Capture {
  enum class Poll { Waiting, Done, GaveUp };
  std::function<void()> begin;
  std::function<Poll()> poll;
  std::function<void()> cancel;
  std::function<void()> clear;                 // optional: pad X or Delete on the row (not while it waits)
  std::string clear_word = "clear";            // what the hint line calls that ("automatic")
  std::string prompt = "Press or turn it (B or Esc cancels)";   // shown in the row while it waits
  // Pad B is an answer like any other, not a cancel: for a device whose buttons reach the menu as pad buttons too. Esc,
  // a mouse click and closing the menu still cancel. The press that ended the wait is kept from the menu's navigation
  // also when the pad shows it a frame later than the device. The host's `prompt` should not promise B then.
  bool b_is_answer = false;
};

struct Row {
  enum class Type { Setting, Text, Action, Open, Heading, Capture, Progress };
  Type type = Type::Text;
  std::string label;
  std::string setting_id;                                // Setting
  std::function<std::string()> value;                    // Text, Capture: the right-hand text. Action: the button's.
                                                         // Progress: the text on the bar (optional)
  Tone tone = Tone::Normal;                              // Text
  std::function<void()> run;                             // Action
  std::function<std::unique_ptr<Page>()> open;           // Open: makes the sub page
  pmenu::Capture capture;                                // Capture
  std::function<bool()> enabled;                         // null = enabled
  std::string help;                                      // all but Setting: shown like a setting's help
  // Text, Progress: the row can take the cursor, so that its help can be read (a long path in full, say). A does nothing
  // on it. Off by default: the cursor passes over such a row.
  bool takes_cursor = false;
  std::function<float()> fraction;                       // Progress: how full the bar is, 0 to 1; asked every frame

  static Row setting(std::string id);
  static Row text(std::string label, std::function<std::string()> value, Tone tone = Tone::Normal);
  static Row action(std::string label, std::string button, std::function<void()> run);
  static Row open_page(std::string label, std::function<std::unique_ptr<Page>()> make);
  static Row heading(std::string label);
  static Row capturing(std::string label, std::function<std::string()> value, pmenu::Capture capture);
  // A bar for something that runs, such as a download; `text` ("12.3 of 38.7 MB") is drawn on it.
  static Row progress(std::string label, std::function<float()> fraction, std::function<std::string()> text = nullptr);
};

// What a page draws into: the right-hand pane, already begun as an ImGui child window.
struct PaneContext {
  float scale = 1.0f;        // layout scale (Theme sizes are multiplied by it)
  bool focused = false;      // the pad's cursor is in this pane
  float columns = 1.0f;      // Theme::label_width is multiplied by this as well: under 1 in a window higher than wide
  float rows = 1.0f;         // under 1 with small text: Theme::small_rows, tiny_rows. Menu::theme() has it in its row_height already
};

class Page {
 public:
  virtual ~Page() = default;
  virtual std::string title() const = 0;
  // The page became the one shown (also each time the menu opens on it).
  virtual void on_show(Menu&) {}
  // It is no longer the one shown: closed, covered by a sub page, another entry selected, the menu closed, or the Menu
  // destroyed while open. Each on_show is followed by exactly one on_leave, before the next page's on_show. For what must
  // not go on unseen, such as a test that runs. Calls `left`; it may change settings (they are saved), but must not open,
  // close or push anything.
  virtual void on_leave(Menu&) {
    if (left) left();
  }
  std::function<void()> left;   // optional: the host's own, for the pages of the library (RowsPage, ListPage, AskPage)
  // A navigation event while the cursor is in this page. Return true when used. Unused events: Back and Left go to
  // the left list (Back pops a sub page first), Down at the bottom goes to the buttons.
  virtual bool nav(Menu& menu, Nav n) = 0;
  // Called when the cursor comes into the page: from the list, from the buttons (from_below), by LB / RB, back from a
  // sub page, or by Menu::open_at. A plain open does not call it: the cursor starts in the left list.
  virtual void enter(Menu&, bool from_below) { (void)from_below; }
  // What Nav::Clear does where the cursor is, in a word for the hint line; empty = nothing.
  virtual std::string clear_word(const Menu&) const { return std::string(); }
  virtual bool can_take_cursor(const Menu&) const { return true; }
  // Pushed as a sub page it needs no "Back" for the mouse in its head line: it has a button of its own for that.
  virtual bool has_own_way_back() const { return false; }
  virtual void draw(Menu& menu, const PaneContext& ctx) = 0;
  // Where the cursor is, in words (tests and logs).
  virtual std::string describe() const { return title(); }
};

// A page of rows: every category, and sub pages such as "Keyboard keys" or an updates page. Rows are asked for
// every frame, so a page can change as its state does.
// The help area under the rows is as high as the longest help on the page needs, from two lines to six (what is longer
// is cut off): it depends on the page's rows, not on the cursor, so the rows stay where they are as the cursor moves.
// The row of a Choice setting opens a list of all its choices (A, Enter, or a click on the value), over the rows by it: Up and
// Down go through it, A or a click takes one, B, the right mouse button or a click beside it leaves the value as it was. Nothing
// is set, applied or saved before one is taken. Left and Right on the row step through the choices without the list.
class RowsPage final : public Page {
 public:
  RowsPage(std::string title, std::function<std::vector<Row>()> rows);
  std::string title() const override { return title_; }
  bool nav(Menu& menu, Nav n) override;
  void enter(Menu& menu, bool from_below) override;
  std::string clear_word(const Menu& menu) const override;
  bool can_take_cursor(const Menu& menu) const override;
  void draw(Menu& menu, const PaneContext& ctx) override;
  std::string describe() const override;
  void on_leave(Menu& menu) override;
  int cursor() const { return cursor_; }
  bool list_open() const { return !list_of_.empty(); }

 private:
  void open_list(Menu& menu, const std::string& setting_id);
  void take_choice(Menu& menu, const std::string& value);
  bool follow_list(Menu& menu);      // the choices may have changed: the cursor follows its value, or the list closes
  bool list_nav(Menu& menu, Nav n);
  // The open list, over the rows: `a` and `b` are the corners of the row's value, `top` where the rows begin.
  void draw_list(Menu& menu, const PaneContext& ctx, ImVec2 a, ImVec2 b, float top);
  bool focusable(const Menu& menu, const Row& r) const;
  bool activate(Menu& menu, const Row& r, int dir);
  static std::string row_key(const Row& r);
  void put_cursor(int i);            // onto this row of cached_, and remember which one it is
  void refresh();                    // asks for the rows again; the cursor follows its row
  bool on_remembered_row() const;
  std::string title_;
  std::function<std::vector<Row>()> rows_;
  std::vector<Row> cached_;
  int cursor_ = -1;
  std::string cursor_key_;
  bool scroll_to_cursor_ = false;
  std::string list_of_;              // the setting whose choices are open; empty = no list. Its row has the cursor
  std::string list_value_;           // the choice the list's cursor is on; list_cursor_ is its place
  int list_cursor_ = 0;
  bool scroll_list_ = false, center_list_ = false;
  ImVec2 list_a_, list_b_;           // where the list was drawn last
  bool list_by_click_ = false;       // opened by the mouse: the rest of a double click there is not a click beside it
  bool list_click_ = false;          // the mouse button went down for the list and is still down: no row's
};

// A page that asks: a title, a few lines of text, and one to three buttons under it, the cursor on the safe one ("Are you
// sure?" pages, or a paragraph to read with a single button). Made by an Open row or given to Menu::push. B is the same as
// going back without an answer.
struct AskButton {
  std::string label;
  // Runs after the page has closed: it needs no Menu::pop() (that would close the page below as well), and may push another
  // page or close the menu. Null = the button only closes the page.
  std::function<void()> run;
  bool stays = false;       // the page stays open and `run` decides
};
class AskPage final : public Page {
 public:
  // `text` is wrapped; a line break in it is kept. `safe` is the button the cursor starts on, whichever way it comes in.
  AskPage(std::string title, std::string text, std::vector<AskButton> buttons, int safe = 0);
  std::string title() const override { return title_; }
  void on_show(Menu& menu) override;
  void enter(Menu& menu, bool from_below) override;
  bool can_take_cursor(const Menu&) const override { return !buttons_.empty(); }
  bool has_own_way_back() const override {   // every button that does not stay closes the page
    for (const AskButton& b : buttons_)
      if (!b.stays) return true;
    return false;
  }
  bool nav(Menu& menu, Nav n) override;
  void draw(Menu& menu, const PaneContext& ctx) override;
  std::string describe() const override;

 private:
  void press(Menu& menu, int i);
  std::string title_, text_;
  std::vector<AskButton> buttons_;
  int safe_ = 0, cursor_ = 0;
};

// A list with one selected item and its description under it: an achievements list, a list of songs.
struct ListItem {
  std::string title;
  std::string detail;       // shown in the box under the list for the selected item
  std::string right;        // right-aligned on the row ("20 G")
  Icon icon;                // optional
  bool done = false;        // a green box with a tick; not done = an empty grey box, and the row dimmed
  // Optional: a second, dimmer line under the title (its translation, say). When any item has one, every row of the list
  // is as high as two lines. (The box under the list grows to fit its longest item, with or without second lines, up to
  // about half of the page; a second line of `detail` goes after a line break.)
  std::string second;
  // Its icon is not uploaded yet, or there is none for it in a list that has them: an empty plate in its place, so that
  // nothing moves when the icon comes.
  bool icon_room = false;
};
class ListPage final : public Page {
 public:
  // The items are asked for when the page is shown. A list that can change while it is on the screen gives `version`: any
  // number that changes when the items do. It is asked every frame while the page is shown, the items only when its answer
  // is a new one; the selection follows its item.
  ListPage(std::string title, std::function<std::string()> summary, std::function<std::vector<ListItem>()> items,
           std::function<uint64_t()> version = nullptr);
  std::string title() const override { return title_; }
  void on_show(Menu&) override;
  void enter(Menu& menu, bool from_below) override;
  bool nav(Menu& menu, Nav n) override;
  void draw(Menu& menu, const PaneContext& ctx) override;
  std::string describe() const override;
  int selected() const { return sel_; }

 private:
  void refresh();       // asks for the items again; the selection follows its item
  void select(int i);
  std::string title_;
  std::function<std::string()> summary_;
  std::function<std::vector<ListItem>()> items_;
  std::function<uint64_t()> version_;
  uint64_t seen_version_ = 0;
  std::vector<ListItem> cached_;
  int sel_ = 0;
  std::string sel_title_;
  bool scroll_ = true;
};

// ------------------------------------------------------------------------------------------------------------------
// The look. The defaults are the look of the first port's own settings screen; a game changes only what it is asked
// to. Sizes are at a 720-line window and are multiplied by the layout scale (the window's shorter side / 720, 1 to 3: its
// height, unless it stands on end). In a window that is higher than wide the two columns, list_width and label_width, also
// give way so that the values keep their room, and the menu may be higher than max_height by what it lost in width.
// ------------------------------------------------------------------------------------------------------------------
struct Theme {
  float text_px = 15.0f;              // the text size at scale 1 (the host bakes fonts; see pick_font)
  float large_from_px = 18.0f;        // ... and what TextSize::Large is one step up from
  float width = 900.0f;               // the menu window
  float max_height = 640.0f;          // ... never taller than this, nor than the display less a margin
  float margin = 12.0f;
  float list_width = 210.0f;          // the left list
  float label_width = 290.0f;         // rows: where the value column starts
  float window_rounding = 6.0f, frame_rounding = 4.0f, border = 1.0f;
  ImVec2 window_padding = ImVec2(16.0f, 14.0f);
  ImVec2 item_spacing = ImVec2(10.0f, 6.0f);
  float row_height = 30.0f;
  // With TextSize::Small and Tiny (Frame::text_size): the rows, the gaps between them and the notices, as a share of what they are
  // else (their padding and their picture; their width goes by the letters: see Menu::notice). The menu's window and its columns
  // stay. 1 = the same for every text size.
  float small_rows = 0.9f, tiny_rows = 0.8f;
  float window_alpha = 0.94f;
  ImVec4 window_bg = ImVec4(0.06f, 0.06f, 0.06f, 0.94f);
  ImVec4 title_bg = ImVec4(0.16f, 0.29f, 0.48f, 1.0f);
  ImVec4 frame_bg = ImVec4(0.16f, 0.29f, 0.48f, 0.54f);
  ImVec4 frame_hot = ImVec4(0.26f, 0.59f, 0.98f, 0.40f);
  ImVec4 accent = ImVec4(0.26f, 0.59f, 0.98f, 1.00f);     // check marks, slider fill, the cursor outline
  ImVec4 selected_bg = ImVec4(0.26f, 0.59f, 0.98f, 0.31f); // the highlighted entry and row
  ImVec4 border_col = ImVec4(0.43f, 0.43f, 0.50f, 0.50f);
  ImVec4 text = ImVec4(1.00f, 1.00f, 1.00f, 1.00f);
  ImVec4 dim = ImVec4(0.50f, 0.50f, 0.50f, 1.00f);
  ImVec4 marker = ImVec4(1.0f, 0.82f, 0.35f, 1.0f);       // gold, inside the windows only, not for notices: "new", "next start", a row
                                                          // that waits, a warning of the set-up window
  ImVec4 good = ImVec4(0.55f, 0.9f, 0.6f, 1.0f);
  ImVec4 bad = ImVec4(1.0f, 0.45f, 0.4f, 1.0f);
  // Notices have the menu's look: its background, border, rounding and text. These two are the colour of `accent`; a host
  // with an accent of its own sets them as well. (The heading is moved towards white or black where it could not be read.)
  ImVec4 notice_border = ImVec4(0.26f, 0.59f, 0.98f, 1.00f);
  ImVec4 notice_title = ImVec4(0.26f, 0.59f, 0.98f, 1.00f);
  float notice_width = 500.0f;                             // with a heading; the most without one, where the box fits its text
  float notice_seconds = 4.0f;
  // The set-up window (setup_look.h) lies on an empty, nearly black screen and not on the game's picture. In window_bg only its edge
  // would show, so its background is a little lighter; and a box to type in is a dark field in it, so that an empty one is not
  // taken for a wide button. A host with a window_bg of its own sets these two as well.
  ImVec4 setup_bg = ImVec4(0.105f, 0.115f, 0.135f, 1.0f);
  ImVec4 setup_field = ImVec4(0.03f, 0.035f, 0.045f, 1.0f);
};

// Picks the largest of the host's baked fonts that is not larger than theme.text_px * scale (or the smallest).
ImFont* pick_font(ImFont* const* fonts, int count, ImVec2 display, const Theme& theme = Theme());
float layout_scale(ImVec2 display);         // the shorter side / 720, from 1 to 3
// The player's own text size, for a host that offers one. Normal is the font above. Small is 0.825 of its size and Tiny 0.7,
// and in low windows not under 14 and 12 pixels unless that comes too near to it. Large is one step up from the step for
// large_from_px * scale, on the steps 15, 18, 22, 27, 33, 40, 50, 62, as long as a line still fits in a row. Of each, the largest
// baked font not over that (or the smallest). With the sizes add_fonts bakes, in pixels:
//
//   window, lines   720   800   900   1080   1440   2160
//   Tiny             12    12    13     16     20     30
//   Small            13    14    15     19     25     37
//   Normal           15    16    18     23     30     45
//   Large            22    22    27     33     40     62
//
// A host gives the size to pick_font and to Frame::text_size.
enum class TextSize { Tiny, Small, Normal, Large };
ImFont* pick_font(ImFont* const* fonts, int count, ImVec2 display, TextSize size, const Theme& theme = Theme());
// The word a host's settings file has for it: "tiny", "small", "large", in small letters or capitals; anything else is Normal.
// "larger", which there once was, is Large. The other way round, text_size_word gives one of the four words of today:
// text_size_word(text_size_of(word)) is what a host should hold and hand to its setting for a word from a file, so that it need not
// know the words itself.
TextSize text_size_of(std::string_view word);
const char* text_size_word(TextSize size);
// The same from the height alone: right only for a window that is not higher than wide.
ImFont* pick_font(ImFont* const* fonts, int count, float display_height, const Theme& theme = Theme());
float layout_scale(float display_height);

// ------------------------------------------------------------------------------------------------------------------
// The menu
// ------------------------------------------------------------------------------------------------------------------
enum class SaveRule {
  OnClose,       // the default: changes apply at once and are written when the menu closes; Undo puts back the
                 // values from when it opened
  SaveButton,    // changes apply at once; a Save button writes them; closing keeps them unsaved for this run
};

struct Hooks {
  std::function<void(bool paused)> set_paused;   // optional: true on open, false once closed; null = the game runs on
  // Start + Back held (Shortcut::start_back_quit_hold), where nothing can be asked: Menu::quit_entry says when. It quits at
  // once. Null = the hold does nothing at all.
  std::function<void()> quit;
  std::function<void(const std::string&)> log;   // one line per thing that happened (optional)
  // Optional: the menu has closed. Once per close, however it was opened and closed, last of all (after the save and
  // set_paused(false)). Not called when an open Menu is destroyed.
  std::function<void()> closed;
  // Optional: the host's own name for a key, as its KeyBind values hold it. Null = ImGui's names. An empty answer = the
  // host cannot use this key: it is refused and the status line says so.
  std::function<std::string(ImGuiKey)> key_name;
  // Optional: a notice is on the screen for the first time. Once per notice, one that stays included, from inside draw(); one
  // that waits for its turn is told when its turn comes. Not called again when its text is changed (Menu::notice_text).
  std::function<void(const std::string& title, const std::string& body)> notice_shown;
};

// Where notices sit. The first one is nearest the edge; the next ones go below it at the top, above it at the bottom. Each
// place has a row of its own; in it the notices that stay come first, then the timed ones, three of these at a time. Two
// on the same edge never lie on or touch each other: one that is so wide that it reaches the place beside it goes below (or above)
// what is there. In a very low window those at the top and those at the bottom can meet, and too many run off the far edge.
enum class NoticeAt { TopCentre, TopLeft, TopRight, BottomLeft, BottomRight, BottomCentre };

struct Frame {
  ImVec2 display = ImVec2(1280, 720);   // the window's size in pixels
  ImFont* font = nullptr;               // baked at its own size; null = ImGui's default font
  double time = 0.0;                    // seconds, from any start (for notices)
  TextSize text_size = TextSize::Normal;   // what `font` was picked for: lower rows go with small text (Theme::small_rows)
};

class Menu {
 public:
  Menu(Model& model, Store* store, Hooks hooks, Theme theme = Theme());
  ~Menu();

  // The left list, top to bottom.
  void add_category(std::string label, std::function<std::vector<Row>()> rows);
  void add_page(std::string label, std::unique_ptr<Page> page, std::function<std::string()> badge = nullptr);
  // An action, such as "Quit", asks before it runs: a page (AskPage) "Are you sure?" with `question` ("Quit the game?"; left
  // empty, the label and a question mark) and two buttons, "Go back" with the cursor on it, and the label. `asks` false: it
  // runs at once.
  void add_action(std::string label, std::function<void()> run, std::string question = std::string(), bool asks = true);

  // Every frame, open or not, before draw(). True = the game must not see this frame's input.
  bool update_input(const RawInput& in, float dt);
  bool owns_input() const;

  void draw(const Frame& f);
  // Whether draw() has anything to show: the menu is open, or a notice is up. A host whose overlay costs something
  // while it exists can leave out its ImGui frame when this is false.
  bool wants_draw() const { return open_ || !notices_.empty(); }

  void open();
  void close();
  void toggle() { is_open() ? close() : open(); }
  bool is_open() const { return open_; }
  // Opens straight onto the page entry with this label, the cursor in its rows (in the list when it has none to take
  // it); an open menu goes there. False, and nothing happens, when no page entry has that label.
  bool open_at(const std::string& entry_label);
  // Is there a page entry with this label, for open_at?
  bool has_page(const std::string& entry_label) const;
  // For a host's second key: closes the menu when it is open on that entry, else open_at.
  void toggle_at(const std::string& entry_label);

  // Notices: small boxes at the edge of the screen, shown with the menu open or closed, or never opened. They take no input,
  // never pause and never call set_paused. The heading (`title`) or the text (`body`) may be left empty. With a heading the
  // box is Theme::notice_width wide. Without one it fits its text, up to that width, and does not get narrower while it is up.
  // Both may hold line breaks. A text that is too long for a line is wrapped, a long word (a path) in the middle of it; a
  // heading is not wrapped but cut off. With both empty there is still a box, as wide as with a heading: drop one to hide it.
  // That width follows the player's text size (Frame::text_size), in every place alike: it is notice_width for the normal text and
  // larger or smaller by as much as the letters are, but large text makes no box wider than 0.45 of the window's width (or than it
  // is for the normal text, in a narrow window where that is more already).
  // Words that belong together, such as a key's name and what it does, stay on one line with a no-break space between them (U+00A0,
  // "\xC2\xA0" in UTF-8) in place of the space, as long as they fit on one.
  //
  // Threads: like all of Menu, these calls are only for the thread that calls draw(). Nothing here is locked, so a host that
  // has something to say on another thread keeps it in a queue of its own and makes the call on the drawing thread.
  // Icons: the texture has to exist before the first draw() after the call, and until the notice is gone. The library only
  // keeps its id; a host that makes it on the drawing thread does that outside its overlay pass, before it makes the call.
  //
  // One that goes by itself after `seconds` (0: Theme::notice_seconds): notice at notice_at, notice_in at a place of its own.
  // The answer is its handle for notice_text and notice_drop, never 0; most hosts do not need it.
  int notice(std::string title, std::string body = std::string(), Icon icon = Icon(), float seconds = 0.0f);
  int notice_in(NoticeAt at, std::string title, std::string body = std::string(), Icon icon = Icon(), float seconds = 0.0f);
  // One that stays until notice_drop: a count that runs, a line for the length of a race.
  int notice_keep(NoticeAt at, std::string title, std::string body = std::string(), Icon icon = Icon());
  // Other words in the same box, without a new fade. The time of a timed one starts again with every call, also with the same
  // words; for one that stays, the same words again cost nothing, so a host may call this every frame. False: there is no such
  // notice any more (its time was over, or it was dropped) and nothing happened; a host that wants it back sends a new one.
  bool notice_text(int handle, const std::string& title, const std::string& body = std::string());
  // Is it still there? Only a question: the time of a timed one goes on. True from the call that made it, also while it waits for its
  // turn, until its time is over or it is dropped. (The log hook hears of both ends.)
  bool notice_up(int handle) const;
  // It fades out now, a timed one too. A handle that is not there any more: nothing happens. (A new one at the same place
  // stands beside it until it is gone; where only the words change, notice_text is the better call. A timed one keeps its turn
  // among the three of its place until it has faded out.)
  void notice_drop(int handle);
  // A line by the buttons (the result of a save, an error).
  void status(std::string text, bool error);
  const std::string& status_text() const { return status_; }

  // Pushes a sub page over the current entry's page (B comes back). Used by Row::open_page. A row of the sub page may
  // call pop() (or close()) itself.
  void push(std::unique_ptr<Page> page);
  void pop();

  // Navigation, as update_input makes it (tests send it directly).
  void nav(Nav n);
  // The event being handled comes from a direction that is still held, not from a new press. A toggle does not flip on
  // one: held Right would switch it on and off ten times a second.
  bool nav_is_repeat() const { return nav_repeat_; }

  // A key-binding row is waiting for a key: the next key pressed is the binding, Esc or B cancels. Esc cancels when it is let
  // go; held for a second it is the binding itself (pad B cancels also then, and the shortcut closes the menu). A key another
  // KeyBind setting uses is refused, and the status line says which one has it, unless the two may share it
  // (Setting::key_scope). The shortcut and the legacy key are never taken: they close the menu here too.
  bool capturing_key() const { return !capture_id_.empty(); }
  void begin_capture(const std::string& setting_id);
  // A capture row is waiting for the host (see Capture). `label` names it in the log.
  void begin_capture(const std::string& label, const Capture& capture);
  // Either kind of row is waiting. The menu's navigation is held meanwhile.
  bool capturing() const { return capturing_key() || capture_ != nullptr; }
  void cancel_capture();

  Model& model() { return model_; }
  const Theme& theme() const { return drawn_theme_; }   // the host's, with the row height and the gaps as last drawn
  SaveRule save_rule = SaveRule::OnClose;
  NoticeAt notice_at = NoticeAt::TopCentre;   // may change at any time; notices without a place of their own move there
  std::string footer_text;   // e.g. the version, at the right of the hint line
  // The action that quits, by the label it was added with: Start + Back held opens the menu on its question. Hooks::quit is
  // called instead, at once, when there is no such action, when it does not ask, or when nobody could see the question: the
  // menu has been open for a second, on this hold or before it, and draw() was not called (or for half a second, and the
  // host has closed it again). The same when the question itself is not drawn for that long and the two are still held. That
  // is all the menu knows: a host whose draw() is called and whose picture still does not reach the screen needs a way out
  // of its own.
  std::string quit_entry = "Quit";
  // The longest the game waits after a close for what is held to be let go (see "Input" at the top); 0 = for ever. For a
  // host where a pad button can stay down for good (the lever of a gear shifter that is mapped to one), and that hides
  // from its game, by itself, what is still held then.
  float latch_seconds = 0.0f;

  // Where the cursor is (for tests and logs).
  enum class Zone { List, Pane, Buttons };
  Zone zone() const { return zone_; }
  int entry() const { return entry_; }
  std::string entry_label() const;
  Page* current_page() const;
  std::string focus_description() const;

  void log(const std::string& line) const;
  float scale() const { return scale_; }
  // Called by pages: the cursor leaves the page for the list (Left / Back) or the buttons (Down at the bottom).
  void leave_pane(Nav why);
  // Called by pages: the cursor is in the page from here on, where the page has put it (after a click that opens a list).
  void take_cursor();

 private:
  struct Entry {
    enum class Type { Page, Action } type = Type::Page;
    std::string label;
    std::unique_ptr<Page> page;
    std::function<std::string()> badge;
    std::function<void()> run;
    std::string question;                       // an action's; empty = it does not ask
    std::vector<std::unique_ptr<Page>> stack;   // sub pages pushed over `page`; of an action, its question while it is up
  };
  struct Button {
    std::string label;
    std::function<void()> run;
    bool enabled;
  };
  struct NoticeItem {
    int handle = 0;
    std::string title, body;
    Icon icon;
    bool placed = false;           // it has a place of its own, `at`; else it is where notice_at says
    NoticeAt at = NoticeAt::TopCentre;
    bool stays = false;            // until it is dropped; else for `seconds`
    float seconds = 0.0f;
    bool again = false;            // its text was changed: the next draw() starts its time again
    bool dropped = false;          // ... or has it fade out
    int slot = -1;                 // its ImGui window, from when it is first shown
    double t0 = 0.0;               // when it was first shown, or its time started again, or its last fade began
    float alpha0 = 0.0f;           // what it was at t0
    float alpha = 0.0f;            // ... and in the last draw()
    bool leaving = false;          // dropped, and fading since t0
    float widest = 0.0f;           // of a box that fits its text, with this font and at most this wide:
    float widest_font = 0.0f, widest_full = 0.0f;
  };
  int add_notice(NoticeItem n);
  NoticeItem* find_notice(int handle);
  void start_session();
  void drop_sub_pages(Entry& e);
  void show_page();              // current_page() is the one shown now: tells it, and the one before it
  void leave_page();
  void select_entry(int i, bool keep_zone);
  void enter_pane(bool from_below);
  void back_by_mouse();
  void ask();
  bool unseen() const;
  void quit_held();
  std::vector<Button> buttons();
  void draw_menu(const Frame& f);
  void draw_notices(const Frame& f);
  void take_key(ImGuiKey key_id);
  void finish_capture(const std::string& key_name);
  void poll_capture();
  void make_navs(const RawInput& in, float dt);

  Model& model_;
  Store* store_;
  Hooks hooks_;
  Theme theme_, drawn_theme_;
  std::vector<Entry> entries_;
  std::vector<NoticeItem> notices_;
  int last_notice_ = 0;          // the last handle given out
  bool open_ = false;
  bool paused_ = false;
  int entry_ = 0;
  int page_entry_ = -1;          // the last entry_ that was a page: where the menu opens
  bool direct_ = false;          // came here by open_at and the player has not gone to another entry since
  int before_entry_ = 0, before_page_entry_ = -1;   // entry_ and page_entry_ from before it: put back on close
  std::vector<std::unique_ptr<Page>> dropped_;      // closed sub pages, kept until the next update_input: a page may
                                                    // be closed by one of its own rows
  Page* shown_ = nullptr;        // told on_show and not yet on_leave
  Zone zone_ = Zone::List;
  int button_ = 0;
  std::string capture_id_;               // a key row waits: its setting
  std::shared_ptr<Capture> capture_;     // a capture row waits
  std::string capture_label_;
  bool capture_armed_ = false;           // what started the wait has been let go
  float capture_unarmed_for_ = 0.0f;
  float capture_escape_for_ = 0.0f;      // a key row: seconds Escape has been held since it listens
  bool capture_b_up_[4] = {};            // per pad: B has been up since the row was chosen, so that a press of it cancels
  int after_answer_ = 0;                 // frames in which its answer may still show on the pad (Capture::b_is_answer)
  std::string status_;
  bool status_error_ = false;
  double status_until_ = 0.0;
  double now_ = 0.0;
  float scale_ = 1.0f;
  // input
  bool latch_ = false;          // closed, but something that was down at close is still down
  float latched_for_ = 0.0f;
  bool opened_this_frame_ = false;
  bool just_opened_ = false;    // opened by the host since the last input: what is held now is not a navigation
  bool chord_armed_ = true;     // no chord button held since the last chord
  float chord_held_ = 0.0f;
  bool quit_sent_ = false;      // this hold has asked, or quit
  bool hold_asked_ = false;     // it asked, and the question has not been drawn yet
  float undrawn_for_ = 0.0f;    // seconds the menu has been open since the last draw(); stays as it is once it is closed
  bool key_was_down_ = false, legacy_was_down_ = false;
  std::map<int, float> repeat_;  // per Nav: seconds held (for repeat)
  std::map<int, bool> was_down_;
  static constexpr int kSources = 9;             // the keyboard; of each pad its buttons, and its stick
  std::map<int, bool> held_back_[kSources];      // per Nav: was held when it could not navigate, and not let go since
  std::map<int, float> below_half_way_[4];       // per pad and Nav: seconds a stick that is held back has been there
  bool nav_repeat_ = false;
  bool suppress_navs_ = false;   // a row waited this frame: what ended the wait is not also a navigation
};

}  // namespace pmenu
