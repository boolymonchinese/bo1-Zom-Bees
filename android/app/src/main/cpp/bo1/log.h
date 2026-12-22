// Logging: logcat plus an in-memory ring buffer that the launcher can show/share without adb.
#pragma once

#include <string>

namespace bo1 {

enum class LogLevel { Debug, Info, Warn, Error };

void Log(LogLevel level, const char* tag, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
// Last lines of the ring buffer, oldest first.
std::string LogDump();
void LogClear();

#define BO1_LOGI(tag, ...) ::bo1::Log(::bo1::LogLevel::Info, tag, __VA_ARGS__)
#define BO1_LOGW(tag, ...) ::bo1::Log(::bo1::LogLevel::Warn, tag, __VA_ARGS__)
#define BO1_LOGE(tag, ...) ::bo1::Log(::bo1::LogLevel::Error, tag, __VA_ARGS__)

}  // namespace bo1
