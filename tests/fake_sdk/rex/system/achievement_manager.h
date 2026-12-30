// Stand-in, see ../cvar.h.
#pragma once
#include <cstdint>
#include <string>

namespace rex::system {

struct AchievementInfo {
  uint32_t id = 0;
  std::string label;
  uint32_t gamerscore = 0;
};
struct AchievementEvent {
  AchievementInfo achievement;
};

}  // namespace rex::system
