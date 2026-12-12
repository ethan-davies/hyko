#include "assets/UiEditor.h"

#include "tools/NativeFileDialog.h"

#include "hyko/Font.h"
#include "hyko/Renderer2D.h"
#include "hyko/Renderer3D.h"
#include "hyko/ResourceManager.h"
#include "hyko/SpriteAsset.h"
#include "hyko/Window.h"

#include <glad/gl.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace {

constexpr const char* kUiHierarchyPayload = "HYKO_UI_ENTITY";

const char* KindBadge(hyko::UiWidget kind) {
    switch (kind) {
    case hyko::UiWidget::Panel:
        return "[P]";
    case hyko::UiWidget::Label:
        return "[T]";
    case hyko::UiWidget::Button:
        return "[B]";
    case hyko::UiWidget::Bar:
        return "[=]";
    case hyko::UiWidget::Image:
        return "[I]";
    case hyko::UiWidget::Slider:
        return "[S]";
    case hyko::UiWidget::Toggle:
        return "[X]";
    case hyko::UiWidget::TextInput:
        return "[E]";
    case hyko::UiWidget::ScrollView:
        return "[V]";
    case hyko::UiWidget::HorizontalLayout:
        return "[H]";
    case hyko::UiWidget::VerticalLayout:
        return "[Y]";
    case hyko::UiWidget::GridLayout:
        return "[G]";
    }
    return "[?]";
}

const char* KindDefaultName(hyko::UiWidget kind) {
    switch (kind) {
    case hyko::UiWidget::Panel:
        return "Panel";
    case hyko::UiWidget::Label:
        return "Label";
    case hyko::UiWidget::Button:
        return "Button";
    case hyko::UiWidget::Bar:
        return "Bar";
    case hyko::UiWidget::Image:
        return "Image";
    case hyko::UiWidget::Slider:
        return "Slider";
    case hyko::UiWidget::Toggle:
        return "Toggle";
    case hyko::UiWidget::TextInput:
        return "Text Input";
    case hyko::UiWidget::ScrollView:
        return "Scroll View";
    case hyko::UiWidget::HorizontalLayout:
        return "Horizontal Layout";
    case hyko::UiWidget::VerticalLayout:
        return "Vertical Layout";
    case hyko::UiWidget::GridLayout:
        return "Grid Layout";
    }
    return "Widget";
}

std::string NextUniqueName(const hyko::Scene& scene, const char* base) {
    auto exists = [&](const std::string& candidate) {
        for (const hyko::Entity& entity : scene.Entities()) {
            if (entity.name == candidate) {
                return true;
            }
        }
        return false;
    };
    if (!exists(base)) {
        return base;
    }
    for (int index = 2; index < 10000; ++index) {
        std::string candidate = std::string(base) + " " + std::to_string(index);
        if (!exists(candidate)) {
            return candidate;
        }
    }
    return base;
}

hyko::EntityId NearestUiAncestor(const hyko::Scene& scene, hyko::EntityId id) {
    const hyko::Entity* entity = scene.Find(id);
    if (entity == nullptr) {
        return hyko::kNullEntity;
    }
    hyko::EntityId cursor = entity->parent;
    int guard = 0;
    while (cursor != hyko::kNullEntity && guard < 64) {
        const hyko::Entity* ancestor = scene.Find(cursor);
        if (ancestor == nullptr) {
            break;
        }
        if (ancestor->ui) {
            return ancestor->id;
        }
        cursor = ancestor->parent;
        ++guard;
    }
    return hyko::kNullEntity;
}

bool HasUiDescendant(const hyko::Scene& scene, hyko::EntityId parent) {
    for (const hyko::Entity& entity : scene.Entities()) {
        if (entity.ui && NearestUiAncestor(scene, entity.id) == parent) {
            return true;
        }
    }
    return false;
}

hyko::Aabb CameraBounds(const hyko::Camera& view) {
    return view.ViewBoundsXY();
}

float SnapValue(float value, float step) {
    if (step <= 0.0f) {
        return value;
    }
    return std::round(value / step) * step;
}

bool EditString(const char* id, std::string& value, std::size_t maxLen = 128) {
    std::vector<char> buffer(std::max(maxLen, value.size() + 1), '\0');
    std::snprintf(buffer.data(), buffer.size(), "%s", value.c_str());
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputText(id, buffer.data(), buffer.size())) {
        value = buffer.data();
        return true;
    }
    return false;
}

void DrawCompactVec2(const char* id, glm::vec2& v, float speed, float minVal = 0.0f, float maxVal = 0.0f) {
    ImGui::PushID(id);
    const float avail = ImGui::GetContentRegionAvail().x;
    const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    const float each = std::max(40.0f, (avail - spacing) * 0.5f);
    ImGui::SetNextItemWidth(each);
    ImGui::DragFloat("##x", &v.x, speed, minVal, maxVal, "X %.2f");
    ImGui::SameLine(0.0f, spacing);
    ImGui::SetNextItemWidth(each);
    ImGui::DragFloat("##y", &v.y, speed, minVal, maxVal, "Y %.2f");
    ImGui::PopID();
}

}  // namespace

UiEditor::UiEditor() : m_Framebuffer(1280, 720) {}

void UiEditor::ApplyRectToWidget(
    hyko::UiComponent& widget,
    const hyko::Aabb& parentBounds,
    const hyko::Aabb& desiredBounds) {
    const glm::vec2 parentSize = parentBounds.max - parentBounds.min;
    const glm::vec2 aMin(
        std::min(widget.anchorMin.x, widget.anchorMax.x),
        std::min(widget.anchorMin.y, widget.anchorMax.y));
    const glm::vec2 aMax(
        std::max(widget.anchorMin.x, widget.anchorMax.x),
        std::max(widget.anchorMin.y, widget.anchorMax.y));
    const glm::vec2 anchorSpan = (aMax - aMin) * parentSize;
    const glm::vec2 desiredSize(
        std::max(desiredBounds.max.x - desiredBounds.min.x, 0.05f),
        std::max(desiredBounds.max.y - desiredBounds.min.y, 0.05f));
    widget.size = desiredSize - anchorSpan;
    const glm::vec2 anchorRef = parentBounds.min + (aMin + (aMax - aMin) * widget.pivot) * parentSize;
    widget.offset = desiredBounds.min + widget.pivot * desiredSize - anchorRef;
}

bool UiEditor::DrawAnchorPresets(
    hyko::UiComponent& widget,
    const hyko::Aabb& parentBounds,
    bool keepVisualPosition) {
    bool changed = false;
    const hyko::Aabb before = hyko::UiRectInBounds(widget, parentBounds);

    auto applyPreset = [&](glm::vec2 aMin, glm::vec2 aMax, glm::vec2 pivot) {
        widget.anchorMin = aMin;
        widget.anchorMax = aMax;
        widget.pivot = pivot;
        if (keepVisualPosition) {
            ApplyRectToWidget(widget, parentBounds, before);
        } else {
            widget.offset = {0.0f, 0.0f};
            if (std::abs(aMax.x - aMin.x) > 0.001f) {
                widget.size.x = 0.0f;
            }
            if (std::abs(aMax.y - aMin.y) > 0.001f) {
                widget.size.y = 0.0f;
            }
        }
        changed = true;
    };

    const float cell = 24.0f;
    const float gap = 3.0f;
    const float ys[3] = {1.0f, 0.5f, 0.0f};
    const float xs[3] = {0.0f, 0.5f, 1.0f};
    const char* rowNames[3] = {"Top", "Mid", "Bot"};
    const char* colNames[3] = {"Left", "Center", "Right"};

    ImGui::PushID("anchor-presets");
    // 3x3 point anchor grid + horizontal stretch column
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) {
            if (col > 0) {
                ImGui::SameLine(0.0f, gap);
            }
            const glm::vec2 pt(xs[col], ys[row]);
            const bool active =
                glm::length(widget.anchorMin - pt) < 0.01f &&
                glm::length(widget.anchorMax - pt) < 0.01f;
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.52f, 0.85f, 1.0f));
            }
            char btnId[32];
            std::snprintf(btnId, sizeof(btnId), "##a_%d_%d", row, col);
            if (ImGui::Button(btnId, ImVec2(cell, cell))) {
                applyPreset(pt, pt, pt);
            }
            if (active) {
                ImGui::PopStyleColor();
            }
            // Draw small dot inside the button representing the anchor corner/center
            const ImVec2 bMin = ImGui::GetItemRectMin();
            const ImVec2 bMax = ImGui::GetItemRectMax();
            const float px = bMin.x + 5.0f + xs[col] * (bMax.x - bMin.x - 10.0f);
            const float py = bMin.y + 5.0f + (1.0f - ys[row]) * (bMax.y - bMin.y - 10.0f);
            ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(px, py), 3.0f, IM_COL32(235, 240, 250, 255));
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s-%s", rowNames[row], colNames[col]);
            }
        }
        // Horizontal stretch button for this row
        ImGui::SameLine(0.0f, gap + 4.0f);
        const glm::vec2 hMin(0.0f, ys[row]);
        const glm::vec2 hMax(1.0f, ys[row]);
        const bool hActive =
            glm::length(widget.anchorMin - hMin) < 0.01f &&
            glm::length(widget.anchorMax - hMax) < 0.01f;
        if (hActive) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.52f, 0.85f, 1.0f));
        }
        char hId[32];
        std::snprintf(hId, sizeof(hId), "##hs_%d", row);
        if (ImGui::Button(hId, ImVec2(cell, cell))) {
            applyPreset(hMin, hMax, glm::vec2(0.5f, ys[row]));
        }
        if (hActive) {
            ImGui::PopStyleColor();
        }
        const ImVec2 bMin = ImGui::GetItemRectMin();
        const ImVec2 bMax = ImGui::GetItemRectMax();
        const float py = bMin.y + 5.0f + (1.0f - ys[row]) * (bMax.y - bMin.y - 10.0f);
        ImGui::GetWindowDrawList()->AddLine(
            ImVec2(bMin.x + 4.0f, py),
            ImVec2(bMax.x - 4.0f, py),
            IM_COL32(235, 240, 250, 255),
            2.0f);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Stretch Horizontal (%s)", rowNames[row]);
        }
    }

    // Bottom row: 3 vertical stretch buttons + full stretch
    for (int col = 0; col < 3; ++col) {
        if (col > 0) {
            ImGui::SameLine(0.0f, gap);
        }
        const glm::vec2 vMin(xs[col], 0.0f);
        const glm::vec2 vMax(xs[col], 1.0f);
        const bool vActive =
            glm::length(widget.anchorMin - vMin) < 0.01f &&
            glm::length(widget.anchorMax - vMax) < 0.01f;
        if (vActive) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.52f, 0.85f, 1.0f));
        }
        char vId[32];
        std::snprintf(vId, sizeof(vId), "##vs_%d", col);
        if (ImGui::Button(vId, ImVec2(cell, cell))) {
            applyPreset(vMin, vMax, glm::vec2(xs[col], 0.5f));
        }
        if (vActive) {
            ImGui::PopStyleColor();
        }
        const ImVec2 bMin = ImGui::GetItemRectMin();
        const ImVec2 bMax = ImGui::GetItemRectMax();
        const float px = bMin.x + 5.0f + xs[col] * (bMax.x - bMin.x - 10.0f);
        ImGui::GetWindowDrawList()->AddLine(
            ImVec2(px, bMin.y + 4.0f),
            ImVec2(px, bMax.y - 4.0f),
            IM_COL32(235, 240, 250, 255),
            2.0f);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Stretch Vertical (%s)", colNames[col]);
        }
    }
    ImGui::SameLine(0.0f, gap + 4.0f);
    const bool fullActive =
        glm::length(widget.anchorMin - glm::vec2(0.0f, 0.0f)) < 0.01f &&
        glm::length(widget.anchorMax - glm::vec2(1.0f, 1.0f)) < 0.01f;
    if (fullActive) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.52f, 0.85f, 1.0f));
    }
    if (ImGui::Button("##full_stretch", ImVec2(cell, cell))) {
        applyPreset({0.0f, 0.0f}, {1.0f, 1.0f}, {0.5f, 0.5f});
    }
    if (fullActive) {
        ImGui::PopStyleColor();
    }
    {
        const ImVec2 bMin = ImGui::GetItemRectMin();
        const ImVec2 bMax = ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddRect(
            ImVec2(bMin.x + 4.0f, bMin.y + 4.0f),
            ImVec2(bMax.x - 4.0f, bMax.y - 4.0f),
            IM_COL32(235, 240, 250, 255),
            0.0f,
            0,
            1.8f);
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Stretch Full");
    }
    ImGui::PopID();
    return changed;
}

hyko::Camera UiEditor::BuildPreviewCamera(const hyko::Camera& gameCamera) const {
    hyko::Camera cam = gameCamera;
    int targetW = 1280;
    int targetH = 720;
    switch (m_Aspect) {
    case AspectPreset::GameCamera: {
        const float aspect = gameCamera.OrthographicSize() > 0.001f
            ? (gameCamera.HalfWidth() / gameCamera.OrthographicSize())
            : (16.0f / 9.0f);
        targetH = 720;
        targetW = std::max(320, static_cast<int>(std::round(static_cast<float>(targetH) * std::clamp(aspect, 0.4f, 3.0f))));
        break;
    }
    case AspectPreset::Ratio16x9:
        targetW = 1280;
        targetH = 720;
        break;
    case AspectPreset::Ratio16x10:
        targetW = 1280;
        targetH = 800;
        break;
    case AspectPreset::Ratio4x3:
        targetW = 1024;
        targetH = 768;
        break;
    case AspectPreset::Ratio9x16:
        targetW = 540;
        targetH = 960;
        break;
    }
    cam.SetViewport(targetW, targetH);
    return cam;
}

hyko::Aabb UiEditor::ParentBoundsFor(
    const hyko::Scene& scene,
    hyko::EntityId id,
    const hyko::Camera& view) const {
    const hyko::EntityId parentUi = NearestUiAncestor(scene, id);
    if (parentUi != hyko::kNullEntity) {
        return scene.UiEntityRect(parentUi, view);
    }
    return CameraBounds(view);
}

hyko::EntityId UiEditor::CreateWidget(hyko::Scene& scene, hyko::UiWidget kind, hyko::EntityId selected) {
    hyko::EntityId parent = hyko::kNullEntity;
    if (const hyko::Entity* sel = scene.Find(selected); sel != nullptr && sel->ui) {
        if (hyko::IsUiContainer(sel->ui->kind)) {
            parent = sel->id;
        } else {
            parent = sel->parent;
        }
    }
    const std::string name = NextUniqueName(scene, KindDefaultName(kind));
    const hyko::EntityId id = scene.CreateEntity(name, parent);
    scene.AddComponent(id, hyko::ComponentType::Ui);
    if (hyko::Entity* entity = scene.Find(id); entity != nullptr && entity->ui) {
        hyko::UiComponent& ui = *entity->ui;
        ui.kind = kind;
        switch (kind) {
        case hyko::UiWidget::Panel:
            ui.size = {8.0f, 5.0f};
            ui.color = {0.14f, 0.16f, 0.20f, 0.90f};
            ui.borderWidth = 0.06f;
            ui.borderColor = {0.40f, 0.45f, 0.55f, 0.70f};
            break;
        case hyko::UiWidget::Label:
            ui.size = {4.0f, 1.0f};
            ui.color = {1.0f, 1.0f, 1.0f, 1.0f};
            ui.text = "Label";
            ui.textSize = 0.6f;
            break;
        case hyko::UiWidget::Button:
            ui.size = {4.0f, 1.2f};
            ui.color = {0.22f, 0.38f, 0.62f, 0.96f};
            ui.borderWidth = 0.05f;
            ui.borderColor = {0.55f, 0.72f, 0.95f, 0.85f};
            ui.text = "Button";
            ui.textSize = 0.5f;
            break;
        case hyko::UiWidget::Bar:
            ui.size = {5.0f, 0.8f};
            ui.color = {0.12f, 0.14f, 0.17f, 0.92f};
            ui.fill = {0.28f, 0.76f, 0.42f, 1.0f};
            ui.borderWidth = 0.04f;
            ui.borderColor = {0.85f, 0.88f, 0.92f, 0.45f};
            ui.value = 0.75f;
            break;
        case hyko::UiWidget::Image:
            ui.size = {3.0f, 3.0f};
            ui.color = {1.0f, 1.0f, 1.0f, 1.0f};
            break;
        case hyko::UiWidget::Slider:
            ui.size = {5.0f, 0.7f};
            ui.color = {0.12f, 0.14f, 0.17f, 0.92f};
            ui.fill = {0.28f, 0.76f, 0.42f, 1.0f};
            ui.value = 0.5f;
            ui.minValue = 0.0f;
            ui.maxValue = 1.0f;
            break;
        case hyko::UiWidget::Toggle:
            ui.size = {4.0f, 0.8f};
            ui.color = {0.16f, 0.18f, 0.22f, 0.96f};
            ui.fill = {0.35f, 0.75f, 0.40f, 1.0f};
            ui.text = "Toggle";
            ui.textAlign = hyko::TextAlign::Left;
            break;
        case hyko::UiWidget::TextInput:
            ui.size = {5.0f, 1.0f};
            ui.color = {0.10f, 0.11f, 0.14f, 0.96f};
            ui.textAlign = hyko::TextAlign::Left;
            ui.placeholder = "Type here";
            ui.maxChars = 128;
            break;
        case hyko::UiWidget::ScrollView:
            ui.size = {6.0f, 4.0f};
            ui.color = {0.12f, 0.13f, 0.16f, 0.92f};
            ui.contentSize = {6.0f, 8.0f};
            ui.fill = {0.55f, 0.62f, 0.75f, 0.9f};
            break;
        case hyko::UiWidget::HorizontalLayout:
        case hyko::UiWidget::VerticalLayout:
        case hyko::UiWidget::GridLayout:
            ui.size = {8.0f, 4.0f};
            ui.color = {0.14f, 0.16f, 0.20f, 0.55f};
            ui.spacing = 0.2f;
            ui.padding = {0.2f, 0.2f};
            ui.columns = 3;
            break;
        }
    }
    return id;
}

hyko::EntityId UiEditor::DuplicateWidget(hyko::Scene& scene, hyko::EntityId id) {
    const hyko::Entity* source = scene.Find(id);
    if (source == nullptr || !source->ui) {
        return hyko::kNullEntity;
    }
    const hyko::UiComponent uiCopy = *source->ui;
    const hyko::EntityId parent = source->parent;
    const std::string name = NextUniqueName(scene, source->name.c_str());
    const hyko::EntityId copyId = scene.CreateEntity(name, parent);
    scene.AddComponent(copyId, hyko::ComponentType::Ui);
    if (hyko::Entity* created = scene.Find(copyId); created != nullptr && created->ui) {
        *created->ui = uiCopy;
        created->ui->offset += glm::vec2(0.5f, -0.5f);
    }
    return copyId;
}

void UiEditor::RenderCanvas(Context& ctx, const hyko::Camera& view) {
    int fbW = 1280;
    int fbH = 720;
    switch (m_Aspect) {
    case AspectPreset::GameCamera: {
        const float aspect = view.OrthographicSize() > 0.001f ? (view.HalfWidth() / view.OrthographicSize()) : (16.0f / 9.0f);
        fbH = 720;
        fbW = std::max(320, static_cast<int>(std::round(static_cast<float>(fbH) * std::clamp(aspect, 0.4f, 3.0f))));
        break;
    }
    case AspectPreset::Ratio16x9:
        fbW = 1280;
        fbH = 720;
        break;
    case AspectPreset::Ratio16x10:
        fbW = 1280;
        fbH = 800;
        break;
    case AspectPreset::Ratio4x3:
        fbW = 1024;
        fbH = 768;
        break;
    case AspectPreset::Ratio9x16:
        fbW = 540;
        fbH = 960;
        break;
    }
    if (m_Framebuffer.Width() != fbW || m_Framebuffer.Height() != fbH) {
        m_Framebuffer.Resize(fbW, fbH);
    }

    m_Framebuffer.Bind();
    if (m_ShowSceneBackdrop) {
        glClearColor(ctx.clearColor.r, ctx.clearColor.g, ctx.clearColor.b, 1.0f);
    } else {
        glClearColor(0.10f, 0.11f, 0.13f, 1.0f);
    }
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    const float shaderTime = static_cast<float>(hyko::Window::GetTime());
    if (m_ShowSceneBackdrop) {
        ctx.renderer3D.Begin(view, shaderTime);
        ctx.scene.RenderMeshes(ctx.renderer3D, ctx.resources);
        ctx.renderer3D.End();
    }
    if (m_ShowSceneBackdrop) {
        ctx.renderer.Begin(view, false, shaderTime);
        ctx.scene.Render(ctx.renderer, ctx.resources, ctx.hiddenLayers, ctx.font);
        ctx.renderer.End();
    }
    if (ctx.font != nullptr) {
        const hyko::Camera uiView = hyko::MakeUiCamera(view);
        ctx.renderer.Begin(uiView, false, shaderTime);
        ctx.scene.RenderUi(ctx.renderer, *ctx.font, uiView, &ctx.resources);
        ctx.renderer.End();
    }
    m_Framebuffer.Unbind();
}

void UiEditor::DrawToolbar(Context& ctx) {
    if (ctx.playing) {
        ImGui::BeginDisabled();
    }

    ImGui::TextDisabled("Add:");
    ImGui::SameLine();
    if (ImGui::SmallButton("+ Panel")) {
        ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::Panel, ctx.selected);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("+ Label")) {
        ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::Label, ctx.selected);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("+ Button")) {
        ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::Button, ctx.selected);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("+ Bar")) {
        ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::Bar, ctx.selected);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("+ Image")) {
        ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::Image, ctx.selected);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("+ Slider")) {
        ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::Slider, ctx.selected);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("+ Toggle")) {
        ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::Toggle, ctx.selected);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("+ Field")) {
        ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::TextInput, ctx.selected);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("+ Scroll")) {
        ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::ScrollView, ctx.selected);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("+ Row")) {
        ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::HorizontalLayout, ctx.selected);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("+ Column")) {
        ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::VerticalLayout, ctx.selected);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("+ Grid")) {
        ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::GridLayout, ctx.selected);
    }

    if (ctx.playing) {
        ImGui::EndDisabled();
    }

    ImGui::SameLine(0.0f, 16.0f);
    ImGui::TextDisabled("Aspect:");
    ImGui::SameLine();
    const char* aspects[] = {"Game Camera", "16:9", "16:10", "4:3", "9:16"};
    int aspectIndex = static_cast<int>(m_Aspect);
    ImGui::SetNextItemWidth(110.0f);
    if (ImGui::Combo("##aspect", &aspectIndex, aspects, 5)) {
        m_Aspect = static_cast<AspectPreset>(aspectIndex);
    }

    ImGui::SameLine(0.0f, 12.0f);
    ImGui::Checkbox("Scene", &m_ShowSceneBackdrop);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Show live game scene behind the UI");
    }
    ImGui::SameLine();
    ImGui::Checkbox("Grid", &m_ShowGrid);
    ImGui::SameLine();
    ImGui::Checkbox("Snap", &m_SnapToGrid);
    if (m_SnapToGrid) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(52.0f);
        ImGui::DragFloat("##grid-step", &m_GridStep, 0.05f, 0.05f, 5.0f, "%.2f");
    }
    ImGui::SameLine();
    ImGui::Checkbox("Guides", &m_SmartGuides);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Smart alignment snapping to parent & sibling widgets");
    }

    ImGui::SameLine(0.0f, 12.0f);
    if (ctx.onBrowseFont) {
        if (ImGui::SmallButton("Font...")) {
            ctx.onBrowseFont();
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Change UI font (current: %s)", ctx.fontName.empty() ? "default" : ctx.fontName.c_str());
        }
        ImGui::SameLine(0.0f, 8.0f);
    }
    if (ImGui::SmallButton("Fit")) {
        m_Zoom = 1.0f;
        m_Pan = {0.0f, 0.0f};
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%.0f%%", m_Zoom * 100.0f);
}

void UiEditor::DrawHierarchyNode(Context& ctx, hyko::EntityId id) {
    hyko::Entity* entity = ctx.scene.Find(id);
    if (entity == nullptr || !entity->ui) {
        return;
    }

    ImGui::PushID(static_cast<int>(id));

    // Visibility toggle button
    const bool visible = entity->ui->visible;
    if (!visible) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.5f, 0.5f, 0.5f, 0.7f));
    }
    if (ImGui::SmallButton(visible ? "O" : "-")) {
        if (!ctx.playing) {
            entity->ui->visible = !entity->ui->visible;
        }
    }
    if (!visible) {
        ImGui::PopStyleColor();
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(visible ? "Hide widget" : "Show widget");
    }
    ImGui::SameLine(0.0f, 4.0f);

    const bool hasChildren = HasUiDescendant(ctx.scene, id);
    ImGuiTreeNodeFlags flags =
        ImGuiTreeNodeFlags_OpenOnArrow |
        ImGuiTreeNodeFlags_SpanAvailWidth |
        ImGuiTreeNodeFlags_DefaultOpen;
    if (!hasChildren) {
        flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    }
    if (ctx.selected == id) {
        flags |= ImGuiTreeNodeFlags_Selected;
    }

    const std::string label = std::string(KindBadge(entity->ui->kind)) + " " + entity->name;
    const bool opened = ImGui::TreeNodeEx("##node", flags, "%s", label.c_str());

    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
        ctx.selected = id;
    }

    if (!ctx.playing && ImGui::BeginDragDropSource()) {
        ImGui::SetDragDropPayload(kUiHierarchyPayload, &id, sizeof(id));
        ImGui::TextUnformatted(label.c_str());
        ImGui::EndDragDropSource();
    }
    if (!ctx.playing && ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kUiHierarchyPayload)) {
            if (payload->DataSize == sizeof(hyko::EntityId)) {
                const hyko::EntityId dragged = *static_cast<const hyko::EntityId*>(payload->Data);
                if (dragged != id) {
                    ctx.scene.Reparent(dragged, id);
                }
            }
        }
        ImGui::EndDragDropTarget();
    }

    if (!ctx.playing && ImGui::BeginPopupContextItem()) {
        ctx.selected = id;
        if (ImGui::BeginMenu("Add Child")) {
            if (ImGui::MenuItem("Panel")) {
                ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::Panel, id);
                ctx.scene.Reparent(ctx.selected, id);
            }
            if (ImGui::MenuItem("Label")) {
                ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::Label, id);
                ctx.scene.Reparent(ctx.selected, id);
            }
            if (ImGui::MenuItem("Button")) {
                ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::Button, id);
                ctx.scene.Reparent(ctx.selected, id);
            }
            if (ImGui::MenuItem("Bar")) {
                ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::Bar, id);
                ctx.scene.Reparent(ctx.selected, id);
            }
            if (ImGui::MenuItem("Image")) {
                ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::Image, id);
                ctx.scene.Reparent(ctx.selected, id);
            }
            if (ImGui::MenuItem("Slider")) {
                ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::Slider, id);
                ctx.scene.Reparent(ctx.selected, id);
            }
            if (ImGui::MenuItem("Toggle")) {
                ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::Toggle, id);
                ctx.scene.Reparent(ctx.selected, id);
            }
            if (ImGui::MenuItem("Text Input")) {
                ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::TextInput, id);
                ctx.scene.Reparent(ctx.selected, id);
            }
            if (ImGui::MenuItem("Scroll View")) {
                ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::ScrollView, id);
                ctx.scene.Reparent(ctx.selected, id);
            }
            if (ImGui::MenuItem("Horizontal Layout")) {
                ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::HorizontalLayout, id);
                ctx.scene.Reparent(ctx.selected, id);
            }
            if (ImGui::MenuItem("Vertical Layout")) {
                ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::VerticalLayout, id);
                ctx.scene.Reparent(ctx.selected, id);
            }
            if (ImGui::MenuItem("Grid Layout")) {
                ctx.selected = CreateWidget(ctx.scene, hyko::UiWidget::GridLayout, id);
                ctx.scene.Reparent(ctx.selected, id);
            }
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Duplicate", "Ctrl+D")) {
            ctx.selected = DuplicateWidget(ctx.scene, id);
        }
        if (ImGui::MenuItem("Bring Forward")) {
            entity->ui->zOrder += 1;
        }
        if (ImGui::MenuItem("Send Backward")) {
            entity->ui->zOrder -= 1;
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Delete", "Del")) {
            ctx.scene.DestroyEntity(id);
            if (ctx.selected == id) {
                ctx.selected = hyko::kNullEntity;
            }
        }
        ImGui::EndPopup();
    }

    if (hasChildren && opened) {
        std::vector<hyko::EntityId> children;
        for (const hyko::Entity& child : ctx.scene.Entities()) {
            if (child.ui && NearestUiAncestor(ctx.scene, child.id) == id) {
                children.push_back(child.id);
            }
        }
        for (const hyko::EntityId childId : children) {
            DrawHierarchyNode(ctx, childId);
        }
        ImGui::TreePop();
    }

    ImGui::PopID();
}

void UiEditor::DrawHierarchyPane(Context& ctx) {
    ImGui::BeginChild("##ui-hierarchy", ImVec2(205.0f, 0.0f), ImGuiChildFlags_Borders);
    ImGui::TextDisabled("UI Hierarchy");
    ImGui::Separator();

    std::vector<hyko::EntityId> roots;
    for (const hyko::Entity& entity : ctx.scene.Entities()) {
        if (entity.ui && NearestUiAncestor(ctx.scene, entity.id) == hyko::kNullEntity) {
            roots.push_back(entity.id);
        }
    }

    if (roots.empty()) {
        ImGui::TextWrapped("No UI widgets yet. Use the toolbar above to add a Panel, Button, Label, Bar, or Image.");
    } else {
        for (const hyko::EntityId id : roots) {
            DrawHierarchyNode(ctx, id);
        }
    }

    // Drop target on empty area to unparent to root
    ImGui::Dummy(ImVec2(ImGui::GetContentRegionAvail().x, std::max(32.0f, ImGui::GetContentRegionAvail().y)));
    if (!ctx.playing && ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kUiHierarchyPayload)) {
            if (payload->DataSize == sizeof(hyko::EntityId)) {
                const hyko::EntityId dragged = *static_cast<const hyko::EntityId*>(payload->Data);
                ctx.scene.Reparent(dragged, hyko::kNullEntity);
            }
        }
        ImGui::EndDragDropTarget();
    }

    ImGui::EndChild();
}

void UiEditor::DrawCanvasPane(Context& ctx, const hyko::Camera& view) {
    const float inspectorWidth = 275.0f;
    const float canvasWidth = std::max(240.0f, ImGui::GetContentRegionAvail().x - inspectorWidth - ImGui::GetStyle().ItemSpacing.x);
    ImGui::BeginChild(
        "##ui-canvas",
        ImVec2(canvasWidth, 0.0f),
        ImGuiChildFlags_Borders,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    m_CanvasFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

    const ImVec2 regionMin = ImGui::GetCursorScreenPos();
    const ImVec2 regionAvail = ImGui::GetContentRegionAvail();
    const ImVec2 regionMax(regionMin.x + regionAvail.x, regionMin.y + regionAvail.y);

    // Reserve interactive area
    ImGui::InvisibleButton("##canvas-surface", ImVec2(std::max(regionAvail.x, 1.0f), std::max(regionAvail.y, 1.0f)),
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle | ImGuiButtonFlags_MouseButtonRight);
    const bool hovered = ImGui::IsItemHovered();

    // Zoom with scroll wheel & pan with middle/right drag
    if (hovered) {
        const float wheel = ImGui::GetIO().MouseWheel;
        if (std::abs(wheel) > 0.001f) {
            m_Zoom = std::clamp(m_Zoom * (wheel > 0.0f ? 1.12f : (1.0f / 1.12f)), 0.25f, 4.0f);
        }
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            m_Panning = true;
        }
    }
    if (m_Panning) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Middle) || ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
            const ImVec2 delta = ImGui::GetIO().MouseDelta;
            m_Pan.x += delta.x;
            m_Pan.y += delta.y;
        } else {
            m_Panning = false;
        }
    }

    // Fit framebuffer preview inside canvas region with padding
    const float fbW = static_cast<float>(std::max(m_Framebuffer.Width(), 1));
    const float fbH = static_cast<float>(std::max(m_Framebuffer.Height(), 1));
    const float fbAspect = fbW / fbH;
    const float pad = 20.0f;
    const float availW = std::max(regionAvail.x - pad * 2.0f, 32.0f);
    const float availH = std::max(regionAvail.y - pad * 2.0f, 32.0f);
    float baseW = availW;
    float baseH = baseW / fbAspect;
    if (baseH > availH) {
        baseH = availH;
        baseW = baseH * fbAspect;
    }
    const float drawW = baseW * m_Zoom;
    const float drawH = baseH * m_Zoom;
    const ImVec2 regionCenter((regionMin.x + regionMax.x) * 0.5f + m_Pan.x, (regionMin.y + regionMax.y) * 0.5f + m_Pan.y);
    const ImVec2 imgMin(regionCenter.x - drawW * 0.5f, regionCenter.y - drawH * 0.5f);
    const ImVec2 imgMax(regionCenter.x + drawW * 0.5f, regionCenter.y + drawH * 0.5f);

    const hyko::Aabb viewBounds = CameraBounds(view);
    const glm::vec2 viewSize = viewBounds.max - viewBounds.min;

    auto worldToScreen = [&](const glm::vec2& w) -> ImVec2 {
        const float nx = (w.x - viewBounds.min.x) / viewSize.x;
        const float ny = (w.y - viewBounds.min.y) / viewSize.y;
        return ImVec2(imgMin.x + nx * drawW, imgMax.y - ny * drawH);
    };
    auto screenToWorld = [&](const ImVec2& s) -> glm::vec2 {
        const float nx = (s.x - imgMin.x) / drawW;
        const float ny = (imgMax.y - s.y) / drawH;
        return glm::vec2(viewBounds.min.x + nx * viewSize.x, viewBounds.min.y + ny * viewSize.y);
    };

    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(regionMin, regionMax, true);

    // Outer workspace background
    draw->AddRectFilled(regionMin, regionMax, IM_COL32(22, 24, 28, 255));

    // Framebuffer preview image
    if (m_Framebuffer.ColorTexture() != 0) {
        draw->AddImage(
            static_cast<ImTextureID>(m_Framebuffer.ColorTexture()),
            imgMin,
            imgMax,
            ImVec2(0.0f, 1.0f),
            ImVec2(1.0f, 0.0f));
    }

    // Subtle grid overlay inside screen frame
    if (m_ShowGrid) {
        const float step = std::max(m_GridStep >= 0.5f ? m_GridStep : 1.0f, 0.25f);
        const ImU32 gridCol = IM_COL32(255, 255, 255, 18);
        const ImU32 axisCol = IM_COL32(255, 255, 255, 38);
        const float startX = std::ceil(viewBounds.min.x / step) * step;
        for (float x = startX; x <= viewBounds.max.x; x += step) {
            const ImVec2 p0 = worldToScreen({x, viewBounds.min.y});
            const ImVec2 p1 = worldToScreen({x, viewBounds.max.y});
            draw->AddLine(p0, p1, std::abs(x) < 0.001f ? axisCol : gridCol, 1.0f);
        }
        const float startY = std::ceil(viewBounds.min.y / step) * step;
        for (float y = startY; y <= viewBounds.max.y; y += step) {
            const ImVec2 p0 = worldToScreen({viewBounds.min.x, y});
            const ImVec2 p1 = worldToScreen({viewBounds.max.x, y});
            draw->AddLine(p0, p1, std::abs(y) < 0.001f ? axisCol : gridCol, 1.0f);
        }
    }

    // Screen frame border
    draw->AddRect(imgMin, imgMax, IM_COL32(130, 145, 175, 170), 0.0f, 0, 1.5f);

    const ImVec2 mouseScreen = ImGui::GetIO().MousePos;
    const glm::vec2 mouseWorld = screenToWorld(mouseScreen);
    const std::vector<hyko::EntityId> ordered = ctx.scene.SortedUiEntities();

    // Determine hovered entity (topmost visible UI entity)
    hyko::EntityId hoveredId = hyko::kNullEntity;
    if (hovered && m_DragMode == DragMode::None) {
        for (auto it = ordered.rbegin(); it != ordered.rend(); ++it) {
            const hyko::Aabb rect = ctx.scene.UiEntityRect(*it, view);
            if (mouseWorld.x >= rect.min.x && mouseWorld.x <= rect.max.x &&
                mouseWorld.y >= rect.min.y && mouseWorld.y <= rect.max.y) {
                hoveredId = *it;
                break;
            }
        }
    }

    // Selected widget geometry & 8 handles
    const hyko::Entity* selEntity = ctx.scene.Find(ctx.selected);
    const bool hasSelectedUi = selEntity != nullptr && selEntity->ui.has_value();

    struct HandleSpec {
        DragMode mode;
        ImVec2 pos;
        ImGuiMouseCursor cursor;
    };
    HandleSpec handles[8]{};
    hyko::Aabb selRect{};
    hyko::Aabb selParentRect{};
    if (hasSelectedUi) {
        selRect = ctx.scene.UiEntityRect(ctx.selected, view);
        selParentRect = ParentBoundsFor(ctx.scene, ctx.selected, view);
        const ImVec2 sTL = worldToScreen({selRect.min.x, selRect.max.y});
        const ImVec2 sBR = worldToScreen({selRect.max.x, selRect.min.y});
        const ImVec2 sTR(sBR.x, sTL.y);
        const ImVec2 sBL(sTL.x, sBR.y);
        const float midX = (sTL.x + sBR.x) * 0.5f;
        const float midY = (sTL.y + sBR.y) * 0.5f;
        handles[0] = {DragMode::ResizeTL, sTL, ImGuiMouseCursor_ResizeNWSE};
        handles[1] = {DragMode::ResizeT, ImVec2(midX, sTL.y), ImGuiMouseCursor_ResizeNS};
        handles[2] = {DragMode::ResizeTR, sTR, ImGuiMouseCursor_ResizeNESW};
        handles[3] = {DragMode::ResizeR, ImVec2(sBR.x, midY), ImGuiMouseCursor_ResizeEW};
        handles[4] = {DragMode::ResizeBR, sBR, ImGuiMouseCursor_ResizeNWSE};
        handles[5] = {DragMode::ResizeB, ImVec2(midX, sBR.y), ImGuiMouseCursor_ResizeNS};
        handles[6] = {DragMode::ResizeBL, sBL, ImGuiMouseCursor_ResizeNESW};
        handles[7] = {DragMode::ResizeL, ImVec2(sTL.x, midY), ImGuiMouseCursor_ResizeEW};
    }

    // Check hovered handle
    int hoveredHandle = -1;
    if (hasSelectedUi && hovered && !ctx.playing && m_DragMode == DragMode::None) {
        constexpr float kHitRadius = 7.0f;
        for (int i = 0; i < 8; ++i) {
            if (std::abs(mouseScreen.x - handles[i].pos.x) <= kHitRadius &&
                std::abs(mouseScreen.y - handles[i].pos.y) <= kHitRadius) {
                hoveredHandle = i;
                ImGui::SetMouseCursor(handles[i].cursor);
                break;
            }
        }
    }

    // Begin drag / click select
    if (hovered && !ctx.playing && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        m_ActiveGuides.clear();
        if (hoveredHandle >= 0 && hasSelectedUi) {
            m_DragMode = handles[hoveredHandle].mode;
            m_DragEntity = ctx.selected;
            m_DragStartWorld = mouseWorld;
            m_DragStartRect = selRect;
            m_DragParentRect = selParentRect;
        } else if (hoveredId != hyko::kNullEntity) {
            ctx.selected = hoveredId;
            m_DragMode = DragMode::Move;
            m_DragEntity = hoveredId;
            m_DragStartWorld = mouseWorld;
            m_DragStartRect = ctx.scene.UiEntityRect(hoveredId, view);
            m_DragParentRect = ParentBoundsFor(ctx.scene, hoveredId, view);
        } else {
            ctx.selected = hyko::kNullEntity;
        }
    }

    // Apply active drag
    if (m_DragMode != DragMode::None) {
        hyko::Entity* dragged = ctx.scene.Find(m_DragEntity);
        if (ctx.playing || dragged == nullptr || !dragged->ui || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            m_DragMode = DragMode::None;
            m_DragEntity = hyko::kNullEntity;
            m_ActiveGuides.clear();
        } else {
            m_ActiveGuides.clear();
            glm::vec2 delta = mouseWorld - m_DragStartWorld;
            const float pxToWorldX = viewSize.x / std::max(drawW, 1.0f);
            const float pxToWorldY = viewSize.y / std::max(drawH, 1.0f);
            const float snapThreshX = 6.0f * pxToWorldX;
            const float snapThreshY = 6.0f * pxToWorldY;

            // Gather snap targets (parent edges/center + sibling UI widgets' edges/centers)
            std::vector<float> snapXs;
            std::vector<float> snapYs;
            if (m_SmartGuides) {
                snapXs.push_back(m_DragParentRect.min.x);
                snapXs.push_back((m_DragParentRect.min.x + m_DragParentRect.max.x) * 0.5f);
                snapXs.push_back(m_DragParentRect.max.x);
                snapYs.push_back(m_DragParentRect.min.y);
                snapYs.push_back((m_DragParentRect.min.y + m_DragParentRect.max.y) * 0.5f);
                snapYs.push_back(m_DragParentRect.max.y);
                for (const hyko::EntityId otherId : ordered) {
                    if (otherId == m_DragEntity) {
                        continue;
                    }
                    const hyko::Aabb r = ctx.scene.UiEntityRect(otherId, view);
                    snapXs.push_back(r.min.x);
                    snapXs.push_back((r.min.x + r.max.x) * 0.5f);
                    snapXs.push_back(r.max.x);
                    snapYs.push_back(r.min.y);
                    snapYs.push_back((r.min.y + r.max.y) * 0.5f);
                    snapYs.push_back(r.max.y);
                }
            }

            if (m_DragMode == DragMode::Move) {
                if (ImGui::GetIO().KeyShift) {
                    if (std::abs(delta.x) >= std::abs(delta.y)) {
                        delta.y = 0.0f;
                    } else {
                        delta.x = 0.0f;
                    }
                }
                hyko::Aabb next = m_DragStartRect;
                next.min += delta;
                next.max += delta;

                if (m_SnapToGrid) {
                    const float sx = SnapValue(next.min.x, m_GridStep) - next.min.x;
                    const float sy = SnapValue(next.min.y, m_GridStep) - next.min.y;
                    next.min += glm::vec2(sx, sy);
                    next.max += glm::vec2(sx, sy);
                } else if (m_SmartGuides) {
                    // Snap left, center, or right X
                    const float candX[3] = {next.min.x, (next.min.x + next.max.x) * 0.5f, next.max.x};
                    float bestDx = snapThreshX + 1.0f;
                    float guideX = 0.0f;
                    for (float c : candX) {
                        for (float t : snapXs) {
                            const float diff = t - c;
                            if (std::abs(diff) < std::abs(bestDx) && std::abs(diff) <= snapThreshX) {
                                bestDx = diff;
                                guideX = t;
                            }
                        }
                    }
                    if (std::abs(bestDx) <= snapThreshX) {
                        next.min.x += bestDx;
                        next.max.x += bestDx;
                        m_ActiveGuides.push_back({true, guideX});
                    }
                    // Snap bottom, center, or top Y
                    const float candY[3] = {next.min.y, (next.min.y + next.max.y) * 0.5f, next.max.y};
                    float bestDy = snapThreshY + 1.0f;
                    float guideY = 0.0f;
                    for (float c : candY) {
                        for (float t : snapYs) {
                            const float diff = t - c;
                            if (std::abs(diff) < std::abs(bestDy) && std::abs(diff) <= snapThreshY) {
                                bestDy = diff;
                                guideY = t;
                            }
                        }
                    }
                    if (std::abs(bestDy) <= snapThreshY) {
                        next.min.y += bestDy;
                        next.max.y += bestDy;
                        m_ActiveGuides.push_back({false, guideY});
                    }
                }
                ApplyRectToWidget(*dragged->ui, m_DragParentRect, next);
            } else {
                // 8-handle resize
                hyko::Aabb next = m_DragStartRect;
                const bool moveL = m_DragMode == DragMode::ResizeL || m_DragMode == DragMode::ResizeTL || m_DragMode == DragMode::ResizeBL;
                const bool moveR = m_DragMode == DragMode::ResizeR || m_DragMode == DragMode::ResizeTR || m_DragMode == DragMode::ResizeBR;
                const bool moveT = m_DragMode == DragMode::ResizeT || m_DragMode == DragMode::ResizeTL || m_DragMode == DragMode::ResizeTR;
                const bool moveB = m_DragMode == DragMode::ResizeB || m_DragMode == DragMode::ResizeBL || m_DragMode == DragMode::ResizeBR;
                constexpr float kMinDim = 0.1f;

                auto snapEdge = [&](float val, const std::vector<float>& targets, float thresh, bool vertical) {
                    if (m_SnapToGrid) {
                        return SnapValue(val, m_GridStep);
                    }
                    if (m_SmartGuides) {
                        float best = thresh + 1.0f;
                        float snapped = val;
                        for (float t : targets) {
                            const float d = std::abs(t - val);
                            if (d < best && d <= thresh) {
                                best = d;
                                snapped = t;
                            }
                        }
                        if (best <= thresh) {
                            m_ActiveGuides.push_back({vertical, snapped});
                            return snapped;
                        }
                    }
                    return val;
                };

                if (moveL) {
                    next.min.x = std::min(snapEdge(m_DragStartRect.min.x + delta.x, snapXs, snapThreshX, true), next.max.x - kMinDim);
                }
                if (moveR) {
                    next.max.x = std::max(snapEdge(m_DragStartRect.max.x + delta.x, snapXs, snapThreshX, true), next.min.x + kMinDim);
                }
                if (moveB) {
                    next.min.y = std::min(snapEdge(m_DragStartRect.min.y + delta.y, snapYs, snapThreshY, false), next.max.y - kMinDim);
                }
                if (moveT) {
                    next.max.y = std::max(snapEdge(m_DragStartRect.max.y + delta.y, snapYs, snapThreshY, false), next.min.y + kMinDim);
                }
                ApplyRectToWidget(*dragged->ui, m_DragParentRect, next);
            }
        }
    }

    // Draw hover outline
    if (hoveredId != hyko::kNullEntity && hoveredId != ctx.selected) {
        const hyko::Aabb hr = ctx.scene.UiEntityRect(hoveredId, view);
        draw->AddRect(
            worldToScreen({hr.min.x, hr.max.y}),
            worldToScreen({hr.max.x, hr.min.y}),
            IM_COL32(110, 210, 255, 175),
            0.0f,
            0,
            1.5f);
    }

    // Draw smart guide lines
    for (const SnapGuide& guide : m_ActiveGuides) {
        if (guide.vertical) {
            const ImVec2 p0 = worldToScreen({guide.worldPos, viewBounds.min.y});
            const ImVec2 p1 = worldToScreen({guide.worldPos, viewBounds.max.y});
            draw->AddLine(p0, p1, IM_COL32(255, 70, 200, 230), 1.5f);
        } else {
            const ImVec2 p0 = worldToScreen({viewBounds.min.x, guide.worldPos});
            const ImVec2 p1 = worldToScreen({viewBounds.max.x, guide.worldPos});
            draw->AddLine(p0, p1, IM_COL32(255, 70, 200, 230), 1.5f);
        }
    }

    // Re-fetch selected rect after potential drag edit and draw selection overlay
    if (const hyko::Entity* curSel = ctx.scene.Find(ctx.selected); curSel != nullptr && curSel->ui) {
        const hyko::Aabb rect = ctx.scene.UiEntityRect(ctx.selected, view);
        const hyko::Aabb parentRect = ParentBoundsFor(ctx.scene, ctx.selected, view);
        const glm::vec2 parentSize = parentRect.max - parentRect.min;

        // Parent bounds outline if nested under a UI parent
        if (NearestUiAncestor(ctx.scene, ctx.selected) != hyko::kNullEntity) {
            draw->AddRect(
                worldToScreen({parentRect.min.x, parentRect.max.y}),
                worldToScreen({parentRect.max.x, parentRect.min.y}),
                IM_COL32(255, 200, 90, 110),
                0.0f,
                0,
                1.0f);
        }

        // Anchor markers on parent rect
        const glm::vec2 aMinW = parentRect.min + curSel->ui->anchorMin * parentSize;
        const glm::vec2 aMaxW = parentRect.min + curSel->ui->anchorMax * parentSize;
        const ImVec2 aMinS = worldToScreen(aMinW);
        const ImVec2 aMaxS = worldToScreen(aMaxW);
        const ImU32 anchorCol = IM_COL32(95, 235, 145, 230);
        if (glm::length(curSel->ui->anchorMax - curSel->ui->anchorMin) > 0.001f) {
            draw->AddRect(
                ImVec2(std::min(aMinS.x, aMaxS.x), std::min(aMinS.y, aMaxS.y)),
                ImVec2(std::max(aMinS.x, aMaxS.x), std::max(aMinS.y, aMaxS.y)),
                IM_COL32(95, 235, 145, 130),
                0.0f,
                0,
                1.2f);
        }
        auto drawDiamond = [&](ImVec2 p, float r, ImU32 col) {
            draw->AddQuadFilled(
                ImVec2(p.x, p.y - r),
                ImVec2(p.x + r, p.y),
                ImVec2(p.x, p.y + r),
                ImVec2(p.x - r, p.y),
                col);
        };
        drawDiamond(aMinS, 4.5f, anchorCol);
        if (glm::length(curSel->ui->anchorMax - curSel->ui->anchorMin) > 0.001f) {
            drawDiamond(aMaxS, 4.5f, anchorCol);
        }

        // Selection box
        const ImVec2 sTL = worldToScreen({rect.min.x, rect.max.y});
        const ImVec2 sBR = worldToScreen({rect.max.x, rect.min.y});
        draw->AddRect(sTL, sBR, IM_COL32(80, 175, 255, 255), 0.0f, 0, 2.0f);

        // Pivot crosshair
        const glm::vec2 pivotWorld = rect.min + curSel->ui->pivot * (rect.max - rect.min);
        const ImVec2 pivotScreen = worldToScreen(pivotWorld);
        draw->AddCircle(pivotScreen, 4.0f, IM_COL32(255, 225, 95, 230), 12, 1.5f);

        // 8 resize handles
        const float midX = (sTL.x + sBR.x) * 0.5f;
        const float midY = (sTL.y + sBR.y) * 0.5f;
        const ImVec2 hPos[8] = {
            sTL, {midX, sTL.y}, {sBR.x, sTL.y}, {sBR.x, midY},
            sBR, {midX, sBR.y}, {sTL.x, sBR.y}, {sTL.x, midY},
        };
        for (int i = 0; i < 8; ++i) {
            const float hs = (i == hoveredHandle) ? 5.0f : 4.0f;
            const ImVec2 pMin(hPos[i].x - hs, hPos[i].y - hs);
            const ImVec2 pMax(hPos[i].x + hs, hPos[i].y + hs);
            draw->AddRectFilled(pMin, pMax, i == hoveredHandle ? IM_COL32(110, 195, 255, 255) : IM_COL32(245, 248, 255, 255));
            draw->AddRect(pMin, pMax, IM_COL32(25, 45, 75, 255), 0.0f, 0, 1.2f);
        }
    }

    draw->PopClipRect();
    ImGui::EndChild();
}

void UiEditor::DrawInspectorPane(Context& ctx, const hyko::Camera& view) {
    ImGui::BeginChild("##ui-inspector", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders);
    if (ctx.playing) {
        ImGui::BeginDisabled();
    }

    hyko::Entity* entity = ctx.scene.Find(ctx.selected);
    if (entity == nullptr || !entity->ui) {
        ImGui::TextDisabled("UI Inspector");
        ImGui::Separator();
        ImGui::TextWrapped("Select a UI widget on the canvas or in the UI Hierarchy to edit its layout and style.");
        if (ctx.playing) {
            ImGui::EndDisabled();
        }
        ImGui::EndChild();
        return;
    }

    hyko::UiComponent& widget = *entity->ui;
    const hyko::Aabb parentBounds = ParentBoundsFor(ctx.scene, entity->id, view);

    // Header: Name + Visible + Z-Order
    const ImGuiID nameId = ImGui::GetID("##ui-entity-name");
    const bool editingName = ImGui::GetActiveID() == nameId;
    if (m_NameEditId != entity->id || (!editingName && std::strcmp(m_NameBuffer, entity->name.c_str()) != 0)) {
        m_NameEditId = entity->id;
        std::snprintf(m_NameBuffer, sizeof(m_NameBuffer), "%s", entity->name.c_str());
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputText("##ui-entity-name", m_NameBuffer, sizeof(m_NameBuffer))) {
        if (m_NameBuffer[0] != '\0') {
            entity->name = m_NameBuffer;
        }
    }

    const char* kinds[] = {
        "Panel", "Label", "Button", "Bar", "Image",
        "Slider", "Toggle", "Text Input", "Scroll View",
        "Horizontal Layout", "Vertical Layout", "Grid Layout"};
    int kind = static_cast<int>(widget.kind);
    ImGui::SetNextItemWidth(150.0f);
    if (ImGui::Combo("##kind", &kind, kinds, 12)) {
        widget.kind = static_cast<hyko::UiWidget>(kind);
    }
    ImGui::SameLine();
    ImGui::Checkbox("Visible", &widget.visible);

    ImGui::SetNextItemWidth(90.0f);
    ImGui::DragInt("Z-Order", &widget.zOrder, 0.2f);

    // Anchor presets + Quick Align
    ImGui::SeparatorText("Anchor & Align");
    ImGui::Checkbox("Keep visual position", &m_KeepVisualOnAnchor);
    DrawAnchorPresets(widget, parentBounds, m_KeepVisualOnAnchor);

    ImGui::Spacing();
    const hyko::Aabb curRect = hyko::UiRectInBounds(widget, parentBounds);
    const glm::vec2 curSize = curRect.max - curRect.min;
    const glm::vec2 parentCenter = (parentBounds.min + parentBounds.max) * 0.5f;
    if (ImGui::SmallButton("|<")) {
        ApplyRectToWidget(widget, parentBounds, {{parentBounds.min.x, curRect.min.y}, {parentBounds.min.x + curSize.x, curRect.max.y}});
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Align Left");
    ImGui::SameLine(0.0f, 3.0f);
    if (ImGui::SmallButton("|")) {
        ApplyRectToWidget(widget, parentBounds, {{parentCenter.x - curSize.x * 0.5f, curRect.min.y}, {parentCenter.x + curSize.x * 0.5f, curRect.max.y}});
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Center Horizontal");
    ImGui::SameLine(0.0f, 3.0f);
    if (ImGui::SmallButton(">|")) {
        ApplyRectToWidget(widget, parentBounds, {{parentBounds.max.x - curSize.x, curRect.min.y}, {parentBounds.max.x, curRect.max.y}});
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Align Right");
    ImGui::SameLine(0.0f, 8.0f);
    if (ImGui::SmallButton("^")) {
        ApplyRectToWidget(widget, parentBounds, {{curRect.min.x, parentBounds.max.y - curSize.y}, {curRect.max.x, parentBounds.max.y}});
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Align Top");
    ImGui::SameLine(0.0f, 3.0f);
    if (ImGui::SmallButton("-")) {
        ApplyRectToWidget(widget, parentBounds, {{curRect.min.x, parentCenter.y - curSize.y * 0.5f}, {curRect.max.x, parentCenter.y + curSize.y * 0.5f}});
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Center Vertical");
    ImGui::SameLine(0.0f, 3.0f);
    if (ImGui::SmallButton("v")) {
        ApplyRectToWidget(widget, parentBounds, {{curRect.min.x, parentBounds.min.y}, {curRect.max.x, parentBounds.min.y + curSize.y}});
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Align Bottom");

    // Layout numbers
    ImGui::SeparatorText("Layout");
    ImGui::TextDisabled("Offset");
    DrawCompactVec2("offset", widget.offset, 0.05f);
    ImGui::TextDisabled("Size (delta when stretched)");
    DrawCompactVec2("size", widget.size, 0.05f);
    ImGui::TextDisabled("Pivot");
    DrawCompactVec2("pivot", widget.pivot, 0.01f, 0.0f, 1.0f);
    if (ImGui::TreeNode("Raw Anchors")) {
        ImGui::TextDisabled("Anchor Min");
        DrawCompactVec2("amin", widget.anchorMin, 0.01f, 0.0f, 1.0f);
        ImGui::TextDisabled("Anchor Max");
        DrawCompactVec2("amax", widget.anchorMax, 0.01f, 0.0f, 1.0f);
        ImGui::TreePop();
    }

    // Style
    ImGui::SeparatorText("Style");
    float color[4] = {widget.color.r, widget.color.g, widget.color.b, widget.color.a};
    if (ImGui::ColorEdit4(widget.kind == hyko::UiWidget::Label ? "Text Color" : "Color", color, ImGuiColorEditFlags_AlphaBar)) {
        widget.color = glm::vec4(color[0], color[1], color[2], color[3]);
    }
    if (hyko::IsUiFocusable(widget.kind)) {
        ImGui::Checkbox("Disabled", &widget.disabled);
        float hover[4] = {widget.hoverColor.r, widget.hoverColor.g, widget.hoverColor.b, widget.hoverColor.a};
        if (ImGui::ColorEdit4("Hover", hover, ImGuiColorEditFlags_AlphaBar)) {
            widget.hoverColor = glm::vec4(hover[0], hover[1], hover[2], hover[3]);
        }
        float focused[4] = {
            widget.focusedColor.r,
            widget.focusedColor.g,
            widget.focusedColor.b,
            widget.focusedColor.a};
        if (ImGui::ColorEdit4("Focused", focused, ImGuiColorEditFlags_AlphaBar)) {
            widget.focusedColor = glm::vec4(focused[0], focused[1], focused[2], focused[3]);
        }
        float pressed[4] = {
            widget.pressedColor.r,
            widget.pressedColor.g,
            widget.pressedColor.b,
            widget.pressedColor.a};
        if (ImGui::ColorEdit4("Pressed", pressed, ImGuiColorEditFlags_AlphaBar)) {
            widget.pressedColor = glm::vec4(pressed[0], pressed[1], pressed[2], pressed[3]);
        }
        float disabledColor[4] = {
            widget.disabledColor.r,
            widget.disabledColor.g,
            widget.disabledColor.b,
            widget.disabledColor.a};
        if (ImGui::ColorEdit4("Disabled Col", disabledColor, ImGuiColorEditFlags_AlphaBar)) {
            widget.disabledColor = glm::vec4(disabledColor[0], disabledColor[1], disabledColor[2], disabledColor[3]);
        }
    }
    if (widget.kind != hyko::UiWidget::Label) {
        ImGui::SetNextItemWidth(100.0f);
        if (ImGui::DragFloat("Border", &widget.borderWidth, 0.01f, 0.0f, 2.0f, "%.2f")) {
            widget.borderWidth = std::max(widget.borderWidth, 0.0f);
        }
        if (widget.borderWidth > 0.0f) {
            float border[4] = {widget.borderColor.r, widget.borderColor.g, widget.borderColor.b, widget.borderColor.a};
            if (ImGui::ColorEdit4("Border Col", border, ImGuiColorEditFlags_AlphaBar)) {
                widget.borderColor = glm::vec4(border[0], border[1], border[2], border[3]);
            }
        }
    }

    if (hyko::IsUiLayout(widget.kind)) {
        ImGui::SeparatorText("Layout");
        ImGui::TextDisabled("Direct children use Size and ignore anchors.");
        ImGui::DragFloat("Spacing", &widget.spacing, 0.01f, 0.0f, 20.0f, "%.2f");
        widget.spacing = std::max(widget.spacing, 0.0f);
        ImGui::DragFloat2("Padding", &widget.padding.x, 0.01f, 0.0f, 20.0f, "%.2f");
        widget.padding = glm::max(widget.padding, glm::vec2(0.0f));
        if (widget.kind == hyko::UiWidget::GridLayout) {
            ImGui::DragInt("Columns", &widget.columns, 0.1f, 1, 32);
            widget.columns = std::max(widget.columns, 1);
        }
    }
    if (widget.kind == hyko::UiWidget::ScrollView) {
        ImGui::SeparatorText("Scroll");
        ImGui::DragFloat2("Content", &widget.contentSize.x, 0.05f, 0.0f, 1000.0f, "%.2f");
        widget.contentSize = glm::max(widget.contentSize, glm::vec2(0.0f));
        ImGui::DragFloat2("Scroll", &widget.scroll.x, 0.05f, 0.0f, 1000.0f, "%.2f");
        widget.scroll = glm::max(widget.scroll, glm::vec2(0.0f));
    }
    if (widget.kind == hyko::UiWidget::Toggle) {
        ImGui::Checkbox("Checked", &widget.checked);
    }

    // Sprite picker for Image / Panel / Button
    if (widget.kind == hyko::UiWidget::Image || widget.kind == hyko::UiWidget::Panel || widget.kind == hyko::UiWidget::Button) {
        ImGui::TextDisabled("Sprite: %s", widget.spritePath.empty() ? "(none)" : widget.spritePath.c_str());
        if (ctx.onPickSprite && ImGui::SmallButton("Pick Sprite...")) {
            ctx.onPickSprite(entity->id);
        }
        if (!widget.spritePath.empty()) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Clear")) {
                widget.spritePath.clear();
                widget.asset = {};
                widget.frame = 0;
            }
            if (const hyko::SpriteAsset* sprite = ctx.resources.Get(widget.asset)) {
                const int maxFrame = std::max(sprite->FrameCount() - 1, 0);
                if (maxFrame > 0) {
                    ImGui::SetNextItemWidth(90.0f);
                    ImGui::SliderInt("Frame", &widget.frame, 0, maxFrame);
                }
            }
            ImGui::Checkbox("9-Slice", &widget.nineSlice);
            if (widget.nineSlice) {
                ImGui::DragFloat4("Slice L R B T", &widget.slice.x, 0.1f, 0.0f, 4096.0f, "%.0f");
                widget.slice = glm::max(widget.slice, glm::vec4(0.0f));
            }
        }
    }

    // Bar
    if (widget.kind == hyko::UiWidget::Bar || widget.kind == hyko::UiWidget::Slider || widget.kind == hyko::UiWidget::Toggle) {
        ImGui::SeparatorText(widget.kind == hyko::UiWidget::Slider ? "Slider" : widget.kind == hyko::UiWidget::Toggle ? "Toggle" : "Bar");
        float fill[4] = {widget.fill.r, widget.fill.g, widget.fill.b, widget.fill.a};
        if (ImGui::ColorEdit4("Fill", fill, ImGuiColorEditFlags_AlphaBar)) {
            widget.fill = glm::vec4(fill[0], fill[1], fill[2], fill[3]);
        }
        if (widget.kind == hyko::UiWidget::Slider) {
            ImGui::DragFloat("Min", &widget.minValue, 0.01f, -100000.0f, 100000.0f, "%.2f");
            ImGui::DragFloat("Max", &widget.maxValue, 0.01f, -100000.0f, 100000.0f, "%.2f");
            const float lo = std::min(widget.minValue, widget.maxValue);
            const float hi = std::max(widget.minValue, widget.maxValue);
            widget.value = std::clamp(widget.value, lo, hi);
            ImGui::SliderFloat("Value", &widget.value, lo, hi, "%.2f");
        } else if (widget.kind == hyko::UiWidget::Bar) {
            ImGui::SliderFloat("Value", &widget.value, 0.0f, 1.0f, "%.2f");
        }
    }
    if (widget.kind == hyko::UiWidget::TextInput) {
        ImGui::SeparatorText("Text Input");
        EditString("##placeholder", widget.placeholder, 128);
        ImGui::DragInt("Max Characters", &widget.maxChars, 0.2f, 0, 4096);
        widget.maxChars = std::max(widget.maxChars, 0);
    }

    // Text
    if (widget.kind == hyko::UiWidget::Label || widget.kind == hyko::UiWidget::Button || widget.kind == hyko::UiWidget::Bar ||
        widget.kind == hyko::UiWidget::Toggle || widget.kind == hyko::UiWidget::TextInput || widget.kind == hyko::UiWidget::Slider) {
        ImGui::SeparatorText("Text");
        EditString("##text", widget.text, 128);
        ImGui::SetNextItemWidth(100.0f);
        ImGui::DragFloat("Size", &widget.textSize, 0.01f, 0.05f, 8.0f, "%.2f");
        if (widget.kind != hyko::UiWidget::Label) {
            float tc[4] = {widget.textColor.r, widget.textColor.g, widget.textColor.b, widget.textColor.a};
            if (ImGui::ColorEdit4("Text Col", tc, ImGuiColorEditFlags_AlphaBar)) {
                widget.textColor = glm::vec4(tc[0], tc[1], tc[2], tc[3]);
            }
        }
        const char* aligns[] = {"Left", "Center", "Right"};
        int alignIdx = static_cast<int>(widget.textAlign);
        ImGui::SetNextItemWidth(110.0f);
        if (ImGui::Combo("Align", &alignIdx, aligns, 3)) {
            widget.textAlign = static_cast<hyko::TextAlign>(alignIdx);
        }
        ImGui::TextDisabled("Font: %s", widget.fontPath.empty() ? "(default)" : widget.fontPath.c_str());
        if (ImGui::SmallButton("Widget Font...")) {
            std::filesystem::path start = ctx.fontName.empty() ? std::filesystem::path() : std::filesystem::path(ctx.fontName);
            const std::optional<std::filesystem::path> picked = hyko::OpenNativeFile(
                {{"Font files (*.ttf;*.otf)", "*.ttf;*.otf"}},
                start.parent_path());
            if (picked) {
                widget.fontPath = picked->generic_string();
                widget.font = ctx.resources.LoadFont(*picked);
            }
        }
        if (!widget.fontPath.empty()) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Default")) {
                widget.fontPath.clear();
                widget.font = {};
            }
        }
        ImGui::SetNextItemWidth(100.0f);
        if (ImGui::DragFloat("Outline", &widget.outline, 0.005f, 0.0f, 2.0f, "%.3f")) {
            widget.outline = std::max(widget.outline, 0.0f);
        }
        if (widget.outline > 0.0f) {
            float outline[4] = {widget.outlineColor.r, widget.outlineColor.g, widget.outlineColor.b, widget.outlineColor.a};
            if (ImGui::ColorEdit4("Outline", outline, ImGuiColorEditFlags_AlphaBar)) {
                widget.outlineColor = glm::vec4(outline[0], outline[1], outline[2], outline[3]);
            }
        }
        ImGui::DragFloat2("Shadow", &widget.shadowOffset.x, 0.005f, -4.0f, 4.0f, "%.3f");
        float shadow[4] = {widget.shadowColor.r, widget.shadowColor.g, widget.shadowColor.b, widget.shadowColor.a};
        if (ImGui::ColorEdit4("Shadow", shadow, ImGuiColorEditFlags_AlphaBar)) {
            widget.shadowColor = glm::vec4(shadow[0], shadow[1], shadow[2], shadow[3]);
        }
    }

    if (ctx.playing) {
        ImGui::EndDisabled();
    }
    ImGui::EndChild();
}

void UiEditor::HandleCanvasShortcuts(Context& ctx, const hyko::Camera& view) {
    if (ctx.playing || !m_Focused || ImGui::GetIO().WantTextInput) {
        return;
    }
    hyko::Entity* entity = ctx.scene.Find(ctx.selected);
    if (entity == nullptr || !entity->ui) {
        return;
    }

    const ImGuiIO& io = ImGui::GetIO();
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false)) {
        ctx.selected = DuplicateWidget(ctx.scene, entity->id);
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
        const hyko::EntityId victim = entity->id;
        ctx.selected = hyko::kNullEntity;
        ctx.scene.DestroyEntity(victim);
        return;
    }

    if (!m_CanvasFocused) {
        return;
    }

    const float step = io.KeyShift ? 0.05f : (m_SnapToGrid ? m_GridStep : 0.25f);
    glm::vec2 nudge(0.0f, 0.0f);
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, true)) nudge.x -= step;
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, true)) nudge.x += step;
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true)) nudge.y += step;
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true)) nudge.y -= step;
    if (nudge.x != 0.0f || nudge.y != 0.0f) {
        const hyko::Aabb parentBounds = ParentBoundsFor(ctx.scene, entity->id, view);
        hyko::Aabb rect = ctx.scene.UiEntityRect(entity->id, view);
        rect.min += nudge;
        rect.max += nudge;
        ApplyRectToWidget(*entity->ui, parentBounds, rect);
    }
}

void UiEditor::Draw(Context& ctx) {
    m_Focused = false;
    m_CanvasFocused = false;
    if (!m_Open) {
        m_DragMode = DragMode::None;
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(1120.0f, 680.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("UI Editor", &m_Open, ImGuiWindowFlags_NoDocking)) {
        ImGui::End();
        m_DragMode = DragMode::None;
        return;
    }

    m_Focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

    const hyko::Camera previewCam = BuildPreviewCamera(ctx.gameCamera);
    const hyko::Camera uiCam = hyko::MakeUiCamera(previewCam);
    RenderCanvas(ctx, previewCam);

    DrawToolbar(ctx);
    ImGui::Separator();

    DrawHierarchyPane(ctx);
    ImGui::SameLine();
    DrawCanvasPane(ctx, uiCam);
    ImGui::SameLine();
    DrawInspectorPane(ctx, uiCam);

    HandleCanvasShortcuts(ctx, uiCam);

    ImGui::End();
}
