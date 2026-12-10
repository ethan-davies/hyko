#include "hyko/Log.h"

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
    LogMessage entry{level, std::string(message)};
    const auto& sinks = Sinks();
    if (sinks.empty()) {
        std::cerr << message << '\n';
        std::cerr.flush();
        return;
    }
    for (const LogSink& sink : sinks) {
        sink(entry);
    }
}

}  // namespace hyko
