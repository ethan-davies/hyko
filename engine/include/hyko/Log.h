#pragma once

#include <format>
#include <functional>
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
    LogLevel level;
    std::string text;
};

using LogSink = std::function<void(const LogMessage&)>;

// Adds a listener. The Stage 2 editor console will subscribe here.
// Logging is main-thread only for now.
void AddLogSink(LogSink sink);

// Prints "[info] ..." to stdout and warnings/errors to stderr.
// Safe to call more than once; later calls do nothing.
void InstallDefaultLogSink();

void Log(LogLevel level, std::string_view message);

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
