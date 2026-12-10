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

void Editor::DrawInspectorAudio(hyko::Entity* entity) {
        if (entity->audioSource) {
            ImGui::PushID("AudioSource");
            const SectionMenu menu = DrawSectionHeader("Audio Source", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::AudioSource);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->audioSource = hyko::AudioSourceComponent{};
                }
                hyko::AudioSourceComponent& source = *entity->audioSource;
                ImGui::TextUnformatted("Clip");
                const std::string clipLabel = source.soundPath.empty() ? std::string("None") : source.soundPath;
                ImGui::TextUnformatted(clipLabel.c_str());
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                        const char* text = static_cast<const char*>(payload->Data);
                        if (text != nullptr) {
                            const std::filesystem::path path(text);
                            if (IsSoundPath(path)) {
                                source.soundPath = MakeAssetId(path);
                                source.sound = m_Resources.LoadSound(path);
                            }
                        }
                    }
                    ImGui::EndDragDropTarget();
                }
                if (!source.soundPath.empty() && ImGui::Button("Clear Clip")) {
                    source.soundPath.clear();
                    source.sound = {};
                }

                const char* buses[] = {"Master", "Music", "SFX"};
                int busIndex = static_cast<int>(source.bus);
                ImGui::TextUnformatted("Bus");
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##audio-bus", &busIndex, buses, IM_ARRAYSIZE(buses))) {
                    source.bus = static_cast<hyko::AudioBus>(busIndex);
                }

                ImGui::SliderFloat("Volume", &source.volume, 0.0f, 1.0f, "%.2f");
                ImGui::SliderFloat("Pitch", &source.pitch, 0.1f, 3.0f, "%.2f");
                ImGui::Checkbox("Loop", &source.loop);
                ImGui::Checkbox("Play On Start", &source.playOnStart);
                ImGui::Checkbox("Spatial", &source.spatial);

                if (source.spatial) {
                    const char* rolloffs[] = {"Inverse", "Linear", "Exponential"};
                    int rolloffIndex = static_cast<int>(source.rolloffModel);
                    ImGui::TextUnformatted("Rolloff Model");
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (ImGui::Combo("##audio-rolloff-model", &rolloffIndex, rolloffs, IM_ARRAYSIZE(rolloffs))) {
                        source.rolloffModel = static_cast<hyko::AudioRolloff>(rolloffIndex);
                    }
                    if (ImGui::DragFloat("Min Distance", &source.minDistance, 0.1f, 0.01f, 1000.0f, "%.2f")) {
                        if (source.minDistance < 0.01f) {
                            source.minDistance = 0.01f;
                        }
                        if (source.maxDistance < source.minDistance) {
                            source.maxDistance = source.minDistance;
                        }
                    }
                    if (ImGui::DragFloat("Max Distance", &source.maxDistance, 0.5f, source.minDistance, 10000.0f, "%.2f")) {
                        if (source.maxDistance < source.minDistance) {
                            source.maxDistance = source.minDistance;
                        }
                    }
                    if (ImGui::DragFloat("Rolloff", &source.rolloff, 0.05f, 0.0f, 10.0f, "%.2f")) {
                        if (source.rolloff < 0.0f) {
                            source.rolloff = 0.0f;
                        }
                    }
                }
                SectionNote("Drop a .wav, .ogg, .mp3, or .flac file from the Content Browser.");
            }
            ImGui::PopID();
        }
}
