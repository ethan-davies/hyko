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

namespace {

const char* ShapeKindLabel(hyko::ShapeKind kind) {
    switch (kind) {
    case hyko::ShapeKind::Square: return "Square";
    case hyko::ShapeKind::Circle: return "Circle";
    case hyko::ShapeKind::Triangle: return "Triangle";
    case hyko::ShapeKind::Diamond: return "Diamond";
    case hyko::ShapeKind::Hexagon: return "Hexagon";
    case hyko::ShapeKind::Star: return "Star";
    }
    return "Square";
}

}  // namespace

void Editor::DrawInspectorSprite(hyko::Entity* entity) {
        if (entity->sprite) {
            ImGui::PushID("Sprite");
            const SectionMenu menu = DrawSectionHeader("Sprite", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Sprite);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->sprite = hyko::SpriteComponent{};
                }
                hyko::SpriteComponent& sprite = *entity->sprite;

                const hyko::SpriteAsset* spriteAsset = m_Resources.Get(sprite.asset);
                std::string spriteLabel = ShapeKindLabel(sprite.shape);
                if (spriteAsset != nullptr) {
                    spriteLabel = spriteAsset->DisplayName();
                } else if (!sprite.spritePath.empty()) {
                    spriteLabel = sprite.spritePath;
                }
                ImGui::TextUnformatted("Sprite");
                if (spriteAsset != nullptr && spriteAsset->GetTexture() != nullptr) {
                    const hyko::TextureRegion frame = spriteAsset->Frame(0);
                    ImGui::Image(
                        static_cast<ImTextureID>(spriteAsset->GetTexture()->Id()),
                        ImVec2(36.0f, 36.0f),
                        ImVec2(frame.uvMin.x, frame.uvMax.y),
                        ImVec2(frame.uvMax.x, frame.uvMin.y));
                    ImGui::SameLine();
                } else {
                    const ImVec2 cursor = ImGui::GetCursorScreenPos();
                    ImGui::Dummy(ImVec2(36.0f, 36.0f));
                    SpritePicker::DrawShapePreview(
                        ImGui::GetWindowDrawList(),
                        sprite.shape,
                        cursor,
                        ImVec2(cursor.x + 36.0f, cursor.y + 36.0f),
                        ImGui::GetColorU32(ImVec4(sprite.tint.r, sprite.tint.g, sprite.tint.b, sprite.tint.a)));
                    ImGui::SameLine();
                }
                ImGui::BeginGroup();
                ImGui::TextUnformatted(spriteLabel.c_str());
                if (spriteAsset != nullptr && !spriteAsset->Path().empty()) {
                    ImGui::TextDisabled("%s", spriteAsset->Path().filename().string().c_str());
                } else if (sprite.spritePath.empty()) {
                    ImGui::TextDisabled("Default shape");
                }
                ImGui::EndGroup();
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                        const char* text = static_cast<const char*>(payload->Data);
                        if (text != nullptr) {
                            const std::filesystem::path path(text);
                            if (IsSpritePath(path)) {
                                AssignSprite(sprite, m_Resources.LoadSprite(path));
                            }
                        }
                    }
                    ImGui::EndDragDropTarget();
                }
                if (ImGui::Button("Select Sprite...")) {
                    OpenSpritePickerForSprite(entity->id);
                }
                if (!sprite.spritePath.empty()) {
                    ImGui::SameLine();
                }
                if (!sprite.spritePath.empty() && ImGui::Button("Clear Sprite")) {
                    sprite.spritePath.clear();
                    sprite.asset = {};
                    sprite.animation.clear();
                    sprite.frame = 0;
                    sprite.accumulator = 0.0f;
                    sprite.framesPerSecond = 0.0f;
                }

                ImGui::TextUnformatted("Color");
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::ColorEdit4("##tint", &sprite.tint.x, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoLabel);

                if (spriteAsset != nullptr) {
                    ImGui::TextUnformatted("Animation");
                    const std::string preview = sprite.animation.empty() ? std::string("None") : sprite.animation;
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (ImGui::BeginCombo("##animation", preview.c_str())) {
                        if (ImGui::Selectable("None", sprite.animation.empty())) {
                            sprite.animation.clear();
                            sprite.frame = 0;
                            sprite.accumulator = 0.0f;
                        }
                        for (const hyko::SpriteClip& clip : spriteAsset->Clips()) {
                            if (ImGui::Selectable(clip.name.c_str(), sprite.animation == clip.name)) {
                                sprite.animation = clip.name;
                                sprite.frame = 0;
                                sprite.accumulator = 0.0f;
                            }
                        }
                        ImGui::EndCombo();
                    }
                    if (sprite.animation.empty()) {
                        int frame = sprite.frame;
                        const int last = std::max(0, spriteAsset->FrameCount() - 1);
                        if (DragInputInt("frame", "Frame", &frame, 0.15f, 0, last)) {
                            sprite.frame = frame;
                        }
                    } else {
                        float fps = sprite.framesPerSecond;
                        if (DragInputFloat("fps", "Frames/sec", &fps, 0.05f, 0.0f, 120.0f, "%.2f")) {
                            sprite.framesPerSecond = fps;
                        }
                        ImGui::TextDisabled("0 uses the animation's own speed");
                    }
                }

                ImGui::Checkbox("Flip X", &sprite.flipX);
                ImGui::SameLine();
                ImGui::Checkbox("Flip Y", &sprite.flipY);
                EditBlendMode(sprite.blend);
                EditShaderSurface(sprite.shader.vertexPath, sprite.shader.fragmentPath, sprite.shader.shader, sprite.shader.uniforms);

                ImGui::TextUnformatted("Layer");
                DrawSorting(sprite.sortingLayer, sprite.orderInLayer);
                if (ImGui::Button("Edit Sprite", ImVec2(-FLT_MIN, 0.0f))) {
                    m_SpriteEditor.Show();
                    if (!sprite.spritePath.empty()) {
                        const std::filesystem::path full = ResolveAsset(sprite.spritePath);
                        m_SpriteEditor.OpenFile(full);
                    }
                }
            }
            ImGui::PopID();
        }

        if (entity->tilemap) {
            ImGui::PushID("Tilemap");
            const SectionMenu menu = DrawSectionHeader("Tilemap", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Tilemap);
            } else if (menu.open) {
                if (menu.reset) {
                    hyko::TilemapComponent map;
                    map.cells.assign(static_cast<std::size_t>(map.columns * map.rows), -1);
                    *entity->tilemap = std::move(map);
                }
                hyko::TilemapComponent& map = *entity->tilemap;
                const hyko::SpriteAsset* mapAsset = m_Resources.Get(map.asset);
                std::string spriteLabel = "No sprite";
                if (mapAsset != nullptr && !mapAsset->Path().empty()) {
                    spriteLabel = mapAsset->Path().filename().string();
                } else if (!map.spritePath.empty()) {
                    spriteLabel = map.spritePath;
                }
                ImGui::TextUnformatted(spriteLabel.c_str());
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                        const char* text = static_cast<const char*>(payload->Data);
                        if (text != nullptr) {
                            const std::filesystem::path path(text);
                            if (IsSpritePath(path)) {
                                AssignTileSprite(map, m_Resources.LoadSprite(path));
                            }
                        }
                    }
                    ImGui::EndDragDropTarget();
                }
                int columns = map.columns;
                if (DragInputInt("columns", "Columns", &columns, 0.15f, 1, 256)) {
                    map.Resize(columns, map.rows);
                }
                int rows = map.rows;
                if (DragInputInt("rows", "Rows", &rows, 0.15f, 1, 256)) {
                    map.Resize(map.columns, rows);
                }
                DragInputFloat("tile-size", "Tile size", &map.tileSize, 0.01f, 0.05f, 64.0f, "%.3f");
                ImGui::Checkbox("Generate colliders", &map.generateColliders);
                if (map.generateColliders) {
                    DragInputFloat("tm-friction", "Friction", &map.colliderFriction, 0.01f, 0.0f, 5.0f, "%.2f");
                    DragInputFloat("tm-restitution", "Bounce", &map.colliderRestitution, 0.01f, 0.0f, 1.0f, "%.2f");
                }
                ImGui::TextUnformatted("Layer");
                EditBlendMode(map.blend);
                DrawSorting(map.sortingLayer, map.orderInLayer);
                if (ImGui::Checkbox("Auto-tile", &map.autoTile) && map.autoTile) {
                    hyko::EnsureDefaultAutoTileRule(map);
                }
                if (map.autoTile) {
                    if (map.rules.empty()) {
                        hyko::EnsureDefaultAutoTileRule(map);
                    }
                    m_ActiveRule = std::clamp(m_ActiveRule, 0, static_cast<int>(map.rules.size()) - 1);
                    ImGui::SetNextItemWidth(120.0f);
                    if (ImGui::BeginCombo("Rule", ("Rule " + std::to_string(m_ActiveRule + 1)).c_str())) {
                        for (int index = 0; index < static_cast<int>(map.rules.size()); ++index) {
                            if (ImGui::Selectable(("Rule " + std::to_string(index + 1)).c_str(), index == m_ActiveRule)) {
                                m_ActiveRule = index;
                            }
                        }
                        ImGui::EndCombo();
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Add")) {
                        map.rules.push_back(hyko::MakeDefaultAutoTileRule());
                        m_ActiveRule = static_cast<int>(map.rules.size()) - 1;
                        hyko::EnsureTerrain(map);
                    }
                    ImGui::SameLine();
                    ImGui::BeginDisabled(map.rules.size() <= 1);
                    if (ImGui::Button("Remove")) {
                        hyko::RemoveAutoTileRule(map, m_ActiveRule);
                        m_ActiveRule = std::clamp(m_ActiveRule, 0, std::max(0, static_cast<int>(map.rules.size()) - 1));
                    }
                    ImGui::EndDisabled();
                    if (ImGui::Button("Use frames 0-15")) {
                        map.rules[static_cast<std::size_t>(m_ActiveRule)] = hyko::MakeDefaultAutoTileRule();
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Rebuild")) {
                        hyko::ResolveAutoTileAll(map);
                    }
                    SectionNote("North=1, East=2, South=4, West=8. The same rule connects. Click a mask, then a tile, to assign it.");
                    hyko::AutoTileRule& rule = map.rules[static_cast<std::size_t>(m_ActiveRule)];
                    const char* maskNames[] = {
                        "Isolated", "N", "E", "NE", "S", "NS", "ES", "NES", "W", "NW", "EW", "NEW", "SW", "NSW", "ESW", "Center"};
                    if (mapAsset != nullptr && mapAsset->GetTexture() != nullptr) {
                        const ImTextureID texture = static_cast<ImTextureID>(mapAsset->GetTexture()->Id());
                        for (int mask = 0; mask < 16; ++mask) {
                            if (mask % 8 != 0) {
                                ImGui::SameLine();
                            }
                            const int frame = std::clamp(rule.frames[static_cast<std::size_t>(mask)], 0, std::max(0, mapAsset->FrameCount() - 1));
                            const hyko::TextureRegion region = mapAsset->Frame(frame);
                            ImGui::PushID(mask);
                            const ImVec2 size(28.0f, 28.0f);
                            ImGui::Image(texture, size, ImVec2(region.uvMin.x, region.uvMax.y), ImVec2(region.uvMax.x, region.uvMin.y));
                            if (mask == m_RuleMask) {
                                ImGui::GetWindowDrawList()->AddRect(
                                    ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), IM_COL32(80, 220, 255, 255), 0.0f, 0, 2.0f);
                            }
                            if (ImGui::IsItemClicked()) {
                                m_RuleMask = mask;
                            }
                            if (ImGui::IsItemHovered()) {
                                ImGui::SetTooltip("%s", maskNames[mask]);
                            }
                            ImGui::PopID();
                        }
                    }
                }
                if (mapAsset != nullptr) {
                    ImGui::TextUnformatted(map.autoTile ? "Assign tile" : "Brush");
                    DrawFramePalette(map.asset, m_BrushFrame);
                } else {
                    ImGui::TextDisabled("Drop a sprite to paint tiles");
                }
            }
            ImGui::PopID();
        }

        if (entity->animator) {
            ImGui::PushID("Animator");
            const SectionMenu menu = DrawSectionHeader("Animator", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Animator);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->animator = hyko::DefaultAnimator();
                }
                const hyko::SpriteAsset* clips = entity->sprite ? m_Resources.Get(entity->sprite->asset) : nullptr;
                const hyko::Skeleton* skeleton = nullptr;
                if (entity->mesh) {
                    if (const hyko::Mesh* mesh = m_Resources.Get(entity->mesh->mesh)) {
                        if (!mesh->GetSkeleton().empty()) {
                            skeleton = &mesh->GetSkeleton();
                        }
                    }
                }
                DrawAnimatorEditor(
                    *entity->animator,
                    clips,
                    skeleton,
                    entity->sprite ? entity->sprite->framesPerSecond : 0.0f);
            }
            ImGui::PopID();
        }
}
