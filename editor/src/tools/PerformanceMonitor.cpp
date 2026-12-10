#include "tools/PerformanceMonitor.h"

#include <imgui.h>

#include <algorithm>
#include <vector>

namespace {

void DrawPhaseBar(const char* label, float ms, float totalMs, ImVec4 color) {
    const float fraction = totalMs > 0.0001f ? std::clamp(ms / totalMs, 0.0f, 1.0f) : 0.0f;
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, color);
    char overlay[64];
    std::snprintf(overlay, sizeof(overlay), "%.2f ms (%.0f%%)", static_cast<double>(ms), static_cast<double>(fraction * 100.0f));
    ImGui::Text("%-13s", label);
    ImGui::SameLine(110.0f);
    ImGui::ProgressBar(fraction, ImVec2(-FLT_MIN, 0.0f), overlay);
    ImGui::PopStyleColor();
}

}  // namespace

void PerformanceMonitor::Record(const FrameProfileSample& sample) {
    if (m_Paused) {
        return;
    }
    m_Last = sample;
    m_FrameMs[m_Cursor] = sample.frameMs;
    m_Fps[m_Cursor] = sample.fps;
    m_DrawCalls[m_Cursor] = static_cast<float>(sample.drawCalls);
    m_Quads[m_Cursor] = static_cast<float>(sample.quads);
    m_Cursor = (m_Cursor + 1) % kHistorySize;
    if (m_Count < kHistorySize) {
        ++m_Count;
    }
}

void PerformanceMonitor::Draw(const hyko::Scene& scene, const hyko::ResourceManager& resources) {
    if (m_TimingOpen) {
        DrawTimingWindow();
    }
    if (m_RendererOpen) {
        DrawRendererWindow(scene, resources);
    }
}

void PerformanceMonitor::DrawTimingWindow() {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + 140.0f, viewport->Pos.y + 110.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(540.0f, 460.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Frame & Timing Monitor###HykoPerfTiming", &m_TimingOpen, ImGuiWindowFlags_NoDocking)) {
        ImGui::End();
        return;
    }

    if (ImGui::Button(m_Paused ? "Resume" : "Pause")) {
        m_Paused = !m_Paused;
    }
    ImGui::SameLine();
    if (ImGui::Button("Clear History")) {
        m_FrameMs.fill(0.0f);
        m_Fps.fill(0.0f);
        m_DrawCalls.fill(0.0f);
        m_Quads.fill(0.0f);
        m_Cursor = 0;
        m_Count = 0;
    }

    float minMs = 0.0f;
    float maxMs = 0.0f;
    float avgMs = 0.0f;
    float onePercentLowFps = 0.0f;
    if (m_Count > 0) {
        minMs = m_FrameMs[0];
        maxMs = m_FrameMs[0];
        float sum = 0.0f;
        std::vector<float> sorted;
        sorted.reserve(m_Count);
        for (std::size_t i = 0; i < m_Count; ++i) {
            const float v = m_FrameMs[i];
            minMs = std::min(minMs, v);
            maxMs = std::max(maxMs, v);
            sum += v;
            sorted.push_back(v);
        }
        avgMs = sum / static_cast<float>(m_Count);
        std::sort(sorted.begin(), sorted.end());
        const std::size_t p99Index = std::min(sorted.size() - 1, (sorted.size() * 99) / 100);
        if (sorted[p99Index] > 0.001f) {
            onePercentLowFps = 1000.0f / sorted[p99Index];
        }
    }

    ImGui::SeparatorText("Summary");
    if (ImGui::BeginTable("PerfSummary", 4, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextColumn();
        ImGui::Text("FPS\n%.0f", static_cast<double>(m_Last.fps));
        ImGui::TableNextColumn();
        ImGui::Text("Frame\n%.2f ms", static_cast<double>(m_Last.frameMs));
        ImGui::TableNextColumn();
        ImGui::Text("Avg / Max\n%.2f / %.2f ms", static_cast<double>(avgMs), static_cast<double>(maxMs));
        ImGui::TableNextColumn();
        ImGui::Text("1%% Low\n%.0f FPS", static_cast<double>(onePercentLowFps));
        ImGui::EndTable();
    }

    const int offset = m_Count < kHistorySize ? 0 : static_cast<int>(m_Cursor);
    const int count = static_cast<int>(m_Count);
    const float plotMaxMs = std::max(33.3f, maxMs * 1.15f);
    ImGui::SeparatorText("Frame Time (ms)");
    ImGui::PlotLines(
        "##frame-ms",
        m_FrameMs.data(),
        count,
        offset,
        nullptr,
        0.0f,
        plotMaxMs,
        ImVec2(-FLT_MIN, 85.0f));

    ImGui::SeparatorText("FPS");
    float maxFps = 60.0f;
    for (std::size_t i = 0; i < m_Count; ++i) {
        maxFps = std::max(maxFps, m_Fps[i]);
    }
    ImGui::PlotLines(
        "##fps-plot",
        m_Fps.data(),
        count,
        offset,
        nullptr,
        0.0f,
        maxFps * 1.1f,
        ImVec2(-FLT_MIN, 70.0f));

    ImGui::SeparatorText("CPU Phase Breakdown");
    const float phaseTotal = std::max(
        m_Last.frameMs,
        m_Last.inputMs + m_Last.scriptsMs + m_Last.physicsMs + m_Last.sceneUpdateMs + m_Last.renderMs + m_Last.uiMs + m_Last.swapMs);
    DrawPhaseBar("Input", m_Last.inputMs, phaseTotal, ImVec4(0.35f, 0.70f, 0.95f, 1.0f));
    DrawPhaseBar("Scripts", m_Last.scriptsMs, phaseTotal, ImVec4(0.95f, 0.72f, 0.28f, 1.0f));
    DrawPhaseBar("Physics", m_Last.physicsMs, phaseTotal, ImVec4(0.45f, 0.85f, 0.45f, 1.0f));
    DrawPhaseBar("Scene Update", m_Last.sceneUpdateMs, phaseTotal, ImVec4(0.75f, 0.55f, 0.95f, 1.0f));
    DrawPhaseBar("Render Scene", m_Last.renderMs, phaseTotal, ImVec4(0.92f, 0.42f, 0.40f, 1.0f));
    DrawPhaseBar("Editor UI", m_Last.uiMs, phaseTotal, ImVec4(0.35f, 0.82f, 0.82f, 1.0f));
    DrawPhaseBar("Swap Buffers", m_Last.swapMs, phaseTotal, ImVec4(0.62f, 0.66f, 0.72f, 1.0f));

    ImGui::End();
}

void PerformanceMonitor::DrawRendererWindow(const hyko::Scene& scene, const hyko::ResourceManager& resources) {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + 700.0f, viewport->Pos.y + 110.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(440.0f, 460.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Renderer & Scene Monitor###HykoPerfRenderer", &m_RendererOpen, ImGuiWindowFlags_NoDocking)) {
        ImGui::End();
        return;
    }

    const int offset = m_Count < kHistorySize ? 0 : static_cast<int>(m_Cursor);
    const int count = static_cast<int>(m_Count);

    float maxDraws = 10.0f;
    float maxQuads = 64.0f;
    for (std::size_t i = 0; i < m_Count; ++i) {
        maxDraws = std::max(maxDraws, m_DrawCalls[i]);
        maxQuads = std::max(maxQuads, m_Quads[i]);
    }

    ImGui::SeparatorText("2D Renderer");
    if (ImGui::BeginTable("RenderCounts", 4, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextColumn();
        ImGui::Text("Draw Calls\n%u", m_Last.drawCalls);
        ImGui::TableNextColumn();
        ImGui::Text("Quads\n%u", m_Last.quads);
        ImGui::TableNextColumn();
        ImGui::Text("Triangles\n%u", m_Last.quads * 2u);
        ImGui::TableNextColumn();
        ImGui::Text("Vertices\n%u", m_Last.quads * 4u);
        ImGui::EndTable();
    }

    ImGui::TextUnformatted("Draw Calls");
    ImGui::PlotLines(
        "##draws-plot",
        m_DrawCalls.data(),
        count,
        offset,
        nullptr,
        0.0f,
        maxDraws * 1.2f,
        ImVec2(-FLT_MIN, 64.0f));

    ImGui::TextUnformatted("Quads");
    ImGui::PlotLines(
        "##quads-plot",
        m_Quads.data(),
        count,
        offset,
        nullptr,
        0.0f,
        maxQuads * 1.2f,
        ImVec2(-FLT_MIN, 64.0f));

    std::size_t spriteCount = 0;
    std::size_t colliderCount = 0;
    std::size_t rigidbodyCount = 0;
    std::size_t emitterCount = 0;
    std::size_t activeParticles = 0;
    std::size_t scriptCount = 0;
    for (const hyko::Entity& entity : scene.Entities()) {
        if (entity.sprite) {
            ++spriteCount;
        }
        if (entity.collider) {
            ++colliderCount;
        }
        if (entity.rigidbody) {
            ++rigidbodyCount;
        }
        if (entity.particles) {
            ++emitterCount;
            activeParticles += scene.ActiveParticleCount(entity.id);
        }
        scriptCount += entity.scripts.size();
    }

    ImGui::SeparatorText("Scene");
    if (ImGui::BeginTable("SceneCounts", 2, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
        auto row = [](const char* label, std::size_t value) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(label);
            ImGui::TableNextColumn();
            ImGui::Text("%zu", value);
        };
        row("Entities", scene.Entities().size());
        row("Sprites", spriteCount);
        row("Colliders", colliderCount);
        row("Rigidbodies", rigidbodyCount);
        row("Particle Emitters", emitterCount);
        row("Active Particles", activeParticles);
        row("Attached Scripts", scriptCount);
        row("Sorting Layers", scene.Layers().size());
        ImGui::EndTable();
    }

    const hyko::ResourceManager::ResourceCounts counts = resources.Counts();
    ImGui::SeparatorText("Loaded Resources");
    if (ImGui::BeginTable("ResourceCounts", 2, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
        auto row = [](const char* label, std::size_t value) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(label);
            ImGui::TableNextColumn();
            ImGui::Text("%zu", value);
        };
        row("Textures", counts.textures);
        row("Sprites", counts.sprites);
        row("Shaders", counts.shaders);
        row("Sounds", counts.sounds);
        row("Meshes", counts.meshes);
        ImGui::EndTable();
    }

    ImGui::End();
}
