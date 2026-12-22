# ports_menu

An in-game settings menu drawn with Dear ImGui, meant to be shared by several game ports so that they look and
behave the same. Working name.

One screen: a flat list on the left (categories such as Display, Sound, Controls and Debug; pages such as an
achievements list or an updates page; actions such as Quit), and the rows of the highlighted entry on the right.
It works with a pad alone (D-pad or stick, A, B, LB / RB), with the keyboard, and with the mouse.

Licence: not chosen yet. Until the owner picks one, no licence is granted.

## Rules the library keeps

- Settings apply at once. A setting that a game truly cannot change while it runs is declared `When::NextStart`
  and its row says so. Changes are written when the menu closes; "Undo changes" puts back the values from when it
  opened. `SaveRule::SaveButton` gives an explicit Save button instead.
- The game gets no input while the menu is open (see below). It does not have to pause: normally it runs on behind
  the menu. Notices never take input and never pause.
- It never creates, updates or uploads a texture. Text uses the host's font, pushed at that font's baked size.
  Icons are textures the host uploaded beforehand, outside its overlay pass; every page works without them.
- One shortcut for every game, defined once in `src/shortcut.cpp`: F4, Start+Back together, or both stick clicks
  together, each one opening and closing the menu; Start+Back held 3 seconds asks the game to quit.

## How a game hosts it

```cpp
pmenu::Model model;
model.add({"vsync", "V-Sync", "", pmenu::Kind::Choice, "auto",
           {{"auto", "Auto"}, {"on", "On"}, {"off", "Off"}}, 0, 0, 1, "", pmenu::When::Now,
           "Display", "vsync", [](const std::string& v) { /* apply now */ }});
pmenu::IniFile ini("game.ini");          // or a CallbackStore over the game's own config
model.load(ini);

pmenu::Hooks hooks;
hooks.set_paused = [](bool p) { /* stop or resume game time */ };   // optional: leave it out to run on
hooks.quit = [] { /* quit the game */ };
pmenu::Menu menu(model, &ini, hooks);
menu.add_category("Display", [] { return std::vector<pmenu::Row>{pmenu::Row::setting("vsync")}; });

// every frame, open or not:
bool menu_owns_input = menu.update_input(raw_input, dt);   // true: the game gets no input this frame
// ... inside the host's ImGui frame:
menu.draw({display_size, pmenu::pick_font(fonts, n, display_size.y), time_seconds});
```

Pausing is not required. Normally the game keeps running behind the menu and only its input is held back (while
`update_input` returns true). A host that wants to hold its game gives `set_paused`; while paused it keeps
presenting (the last game picture, with the menu over it), keeps the overlay and the audio device running and keeps
pumping window events, and stops the game's own time and all input to the game. The full contract is at the top of
`include/ports_menu/ports_menu.h`.

## Building

The library compiles against the host's Dear ImGui 1.92.x (`PMENU_IMGUI_DIR`). Nothing of ImGui or SDL is kept here.

Windows (clang, Ninja, below-normal priority, 4 jobs):

    build_windows.cmd <folder with imgui.h> [<SDL3 source folder, for the window mode>]

Linux:

    cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DPMENU_IMGUI_DIR=<folder with imgui.h>
    cmake --build build -j 4

## The test host

`pmenu_host` runs the menu with made-up settings over a moving stand-in for a game picture.

    pmenu_host --script testhost/scripts/<name>.txt --out <folder>    scripted, with a picture per "shot"
    pmenu_host --window                                                an SDL3 window (built with PMENU_SDL3_DIR)

Scripted mode feeds the library's own input structures and draws each picture with a small software renderer, so it
needs no GPU and sends nothing to any window. `ctest` in the build folder runs the unit tests and every script.
Script commands: `size`, `open`, `close`, `nav <up|down|left|right|a|b|lb|rb> [n]`, `press <pad buttons>`,
`hold` / `release`, `key <ImGui key name>`, `frames`, `wait`, `notice`, `icons on|off`, `rule`, `legacy-key`,
`pause-hook on|off` (builds the menu again with or without the pause hook; the default is off, the stand-in game
running on behind the menu), `mark`, `shot <name>`, and `expect` (open, paused, owns, quit, value, applied, focus, ticks-same, ticks-moved,
game-input, ini, file-has, log, log-count).
