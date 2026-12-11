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

void Editor::DrawInspectorRender(hyko::Entity* entity) {
        if (entity->camera2D) {
            ImGui::PushID("Camera2DController");
            const SectionMenu menu = DrawSectionHeader("Camera 2D Controller", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Camera2DController);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->camera2D = hyko::Camera2DControllerComponent{};
                }
                hyko::Camera2DControllerComponent& ctrl = *entity->camera2D;
                ImGui::SeparatorText("Target Follow");
                const char* preview = "(None)";
                if (const hyko::Entity* target = m_Scene.Find(ctrl.followTarget)) {
                    preview = target->name.c_str();
                }
                if (ImGui::BeginCombo("Target", preview)) {
                    if (ImGui::Selectable("(None)", ctrl.followTarget == hyko::kNullEntity)) {
                        ctrl.followTarget = hyko::kNullEntity;
                    }
                    for (const hyko::Entity& candidate : m_Scene.Entities()) {
                        if (candidate.id == entity->id) {
                            continue;
                        }
                        const bool selected = candidate.id == ctrl.followTarget;
                        ImGui::PushID(static_cast<int>(candidate.id));
                        if (ImGui::Selectable(candidate.name.c_str(), selected)) {
                            ctrl.followTarget = candidate.id;
                        }
                        if (selected) {
                            ImGui::SetItemDefaultFocus();
                        }
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
                ImGui::DragFloat2("Follow Offset", &ctrl.followOffset.x, 0.05f);
                ImGui::DragFloat("Smooth Time", &ctrl.smoothTime, 0.01f, 0.0f, 5.0f, "%.2f s");
                ImGui::DragFloat2("Deadzone", &ctrl.deadzone.x, 0.05f, 0.0f, 100.0f);

                ImGui::SeparatorText("World Bounds");
                ImGui::Checkbox("Clamp to Bounds", &ctrl.clampToBounds);
                if (ctrl.clampToBounds) {
                    ImGui::DragFloat2("Bounds Min", &ctrl.boundsMin.x, 0.1f);
                    ImGui::DragFloat2("Bounds Max", &ctrl.boundsMax.x, 0.1f);
                }

                ImGui::SeparatorText("Screen Shake");
                ImGui::DragFloat("Trauma Decay", &ctrl.traumaDecay, 0.05f, 0.0f, 20.0f);
                ImGui::DragFloat("Max Offset", &ctrl.maxShakeOffset, 0.02f, 0.0f, 10.0f);
                ImGui::DragFloat("Max Angle", &ctrl.maxShakeAngleDegrees, 0.1f, 0.0f, 45.0f, "%.1f deg");
                ImGui::DragFloat("Frequency", &ctrl.shakeFrequency, 0.5f, 1.0f, 100.0f);

                ImGui::SeparatorText("Pixel Perfect");
                ImGui::Checkbox("Snap to Pixel Grid", &ctrl.pixelPerfect);
                if (ctrl.pixelPerfect) {
                    ImGui::DragFloat("Pixels Per Unit", &ctrl.pixelsPerUnit, 1.0f, 1.0f, 512.0f, "%.1f");
                }
            }
            ImGui::PopID();
        }

        if (entity->camera3D) {
            ImGui::PushID("Camera3DController");
            const SectionMenu menu = DrawSectionHeader("Camera 3D Controller", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Camera3DController);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->camera3D = hyko::Camera3DControllerComponent{};
                }
                hyko::Camera3DControllerComponent& ctrl = *entity->camera3D;
                const char* modes[] = {"Third Person", "First Person"};
                int mode = ctrl.mode == hyko::Camera3DMode::FirstPerson ? 1 : 0;
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##camera3d-mode", &mode, modes, 2)) {
                    ctrl.mode = mode == 1 ? hyko::Camera3DMode::FirstPerson : hyko::Camera3DMode::ThirdPerson;
                }
                const char* preview = "(None)";
                if (const hyko::Entity* target = m_Scene.Find(ctrl.target)) {
                    preview = target->name.c_str();
                }
                if (ImGui::BeginCombo("Target", preview)) {
                    if (ImGui::Selectable("(None)", ctrl.target == hyko::kNullEntity)) {
                        ctrl.target = hyko::kNullEntity;
                    }
                    for (const hyko::Entity& candidate : m_Scene.Entities()) {
                        if (candidate.id == entity->id) {
                            continue;
                        }
                        const bool selected = candidate.id == ctrl.target;
                        ImGui::PushID(static_cast<int>(candidate.id));
                        if (ImGui::Selectable(candidate.name.c_str(), selected)) {
                            ctrl.target = candidate.id;
                        }
                        if (selected) {
                            ImGui::SetItemDefaultFocus();
                        }
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
                ImGui::DragFloat("Yaw", &ctrl.yawDegrees, 0.5f, 0.0f, 0.0f, "%.1f deg");
                ImGui::DragFloat("Pitch", &ctrl.pitchDegrees, 0.5f, ctrl.minPitchDegrees, ctrl.maxPitchDegrees, "%.1f deg");
                ImGui::DragFloat("Min Pitch", &ctrl.minPitchDegrees, 0.5f, -89.0f, 89.0f, "%.1f");
                ImGui::DragFloat("Max Pitch", &ctrl.maxPitchDegrees, 0.5f, -89.0f, 89.0f, "%.1f");
                if (ctrl.mode == hyko::Camera3DMode::ThirdPerson) {
                    ImGui::DragFloat3("Pivot Offset", &ctrl.pivotOffset.x, 0.05f);
                    ImGui::DragFloat("Distance", &ctrl.distance, 0.05f, ctrl.minDistance, ctrl.maxDistance, "%.2f");
                    ImGui::DragFloat("Min Distance", &ctrl.minDistance, 0.05f, 0.05f, 100.0f, "%.2f");
                    ImGui::DragFloat("Max Distance", &ctrl.maxDistance, 0.05f, 0.05f, 200.0f, "%.2f");
                    ImGui::DragFloat("Zoom Step", &ctrl.zoomStep, 0.05f, 0.0f, 10.0f, "%.2f");
                    ImGui::Checkbox("Collision Pullback", &ctrl.collisionPullback);
                    if (ctrl.collisionPullback) {
                        ImGui::DragFloat("Collision Radius", &ctrl.collisionRadius, 0.01f, 0.0f, 2.0f, "%.2f");
                    }
                    ImGui::Checkbox("Look With Right Mouse", &ctrl.requireRightMouse);
                } else {
                    ImGui::DragFloat3("Eye Offset", &ctrl.eyeOffset.x, 0.05f);
                }
                ImGui::Checkbox("Mouse Look", &ctrl.mouseLook);
                ImGui::DragFloat("Sensitivity", &ctrl.mouseSensitivity, 0.01f, 0.0f, 2.0f, "%.2f deg/px");
                ImGui::DragFloat("Position Smooth", &ctrl.positionSmoothTime, 0.01f, 0.0f, 2.0f, "%.2f s");
                ImGui::DragFloat("Rotation Smooth", &ctrl.rotationSmoothTime, 0.01f, 0.0f, 2.0f, "%.2f s");
                ImGui::SeparatorText("Screen Shake");
                ImGui::DragFloat("Trauma Decay", &ctrl.traumaDecay, 0.05f, 0.0f, 20.0f);
                ImGui::DragFloat("Max Offset", &ctrl.maxShakeOffset, 0.02f, 0.0f, 5.0f);
                ImGui::DragFloat("Max Angle", &ctrl.maxShakeAngleDegrees, 0.1f, 0.0f, 45.0f, "%.1f deg");
                ImGui::DragFloat("Frequency", &ctrl.shakeFrequency, 0.5f, 1.0f, 100.0f);
            }
            ImGui::PopID();
        }

        if (entity->light2D) {
            ImGui::PushID("Light2D");
            const SectionMenu menu = DrawSectionHeader("Light 2D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Light2D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->light2D = hyko::Light2DComponent{};
                }
                hyko::Light2DComponent& light = *entity->light2D;
                const char* types[] = {"Point", "Spot"};
                int typeIdx = static_cast<int>(light.type);
                if (ImGui::Combo("Type", &typeIdx, types, 2)) {
                    light.type = static_cast<hyko::Light2DType>(typeIdx);
                }
                ImGui::ColorEdit3("Color", &light.color.x);
                ImGui::DragFloat("Intensity", &light.intensity, 0.05f, 0.0f, 20.0f);
                ImGui::DragFloat("Radius", &light.radius, 0.1f, 0.05f, 200.0f);
                ImGui::DragFloat("Falloff", &light.falloff, 0.05f, 0.05f, 10.0f);
                if (light.type == hyko::Light2DType::Spot) {
                    ImGui::DragFloat("Inner Angle", &light.innerAngleDegrees, 0.5f, 0.0f, 180.0f, "%.1f deg");
                    ImGui::DragFloat("Outer Angle", &light.outerAngleDegrees, 0.5f, 0.0f, 180.0f, "%.1f deg");
                }
                ImGui::Checkbox("Cast Shadows", &light.castShadows);
                ImGui::DragFloat("Z Height", &light.zHeight, 0.05f, 0.05f, 20.0f);
            }
            ImGui::PopID();
        }

        if (entity->light3D) {
            ImGui::PushID("Light3D");
            const SectionMenu menu = DrawSectionHeader("Light 3D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Light3D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->light3D = hyko::Light3DComponent{};
                }
                hyko::Light3DComponent& light = *entity->light3D;
                const char* types[] = {"Directional", "Point", "Spot"};
                int typeIdx = static_cast<int>(light.type);
                if (ImGui::Combo("Type", &typeIdx, types, 3)) {
                    light.type = static_cast<hyko::Light3DType>(typeIdx);
                }
                ImGui::ColorEdit3("Color", &light.color.x);
                ImGui::DragFloat("Intensity", &light.intensity, 0.05f, 0.0f, 50.0f);
                if (light.type != hyko::Light3DType::Directional) {
                    ImGui::DragFloat("Range", &light.range, 0.1f, 0.05f, 500.0f);
                }
                if (light.type == hyko::Light3DType::Spot) {
                    ImGui::DragFloat("Inner Angle", &light.innerAngleDegrees, 0.5f, 0.0f, 89.0f, "%.1f deg");
                    ImGui::DragFloat("Outer Angle", &light.outerAngleDegrees, 0.5f, 0.0f, 89.0f, "%.1f deg");
                    if (light.outerAngleDegrees < light.innerAngleDegrees) {
                        light.outerAngleDegrees = light.innerAngleDegrees;
                    }
                }
                ImGui::Checkbox("Cast Shadows", &light.castShadows);
                SectionNote("The light points along the entity's local down axis. Rotate the entity to aim it.");
            }
            ImGui::PopID();
        }

        if (entity->skybox) {
            ImGui::PushID("Skybox");
            const SectionMenu menu = DrawSectionHeader("Skybox", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Skybox);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->skybox = hyko::SkyboxComponent{};
                }
                hyko::SkyboxComponent& sky = *entity->skybox;
                const char* modes[] = {"Procedural", "HDRI"};
                int mode = static_cast<int>(sky.mode);
                if (ImGui::Combo("Mode", &mode, modes, 2)) {
                    sky.mode = static_cast<hyko::SkyboxMode>(mode);
                }
                if (sky.mode == hyko::SkyboxMode::Procedural) {
                    ImGui::ColorEdit3("Zenith", &sky.zenith.x);
                    ImGui::ColorEdit3("Horizon", &sky.horizon.x);
                    ImGui::ColorEdit3("Ground", &sky.ground.x);
                    ImGui::DragFloat("Sun Size", &sky.sunSize, 0.001f, 0.001f, 0.5f, "%.3f rad");
                    SectionNote("The sun disc follows the first directional light.");
                } else {
                    ImGui::TextUnformatted("Equirectangular image");
                    if (EditText("##hdri-path", sky.hdriPath, 512)) {
                        sky.resolvedHdri = sky.hdriPath.empty() ? std::filesystem::path{} : ResolveAsset(sky.hdriPath);
                    }
                    if (ImGui::BeginDragDropTarget()) {
                        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                            const char* text = static_cast<const char*>(payload->Data);
                            if (text != nullptr) {
                                const std::filesystem::path file(text);
                                if (IsImagePath(file)) {
                                    sky.hdriPath = MakeAssetId(file);
                                    sky.resolvedHdri = file;
                                }
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }
                    if (!sky.hdriPath.empty() && ImGui::SmallButton("Clear HDRI")) {
                        sky.hdriPath.clear();
                        sky.resolvedHdri.clear();
                    }
                    SectionNote("Drop an .hdr or image equirectangular map.");
                }
                ImGui::DragFloat("Exposure", &sky.exposure, 0.01f, 0.0f, 20.0f, "%.2f");
                ImGui::Checkbox("Image-based lighting", &sky.ibl);
            }
            ImGui::PopID();
        }

        if (entity->shadowCaster2D) {
            ImGui::PushID("ShadowCaster2D");
            const SectionMenu menu = DrawSectionHeader("Shadow Caster 2D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::ShadowCaster2D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->shadowCaster2D = hyko::ShadowCaster2DComponent{};
                }
                hyko::ShadowCaster2DComponent& caster = *entity->shadowCaster2D;
                ImGui::DragFloat2("Offset", &caster.offset.x, 0.05f);
                ImGui::DragFloat2("Half Extents", &caster.halfExtents.x, 0.05f, 0.01f, 100.0f);
            }
            ImGui::PopID();
        }

        if (entity->particles) {
            ImGui::PushID("Particles");
            if (m_Playing) {
                // Keep the emitter controls editable when "Live edit" is enabled.
                ImGui::EndDisabled();
                ImGui::Checkbox("Live edit", &m_LiveParticles);
                if (!m_LiveParticles) {
                    ImGui::BeginDisabled();
                }
            }

            ImGui::PushID("Particles emitter");
            const SectionMenu menu = DrawSectionHeader("Particles", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::ParticleEmitter);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->particles = hyko::ParticleEmitterComponent{};
                }
                hyko::ParticleEmitterComponent& emitter = *entity->particles;

                const bool lockFields = m_Playing && !m_LiveParticles;
                if (lockFields) {
                    ImGui::EndDisabled();
                }
                ImGui::TextUnformatted(m_Scene.ParticlesPlaying(entity->id) ? "Emitting" : "Stopped");
                if (ImGui::Button("Play")) {
                    m_Scene.PlayParticles(entity->id);
                }
                ImGui::SameLine();
                if (ImGui::Button("Stop")) {
                    m_Scene.StopParticles(entity->id);
                }
                static int burstCount = 16;
                DragInputInt("burst-count", "Burst count", &burstCount, 1.0f, 1, 4096);
                if (ImGui::Button("Burst")) {
                    m_Scene.BurstParticles(entity->id, burstCount);
                }
                if (lockFields) {
                    ImGui::BeginDisabled();
                }

                ImGui::SeparatorText("Spawn");
                DragInputFloat("spawn-rate", "Rate", &emitter.spawnRate, 0.2f, 0.0f, 1000.0f, "%.2f");
                DragInputFloat("lifetime", "Lifetime", &emitter.lifetime, 0.05f, 0.0f, 60.0f, "%.2f");
                ImGui::Checkbox("Looping", &emitter.looping);
                if (!emitter.looping) {
                    DragInputFloat("duration", "Duration", &emitter.duration, 0.05f, 0.0f, 60.0f, "%.2f");
                }
                ImGui::Checkbox("Play on start", &emitter.playOnStart);

                ImGui::SeparatorText("Velocity");
                {
                    AxisEdit3 edit = DragAxes3("velocity", &emitter.velocity.x, 0.02f, -50.0f, 50.0f);
                    (void)edit;
                }
                {
                    AxisEdit3 edit = DragAxes3("velocity-variance", &emitter.velocityVariance.x, 0.02f, 0.0f, 50.0f);
                    (void)edit;
                }
                DragInputFloat("gravity", "Gravity", &emitter.gravityScale, 0.02f, -50.0f, 50.0f, "%.2f");
                DragInputFloat("drag", "Drag", &emitter.drag, 0.02f, 0.0f, 50.0f, "%.2f");
                ImGui::Checkbox("Local space", &emitter.localSpace);

                ImGui::SeparatorText("Shape");
                const char* shapes[] = {"Point", "Circle", "Box", "Cone", "Sphere", "Hemisphere"};
                int shapeIndex = static_cast<int>(emitter.shape);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##particle-shape", &shapeIndex, shapes, IM_ARRAYSIZE(shapes))) {
                    emitter.shape = static_cast<hyko::ParticleShape>(shapeIndex);
                }
                const bool radial = emitter.shape == hyko::ParticleShape::Circle ||
                    emitter.shape == hyko::ParticleShape::Cone || emitter.shape == hyko::ParticleShape::Sphere ||
                    emitter.shape == hyko::ParticleShape::Hemisphere;
                if (radial) {
                    DragInputFloat("shape-radius", "Radius", &emitter.shapeRadius, 0.02f, 0.0f, 100.0f, "%.2f");
                }
                if (emitter.shape == hyko::ParticleShape::Circle || emitter.shape == hyko::ParticleShape::Sphere ||
                    emitter.shape == hyko::ParticleShape::Hemisphere) {
                    ImGui::Checkbox("Surface / edge", &emitter.shapeEdge);
                }
                if (emitter.shape == hyko::ParticleShape::Cone) {
                    DragInputFloat("shape-angle", "Angle", &emitter.shapeAngleDegrees, 0.5f, 0.0f, 180.0f, "%.1f");
                }
                if (emitter.shape == hyko::ParticleShape::Box) {
                    AxisEdit3 edit = DragAxes3("shape-size", &emitter.shapeSize.x, 0.02f, 0.0f, 100.0f);
                    (void)edit;
                }

                ImGui::SeparatorText("Rotation");
                DragInputFloat("rotation", "Rotation", &emitter.rotationDegrees, 0.5f, -360.0f, 360.0f, "%.1f");
                DragInputFloat("rotation-var", "Rotation var", &emitter.rotationVarianceDegrees, 0.5f, 0.0f, 360.0f, "%.1f");
                DragInputFloat("angular", "Angular vel", &emitter.angularVelocityDegrees, 1.0f, -720.0f, 720.0f, "%.1f");
                DragInputFloat(
                    "angular-var",
                    "Angular var",
                    &emitter.angularVelocityVarianceDegrees,
                    1.0f,
                    0.0f,
                    720.0f,
                    "%.1f");

                ImGui::SeparatorText("Appearance");
                float c0[4] = {emitter.colorStart.r, emitter.colorStart.g, emitter.colorStart.b, emitter.colorStart.a};
                if (ImGui::ColorEdit4("Color start", c0, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoLabel)) {
                    emitter.colorStart = glm::vec4(c0[0], c0[1], c0[2], c0[3]);
                }
                float c1[4] = {emitter.colorEnd.r, emitter.colorEnd.g, emitter.colorEnd.b, emitter.colorEnd.a};
                if (ImGui::ColorEdit4("Color end", c1, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoLabel)) {
                    emitter.colorEnd = glm::vec4(c1[0], c1[1], c1[2], c1[3]);
                }
                DragInputFloat("size-start", "Size start", &emitter.sizeStart, 0.02f, 0.0f, 100.0f, "%.2f");
                DragInputFloat("size-end", "Size end", &emitter.sizeEnd, 0.02f, 0.0f, 100.0f, "%.2f");

                ImGui::SeparatorText("Pool");
                DragInputInt("max-particles", "Max particles", &emitter.maxParticles, 1.0f, 1, 4096);

                ImGui::SeparatorText("Sprite (optional)");
                const hyko::SpriteAsset* asset = !emitter.spritePath.empty() ? m_Resources.Get(emitter.asset) : nullptr;
                std::string label = emitter.spritePath.empty() ? "None" : (asset != nullptr ? asset->DisplayName() : emitter.spritePath);
                if (asset != nullptr && asset->GetTexture() != nullptr) {
                    const hyko::TextureRegion frame = asset->Frame(0);
                    ImGui::Image(
                        static_cast<ImTextureID>(asset->GetTexture()->Id()),
                        ImVec2(32.0f, 32.0f),
                        ImVec2(frame.uvMin.x, frame.uvMax.y),
                        ImVec2(frame.uvMax.x, frame.uvMin.y));
                    ImGui::SameLine();
                }
                ImGui::TextUnformatted(label.c_str());
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                        const char* text = static_cast<const char*>(payload->Data);
                        if (text != nullptr) {
                            const std::filesystem::path path(text);
                            if (IsSpritePath(path)) {
                                const hyko::SpriteHandle handle = m_Resources.LoadSprite(path);
                                const hyko::SpriteAsset* loaded = m_Resources.Get(handle);
                                if (loaded != nullptr) {
                                    emitter.spritePath = MakeAssetId(loaded->Path());
                                    emitter.asset = handle;
                                    emitter.frame = 0;
                                }
                            }
                        }
                    }
                    ImGui::EndDragDropTarget();
                }
                if (ImGui::Button("Select Sprite...##particle")) {
                    OpenSpritePickerForParticles(entity->id);
                }
                if (!emitter.spritePath.empty()) {
                    ImGui::SameLine();
                }
                if (!emitter.spritePath.empty() && ImGui::Button("Clear Sprite")) {
                    emitter.spritePath.clear();
                    emitter.asset = {};
                    emitter.frame = 0;
                }

                if (asset != nullptr) {
                    int frame = emitter.frame;
                    const int last = std::max(0, asset->FrameCount() - 1);
                    if (DragInputInt("particle-frame", "Frame", &frame, 0.15f, 0, last)) {
                        emitter.frame = frame;
                    }
                    DragInputFloat("sheet-fps", "Sheet FPS", &emitter.sheetFps, 0.1f, 0.0f, 60.0f, "%.1f");
                }

                ImGui::SeparatorText("Render");
                const char* renderModes[] = {"Billboard", "Mesh"};
                int renderIndex = static_cast<int>(emitter.renderMode);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##particle-render", &renderIndex, renderModes, IM_ARRAYSIZE(renderModes))) {
                    emitter.renderMode = static_cast<hyko::ParticleRenderMode>(renderIndex);
                }
                if (emitter.renderMode == hyko::ParticleRenderMode::Mesh) {
                    const char* kinds[] = {"Cube", "Sphere", "Plane", "Capsule", "Cylinder", "Torus"};
                    const int kindIndex = static_cast<int>(emitter.meshPrimitive);
                    const std::string meshLabel = emitter.meshPath.empty()
                        ? std::string(kinds[std::clamp(kindIndex, 0, 5)])
                        : std::filesystem::path(emitter.meshPath).filename().string();
                    const float thumb = 36.0f;
                    const ImVec2 cursor = ImGui::GetCursorScreenPos();
                    ImGui::Dummy(ImVec2(thumb, thumb));
                    if (emitter.meshPath.empty()) {
                        MeshPicker::DrawPrimitivePreview(
                            ImGui::GetWindowDrawList(),
                            emitter.meshPrimitive,
                            cursor,
                            ImVec2(cursor.x + thumb, cursor.y + thumb));
                    } else {
                        ImDrawList* draw = ImGui::GetWindowDrawList();
                        draw->AddRectFilled(cursor, ImVec2(cursor.x + thumb, cursor.y + thumb), ImGui::GetColorU32(ImVec4(0.16f, 0.17f, 0.20f, 1.0f)), 3.0f);
                        draw->AddRect(cursor, ImVec2(cursor.x + thumb, cursor.y + thumb), IM_COL32(90, 200, 210, 220), 3.0f);
                        const ImVec2 ts = ImGui::CalcTextSize("3D");
                        draw->AddText(ImVec2(cursor.x + (thumb - ts.x) * 0.5f, cursor.y + (thumb - ts.y) * 0.5f), IM_COL32(90, 200, 210, 255), "3D");
                    }
                    if (ImGui::BeginDragDropTarget()) {
                        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                            const char* text = static_cast<const char*>(payload->Data);
                            if (text != nullptr) {
                                const std::filesystem::path path(text);
                                if (IsModelPath(path)) {
                                    emitter.meshPath = MakeAssetId(path);
                                    emitter.mesh = m_Resources.LoadMesh(path);
                                }
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }
                    ImGui::SameLine();
                    ImGui::BeginGroup();
                    ImGui::TextUnformatted(meshLabel.c_str());
                    if (emitter.meshPath.empty()) {
                        ImGui::TextDisabled("Default primitive");
                    } else {
                        ImGui::TextDisabled("%s", emitter.meshPath.c_str());
                    }
                    ImGui::EndGroup();
                    if (ImGui::Button("Select Mesh...")) {
                        OpenMeshPickerForParticles(entity->id);
                    }
                    if (!emitter.meshPath.empty()) {
                        ImGui::SameLine();
                        if (ImGui::Button("Clear Model")) {
                            emitter.meshPath.clear();
                            emitter.mesh = {};
                        }
                    }
                }

                ImGui::SeparatorText("Sorting");
                EditBlendMode(emitter.blend);
                DrawSorting(emitter.sortingLayer, emitter.orderInLayer);
            }

            if (m_Playing) {
                if (!m_LiveParticles) {
                    ImGui::EndDisabled();
                }
                ImGui::BeginDisabled();
            }
            ImGui::PopID();
            ImGui::PopID();
        }

        if (entity->mesh) {
            ImGui::PushID("Mesh");
            const SectionMenu menu = DrawSectionHeader("Mesh", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Mesh);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->mesh = hyko::MeshComponent{};
                }
                hyko::MeshComponent& mesh = *entity->mesh;
                const char* kinds[] = {"Cube", "Sphere", "Plane", "Capsule", "Cylinder", "Torus"};
                const int kindIndex = static_cast<int>(mesh.primitive);
                const std::string meshLabel = mesh.meshPath.empty()
                    ? std::string(kinds[std::clamp(kindIndex, 0, 5)])
                    : std::filesystem::path(mesh.meshPath).filename().string();

                const float thumb = 44.0f;
                const ImVec2 cursor = ImGui::GetCursorScreenPos();
                ImGui::Dummy(ImVec2(thumb, thumb));
                if (mesh.meshPath.empty()) {
                    MeshPicker::DrawPrimitivePreview(
                        ImGui::GetWindowDrawList(),
                        mesh.primitive,
                        cursor,
                        ImVec2(cursor.x + thumb, cursor.y + thumb));
                } else {
                    ImDrawList* draw = ImGui::GetWindowDrawList();
                    draw->AddRectFilled(cursor, ImVec2(cursor.x + thumb, cursor.y + thumb), ImGui::GetColorU32(ImVec4(0.16f, 0.17f, 0.20f, 1.0f)), 3.0f);
                    draw->AddRect(cursor, ImVec2(cursor.x + thumb, cursor.y + thumb), IM_COL32(90, 200, 210, 220), 3.0f);
                    const ImVec2 ts = ImGui::CalcTextSize("3D");
                    draw->AddText(ImVec2(cursor.x + (thumb - ts.x) * 0.5f, cursor.y + (thumb - ts.y) * 0.5f), IM_COL32(90, 200, 210, 255), "3D");
                }
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                        const char* text = static_cast<const char*>(payload->Data);
                        if (text != nullptr) {
                            const std::filesystem::path path(text);
                            if (IsModelPath(path)) {
                                mesh.meshPath = MakeAssetId(path);
                                mesh.mesh = m_Resources.LoadMesh(path);
                            }
                        }
                    }
                    ImGui::EndDragDropTarget();
                }
                ImGui::SameLine();
                ImGui::BeginGroup();
                ImGui::TextUnformatted(meshLabel.c_str());
                if (mesh.meshPath.empty()) {
                    ImGui::TextDisabled("Default primitive");
                } else {
                    ImGui::TextDisabled("%s", mesh.meshPath.c_str());
                }
                ImGui::EndGroup();

                if (ImGui::Button("Select Mesh...")) {
                    OpenMeshPickerForMesh(entity->id);
                }
                if (!mesh.meshPath.empty()) {
                    ImGui::SameLine();
                    if (ImGui::Button("Clear Model")) {
                        mesh.meshPath.clear();
                        mesh.mesh = {};
                    }
                }
                SectionNote("Use Select Mesh... to choose a primitive or import/pick a .gltf/.glb model.");
            }
            ImGui::PopID();
        }

        if (entity->material) {
            ImGui::PushID("Material");
            const SectionMenu menu = DrawSectionHeader("Material", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Material);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->material = hyko::MaterialComponent{};
                }
                hyko::MaterialComponent& material = *entity->material;
                EditBlendMode(material.blend);
                const auto textureSlot = [&](const char* label, const char* id, std::string& path, hyko::TextureHandle& handle) {
                    ImGui::TextUnformatted(label);
                    if (EditText(id, path, 512)) {
                        handle = path.empty() ? hyko::TextureHandle{} : m_Resources.LoadTexture(ResolveAsset(path));
                    }
                    if (ImGui::BeginDragDropTarget()) {
                        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                            const char* text = static_cast<const char*>(payload->Data);
                            if (text != nullptr) {
                                const std::filesystem::path file(text);
                                if (IsImagePath(file)) {
                                    path = MakeAssetId(file);
                                    handle = m_Resources.LoadTexture(file);
                                }
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }
                    ImGui::PushID(id);
                    if (!path.empty() && ImGui::SmallButton("Clear")) {
                        path.clear();
                        handle = {};
                    }
                    ImGui::PopID();
                };
                ImGui::TextUnformatted("Albedo");
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::ColorEdit4("##albedo", &material.albedo.x, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoLabel);
                textureSlot("Albedo texture", "##albedo-path", material.albedoPath, material.albedoTexture);
                textureSlot("Normal map", "##normal-path", material.normalPath, material.normalTexture);
                DragInputFloat("metallic", "Metallic", &material.metallic, 0.01f, 0.0f, 1.0f, "%.2f");
                DragInputFloat("roughness", "Roughness", &material.roughness, 0.01f, 0.0f, 1.0f, "%.2f");
                textureSlot(
                    "Metallic / roughness",
                    "##mr-path",
                    material.metallicRoughnessPath,
                    material.metallicRoughnessTexture);
                textureSlot("Ambient occlusion", "##ao-path", material.aoPath, material.aoTexture);
                ImGui::TextUnformatted("Emissive");
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::ColorEdit3("##emissive", &material.emissive.x, ImGuiColorEditFlags_NoLabel);
                textureSlot("Emissive map", "##emissive-path", material.emissivePath, material.emissiveTexture);
                SectionNote("Metallic/roughness uses the green and blue channels. Occlusion uses red. Albedo alpha below 1, or a blend other than Alpha, draws back to front.");
                EditShaderSurface(material.shaderVertex, material.shaderFragment, material.shader, material.uniforms);
            }
            ImGui::PopID();
        }

        if (entity->camera) {
            ImGui::PushID("Camera");
            const SectionMenu menu = DrawSectionHeader("Camera", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Camera);
            } else if (menu.open) {
                if (menu.reset) {
                    const bool primary = entity->camera->primary;
                    *entity->camera = hyko::CameraComponent{};
                    entity->camera->primary = primary;
                }
                hyko::CameraComponent& camera = *entity->camera;
                const char* projections[] = {"Orthographic", "Perspective"};
                int projection = static_cast<int>(camera.projection);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##projection", &projection, projections, 2)) {
                    const hyko::ProjectionMode next = static_cast<hyko::ProjectionMode>(projection);
                    if (next != camera.projection) {
                        if (next == hyko::ProjectionMode::Perspective && camera.nearClip <= 0.0f) {
                            camera.nearClip = hyko::CameraComponent::kPerspectiveNear;
                            camera.farClip = hyko::CameraComponent::kPerspectiveFar;
                        }
                        camera.projection = next;
                    }
                }
                if (camera.projection == hyko::ProjectionMode::Orthographic) {
                    float size = camera.orthographicSize;
                    if (DragInputFloat("ortho-size", "Size", &size, 0.05f, 0.05f, 200.0f, "%.2f")) {
                        camera.orthographicSize = size;
                    }
                } else {
                    DragInputFloat("fov", "Field of view", &camera.fovYDegrees, 0.1f, 1.0f, 179.0f, "%.1f");
                }
                const float nearMin = camera.projection == hyko::ProjectionMode::Perspective ? 0.01f : -100000.0f;
                DragInputFloat("near", "Near", &camera.nearClip, 0.1f, nearMin, 100000.0f, "%.2f");
                DragInputFloat("far", "Far", &camera.farClip, 0.1f, nearMin, 100000.0f, "%.2f");
                if (camera.projection == hyko::ProjectionMode::Perspective && camera.nearClip <= 0.0f) {
                    camera.nearClip = hyko::CameraComponent::kPerspectiveNear;
                }
                if (camera.nearClip >= camera.farClip) {
                    camera.farClip = camera.nearClip + 0.01f;
                }
                ImGui::TextUnformatted("Viewport");
                DragInputFloat("rect-min-x", "Rect min X", &camera.rectMin.x, 0.01f, 0.0f, 1.0f, "%.2f");
                DragInputFloat("rect-min-y", "Rect min Y", &camera.rectMin.y, 0.01f, 0.0f, 1.0f, "%.2f");
                DragInputFloat("rect-max-x", "Rect max X", &camera.rectMax.x, 0.01f, 0.0f, 1.0f, "%.2f");
                DragInputFloat("rect-max-y", "Rect max Y", &camera.rectMax.y, 0.01f, 0.0f, 1.0f, "%.2f");
                camera.ClampViewportRect();
                const char* uiScales[] = {"World units", "Screen pixels"};
                int uiScale = static_cast<int>(camera.uiScale);
                if (ImGui::Combo("UI scale", &uiScale, uiScales, 2)) {
                    camera.uiScale = static_cast<hyko::UiScaleMode>(uiScale);
                }
                if (camera.uiScale == hyko::UiScaleMode::Screen) {
                    int refX = camera.uiReference.x;
                    int refY = camera.uiReference.y;
                    if (ImGui::DragInt("Reference width", &refX, 1.0f, 1, 16384)) {
                        camera.uiReference.x = std::max(refX, 1);
                    }
                    if (ImGui::DragInt("Reference height", &refY, 1.0f, 1, 16384)) {
                        camera.uiReference.y = std::max(refY, 1);
                    }
                    DragInputFloat("ui-match", "Match width", &camera.uiMatch, 0.01f, 0.0f, 1.0f, "%.2f");
                    camera.uiMatch = std::clamp(camera.uiMatch, 0.0f, 1.0f);
                    ImGui::TextDisabled("0 matches height, 1 matches width.");
                }
                bool primary = camera.primary;
                if (ImGui::Checkbox("Primary", &primary)) {
                    if (primary) {
                        for (const hyko::Entity& other : m_Scene.Entities()) {
                            if (other.id == entity->id || !other.camera) {
                                continue;
                            }
                            hyko::Entity* mutableOther = m_Scene.Find(other.id);
                            if (mutableOther != nullptr && mutableOther->camera) {
                                mutableOther->camera->primary = false;
                            }
                        }
                    }
                    camera.primary = primary;
                }
            }
            ImGui::PopID();
        }
}
