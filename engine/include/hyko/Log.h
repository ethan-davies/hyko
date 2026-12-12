#pragma once

#include <format>
#include <functional>
#include <source_location>
#include <string>
#include <string_view>
#include <utility>

namespace hyko {

enum class LogLevel {
    Trace,
    Info,
    Warn,
    Error,
};

struct LogMessage {
    LogLevel level = LogLevel::Info;
    std::string text;
    std::string timestamp;
    std::string file;
    int line = 0;
};

using LogSink = std::function<void(const LogMessage&)>;

// Adds a listener. The editor console subscribes here.
// Logging is main-thread only for now.
void AddLogSink(LogSink sink);

// Prints "[info] ..." to stdout and warnings/errors to stderr.
// Safe to call more than once; later calls do nothing.
void InstallDefaultLogSink();

void Log(LogLevel level, std::string_view message);
void LogAt(LogLevel level, std::string_view message, std::string_view file, int line);
void LogAt(LogLevel level, std::string_view message, std::source_location location);

template <typename... Args>
void Trace(std::format_string<Args...> fmt, Args&&... args) {
    Log(LogLevel::Trace, std::format(fmt, std::forward<Args>(args)...));
}

template <typename... Args>
void Info(std::format_string<Args...> fmt, Args&&... args) {
    Log(LogLevel::Info, std::format(fmt, std::forward<Args>(args)...));
}

template <typename... Args>
void Warn(std::format_string<Args...> fmt, Args&&... args) {
    Log(LogLevel::Warn, std::format(fmt, std::forward<Args>(args)...));
}

template <typename... Args>
void Error(std::format_string<Args...> fmt, Args&&... args) {
    Log(LogLevel::Error, std::format(fmt, std::forward<Args>(args)...));
}

}  // namespace hyko

#define HYKO_LOG_TRACE(...) ::hyko::LogAt(::hyko::LogLevel::Trace, std::format(__VA_ARGS__), std::source_location::current())
#define HYKO_LOG_INFO(...)  ::hyko::LogAt(::hyko::LogLevel::Info,  std::format(__VA_ARGS__), std::source_location::current())
#define HYKO_LOG_WARN(...)  ::hyko::LogAt(::hyko::LogLevel::Warn,  std::format(__VA_ARGS__), std::source_location::current())
#define HYKO_LOG_ERROR(...) ::hyko::LogAt(::hyko::LogLevel::Error, std::format(__VA_ARGS__), std::source_location::current())
