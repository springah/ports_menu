// The achievements' pictures, between the list page and OverlayMenu (internal).
//
// The page never asks the host for a picture: it looks here, inside the overlay's pass, and what is not here yet goes onto a
// waiting list. The host is asked by OverlayMenu::PrepareOverlay alone, outside the pass, for a few at a time.
//
// All of it, but for waiting(), under OverlayMenu's lock, which SetUp's `pages` does not need: nothing is drawn by then.
#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include <rex/system/achievement_manager.h>

#include "ports_menu/ports_menu.h"

namespace pmenu::rexglue {

class AchievementIcons {
 public:
  using Host = std::function<ImTextureID(const rex::system::AchievementInfo&)>;
  using List = std::function<std::vector<rex::system::AchievementInfo>()>;

  // The table of the menu there is, for a page that is made for it; null when its game hands no pictures over.
  static std::shared_ptr<AchievementIcons> Current();
  static void SetCurrent(const std::shared_ptr<AchievementIcons>& icons);

  explicit AchievementIcons(Host host) : host_(std::move(host)) {}

  // For the page. Look: the picture, or none yet, and then it is waited for. Never calls the host.
  Icon Look(const rex::system::AchievementInfo& a);
  // Do the rows keep room for a picture? Not where the game turned out to have none at all.
  bool KeepsRoom() const { return !waiting_list_.empty() || pictures_ > 0; }
  uint64_t version() const { return version_; }   // another one: the list is to be read again
  void SetList(List list) { list_ = std::move(list); }

  // For OverlayMenu. LookAhead: the menu has opened, so that most pictures are there before the page is.
  void LookAhead();
  void ListChanged() { ++version_; }
  bool waiting() const { return waiting_.load(std::memory_order_acquire); }   // any thread
  // These two call the host: only from PrepareOverlay.
  void AskForSome();
  Icon AskNow(const rex::system::AchievementInfo& a);

  int pictures() const { return pictures_; }
  size_t known() const { return known_.size(); }

 private:
  Icon Ask(const rex::system::AchievementInfo& a);

  Host host_;
  List list_;
  std::unordered_map<uint32_t, Icon> known_;   // by the achievement's id; without a picture as well
  std::deque<rex::system::AchievementInfo> waiting_list_;
  std::atomic<bool> waiting_{false};
  int pictures_ = 0;
  uint64_t version_ = 0;
};

}  // namespace pmenu::rexglue
