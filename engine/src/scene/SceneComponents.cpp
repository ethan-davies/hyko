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
bool Scene::AddComponent(EntityId id, ComponentType type) {
    Entity* entity = Find(id);
    if (entity == nullptr) {
        return false;
    }

    switch (type) {
    case ComponentType::Transform:
        if (entity->transform) {
            return false;
        }
        entity->transform = TransformComponent{};
        return true;
    case ComponentType::Sprite:
        if (entity->sprite) {
            return false;
        }
        entity->sprite = SpriteComponent{};
        return true;
    case ComponentType::Shape:
        if (entity->shape) {
            return false;
        }
        entity->shape = ShapeComponent{};
        return true;
    case ComponentType::Tilemap: {
        if (entity->tilemap) {
            return false;
        }
        TilemapComponent map;
        map.cells.assign(static_cast<std::size_t>(map.columns * map.rows), -1);
        entity->tilemap = std::move(map);
        return true;
    }
    case ComponentType::BoxCollider:
        if (entity->collider) {
            return false;
        }
        entity->collider = BoxColliderComponent{};
        return true;
    case ComponentType::CircleCollider2D:
        if (entity->circleCollider) {
            return false;
        }
        entity->circleCollider = CircleCollider2DComponent{};
        return true;
    case ComponentType::CapsuleCollider2D:
        if (entity->capsuleCollider) {
            return false;
        }
        entity->capsuleCollider = CapsuleCollider2DComponent{};
        return true;
    case ComponentType::PolygonCollider2D:
        if (entity->polygonCollider) {
            return false;
        }
        entity->polygonCollider = PolygonCollider2DComponent{};
        return true;
    case ComponentType::Joint2D:
        if (entity->joint2D) {
            return false;
        }
        entity->joint2D = Joint2DComponent{};
        return true;
    case ComponentType::Rigidbody:
        if (entity->rigidbody) {
            return false;
        }
        entity->rigidbody = RigidbodyComponent{};
        return true;
    case ComponentType::Animator:
        if (entity->animator) {
            return false;
        }
        entity->animator = DefaultAnimator();
        return true;
    case ComponentType::Ui:
        if (entity->ui) {
            return false;
        }
        entity->ui = UiComponent{};
        return true;
    case ComponentType::Camera:
        if (entity->camera) {
            return false;
        }
        entity->camera = CameraComponent{};
        return true;
    case ComponentType::ParticleEmitter:
        if (entity->particles) {
            return false;
        }
        entity->particles = ParticleEmitterComponent{};
        return true;
    case ComponentType::Mesh:
        if (entity->mesh) {
            return false;
        }
        entity->mesh = MeshComponent{};
        return true;
    case ComponentType::Material:
        if (entity->material) {
            return false;
        }
        entity->material = MaterialComponent{};
        return true;
    case ComponentType::AudioSource:
        if (entity->audioSource) {
            return false;
        }
        entity->audioSource = AudioSourceComponent{};
        return true;
    case ComponentType::Camera2DController:
        if (entity->camera2D) {
            return false;
        }
        entity->camera2D = Camera2DControllerComponent{};
        return true;
    case ComponentType::Light2D:
        if (entity->light2D) {
            return false;
        }
        entity->light2D = Light2DComponent{};
        return true;
    case ComponentType::ShadowCaster2D:
        if (entity->shadowCaster2D) {
            return false;
        }
        entity->shadowCaster2D = ShadowCaster2DComponent{};
        return true;
    case ComponentType::BoxCollider3D:
        if (entity->boxCollider3D) {
            return false;
        }
        entity->boxCollider3D = BoxCollider3DComponent{};
        return true;
    case ComponentType::SphereCollider3D:
        if (entity->sphereCollider3D) {
            return false;
        }
        entity->sphereCollider3D = SphereCollider3DComponent{};
        return true;
    case ComponentType::CapsuleCollider3D:
        if (entity->capsuleCollider3D) {
            return false;
        }
        entity->capsuleCollider3D = CapsuleCollider3DComponent{};
        return true;
    case ComponentType::ConvexHullCollider3D:
        if (entity->convexHullCollider3D) {
            return false;
        }
        entity->convexHullCollider3D = ConvexHullCollider3DComponent{};
        return true;
    case ComponentType::MeshCollider3D:
        if (entity->meshCollider3D) {
            return false;
        }
        entity->meshCollider3D = MeshCollider3DComponent{};
        return true;
    case ComponentType::Rigidbody3D:
        if (entity->rigidbody3D) {
            return false;
        }
        entity->rigidbody3D = Rigidbody3DComponent{};
        return true;
    case ComponentType::Joint3D:
        if (entity->joint3D) {
            return false;
        }
        entity->joint3D = Joint3DComponent{};
        return true;
    case ComponentType::CharacterController3D:
        if (entity->character3D) {
            return false;
        }
        entity->character3D = CharacterController3DComponent{};
        return true;
    case ComponentType::Light3D:
        if (entity->light3D) {
            return false;
        }
        entity->light3D = Light3DComponent{};
        return true;
    case ComponentType::Skybox:
        if (entity->skybox) {
            return false;
        }
        entity->skybox = SkyboxComponent{};
        return true;
    case ComponentType::Camera3DController:
        if (entity->camera3D) {
            return false;
        }
        entity->camera3D = Camera3DControllerComponent{};
        return true;
    case ComponentType::Text:
        if (entity->text) {
            return false;
        }
        entity->text = TextComponent{};
        return true;
    case ComponentType::NavAgent2D:
        if (entity->navAgent2D) {
            return false;
        }
        entity->navAgent2D = NavAgent2DComponent{};
        return true;
    case ComponentType::NavAgent3D:
        if (entity->navAgent3D) {
            return false;
        }
        entity->navAgent3D = NavAgent3DComponent{};
        return true;
    case ComponentType::OffMeshLink3D:
        if (entity->offMeshLink3D) {
            return false;
        }
        entity->offMeshLink3D = OffMeshLink3DComponent{};
        return true;
    case ComponentType::TwoBoneIk:
        if (entity->twoBoneIk) {
            return false;
        }
        entity->twoBoneIk = TwoBoneIkComponent{};
        return true;
    case ComponentType::LookAtIk:
        if (entity->lookAtIk) {
            return false;
        }
        entity->lookAtIk = LookAtIkComponent{};
        return true;
    }
    return false;
}

bool Scene::RemoveComponent(EntityId id, ComponentType type) {
    Entity* entity = Find(id);
    if (entity == nullptr) {
        return false;
    }

    switch (type) {
    case ComponentType::Transform:
        // Every entity keeps a transform. Position, rotation, and scale are not optional.
        return false;
    case ComponentType::Sprite:
        if (!entity->sprite) {
            return false;
        }
        entity->sprite.reset();
        return true;
    case ComponentType::Shape:
        if (!entity->shape) {
            return false;
        }
        entity->shape.reset();
        return true;
    case ComponentType::Tilemap:
        if (!entity->tilemap) {
            return false;
        }
        entity->tilemap.reset();
        return true;
    case ComponentType::BoxCollider:
        if (!entity->collider) {
            return false;
        }
        entity->collider.reset();
        return true;
    case ComponentType::CircleCollider2D:
        if (!entity->circleCollider) {
            return false;
        }
        entity->circleCollider.reset();
        return true;
    case ComponentType::CapsuleCollider2D:
        if (!entity->capsuleCollider) {
            return false;
        }
        entity->capsuleCollider.reset();
        return true;
    case ComponentType::PolygonCollider2D:
        if (!entity->polygonCollider) {
            return false;
        }
        entity->polygonCollider.reset();
        return true;
    case ComponentType::Joint2D:
        if (!entity->joint2D) {
            return false;
        }
        entity->joint2D.reset();
        return true;
    case ComponentType::Rigidbody:
        if (!entity->rigidbody) {
            return false;
        }
        entity->rigidbody.reset();
        return true;
    case ComponentType::Animator:
        if (!entity->animator) {
            return false;
        }
        entity->animator.reset();
        return true;
    case ComponentType::Ui:
        if (!entity->ui) {
            return false;
        }
        entity->ui.reset();
        if (m_UiFocus == id) {
            m_UiFocus = kNullEntity;
        }
        return true;
    case ComponentType::Camera:
        if (!entity->camera) {
            return false;
        }
        entity->camera.reset();
        return true;
    case ComponentType::ParticleEmitter:
        if (!entity->particles) {
            return false;
        }
        entity->particles.reset();
        m_ParticlePools.erase(id);
        return true;
    case ComponentType::Mesh:
        if (!entity->mesh) {
            return false;
        }
        entity->mesh.reset();
        return true;
    case ComponentType::Material:
        if (!entity->material) {
            return false;
        }
        entity->material.reset();
        return true;
    case ComponentType::AudioSource:
        if (!entity->audioSource) {
            return false;
        }
        entity->audioSource.reset();
        return true;
    case ComponentType::Camera2DController:
        if (!entity->camera2D) {
            return false;
        }
        entity->camera2D.reset();
        return true;
    case ComponentType::Light2D:
        if (!entity->light2D) {
            return false;
        }
        entity->light2D.reset();
        return true;
    case ComponentType::ShadowCaster2D:
        if (!entity->shadowCaster2D) {
            return false;
        }
        entity->shadowCaster2D.reset();
        return true;
    case ComponentType::BoxCollider3D:
        if (!entity->boxCollider3D) {
            return false;
        }
        entity->boxCollider3D.reset();
        return true;
    case ComponentType::SphereCollider3D:
        if (!entity->sphereCollider3D) {
            return false;
        }
        entity->sphereCollider3D.reset();
        return true;
    case ComponentType::CapsuleCollider3D:
        if (!entity->capsuleCollider3D) {
            return false;
        }
        entity->capsuleCollider3D.reset();
        return true;
    case ComponentType::ConvexHullCollider3D:
        if (!entity->convexHullCollider3D) {
            return false;
        }
        entity->convexHullCollider3D.reset();
        return true;
    case ComponentType::MeshCollider3D:
        if (!entity->meshCollider3D) {
            return false;
        }
        entity->meshCollider3D.reset();
        return true;
    case ComponentType::Rigidbody3D:
        if (!entity->rigidbody3D) {
            return false;
        }
        entity->rigidbody3D.reset();
        return true;
    case ComponentType::Joint3D:
        if (!entity->joint3D) {
            return false;
        }
        entity->joint3D.reset();
        return true;
    case ComponentType::CharacterController3D:
        if (!entity->character3D) {
            return false;
        }
        entity->character3D.reset();
        return true;
    case ComponentType::Light3D:
        if (!entity->light3D) {
            return false;
        }
        entity->light3D.reset();
        return true;
    case ComponentType::Skybox:
        if (!entity->skybox) {
            return false;
        }
        entity->skybox.reset();
        return true;
    case ComponentType::Camera3DController:
        if (!entity->camera3D) {
            return false;
        }
        entity->camera3D.reset();
        return true;
    case ComponentType::Text:
        if (!entity->text) {
            return false;
        }
        entity->text.reset();
        return true;
    case ComponentType::NavAgent2D:
        if (!entity->navAgent2D) {
            return false;
        }
        entity->navAgent2D.reset();
        return true;
    case ComponentType::NavAgent3D:
        if (!entity->navAgent3D) {
            return false;
        }
        entity->navAgent3D.reset();
        return true;
    case ComponentType::OffMeshLink3D:
        if (!entity->offMeshLink3D) {
            return false;
        }
        entity->offMeshLink3D.reset();
        return true;
    case ComponentType::TwoBoneIk:
        if (!entity->twoBoneIk) {
            return false;
        }
        entity->twoBoneIk.reset();
        return true;
    case ComponentType::LookAtIk:
        if (!entity->lookAtIk) {
            return false;
        }
        entity->lookAtIk.reset();
        return true;
    }
    return false;
}

bool Scene::AddScript(EntityId id, ScriptComponent script) {
    Entity* entity = Find(id);
    if (entity == nullptr || script.behavior.empty()) {
        return false;
    }
    for (const ScriptComponent& existing : entity->scripts) {
        if (existing.behavior == script.behavior) {
            return false;
        }
    }
    entity->scripts.push_back(std::move(script));
    return true;
}

bool Scene::RemoveScript(EntityId id, std::string_view behavior) {
    Entity* entity = Find(id);
    if (entity == nullptr) {
        return false;
    }
    const auto it = std::remove_if(entity->scripts.begin(), entity->scripts.end(), [&](const ScriptComponent& script) {
        return script.behavior == behavior;
    });
    if (it == entity->scripts.end()) {
        return false;
    }
    entity->scripts.erase(it, entity->scripts.end());
    return true;
}
}  // namespace hyko
