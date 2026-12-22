// The achievements the SDK keeps (its AchievementManager) as a list page: the list from the player's own game files, with what
// this player has unlocked. The page only reads it.
//
// No icons in the list: a list page would need every icon's texture before it is first drawn, and nothing makes them ahead
// yet. (The unlock notice has its icon: OverlayMenu::PrepareOverlay.)
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "ports_menu/ports_menu.h"

namespace rex::system {
class AchievementManager;
}

namespace pmenu::rexglue {

// `manager` may answer null (no game running yet): the list is empty then.
std::unique_ptr<Page> MakeAchievementsPage(std::string title, std::function<rex::system::AchievementManager*()> manager);

}  // namespace pmenu::rexglue
