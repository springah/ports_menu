// Model: the settings, their values, and the three snapshots the menu needs (what the store has, what the menu
// opened with, what this run started with).
#include "ports_menu/ports_menu.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace pmenu {
namespace {

std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && std::isspace((unsigned char)s[a])) ++a;
  while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
  return s.substr(a, b - a);
}
std::string lower(std::string s) {
  for (auto& c : s) c = (char)std::tolower((unsigned char)c);
  return s;
}
bool parse_int(const std::string& t, int& out) {
  const std::string s = trim(t);
  if (s.empty()) return false;
  char* end = nullptr;
  const long v = std::strtol(s.c_str(), &end, 10);
  if (end == s.c_str() || *end != '\0') return false;
  out = (int)v;
  return true;
}
const std::string kEmpty;
bool is_stored(const Setting& s) { return !s.key.empty(); }

}  // namespace

std::vector<std::string> split_keys(const std::string& value) {
  std::vector<std::string> out;
  for (size_t p = 0; p <= value.size();) {
    const size_t q = std::min(value.find(',', p), value.size());
    const std::string k = trim(value.substr(p, q - p));
    if (!k.empty()) out.push_back(k);
    p = q + 1;
  }
  return out;
}

bool parse_bool(const std::string& text, bool& out) {
  const std::string s = lower(trim(text));
  if (s == "true" || s == "on" || s == "yes" || s == "1") { out = true; return true; }
  if (s == "false" || s == "off" || s == "no" || s == "0") { out = false; return true; }
  return false;
}

Setting& Model::add(Setting s) {
  std::string v;
  if (!normalise(s, s.fallback, v)) {
    // a fallback that is not a valid value: the first valid one
    if (s.kind == Kind::Toggle) v = "false";
    else if (s.kind == Kind::Choice) v = s.choices.empty() ? std::string() : s.choices.front().value;
    else if (s.kind == Kind::Slider) v = std::to_string(s.min);
    else v = std::string();
  }
  s.fallback = v;
  settings_.push_back(std::make_unique<Setting>(std::move(s)));
  Setting& added = *settings_.back();
  value_[added.id] = stored_[added.id] = session_[added.id] = started_[added.id] = in_force_[added.id] = v;
  keep_if_unlisted(added, v);
  return added;
}

// A value the setting keeps beside its choices becomes one more choice, once.
void Model::keep_if_unlisted(const Setting& s, const std::string& value) {
  if (s.kind != Kind::Choice || !s.keep_unlisted || value.empty()) return;
  for (const auto& c : choices(s.id))
    if (c.value == value) return;
  unlisted_[s.id].push_back({value, s.unlisted_label ? s.unlisted_label(value) : std::string()});
}

std::vector<Choice> Model::choices(const std::string& id) const {
  const Setting* s = find(id);
  if (!s) return {};
  std::vector<Choice> all = s->choices;
  const auto kept = unlisted_.find(id);
  if (kept != unlisted_.end()) all.insert(all.end(), kept->second.begin(), kept->second.end());
  return all;
}

bool Model::usable(const Setting& s, const std::string& in, std::string& out) const {
  const auto kept = unlisted_.find(s.id);
  if (kept != unlisted_.end())
    for (const auto& c : kept->second)
      if (c.value == in) { out = in; return true; }
  return normalise(s, in, out);
}

const Setting* Model::find(const std::string& id) const {
  for (auto& s : settings_)
    if (s->id == id) return s.get();
  return nullptr;
}
Setting* Model::find_mut(const std::string& id) {
  for (auto& s : settings_)
    if (s->id == id) return s.get();
  return nullptr;
}

bool Model::normalise(const Setting& s, const std::string& in, std::string& out) {
  switch (s.kind) {
    case Kind::Toggle: {
      bool b = false;
      if (!parse_bool(in, b)) return false;
      out = b ? "true" : "false";
      return true;
    }
    case Kind::Choice: {
      const std::string want = lower(trim(in));
      for (const auto& c : s.choices)
        if (lower(c.value) == want) { out = c.value; return true; }
      const std::string typed = trim(in);
      if (!s.keep_unlisted || typed.empty() || (s.accept_unlisted && !s.accept_unlisted(typed))) return false;
      out = typed;
      return true;
    }
    case Kind::Slider: {
      int v = 0;
      if (!parse_int(in, v)) return false;
      v = std::clamp(v, s.min, s.max);
      if (s.step > 1) v = s.min + ((v - s.min) + s.step / 2) / s.step * s.step;
      v = std::clamp(v, s.min, s.max);
      out = std::to_string(v);
      return true;
    }
    case Kind::KeyBind:
      out = trim(in);
      return true;
  }
  return false;
}

void Model::load(Store& store) {
  off_step_.clear();
  for (auto& s : settings_) {
    std::string raw, v;
    if (is_stored(*s) && store.read(s->section, s->key, raw) && normalise(*s, raw, v)) {
      value_[s->id] = v;
      keep_if_unlisted(*s, v);
      int n = 0;
      if (s->kind == Kind::Slider && parse_int(raw, n) && std::to_string(n) != v) {
        off_step_[s->id].raw = trim(raw);
        off_step_[s->id].shown = v;
      }
    } else {
      value_[s->id] = s->fallback;
    }
    // what was loaded counts as what the store has, also where the store's text differs: loading causes no write
    stored_[s->id] = session_[s->id] = started_[s->id] = in_force_[s->id] = value_[s->id];
    if (const auto off = off_step_.find(s->id); off != off_step_.end()) in_force_[s->id] = off->second.raw;
  }
  settling_.clear();
}

void Model::apply_all() {
  settling_.clear();
  for (auto& s : settings_) {
    in_force_[s->id] = value_[s->id];
    if (s->apply) s->apply(value_[s->id]);
  }
}

void Model::hand_over(const Setting& s, bool at_once) {
  if (s.when != When::Now || !s.apply) return;
  if (s.settle <= 0.0f) {
    s.apply(value_[s.id]);
  } else if (at_once) {
    apply_settled(s);
  } else {
    settling_[s.id] = s.settle;
  }
}

void Model::apply_settled(const Setting& s) {
  settling_.erase(s.id);
  const std::string v = value_[s.id];
  if (in_force_[s.id] == v) return;   // it came back to where it was
  in_force_[s.id] = v;
  s.apply(v);
}

void Model::settle(float dt) {
  if (settling_.empty()) return;
  for (auto& s : settings_) {
    const auto it = settling_.find(s->id);
    if (it != settling_.end() && (it->second -= dt) <= 0.0f) apply_settled(*s);
  }
}

void Model::settle_now() {
  if (settling_.empty()) return;
  for (auto& s : settings_)
    if (settling_.count(s->id) != 0) apply_settled(*s);
}

const std::string& Model::get(const std::string& id) const {
  auto it = value_.find(id);
  return it == value_.end() ? kEmpty : it->second;
}
bool Model::get_bool(const std::string& id) const { return get(id) == "true"; }
int Model::get_int(const std::string& id) const { return std::atoi(get(id).c_str()); }

bool Model::set(const std::string& id, const std::string& value) {
  Setting* s = find_mut(id);
  if (!s) return false;
  std::string v;
  if (!usable(*s, value, v)) return false;
  if (value_[id] == v) return false;
  take(*s, v);
  return true;
}

void Model::take(const Setting& s, const std::string& v) {
  value_[s.id] = v;
  keep_if_unlisted(s, v);
  if (const auto off = off_step_.find(s.id); off != off_step_.end()) {   // from now on the store's text counts
    off->second.touched = true;
    stored_[s.id] = off->second.raw;
  }
  hand_over(s, false);
}

bool Model::adopt(const std::string& id, const std::string& value) {
  const Setting* s = find(id);
  std::string v;
  if (!s || !usable(*s, value, v)) return false;
  keep_if_unlisted(*s, v);
  value_[id] = stored_[id] = session_[id] = in_force_[id] = v;
  settling_.erase(id);
  off_step_.erase(id);
  return true;
}

bool Model::reset(const std::string& id) { return reset_some({id}) != 0; }

bool Model::put_back(const std::string& id) {
  const Setting* s = find(id);
  if (!s) return false;
  // a slider shown at its fallback because that is the step nearest to what the store has: not there yet
  const auto off = off_step_.find(id);
  if (off != off_step_.end() && !off->second.touched && value_[id] == s->fallback) {
    take(*s, s->fallback);
    return true;
  }
  return set(id, s->fallback);
}
int Model::reset_some(const std::vector<std::string>& ids, std::vector<std::string>* kept) {
  // One that stays holds its key, which may be the fallback of another: so until no more of them stay.
  std::vector<std::string> go = ids, stay;
  const auto in_the_way = [&](const std::string& id) {
    const Setting* s = find(id);
    if (!s || s->kind != Kind::KeyBind || get(id) == s->fallback) return false;
    for (const auto& other : settings_) {
      if (other->kind != Kind::KeyBind || other.get() == s || may_share_key(*s, *other)) continue;
      if (std::find(go.begin(), go.end(), other->id) != go.end()) continue;
      for (const auto& want : split_keys(s->fallback))
        for (const auto& has : split_keys(get(other->id)))
          if (lower(want) == lower(has)) return true;
    }
    return false;
  };
  for (auto at = go.begin(); (at = std::find_if(go.begin(), go.end(), in_the_way)) != go.end(); go.erase(at)) stay.push_back(*at);
  if (kept) *kept = stay;
  int n = 0;
  for (const auto& id : go) n += put_back(id) ? 1 : 0;
  return n;
}
int Model::reset_all() {
  int n = 0;
  for (auto& s : settings_) n += put_back(s->id) ? 1 : 0;
  return n;
}

bool may_share_key(const Setting& a, const Setting& b) {
  return !a.key_scope.empty() && !b.key_scope.empty() && a.key_scope != b.key_scope;
}

const Setting* Model::key_user(const std::string& key, const std::string& except_id) const {
  const std::string want = lower(trim(key));
  const Setting* asking = find(except_id);
  for (auto& s : settings_) {
    if (s->kind != Kind::KeyBind || s.get() == asking || (asking && may_share_key(*asking, *s))) continue;
    for (const auto& k : split_keys(get(s->id)))
      if (lower(k) == want) return s.get();
  }
  return nullptr;
}

bool Model::step(const std::string& id, int dir) {
  const Setting* s = find(id);
  if (!s || dir == 0) return false;
  const std::string& cur = get(id);
  switch (s->kind) {
    case Kind::Toggle: return set(id, cur == "true" ? "false" : "true");
    case Kind::Choice: {
      const std::vector<Choice> all = choices(id);
      int at = 0;
      for (int i = 0; i < (int)all.size(); ++i)
        if (all[i].value == cur) at = i;
      const int to = at + (dir > 0 ? 1 : -1);
      if (to < 0 || to >= (int)all.size()) return false;
      return set(id, all[to].value);
    }
    case Kind::Slider: return set(id, std::to_string(get_int(id) + (dir > 0 ? s->step : -s->step)));
    case Kind::KeyBind: return false;
  }
  return false;
}

std::string Model::shown(const std::string& id) const {
  const Setting* s = find(id);
  if (!s) return std::string();
  const std::string& v = get(id);
  switch (s->kind) {
    case Kind::Toggle: return v == "true" ? "On" : "Off";
    case Kind::Choice:
      for (const auto& c : choices(id))
        if (c.value == v) return c.label.empty() ? c.value : c.label;
      return v;
    case Kind::Slider: return v + s->unit;
    case Kind::KeyBind: return v.empty() ? std::string("(none)") : v;
  }
  return v;
}

void Model::begin_session() {
  session_ = value_;
  for (auto& off : off_step_) off.second.touched_before = off.second.touched;
}

bool Model::session_changed() const {
  for (const auto& off : off_step_)
    if (off.second.touched != off.second.touched_before) return true;
  return session_ != value_;
}

int Model::undo() {
  int n = 0;
  for (auto& s : settings_) {
    const std::string& was = session_[s->id];
    const auto off = off_step_.find(s->id);
    if (off != off_step_.end() && off->second.touched && !off->second.touched_before) {   // back to the store's own value
      value_[s->id] = stored_[s->id] = was;
      in_force_[s->id] = off->second.raw;
      off->second.touched = false;
      settling_.erase(s->id);
      if (s->when == When::Now && s->apply) s->apply(off->second.raw);
      ++n;
    } else if (value_[s->id] != was) {
      value_[s->id] = was;
      hand_over(*s, true);
      ++n;
    }
  }
  return n;
}

bool Model::save(Store& store, int* written, std::string* why) {
  std::vector<Change> changes;
  std::vector<std::string> ids;
  for (auto& s : settings_) {
    if (!is_stored(*s) || value_[s->id] == stored_[s->id]) continue;
    changes.push_back({s->section, s->key, value_[s->id]});
    ids.push_back(s->id);
  }
  if (written) *written = (int)changes.size();
  if (changes.empty()) return true;
  if (!store.write(changes, why)) return false;
  for (auto& id : ids) {
    stored_[id] = value_[id];
    off_step_.erase(id);   // the store has the step now
  }
  return true;
}

bool Model::unsaved() const {
  for (auto& s : settings_)
    if (is_stored(*s) && value_.at(s->id) != stored_.at(s->id)) return true;
  return false;
}

bool Model::waits_for_restart(const std::string& id) const {
  const Setting* s = find(id);
  if (!s) return false;
  if (s->when == When::NextStart) return get(id) != started_.at(id);
  return s->waits && s->waits(get(id));
}

}  // namespace pmenu
