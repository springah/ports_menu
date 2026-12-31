// The achievements the SDK keeps (its AchievementManager) as a list page: the list from the player's own game files, with what
// this player has unlocked. The page only reads it.
//
// Each row has its achievement's icon where the game hands them over (OverlayHost::achievement_icon, the same the unlock notice
// has its icon from), and there is nothing else to do for it. The page itself asks for none, for it is drawn inside the overlay's
// pass: OverlayMenu::PrepareOverlay gets them, a few at a time from the moment the menu opens, and until one is there an empty
// plate keeps its place. An achievement that is unlocked while the list is up changes its row with ShowUnlocked. Without
// achievement_icon the list is as it was: no icons, no room for them, and read when it is shown.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "ports_menu/ports_menu.h"

namespace rex::system {
class AchievementManager;
}

namespace pmenu::rexglue {

// `manager` may answer null (no game running yet): the list is empty then. It is asked on the thread that presents. Made in
// OverlayMenu::SetUp's `pages` or later: a page made before the OverlayMenu has no icons.
std::unique_ptr<Page> MakeAchievementsPage(std::string title, std::function<rex::system::AchievementManager*()> manager);

}  // namespace pmenu::rexglue
