#include "Editor.h"

#include "EditorUtil.h"

#include "tools/NativeFileDialog.h"

#include "hyko/AssetPath.h"
#include "hyko/Mesh.h"
#include "hyko/Shader.h"
#include "hyko/SpriteAsset.h"
#include "hyko/TilemapOps.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "panels/InspectorWidgets.h"

using namespace hyko::editor_detail;

void Editor::DrawInspectorUi(hyko::Entity* entity) {
        if (entity->ui) {
            ImGui::PushID("Ui");
            const SectionMenu menu = DrawSectionHeader("UI", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Ui);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->ui = hyko::UiComponent{};
                }
                const int fbW = m_Framebuffer.Width() > 0 ? m_Framebuffer.Width() : 1280;
                const int fbH = m_Framebuffer.Height() > 0 ? m_Framebuffer.Height() : 720;
                const hyko::Camera gameView = GameCamera(fbW, fbH);
                hyko::Aabb parentBounds = gameView.ViewBoundsXY();
                if (entity->parent != hyko::kNullEntity) {
                    hyko::EntityId cursor = entity->parent;
                    int guard = 0;
                    while (cursor != hyko::kNullEntity && guard < 64) {
                        const hyko::Entity* ancestor = m_Scene.Find(cursor);
                        if (ancestor == nullptr) {
                            break;
                        }
                        if (ancestor->ui) {
                            parentBounds = m_Scene.UiEntityRect(ancestor->id, gameView);
                            break;
                        }
                        cursor = ancestor->parent;
                        ++guard;
                    }
                }
                DrawUiEditor(
                    *entity->ui,
                    parentBounds,
                    m_Resources,
                    [this]() { m_UiEditor.Show(); },
                    [this, id = entity->id]() { OpenSpritePickerForUi(id); },
                    [this, id = entity->id]() {
                        hyko::Entity* target = m_Scene.Find(id);
                        if (target == nullptr || !target->ui) {
                            return;
                        }
                        std::filesystem::path start = ProjectAssets();
                        if (!target->ui->fontPath.empty()) {
                            start = ResolveAsset(target->ui->fontPath).parent_path();
                        }
                        const std::optional<std::filesystem::path> picked = hyko::OpenNativeFile(
                            {{"Font files (*.ttf;*.otf)", "*.ttf;*.otf"}},
                            start);
                        if (!picked) {
                            return;
                        }
                        target->ui->fontPath = MakeAssetId(*picked);
                        target->ui->font = m_Resources.LoadFont(ResolveAsset(target->ui->fontPath));
                    });
                EditBlendMode(entity->ui->blend);
                EditShaderSurface(
                    entity->ui->shader.vertexPath,
                    entity->ui->shader.fragmentPath,
                    entity->ui->shader.shader,
                    entity->ui->shader.uniforms);
            }
            ImGui::PopID();
        }

        if (entity->text) {
            ImGui::PushID("Text");
            const SectionMenu menu = DrawSectionHeader("Text", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Text);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->text = hyko::TextComponent{};
                }
                hyko::TextComponent& label = *entity->text;
                ImGui::TextUnformatted("Text");
                EditText("##world-text", label.text, 256);
                ImGui::TextUnformatted("Loc Id");
                EditText("##world-text-loc", label.locId, 128);
                DragInputFloat("text-size", "Size", &label.size, 0.01f, 0.05f, 8.0f, "%.2f");
                float color[4] = {label.color.r, label.color.g, label.color.b, label.color.a};
                if (ImGui::ColorEdit4("Color", color, ImGuiColorEditFlags_AlphaBar)) {
                    label.color = glm::vec4(color[0], color[1], color[2], color[3]);
                }
                const char* aligns[] = {"Left", "Center", "Right"};
                int alignIdx = static_cast<int>(label.align);
                if (ImGui::Combo("Align", &alignIdx, aligns, 3)) {
                    label.align = static_cast<hyko::TextAlign>(alignIdx);
                }
                DrawSorting(label.sortingLayer, label.orderInLayer);
                ImGui::Checkbox("Billboard", &label.billboard);
                ImGui::TextDisabled("Font: %s", label.fontPath.empty() ? "(default)" : label.fontPath.c_str());
                if (ImGui::SmallButton("Font...")) {
                    std::filesystem::path start = ProjectAssets();
                    if (!label.fontPath.empty()) {
                        start = ResolveAsset(label.fontPath).parent_path();
                    }
                    const std::optional<std::filesystem::path> picked = hyko::OpenNativeFile(
                        {{"Font files (*.ttf;*.otf)", "*.ttf;*.otf"}},
                        start);
                    if (picked) {
                        label.fontPath = MakeAssetId(*picked);
                        label.font = m_Resources.LoadFont(ResolveAsset(label.fontPath));
                    }
                }
                if (!label.fontPath.empty()) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Default Font")) {
                        label.fontPath.clear();
                        label.font = {};
                    }
                }
                EditTextDecoration(label.outline, label.outlineColor, label.shadowOffset, label.shadowColor);
                EditBlendMode(label.blend);
            }
            ImGui::PopID();
        }
}
