// The menu's look for a window that is not the menu: the set-up window a game shows before it starts (find the game's files,
// copy them, "Play"). Only the look: the pages, their words and what the buttons do are the game's, which goes on using plain ImGui
// widgets. It needs ImGui and a font and nothing else: no Menu, no Model, no input of the menu's, no running game.
//
//   // every frame, inside the host's ImGui frame, on the thread that draws it:
//   pmenu::SetupLook look;
//   look.display = io.DisplaySize;
//   look.font = pmenu::pick_font(fonts.data(), (int)fonts.size(), look.display, pmenu::text_size_of(word));
//   look.page = (int)page;
//   look.take_focus = focus_pending;              // true until setup_focus has been called on a page that has just come up
//   pmenu::SetupWindow window("A game v1.0##setup", look);
//   pmenu::setup_text("Where are your files?");
//   if (pmenu::setup_button("Add a file...")) ...
//   if (ImGui::BeginChild("##list", ImVec2(0, pmenu::setup_list_height(0)), ImGuiChildFlags_Borders)) ...
//   ImGui::EndChild();
//   pmenu::setup_foot();                          // from here on: always on the screen
//   pmenu::setup_focus(focus_pending);
//   if (pmenu::setup_button("Install")) ...
//   ImGui::SameLine();
//   if (pmenu::setup_button("Quit")) ...
//
// Pad and keyboard work through ImGui's own navigation, which the host switches on for this window (ImGuiConfigFlags_NavEnable...);
// the menu's own windows do without it. Nothing here makes a texture.
#pragma once

#include <string>

#include "ports_menu/ports_menu.h"

struct ImGuiWindow;

namespace pmenu {

// While one lives, ordinary ImGui widgets look like the menu's, on the background Theme::setup_bg: texts, buttons, input boxes,
// bordered lists, progress bars, check boxes, separators, scroll bars, disabled items and the navigation cursor, with gaps that
// grow with `scale` (layout_scale). When it goes, ImGui's style is as it was, so other windows on the same context keep their own.
// It goes with its block, also when a page returns early; it has to go before the frame ends, and before a style colour or variable
// that was pushed ahead of it is popped. SetupWindow has one; by itself it is for a window that a host makes on its own.
class ThemeScope {
 public:
  ThemeScope(const Theme& theme, float scale);
  ~ThemeScope();
  ThemeScope(const ThemeScope&) = delete;
  ThemeScope& operator=(const ThemeScope&) = delete;
  const Theme& theme() const { return theme_; }
  float scale() const { return scale_; }

 private:
  Theme theme_;
  float scale_;
  ThemeScope* outer_;
  int colours_ = 0, vars_ = 0;
};

struct SetupLook {
  Theme theme;
  ImFont* font = nullptr;                       // from pick_font; always give one: null = the font in use, small in a large window
  ImVec2 display = ImVec2(1280, 720);           // the window's size in pixels
  ImVec2 size_in_letters = ImVec2(48, 33);      // the set-up window, in heights of the text; never larger than the display less a margin
  int page = 0;                                 // which of the game's pages this is: each has its own place in the text and its own foot
  // A page has just come up: the window takes the focus and starts at the top. If it stays true, the window takes the focus from
  // other windows only, not from its own lists, buttons and pop-ups.
  bool take_focus = false;
};

// How large the window is for this look. (Without a font: for the one in use.)
ImVec2 setup_window_size(const SetupLook& look);

// The window: in the middle, opaque, with the menu's title bar. What comes first is its page, which scrolls when it is higher than
// its room; what comes after setup_foot() stays in sight below it. One at a time. The title may end in "##name", as in ImGui.
// It makes ImGui's own cursor invisible and draws the menu's, for items of the window and its child windows; an item of a pop-up
// opened from it (a combo's list) has no outline, only ImGui's highlight. Where the focus is, and that the cursor shows, stays with
// ImGui when the window goes.
class SetupWindow {
 public:
  SetupWindow(const char* title, const SetupLook& look);
  ~SetupWindow();
  SetupWindow(const SetupWindow&) = delete;
  SetupWindow& operator=(const SetupWindow&) = delete;

 private:
  friend void setup_foot();
  void foot();
  void see_to_cursor();
  void draw_cursor();
  void follow_cursor();
  void scroll_from_foot();
  struct FontInUse {   // before the scope, whose sizes do not hang on it, and gone after it
    explicit FontInUse(ImFont* font);
    ~FontInUse();
    bool pushed;
  } font_;
  ThemeScope scope_;
  SetupWindow* outer_;
  ImGuiWindow *window_ = nullptr, *page_ = nullptr, *foot_ = nullptr;
  bool arrives_ = false;
  int cursor_due_ = 0;
  float one_row_ = 0.0f;
};

// The calls below are for between the beginning and the end of a ThemeScope or a SetupWindow.

// Ends the page and begins the foot, with a line across: buttons, and what must not scroll away, such as what went wrong. Not from
// inside a list or another child window: there it does nothing.
// Its room is the most it has taken since the page came up; the first time, one row of buttons. So where it takes more than ever
// before, one single picture shows it in too little room, and where it takes less again, the rest stays empty until the page comes
// up anew. For a text that changes all the time, such as the file being copied, take setup_line.
// The pad's left stick scrolls the page while the cursor is in the foot; so do up and down on a page of text alone.
void setup_foot();

// "Updates", with the line of the menu's own page titles.
void setup_heading(const char* text);

// Wrapped at the window's edge. Tone: Dim, Good, Bad, and Marker for a warning; Normal is the text colour in force, so one that the
// page has pushed stays. (Any other tone replaces it.) After ImGui::SameLine() it stands beside what
// is there if all of it fits on that line, else it begins a line of its own. An empty text is nothing at all.
void setup_text(const std::string& text, Tone tone = Tone::Normal);
// The room setup_text will take from here, with the gap under it: heights can be added up before anything is drawn.
float setup_text_height(const std::string& text);
// Always one line high: "..." in its middle where it is too long, a blank line where it is empty. Tones as above.
void setup_line(const std::string& text, Tone tone = Tone::Normal);

// ImGui::InputText as a dark field with a border. (A plain ImGui::InputText has the colour of a button here.)
bool setup_input(const char* label, char* text, size_t size, ImGuiInputTextFlags flags = 0);

// How high a list is that takes the rest of the page and leaves `below` pixels for what comes after it on the page (the sum of the
// setup_text_height of these texts). Not lower than `least_lines` of text: the page then scrolls instead. Only where no more than a
// line and a half is missing the list is lower by as much, down to one line, and the page does not scroll.
float setup_list_height(float below, float least_lines = 2.5f);

// A row of a list: a text on one line, "..." in its middle where it is too long, and a small button behind it, which is never pushed
// out of the list. True: the button was pressed. (Without a button: null.) Several with the same button need an ImGui::PushID each.
bool setup_list_row(const std::string& text, const char* button = nullptr);

// A button of the menu's width. Otherwise ImGui::Button; after ImGui::SameLine() it goes to the next line if it does not fit.
bool setup_button(const char* label);
float setup_button_width(const char* label);    // to leave room beside an input box

// The menu's progress bar with its text in the middle. Below 0: it runs, nobody knows how far.
void setup_progress(float fraction, const char* text);

// Before an item, usually a button: if `pending`, the cursor goes there and shows, so that the first press of A or Enter works,
// and `pending` becomes false. A disabled item is passed over for the next one.
// Every state of a page that shows a button should still call this once when it comes up, because it decides which button has the
// cursor. If a host does not, or the item that had the cursor is gone, SetupWindow gives it to the first button of the foot that is
// not disabled (without one, to the first item of the page): so do not leave it to that where the first button replaces files.
void setup_focus(bool& pending);

}  // namespace pmenu
