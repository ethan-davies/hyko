#include "tools/PerformanceMonitor.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <vector>

namespace {

struct SeriesStats {
    float avg = 0.0f;
    float peak = 0.0f;
};

SeriesStats ComputeSeriesStats(
    const std::array<float, PerformanceMonitor::kHistorySize>& series,
    std::size_t count) {
    SeriesStats out{};
    if (count == 0) {
        return out;
    }
    float sum = 0.0f;
    float peak = series[0];
    for (std::size_t i = 0; i < count; ++i) {
        const float v = series[i];
        sum += v;
        peak = std::max(peak, v);
    }
    out.avg = sum / static_cast<float>(count);
    out.peak = peak;
    return out;
}

void FormatCompactCount(std::uint64_t value, char* buf, std::size_t size) {
    if (value >= 1'000'000ULL) {
        std::snprintf(buf, size, "%.2fM", static_cast<double>(value) / 1'000'000.0);
    } else if (value >= 10'000ULL) {
        std::snprintf(buf, size, "%.1fk", static_cast<double>(value) / 1'000.0);
    } else if (value >= 1'000ULL) {
        std::snprintf(buf, size, "%.2fk", static_cast<double>(value) / 1'000.0);
    } else {
        std::snprintf(buf, size, "%llu", static_cast<unsigned long long>(value));
    }
}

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

void DrawModeBadge(bool is3D) {
    const char* label = is3D ? "3D Project" : "2D Project";
    const ImVec4 bgColor = is3D
        ? ImVec4(0.18f, 0.42f, 0.68f, 0.90f)
        : ImVec4(0.20f, 0.52f, 0.36f, 0.90f);
    ImGui::PushStyleColor(ImGuiCol_Button, bgColor);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, bgColor);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, bgColor);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f);
    ImGui::SmallButton(label);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(3);
}

void DrawKpiCard(
    const char* id,
    const char* label,
    const char* valueText,
    const char* subtitle,
    const char* tooltip,
    ImVec4 accentColor) {
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 5.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 6.0f));
    if (ImGui::BeginChild(
            id,
            ImVec2(0.0f, 68.0f),
            ImGuiChildFlags_Borders,
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImGui::TextDisabled("%s", label);
        ImGui::PushStyleColor(ImGuiCol_Text, accentColor);
        ImGui::SetWindowFontScale(1.25f);
        ImGui::TextUnformatted(valueText);
        ImGui::SetWindowFontScale(1.0f);
        ImGui::PopStyleColor();
        if (subtitle != nullptr && subtitle[0] != '\0') {
            ImGui::TextDisabled("%s", subtitle);
        }
    }
    ImGui::EndChild();
    if (tooltip != nullptr && tooltip[0] != '\0' && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", tooltip);
    }
    ImGui::PopStyleVar(2);
}

void DrawSparklineSection(
    const char* title,
    const char* plotId,
    const float* values,
    int count,
    int offset,
    float current,
    const SeriesStats& stats,
    float minScale,
    ImVec4 lineColor,
    float height = 56.0f) {
    char curBuf[32];
    char avgBuf[32];
    char peakBuf[32];
    FormatCompactCount(static_cast<std::uint64_t>(std::max(0.0f, current + 0.5f)), curBuf, sizeof(curBuf));
    FormatCompactCount(static_cast<std::uint64_t>(std::max(0.0f, stats.avg + 0.5f)), avgBuf, sizeof(avgBuf));
    FormatCompactCount(static_cast<std::uint64_t>(std::max(0.0f, stats.peak + 0.5f)), peakBuf, sizeof(peakBuf));

    char summary[96];
    std::snprintf(summary, sizeof(summary), "Cur %s  |  Avg %s  |  Peak %s", curBuf, avgBuf, peakBuf);

    ImGui::TextUnformatted(title);
    const float summaryWidth = ImGui::CalcTextSize(summary).x;
    const float avail = ImGui::GetContentRegionAvail().x;
    if (avail > summaryWidth + 16.0f) {
        ImGui::SameLine(ImGui::GetCursorPosX() + avail - summaryWidth);
        ImGui::TextDisabled("%s", summary);
    }

    const float scaleMax = std::max(minScale, stats.peak * 1.2f);
    ImGui::PushStyleColor(ImGuiCol_PlotLines, lineColor);
    ImGui::PlotLines(
        plotId,
        values,
        count,
        offset,
        nullptr,
        0.0f,
        scaleMax,
        ImVec2(-FLT_MIN, height));
    ImGui::PopStyleColor();
}

void DrawKeyValueRow(const char* label, const char* value, const char* tooltip = nullptr) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::TextUnformatted(label);
    if (tooltip != nullptr && tooltip[0] != '\0' && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", tooltip);
    }
    ImGui::TableNextColumn();
    ImGui::TextUnformatted(value);
    if (tooltip != nullptr && tooltip[0] != '\0' && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", tooltip);
    }
}

void DrawCountRow(const char* label, std::size_t value, bool hideEmpty, const char* tooltip = nullptr) {
    if (hideEmpty && value == 0) {
        return;
    }
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    if (value == 0) {
        ImGui::TextDisabled("%s", label);
    } else {
        ImGui::TextUnformatted(label);
    }
    if (tooltip != nullptr && tooltip[0] != '\0' && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", tooltip);
    }
    ImGui::TableNextColumn();
    if (value == 0) {
        ImGui::TextDisabled("%zu", value);
    } else {
        ImGui::Text("%zu", value);
    }
    if (tooltip != nullptr && tooltip[0] != '\0' && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", tooltip);
    }
}

void DrawResourceBarRow(const char* label, std::size_t count, std::size_t total, ImVec4 color) {
    const float fraction = total > 0 ? static_cast<float>(count) / static_cast<float>(total) : 0.0f;
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    if (count == 0) {
        ImGui::TextDisabled("%s", label);
    } else {
        ImGui::TextUnformatted(label);
    }
    ImGui::TableNextColumn();
    if (count == 0) {
        ImGui::TextDisabled("%zu", count);
    } else {
        ImGui::Text("%zu", count);
    }
    ImGui::TableNextColumn();
    char overlay[32];
    std::snprintf(overlay, sizeof(overlay), "%.0f%%", static_cast<double>(fraction * 100.0f));
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, color);
    ImGui::ProgressBar(fraction, ImVec2(-FLT_MIN, 0.0f), count > 0 ? overlay : "");
    ImGui::PopStyleColor();
}

}  // namespace

void PerformanceMonitor::ClearHistory() {
    m_FrameMs.fill(0.0f);
    m_Fps.fill(0.0f);
    m_GpuMs.fill(0.0f);
    m_HistScripts.fill(0.0f);
    m_HistPhysics.fill(0.0f);
    m_HistScene.fill(0.0f);
    m_HistRender.fill(0.0f);
    m_HistUi.fill(0.0f);
    m_DrawCalls.fill(0.0f);
    m_Quads.fill(0.0f);
    m_DrawCalls3D.fill(0.0f);
    m_Triangles3D.fill(0.0f);
    m_ShadowDraws3D.fill(0.0f);
    m_Cursor = 0;
    m_Count = 0;
}

void PerformanceMonitor::Record(const FrameProfileSample& sample) {
    if (m_Paused) {
        return;
    }
    m_Last = sample;
    m_FrameMs[m_Cursor] = sample.frameMs;
    m_Fps[m_Cursor] = sample.fps;
    m_GpuMs[m_Cursor] = sample.gpuTotalMs;
    m_HistScripts[m_Cursor] = sample.scriptsMs;
    m_HistPhysics[m_Cursor] = sample.physicsMs;
    m_HistScene[m_Cursor] = sample.sceneUpdateMs;
    m_HistRender[m_Cursor] = sample.renderMs;
    m_HistUi[m_Cursor] = sample.uiMs;
    m_DrawCalls[m_Cursor] = static_cast<float>(sample.drawCalls);
    m_Quads[m_Cursor] = static_cast<float>(sample.quads);
    m_DrawCalls3D[m_Cursor] = static_cast<float>(sample.drawCalls3D);
    m_Triangles3D[m_Cursor] = static_cast<float>(sample.triangles3D);
    m_ShadowDraws3D[m_Cursor] = static_cast<float>(sample.shadowDrawCalls3D);
    m_Cursor = (m_Cursor + 1) % kHistorySize;
    if (m_Count < kHistorySize) {
        ++m_Count;
    }
}

void PerformanceMonitor::Draw(const hyko::Scene& scene, const hyko::ResourceManager& resources, bool is3D) {
    if (m_TimingOpen) {
        DrawTimingWindow();
    }
    if (m_RendererOpen) {
        DrawRendererWindow(scene, resources, is3D);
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
        ClearHistory();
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

    // Stacked Frame Timeline Graph
    ImGui::SeparatorText("Frame Timeline (Stacked Subsystems)");
    {
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const float graphW = std::max(120.0f, avail.x);
        const float graphH = 88.0f;
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1(p0.x + graphW, p0.y + graphH);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p0, p1, IM_COL32(22, 24, 28, 255), 3.0f);
        dl->AddRect(p0, p1, IM_COL32(55, 60, 70, 255), 3.0f);

        const float scaleMs = std::max(33.3f, plotMaxMs);
        if (m_Count > 0) {
            const float barW = graphW / static_cast<float>(kHistorySize);
            const std::size_t startIdx = m_Count < kHistorySize ? 0 : m_Cursor;
            const ImU32 colScripts = IM_COL32(242, 184, 71, 235);
            const ImU32 colPhysics = IM_COL32(115, 217, 115, 235);
            const ImU32 colScene = IM_COL32(191, 140, 242, 235);
            const ImU32 colRender = IM_COL32(235, 107, 102, 235);
            const ImU32 colUi = IM_COL32(89, 209, 209, 235);
            for (std::size_t i = 0; i < m_Count; ++i) {
                const std::size_t idx = (startIdx + i) % kHistorySize;
                const float x0 = p0.x + static_cast<float>(i) * barW;
                const float x1 = std::max(x0 + 1.0f, x0 + barW - 0.5f);
                float yBot = p1.y;
                auto stackSlice = [&](float ms, ImU32 col) {
                    if (ms <= 0.0f) {
                        return;
                    }
                    const float h = (ms / scaleMs) * graphH;
                    const float yTop = std::max(p0.y, yBot - h);
                    dl->AddRectFilled(ImVec2(x0, yTop), ImVec2(x1, yBot), col);
                    yBot = yTop;
                };
                stackSlice(m_HistScripts[idx], colScripts);
                stackSlice(m_HistPhysics[idx], colPhysics);
                stackSlice(m_HistScene[idx], colScene);
                stackSlice(m_HistRender[idx], colRender);
                stackSlice(m_HistUi[idx], colUi);
            }
        }
        // 60 FPS (16.67ms) and 30 FPS (33.33ms) reference lines
        const float y60 = p1.y - (16.67f / scaleMs) * graphH;
        if (y60 > p0.y && y60 < p1.y) {
            dl->AddLine(ImVec2(p0.x, y60), ImVec2(p1.x, y60), IM_COL32(100, 220, 120, 140), 1.0f);
            dl->AddText(ImVec2(p0.x + 4.0f, y60 - 13.0f), IM_COL32(120, 230, 140, 200), "16.6ms (60 FPS)");
        }
        const float y30 = p1.y - (33.33f / scaleMs) * graphH;
        if (y30 > p0.y && y30 < p1.y) {
            dl->AddLine(ImVec2(p0.x, y30), ImVec2(p1.x, y30), IM_COL32(240, 170, 70, 140), 1.0f);
            dl->AddText(ImVec2(p0.x + 4.0f, y30 - 13.0f), IM_COL32(245, 185, 90, 200), "33.3ms (30 FPS)");
        }
        ImGui::Dummy(ImVec2(graphW, graphH));
    }

    // Hierarchical CPU Scopes
    if (!m_Last.cpuSpans.empty() && ImGui::CollapsingHeader("Hierarchical CPU Scopes", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::BeginTable("CpuScopeTree", 3, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Scope", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Time (ms)", ImGuiTableColumnFlags_WidthFixed, 82.0f);
            ImGui::TableSetupColumn("Frame %", ImGuiTableColumnFlags_WidthFixed, 68.0f);
            ImGui::TableHeadersRow();
            const float denom = std::max(0.001f, m_Last.frameMs);
            for (const hyko::CpuProfileSpan& span : m_Last.cpuSpans) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (span.depth > 0) {
                    ImGui::Indent(static_cast<float>(span.depth) * 14.0f);
                }
                ImGui::TextUnformatted(span.name.c_str());
                if (span.depth > 0) {
                    ImGui::Unindent(static_cast<float>(span.depth) * 14.0f);
                }
                ImGui::TableNextColumn();
                ImGui::Text("%.3f", static_cast<double>(span.durationMs));
                ImGui::TableNextColumn();
                ImGui::Text("%.1f%%", static_cast<double>((span.durationMs / denom) * 100.0f));
            }
            ImGui::EndTable();
        }
    }

    // OpenGL GPU Pass Timings
    if (!m_Last.gpuPasses.empty() && ImGui::CollapsingHeader("GPU Pass Timings (GL_TIME_ELAPSED)", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Text("Total GPU: %.2f ms", static_cast<double>(m_Last.gpuTotalMs));
        const float gpuTotal = std::max(0.001f, m_Last.gpuTotalMs);
        for (const hyko::GpuPassTiming& pass : m_Last.gpuPasses) {
            DrawPhaseBar(pass.name.c_str(), pass.gpuMs, gpuTotal, ImVec4(0.38f, 0.76f, 0.96f, 1.0f));
        }
    }

    ImGui::End();
}

void PerformanceMonitor::DrawRendererWindow(const hyko::Scene& scene, const hyko::ResourceManager& resources, bool is3D) {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + 700.0f, viewport->Pos.y + 110.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(520.0f, 560.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Renderer & Scene Monitor###HykoPerfRenderer", &m_RendererOpen, ImGuiWindowFlags_NoDocking)) {
        ImGui::End();
        return;
    }

    // Header toolbar: project mode badge + sampling controls.
    DrawModeBadge(is3D);
    ImGui::SameLine();
    if (ImGui::SmallButton(m_Paused ? "Resume" : "Pause")) {
        m_Paused = !m_Paused;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Clear History")) {
        ClearHistory();
    }
    if (m_Paused) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.95f, 0.72f, 0.28f, 1.0f), "PAUSED");
    }
    ImGui::Spacing();

    const int offset = m_Count < kHistorySize ? 0 : static_cast<int>(m_Cursor);
    const int count = static_cast<int>(m_Count);

    // Pre-collect scene counts once so both Renderer and Scene tabs can use them.
    std::size_t activeEntities = 0;
    std::size_t inactiveEntities = 0;
    std::size_t prefabCount = 0;
    std::size_t cameraCount = 0;
    std::size_t spriteCount = 0;
    std::size_t shapeCount = 0;
    std::size_t tilemapCount = 0;
    std::size_t light2DCount = 0;
    std::size_t shadowCaster2DCount = 0;
    std::size_t collider2DBox = 0;
    std::size_t collider2DCircle = 0;
    std::size_t collider2DCapsule = 0;
    std::size_t collider2DPolygon = 0;
    std::size_t rigidbody2DCount = 0;
    std::size_t joint2DCount = 0;
    std::size_t meshCount = 0;
    std::size_t materialCount = 0;
    std::size_t light3DCount = 0;
    std::size_t skyboxCount = 0;
    std::size_t collider3DBox = 0;
    std::size_t collider3DSphere = 0;
    std::size_t collider3DCapsule = 0;
    std::size_t collider3DConvex = 0;
    std::size_t collider3DMesh = 0;
    std::size_t rigidbody3DCount = 0;
    std::size_t character3DCount = 0;
    std::size_t joint3DCount = 0;
    std::size_t emitterCount = 0;
    std::size_t activeParticles = 0;
    std::size_t animatorCount = 0;
    std::size_t audioSourceCount = 0;
    std::size_t uiCount = 0;
    std::size_t textCount = 0;
    std::size_t scriptCount = 0;

    for (const hyko::Entity& entity : scene.Entities()) {
        if (entity.active) {
            ++activeEntities;
        } else {
            ++inactiveEntities;
        }
        if (!entity.prefab.asset.empty()) {
            ++prefabCount;
        }
        if (entity.camera) {
            ++cameraCount;
        }
        if (entity.sprite) {
            ++spriteCount;
        }
        if (entity.shape) {
            ++shapeCount;
        }
        if (entity.tilemap) {
            ++tilemapCount;
        }
        if (entity.light2D) {
            ++light2DCount;
        }
        if (entity.shadowCaster2D) {
            ++shadowCaster2DCount;
        }
        if (entity.collider) {
            ++collider2DBox;
        }
        if (entity.circleCollider) {
            ++collider2DCircle;
        }
        if (entity.capsuleCollider) {
            ++collider2DCapsule;
        }
        if (entity.polygonCollider) {
            ++collider2DPolygon;
        }
        if (entity.rigidbody) {
            ++rigidbody2DCount;
        }
        if (entity.joint2D) {
            ++joint2DCount;
        }
        if (entity.mesh) {
            ++meshCount;
        }
        if (entity.material) {
            ++materialCount;
        }
        if (entity.light3D) {
            ++light3DCount;
        }
        if (entity.skybox) {
            ++skyboxCount;
        }
        if (entity.boxCollider3D) {
            ++collider3DBox;
        }
        if (entity.sphereCollider3D) {
            ++collider3DSphere;
        }
        if (entity.capsuleCollider3D) {
            ++collider3DCapsule;
        }
        if (entity.convexHullCollider3D) {
            ++collider3DConvex;
        }
        if (entity.meshCollider3D) {
            ++collider3DMesh;
        }
        if (entity.rigidbody3D) {
            ++rigidbody3DCount;
        }
        if (entity.character3D) {
            ++character3DCount;
        }
        if (entity.joint3D) {
            ++joint3DCount;
        }
        if (entity.particles) {
            ++emitterCount;
            activeParticles += scene.ActiveParticleCount(entity.id);
        }
        if (entity.animator) {
            ++animatorCount;
        }
        if (entity.audioSource) {
            ++audioSourceCount;
        }
        if (entity.ui) {
            ++uiCount;
        }
        if (entity.text) {
            ++textCount;
        }
        scriptCount += entity.scripts.size();
    }

    if (ImGui::BeginTabBar("RendererMonitorTabs")) {
        // Tab 1: Renderer (switches automatically between 3D and 2D based on project mode)
        const char* rendererTabLabel = is3D ? "3D Renderer###RendererTab" : "2D Renderer###RendererTab";
        if (ImGui::BeginTabItem(rendererTabLabel)) {
            if (is3D) {
                char drawsVal[32];
                char drawsSub[48];
                char drawsTip[96];
                char trisVal[32];
                char trisSub[48];
                char trisTip[96];
                char vertsVal[32];
                char vertsTip[64];
                char splitVal[32];
                char splitSub[48];
                char splitTip[96];

                FormatCompactCount(m_Last.drawCalls3D, drawsVal, sizeof(drawsVal));
                std::snprintf(drawsSub, sizeof(drawsSub), "+%u shadow", m_Last.shadowDrawCalls3D);
                std::snprintf(
                    drawsTip,
                    sizeof(drawsTip),
                    "Main pass: %u draw calls\nShadow pass: %u draw calls\nTotal: %u",
                    m_Last.drawCalls3D,
                    m_Last.shadowDrawCalls3D,
                    m_Last.drawCalls3D + m_Last.shadowDrawCalls3D);

                FormatCompactCount(m_Last.triangles3D, trisVal, sizeof(trisVal));
                char shadowTrisCompact[32];
                FormatCompactCount(m_Last.shadowTriangles3D, shadowTrisCompact, sizeof(shadowTrisCompact));
                std::snprintf(trisSub, sizeof(trisSub), "+%s shadow", shadowTrisCompact);
                std::snprintf(
                    trisTip,
                    sizeof(trisTip),
                    "Main pass: %u triangles\nShadow pass: %u triangles",
                    m_Last.triangles3D,
                    m_Last.shadowTriangles3D);

                FormatCompactCount(m_Last.vertices3D, vertsVal, sizeof(vertsVal));
                std::snprintf(vertsTip, sizeof(vertsTip), "Main pass vertices: %u", m_Last.vertices3D);

                std::snprintf(splitVal, sizeof(splitVal), "%u / %u", m_Last.opaqueDraws3D, m_Last.transparentDraws3D);
                std::snprintf(splitSub, sizeof(splitSub), "%u skinned", m_Last.skinnedDraws3D);
                std::snprintf(
                    splitTip,
                    sizeof(splitTip),
                    "Opaque draws: %u\nTransparent draws: %u\nSkinned draws: %u",
                    m_Last.opaqueDraws3D,
                    m_Last.transparentDraws3D,
                    m_Last.skinnedDraws3D);

                if (ImGui::BeginTable("Render3DKpi", 4, ImGuiTableFlags_SizingStretchSame)) {
                    ImGui::TableNextColumn();
                    DrawKpiCard("##kpi-3d-draws", "Draw Calls", drawsVal, drawsSub, drawsTip, ImVec4(0.45f, 0.78f, 1.0f, 1.0f));
                    ImGui::TableNextColumn();
                    DrawKpiCard("##kpi-3d-tris", "Triangles", trisVal, trisSub, trisTip, ImVec4(0.95f, 0.76f, 0.35f, 1.0f));
                    ImGui::TableNextColumn();
                    DrawKpiCard("##kpi-3d-verts", "Vertices", vertsVal, "main pass", vertsTip, ImVec4(0.76f, 0.62f, 0.98f, 1.0f));
                    ImGui::TableNextColumn();
                    DrawKpiCard("##kpi-3d-split", "Opaque / Alpha", splitVal, splitSub, splitTip, ImVec4(0.48f, 0.88f, 0.56f, 1.0f));
                    ImGui::EndTable();
                }

                ImGui::Spacing();
                const SeriesStats drawStats = ComputeSeriesStats(m_DrawCalls3D, m_Count);
                DrawSparklineSection(
                    "3D Draw Calls",
                    "##draws3d-plot",
                    m_DrawCalls3D.data(),
                    count,
                    offset,
                    static_cast<float>(m_Last.drawCalls3D),
                    drawStats,
                    10.0f,
                    ImVec4(0.45f, 0.78f, 1.0f, 1.0f));

                ImGui::Spacing();
                const SeriesStats triStats = ComputeSeriesStats(m_Triangles3D, m_Count);
                DrawSparklineSection(
                    "3D Triangles",
                    "##tris3d-plot",
                    m_Triangles3D.data(),
                    count,
                    offset,
                    static_cast<float>(m_Last.triangles3D),
                    triStats,
                    100.0f,
                    ImVec4(0.95f, 0.76f, 0.35f, 1.0f));

                ImGui::Spacing();
                const SeriesStats shadowStats = ComputeSeriesStats(m_ShadowDraws3D, m_Count);
                DrawSparklineSection(
                    "Shadow Pass Draws",
                    "##shadow3d-plot",
                    m_ShadowDraws3D.data(),
                    count,
                    offset,
                    static_cast<float>(m_Last.shadowDrawCalls3D),
                    shadowStats,
                    10.0f,
                    ImVec4(0.92f, 0.48f, 0.45f, 1.0f),
                    44.0f);

                ImGui::SeparatorText("3D Pipeline Breakdown");
                if (ImGui::BeginTable("Pipeline3D", 2, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
                    char buf[96];
                    std::snprintf(buf, sizeof(buf), "%u opaque, %u transparent, %u skinned", m_Last.opaqueDraws3D, m_Last.transparentDraws3D, m_Last.skinnedDraws3D);
                    DrawKeyValueRow("Mesh Passes", buf);

                    char shadowTrisBuf[32];
                    FormatCompactCount(m_Last.shadowTriangles3D, shadowTrisBuf, sizeof(shadowTrisBuf));
                    std::snprintf(buf, sizeof(buf), "%u draws (%s tris)", m_Last.shadowDrawCalls3D, shadowTrisBuf);
                    DrawKeyValueRow("Shadow Pass", buf);

                    std::snprintf(
                        buf,
                        sizeof(buf),
                        "%u point, %u spot (%u shadow-casting)",
                        m_Last.pointLights3D,
                        m_Last.spotLights3D,
                        m_Last.shadowLights3D);
                    DrawKeyValueRow("Active Lights", buf);

                    DrawKeyValueRow("Skybox / IBL", m_Last.skyboxDrawn3D ? "Active" : "None");
                    ImGui::EndTable();
                }

                if (m_Last.drawCalls > 0 || m_Last.quads > 0) {
                    ImGui::SeparatorText("2D & UI Overlay");
                    if (ImGui::BeginTable("Overlay2DIn3D", 2, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
                        char buf[96];
                        std::snprintf(buf, sizeof(buf), "%u draws, %u quads (%u tris)", m_Last.drawCalls, m_Last.quads, m_Last.quads * 2u);
                        DrawKeyValueRow("Overlay Pass", buf, "Sprites, billboards, gizmos, and UI rendered via Renderer2D");
                        ImGui::EndTable();
                    }
                }
            } else {
                const std::uint32_t tris2D = m_Last.quads * 2u;
                const std::uint32_t verts2D = m_Last.quads * 4u;
                const float quadsPerDraw = m_Last.drawCalls > 0
                    ? static_cast<float>(m_Last.quads) / static_cast<float>(m_Last.drawCalls)
                    : 0.0f;

                char drawsVal[32];
                char drawsSub[48];
                char drawsTip[64];
                char quadsVal[32];
                char quadsTip[64];
                char trisVal[32];
                char trisTip[64];
                char vertsVal[32];
                char vertsTip[64];

                FormatCompactCount(m_Last.drawCalls, drawsVal, sizeof(drawsVal));
                std::snprintf(drawsSub, sizeof(drawsSub), "%.1f quads/draw", static_cast<double>(quadsPerDraw));
                std::snprintf(drawsTip, sizeof(drawsTip), "2D draw calls: %u", m_Last.drawCalls);

                FormatCompactCount(m_Last.quads, quadsVal, sizeof(quadsVal));
                std::snprintf(quadsTip, sizeof(quadsTip), "Quads submitted: %u", m_Last.quads);

                FormatCompactCount(tris2D, trisVal, sizeof(trisVal));
                std::snprintf(trisTip, sizeof(trisTip), "Triangles: %u", tris2D);

                FormatCompactCount(verts2D, vertsVal, sizeof(vertsVal));
                std::snprintf(vertsTip, sizeof(vertsTip), "Vertices: %u", verts2D);

                if (ImGui::BeginTable("Render2DKpi", 4, ImGuiTableFlags_SizingStretchSame)) {
                    ImGui::TableNextColumn();
                    DrawKpiCard("##kpi-2d-draws", "Draw Calls", drawsVal, drawsSub, drawsTip, ImVec4(0.45f, 0.78f, 1.0f, 1.0f));
                    ImGui::TableNextColumn();
                    DrawKpiCard("##kpi-2d-quads", "Quads", quadsVal, "batched", quadsTip, ImVec4(0.48f, 0.88f, 0.56f, 1.0f));
                    ImGui::TableNextColumn();
                    DrawKpiCard("##kpi-2d-tris", "Triangles", trisVal, "2 / quad", trisTip, ImVec4(0.95f, 0.76f, 0.35f, 1.0f));
                    ImGui::TableNextColumn();
                    DrawKpiCard("##kpi-2d-verts", "Vertices", vertsVal, "4 / quad", vertsTip, ImVec4(0.76f, 0.62f, 0.98f, 1.0f));
                    ImGui::EndTable();
                }

                ImGui::Spacing();
                const SeriesStats drawStats = ComputeSeriesStats(m_DrawCalls, m_Count);
                DrawSparklineSection(
                    "2D Draw Calls",
                    "##draws-plot",
                    m_DrawCalls.data(),
                    count,
                    offset,
                    static_cast<float>(m_Last.drawCalls),
                    drawStats,
                    10.0f,
                    ImVec4(0.45f, 0.78f, 1.0f, 1.0f));

                ImGui::Spacing();
                const SeriesStats quadStats = ComputeSeriesStats(m_Quads, m_Count);
                DrawSparklineSection(
                    "Quads",
                    "##quads-plot",
                    m_Quads.data(),
                    count,
                    offset,
                    static_cast<float>(m_Last.quads),
                    quadStats,
                    64.0f,
                    ImVec4(0.48f, 0.88f, 0.56f, 1.0f));

                ImGui::SeparatorText("Batching & 2D Pipeline");
                constexpr float kBatchCapacity = 10000.0f;
                const float batchFill = std::clamp(quadsPerDraw / kBatchCapacity, 0.0f, 1.0f);
                char batchOverlay[64];
                std::snprintf(
                    batchOverlay,
                    sizeof(batchOverlay),
                    "%.1f / %.0f quads per draw (%.1f%%)",
                    static_cast<double>(quadsPerDraw),
                    static_cast<double>(kBatchCapacity),
                    static_cast<double>(batchFill * 100.0f));
                ImGui::TextDisabled("Avg Batch Fill");
                ImGui::ProgressBar(batchFill, ImVec2(-FLT_MIN, 0.0f), batchOverlay);

                if (ImGui::BeginTable("Pipeline2D", 2, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
                    char buf[64];
                    std::snprintf(buf, sizeof(buf), "%zu lights, %zu shadow casters", light2DCount, shadowCaster2DCount);
                    DrawKeyValueRow("2D Lighting", buf);
                    std::snprintf(buf, sizeof(buf), "%zu layers", scene.Layers().size());
                    DrawKeyValueRow("Sorting Layers", buf);
                    ImGui::EndTable();
                }
            }
            ImGui::EndTabItem();
        }

        // Tab 2: Scene (mode-aware entity & component breakdown)
        if (ImGui::BeginTabItem("Scene")) {
            const std::size_t totalEntities = scene.Entities().size();
            const float activeRatio = totalEntities > 0
                ? static_cast<float>(activeEntities) / static_cast<float>(totalEntities)
                : 0.0f;

            char totalBuf[32];
            char activeSub[48];
            char camBuf[32];
            char prefabBuf[32];
            char scriptBuf[32];
            FormatCompactCount(totalEntities, totalBuf, sizeof(totalBuf));
            std::snprintf(activeSub, sizeof(activeSub), "%zu active / %zu off", activeEntities, inactiveEntities);
            FormatCompactCount(cameraCount, camBuf, sizeof(camBuf));
            FormatCompactCount(prefabCount, prefabBuf, sizeof(prefabBuf));
            FormatCompactCount(scriptCount, scriptBuf, sizeof(scriptBuf));

            if (ImGui::BeginTable("SceneOverviewKpi", 4, ImGuiTableFlags_SizingStretchSame)) {
                ImGui::TableNextColumn();
                DrawKpiCard("##kpi-ent", "Entities", totalBuf, activeSub, nullptr, ImVec4(0.45f, 0.78f, 1.0f, 1.0f));
                ImGui::TableNextColumn();
                DrawKpiCard("##kpi-cam", "Cameras", camBuf, "in scene", nullptr, ImVec4(0.48f, 0.88f, 0.56f, 1.0f));
                ImGui::TableNextColumn();
                DrawKpiCard("##kpi-prefab", "Prefabs", prefabBuf, "instances", nullptr, ImVec4(0.76f, 0.62f, 0.98f, 1.0f));
                ImGui::TableNextColumn();
                DrawKpiCard("##kpi-scripts", "Scripts", scriptBuf, "attached", nullptr, ImVec4(0.95f, 0.76f, 0.35f, 1.0f));
                ImGui::EndTable();
            }

            char activeBarLabel[64];
            std::snprintf(
                activeBarLabel,
                sizeof(activeBarLabel),
                "%zu / %zu active (%.0f%%)",
                activeEntities,
                totalEntities,
                static_cast<double>(activeRatio * 100.0f));
            ImGui::ProgressBar(activeRatio, ImVec2(-FLT_MIN, 0.0f), activeBarLabel);
            ImGui::Checkbox("Hide zero-count components", &m_HideEmptySceneRows);

            if (is3D) {
                ImGui::SeparatorText("3D Components");
                const std::size_t totalColliders3D =
                    collider3DBox + collider3DSphere + collider3DCapsule + collider3DConvex + collider3DMesh;
                char collider3DTip[128];
                std::snprintf(
                    collider3DTip,
                    sizeof(collider3DTip),
                    "Box: %zu\nSphere: %zu\nCapsule: %zu\nConvex Hull: %zu\nMesh: %zu",
                    collider3DBox,
                    collider3DSphere,
                    collider3DCapsule,
                    collider3DConvex,
                    collider3DMesh);

                if (ImGui::BeginTable("Scene3DComponents", 2, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
                    DrawCountRow("Meshes", meshCount, m_HideEmptySceneRows);
                    DrawCountRow("Materials", materialCount, m_HideEmptySceneRows);
                    DrawCountRow("3D Lights", light3DCount, m_HideEmptySceneRows);
                    DrawCountRow("Skyboxes", skyboxCount, m_HideEmptySceneRows);
                    DrawCountRow("3D Colliders", totalColliders3D, m_HideEmptySceneRows, collider3DTip);
                    DrawCountRow("3D Rigidbodies", rigidbody3DCount, m_HideEmptySceneRows);
                    DrawCountRow("Character Controllers", character3DCount, m_HideEmptySceneRows);
                    DrawCountRow("3D Joints", joint3DCount, m_HideEmptySceneRows);
                    ImGui::EndTable();
                }
            } else {
                ImGui::SeparatorText("2D Components");
                const std::size_t totalColliders2D =
                    collider2DBox + collider2DCircle + collider2DCapsule + collider2DPolygon;
                char collider2DTip[128];
                std::snprintf(
                    collider2DTip,
                    sizeof(collider2DTip),
                    "Box: %zu\nCircle: %zu\nCapsule: %zu\nPolygon: %zu",
                    collider2DBox,
                    collider2DCircle,
                    collider2DCapsule,
                    collider2DPolygon);

                if (ImGui::BeginTable("Scene2DComponents", 2, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
                    DrawCountRow("Sprites", spriteCount, m_HideEmptySceneRows);
                    DrawCountRow("Shapes", shapeCount, m_HideEmptySceneRows);
                    DrawCountRow("Tilemaps", tilemapCount, m_HideEmptySceneRows);
                    DrawCountRow("2D Lights", light2DCount, m_HideEmptySceneRows);
                    DrawCountRow("2D Shadow Casters", shadowCaster2DCount, m_HideEmptySceneRows);
                    DrawCountRow("2D Colliders", totalColliders2D, m_HideEmptySceneRows, collider2DTip);
                    DrawCountRow("2D Rigidbodies", rigidbody2DCount, m_HideEmptySceneRows);
                    DrawCountRow("2D Joints", joint2DCount, m_HideEmptySceneRows);
                    DrawCountRow("Sorting Layers", scene.Layers().size(), m_HideEmptySceneRows);
                    ImGui::EndTable();
                }
            }

            ImGui::SeparatorText("Shared Components");
            if (ImGui::BeginTable("SceneSharedComponents", 2, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
                DrawCountRow("Particle Emitters", emitterCount, m_HideEmptySceneRows);
                DrawCountRow("Active Particles", activeParticles, m_HideEmptySceneRows);
                DrawCountRow("Animators", animatorCount, m_HideEmptySceneRows);
                DrawCountRow("Audio Sources", audioSourceCount, m_HideEmptySceneRows);
                DrawCountRow("UI Elements", uiCount, m_HideEmptySceneRows);
                DrawCountRow("Text Elements", textCount, m_HideEmptySceneRows);
                DrawCountRow("Attached Scripts", scriptCount, m_HideEmptySceneRows);
                ImGui::EndTable();
            }

            ImGui::EndTabItem();
        }

        // Tab 3: Loaded Resources
        if (ImGui::BeginTabItem("Resources")) {
            const hyko::ResourceManager::ResourceCounts counts = resources.Counts();
            const std::size_t totalResources =
                counts.textures + counts.meshes + counts.sprites + counts.shaders + counts.sounds + counts.fonts;

            ImGui::Text("Total Loaded Assets: %zu", totalResources);
            const double vramMb = static_cast<double>(resources.EstimatedVramBytes()) / (1024.0 * 1024.0);
            ImGui::Text("Estimated GPU VRAM (Textures + Meshes): %.2f MB", vramMb);
            if (m_Last.gpuTotalMs > 0.0f) {
                ImGui::Text("GPU Frame Time: %.2f ms", static_cast<double>(m_Last.gpuTotalMs));
            }
            ImGui::Spacing();

            if (ImGui::BeginTable("ResourceBreakdown", 3, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Asset Type", ImGuiTableColumnFlags_WidthFixed, 100.0f);
                ImGui::TableSetupColumn("Count", ImGuiTableColumnFlags_WidthFixed, 56.0f);
                ImGui::TableSetupColumn("Share", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableHeadersRow();

                if (is3D) {
                    DrawResourceBarRow("Meshes", counts.meshes, totalResources, ImVec4(0.45f, 0.78f, 1.0f, 1.0f));
                    DrawResourceBarRow("Textures", counts.textures, totalResources, ImVec4(0.48f, 0.88f, 0.56f, 1.0f));
                    DrawResourceBarRow("Shaders", counts.shaders, totalResources, ImVec4(0.95f, 0.76f, 0.35f, 1.0f));
                    DrawResourceBarRow("Sounds", counts.sounds, totalResources, ImVec4(0.76f, 0.62f, 0.98f, 1.0f));
                    DrawResourceBarRow("Sprites", counts.sprites, totalResources, ImVec4(0.35f, 0.82f, 0.82f, 1.0f));
                    DrawResourceBarRow("Fonts", counts.fonts, totalResources, ImVec4(0.92f, 0.52f, 0.48f, 1.0f));
                } else {
                    DrawResourceBarRow("Sprites", counts.sprites, totalResources, ImVec4(0.48f, 0.88f, 0.56f, 1.0f));
                    DrawResourceBarRow("Textures", counts.textures, totalResources, ImVec4(0.45f, 0.78f, 1.0f, 1.0f));
                    DrawResourceBarRow("Shaders", counts.shaders, totalResources, ImVec4(0.95f, 0.76f, 0.35f, 1.0f));
                    DrawResourceBarRow("Sounds", counts.sounds, totalResources, ImVec4(0.76f, 0.62f, 0.98f, 1.0f));
                    DrawResourceBarRow("Fonts", counts.fonts, totalResources, ImVec4(0.92f, 0.52f, 0.48f, 1.0f));
                    DrawResourceBarRow("Meshes", counts.meshes, totalResources, ImVec4(0.35f, 0.82f, 0.82f, 1.0f));
                }
                ImGui::EndTable();
            }

            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }

    ImGui::End();
}
