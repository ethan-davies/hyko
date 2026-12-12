#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hyko {

struct GpuPassTiming {
    std::string name;
    float gpuMs = 0.0f;
};

// Non-blocking double-buffered OpenGL GL_TIME_ELAPSED pass profiler.
class GpuProfiler {
public:
    static constexpr std::size_t kMaxPasses = 16;

    GpuProfiler() = default;
    ~GpuProfiler();

    GpuProfiler(const GpuProfiler&) = delete;
    GpuProfiler& operator=(const GpuProfiler&) = delete;

    void BeginFrame();
    void EndFrame();

    void BeginPass(std::string_view name);
    void EndPass();

    const std::vector<GpuPassTiming>& LastTimings() const { return m_LastTimings; }
    float TotalGpuMs() const { return m_TotalGpuMs; }

private:
    void EnsureInitialized();

    struct PassSlot {
        std::string name;
        std::uint32_t queryId = 0;
        bool active = false;
    };

    bool m_Initialized = false;
    bool m_ActiveQuery = false;
    std::size_t m_WriteBuffer = 0;
    std::size_t m_PassCount[2] = {0, 0};
    std::array<std::array<PassSlot, kMaxPasses>, 2> m_Slots{};
    std::vector<GpuPassTiming> m_LastTimings;
    float m_TotalGpuMs = 0.0f;
};

}  // namespace hyko
