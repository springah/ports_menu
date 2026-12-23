// Settings over the SDK's cvars, and the store for them (cvar_settings.h).
#include "ports_menu_rexglue/cvar_settings.h"

#include <mutex>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>

#include "ports_menu_rexglue/ini_edit.h"

namespace pmenu::rexglue {
namespace {

class IniStore final : public Store {
 public:
  IniStore(std::vector<HostSetting> settings, SettingsFile file) : settings_(std::move(settings)), file_(std::move(file)) {}

  bool read(const std::string& section, const std::string& key, std::string& value) override {
    const HostSetting* s = find(section, key);
    if (s == nullptr) return false;
    value = s->now();
    return true;
  }

  bool write(const std::vector<Change>& changes, std::string* why) override {
    std::lock_guard<std::mutex> lock(IniFileMutex());
    const std::string where = rex::path_to_utf8(file_.path);
    std::string text;
    // A file that is there and cannot be read in full must not be replaced by one that holds these keys alone.
    if (bool exists = false; !ReadWholeFile(file_.path, text, exists) && exists) {
      REXLOG_ERROR("{}: settings NOT saved: {} cannot be read", file_.name, where);
      if (why != nullptr) *why = file_.name + ": the file cannot be read";
      return false;
    }
    std::string said;
    for (const Change& c : changes) {
      const HostSetting* s = find(c.section, c.key);
      const std::string value = s != nullptr && s->to_file ? s->to_file(c.value) : c.value;
      IniSet(text, c.section, c.key, value, file_.top_note);
      said += (said.empty() ? "" : ", ") + (c.section.empty() ? std::string() : "[" + c.section + "] ") + c.key + " = " + value;
      if (s != nullptr && !s->old_top_line.empty() && !c.section.empty() && IniRemoveTop(text, s->old_top_line) != 0)
        said += " (and the old line " + s->old_top_line + " taken out)";
    }
    std::string reason;
    if (!file_.replace || !file_.replace(file_.path, text, &reason)) {
      REXLOG_ERROR("{}: {} NOT saved to {}: {}", file_.name, said, where, reason);
      if (why != nullptr) *why = file_.name + ": " + reason;
      return false;
    }
    REXLOG_WARN("{}: {} saved to {}", file_.name, said, where);
    return true;
  }

 private:
  const HostSetting* find(const std::string& section, const std::string& key) const {
    for (const HostSetting& s : settings_)
      if (s.setting.section == section && s.setting.key == key) return &s;
    return nullptr;
  }

  std::vector<HostSetting> settings_;
  SettingsFile file_;
};

}  // namespace

std::string Cvar(const char* name) { return rex::cvar::GetFlagByName(name); }

Setting Base(const char* id, const char* label, const char* help, const char* section, const char* key) {
  Setting s;
  s.id = id;
  s.label = label;
  s.help = help;
  s.section = section;
  s.key = key;
  return s;
}

Setting Toggle(Setting s, const char* fallback, When when) {
  s.kind = Kind::Toggle;
  s.fallback = fallback;
  s.when = when;
  return s;
}

Setting Pick(Setting s, std::vector<Choice> choices, const std::string& fallback, When when) {
  s.kind = Kind::Choice;
  s.choices = std::move(choices);
  s.fallback = fallback;
  s.when = when;
  return s;
}

Setting Slide(Setting s, int min, int max, int step, const char* unit, const char* fallback) {
  s.kind = Kind::Slider;
  s.min = min;
  s.max = max;
  s.step = step;
  s.unit = unit;
  s.fallback = fallback;
  return s;
}

HostSetting OfCvar(Setting s, const char* cvar) {
  if (s.when == When::Now && !s.apply) s.apply = [cvar](const std::string& v) { rex::cvar::SetFlagByName(cvar, v); };
  return {std::move(s), [cvar] { return Cvar(cvar); }, nullptr};
}

HostSetting DeviceSwitch(Setting s, const char* cvar, std::function<bool()> works) {
  const auto was_off = std::make_shared<bool>(Cvar(cvar) == "false");
  s.apply = [cvar, was_off](const std::string& v) {
    *was_off |= v == "false";
    rex::cvar::SetFlagByName(cvar, v);
  };
  s.waits = [was_off, works = std::move(works)](const std::string& v) { return v == "true" && *was_off && works && !works(); };
  return OfCvar(std::move(s), cvar);
}

std::unique_ptr<Store> MakeStore(std::vector<HostSetting> settings, SettingsFile file) {
  return std::make_unique<IniStore>(std::move(settings), std::move(file));
}

}  // namespace pmenu::rexglue
