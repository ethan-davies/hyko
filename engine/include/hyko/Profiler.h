#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hyko {

struct CpuProfileSpan {
    std::string name;
    int depth = 0;
    float startMs = 0.0f;
    float durationMs = 0.0f;
};

// Lightweight hierarchical CPU frame profiler.
class CpuProfiler {
public:
    static CpuProfiler& Global();

    void BeginFrame();
    void EndFrame();

    std::size_t BeginScope(std::string_view name);
    void EndScope(std::size_t index);

    const std::vector<CpuProfileSpan>& LastFrameSpans() const { return m_LastFrame; }
    float LastFrameMs() const { return m_LastFrameMs; }

private:
    using Clock = std::chrono::steady_clock;

    Clock::time_point m_FrameStart{};
    bool m_InFrame = false;
    int m_Depth = 0;
    std::vector<CpuProfileSpan> m_Current;
    std::vector<Clock::time_point> m_Starts;
    std::vector<CpuProfileSpan> m_LastFrame;
    float m_LastFrameMs = 0.0f;
};

class ScopedCpuProfile {
public:
    explicit ScopedCpuProfile(std::string_view name, CpuProfiler& profiler = CpuProfiler::Global())
        : m_Profiler(profiler)
        , m_Index(profiler.BeginScope(name)) {}

    ~ScopedCpuProfile() { m_Profiler.EndScope(m_Index); }

    ScopedCpuProfile(const ScopedCpuProfile&) = delete;
    ScopedCpuProfile& operator=(const ScopedCpuProfile&) = delete;

private:
    CpuProfiler& m_Profiler;
    std::size_t m_Index = static_cast<std::size_t>(-1);
};

}  // namespace hyko

#define HYKO_PROFILE_CONCAT_IMPL(a, b) a##b
#define HYKO_PROFILE_CONCAT(a, b) HYKO_PROFILE_CONCAT_IMPL(a, b)
#define HYKO_PROFILE_SCOPE(name) ::hyko::ScopedCpuProfile HYKO_PROFILE_CONCAT(_hykoProf_, __LINE__)(name)
