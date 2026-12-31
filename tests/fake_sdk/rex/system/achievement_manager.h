// Stand-in, see ../cvar.h.
#pragma once
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace rex::system {

struct AchievementInfo {
  uint32_t id = 0;
  std::string label;
  std::string description;
  std::string unachieved_description;
  uint32_t gamerscore = 0;
};
struct AchievementEvent {
  AchievementInfo achievement;
};
class AchievementManager {
 public:
  std::vector<AchievementInfo> ListAchievements() const { return fake_list; }
  bool IsUnlocked(uint32_t id) const { return fake_unlocked.count(id) != 0; }

  std::vector<AchievementInfo> fake_list;
  std::set<uint32_t> fake_unlocked;
};

}  // namespace rex::system
