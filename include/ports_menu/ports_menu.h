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
//   4. Every frame, open or not:  menu.update_input(raw, dt)  then, inside its ImGui frame,  menu.draw(frame).
//      update_input returns true when the game must not see this frame's input (see "Input" below).
//   5. Lets its game run on behind the menu (the usual case), or, if it wants to hold the game while the menu is
//      open, gives Hooks::set_paused (optional; see "Pausing" below).
//
// The rules the library keeps, and a host can rely on:
//   - It never creates, updates or uploads a texture. Text is drawn with the font the host passes in Frame, pushed
//     at that font's own baked size only. Icons are textures the host uploaded earlier, outside its overlay pass,
//     and handed over as an ImTextureID (Icon); every page works without them.
//   - It uses ImGui windows of its own with ImGuiWindowFlags_NoNav: the host's ImGui navigation flags do not
//     matter, and the menu's focus is its own (see Nav).
//   - One shortcut opens and closes it in every game (Shortcut, defined once in shortcut.cpp).
//   - It opens with the cursor in the left list, on the page entry it was last on (the first one the first time);
//     never on an action, also when it was closed from one or by way of one. Each page remembers its own row. Both last as long as the Menu object; nothing of it is stored.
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
//   every key and button that was down at that moment has been let go (so neither the shortcut press nor the B /
//   Esc that closed the menu reaches the game).
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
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
  float start_back_quit_hold;   // pad: Start + Back held this many seconds asks the game to quit (0 = never)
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
enum class Nav { Up, Down, Left, Right, Accept, Back, PrevEntry, NextEntry };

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
  std::string section, key;                 // where the store keeps it
  // Runs at once on every change (and on Undo), on the thread that draws the menu. Null = nothing to apply live.
  std::function<void(const std::string& value)> apply;
};

bool parse_bool(const std::string& text, bool& out);   // true/false, on/off, yes/no, 1/0 (any case)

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
// Section and key names compare without case. Written through a temporary file and a rename.
class IniFile final : public Store {
 public:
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
  Setting& add(Setting s);                       // before load()
  const Setting* find(const std::string& id) const;
  const std::vector<std::unique_ptr<Setting>>& settings() const { return settings_; }

  // Reads every setting from the store (a missing or unusable value takes its fallback). Applies nothing: the game
  // starts with these values its own way; apply_all() runs every apply function once if it wants that instead.
  void load(Store& store);
  void apply_all();

  const std::string& get(const std::string& id) const;
  bool get_bool(const std::string& id) const;
  int get_int(const std::string& id) const;

  // The new value, checked and put in its stored form; runs the setting's apply at once (When::Now). False when the
  // value is not valid for the setting or is what it already was.
  bool set(const std::string& id, const std::string& value);
  // One step of a row: a toggle flips, a choice moves to its neighbour, a slider moves by its step (dir -1 / +1).
  bool step(const std::string& id, int dir);
  // The value in its stored form, or false when it is not valid for the setting.
  static bool normalise(const Setting& s, const std::string& in, std::string& out);
  std::string shown(const std::string& id) const;   // a choice's label, a slider's number with its unit, ...

  // The menu opened: the values to go back to.
  void begin_session();
  bool session_changed() const;
  // Puts back every value from when the menu opened, applying each one that changes. Returns how many.
  int undo();
  // Writes the values that differ from what the store last had. Returns false on a write error (why says it).
  bool save(Store& store, int* written = nullptr, std::string* why = nullptr);
  bool unsaved() const;
  // A NextStart setting whose value is not the one this run started with.
  bool waits_for_restart(const std::string& id) const;

 private:
  Setting* find_mut(const std::string& id);
  std::vector<std::unique_ptr<Setting>> settings_;
  std::map<std::string, std::string> value_, stored_, session_, started_;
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

struct Row {
  enum class Type { Setting, Text, Action, Open, Heading };
  Type type = Type::Text;
  std::string label;
  std::string setting_id;                                // Setting
  std::function<std::string()> value;                    // Text: the right-hand text. Action: the button's text
  Tone tone = Tone::Normal;                              // Text
  std::function<void()> run;                             // Action
  std::function<std::unique_ptr<Page>()> open;           // Open: makes the sub page
  std::function<bool()> enabled;                         // null = enabled
  std::string help;                                      // Text / Action / Open: shown like a setting's help

  static Row setting(std::string id);
  static Row text(std::string label, std::function<std::string()> value, Tone tone = Tone::Normal);
  static Row action(std::string label, std::string button, std::function<void()> run);
  static Row open_page(std::string label, std::function<std::unique_ptr<Page>()> make);
  static Row heading(std::string label);
};

// What a page draws into: the right-hand pane, already begun as an ImGui child window.
struct PaneContext {
  float scale = 1.0f;        // layout scale (Theme sizes are multiplied by it)
  bool focused = false;      // the pad's cursor is in this pane
};

class Page {
 public:
  virtual ~Page() = default;
  virtual std::string title() const = 0;
  // The page became the one shown (also each time the menu opens on it).
  virtual void on_show(Menu&) {}
  // A navigation event while the cursor is in this page. Return true when used. Unused events: Back and Left go to
  // the left list (Back pops a sub page first), Down at the bottom goes to the buttons.
  virtual bool nav(Menu& menu, Nav n) = 0;
  // Called when the cursor comes into the page: from the list, from the buttons (from_below), by LB / RB, or back
  // from a sub page. Opening the menu does not call it: the cursor starts in the left list.
  virtual void enter(Menu&, bool from_below) { (void)from_below; }
  virtual bool can_take_cursor(const Menu&) const { return true; }
  virtual void draw(Menu& menu, const PaneContext& ctx) = 0;
  // Where the cursor is, in words (tests and logs).
  virtual std::string describe() const { return title(); }
};

// A page of rows: every category, and sub pages such as "Keyboard keys" or an updates page. Rows are asked for
// every frame, so a page can change as its state does.
class RowsPage final : public Page {
 public:
  RowsPage(std::string title, std::function<std::vector<Row>()> rows);
  std::string title() const override { return title_; }
  bool nav(Menu& menu, Nav n) override;
  void enter(Menu& menu, bool from_below) override;
  bool can_take_cursor(const Menu& menu) const override;
  void draw(Menu& menu, const PaneContext& ctx) override;
  std::string describe() const override;
  int cursor() const { return cursor_; }

 private:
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
};

// A list with one selected item and its description under it: an achievements list, a list of songs.
struct ListItem {
  std::string title;
  std::string detail;       // shown in the box under the list for the selected item
  std::string right;        // right-aligned on the row ("20 G")
  Icon icon;                // optional
  bool done = false;        // shown with a check mark; not done = dimmed
};
class ListPage final : public Page {
 public:
  ListPage(std::string title, std::function<std::string()> summary, std::function<std::vector<ListItem>()> items);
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
  std::vector<ListItem> cached_;
  int sel_ = 0;
  std::string sel_title_;
  bool scroll_ = true;
};

// ------------------------------------------------------------------------------------------------------------------
// The look. The defaults are the look of the first port's own settings screen; a game changes only what it is asked
// to. Sizes are at a 720-line window and are multiplied by the layout scale (window height / 720, 1 to 3).
// ------------------------------------------------------------------------------------------------------------------
struct Theme {
  float text_px = 18.0f;              // the text size at scale 1 (the host bakes fonts; see pick_font)
  float width = 900.0f;               // the menu window
  float max_height = 640.0f;          // ... never taller than this, nor than the display less a margin
  float margin = 12.0f;
  float list_width = 210.0f;          // the left list
  float label_width = 290.0f;         // rows: where the value column starts
  float window_rounding = 6.0f, frame_rounding = 4.0f, border = 1.0f;
  ImVec2 window_padding = ImVec2(16.0f, 14.0f);
  ImVec2 item_spacing = ImVec2(10.0f, 6.0f);
  float row_height = 30.0f;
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
  ImVec4 marker = ImVec4(1.0f, 0.82f, 0.35f, 1.0f);       // gold: "new", "next start", a notice's title
  ImVec4 good = ImVec4(0.55f, 0.9f, 0.6f, 1.0f);
  ImVec4 bad = ImVec4(1.0f, 0.45f, 0.4f, 1.0f);
  float notice_width = 500.0f;
  float notice_seconds = 4.0f;
};

// Picks the largest of the host's baked fonts that is not larger than theme.text_px * scale (or the smallest).
ImFont* pick_font(ImFont* const* fonts, int count, float display_height, const Theme& theme = Theme());
float layout_scale(float display_height);   // display_height / 720, from 1 to 3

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
  std::function<void()> quit;                    // Start + Back held (Shortcut::start_back_quit_hold); null = ignored
  std::function<void(const std::string&)> log;   // one line per thing that happened (optional)
};

struct Frame {
  ImVec2 display = ImVec2(1280, 720);   // the window's size in pixels
  ImFont* font = nullptr;               // baked at its own size; null = ImGui's default font
  double time = 0.0;                    // seconds, from any start (for notices)
};

class Menu {
 public:
  Menu(Model& model, Store* store, Hooks hooks, Theme theme = Theme());
  ~Menu();

  // The left list, top to bottom.
  void add_category(std::string label, std::function<std::vector<Row>()> rows);
  void add_page(std::string label, std::unique_ptr<Page> page, std::function<std::string()> badge = nullptr);
  void add_action(std::string label, std::function<void()> run, std::string confirm_text = std::string());

  // Every frame, open or not, before draw(). True = the game must not see this frame's input.
  bool update_input(const RawInput& in, float dt);
  bool owns_input() const;

  void draw(const Frame& f);

  void open();
  void close();
  void toggle() { is_open() ? close() : open(); }
  bool is_open() const { return open_; }

  // A notice at the top of the screen; shown with the menu open or closed; never calls set_paused.
  void notice(std::string title, std::string body = std::string(), Icon icon = Icon(), float seconds = 0.0f);
  // A line by the buttons (the result of a save, an error).
  void status(std::string text, bool error);

  // Pushes a sub page over the current entry's page (B comes back). Used by Row::open_page.
  void push(std::unique_ptr<Page> page);
  void pop();

  // Navigation, as update_input makes it (tests send it directly).
  void nav(Nav n);

  // A key-binding row is waiting for a key: the next key pressed is the binding, Esc cancels.
  bool capturing_key() const { return !capture_id_.empty(); }
  void begin_capture(const std::string& setting_id);

  Model& model() { return model_; }
  const Theme& theme() const { return theme_; }
  SaveRule save_rule = SaveRule::OnClose;
  std::string footer_text;   // e.g. the version, at the right of the hint line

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

 private:
  struct Entry {
    enum class Type { Page, Action } type = Type::Page;
    std::string label;
    std::unique_ptr<Page> page;
    std::function<std::string()> badge;
    std::function<void()> run;
    std::string confirm;
    std::vector<std::unique_ptr<Page>> stack;   // sub pages pushed over `page`
  };
  struct Button {
    std::string label;
    std::function<void()> run;
    bool enabled;
  };
  struct NoticeItem {
    std::string title, body;
    Icon icon;
    float seconds;
    double t0 = -1.0;
  };
  void select_entry(int i, bool keep_zone);
  void enter_pane(bool from_below);
  std::vector<Button> buttons();
  void draw_menu(const Frame& f);
  void draw_notices(const Frame& f);
  void finish_capture(const std::string& key_name);
  void make_navs(const RawInput& in, float dt);

  Model& model_;
  Store* store_;
  Hooks hooks_;
  Theme theme_;
  std::vector<Entry> entries_;
  std::vector<NoticeItem> notices_;
  bool open_ = false;
  bool paused_ = false;
  int entry_ = 0;
  int page_entry_ = -1;          // the last entry_ that was a page: where the menu opens
  Zone zone_ = Zone::List;
  int button_ = 0;
  int confirm_entry_ = -1;
  std::string capture_id_;
  bool capture_armed_ = false;
  std::string status_;
  bool status_error_ = false;
  double status_until_ = 0.0;
  double now_ = 0.0;
  float scale_ = 1.0f;
  // input
  bool latch_ = false;          // closed, but something that was down at close is still down
  bool opened_this_frame_ = false;
  bool chord_armed_ = true;     // no chord button held since the last chord
  float chord_held_ = 0.0f;
  bool quit_sent_ = false;
  bool key_was_down_ = false, legacy_was_down_ = false;
  std::map<int, float> repeat_;  // per Nav: seconds held (for repeat)
  std::map<int, bool> was_down_;
  bool suppress_navs_ = false;   // a key capture ended this frame: its key is not also a navigation
};

}  // namespace pmenu
