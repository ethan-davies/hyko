#include "hyko/GpuProfiler.h"

#include <glad/gl.h>

namespace hyko {

GpuProfiler::~GpuProfiler() {
    if (!m_Initialized) {
        return;
    }
    for (int b = 0; b < 2; ++b) {
        for (std::size_t i = 0; i < kMaxPasses; ++i) {
            if (m_Slots[b][i].queryId != 0) {
                glDeleteQueries(1, &m_Slots[b][i].queryId);
                m_Slots[b][i].queryId = 0;
            }
        }
    }
}

void GpuProfiler::EnsureInitialized() {
    if (m_Initialized) {
        return;
    }
    for (int b = 0; b < 2; ++b) {
        for (std::size_t i = 0; i < kMaxPasses; ++i) {
            glGenQueries(1, &m_Slots[b][i].queryId);
        }
    }
    m_Initialized = true;
}

void GpuProfiler::BeginFrame() {
    EnsureInitialized();
    const std::size_t readBuffer = 1u - m_WriteBuffer;
    const std::size_t readCount = m_PassCount[readBuffer];
    if (readCount > 0) {
        std::vector<GpuPassTiming> timings;
        timings.reserve(readCount);
        float total = 0.0f;
        bool allReady = true;
        for (std::size_t i = 0; i < readCount; ++i) {
            const PassSlot& slot = m_Slots[readBuffer][i];
            if (!slot.active || slot.queryId == 0) {
                continue;
            }
            GLint available = 0;
            glGetQueryObjectiv(slot.queryId, GL_QUERY_RESULT_AVAILABLE, &available);
            if (!available) {
                allReady = false;
                break;
            }
            GLuint64 ns = 0;
            glGetQueryObjectui64v(slot.queryId, GL_QUERY_RESULT, &ns);
            const float ms = static_cast<float>(static_cast<double>(ns) / 1'000'000.0);
            timings.push_back(GpuPassTiming{slot.name, ms});
            total += ms;
        }
        if (allReady && !timings.empty()) {
            m_LastTimings = std::move(timings);
            m_TotalGpuMs = total;
        }
    }

    m_PassCount[m_WriteBuffer] = 0;
    m_ActiveQuery = false;
}

void GpuProfiler::BeginPass(std::string_view name) {
    if (!m_Initialized || m_ActiveQuery) {
        return;
    }
    const std::size_t idx = m_PassCount[m_WriteBuffer];
    if (idx >= kMaxPasses) {
        return;
    }
    PassSlot& slot = m_Slots[m_WriteBuffer][idx];
    slot.name = std::string(name);
    slot.active = true;
    glBeginQuery(GL_TIME_ELAPSED, slot.queryId);
    m_ActiveQuery = true;
}

void GpuProfiler::EndPass() {
    if (!m_Initialized || !m_ActiveQuery) {
        return;
    }
    glEndQuery(GL_TIME_ELAPSED);
    m_ActiveQuery = false;
    ++m_PassCount[m_WriteBuffer];
}

void GpuProfiler::EndFrame() {
    if (m_ActiveQuery) {
        EndPass();
    }
    m_WriteBuffer = 1u - m_WriteBuffer;
}

}  // namespace hyko
