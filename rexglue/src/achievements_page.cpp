// The achievements page (achievements_page.h).
#include "ports_menu_rexglue/achievements_page.h"

#include <utility>
#include <vector>

#include <rex/system/achievement_manager.h>

#include "achievement_icons.h"

namespace pmenu::rexglue {

std::unique_ptr<Page> MakeAchievementsPage(std::string title, std::function<rex::system::AchievementManager*()> manager) {
  // The line above the list, made with the list so that the two always agree.
  const auto summary = std::make_shared<std::string>();
  const std::shared_ptr<AchievementIcons> icons = AchievementIcons::Current();
  if (icons != nullptr) {
    icons->SetList([manager] {
      const rex::system::AchievementManager* const all = manager ? manager() : nullptr;
      return all != nullptr ? all->ListAchievements() : std::vector<rex::system::AchievementInfo>();
    });
  }
  const auto items = [manager, summary, icons] {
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
      if (icons != nullptr) item.icon = icons->Look(a);   // only looks: this runs inside the overlay's pass
      total += int(a.gamerscore);
      if (item.done) {
        ++unlocked;
        earned += int(a.gamerscore);
      }
      list.push_back(std::move(item));
    }
    if (icons != nullptr && icons->KeepsRoom())   // for all or for none, so that the titles stand in one line
      for (ListItem& item : list) item.icon_room = true;
    *summary = std::to_string(unlocked) + " / " + std::to_string(list.size()) + " unlocked, " + std::to_string(earned) + "G / " +
               std::to_string(total) + "G. Saved automatically.";
    return list;
  };
  std::function<uint64_t()> version;
  if (icons != nullptr) version = [icons] { return icons->version(); };
  return std::make_unique<ListPage>(std::move(title), [summary] { return *summary; }, items, std::move(version));
}

}  // namespace pmenu::rexglue
