cmake_minimum_required(VERSION 3.20)
project(ports_menu CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The Dear ImGui to build against (1.92.3 or later); nothing of ImGui is kept in this repository. Either the folder that holds
# imgui.h (PMENU_IMGUI_DIR), or, for a game that builds ImGui itself, the name of its CMake target (PMENU_IMGUI_TARGET):
# the library then takes that target's include folders and defines and links nothing, so the game's one ImGui is the
# only one in the program.
set(PMENU_IMGUI_DIR "" CACHE PATH "Folder holding imgui.h (Dear ImGui 1.92.3 or later)")
set(PMENU_IMGUI_TARGET "" CACHE STRING "Or: the CMake target of the Dear ImGui the game already builds")
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(pmenu_top ON)
else()
  set(pmenu_top OFF)   # added by a game: the library alone
endif()
option(PMENU_BUILD_TESTHOST "Build the test host and the unit tests (they compile ImGui's sources from PMENU_IMGUI_DIR)" ${pmenu_top})
set(PMENU_SDL3_DIR "" CACHE PATH "Optional: an SDL3 source folder, for the test host's window mode")

if(PMENU_IMGUI_TARGET)
  if(NOT TARGET ${PMENU_IMGUI_TARGET})
    message(FATAL_ERROR "PMENU_IMGUI_TARGET: there is no target named ${PMENU_IMGUI_TARGET} (add ImGui before this library)")
  endif()
  if(PMENU_BUILD_TESTHOST)
    message(FATAL_ERROR "The test host builds ImGui from its folder: set PMENU_IMGUI_DIR instead of PMENU_IMGUI_TARGET")
  endif()
elseif(NOT PMENU_IMGUI_DIR OR NOT EXISTS "${PMENU_IMGUI_DIR}/imgui.h")
  message(FATAL_ERROR "Set PMENU_IMGUI_DIR to a folder with imgui.h (Dear ImGui 1.92.3 or later)")
endif()

add_library(ports_menu STATIC
  src/ini_file.cpp
  src/model.cpp
  src/shortcut.cpp
  src/pages.cpp
  src/menu.cpp
  src/setup_look.cpp
  src/setup_pages.cpp
  src/fonts.cpp)
target_include_directories(ports_menu PUBLIC include)
find_package(Threads REQUIRED)   # setup_pages.cpp: the install's own thread
target_link_libraries(ports_menu PUBLIC Threads::Threads)
if(PMENU_IMGUI_TARGET)
  target_include_directories(ports_menu PUBLIC $<TARGET_PROPERTY:${PMENU_IMGUI_TARGET},INTERFACE_INCLUDE_DIRECTORIES>)
  target_compile_definitions(ports_menu PUBLIC $<TARGET_PROPERTY:${PMENU_IMGUI_TARGET},INTERFACE_COMPILE_DEFINITIONS>)
else()
  target_include_directories(ports_menu PUBLIC "${PMENU_IMGUI_DIR}")
endif()

# The second, optional part: for games on the ReXGlue SDK. Such a game names the SDK's target(s) here, which have to exist
# already; everyone else leaves it empty and nothing of rexglue/ is built.
set(PMENU_REXGLUE_TARGETS "" CACHE STRING "The CMake target(s) of the ReXGlue SDK: builds ports_menu_rexglue as well")
option(PMENU_REXGLUE_WHEEL "ports_menu_rexglue: the steering wheel pages too (needs an SDK with the wheel capture and test calls)" OFF)
option(PMENU_REXGLUE_SETUP "ports_menu_rexglue: the set-up window too (needs an SDK with rex/ui/ui_ticker.h)" OFF)
if(PMENU_REXGLUE_TARGETS)
  add_subdirectory(rexglue)
endif()

# The third, optional part: the helper files and the updater. It needs neither Dear ImGui nor the SDK, and the other two do not
# know of it. A game that wants it sets this to ON.
option(PMENU_BUILD_FILES "Build ports_menu_files: the file chooser, the archive reader, SHA-1 and the updater" ${pmenu_top})
if(PMENU_BUILD_FILES)
  add_subdirectory(files)
endif()

if(PMENU_BUILD_TESTHOST)
  add_library(pmenu_imgui STATIC
    "${PMENU_IMGUI_DIR}/imgui.cpp"
    "${PMENU_IMGUI_DIR}/imgui_draw.cpp"
    "${PMENU_IMGUI_DIR}/imgui_tables.cpp"
    "${PMENU_IMGUI_DIR}/imgui_widgets.cpp")
  target_include_directories(pmenu_imgui PUBLIC "${PMENU_IMGUI_DIR}")

  add_executable(pmenu_unit_tests tests/unit_tests.cpp testhost/soft_raster.cpp)
  target_include_directories(pmenu_unit_tests PRIVATE testhost)
  target_link_libraries(pmenu_unit_tests PRIVATE ports_menu pmenu_imgui)
  add_executable(pmenu_font_tests tests/font_tests.cpp)
  target_link_libraries(pmenu_font_tests PRIVATE ports_menu pmenu_imgui)
  # a host with fonts of its own: the library's font must not be in its program
  add_executable(pmenu_own_fonts_tests tests/own_fonts_tests.cpp)
  target_link_libraries(pmenu_own_fonts_tests PRIVATE ports_menu pmenu_imgui)
  # of rexglue/ the files that need nothing of the SDK
  add_executable(pmenu_ini_edit_tests tests/ini_edit_tests.cpp rexglue/src/ini_edit.cpp)
  target_include_directories(pmenu_ini_edit_tests PRIVATE rexglue/include)
  add_executable(pmenu_wheel_table_tests tests/wheel_table_tests.cpp rexglue/src/wheel_table.cpp)
  target_include_directories(pmenu_wheel_table_tests PRIVATE rexglue/include rexglue/src)
  target_compile_features(pmenu_wheel_table_tests PRIVATE cxx_std_20)
  target_compile_definitions(pmenu_wheel_table_tests PRIVATE PMENU_REXGLUE_WHEEL=1)
  target_link_libraries(pmenu_wheel_table_tests PRIVATE ports_menu pmenu_imgui)
  # the pages and the store for real, over a stand-in for the few SDK calls they make
  add_executable(pmenu_wheel_pages_tests tests/wheel_pages_tests.cpp rexglue/src/wheel_pages.cpp rexglue/src/wheel_table.cpp
    rexglue/src/cvar_settings.cpp rexglue/src/ini_edit.cpp)
  target_include_directories(pmenu_wheel_pages_tests PRIVATE tests/fake_sdk rexglue/include)
  target_compile_features(pmenu_wheel_pages_tests PRIVATE cxx_std_20)
  target_compile_definitions(pmenu_wheel_pages_tests PRIVATE PMENU_REXGLUE_WHEEL=1)
  target_link_libraries(pmenu_wheel_pages_tests PRIVATE ports_menu pmenu_imgui)
  # the updates page, its words read back from what is drawn; the one who is asked is made up
  add_executable(pmenu_updates_page_tests tests/updates_page_tests.cpp rexglue/src/updates_page.cpp)
  target_include_directories(pmenu_updates_page_tests PRIVATE tests/fake_sdk rexglue/include)
  target_compile_features(pmenu_updates_page_tests PRIVATE cxx_std_20)
  target_link_libraries(pmenu_updates_page_tests PRIVATE ports_menu pmenu_imgui)
  # the rows that several games have, as players' files need them
  add_executable(pmenu_common_settings_tests tests/common_settings_tests.cpp rexglue/src/common_settings.cpp
    rexglue/src/cvar_settings.cpp rexglue/src/ini_edit.cpp)
  target_include_directories(pmenu_common_settings_tests PRIVATE tests/fake_sdk rexglue/include)
  target_compile_features(pmenu_common_settings_tests PRIVATE cxx_std_20)
  target_link_libraries(pmenu_common_settings_tests PRIVATE ports_menu pmenu_imgui)
  # the menu's life on the overlay, over a stand-in for the SDK's window and drawer
  add_executable(pmenu_overlay_menu_tests tests/overlay_menu_tests.cpp rexglue/src/overlay_menu.cpp rexglue/src/cvar_settings.cpp
    rexglue/src/ini_edit.cpp rexglue/src/achievements_page.cpp rexglue/src/achievement_icons.cpp)
  target_include_directories(pmenu_overlay_menu_tests PRIVATE tests/fake_sdk rexglue/include)
  target_compile_features(pmenu_overlay_menu_tests PRIVATE cxx_std_20)
  if(WIN32)
    target_compile_definitions(pmenu_overlay_menu_tests PRIVATE _CRT_SECURE_NO_WARNINGS)   # getenv
  endif()
  target_link_libraries(pmenu_overlay_menu_tests PRIVATE ports_menu pmenu_imgui)

  # the set-up window: its look, and its pages over the test host's made-up game
  add_executable(pmenu_setup_look_tests tests/setup_look_tests.cpp testhost/setup_window.cpp testhost/soft_raster.cpp)
  target_include_directories(pmenu_setup_look_tests PRIVATE testhost)
  target_link_libraries(pmenu_setup_look_tests PRIVATE ports_menu pmenu_imgui)
  add_executable(pmenu_setup_pages_tests tests/setup_pages_tests.cpp testhost/setup_window.cpp)
  target_include_directories(pmenu_setup_pages_tests PRIVATE testhost)
  target_link_libraries(pmenu_setup_pages_tests PRIVATE ports_menu pmenu_imgui)
  # ... and its life on the SDK's overlay, over stand-ins for the drawer, the window and the ticker
  add_executable(pmenu_setup_dialog_tests tests/setup_dialog_tests.cpp rexglue/src/setup_dialog.cpp)
  target_include_directories(pmenu_setup_dialog_tests PRIVATE tests/fake_sdk rexglue/include)
  target_compile_features(pmenu_setup_dialog_tests PRIVATE cxx_std_20)
  target_link_libraries(pmenu_setup_dialog_tests PRIVATE ports_menu pmenu_imgui)

  # files/: nothing of ImGui, a server on 127.0.0.1 and made-up folders
  if(PMENU_BUILD_FILES)
    add_executable(pmenu_files_tests tests/files_tests.cpp)
    target_link_libraries(pmenu_files_tests PRIVATE ports_menu_files)
    add_executable(pmenu_updater_tests tests/updater_tests.cpp)
    target_link_libraries(pmenu_updater_tests PRIVATE ports_menu_files)
    if(WIN32)
      target_compile_definitions(pmenu_updater_tests PRIVATE _CRT_SECURE_NO_WARNINGS)   # getenv
      target_link_libraries(pmenu_updater_tests PRIVATE ws2_32 bcrypt shell32)
    endif()
  endif()

  set(host_sources testhost/main.cpp testhost/host.cpp testhost/setup_window.cpp testhost/soft_raster.cpp)
  if(PMENU_SDL3_DIR)
    enable_language(C)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    add_subdirectory("${PMENU_SDL3_DIR}" "${CMAKE_BINARY_DIR}/sdl3" EXCLUDE_FROM_ALL)
    list(APPEND host_sources testhost/window_sdl3.cpp
      "${PMENU_IMGUI_DIR}/backends/imgui_impl_sdl3.cpp"
      "${PMENU_IMGUI_DIR}/backends/imgui_impl_sdlrenderer3.cpp")
  endif()
  add_executable(pmenu_host ${host_sources})
  target_link_libraries(pmenu_host PRIVATE ports_menu pmenu_imgui)
  target_compile_definitions(pmenu_host PRIVATE
    PMENU_SAMPLE_INI="${CMAKE_CURRENT_SOURCE_DIR}/testhost/sample.ini")
  if(PMENU_SDL3_DIR)
    target_compile_definitions(pmenu_host PRIVATE PMENU_HAVE_SDL3=1)
    target_include_directories(pmenu_host PRIVATE "${PMENU_IMGUI_DIR}/backends")
    target_link_libraries(pmenu_host PRIVATE SDL3::SDL3-static)
  endif()

  enable_testing()
  add_test(NAME unit COMMAND pmenu_unit_tests)
  add_test(NAME fonts COMMAND pmenu_font_tests)
  add_test(NAME own_fonts COMMAND pmenu_own_fonts_tests "${CMAKE_CURRENT_SOURCE_DIR}/src/font_noto_sans.inc"
    $<TARGET_FILE:pmenu_font_tests> $<TARGET_FILE:pmenu_own_fonts_tests> $<TARGET_FILE:pmenu_overlay_menu_tests>)
  add_test(NAME ini_edit COMMAND pmenu_ini_edit_tests)
  add_test(NAME wheel_table COMMAND pmenu_wheel_table_tests)
  add_test(NAME wheel_pages COMMAND pmenu_wheel_pages_tests)
  add_test(NAME updates_page COMMAND pmenu_updates_page_tests)
  add_test(NAME common_settings COMMAND pmenu_common_settings_tests)
  add_test(NAME overlay_menu COMMAND pmenu_overlay_menu_tests)
  add_test(NAME setup_look COMMAND pmenu_setup_look_tests)
  add_test(NAME setup_pages COMMAND pmenu_setup_pages_tests)
  add_test(NAME setup_dialog COMMAND pmenu_setup_dialog_tests)
  set_tests_properties(setup_pages setup_dialog PROPERTIES TIMEOUT 180)   # an install that is not told to stop is waited for for ever
  if(PMENU_BUILD_FILES)
    add_test(NAME files COMMAND pmenu_files_tests "${CMAKE_BINARY_DIR}")
    set(updater_groups versions check start_check)
    if(WIN32)
      list(APPEND updater_groups download exchange cut_short keep_previous running)
    else()
      list(APPEND updater_groups not_here)   # nothing is installed there
    endif()
    foreach(g ${updater_groups})
      add_test(NAME updater_${g} COMMAND pmenu_updater_tests ${g} "${CMAKE_BINARY_DIR}")
    endforeach()
  endif()
  file(GLOB host_scripts "${CMAKE_CURRENT_SOURCE_DIR}/testhost/scripts/*.txt")
  foreach(s ${host_scripts})
    get_filename_component(name "${s}" NAME_WE)
    file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/shots/${name}")
    add_test(NAME "script_${name}" COMMAND pmenu_host --script "${s}" --out "${CMAKE_BINARY_DIR}/shots/${name}")
  endforeach()
endif()
