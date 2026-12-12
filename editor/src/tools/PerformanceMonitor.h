#pragma once

#include "hyko/GpuProfiler.h"
#include "hyko/Profiler.h"
#include "hyko/Renderer2D.h"
#include "hyko/ResourceManager.h"
#include "hyko/Scene.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

struct FrameProfileSample {
    float frameMs = 0.0f;
    float fps = 0.0f;
    float inputMs = 0.0f;
    float scriptsMs = 0.0f;
    float physicsMs = 0.0f;
    float sceneUpdateMs = 0.0f;
    float renderMs = 0.0f;
    float uiMs = 0.0f;
    float swapMs = 0.0f;
    std::uint32_t drawCalls = 0;
    std::uint32_t quads = 0;
    std::uint32_t drawCalls3D = 0;
    std::uint32_t opaqueDraws3D = 0;
    std::uint32_t transparentDraws3D = 0;
    std::uint32_t skinnedDraws3D = 0;
    std::uint32_t triangles3D = 0;
    std::uint32_t vertices3D = 0;
    std::uint32_t shadowDrawCalls3D = 0;
    std::uint32_t shadowTriangles3D = 0;
    std::uint32_t pointLights3D = 0;
    std::uint32_t spotLights3D = 0;
    std::uint32_t shadowLights3D = 0;
    bool skyboxDrawn3D = false;
    float gpuTotalMs = 0.0f;
    std::uint64_t estimatedVramBytes = 0;
    std::vector<hyko::CpuProfileSpan> cpuSpans;
    std::vector<hyko::GpuPassTiming> gpuPasses;
};

class PerformanceMonitor {
public:
    static constexpr std::size_t kHistorySize = 240;

    void Record(const FrameProfileSample& sample);
    void Draw(const hyko::Scene& scene, const hyko::ResourceManager& resources, bool is3D);

    bool IsTimingOpen() const { return m_TimingOpen; }
    void SetTimingOpen(bool open) { m_TimingOpen = open; }
    bool IsRendererOpen() const { return m_RendererOpen; }
    void SetRendererOpen(bool open) { m_RendererOpen = open; }

private:
    void ClearHistory();
    void DrawTimingWindow();
    void DrawRendererWindow(const hyko::Scene& scene, const hyko::ResourceManager& resources, bool is3D);

    bool m_TimingOpen = false;
    bool m_RendererOpen = false;
    bool m_Paused = false;
    bool m_HideEmptySceneRows = false;
    std::array<float, kHistorySize> m_FrameMs{};
    std::array<float, kHistorySize> m_Fps{};
    std::array<float, kHistorySize> m_GpuMs{};
    std::array<float, kHistorySize> m_HistScripts{};
    std::array<float, kHistorySize> m_HistPhysics{};
    std::array<float, kHistorySize> m_HistScene{};
    std::array<float, kHistorySize> m_HistRender{};
    std::array<float, kHistorySize> m_HistUi{};
    std::array<float, kHistorySize> m_DrawCalls{};
    std::array<float, kHistorySize> m_Quads{};
    std::array<float, kHistorySize> m_DrawCalls3D{};
    std::array<float, kHistorySize> m_Triangles3D{};
    std::array<float, kHistorySize> m_ShadowDraws3D{};
    std::size_t m_Cursor = 0;
    std::size_t m_Count = 0;
    FrameProfileSample m_Last{};
};
