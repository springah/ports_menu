# ports_menu_rexglue: the optional second part, for games on the ReXGlue SDK. See "Games on the ReXGlue SDK" in the README.
# Built only when a game names the SDK's target(s) in PMENU_REXGLUE_TARGETS; the first part does not know of it.
foreach(t ${PMENU_REXGLUE_TARGETS})
  if(NOT TARGET ${t})
    message(FATAL_ERROR "PMENU_REXGLUE_TARGETS: there is no target named ${t} (add the SDK before this library)")
  endif()
endforeach()

add_library(ports_menu_rexglue STATIC
  src/achievement_icons.cpp
  src/achievements_page.cpp
  src/common_settings.cpp
  src/cvar_settings.cpp
  src/ini_edit.cpp
  src/input_reader.cpp
  src/keys_page.cpp
  src/overlay_menu.cpp
  src/updates_page.cpp
  src/window_size.cpp)
if(PMENU_REXGLUE_WHEEL)
  target_sources(ports_menu_rexglue PRIVATE src/wheel_pages.cpp src/wheel_table.cpp)
  target_compile_definitions(ports_menu_rexglue PUBLIC PMENU_REXGLUE_WHEEL=1)   # wheel_pages.h asks for it
endif()
if(PMENU_REXGLUE_SETUP)
  target_sources(ports_menu_rexglue PRIVATE src/setup_dialog.cpp)
endif()
target_compile_features(ports_menu_rexglue PUBLIC cxx_std_23)   # what the SDK's headers need
if(WIN32)
  target_compile_definitions(ports_menu_rexglue PRIVATE _CRT_SECURE_NO_WARNINGS)   # getenv, sscanf
endif()
target_include_directories(ports_menu_rexglue PUBLIC include)
target_link_libraries(ports_menu_rexglue PUBLIC ports_menu)
if(UNIX AND NOT APPLE)
  # The SDK's headers and definitions, and nothing to link: the game links the SDK itself, whose runtime holds SDL and exports
  # it. Named here as well, the SDK's own list (with a static SDL in it) could come before that runtime in the game's link line,
  # and a second SDL would be linked into the game.
  foreach(t ${PMENU_REXGLUE_TARGETS})
    target_include_directories(ports_menu_rexglue PUBLIC $<TARGET_PROPERTY:${t},INTERFACE_INCLUDE_DIRECTORIES>)
    target_compile_definitions(ports_menu_rexglue PUBLIC $<TARGET_PROPERTY:${t},INTERFACE_COMPILE_DEFINITIONS>)
    target_compile_options(ports_menu_rexglue PRIVATE $<TARGET_PROPERTY:${t},INTERFACE_COMPILE_OPTIONS>)
    add_dependencies(ports_menu_rexglue ${t})   # its generated headers
  endforeach()
else()
  target_link_libraries(ports_menu_rexglue PUBLIC ${PMENU_REXGLUE_TARGETS})
endif()
