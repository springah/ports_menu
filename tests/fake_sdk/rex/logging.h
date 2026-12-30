// Stand-in, see cvar.h: the lines are kept.
#pragma once
#include <format>
#include <string>
#include <vector>

inline std::vector<std::string> fake_log;
#define REXLOG_DEBUG(...) fake_log.push_back("debug: " + std::format(__VA_ARGS__))
#define REXLOG_WARN(...) fake_log.push_back(std::format(__VA_ARGS__))
#define REXLOG_ERROR(...) fake_log.push_back("error: " + std::format(__VA_ARGS__))
