#pragma once
#include <string>
#include <vector>

enum class LogLevel { Info, Warning, Error };
struct LogEntry { LogLevel level; std::string text; int count = 1; };
std::vector<LogEntry>& LogEntries();
extern std::string LogPrefix;       // put before every message: which player of a test it comes from
void Log(LogLevel level, const char* fmt, ...);
#define LOG_INFO(...)  Log(LogLevel::Info, __VA_ARGS__)
#define LOG_WARN(...)  Log(LogLevel::Warning, __VA_ARGS__)
#define LOG_ERROR(...) Log(LogLevel::Error, __VA_ARGS__)
