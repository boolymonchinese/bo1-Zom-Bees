#include "log.h"

#include <cstdarg>
#include <cstdio>
#include <deque>
#include <mutex>
#include <string>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

namespace bo1 {
namespace {
std::mutex g_mu;
std::deque<std::string> g_lines;
constexpr size_t kMaxLines = 2000;
}  // namespace

void Log(LogLevel level, const char* tag, const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
#if defined(__ANDROID__)
    int prio = level == LogLevel::Error ? ANDROID_LOG_ERROR : level == LogLevel::Warn ? ANDROID_LOG_WARN
             : level == LogLevel::Info ? ANDROID_LOG_INFO : ANDROID_LOG_DEBUG;
    __android_log_print(prio, tag, "%s", buf);
#else
    std::fprintf(stderr, "[%s] %s\n", tag, buf);
#endif
    const char* lv = level == LogLevel::Error ? "E" : level == LogLevel::Warn ? "W" : level == LogLevel::Info ? "I" : "D";
    std::lock_guard<std::mutex> lock(g_mu);
    g_lines.push_back(std::string(lv) + "/" + tag + ": " + buf);
    while (g_lines.size() > kMaxLines) g_lines.pop_front();
}

std::string LogDump() {
    std::lock_guard<std::mutex> lock(g_mu);
    std::string out;
    for (const std::string& l : g_lines) {
        out += l;
        out += '\n';
    }
    return out;
}

void LogClear() {
    std::lock_guard<std::mutex> lock(g_mu);
    g_lines.clear();
}

}  // namespace bo1
