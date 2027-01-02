# ports_menu_files: the optional third part, the helper files and the updater. See "Files and the updater" in the README.
# It needs neither Dear ImGui nor the SDK, and the other parts do not know of it. A game adds the top folder of this repository
# with PMENU_BUILD_FILES set to ON, or this folder alone.
cmake_minimum_required(VERSION 3.20)
project(ports_menu_files CXX)

add_library(ports_menu_files STATIC
  src/file_picker.cpp
  src/self_update.cpp
  src/tar_extract.cpp)
target_include_directories(ports_menu_files PUBLIC include)
# Built as the ports have built these files, with clang++: C++23 and these three options. They set them on their own program, from
# where they do not reach a library.
target_compile_features(ports_menu_files PUBLIC cxx_std_17 PRIVATE cxx_std_23)
if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "GNU" OR NOT MSVC)   # not for cl and clang-cl, which spell them otherwise
  target_compile_options(ports_menu_files PRIVATE -fno-strict-aliasing -fno-char8_t)
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(ports_menu_files PRIVATE -ffp-model=strict)   # GCC has no such option
  endif()
endif()
if(WIN32)
  target_compile_definitions(ports_menu_files PRIVATE _CRT_SECURE_NO_WARNINGS)   # getenv, _wfopen
  # The download, the SHA-256, the shell that opens a page; the file dialog
  target_link_libraries(ports_menu_files PRIVATE winhttp bcrypt shell32 user32 ole32 uuid)
else()
  set(THREADS_PREFER_PTHREAD_FLAG ON)
  find_package(Threads REQUIRED)
  target_link_libraries(ports_menu_files PRIVATE Threads::Threads)
endif()
