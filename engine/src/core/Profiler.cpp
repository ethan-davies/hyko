#include "hyko/Profiler.h"

namespace hyko {

CpuProfiler& CpuProfiler::Global() {
    static CpuProfiler instance;
    return instance;
}

void CpuProfiler::BeginFrame() {
    m_Current.clear();
    m_Starts.clear();
    m_Depth = 0;
    m_FrameStart = Clock::now();
    m_InFrame = true;
}

void CpuProfiler::EndFrame() {
    if (!m_InFrame) {
        return;
    }
    const auto now = Clock::now();
    m_LastFrameMs = std::chrono::duration<float, std::milli>(now - m_FrameStart).count();
    m_LastFrame = m_Current;
    m_InFrame = false;
}

std::size_t CpuProfiler::BeginScope(std::string_view name) {
    if (!m_InFrame) {
        return static_cast<std::size_t>(-1);
    }
    const auto now = Clock::now();
    const std::size_t idx = m_Current.size();
    CpuProfileSpan span;
    span.name = std::string(name);
    span.depth = m_Depth++;
    span.startMs = std::chrono::duration<float, std::milli>(now - m_FrameStart).count();
    m_Current.push_back(std::move(span));
    m_Starts.push_back(now);
    return idx;
}

void CpuProfiler::EndScope(std::size_t index) {
    if (!m_InFrame || index >= m_Current.size()) {
        return;
    }
    const auto now = Clock::now();
    m_Current[index].durationMs = std::chrono::duration<float, std::milli>(now - m_Starts[index]).count();
    if (m_Depth > 0) {
        --m_Depth;
    }
}

}  // namespace hyko
