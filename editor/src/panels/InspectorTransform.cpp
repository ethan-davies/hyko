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

void Editor::DrawInspectorTransform(hyko::Entity* entity) {
        if (entity->transform) {
            ImGui::PushID("Transform");
            const SectionMenu menu = DrawSectionHeader("Transform", false);
            if (menu.open) {
                hyko::TransformComponent& transform = *entity->transform;
                if (m_Selection.size() > 1) {
                    ImGui::TextDisabled("Edits apply to every selected entity.");
                }
                struct EulerDrag {
                    hyko::EntityId entity = hyko::kNullEntity;
                    float degrees[3] = {};
                    bool active = false;
                };
                static EulerDrag euler;
                const glm::vec3 positionBefore = transform.position;
                const glm::quat rotationBefore = transform.rotation;
                const glm::vec3 scaleBefore = transform.scale;
                bool batchReset = false;
                if (menu.reset) {
                    batchReset = true;
                    transform.position = glm::vec3(0.0f);
                    transform.rotation = glm::quat{1.0f, 0.0f, 0.0f, 0.0f};
                    transform.scale = glm::vec3(1.0f);
                    euler.active = false;
                    for (hyko::EntityId target : GizmoTargets()) {
                        if (target == entity->id) {
                            continue;
                        }
                        hyko::Entity* other = m_Scene.Find(target);
                        if (other == nullptr || !other->transform) {
                            continue;
                        }
                        other->transform->position = glm::vec3(0.0f);
                        other->transform->rotation = glm::quat{1.0f, 0.0f, 0.0f, 0.0f};
                        other->transform->scale = glm::vec3(1.0f);
                    }
                }
                if (euler.entity != entity->id || !euler.active) {
                    const glm::vec3 radians = glm::eulerAngles(transform.rotation);
                    euler.degrees[0] = radians.x * (180.0f / kPi);
                    euler.degrees[1] = radians.y * (180.0f / kPi);
                    euler.degrees[2] = radians.z * (180.0f / kPi);
                    euler.entity = entity->id;
                }
                ImGui::TextUnformatted("Position");
                DragAxes3("position", &transform.position.x, 0.05f, 0.0f, 0.0f);
                ImGui::TextUnformatted("Rotation");
                const AxisEdit3 rotationEdit = DragAxes3("rotation", euler.degrees, 0.4f, 0.0f, 0.0f);
                if (rotationEdit.x || rotationEdit.y || rotationEdit.z) {
                    const float toRadians = kPi / 180.0f;
                    transform.rotation = glm::quat(glm::vec3(
                        euler.degrees[0] * toRadians,
                        euler.degrees[1] * toRadians,
                        euler.degrees[2] * toRadians));
                }
                euler.active = rotationEdit.active;
                ImGui::TextUnformatted("Scale");
                const AxisEdit3 scaleEdit = DragAxes3("scale", &transform.scale.x, 0.02f, 0.0f, 0.0f);
                if (ImGui::GetIO().KeyShift && (scaleEdit.x || scaleEdit.y || scaleEdit.z)) {
                    const float value =
                        scaleEdit.z ? transform.scale.z : (scaleEdit.y ? transform.scale.y : transform.scale.x);
                    transform.scale = glm::vec3(value);
                }
                if (!batchReset) {
                    ApplyBatchInspectorTransform(entity->id, positionBefore, rotationBefore, scaleBefore);
                }
            }
            ImGui::PopID();
        }

        if (entity->shape) {
            ImGui::PushID("Shape");
            const SectionMenu menu = DrawSectionHeader("Shape", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Shape);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->shape = hyko::ShapeComponent{};
                }
                hyko::ShapeComponent& shape = *entity->shape;
                static constexpr const char* kShapeKinds[] = {
                    "Square",
                    "Circle",
                    "Triangle",
                    "Diamond",
                    "Hexagon",
                    "Star",
                };
                int kindIndex = static_cast<int>(shape.kind);
                ImGui::TextUnformatted("Kind");
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##kind", &kindIndex, kShapeKinds, IM_ARRAYSIZE(kShapeKinds))) {
                    shape.kind = static_cast<hyko::ShapeKind>(kindIndex);
                }
                ImGui::TextUnformatted("Color");
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::ColorEdit4("##color", &shape.color.x, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoLabel);
                EditBlendMode(shape.blend);
                EditShaderSurface(shape.shader.vertexPath, shape.shader.fragmentPath, shape.shader.shader, shape.shader.uniforms);
                DrawSorting(shape.sortingLayer, shape.orderInLayer);
            }
            ImGui::PopID();
        }
}
