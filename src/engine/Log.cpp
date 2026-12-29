#include "Log.h"
#include <cstdarg>
#include <cstdio>
#ifdef __ANDROID__
#include <android/log.h>
#endif

std::vector<LogEntry>& LogEntries() { static std::vector<LogEntry> e; return e; }

std::string LogPrefix;

void Log(LogLevel level, const char* fmt, ...) {
    char buf[2048]; const size_t n = (size_t)snprintf(buf, sizeof buf, "%.60s", LogPrefix.c_str());
    va_list a; va_start(a, fmt); vsnprintf(buf + n, sizeof buf - n, fmt, a); va_end(a);
    printf("%s%s\n", level == LogLevel::Error ? "[error] " : level == LogLevel::Warning ? "[warn] " : "", buf);
#ifdef __ANDROID__
    __android_log_print(level == LogLevel::Error ? ANDROID_LOG_ERROR : level == LogLevel::Warning ? ANDROID_LOG_WARN : ANDROID_LOG_INFO, "4DSpace", "%s", buf);
#endif
    auto& e = LogEntries();
    if (!e.empty() && e.back().text == buf && e.back().level == level) { e.back().count++; return; }
    if (e.size() > 2000) e.erase(e.begin(), e.begin() + 500);
    e.push_back({ level, buf });
}
