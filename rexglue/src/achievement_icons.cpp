// The achievements' pictures for the list page (achievement_icons.h).
#include "achievement_icons.h"

#include <algorithm>
#include <utility>

namespace pmenu::rexglue {
namespace {

// Each may be a file to decode, a texture to make and an upload that is waited for, so not a whole list between two pictures of
// the game. Not one by one either: the first wait of a call can be for all that the graphics card still has to draw.
constexpr int kAtOnce = 8;

std::weak_ptr<AchievementIcons> g_current;

}  // namespace

std::shared_ptr<AchievementIcons> AchievementIcons::Current() { return g_current.lock(); }
void AchievementIcons::SetCurrent(const std::shared_ptr<AchievementIcons>& icons) { g_current = icons; }

Icon AchievementIcons::Look(const rex::system::AchievementInfo& a) {
  if (const auto it = known_.find(a.id); it != known_.end()) return it->second;
  if (std::none_of(waiting_list_.begin(), waiting_list_.end(), [&](const auto& w) { return w.id == a.id; })) {
    waiting_list_.push_back(a);
    waiting_.store(true, std::memory_order_release);
  }
  return Icon();
}

void AchievementIcons::LookAhead() {
  if (!list_) return;
  for (const rex::system::AchievementInfo& a : list_()) Look(a);
}

void AchievementIcons::AskForSome() {
  for (int asked = 0; asked < kAtOnce && !waiting_list_.empty();) {
    const rex::system::AchievementInfo a = std::move(waiting_list_.front());
    waiting_list_.pop_front();
    if (known_.count(a.id) != 0) {   // its notice was quicker
      ++version_;   // the list may have waited for this one alone (KeepsRoom)
      continue;
    }
    Ask(a);
    ++asked;
  }
  waiting_.store(!waiting_list_.empty(), std::memory_order_release);
}

Icon AchievementIcons::AskNow(const rex::system::AchievementInfo& a) {
  if (const auto it = known_.find(a.id); it != known_.end() && it->second.valid()) return it->second;
  return Ask(a);
}

Icon AchievementIcons::Ask(const rex::system::AchievementInfo& a) {
  Icon icon;
  icon.texture = host_(a);
  Icon& kept = known_[a.id];
  pictures_ += int(icon.valid()) - int(kept.valid());
  kept = icon;
  ++version_;
  return icon;
}

}  // namespace pmenu::rexglue
