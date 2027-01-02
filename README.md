# ports_menu

An in-game settings menu drawn with Dear ImGui, meant to be shared by several game ports so that they look and
behave the same.

One screen: a flat list on the left (categories such as Display, Sound, Controls and Debug; pages such as an
achievements list or an updates page; actions such as Quit), and the rows of the highlighted entry on the right.
It works with a pad alone (D-pad or stick, A, B, LB / RB), with the keyboard, and with the mouse.

The menu itself needs only Dear ImGui and a C++17 compiler. A second part, in `rexglue/`, is optional and only for games
on the ReXGlue SDK. A third, in `files/`, has nothing to do with the menu: a file chooser, an archive reader, SHA-1 and an
updater. It is optional too, and needs neither Dear ImGui nor the SDK.

There are no version tags yet: pin a commit, because `main` may change.

Licence: BSD 3-Clause, see `LICENSE`, for everything but the font. `src/font_noto_sans.inc` is Noto Sans Regular, changed (cut
down to Latin, with a lower line), under the SIL Open Font License 1.1: `licenses/NotoSans-OFL.txt`. A game that calls
`add_fonts` has the font inside and ships that text too; without that call the font is not in the program.

## Rules the library keeps

- Settings apply at once. A setting that a game truly cannot change while it runs is declared `When::NextStart`
  and its row says so. Changes are written when the menu closes; "Undo changes" puts back the values from when it
  opened. `SaveRule::SaveButton` gives an explicit Save button instead. Loading never writes: a value stays in the
  file as it was typed until the player changes it.
- The menu opens in the left list, on the page the player was last on. `Menu::open_at` is the one exception.
- The game gets no input while the menu is open (see below). It does not have to pause: normally it runs on behind
  the menu. Notices never take input and never pause.
- It never creates, updates or uploads a texture. Text uses the host's font, pushed at that font's baked size. The library can
  add a font of its own to the host's atlas (`add_fonts`); the atlas's texture stays the host's to make and upload.
  Icons are textures the host uploaded beforehand, outside its overlay pass; every page works without them.
- One shortcut for every game, defined once in `src/shortcut.cpp`: F4, Start+Back together, or both stick clicks
  together, each one opening and closing the menu; Start+Back held 3 seconds asks whether to quit.

## How a game hosts it

```cpp
// once, where the host fills its font atlas, before the atlas is built or the first frame is drawn
std::vector<ImFont*> fonts = pmenu::add_fonts(*ImGui::GetIO().Fonts);   // ports_menu/fonts.h

pmenu::Model model;
model.add({"vsync", "V-Sync", "", pmenu::Kind::Choice, "auto",
           {{"auto", "Auto"}, {"on", "On"}, {"off", "Off"}}, 0, 0, 1, "", pmenu::When::Now,
           "Display", "vsync", [](const std::string& v) { /* apply now */ }});
pmenu::IniFile ini("game.ini");          // or a CallbackStore over the game's own config
model.load(ini);

pmenu::Hooks hooks;
hooks.set_paused = [](bool p) { /* stop or resume game time */ };   // optional: leave it out to run on
hooks.quit = [] { /* quit the game */ };   // Start+Back held, where the menu cannot ask
pmenu::Menu menu(model, &ini, hooks);
menu.add_category("Display", [] { return std::vector<pmenu::Row>{pmenu::Row::setting("vsync")}; });
menu.add_action("Quit", [] { /* quit the game */ }, "Quit the game?");   // asks first

// every frame, open or not:
bool menu_owns_input = menu.update_input(raw_input, dt);   // true: the game gets no input this frame
// ... inside the host's ImGui frame:
menu.draw({display_size, pmenu::pick_font(fonts.data(), (int)fonts.size(), display_size), time_seconds});
```

Pausing is not required. Normally the game keeps running behind the menu and only its input is held back (while
`update_input` returns true). A host that wants to hold its game gives `set_paused`; while paused it keeps
presenting (the last game picture, with the menu over it), keeps the overlay and the audio device running and keeps
pumping window events, and stops the game's own time and all input to the game. The full contract is at the top of
`include/ports_menu/ports_menu.h`.

More that a host can use:

- **A second key.** `menu.toggle_at("Achievements")` opens the menu straight onto that entry, the cursor in its rows,
  and closes it again; `open_at` only opens. A plain open afterwards is where the player was before, unless the
  player went to another entry during the visit. `Hooks::closed` is called once each time the menu has closed. Add the key
  to the model as a `KeyBind` setting too, so that no key row can take it: with a row of its own, or without one and with
  an empty `key`, and then it is not stored.
- **Key rows** (`Kind::KeyBind`). A value may hold several keys, "UpArrow, W"; a press replaces them all. A key that
  another key setting uses is refused and the status line says which one has it. The menu's own shortcut is never
  taken. Esc cancels when it is let go, and held for a second it is the key; pad B always cancels. Pad X or Delete clears
  the row. Settings whose `key_scope` differs ("driving", "menus") are never in use at
  the same time and may hold the same key; one without a scope shares with nobody. Names are ImGui's, or the host's own
  with `Hooks::key_name`, which can also turn a key down.
- **Capture rows** (`Row::capturing`). A row that waits for something only the host can detect, such as an axis or a
  button of a wheel: the host gives functions to begin, to poll each frame and to cancel, and keeps the value itself.
  With `Capture::b_is_answer` pad B is an answer too, for a device whose buttons also arrive as pad buttons; Esc still
  cancels.
- **At once one way, next start the other.** `Setting::waits` is asked whether the present value still waits for the next
  start (a device that switches off at once but on only then). The row has the star and the note only while it does.
- **Values that settle.** `Setting::settle` holds `apply` back until a new value has stood for that many seconds, so that
  stepping through window sizes resizes the window once. Undo, and closing the menu, do not wait.
- **A page is left.** `Page::on_leave`, or the page's `left` function: once for every time it was shown, whichever way the
  player went, for example to stop something the page started.
- **After a close** the game gets its input back once nothing that could drive the menu is held any more. A device with a
  pad button that can stay down for good, such as a gear lever, needs `Menu::latch_seconds`, an end to that wait. What
  was held before the menu opened does not navigate in it until it has been let go; each source is judged by itself, so
  a stick that never comes back to its middle, or a lever left on B, does nothing and does not stop another source.
  Devices that a host merges into one `Pad` are one source, though. The ReXGlue SDK puts a wheel's buttons into player
  1's pad: with the lever left on B, player 1's gamepad has no B either (Esc, the shortcut and the mouse still work).
- **Keys before any section.** A `Setting` with an empty `section` lives at the top of the ini file. One with an
  empty `key` is not stored at all.
- **The file.** `IniFile` takes a UTF-8 path, on Windows too, and never replaces a file that is there but could not be
  read in full: the save fails and says so.
- **Typed values.** `Setting::keep_unlisted` keeps a value that is not among the choices as one more choice at the
  end, if the host's `accept_unlisted` (optional) agrees.
- **Changed elsewhere.** `Model::adopt` takes a value the host changed and stored itself, such as a fullscreen key's:
  nothing is applied, and there is nothing to save or undo for it.
- **When to draw.** `Menu::wants_draw` is false when neither the menu nor a notice is up, for a host that would rather
  not build an ImGui frame then.
- **Defaults.** `Model::reset`, `reset_some` and `reset_all` put settings back to their fallback; "Undo changes"
  still undoes that. A key setting whose default key is on a row that is not reset with it stays as it is; `reset_some`
  says which.
- **Windows that stand on end.** Sizes follow the window's shorter side, and in a window higher than wide the columns
  give way. Pass the whole display size to `pick_font`, not only its height, so that the text follows too.
- **The font.** `add_fonts` (`ports_menu/fonts.h`) adds Noto Sans Regular, which is inside the library, to the host's atlas in
  all the sizes below. `FontOptions::after_each` is called for each size, for a host that merges a face of its own into it.
  The letters are drawn as tall as Roboto Medium's at the same size, for which the menu's layout was made, and lines are no
  higher for it. A host may as well bake a font of its own. `tools/make_font.sh` makes the font's file in `src/` again; it
  needs fontTools.
- **Text sizes.** Fonts baked at 12, 13, 14, 15, 16, 18, 19, 20, 22, 23, 25, 27, 30, 33, 37, 40, 45, 50 and 62 pixels give the menu
  the size it wants in every window: 15 at 720 lines, 16 at 800, 23 at 1080, 30 at 1440, 45 at 2160. With fewer it takes the next
  smaller one. A host that lets the player choose gives `pick_font` and `Frame::text_size` a `TextSize`: `Tiny`, `Small`, `Normal`
  or `Large` (12, 13, 15 and 22 at 720 lines). `text_size_of` makes one of the word in the settings file ("tiny", "small",
  "normal", "large"; "larger" of older files is `Large`), `text_size_word` the word of a size. With small text the rows and the
  notices get a little lower too: `Theme::small_rows` and `tiny_rows`.
- **Lists.** `ListItem::second` is a second, dimmer line under an item's title, a translation for example. A
  `ListPage` given a `version` function asks for its items again whenever that number changes while it is shown.
  `ListItem::icon_room` keeps the place of an icon that is not uploaded yet, so that nothing moves when it comes.
- **Rows to read.** A text row with `takes_cursor` can be stepped onto, so that its help can show a long path in full.
  `Row::progress` is a bar with an optional text on it. The room for the help fits the longest help of the page, from
  two lines to six, so the rows do not move with the cursor.
- **Notices.** `Menu::notice` shows one for a few seconds, at `Menu::notice_at` (the top centre is the default), `notice_in` at
  a place of its own: the top or the bottom, in the middle or in a corner. `Hooks::notice_shown` is called once for each when it first
  appears. In each place three are up at a time and the others wait. They have the menu's look; `Theme::notice_border` and
  `Theme::notice_title` are the colours of the outline and the heading. With a heading a notice has a fixed width; without one
  (an empty title) it is as wide as its text up to that width, and the text may hold line breaks and no-break spaces (U+00A0, between
  a key's name and what it does, say). The width grows and shrinks with `Frame::text_size`, up to 0.45 of the window's. The menu need not be open, or ever have been.
- **Notices that stay.** `Menu::notice_keep` shows one until `notice_drop`, for a count that runs or a line for the length of a
  race. `notice_text` puts other words in one that is up, also in a timed one, whose time then starts again:

```cpp
int count = menu.notice_keep(pmenu::NoticeAt::BottomLeft, "", "Preparing: 0 of 1056");   // "": no heading
menu.notice_text(count, "", "Preparing: 412 of 1056");   // as often as every frame
menu.notice_drop(count);

// when there is something new to say; every call keeps it up for another ten seconds, so not in every frame for ever
if (!menu.notice_text(line, "", text))   // false: it is not up any more
  line = menu.notice_in(pmenu::NoticeAt::BottomCentre, "", text, pmenu::Icon(), 10.0f);
```

  `notice_up` only asks whether one is still there. All of these are only for the thread that draws the menu. The texture of a
  notice's icon has to exist before the next `draw`, and until the notice is gone.
- **Pages that ask.** `AskPage` is a title, a few lines of text and one to three buttons, the cursor on the safe one.
  The page closes and then the button's function runs:

```cpp
pmenu::Row::open_page("Reset all settings", [&] {
  return std::make_unique<pmenu::AskPage>(
      "Reset all settings", "Every setting goes back to its default.",
      std::vector<pmenu::AskButton>{{"Keep my settings", nullptr}, {"Reset to defaults", [&] { model.reset_all(); }}});
});
```

- **Quit asks.** An entry made with `add_action` opens such a page before it runs: "Are you sure?", the host's question
  (left empty, the label and a question mark), "Go back" with the cursor on it, and the label. B, or closing the menu, is no
  answer. The last argument `asks`, set to `false`, turns the question off.
- **Start+Back held.** The press opens or closes the menu at once, as a short one does; after 3 seconds the menu is on the
  question of the entry `Menu::quit_entry` names ("Quit"), whether it was open or not. What is held then is no answer, and
  holding on does nothing more. It stays the way out when something is wrong: `Hooks::quit` is called at once when there
  is no such entry, when that entry does not ask, or when the menu is open and the host does not draw it. A host whose
  `draw` runs and whose picture still does not reach the screen needs a way out of its own.

- **Lists of choices.** The row of a `Kind::Choice` setting opens a list of all its choices over the page: A, Enter or a
  click on the value. Up and Down go through it, A or a click takes one; B, Esc, the right mouse button or a click beside it
  leaves the value as it was. Only the one that is taken is set and applied, and saving and Undo are as for any change. Left
  and Right, and the "<" and ">", step through the choices without the list. A host does nothing for it.
  What changed for players: A on such a row opens the list (it took the next value), and the right mouse button goes back (it
  took the value before).
- **The mouse's way back.** A sub page has "Back" in its head line, and the right mouse button goes one step back: out of an
  open list, then out of each sub page, as B does (it does not close the menu). So does a click on the entry of the left list
  that one is in, to its first page. `Page::has_own_way_back` leaves the "Back" out, as on pages that ask.

## A set-up window in the same look

A game may show a window of its own before it starts: find the game's files, copy them, "Play". `ports_menu/setup_look.h` gives it
the menu's look. The pages, their words and what they do stay the game's, in plain ImGui. It needs a font and nothing else: no
`Menu`, no settings, no running game.

```cpp
pmenu::SetupLook look;
look.display = display_size;
look.font = pmenu::pick_font(fonts.data(), (int)fonts.size(), display_size, pmenu::text_size_of(word));
look.page = page;                    // a number for each page of the game's
look.take_focus = focus_pending;     // the page has just come up
pmenu::SetupWindow window("A game v1.0##setup", look);   // until the end of the block

pmenu::setup_text("Where are your files?");              // the page: scrolls if it is higher than its room
// ... pmenu::setup_input, ImGui::BeginChild with pmenu::setup_list_height, and so on

pmenu::setup_foot();                                     // from here on: always in sight
pmenu::setup_text(what_went_wrong, pmenu::Tone::Bad);    // nothing if it is empty
pmenu::setup_focus(focus_pending);                       // the next button has the cursor
if (pmenu::setup_button("Install")) { /* ... */ }
ImGui::SameLine();
if (pmenu::setup_button("Quit")) { /* ... */ }           // goes to the next line if it does not fit
```

- `SetupWindow` is 48 by 33 text heights, never more than the display less a margin. `ThemeScope`, which it uses, is the style
  alone, for a window a host makes by itself. Both leave ImGui's style as they found it. The background is a little lighter than the
  menu's (`Theme::setup_bg`), because there is no game's picture behind it.
- `setup_text_height` is the room a wrapped text will take, `setup_list_height` a list's height above such texts: nothing has to be
  counted in lines by hand. `setup_list_row` keeps the small button behind a long path in the list, and `setup_line` is always
  one line high, for a text that changes all the time.
- The pad and the keyboard work through ImGui's own navigation, which the host switches on while this window is up. The cursor
  is drawn as the menu's.
- Every state of a page that shows a button should still call `setup_focus` once when it comes up: it decides which button has the
  cursor. If a host does not, or the item that had the cursor is gone, the first button of the foot gets it, so that the pad and the
  keyboard always reach the buttons.

### Its pages

`ports_menu/setup_pages.h` has the pages as well, for a game that runs from the player's own copy: Setup (what will be read, add a file
or a folder, type a path), Working (the install, with Cancel), Done, Updates, and Damaged (why the game that is there does not
start). `pmenu::SetupPages` draws them and keeps their state; it needs ImGui and the standard library.

```cpp
pmenu::SetupHost host;
host.title = "A game v1.0";
host.name = "A game";
host.pick_font = ...;                       // as above
host.install = [](const std::vector<std::filesystem::path>& from, bool no_copy, pmenu::SetupProgress& progress) {
  // a worker thread: progress.line, item and fraction; stops when progress.cancel is true
  return pmenu::SetupResult{...};
};
host.has_game = ...;  host.play = ...;  host.quit = ...;
pmenu::SetupPages pages(std::move(host));
// every frame: pages.draw(display_size); after "Play" pages.finished() is true
```

- What the game does not hand over is not there: no `choose`, no "Add a file..."; no `updates.check`, no Updates page.
- Every sentence is in `SetupWords`, with a whole set to begin with. A game changes single ones; `{name}`, `{folder}` and the like are
  filled in.
- Everything is for the thread that draws, except `install`. When the pages go in the middle of it they set `cancel` and wait.
- The updater is the game's. The pages ask it once a frame how it stands.
- The pages say where the cursor is in every state, so the pad alone and the keyboard alone reach every button.
- A program that is asked to end while an update replaces its files has to wait for that: `will_close(true)`, then `exchange()`, whose
  comment has the rule. The pages hold it up for nothing else; the game still asks its updater's own lock against ending as well,
  and asks both again on every retry.

## Games on the ReXGlue SDK

The folder `rexglue/` is a second, optional library, `ports_menu_rexglue`, for games built on that SDK. It has what such
games need around the menu and would otherwise each keep a copy of. The first library does not know of it, and a game that
is not on the SDK never builds it.

The SDK is the fork at https://github.com/springah/rexglue-sdk, branch `unified/main` (not its default branch, and not the
original rexglue-sdk, which lacks calls this part needs). All of `rexglue/` but the set-up window, the steering wheel pages too,
compiles against its commit `091b21b`; the set-up window needs `c188d9d`. Without the wheel pages the older `2d9d501` is enough.
The SDK brings its own Dear ImGui and SDL3 as submodules.

| Header (`ports_menu_rexglue/`) | What it has |
|---|---|
| `overlay_menu.h` | `OverlayMenu`: the menu's life on the SDK's ImGui overlay, the input claim, the achievements requests, the unlock notice, saving before the game ends. Start here: its top says who calls what, and when |
| `cvar_settings.h` | settings over the SDK's cvars, and a store that changes the port's ini file in place |
| `common_settings.h` | the settings that several games have, each declared once: Fullscreen, Window size, V-Sync, Frame rate, Antialiasing, Menu text size and others. One function for each row; the game takes those it has and gives what only it knows. Also the rows "V-Sync now" and "Antialiasing now" |
| `keys_page.h` | the keyboard keys page over the `keybind_*` cvars, and the SDK's names for keys |
| `achievements_page.h` | the list the SDK's AchievementManager keeps, with the icons the game hands over for the unlock notice (`OverlayHost::achievement_icon`) |
| `wheel_pages.h` | the steering wheel pages over the SDK's `wheel_*` settings: the settings, pedals and buttons set by pressing them, up to four buttons for one action, live readings, a force test. A game leaves rows out and gives its own words. Built with `PMENU_REXGLUE_WHEEL` |
| `setup_dialog.h` | the set-up window of `setup_pages.h` on the SDK's overlay, before the game runs: see below. Built with `PMENU_REXGLUE_SETUP` |
| `updates_page.h` | "Check now" and what follows; how to ask, install and open a page is the host's. For a game that also checks at every start it has the switch "Check at every start" (`check_at_start` and `set_check_at_start`, both or none); the check itself and the place the switch is kept are the game's |
| `window_size.h` | a window size that works on the running game |
| `input_reader.h` | keyboard, mouse and pads as the menu reads them, and the test script |
| `ini_edit.h` | one key of an ini file changed in place, by the rules the ports read theirs with |

How a game takes it:

1. In its CMake file, after the SDK has been added: set `PMENU_IMGUI_TARGET` (the SDK's `imgui`) and
   `PMENU_REXGLUE_TARGETS` (`rex::runtime`), `add_subdirectory` the top folder of this repository (not
   `rexglue/`), link `ports_menu_rexglue` and, as before, the SDK (on Linux this library takes only its headers, so that
   it does not bring a second SDL into the game).
2. Its own code: its table of settings, from `common_settings.h` where a row is there, else declared by itself (label, values,
   default, ini key), with what a change does; which rows are on which page, the rows of the keys page, and the words that name
   the game.
3. An `OverlayHost`: window, drawer, input system, the fonts `add_fonts` gave when the drawer's atlas was filled,
   how to quit, how to run something later on the UI thread.
4. From its renderer: a hook before each overlay draw (`Frame`), one outside the overlay's pass where textures may be made
   (`PrepareOverlay`), a way to run something while it draws nothing (`between_draws`), and its size in pixels. For live
   window sizes and V-Sync it has to follow a resize and a changed present mode between two pictures.
5. `InputClaimed()` in the SDK's gamepad and keyboard claims, so that the game gets nothing while the menu is open.
6. The name of its test switch (`SetScriptVariable`).

A menu without an achievements page is fine: the game's own request is then turned down at once. Other dialogs may be on
the same drawer; they hear nothing of the window only while the menu is open (`OverlayHost::drawer_z_order`, if the
drawer was not made with 64), and one that comes up during a notice from a moment after it is first drawn. The game's own
notices go through `OverlayMenu::NoticeIn`, `NoticeKeep`, `NoticeText`, `NoticeUp` and `NoticeDrop`, which take its lock; its
header says which threads may call them, and when `menu().notice` will do.

Should the menu not get onto the screen for about a second, it closes again and says so in the log, so it never holds the game's
input unseen. `PMENU_TEST_SLOW_DRAW=<ms>` in the environment makes every present that much longer, to see all this on a
fast machine: 100 is a slow picture, 600 one the menu gives up on.

It needs an SDK with `InputSystem::SetKeyboardClaimedCallback` and `InputSystem::GetRawState`, and a C++23 compiler, as the
SDK does. The steering wheel pages need more of it, so they are only built for a game that sets `PMENU_REXGLUE_WHEEL` to
`ON` before it adds this library: `rex/input/wheel.h` with the set-up and test types, and in `InputSystem`
`GetWheelSetupInfo`, `WheelCaptureStart`, `WheelCapturePoll`, `WheelCaptureCancel`, `GetWheelFFTestInfo` and `WheelFFTest`.
Several buttons for one action need `kWheelButtonsPerName` and `WheelSetupInfo::buttons_held` as well.

### The set-up window

Before the game runs nothing presents, so a game that draws the overlay itself has to show the window's pictures. `SetupFrames` asks
for them, with the SDK's `UiTicker`, and makes the window's dialog once a picture has been shown. The game sets `PMENU_REXGLUE_SETUP`
to `ON` before it adds this library (the SDK has to have `rex/ui/ui_ticker.h`), and writes:

```cpp
#include <ports_menu_rexglue/setup_dialog.h>

pmenu::rexglue::SetupFrames setup_frames_;   // a member of the app

// where the SDK asks for the paths (OnFinalizePaths), when the set-up window is to come up; the window and the drawer are there
pmenu::SetupHost host;
// ... title, words, sources, install and so on: ports_menu/setup_pages.h
host.quit = [this] { RequestQuit(); };
host.play = [this, resume, defaults](const std::filesystem::path& root) {
  auto paths = defaults;
  if (!root.empty()) paths.game_data_root = root;
  app_context().CallInUIThreadDeferred([this, resume, paths] {   // not from in here: the overlay is being drawn
    renderer::PresentOverlayOnly();   // the dialog has gone: the window is clear while the game loads
    setup_frames_.Stop();
    resume(paths);
  });
};
setup_frames_.Start(app_context(), overlay_drawer, std::move(host),
    [this] {
      // what the game's own hooks would do before a picture, such as telling the renderer which display the window is on; then
      return renderer::PresentOverlayOnly();   // the drawer's Draw on a cleared window, presented; false: nothing was shown
    },
    [](pmenu::SetupHost&& host) { host.play({}); });   // no picture could be shown: start as without a set-up window
return std::nullopt;

// what the app hears from its window; pages() is null while there are none
if (auto* pages = setup_frames_.pages()) pages->add_source(event.filename());   // OnFileDrop
if (auto* pages = setup_frames_.pages()) pages->look_again();                   // it has the focus again

// first thing in the app's destructor
setup_frames_.Stop();
```

- `show_frame`, the first function, calls the drawer's `Draw` even while the overlay has no dialog: with the first picture the SDK
  uploads the font.
- The second one is called when no picture could be shown 300 times in a row, about five seconds, once and with the frames stopped.
- Where the SDK has a presenter of its own, no frames are needed: `new pmenu::rexglue::SetupDialog(drawer, std::move(host))`. The dialog
  that is up is `SetupDialog::Current()` then.
- On the way out the program asks the same `pages()`: `will_close(true)`, then `exchange()`.

## Files and the updater

The folder `files/` is a third, optional library, `ports_menu_files`: files that several ports had as identical copies. It
uses the system and the C++ standard library only, and names no game.

| Header (`ports_menu_files/`) | What it has |
|---|---|
| `self_update.h` | `pmenu::update`: asks a GitHub repository for a newer release, downloads it, checks it, exchanges the program's files and starts the new program; at the next start it checks the files and puts an interrupted exchange right. Linux and macOS have the check alone. Its top says what it does, in which order, and what it cannot do: read that before anything else |
| `file_picker.h` | `pmenu::files::FilePicker`: the system's own window to choose a file or a folder (Windows; elsewhere it answers that there is none) |
| `tar_extract.h` | `pmenu::files`: opens zip, 7z and rar archives with the `tar.exe` that is part of Windows (elsewhere it answers that it cannot) |
| `sha1.h` | `pmenu::files::Sha1` |

How a game takes it: set `PMENU_BUILD_FILES` to `ON`, `add_subdirectory` the top folder of this repository and link
`ports_menu_files`. A program that wants nothing but this part adds the folder `files/` alone. It is compiled as C++23; its
headers need C++17.

What the updater has to know of the game is in `pmenu::update::Config`: the repository, the name it gives itself, the title of a
message box, the version, the names of the release's file and of the program, and the files of the player's that are never
replaced. The game calls `FinishInterrupted` and then `CleanUp` at its start, before it loads any other of its files, and asks
`HoldExit` before it ends. Where an exchange ends half done and cannot be put right, `FinishInterrupted` says so and the game must
not go on.

With `Config::keep_previous` the version before is not removed after an update: its files go into the folder `previous version` beside
the program. It is always one version, and never game files, saves or settings. When that cannot be done the update counts all the same.

### Going back to the kept version, by hand

The library has no button for going back: the player copies the files by hand. This is about Windows, the only system on which the updater
installs anything. What is in the folder:

- The files the update replaced, under their own names and in their own subfolders, as they lay beside the program: every file of the
  new release's zip that was there before, so the program, its DLLs and the texts that came with it. Not in it: a file that only the
  new version has, and one that the new version no longer brings (that one still lies beside the program).
- `_update_previous.txt`, the updater's list. Its first line names the kept version and then the one that took its place, as in
  `v 1.3.6 v1.3.7`. It is no part of the game and need not be copied.
- No settings file, provided that the game names it in `Config::keep`, and no game data or saved games, since no release holds any.
  A game that writes a default settings file beside its program when it finds none puts one there the moment somebody starts the program
  inside the folder. That file is not the player's own, and the steps below keep it from replacing his.

The files get there when the new version is started for the first time, not during the update. The program goes in last: if it is not in
the folder, no whole version is there.

A game that sets `keep_previous` should put these steps into its own README and RUN texts, with its own names in them:

1. Start the new version once, if you have not, and close the game.
2. Open the folder `previous version` beside the program. If the program (`game.exe`) is not in it, no version was kept: copy nothing,
   and get the older version from the release page. Do not start the program inside this folder.
3. Copy everything in it except a settings file (`game.ini`), should one be there, over the files beside the program, subfolders too, and
   let Windows replace the files that are there. Copy, do not move: the folder stays as it is. `_update_previous.txt` can be left out.
4. Start the game.

And these sentences:

- Your game data, saved games and settings file are not in that folder, and copying does not touch them. What the newer version has changed in
  them stays changed. A settings file is in the folder only if the program was started inside it: leave that one where it is, or your
  own settings are replaced by it.
- Files that only the newer version brought stay beside the program.
- The folder holds one version. The next update replaces it. You may delete it by hand while the game is closed.
- At its next start the game offers the newer version again. "Skip this version" stops that. (For a game that asks at every start, see below.)

What a game must not promise: that a version is always kept. It is kept if that can be done. When a file is in use, the folder cannot be
written to, or something else has its name, there may be none, or still an older one; the log of the new version's first start says so.

### A check at every start

`StartCheck` asks once whether there is a newer full release and has three seconds for all of it, whatever the network does. Only a
newer release is worth a word to the player; everything else is one line in the log. The game begins it early, right after `CleanUp`
and its own settings:

```cpp
pmenu::update::StartCheck start_;            // a member; as it is, it asks nobody (the player has switched the check off)

pmenu::update::StartOptions options;
options.skip = skip_version;                 // what the game wrote down when the player pressed "Skip this version"
options.log = [](const std::string& line) { ... };
start_ = pmenu::update::StartCheck(config, options);

// where the game would go straight in: as long as Look() says kWaiting, come back a moment later (or call Wait(), which blocks)
using Found = pmenu::update::StartCheck::Found;
if (start_.Look() == Found::kNewer) { ... }  // the set-up window, with host.reason = pmenu::SetupReason::Update; else into the game

// for the set-up window, whatever it is up for
host.updates.at_start = [this](pmenu::SetupRelease& release) {
  const Found found = start_.Look();
  if (found == Found::kWaiting) return false;
  newest_ = start_.release();                // the updater's own Release, a member: it has the addresses of the download
  release = ...;                             // what the pages show of newest_: state, message, tag, page_url, installable
  release.skipped = found == Found::kSkipped;
  return true;
};
// `checked` stores its answer in newest_ as well, and this installs from there, whoever has asked:
host.updates.install = [this](const pmenu::SetupRelease&) {
  installing_ = pmenu::update::DownloadAndInstall(config, newest_, program_folder, progress_);
};
host.updates.skip = [](const std::string& tag) { ... };   // into the game's settings file
host.updates.keeps_previous = config.keep_previous;
```

While it waits nothing presents yet, and the window would be black. A game on the SDK that shows the set-up window with `SetupFrames` lets
`CheckingFrames` do the waiting, in place of a ticker of its own (`ports_menu_rexglue/setup_dialog.h`, built with `PMENU_REXGLUE_SETUP`):

```cpp
pmenu::rexglue::CheckingFrames checking_;    // a member, next to setup_frames_

checking_.Start(app_context(), overlay_drawer,
    [this] { return start_.Look() == Found::kWaiting; },   // still waiting?
    [this] { return renderer::PresentOverlayOnly(); },     // show_frame: the same function as for SetupFrames
    [this] { ... });                                       // the answer is there: the set-up window with the question, or the game
```

After half a second of waiting the window shows one notice, "Checking for updates..." (`SetupWords::checking_at_start`), at the bottom right,
and it stays for at least half a second. The last function is called once, with the frames stopped, and it may start `SetupFrames` or the
game and need not return. The game calls `checking_.Stop()` beside `setup_frames_.Stop()` in the app's destructor; a game that lets the
player choose the text size gives it in `CheckingOptions`.

- The window then opens on the question "Yes, update", "Not now", "Skip this version". After a yes the new version starts by itself.
  With `keeps_previous` it also says "This version's files are then put in a folder named previous version beside the program, if that
  can be done."; without it, nothing about the old version.
- The `SetupRelease` the pages hand to `install` has no download address in it. A game that installs from anything but the stored
  `Release` gets "This release has no download with a checksum for this build" at every yes.
- The answer is not asked for a second time: the page Updates shows what the start found.
- A program that is started from the kept folder (`previous version`, with the updater's list in it) does not ask at its start: a yes
  would put the newer version into that folder. The game need not do anything for that, and the log has a line about it.
- Where nothing is installed by itself (Linux, macOS) there is no question and no reason to wait. The game looks at `start_` while it
  runs and shows `pmenu::setup_update_notice(tag, version)` with `Menu::notice`.
- A game that does this has to say so in its own README: that it asks GitHub once at each start, that it gives up after three seconds,
  and how to switch that off. The switch is the game's: it makes no `StartCheck` with arguments then. A run that nobody watches, and
  one that a launcher updates, should not ask either.

The whole `files/` part is under this library's licence and has no code of anybody else's in it. What it uses of others (Windows' HTTP and
checksum calls and its `tar.exe`, `curl` on Linux and macOS) is part of the system, and nothing of it is shipped.

## Building

The library compiles against the host's Dear ImGui, 1.92.3 or later: its folder (`PMENU_IMGUI_DIR`), or, in a game's own CMake
project that builds ImGui already, the name of that target (`PMENU_IMGUI_TARGET`, set before `add_subdirectory`; the
game's one ImGui is then the only one in the program). Nothing of ImGui or SDL is kept here. Added by a game, only the
library is built, not the test host.

To build it by itself, with the tests and the test host, get the sources of:

- Dear ImGui, https://github.com/ocornut/imgui: always needed. Tried with the tag `v1.92.5`.
- SDL3, https://github.com/libsdl-org/SDL: only for the test host's window mode; the library and the tests do without.
  Tried with commit `8bf3b72` (3.5.0, in development).

Windows. Install Visual Studio or its Build Tools with the C++ tools (x64), LLVM (clang), CMake 3.20 or newer, and Ninja
(on the `PATH`). Then, in this folder (clang, below-normal priority, 4 jobs):

    .\build_windows.cmd <folder with imgui.h> [<SDL3 source folder, for the window mode>]
    ctest --test-dir build

Linux. Install clang, CMake 3.20 or newer, and Ninja (on Ubuntu the packages `clang`, `cmake` and `ninja-build`). Then:

    cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DPMENU_IMGUI_DIR=<folder with imgui.h>
    cmake --build build -j 4
    ctest --test-dir build

For the window mode add `-DPMENU_SDL3_DIR=<SDL3 source folder>` to the first line; SDL's
`docs/README-linux.md` lists the packages it needs.

`ctest` comes with CMake. It runs the unit tests and every script of the test host, and should end with "100% tests
passed, 0 tests failed out of 43" (39 on Linux, where the updater installs nothing).

The tests of the updater take a few minutes. They reach nobody: a small server inside the test program, on
`127.0.0.1`, stands in for GitHub, and the program folder they update is made up. Not tested are GitHub itself, a real game, a
real power cut, a full disk, a disk without second names (only its steps, by a switch), and the window of the file chooser.

## The test host

`pmenu_host` runs the menu with made-up settings over a moving stand-in for a game picture.

    pmenu_host --script testhost/scripts/<name>.txt --out <folder>    scripted, with a picture per "shot"
                                                                       (the folder has to exist)
    pmenu_host --window                                                an SDL3 window (built with PMENU_SDL3_DIR)
    ... --font <file.ttf>                                              with another font than the library's own

Scripted mode feeds the library's own input structures and draws each picture with a small software renderer, so it
needs no GPU and sends nothing to any window. (Of `rexglue/` only the ini editing,
the store, the settings of `common_settings.h`, the wheel pages, the set-up window's dialog and frames, and the menu's dialog on the
overlay with its notices and the achievements page are tested here, all but the ini editing over a stand-in for the SDK calls they
make (`tests/fake_sdk`), in which the window, the renderer and the UI thread are all on one thread: it shows what is done, not how the
real ones fit together in time. No game uses the set-up window's part yet. The rest needs the SDK and has been tried in the
two games that use it: by script, on Windows, and one of them on Linux with a software renderer and on a Steam Deck in
Desktop Mode. Never by hand or with a real pad or wheel.
The wheel pages were tried by script in both games after they came here, with stand-in wheels.)
Script commands: `size`, `open`, `close`, `open-at <entry>`, `nav <up|down|left|right|a|b|lb|rb|x> [n]`,
`press <pad buttons> [frames]`, `hold` / `release`, `key <ImGui key name> [frames]`, `frames`, `wait`,
`notice <title> <text> [icon]`, `notice-at <place> <name> <title> <text> [seconds] [icon]`,
`keep <place> <name> <title> <text> [icon]` (one that stays), `text <name> <title> <text>`, `drop <name>` (places: `top`,
`bottom`, `top_left` and so on; `\n` in a text is a line break), `icons on|off`, `rule`, `legacy-key`,
`pause-hook on|off` (builds the menu again with or without the pause hook; the default is off, the
stand-in game running on behind the menu), `extras on|off` (builds it again with one more entry,
"Extra": a switch that waits one way, a value that settles, a row that takes B, a page that is told when it is left;
the window mode has it, a script starts without), `theme light|default` (builds it again with a
host's own colours, or the library's), `text-size tiny|small|normal|large`,
`rows same|lower` (builds it again: whether the rows of small text are lower), `status <text>`, `click <x> <y> [right]`,
`setup <word>...` (the set-up window of a made-up game comes up in place of it: `first`, `working`, `done`, `updates` or `damaged`, and what
is on it, the words are in `testhost/setup_window.cpp`; `setup off` ends it), `setup-say <word>...` (in the one that is up),
`setup-wait <page>` (until it is there: the made-up install has a thread of its own), `type <text>` (into the box with the keyboard),
`mark` (remembers the tick and the settings file),
`shot <name>`, and `expect` (open, paused, owns, draws, quit, value, shown, applied, focus, waiting, status, ticks-same,
ticks-moved, game-input, ini, file-has, file-same, log, log-count, buttons-seen, page-at, setup-page).

In the test host F7 is the second key (Achievements) and F8 earns the next award, also while the list is up. Some
awards have a second line. Updates has a page that asks and a made-up download with a progress row (Check now, then
Install). Debug has a long help (Audio buffer), a text row with a long path (Settings file), where notices appear, and
"Reset all settings", which asks first. Pull the window narrow to see it on end. Controls has a capture row, whose
stand-in device is any pad button but B, and the "Keyboard keys" page; Display has a frame rate typed into
`testhost/sample.ini`; Debug also has the key from the top of that file. Each start begins from `sample.ini` again.
