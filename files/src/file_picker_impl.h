/**
 * @file        file_picker_impl.h
 * @brief       FilePicker's private state (see file_picker.cpp). From an earlier port by the same author (BSD 3-Clause).
 */
#pragma once

#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

#include "ports_menu_files/file_picker.h"

namespace pmenu::files {

struct FilePicker::Impl {
  std::mutex mutex;
  PickState state = PickState::kIdle;
  std::filesystem::path picked;
  std::string error;
  std::thread thread;  // the dialog's own thread.
};

}  // namespace pmenu::files
