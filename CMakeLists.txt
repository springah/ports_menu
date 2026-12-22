cmake_minimum_required(VERSION 3.20)
project(ports_menu CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The Dear ImGui to build against (1.92.x). A game adds the library with its own ImGui already in the include path
# and sets PMENU_IMGUI_DIR to that folder; nothing of ImGui is kept in this repository.
set(PMENU_IMGUI_DIR "" CACHE PATH "Folder holding imgui.h (Dear ImGui 1.92.x)")
option(PMENU_BUILD_TESTHOST "Build the test host and the unit tests (they compile ImGui's sources from PMENU_IMGUI_DIR)" ON)
set(PMENU_SDL3_DIR "" CACHE PATH "Optional: an SDL3 source folder, for the test host's window mode")

if(NOT PMENU_IMGUI_DIR OR NOT EXISTS "${PMENU_IMGUI_DIR}/imgui.h")
  message(FATAL_ERROR "Set PMENU_IMGUI_DIR to a folder with imgui.h (Dear ImGui 1.92.x)")
endif()

add_library(ports_menu STATIC
  src/ini_file.cpp
  src/model.cpp
  src/shortcut.cpp
  src/pages.cpp
  src/menu.cpp)
target_include_directories(ports_menu PUBLIC include "${PMENU_IMGUI_DIR}")

if(PMENU_BUILD_TESTHOST)
  add_library(pmenu_imgui STATIC
    "${PMENU_IMGUI_DIR}/imgui.cpp"
    "${PMENU_IMGUI_DIR}/imgui_draw.cpp"
    "${PMENU_IMGUI_DIR}/imgui_tables.cpp"
    "${PMENU_IMGUI_DIR}/imgui_widgets.cpp")
  target_include_directories(pmenu_imgui PUBLIC "${PMENU_IMGUI_DIR}")

  add_executable(pmenu_unit_tests tests/unit_tests.cpp)
  target_link_libraries(pmenu_unit_tests PRIVATE ports_menu pmenu_imgui)

  set(host_sources testhost/main.cpp testhost/host.cpp testhost/soft_raster.cpp)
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
    PMENU_DEFAULT_FONT="${PMENU_IMGUI_DIR}/misc/fonts/Roboto-Medium.ttf"
    PMENU_SAMPLE_INI="${CMAKE_CURRENT_SOURCE_DIR}/testhost/sample.ini")
  if(PMENU_SDL3_DIR)
    target_compile_definitions(pmenu_host PRIVATE PMENU_HAVE_SDL3=1)
    target_include_directories(pmenu_host PRIVATE "${PMENU_IMGUI_DIR}/backends")
    target_link_libraries(pmenu_host PRIVATE SDL3::SDL3-static)
  endif()

  enable_testing()
  add_test(NAME unit COMMAND pmenu_unit_tests)
  file(GLOB host_scripts "${CMAKE_CURRENT_SOURCE_DIR}/testhost/scripts/*.txt")
  foreach(s ${host_scripts})
    get_filename_component(name "${s}" NAME_WE)
    file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/shots/${name}")
    add_test(NAME "script_${name}" COMMAND pmenu_host --script "${s}" --out "${CMAKE_BINARY_DIR}/shots/${name}")
  endforeach()
endif()
