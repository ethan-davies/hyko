#include "hyko/Log.h"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <iostream>
#include <vector>

namespace hyko {

namespace {

std::vector<LogSink>& Sinks() {
    static std::vector<LogSink> sinks;
    return sinks;
}

const char* LevelLabel(LogLevel level) {
    switch (level) {
    case LogLevel::Trace:
        return "trace";
    case LogLevel::Info:
        return "info";
    case LogLevel::Warn:
        return "warn";
    case LogLevel::Error:
        return "error";
    }
    return "info";
}

std::string CurrentTimestamp() {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto ms = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    const std::time_t tt = system_clock::to_time_t(now);
    std::tm localTm{};
#if defined(_WIN32)
    localtime_s(&localTm, &tt);
#else
    localtime_r(&tt, &localTm);
#endif
    char buf[16];
    std::snprintf(
        buf,
        sizeof(buf),
        "%02d:%02d:%02d.%03d",
        localTm.tm_hour,
        localTm.tm_min,
        localTm.tm_sec,
        static_cast<int>(ms.count()));
    return buf;
}

void Dispatch(LogMessage entry) {
    const auto& sinks = Sinks();
    if (sinks.empty()) {
        std::cerr << entry.text << '\n';
        std::cerr.flush();
        return;
    }
    for (const LogSink& sink : sinks) {
        sink(entry);
    }
}

}  // namespace

void AddLogSink(LogSink sink) {
    Sinks().push_back(std::move(sink));
}

void InstallDefaultLogSink() {
    static const bool installed = [] {
        AddLogSink([](const LogMessage& message) {
            const bool toError = message.level == LogLevel::Warn || message.level == LogLevel::Error;
            std::ostream& stream = toError ? std::cerr : std::cout;
            stream << '[' << LevelLabel(message.level) << "] " << message.text << '\n';
            stream.flush();
        });
        return true;
    }();
    (void)installed;
}

void Log(LogLevel level, std::string_view message) {
    LogMessage entry;
    entry.level = level;
    entry.text = std::string(message);
    entry.timestamp = CurrentTimestamp();
    Dispatch(std::move(entry));
}

void LogAt(LogLevel level, std::string_view message, std::string_view file, int line) {
    LogMessage entry;
    entry.level = level;
    entry.text = std::string(message);
    entry.timestamp = CurrentTimestamp();
    entry.file = std::string(file);
    entry.line = line;
    Dispatch(std::move(entry));
}

void LogAt(LogLevel level, std::string_view message, std::source_location location) {
    LogAt(level, message, location.file_name(), static_cast<int>(location.line()));
}

}  // namespace hyko
