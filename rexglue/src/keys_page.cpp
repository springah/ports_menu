// The keyboard keys page and the keys' names (keys_page.h).
#include "ports_menu_rexglue/keys_page.h"

#include <rex/cvar.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/virtual_key.h>

namespace pmenu::rexglue {
namespace {

using rex::ui::VirtualKey;

struct KeyPair {
  ImGuiKey key;
  VirtualKey vk;
};
constexpr KeyPair kKeyTable[] = {
    {ImGuiKey_Tab, VirtualKey::kTab},
    {ImGuiKey_LeftArrow, VirtualKey::kLeft},
    {ImGuiKey_RightArrow, VirtualKey::kRight},
    {ImGuiKey_UpArrow, VirtualKey::kUp},
    {ImGuiKey_DownArrow, VirtualKey::kDown},
    {ImGuiKey_PageUp, VirtualKey::kPrior},
    {ImGuiKey_PageDown, VirtualKey::kNext},
    {ImGuiKey_Home, VirtualKey::kHome},
    {ImGuiKey_End, VirtualKey::kEnd},
    {ImGuiKey_Insert, VirtualKey::kInsert},
    {ImGuiKey_Delete, VirtualKey::kDelete},
    {ImGuiKey_Backspace, VirtualKey::kBack},
    {ImGuiKey_Space, VirtualKey::kSpace},
    {ImGuiKey_Enter, VirtualKey::kReturn},
    {ImGuiKey_Escape, VirtualKey::kEscape},
    {ImGuiKey_LeftShift, VirtualKey::kShift},
    {ImGuiKey_LeftCtrl, VirtualKey::kControl},
    {ImGuiKey_LeftAlt, VirtualKey::kMenu},
    {ImGuiKey_CapsLock, VirtualKey::kCapital},
    {ImGuiKey_NumLock, VirtualKey::kNumLock},
    {ImGuiKey_ScrollLock, VirtualKey::kScroll},
    {ImGuiKey_PrintScreen, VirtualKey::kSnapshot},
    {ImGuiKey_Pause, VirtualKey::kPause},
    {ImGuiKey_GraveAccent, VirtualKey::kOem3},
    {ImGuiKey_Minus, VirtualKey::kOemMinus},
    {ImGuiKey_Equal, VirtualKey::kOemPlus},
    {ImGuiKey_LeftBracket, VirtualKey::kOem4},
    {ImGuiKey_RightBracket, VirtualKey::kOem6},
    {ImGuiKey_Backslash, VirtualKey::kOem5},
    {ImGuiKey_Semicolon, VirtualKey::kOem1},
    {ImGuiKey_Apostrophe, VirtualKey::kOem7},
    {ImGuiKey_Comma, VirtualKey::kOemComma},
    {ImGuiKey_Period, VirtualKey::kOemPeriod},
    {ImGuiKey_Slash, VirtualKey::kOem2},
    {ImGuiKey_KeypadAdd, VirtualKey::kAdd},
    {ImGuiKey_KeypadSubtract, VirtualKey::kSubtract},
    {ImGuiKey_KeypadMultiply, VirtualKey::kMultiply},
    {ImGuiKey_KeypadDivide, VirtualKey::kDivide},
    {ImGuiKey_KeypadDecimal, VirtualKey::kDecimal},
};

}  // namespace

uint16_t VkOf(ImGuiKey key) {
  const auto run = [key](ImGuiKey first, int count, VirtualKey vk) -> uint16_t {
    const int i = int(key) - int(first);
    return i >= 0 && i < count ? uint16_t(uint16_t(vk) + i) : uint16_t(0);
  };
  if (const uint16_t vk = run(ImGuiKey_A, 26, VirtualKey::kA)) return vk;
  if (const uint16_t vk = run(ImGuiKey_0, 10, VirtualKey::k0)) return vk;
  if (const uint16_t vk = run(ImGuiKey_F1, 24, VirtualKey::kF1)) return vk;
  if (const uint16_t vk = run(ImGuiKey_Keypad0, 10, VirtualKey::kNumpad0)) return vk;
  for (const KeyPair& pair : kKeyTable)
    if (pair.key == key) return uint16_t(pair.vk);
  return 0;
}

std::string KeyName(ImGuiKey key) {
  const VirtualKey vk = VirtualKey(VkOf(key));
  if (vk == VirtualKey::kNone) return {};
  if (vk == VirtualKey::kReturn) return "Return";   // the SDK has a second name for it (NumpadEnter)
  return rex::ui::VirtualKeyToString(vk);
}

std::vector<HostSetting> KeySettings(std::span<const KeyRow> rows) {
  std::vector<HostSetting> all;
  for (const KeyRow& row : rows) {
    const rex::cvar::FlagEntry* const flag = rex::cvar::GetFlagInfo(row.cvar);
    if (flag == nullptr) continue;
    Setting s = Base(row.cvar, row.label, row.help, "", row.cvar);
    s.kind = Kind::KeyBind;
    s.fallback = flag->default_value;
    s.key_scope = row.scope;
    all.push_back(OfCvar(std::move(s), row.cvar));
  }
  return all;
}

std::unique_ptr<Page> MakeKeysPage(Menu& menu, std::string title, std::span<const KeyRow> keys) {
  return std::make_unique<RowsPage>(std::move(title), [&menu, keys] {
    std::vector<Row> rows;
    for (const KeyRow& key : keys)
      if (menu.model().find(key.cvar) != nullptr) rows.push_back(Row::setting(key.cvar));
    rows.push_back(Row::action("All keys", "Default keys", [&menu, keys] {
      std::vector<std::string> ids, kept;
      for (const KeyRow& key : keys) ids.push_back(key.cvar);
      const bool changed = menu.model().reset_some(ids, &kept) != 0;
      std::string labels;
      for (const std::string& id : kept) labels += (labels.empty() ? "" : ", ") + menu.model().find(id)->label;
      if (!kept.empty()) menu.status("Left as it was, its default key is in use: " + labels + ".", true);
      else menu.status(changed ? "The keys are back to their defaults." : "The keys are at their defaults already.", false);
    }));
    rows.back().help = "\"Undo changes\" puts them back until the menu is closed.";
    return rows;
  });
}

}  // namespace pmenu::rexglue
