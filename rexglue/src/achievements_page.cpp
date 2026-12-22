// The achievements page (achievements_page.h).
#include "ports_menu_rexglue/achievements_page.h"

#include <utility>
#include <vector>

#include <rex/system/achievement_manager.h>

namespace pmenu::rexglue {

std::unique_ptr<Page> MakeAchievementsPage(std::string title, std::function<rex::system::AchievementManager*()> manager) {
  // The line above the list, made with the list so that the two always agree.
  const auto summary = std::make_shared<std::string>();
  const auto items = [manager = std::move(manager), summary] {
    std::vector<ListItem> list;
    summary->clear();
    const rex::system::AchievementManager* const all = manager ? manager() : nullptr;
    if (all == nullptr) return list;
    int unlocked = 0, earned = 0, total = 0;
    for (const rex::system::AchievementInfo& a : all->ListAchievements()) {
      ListItem item;
      item.done = all->IsUnlocked(a.id);
      item.title = a.label;
      item.detail = item.done ? a.description : a.unachieved_description;
      item.right = std::to_string(a.gamerscore) + "G";
      total += int(a.gamerscore);
      if (item.done) {
        ++unlocked;
        earned += int(a.gamerscore);
      }
      list.push_back(std::move(item));
    }
    *summary = std::to_string(unlocked) + " / " + std::to_string(list.size()) + " unlocked, " + std::to_string(earned) + "G / " +
               std::to_string(total) + "G. Saved automatically.";
    return list;
  };
  return std::make_unique<ListPage>(std::move(title), [summary] { return *summary; }, items);
}

}  // namespace pmenu::rexglue
