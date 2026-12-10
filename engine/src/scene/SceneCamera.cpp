#include "hyko/Scene.h"

#include "hyko/ActionMap.h"
#include "hyko/AudioEngine.h"
#include "hyko/EventBus.h"
#include "hyko/Events.h"
#include "hyko/Font.h"
#include "hyko/Camera.h"
#include "hyko/Frustum.h"
#include "hyko/Mesh.h"
#include "hyko/PhysicsWorld3D.h"
#include "hyko/Renderer2D.h"
#include "hyko/Renderer3D.h"
#include "hyko/ResourceManager.h"
#include "hyko/Shader.h"
#include "hyko/Shading.h"
#include "hyko/Sound.h"
#include "hyko/SpriteAsset.h"

#include "scene/SceneDetail.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat3x3.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <random>
#include <span>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hyko {
namespace {

float FiniteOr(float value, float fallback) {
    return std::isfinite(value) ? value : fallback;
}

glm::vec3 FiniteColor(const glm::vec3& color) {
    if (!std::isfinite(color.x) || !std::isfinite(color.y) || !std::isfinite(color.z)) {
        return glm::vec3(0.0f);
    }
    return color;
}

glm::vec2 FiniteDirection(const glm::vec2& direction) {
    if (!std::isfinite(direction.x) || !std::isfinite(direction.y)) {
        return glm::vec2(1.0f, 0.0f);
    }
    if (direction.x * direction.x + direction.y * direction.y < 1.0e-8f) {
        return glm::vec2(1.0f, 0.0f);
    }
    return direction;
}

}  // namespace

void Scene::SetPostProcess(PostProcessSettings settings) {
    settings.bloomThreshold = std::max(0.0f, FiniteOr(settings.bloomThreshold, 1.0f));
    settings.bloomKnee = std::clamp(FiniteOr(settings.bloomKnee, 0.5f), 0.0f, 1.0f);
    settings.bloomIntensity = std::max(0.0f, FiniteOr(settings.bloomIntensity, 0.5f));
    settings.bloomRadius = std::max(0.0f, FiniteOr(settings.bloomRadius, 1.0f));
    settings.exposure = std::max(0.0f, FiniteOr(settings.exposure, 1.0f));
    settings.contrast = std::max(0.0f, FiniteOr(settings.contrast, 1.0f));
    settings.saturation = std::max(0.0f, FiniteOr(settings.saturation, 1.0f));
    settings.vignetteIntensity = std::clamp(FiniteOr(settings.vignetteIntensity, 0.0f), 0.0f, 1.0f);
    settings.vignetteSmoothness = std::clamp(FiniteOr(settings.vignetteSmoothness, 0.4f), 0.0f, 1.0f);
    settings.pixelScale = std::clamp(settings.pixelScale, 1, 8);
    settings.transitionColor = FiniteColor(settings.transitionColor);
    settings.wipeDirection = FiniteDirection(settings.wipeDirection);
    settings.wipeSoftness = std::clamp(FiniteOr(settings.wipeSoftness, 0.05f), 0.0f, 1.0f);
    m_PostProcess = std::move(settings);
}

void Scene::PlayScreenTransition(
    ScreenTransitionKind kind,
    float seconds,
    bool covering,
    const glm::vec3& color,
    const glm::vec2& direction,
    float softness) {
    if (kind == ScreenTransitionKind::None) {
        ClearScreenTransition();
        return;
    }
    if (!(seconds >= 0.0f) || !std::isfinite(seconds)) {
        seconds = 0.0f;
    }
    m_ScreenTransition.kind = kind;
    m_ScreenTransition.duration = seconds;
    m_ScreenTransition.elapsed = 0.0f;
    m_ScreenTransition.playing = seconds > 0.0f;
    m_ScreenTransition.covering = covering;
    m_ScreenTransition.color = FiniteColor(color);
    m_ScreenTransition.direction = FiniteDirection(direction);
    m_ScreenTransition.softness = std::clamp(FiniteOr(softness, 0.05f), 0.0f, 1.0f);
    if (m_ScreenTransition.playing) {
        m_ScreenTransition.progress = covering ? 0.0f : 1.0f;
    } else {
        m_ScreenTransition.progress = covering ? 1.0f : 0.0f;
    }
}

void Scene::FadeOut(float seconds, const glm::vec3& color) {
    PlayScreenTransition(
        ScreenTransitionKind::Fade,
        seconds,
        true,
        color,
        m_PostProcess.wipeDirection,
        m_PostProcess.wipeSoftness);
}

void Scene::FadeIn(float seconds, const glm::vec3& color) {
    PlayScreenTransition(
        ScreenTransitionKind::Fade,
        seconds,
        false,
        color,
        m_PostProcess.wipeDirection,
        m_PostProcess.wipeSoftness);
}

void Scene::WipeOut(float seconds, const glm::vec2& direction, const glm::vec3& color) {
    PlayScreenTransition(ScreenTransitionKind::Wipe, seconds, true, color, direction, m_PostProcess.wipeSoftness);
}

void Scene::WipeIn(float seconds, const glm::vec2& direction, const glm::vec3& color) {
    PlayScreenTransition(ScreenTransitionKind::Wipe, seconds, false, color, direction, m_PostProcess.wipeSoftness);
}

void Scene::SetScreenTransitionPreview(ScreenTransitionKind kind, float progress) {
    m_ScreenTransition.playing = false;
    m_ScreenTransition.kind = kind;
    m_ScreenTransition.duration = 0.0f;
    m_ScreenTransition.elapsed = 0.0f;
    m_ScreenTransition.covering = true;
    m_ScreenTransition.progress = std::clamp(FiniteOr(progress, 0.0f), 0.0f, 1.0f);
    m_ScreenTransition.color = m_PostProcess.transitionColor;
    m_ScreenTransition.direction = m_PostProcess.wipeDirection;
    m_ScreenTransition.softness = m_PostProcess.wipeSoftness;
}

void Scene::ClearScreenTransition() {
    m_ScreenTransition = {};
}

void Scene::AdvanceScreenTransition(float unscaledDt) {
    if (!m_ScreenTransition.playing) {
        return;
    }
    if (!(unscaledDt > 0.0f) || !std::isfinite(unscaledDt)) {
        return;
    }
    const float duration = std::max(m_ScreenTransition.duration, 1.0e-4f);
    m_ScreenTransition.elapsed = std::min(m_ScreenTransition.elapsed + unscaledDt, duration);
    const float t = std::clamp(m_ScreenTransition.elapsed / duration, 0.0f, 1.0f);
    m_ScreenTransition.progress = m_ScreenTransition.covering ? t : (1.0f - t);
    if (t >= 1.0f) {
        m_ScreenTransition.playing = false;
    }
}


bool CameraPass::Contains(int framebufferHeight, const glm::vec2& mouseTopLeft) const {
    if (width <= 0 || height <= 0 || framebufferHeight <= 0) {
        return false;
    }
    const float rectTop = static_cast<float>(framebufferHeight - (y + height));
    const float localX = mouseTopLeft.x - static_cast<float>(x);
    const float localY = mouseTopLeft.y - rectTop;
    return localX >= 0.0f && localY >= 0.0f && localX < static_cast<float>(width) && localY < static_cast<float>(height);
}

bool CameraPass::ScreenToWorld(int framebufferHeight, const glm::vec2& mouseTopLeft, glm::vec2& world) const {
    if (!Contains(framebufferHeight, mouseTopLeft)) {
        return false;
    }
    const float rectTop = static_cast<float>(framebufferHeight - (y + height));
    const glm::vec2 local(mouseTopLeft.x - static_cast<float>(x), mouseTopLeft.y - rectTop);
    return camera.ScreenToWorld(local, glm::vec2(static_cast<float>(width), static_cast<float>(height)), world);
}

std::vector<CameraPass> Scene::CameraPasses(int framebufferWidth, int framebufferHeight) const {
    std::vector<CameraPass> passes;
    if (framebufferWidth <= 0 || framebufferHeight <= 0) {
        return passes;
    }

    struct Ranked {
        CameraPass pass;
        int order = 0;
        int area = 0;
    };
    std::vector<Ranked> ranked;
    bool anyUi = false;
    int order = 0;
    for (const Entity& entity : m_Entities) {
        if (!entity.camera || !IsActiveInHierarchy(entity.id)) {
            continue;
        }
        const ViewportPixels pixels = entity.camera->PixelRect(framebufferWidth, framebufferHeight);
        if (pixels.width <= 0 || pixels.height <= 0) {
            continue;
        }
        const WorldTransform world = GetWorldTransform(entity.id);
        glm::vec3 camPos = world.position;
        glm::quat camRot = world.rotation;
        if (entity.camera2D) {
            camPos.x += entity.camera2D->shakeOffset.x;
            camPos.y += entity.camera2D->shakeOffset.y;
            if (entity.camera2D->shakeAngleRadians != 0.0f) {
                camRot = camRot * glm::angleAxis(entity.camera2D->shakeAngleRadians, glm::vec3(0.0f, 0.0f, 1.0f));
            }
            if (entity.camera2D->pixelPerfect && entity.camera2D->pixelsPerUnit > 0.0f &&
                entity.camera->projection == ProjectionMode::Orthographic) {
                const float ppu = entity.camera2D->pixelsPerUnit;
                camPos.x = std::round(camPos.x * ppu) / ppu;
                camPos.y = std::round(camPos.y * ppu) / ppu;
            }
        }
        if (entity.camera3D) {
            camPos += camRot * entity.camera3D->shakeOffset;
            const glm::vec3& euler = entity.camera3D->shakeEuler;
            if (euler.x != 0.0f || euler.y != 0.0f || euler.z != 0.0f) {
                const glm::quat shake = glm::angleAxis(euler.y, glm::vec3(0.0f, 1.0f, 0.0f)) *
                    glm::angleAxis(euler.x, glm::vec3(1.0f, 0.0f, 0.0f)) *
                    glm::angleAxis(euler.z, glm::vec3(0.0f, 0.0f, 1.0f));
                camRot = camRot * shake;
            }
        }
        Ranked item;
        item.pass.camera.Configure(*entity.camera, camPos, camRot, pixels.width, pixels.height);
        item.pass.camera.SetViewportRect(pixels.x, pixels.y, pixels.width, pixels.height, framebufferHeight);
        item.pass.id = entity.id;
        item.pass.x = pixels.x;
        item.pass.y = pixels.y;
        item.pass.width = pixels.width;
        item.pass.height = pixels.height;
        item.pass.drawUi = entity.camera->primary && !anyUi;
        if (item.pass.drawUi) {
            anyUi = true;
        }
        item.order = order++;
        item.area = pixels.width * pixels.height;
        ranked.push_back(std::move(item));
    }

    if (!ranked.empty() && !anyUi) {
        ranked.front().pass.drawUi = true;
    }

    if (ranked.empty()) {
        CameraPass pass;
        pass.camera.SetViewport(framebufferWidth, framebufferHeight);
        pass.camera.SetPosition(glm::vec3(0.0f));
        pass.camera.SetOrthographicSize(CameraComponent::kDefaultOrthographicSize);
        pass.camera.SetClipPlanes(CameraComponent::kOrthoNear, CameraComponent::kOrthoFar);
        pass.width = framebufferWidth;
        pass.height = framebufferHeight;
        pass.drawUi = true;
        passes.push_back(std::move(pass));
        return passes;
    }

    std::sort(ranked.begin(), ranked.end(), [](const Ranked& a, const Ranked& b) {
        if (a.area != b.area) {
            return a.area > b.area;
        }
        return a.order < b.order;
    });
    passes.reserve(ranked.size());
    for (Ranked& item : ranked) {
        passes.push_back(std::move(item.pass));
    }
    return passes;
}

const Entity* Scene::PrimaryCamera() const {
    for (const Entity& entity : m_Entities) {
        if (entity.camera && entity.camera->primary && IsActiveInHierarchy(entity.id)) {
            return &entity;
        }
    }
    return nullptr;
}


bool Scene::AddCameraShake(EntityId cameraEntity, float trauma) {
    if (trauma <= 0.0f) {
        return false;
    }
    Entity* target = nullptr;
    if (cameraEntity != kNullEntity) {
        target = Find(cameraEntity);
    } else {
        for (Entity& entity : m_Entities) {
            if (entity.camera && entity.camera->primary && IsActiveInHierarchy(entity.id)) {
                target = &entity;
                break;
            }
        }
        if (target == nullptr) {
            for (Entity& entity : m_Entities) {
                if (entity.camera && IsActiveInHierarchy(entity.id)) {
                    target = &entity;
                    break;
                }
            }
        }
    }
    if (target == nullptr || (!target->camera2D && !target->camera3D)) {
        return false;
    }
    bool applied = false;
    if (target->camera2D) {
        target->camera2D->trauma = std::clamp(target->camera2D->trauma + trauma, 0.0f, 1.0f);
        applied = true;
    }
    if (target->camera3D) {
        target->camera3D->trauma = std::clamp(target->camera3D->trauma + trauma, 0.0f, 1.0f);
        applied = true;
    }
    return applied;
}

void Scene::UpdateCamera2D(float dt, const Camera* view) {
    if (dt <= 0.0f) {
        return;
    }
    for (Entity& entity : m_Entities) {
        if (!entity.camera2D || !entity.transform || !IsActiveInHierarchy(entity.id)) {
            continue;
        }
        Camera2DControllerComponent& ctrl = *entity.camera2D;
        const WorldTransform camWorld = GetWorldTransform(entity.id);
        glm::vec2 camXY(camWorld.position.x, camWorld.position.y);
        bool moved = false;

        if (ctrl.followTarget != kNullEntity) {
            const Entity* target = Find(ctrl.followTarget);
            if (target != nullptr && IsActiveInHierarchy(target->id)) {
                const WorldTransform targetWorld = GetWorldTransform(target->id);
                const glm::vec2 targetXY = glm::vec2(targetWorld.position.x, targetWorld.position.y) + ctrl.followOffset;
                const glm::vec2 delta = targetXY - camXY;
                glm::vec2 desired = camXY;
                const float dzX = std::max(0.0f, ctrl.deadzone.x);
                const float dzY = std::max(0.0f, ctrl.deadzone.y);
                if (std::abs(delta.x) > dzX) {
                    desired.x = targetXY.x - (delta.x > 0.0f ? dzX : -dzX);
                }
                if (std::abs(delta.y) > dzY) {
                    desired.y = targetXY.y - (delta.y > 0.0f ? dzY : -dzY);
                }
                if (ctrl.smoothTime <= 0.0f) {
                    camXY = desired;
                } else {
                    const float alpha = 1.0f - std::exp(-dt / ctrl.smoothTime);
                    camXY = glm::mix(camXY, desired, alpha);
                }
                moved = true;
            }
        }

        if (ctrl.clampToBounds) {
            float halfW = 0.0f;
            float halfH = 0.0f;
            if (entity.camera && entity.camera->projection == ProjectionMode::Orthographic) {
                halfH = entity.camera->orthographicSize;
                const float aspect = (view != nullptr && view->Aspect() > 0.0f) ? view->Aspect() : (16.0f / 9.0f);
                halfW = halfH * aspect;
            }
            const float minX = ctrl.boundsMin.x + halfW;
            const float maxX = ctrl.boundsMax.x - halfW;
            if (minX <= maxX) {
                camXY.x = std::clamp(camXY.x, minX, maxX);
            } else {
                camXY.x = 0.5f * (ctrl.boundsMin.x + ctrl.boundsMax.x);
            }
            const float minY = ctrl.boundsMin.y + halfH;
            const float maxY = ctrl.boundsMax.y - halfH;
            if (minY <= maxY) {
                camXY.y = std::clamp(camXY.y, minY, maxY);
            } else {
                camXY.y = 0.5f * (ctrl.boundsMin.y + ctrl.boundsMax.y);
            }
            moved = true;
        }

        if (moved) {
            if (entity.parent == kNullEntity) {
                entity.transform->position.x = camXY.x;
                entity.transform->position.y = camXY.y;
            } else {
                glm::mat4 worldMat = camWorld.matrix;
                worldMat[3].x = camXY.x;
                worldMat[3].y = camXY.y;
                SetWorldTransform(entity.id, worldMat);
            }
        }

        if (ctrl.trauma > 0.0f) {
            ctrl.shakeTime += dt;
            const float shake = ctrl.trauma * ctrl.trauma;
            const float t = ctrl.shakeTime * std::max(0.0f, ctrl.shakeFrequency);
            const float nx = std::sin(t * 1.0f) * 0.6f + std::sin(t * 2.37f + 1.3f) * 0.4f;
            const float ny = std::cos(t * 1.13f + 0.7f) * 0.6f + std::sin(t * 2.71f + 2.1f) * 0.4f;
            const float na = std::sin(t * 1.41f + 3.1f) * 0.6f + std::cos(t * 2.19f + 0.5f) * 0.4f;
            ctrl.shakeOffset = glm::vec2(nx, ny) * (ctrl.maxShakeOffset * shake);
            ctrl.shakeAngleRadians = glm::radians(ctrl.maxShakeAngleDegrees) * shake * na;
            ctrl.trauma = std::max(0.0f, ctrl.trauma - std::max(0.0f, ctrl.traumaDecay) * dt);
            if (ctrl.trauma <= 0.0f) {
                ctrl.shakeOffset = glm::vec2(0.0f);
                ctrl.shakeAngleRadians = 0.0f;
            }
        } else {
            ctrl.shakeOffset = glm::vec2(0.0f);
            ctrl.shakeAngleRadians = 0.0f;
        }
    }
}

void Scene::UpdateCamera3D(float dt, const PhysicsWorld3D* physics) {
    if (dt <= 0.0f) {
        return;
    }
    const auto dampAngle = [dt](float current, float desired, float smooth) {
        float delta = std::fmod(desired - current, 360.0f);
        if (delta > 180.0f) {
            delta -= 360.0f;
        }
        if (delta < -180.0f) {
            delta += 360.0f;
        }
        if (smooth <= 0.0f) {
            return current + delta;
        }
        const float alpha = 1.0f - std::exp(-dt / smooth);
        return current + delta * alpha;
    };

    for (Entity& entity : m_Entities) {
        if (!entity.camera3D || !entity.transform || !IsActiveInHierarchy(entity.id)) {
            continue;
        }
        Camera3DControllerComponent& ctrl = *entity.camera3D;
        const float pitchMin = std::min(ctrl.minPitchDegrees, ctrl.maxPitchDegrees);
        const float pitchMax = std::max(ctrl.minPitchDegrees, ctrl.maxPitchDegrees);
        const float distanceMin = std::min(ctrl.minDistance, ctrl.maxDistance);
        const float distanceMax = std::max(ctrl.minDistance, ctrl.maxDistance);
        ctrl.pitchDegrees = std::clamp(ctrl.pitchDegrees, pitchMin, pitchMax);
        ctrl.distance = std::clamp(ctrl.distance, distanceMin, distanceMax);

        const bool look = ctrl.mouseLook &&
            (m_Pointer.captured ||
             (m_Pointer.over &&
              (ctrl.mode == Camera3DMode::FirstPerson || !ctrl.requireRightMouse || m_Pointer.right)));
        if (look) {
            ctrl.yawDegrees += m_Pointer.mouseDelta.x * ctrl.mouseSensitivity;
            ctrl.pitchDegrees = std::clamp(ctrl.pitchDegrees + m_Pointer.mouseDelta.y * ctrl.mouseSensitivity, pitchMin, pitchMax);
        }
        if (ctrl.mode == Camera3DMode::ThirdPerson && m_Pointer.over && m_Pointer.scrollY != 0.0f) {
            ctrl.distance = std::clamp(ctrl.distance - m_Pointer.scrollY * ctrl.zoomStep, distanceMin, distanceMax);
        }

        glm::vec3 pivot = ctrl.smoothedPivot;
        if (ctrl.target != kNullEntity) {
            const Entity* target = Find(ctrl.target);
            if (target != nullptr && IsActiveInHierarchy(target->id)) {
                const WorldTransform targetWorld = GetWorldTransform(target->id);
                const glm::vec3 offset = ctrl.mode == Camera3DMode::FirstPerson ? ctrl.eyeOffset : ctrl.pivotOffset;
                pivot = targetWorld.position + targetWorld.rotation * offset;
            }
        } else if (!ctrl.hasPose) {
            pivot = GetWorldTransform(entity.id).position;
        }

        if (!ctrl.hasPose) {
            ctrl.smoothedPivot = pivot;
            ctrl.smoothedYaw = ctrl.yawDegrees;
            ctrl.smoothedPitch = ctrl.pitchDegrees;
            ctrl.currentDistance = ctrl.distance;
            ctrl.hasPose = true;
        } else {
            const float positionAlpha = ctrl.positionSmoothTime <= 0.0f ? 1.0f : 1.0f - std::exp(-dt / ctrl.positionSmoothTime);
            ctrl.smoothedPivot = glm::mix(ctrl.smoothedPivot, pivot, positionAlpha);
            ctrl.smoothedYaw = dampAngle(ctrl.smoothedYaw, ctrl.yawDegrees, ctrl.rotationSmoothTime);
            ctrl.smoothedPitch = dampAngle(ctrl.smoothedPitch, ctrl.pitchDegrees, ctrl.rotationSmoothTime);
        }

        const glm::quat lookRotation = glm::angleAxis(glm::radians(ctrl.smoothedYaw), glm::vec3(0.0f, 1.0f, 0.0f)) *
            glm::angleAxis(glm::radians(-ctrl.smoothedPitch), glm::vec3(1.0f, 0.0f, 0.0f));
        const glm::vec3 forward = lookRotation * glm::vec3(0.0f, 0.0f, -1.0f);

        float desiredDistance = ctrl.distance;
        if (ctrl.mode == Camera3DMode::ThirdPerson && ctrl.collisionPullback && physics != nullptr) {
            const glm::vec3 translation = -forward * ctrl.distance;
            const float length = glm::length(translation);
            if (length > 1.0e-4f) {
                const PhysicsWorld3D::RayHit hit = physics->SphereCast(
                    ctrl.smoothedPivot,
                    std::max(ctrl.collisionRadius, 0.0f),
                    translation,
                    ctrl.collisionMask);
                if (hit.hit) {
                    const float allowed = std::max(0.05f, hit.fraction * length - std::max(ctrl.collisionRadius, 0.0f));
                    desiredDistance = std::min(ctrl.distance, allowed);
                }
            }
        }
        const float distanceAlpha = ctrl.positionSmoothTime <= 0.0f ? 1.0f : 1.0f - std::exp(-dt / ctrl.positionSmoothTime);
        ctrl.currentDistance = glm::mix(ctrl.currentDistance, desiredDistance, distanceAlpha);

        glm::vec3 position = ctrl.smoothedPivot;
        if (ctrl.mode == Camera3DMode::ThirdPerson) {
            position = ctrl.smoothedPivot - forward * ctrl.currentDistance;
        }
        const glm::mat4 world = glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(lookRotation);
        SetWorldTransform(entity.id, world);

        if (ctrl.trauma > 0.0f) {
            ctrl.shakeTime += dt;
            const float shake = ctrl.trauma * ctrl.trauma;
            const float t = ctrl.shakeTime * std::max(0.0f, ctrl.shakeFrequency);
            const float nx = std::sin(t * 1.0f) * 0.6f + std::sin(t * 2.37f + 1.3f) * 0.4f;
            const float ny = std::cos(t * 1.13f + 0.7f) * 0.6f + std::sin(t * 2.71f + 2.1f) * 0.4f;
            const float nz = std::sin(t * 1.67f + 0.4f) * 0.6f + std::cos(t * 2.11f + 1.7f) * 0.4f;
            const float na = std::sin(t * 1.41f + 3.1f) * 0.6f + std::cos(t * 2.19f + 0.5f) * 0.4f;
            ctrl.shakeOffset = glm::vec3(nx, ny, nz) * (ctrl.maxShakeOffset * shake);
            ctrl.shakeEuler = glm::vec3(na, nz, nx) * (glm::radians(ctrl.maxShakeAngleDegrees) * shake);
            ctrl.trauma = std::max(0.0f, ctrl.trauma - std::max(0.0f, ctrl.traumaDecay) * dt);
            if (ctrl.trauma <= 0.0f) {
                ctrl.shakeOffset = glm::vec3(0.0f);
                ctrl.shakeEuler = glm::vec3(0.0f);
            }
        } else {
            ctrl.shakeOffset = glm::vec3(0.0f);
            ctrl.shakeEuler = glm::vec3(0.0f);
        }
    }
}
}  // namespace hyko
