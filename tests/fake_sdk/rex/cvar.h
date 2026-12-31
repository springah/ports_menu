// A stand-in for the few SDK calls that cvar_settings.cpp, common_settings.cpp and wheel_pages.cpp make, for the tests: settings
// by name in a map, and what was set, in order.
#pragma once
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace rex::cvar {
inline std::map<std::string, std::string> fake_values;
inline std::vector<std::string> fake_sets;   // "vsync=true"
inline std::string GetFlagByName(std::string_view name) { return fake_values[std::string(name)]; }
inline bool SetFlagByName(std::string_view name, std::string_view value) {
  fake_sets.push_back(std::string(name) + "=" + std::string(value));
  fake_values[std::string(name)] = value;
  return true;
}
template <typename T>
T Query(std::string_view name);
template <>
inline bool Query<bool>(std::string_view name) {
  return GetFlagByName(name) == "true";
}
}  // namespace rex::cvar
