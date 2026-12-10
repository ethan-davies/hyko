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

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat3x3.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <string_view>
#include <utility>

namespace hyko {
namespace {

constexpr int kMinMapSize = 1;
constexpr int kMaxMapSize = 256;

glm::mat4 LocalMatrix(const TransformComponent& transform) {
    return glm::translate(glm::mat4(1.0f), transform.position) * glm::mat4_cast(transform.rotation) *
        glm::scale(glm::mat4(1.0f), transform.scale);
}

void DecomposeTransform(const glm::mat4& matrix, glm::vec3& position, glm::quat& rotation, glm::vec3& scale) {
    position = glm::vec3(matrix[3]);
    glm::vec3 x(matrix[0]);
    glm::vec3 y(matrix[1]);
    glm::vec3 z(matrix[2]);
    scale.x = glm::length(x);
    scale.y = glm::length(y);
    scale.z = glm::length(z);
    constexpr float kEpsilon = 1.0e-8f;
    if (scale.x > kEpsilon) {
        x /= scale.x;
    } else {
        x = glm::vec3(1.0f, 0.0f, 0.0f);
    }
    if (scale.y > kEpsilon) {
        y /= scale.y;
    } else {
        y = glm::vec3(0.0f, 1.0f, 0.0f);
    }
    if (scale.z > kEpsilon) {
        z /= scale.z;
    } else {
        z = glm::vec3(0.0f, 0.0f, 1.0f);
    }
    if (glm::determinant(glm::mat3(x, y, z)) < 0.0f) {
        scale.x = -scale.x;
        x = -x;
    }
    rotation = glm::normalize(glm::quat_cast(glm::mat3(x, y, z)));
}

glm::vec2 TransformPoint(const Scene::WorldTransform& transform, const glm::vec2& local) {
    const glm::vec4 world = transform.matrix * glm::vec4(local.x, local.y, 0.0f, 1.0f);
    return glm::vec2(world.x, world.y);
}

glm::vec2 XY(const glm::vec3& value) {
    return glm::vec2(value.x, value.y);
}

glm::vec3 ParticleWorldPosition(const Scene::WorldTransform& world, const glm::vec3& position, bool localSpace) {
    if (!localSpace) {
        return position;
    }
    return glm::vec3(world.matrix * glm::vec4(position, 1.0f));
}

glm::vec3 ParticleWorldVelocity(const Scene::WorldTransform& world, const glm::vec3& velocity, bool localSpace) {
    if (!localSpace) {
        return velocity;
    }
    return world.rotation * velocity;
}

bool ParticleAlive(float age, float lifetime) {
    return age >= 0.0f && lifetime > 0.0f;
}

int LayerByName(const std::vector<SortingLayer>& layers, const std::string& name) {
    for (int index = 0; index < static_cast<int>(layers.size()); ++index) {
        if (layers[static_cast<std::size_t>(index)].name == name) {
            return index;
        }
    }
    return -1;
}

bool LayerHidden(std::span<const std::string> hidden, const std::string& name) {
    return std::find(hidden.begin(), hidden.end(), name) != hidden.end();
}

}  // namespace

void TilemapComponent::Resize(int newColumns, int newRows) {
    newColumns = std::clamp(newColumns, kMinMapSize, kMaxMapSize);
    newRows = std::clamp(newRows, kMinMapSize, kMaxMapSize);
    if (newColumns == columns && newRows == rows &&
        static_cast<int>(cells.size()) == columns * rows) {
        if (!terrain.empty() && terrain.size() != cells.size()) {
            terrain.resize(cells.size(), -1);
        }
        return;
    }

    std::vector<int> next(static_cast<std::size_t>(newColumns * newRows), -1);
    const bool keepTerrain = !terrain.empty();
    std::vector<int> nextTerrain;
    if (keepTerrain) {
        nextTerrain.assign(static_cast<std::size_t>(newColumns * newRows), -1);
    }
    const int copyColumns = std::min(columns, newColumns);
    const int copyRows = std::min(rows, newRows);
    for (int y = 0; y < copyRows; ++y) {
        for (int x = 0; x < copyColumns; ++x) {
            const std::size_t source = static_cast<std::size_t>(y * columns + x);
            const std::size_t dest = static_cast<std::size_t>(y * newColumns + x);
            if (source < cells.size()) {
                next[dest] = cells[source];
            }
            if (keepTerrain && source < terrain.size()) {
                nextTerrain[dest] = terrain[source];
            }
        }
    }

    columns = newColumns;
    rows = newRows;
    cells = std::move(next);
    if (keepTerrain) {
        terrain = std::move(nextTerrain);
    }
}

int TilemapComponent::Get(int x, int y) const {
    if (x < 0 || y < 0 || x >= columns || y >= rows) {
        return -1;
    }
    const std::size_t index = static_cast<std::size_t>(y * columns + x);
    if (index >= cells.size()) {
        return -1;
    }
    return cells[index];
}

void TilemapComponent::Set(int x, int y, int frame) {
    if (x < 0 || y < 0 || x >= columns || y >= rows) {
        return;
    }
    const std::size_t index = static_cast<std::size_t>(y * columns + x);
    if (index >= cells.size()) {
        return;
    }
    cells[index] = frame;
    if (index < terrain.size()) {
        terrain[index] = -1;
    }
}

int TilemapComponent::TerrainAt(int x, int y) const {
    if (x < 0 || y < 0 || x >= columns || y >= rows) {
        return -1;
    }
    const std::size_t index = static_cast<std::size_t>(y * columns + x);
    if (index >= terrain.size()) {
        return -1;
    }
    return terrain[index];
}

void TilemapComponent::SetTerrainAt(int x, int y, int terrainId) {
    if (x < 0 || y < 0 || x >= columns || y >= rows) {
        return;
    }
    const std::size_t count = static_cast<std::size_t>(columns * rows);
    if (terrain.size() != count) {
        std::vector<int> next(count, -1);
        const std::size_t copy = std::min(terrain.size(), next.size());
        std::copy_n(terrain.begin(), copy, next.begin());
        terrain = std::move(next);
    }
    terrain[static_cast<std::size_t>(y * columns + x)] = terrainId;
}

void Scene::RebuildEntityIndex() {
    m_EntityIndex.clear();
    m_EntityIndex.reserve(m_Entities.size());
    for (std::size_t index = 0; index < m_Entities.size(); ++index) {
        m_EntityIndex.emplace(m_Entities[index].id, index);
    }
}

EntityId Scene::CreateEntity(std::string name, EntityId parent) {
    if (name.empty()) {
        name = "Entity";
    }
    if (parent != kNullEntity && Find(parent) == nullptr) {
        parent = kNullEntity;
    }

    Entity entity;
    entity.id = m_NextId++;
    entity.parent = parent;
    entity.name = std::move(name);
    entity.transform = TransformComponent{};
    const EntityId id = entity.id;
    m_EntityIndex.emplace(id, m_Entities.size());
    m_Entities.push_back(std::move(entity));
    return id;
}

void Scene::DestroyEntity(EntityId id) {
    if (Find(id) == nullptr) {
        return;
    }

    std::vector<EntityId> removeIds;
    CollectDescendants(id, removeIds);
    m_Entities.erase(
        std::remove_if(
            m_Entities.begin(),
            m_Entities.end(),
            [&](const Entity& entity) {
                return std::find(removeIds.begin(), removeIds.end(), entity.id) != removeIds.end();
            }),
        m_Entities.end());
    RebuildEntityIndex();
}

bool Scene::Rename(EntityId id, std::string name) {
    Entity* entity = Find(id);
    if (entity == nullptr || name.empty()) {
        return false;
    }
    entity->name = std::move(name);
    return true;
}

bool Scene::SetActive(EntityId id, bool active) {
    Entity* entity = Find(id);
    if (entity == nullptr) {
        return false;
    }
    entity->active = active;
    return true;
}

bool Scene::IsActiveInHierarchy(EntityId id) const {
    const Entity* current = Find(id);
    if (current == nullptr) {
        return false;
    }
    int guard = 0;
    while (current != nullptr && guard < 64) {
        if (!current->active) {
            return false;
        }
        if (current->parent == kNullEntity) {
            break;
        }
        current = Find(current->parent);
        ++guard;
    }
    return true;
}

bool Scene::SetTag(EntityId id, std::string tag) {
    Entity* entity = Find(id);
    if (entity == nullptr) {
        return false;
    }
    entity->tag = std::move(tag);
    return true;
}

bool Scene::HasTag(EntityId id, std::string_view tag) const {
    const Entity* entity = Find(id);
    if (entity == nullptr || tag.empty()) {
        return false;
    }
    return entity->tag == tag;
}

std::vector<EntityId> Scene::FindByTag(std::string_view tag) const {
    std::vector<EntityId> result;
    if (tag.empty()) {
        return result;
    }
    for (const Entity& entity : m_Entities) {
        if (entity.tag == tag) {
            result.push_back(entity.id);
        }
    }
    return result;
}

bool Scene::CanReparent(EntityId id, EntityId newParent) const {
    if (Find(id) == nullptr) {
        return false;
    }
    if (newParent != kNullEntity && Find(newParent) == nullptr) {
        return false;
    }
    return !IsInSubtree(newParent, id);
}

bool Scene::Reparent(EntityId id, EntityId newParent) {
    Entity* entity = Find(id);
    if (entity == nullptr || !CanReparent(id, newParent)) {
        return false;
    }
    entity->parent = newParent;
    return true;
}

bool Scene::MoveBefore(EntityId id, EntityId sibling) {
    if (id == kNullEntity || sibling == kNullEntity || id == sibling) {
        return false;
    }
    const Entity* target = Find(sibling);
    if (target == nullptr || !CanReparent(id, target->parent)) {
        return false;
    }

    const EntityId newParent = target->parent;
    const auto fromIt = m_EntityIndex.find(id);
    if (fromIt == m_EntityIndex.end()) {
        return false;
    }
    const std::size_t from = fromIt->second;
    Entity moved = std::move(m_Entities[from]);
    m_Entities.erase(m_Entities.begin() + static_cast<std::ptrdiff_t>(from));

    std::size_t insertAt = m_Entities.size();
    for (std::size_t index = 0; index < m_Entities.size(); ++index) {
        if (m_Entities[index].id == sibling) {
            insertAt = index;
            break;
        }
    }
    moved.parent = newParent;
    m_Entities.insert(m_Entities.begin() + static_cast<std::ptrdiff_t>(insertAt), std::move(moved));
    RebuildEntityIndex();
    return true;
}

bool Scene::MoveAfter(EntityId id, EntityId sibling) {
    if (id == kNullEntity || sibling == kNullEntity || id == sibling) {
        return false;
    }
    const Entity* target = Find(sibling);
    if (target == nullptr || !CanReparent(id, target->parent)) {
        return false;
    }

    const EntityId newParent = target->parent;
    EntityId next = kNullEntity;
    bool seen = false;
    for (const Entity& entity : m_Entities) {
        if (entity.parent != newParent) {
            continue;
        }
        if (seen) {
            next = entity.id;
            break;
        }
        if (entity.id == sibling) {
            seen = true;
        }
    }

    if (next == id) {
        return true;
    }
    if (next != kNullEntity) {
        return MoveBefore(id, next);
    }
    return MoveToEnd(id, newParent);
}

bool Scene::MoveToEnd(EntityId id, EntityId parent) {
    if (!CanReparent(id, parent)) {
        return false;
    }

    const auto fromIt = m_EntityIndex.find(id);
    if (fromIt == m_EntityIndex.end()) {
        return false;
    }
    const std::size_t from = fromIt->second;
    Entity moved = std::move(m_Entities[from]);
    m_Entities.erase(m_Entities.begin() + static_cast<std::ptrdiff_t>(from));

    std::size_t insertAt = m_Entities.size();
    for (std::size_t index = 0; index < m_Entities.size(); ++index) {
        if (m_Entities[index].parent == parent) {
            insertAt = index + 1;
        }
    }
    moved.parent = parent;
    m_Entities.insert(m_Entities.begin() + static_cast<std::ptrdiff_t>(insertAt), std::move(moved));
    RebuildEntityIndex();
    return true;
}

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

void Scene::Reset(std::vector<Entity> entities, EntityId nextId) {
    EntityId highest = 0;
    for (const Entity& entity : entities) {
        highest = std::max(highest, entity.id);
    }
    m_Entities = std::move(entities);
    RebuildEntityIndex();
    m_Layers.clear();
    m_Layers.push_back(SortingLayer{"Default"});
    m_NextId = std::max(nextId, highest + 1);
    if (m_NextId == kNullEntity) {
        m_NextId = 1;
    }
    m_Pointer = {};
    m_ParticlePools.clear();
}

bool Scene::SetPersistent(EntityId id, bool persistent) {
    Entity* entity = Find(id);
    if (entity == nullptr) {
        return false;
    }
    entity->persistent = persistent;
    return true;
}

void Scene::ReplaceKeepingPersistent(Scene incoming) {
    // Find every entity that persists: all entities marked persistent, plus
    // their descendants.
    std::vector<EntityId> keepList;
    keepList.reserve(m_Entities.size());
    for (const Entity& entity : m_Entities) {
        if (!entity.persistent) {
            continue;
        }
        CollectDescendants(entity.id, keepList);
    }

    std::unordered_set<EntityId> keepSet;
    keepSet.reserve(keepList.size());
    for (EntityId id : keepList) {
        keepSet.insert(id);
    }

    EntityId highestKept = 0;
    for (EntityId id : keepSet) {
        highestKept = std::max(highestKept, id);
    }

    // Remap every id in the incoming scene to avoid collisions above the
    // kept range.
    EntityId nextId = std::max(static_cast<EntityId>(1), highestKept + 1);
    std::unordered_map<EntityId, EntityId> remap;
    remap.reserve(incoming.m_Entities.size());
    for (const Entity& entity : incoming.m_Entities) {
        remap.emplace(entity.id, nextId);
        ++nextId;
    }

    std::vector<Entity> result;
    result.reserve(keepList.size() + incoming.m_Entities.size());

    // Keep entities from the current scene in their original order. If a kept
    // entity's parent is not kept, attach it to the root.
    for (const Entity& entity : m_Entities) {
        if (!keepSet.contains(entity.id)) {
            continue;
        }
        Entity kept = entity;
        if (!keepSet.contains(kept.parent)) {
            kept.parent = kNullEntity;
        }
        result.push_back(std::move(kept));
    }

    // Append the incoming scene, remapping ids and script-referenced entity
    // ids.
    for (Entity& entity : incoming.m_Entities) {
        const auto it = remap.find(entity.id);
        if (it == remap.end()) {
            continue;
        }
        entity.id = it->second;
        if (entity.parent != kNullEntity) {
            const auto pit = remap.find(entity.parent);
            entity.parent = pit != remap.end() ? pit->second : kNullEntity;
        }

        for (ScriptComponent& script : entity.scripts) {
            for (ScriptField& field : script.fields) {
                if (field.type != ScriptFieldType::Entity || field.entity == kNullEntity) {
                    continue;
                }
                const auto fit = remap.find(field.entity);
                field.entity = fit != remap.end() ? fit->second : kNullEntity;
            }
        }

        result.push_back(std::move(entity));
    }

    // Keep existing layer definitions, and add any missing ones from the
    // incoming scene.
    std::vector<SortingLayer> layers = m_Layers;
    for (const SortingLayer& layer : incoming.m_Layers) {
        if (layer.name.empty() || LayerByName(layers, layer.name) >= 0) {
            continue;
        }
        layers.push_back(layer);
    }
    if (layers.empty()) {
        layers.push_back(SortingLayer{"Default"});
    }

    m_Entities = std::move(result);
    RebuildEntityIndex();
    m_Layers = std::move(layers);
    m_PostProcess = incoming.m_PostProcess;
    m_NextId = nextId;
    if (m_NextId == kNullEntity) {
        m_NextId = 1;
    }
    m_Pointer = {};
    m_ParticlePools.clear();
}

void Scene::SetLayers(std::vector<SortingLayer> layers) {
    std::vector<SortingLayer> unique;
    for (SortingLayer& layer : layers) {
        if (layer.name.empty() || LayerByName(unique, layer.name) >= 0) {
            continue;
        }
        unique.push_back(std::move(layer));
    }
    if (unique.empty()) {
        unique.push_back(SortingLayer{"Default"});
    }
    m_Layers = std::move(unique);
}

bool Scene::AddLayer(const std::string& name) {
    if (name.empty() || LayerByName(m_Layers, name) >= 0) {
        return false;
    }
    m_Layers.push_back(SortingLayer{name, false});
    return true;
}

bool Scene::RenameLayer(const std::string& from, const std::string& to) {
    const int index = LayerByName(m_Layers, from);
    if (index < 0 || to.empty()) {
        return false;
    }
    if (to != from && LayerByName(m_Layers, to) >= 0) {
        return false;
    }
    m_Layers[static_cast<std::size_t>(index)].name = to;
    for (Entity& entity : m_Entities) {
        if (entity.sprite && entity.sprite->sortingLayer == from) {
            entity.sprite->sortingLayer = to;
        }
        if (entity.shape && entity.shape->sortingLayer == from) {
            entity.shape->sortingLayer = to;
        }
        if (entity.tilemap && entity.tilemap->sortingLayer == from) {
            entity.tilemap->sortingLayer = to;
        }
        if (entity.particles && entity.particles->sortingLayer == from) {
            entity.particles->sortingLayer = to;
        }
        if (entity.text && entity.text->sortingLayer == from) {
            entity.text->sortingLayer = to;
        }
    }
    return true;
}

bool Scene::RemoveLayer(const std::string& name) {
    if (name == "Default" || m_Layers.size() <= 1 || LayerInUse(name)) {
        return false;
    }
    const int index = LayerByName(m_Layers, name);
    if (index < 0) {
        return false;
    }
    m_Layers.erase(m_Layers.begin() + index);
    return true;
}

bool Scene::MoveLayer(int fromIndex, int toIndex) {
    if (fromIndex < 0 || toIndex < 0 || fromIndex >= static_cast<int>(m_Layers.size()) ||
        toIndex >= static_cast<int>(m_Layers.size()) || fromIndex == toIndex) {
        return false;
    }
    SortingLayer layer = std::move(m_Layers[static_cast<std::size_t>(fromIndex)]);
    m_Layers.erase(m_Layers.begin() + fromIndex);
    m_Layers.insert(m_Layers.begin() + toIndex, std::move(layer));
    return true;
}

bool Scene::SetLayerYSort(const std::string& name, bool ySort) {
    const int index = LayerByName(m_Layers, name);
    if (index < 0) {
        return false;
    }
    m_Layers[static_cast<std::size_t>(index)].ySort = ySort;
    return true;
}

bool Scene::LayerYSort(const std::string& name) const {
    const int index = LayerByName(m_Layers, name);
    if (index < 0) {
        return false;
    }
    return m_Layers[static_cast<std::size_t>(index)].ySort;
}

int Scene::LayerIndex(const std::string& name) const {
    const int index = LayerByName(m_Layers, name);
    return index < 0 ? 0 : index;
}

bool Scene::LayerInUse(const std::string& name) const {
    for (const Entity& entity : m_Entities) {
        if (entity.sprite && entity.sprite->sortingLayer == name) {
            return true;
        }
        if (entity.shape && entity.shape->sortingLayer == name) {
            return true;
        }
        if (entity.tilemap && entity.tilemap->sortingLayer == name) {
            return true;
        }
        if (entity.particles && entity.particles->sortingLayer == name) {
            return true;
        }
        if (entity.text && entity.text->sortingLayer == name) {
            return true;
        }
    }
    return false;
}

namespace {

bool SameSubTexture(const SubTexture& a, const SubTexture& b) {
    return a.texture == b.texture && a.uvMin == b.uvMin && a.uvMax == b.uvMax;
}

bool SameSprite(const SpriteComponent& a, const SpriteComponent& b) {
    return a.tint == b.tint && a.spritePath == b.spritePath && a.asset == b.asset && a.animation == b.animation &&
        a.frame == b.frame && a.framesPerSecond == b.framesPerSecond && a.accumulator == b.accumulator &&
        a.sortingLayer == b.sortingLayer && a.orderInLayer == b.orderInLayer && a.flipX == b.flipX &&
        a.flipY == b.flipY && a.normalMapPath == b.normalMapPath && a.normalMap == b.normalMap &&
        SameSubTexture(a.subTexture, b.subTexture);
}

int TerrainIdAt(const TilemapComponent& map, int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= map.terrain.size()) {
        return -1;
    }
    return map.terrain[static_cast<std::size_t>(index)];
}

bool SameTerrain(const TilemapComponent& a, const TilemapComponent& b) {
    const int count = a.columns * a.rows;
    for (int index = 0; index < count; ++index) {
        if (TerrainIdAt(a, index) != TerrainIdAt(b, index)) {
            return false;
        }
    }
    return true;
}

bool SameTilemap(const TilemapComponent& a, const TilemapComponent& b) {
    return a.columns == b.columns && a.rows == b.rows && a.tileSize == b.tileSize && a.cells == b.cells &&
        SameTerrain(a, b) && a.rules == b.rules && a.autoTile == b.autoTile && a.spritePath == b.spritePath &&
        a.asset == b.asset && a.sortingLayer == b.sortingLayer && a.orderInLayer == b.orderInLayer &&
        a.generateColliders == b.generateColliders && a.colliderFriction == b.colliderFriction &&
        a.colliderRestitution == b.colliderRestitution && a.categoryBits == b.categoryBits &&
        a.maskBits == b.maskBits;
}

bool SameOptional(const std::optional<TransformComponent>& a, const std::optional<TransformComponent>& b) {
    if (a.has_value() != b.has_value()) {
        return false;
    }
    if (!a) {
        return true;
    }
    return a->position == b->position && a->rotation == b->rotation && a->scale == b->scale;
}

bool SameOptional(const std::optional<BoxColliderComponent>& a, const std::optional<BoxColliderComponent>& b) {
    if (a.has_value() != b.has_value()) {
        return false;
    }
    if (!a) {
        return true;
    }
    return *a == *b;
}

bool SameOptional(const std::optional<RigidbodyComponent>& a, const std::optional<RigidbodyComponent>& b) {
    if (a.has_value() != b.has_value()) {
        return false;
    }
    return !a || *a == *b;
}

bool SameOptional(const std::optional<AnimatorComponent>& a, const std::optional<AnimatorComponent>& b) {
    if (a.has_value() != b.has_value()) {
        return false;
    }
    return !a || *a == *b;
}

bool SameOptional(const std::optional<UiComponent>& a, const std::optional<UiComponent>& b) {
    if (a.has_value() != b.has_value()) {
        return false;
    }
    return !a || *a == *b;
}

bool SameOptional(const std::optional<CameraComponent>& a, const std::optional<CameraComponent>& b) {
    if (a.has_value() != b.has_value()) {
        return false;
    }
    if (!a) {
        return true;
    }
    return a->projection == b->projection && a->orthographicSize == b->orthographicSize &&
        a->fovYDegrees == b->fovYDegrees && a->nearClip == b->nearClip && a->farClip == b->farClip &&
        a->rectMin == b->rectMin && a->rectMax == b->rectMax && a->primary == b->primary;
}

bool SameEntity(const Entity& a, const Entity& b) {
    if (a.id != b.id || a.parent != b.parent || a.name != b.name || a.tag != b.tag || a.active != b.active ||
        a.persistent != b.persistent || !SameOptional(a.transform, b.transform)) {
        return false;
    }
    if (a.sprite.has_value() != b.sprite.has_value() || (a.sprite && !SameSprite(*a.sprite, *b.sprite))) {
        return false;
    }
    if (a.shape != b.shape) {
        return false;
    }
    if (a.tilemap.has_value() != b.tilemap.has_value() || (a.tilemap && !SameTilemap(*a.tilemap, *b.tilemap))) {
        return false;
    }
    if (!SameOptional(a.collider, b.collider)) {
        return false;
    }
    if (a.circleCollider != b.circleCollider || a.capsuleCollider != b.capsuleCollider ||
        a.polygonCollider != b.polygonCollider || a.joint2D != b.joint2D) {
        return false;
    }
    if (!SameOptional(a.rigidbody, b.rigidbody) || !SameOptional(a.animator, b.animator) || !SameOptional(a.ui, b.ui)) {
        return false;
    }
    if (!SameOptional(a.camera, b.camera)) {
        return false;
    }
    if (a.camera2D != b.camera2D || a.camera3D != b.camera3D || a.light2D != b.light2D || a.shadowCaster2D != b.shadowCaster2D) {
        return false;
    }
    if (a.particles.has_value() != b.particles.has_value() || (a.particles && !(*a.particles == *b.particles))) {
        return false;
    }
    if (a.mesh != b.mesh || a.material != b.material || a.audioSource != b.audioSource || a.text != b.text) {
        return false;
    }
    if (a.boxCollider3D != b.boxCollider3D || a.sphereCollider3D != b.sphereCollider3D ||
        a.capsuleCollider3D != b.capsuleCollider3D || a.convexHullCollider3D != b.convexHullCollider3D ||
        a.meshCollider3D != b.meshCollider3D || a.rigidbody3D != b.rigidbody3D || a.joint3D != b.joint3D ||
        a.character3D != b.character3D) {
        return false;
    }
    return a.scripts == b.scripts;
}

}  // namespace

bool Scene::operator==(const Scene& other) const {
    if (m_NextId != other.m_NextId || m_Entities.size() != other.m_Entities.size() || m_Layers != other.m_Layers ||
        m_Physics2D != other.m_Physics2D || m_Physics3D != other.m_Physics3D || m_Lighting2D != other.m_Lighting2D ||
        m_PostProcess != other.m_PostProcess) {
        return false;
    }
    for (std::size_t index = 0; index < m_Entities.size(); ++index) {
        if (!SameEntity(m_Entities[index], other.m_Entities[index])) {
            return false;
        }
    }
    return true;
}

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

Entity* Scene::Find(EntityId id) {
    if (id == kNullEntity) {
        return nullptr;
    }
    const auto it = m_EntityIndex.find(id);
    if (it == m_EntityIndex.end() || it->second >= m_Entities.size()) {
        return nullptr;
    }
    return &m_Entities[it->second];
}

const Entity* Scene::Find(EntityId id) const {
    if (id == kNullEntity) {
        return nullptr;
    }
    const auto it = m_EntityIndex.find(id);
    if (it == m_EntityIndex.end() || it->second >= m_Entities.size()) {
        return nullptr;
    }
    return &m_Entities[it->second];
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

std::vector<EntityId> Scene::Children(EntityId parent) const {
    std::vector<EntityId> children;
    for (const Entity& entity : m_Entities) {
        if (entity.parent == parent) {
            children.push_back(entity.id);
        }
    }
    return children;
}

Scene::WorldTransform Scene::GetWorldTransform(EntityId id) const {
    std::vector<TransformComponent> chain;
    std::vector<EntityId> seen;
    EntityId current = id;
    while (current != kNullEntity) {
        if (std::find(seen.begin(), seen.end(), current) != seen.end()) {
            break;
        }
        const Entity* entity = Find(current);
        if (entity == nullptr) {
            break;
        }
        seen.push_back(current);
        chain.push_back(entity->transform ? *entity->transform : TransformComponent{});
        current = entity->parent;
    }

    WorldTransform world;
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        world.matrix = world.matrix * LocalMatrix(*it);
    }
    DecomposeTransform(world.matrix, world.position, world.rotation, world.scale);
    return world;
}

bool Scene::SetWorldTransform(EntityId id, const glm::mat4& world) {
    Entity* entity = Find(id);
    if (entity == nullptr || !entity->transform) {
        return false;
    }
    glm::mat4 parent(1.0f);
    if (entity->parent != kNullEntity) {
        parent = GetWorldTransform(entity->parent).matrix;
    }
    const float determinant = glm::determinant(parent);
    if (std::abs(determinant) < 1.0e-8f) {
        return false;
    }
    const glm::mat4 local = glm::inverse(parent) * world;
    DecomposeTransform(local, entity->transform->position, entity->transform->rotation, entity->transform->scale);
    return true;
}

std::optional<Aabb> Scene::ColliderBounds(EntityId id) const {
    const Entity* entity = Find(id);
    if (entity == nullptr || !entity->collider) {
        return std::nullopt;
    }

    const WorldTransform world = GetWorldTransform(id);
    const BoxColliderComponent& box = *entity->collider;
    const glm::vec2 corners[4] = {
        box.offset + glm::vec2(-box.halfExtents.x, -box.halfExtents.y),
        box.offset + glm::vec2(box.halfExtents.x, -box.halfExtents.y),
        box.offset + glm::vec2(box.halfExtents.x, box.halfExtents.y),
        box.offset + glm::vec2(-box.halfExtents.x, box.halfExtents.y),
    };

    Aabb bounds;
    bounds.min = TransformPoint(world, corners[0]);
    bounds.max = bounds.min;
    for (int corner = 1; corner < 4; ++corner) {
        const glm::vec2 point = TransformPoint(world, corners[corner]);
        bounds.min = glm::min(bounds.min, point);
        bounds.max = glm::max(bounds.max, point);
    }
    return bounds;
}

std::vector<Contact> Scene::OverlapContacts() const {
    std::vector<EntityId> ids;
    ids.reserve(m_Entities.size());
    for (const Entity& entity : m_Entities) {
        if (entity.collider && IsActiveInHierarchy(entity.id)) {
            ids.push_back(entity.id);
        }
    }

    std::vector<Contact> contacts;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const std::optional<Aabb> boundsA = ColliderBounds(ids[i]);
        if (!boundsA) {
            continue;
        }
        for (std::size_t j = i + 1; j < ids.size(); ++j) {
            const std::optional<Aabb> boundsB = ColliderBounds(ids[j]);
            if (!boundsB || !boundsA->Overlaps(*boundsB)) {
                continue;
            }
            const glm::vec2 translation = MinimumTranslation(*boundsA, *boundsB);
            const float penetration = std::sqrt(translation.x * translation.x + translation.y * translation.y);
            if (penetration <= 0.0f) {
                continue;
            }
            Contact contact;
            contact.a = ids[i];
            contact.b = ids[j];
            contact.normal = translation / penetration;
            contact.penetration = penetration;
            contacts.push_back(contact);
        }
    }
    return contacts;
}

glm::vec3 Scene::WorldToLocal(EntityId id, const glm::vec3& worldPoint) const {
    const WorldTransform world = GetWorldTransform(id);
    const float determinant = glm::determinant(world.matrix);
    if (std::abs(determinant) >= 1.0e-8f) {
        const glm::vec3 local(glm::inverse(world.matrix) * glm::vec4(worldPoint, 1.0f));
        if (std::isfinite(local.x) && std::isfinite(local.y) && std::isfinite(local.z)) {
            return local;
        }
    }

    glm::vec3 local = worldPoint - world.position;
    local = glm::inverse(world.rotation) * local;
    local.x = world.scale.x != 0.0f ? local.x / world.scale.x : 0.0f;
    local.y = world.scale.y != 0.0f ? local.y / world.scale.y : 0.0f;
    local.z = world.scale.z != 0.0f ? local.z / world.scale.z : 0.0f;
    return local;
}

glm::vec2 Scene::WorldToLocal(EntityId id, const glm::vec2& worldPoint) const {
    const glm::vec3 local = WorldToLocal(id, glm::vec3(worldPoint, 0.0f));
    return glm::vec2(local.x, local.y);
}

void Scene::Update(
    float dt,
    const ResourceManager& resources,
    const ViewportPointer& pointer,
    const ActionMap* actions,
    const Camera* view,
    EventBus* events,
    const PhysicsWorld3D* physics) {
    m_Pointer = pointer;
    if (dt < 0.0f) {
        dt = 0.0f;
    }

    AdvanceAnimators(dt, resources);

    for (Entity& entity : m_Entities) {
        if (!entity.sprite || entity.sprite->asset.IsNull() || !IsActiveInHierarchy(entity.id)) {
            continue;
        }
        SpriteComponent& sprite = *entity.sprite;
        if (sprite.animation.empty() && sprite.blendAnimation.empty()) {
            continue;
        }
        const SpriteAsset* asset = resources.Get(sprite.asset);
        if (asset == nullptr || dt <= 0.0f) {
            continue;
        }
        float speed = 1.0f;
        bool loop = true;
        float blendSpeed = entity.animator ? entity.animator->previousSpeed : 1.0f;
        bool blendLoop = entity.animator ? entity.animator->previousLoop : true;
        if (entity.animator) {
            for (const AnimatorState& state : entity.animator->states) {
                if (state.name == entity.animator->current) {
                    speed = state.speed;
                    loop = state.loop;
                    break;
                }
            }
        }
        const auto advance = [](int& frame, float& accumulator, const SpriteClip* clip, float step, bool looping) {
            if (clip == nullptr || clip->frames.empty() || step <= 0.0f) {
                return;
            }
            const float fps = clip->framesPerSecond;
            if (fps <= 0.0f) {
                return;
            }
            const int count = static_cast<int>(clip->frames.size());
            if (frame < 0) {
                frame = 0;
            }
            if (!looping && frame >= count - 1) {
                frame = count - 1;
                accumulator = 0.0f;
                return;
            }
            accumulator += step;
            const float frameDuration = 1.0f / fps;
            while (accumulator >= frameDuration) {
                accumulator -= frameDuration;
                if (frame + 1 >= count) {
                    if (looping) {
                        frame = 0;
                    } else {
                        frame = count - 1;
                        accumulator = 0.0f;
                        break;
                    }
                } else {
                    ++frame;
                }
            }
        };
        if (!sprite.animation.empty()) {
            const SpriteClip* clip = asset->FindClip(sprite.animation);
            const float fps = sprite.framesPerSecond > 0.0f
                ? sprite.framesPerSecond
                : (clip != nullptr ? clip->framesPerSecond : 0.0f);
            if (clip != nullptr && fps > 0.0f) {
                SpriteClip paced = *clip;
                paced.framesPerSecond = fps;
                advance(sprite.frame, sprite.accumulator, &paced, dt * std::max(speed, 0.0f), loop);
            }
        }
        if (!sprite.blendAnimation.empty() && sprite.blendWeight < 1.0f) {
            const SpriteClip* clip = asset->FindClip(sprite.blendAnimation);
            const float fps = sprite.framesPerSecond > 0.0f
                ? sprite.framesPerSecond
                : (clip != nullptr ? clip->framesPerSecond : 0.0f);
            if (clip != nullptr && fps > 0.0f) {
                SpriteClip paced = *clip;
                paced.framesPerSecond = fps;
                advance(sprite.blendFrame, sprite.blendAccumulator, &paced, dt * std::max(blendSpeed, 0.0f), blendLoop);
            }
        }
    }

    SimulateParticles(dt);
    UpdateCamera2D(dt, view);
    UpdateCamera3D(dt, physics);
    UpdateUi(actions, view, events);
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

        const bool look = ctrl.mouseLook && m_Pointer.over &&
            (ctrl.mode == Camera3DMode::FirstPerson || !ctrl.requireRightMouse || m_Pointer.right);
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

std::vector<Drawable> Scene::Drawables(std::span<const std::string> hidden) const {
    std::vector<EntityId> order;
    AppendDepthFirst(kNullEntity, order);

    struct Item {
        int layer = 0;
        int orderInLayer = 0;
        bool ySort = false;
        float worldY = 0.0f;
        int sequence = 0;
        Drawable drawable;
    };
    std::vector<Item> items;
    int sequence = 0;
    const auto push = [&](EntityId id, const std::string& layerName, int orderInLayer, bool tilemap, bool particles, bool shape, bool text) {
        const int layer = LayerIndex(layerName);
        const SortingLayer& resolved = m_Layers[static_cast<std::size_t>(layer)];
        if (LayerHidden(hidden, resolved.name)) {
            return;
        }
        Item item;
        item.layer = layer;
        item.orderInLayer = orderInLayer;
        item.ySort = resolved.ySort;
        item.worldY = resolved.ySort ? GetWorldTransform(id).position.y : 0.0f;
        item.sequence = sequence++;
        item.drawable = Drawable{id, tilemap, particles, shape, text};
        items.push_back(item);
    };
    for (EntityId id : order) {
        const Entity* entity = Find(id);
        if (entity == nullptr || !IsActiveInHierarchy(id)) {
            continue;
        }
        if (entity->tilemap) {
            push(id, entity->tilemap->sortingLayer, entity->tilemap->orderInLayer, true, false, false, false);
        }
        if (entity->sprite) {
            push(id, entity->sprite->sortingLayer, entity->sprite->orderInLayer, false, false, false, false);
        }
        if (entity->shape) {
            push(id, entity->shape->sortingLayer, entity->shape->orderInLayer, false, false, true, false);
        }
        if (entity->particles) {
            push(id, entity->particles->sortingLayer, entity->particles->orderInLayer, false, true, false, false);
        }
        if (entity->text) {
            push(id, entity->text->sortingLayer, entity->text->orderInLayer, false, false, false, true);
        }
    }

    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        if (a.layer != b.layer) {
            return a.layer < b.layer;
        }
        if (a.orderInLayer != b.orderInLayer) {
            return a.orderInLayer < b.orderInLayer;
        }
        if (a.ySort && a.worldY != b.worldY) {
            return a.worldY > b.worldY;
        }
        return a.sequence < b.sequence;
    });

    std::vector<Drawable> drawables;
    drawables.reserve(items.size());
    for (const Item& item : items) {
        drawables.push_back(item.drawable);
    }
    return drawables;
}

void Scene::Render(
    Renderer2D& renderer,
    const ResourceManager& resources,
    std::span<const std::string> hidden,
    const Font* font) const {
    for (const Drawable& drawable : Drawables(hidden)) {
        const Entity* entity = Find(drawable.id);
        if (entity == nullptr) {
            continue;
        }
        if (drawable.tilemap) {
            DrawTilemap(*entity, renderer, resources);
        } else if (drawable.particles) {
            if (entity->particles) {
                DrawParticles(*entity, renderer, resources);
            }
        } else if (drawable.shape) {
            if (entity->shape) {
                DrawShape(*entity, renderer, resources);
            }
        } else if (drawable.text) {
            DrawWorldText(*entity, renderer, resources, font);
        } else if (entity->sprite) {
            DrawSprite(*entity, renderer, resources);
        }
    }
    UseSurface(renderer, nullptr, BlendMode::Alpha, nullptr);
}

void Scene::RenderMeshes(Renderer3D& renderer, ResourceManager& resources) const {
    struct DrawItem {
        const Mesh* mesh = nullptr;
        glm::mat4 model{1.0f};
        MaterialComponent material;
        const Texture* albedo = nullptr;
        const Texture* normal = nullptr;
        const Texture* metallicRoughness = nullptr;
        const Texture* ao = nullptr;
        const Texture* emissive = nullptr;
        const Shader* shader = nullptr;
        DrawOrder order;
        Aabb3 bounds;
        std::vector<glm::mat4> bones;
        bool castShadows = true;
    };

    const Camera& camera = renderer.ViewCamera();
    const Frustum frustum = Frustum::FromViewProjection(camera.ViewProjection());
    std::vector<DrawItem> draws;
    draws.reserve(m_Entities.size());

    for (const Entity& entity : m_Entities) {
        if (!entity.mesh || !IsActiveInHierarchy(entity.id)) {
            continue;
        }
        const Mesh* mesh = resources.Get(entity.mesh->mesh);
        if (mesh == nullptr && entity.mesh->meshPath.empty()) {
            mesh = resources.Get(resources.Primitive(entity.mesh->primitive));
        }
        if (mesh == nullptr || mesh->IndexCount() == 0) {
            continue;
        }

        DrawItem item;
        item.mesh = mesh;
        item.model = GetWorldTransform(entity.id).matrix;
        const MeshBounds& local = mesh->Bounds();
        item.bounds = TransformedBounds(local.min, local.max, item.model);
        const Sphere sphere = BoundingSphere(item.bounds);
        if (!frustum.Intersects(sphere) && !frustum.Intersects(item.bounds)) {
            continue;
        }

        if (entity.material) {
            item.material = *entity.material;
            item.albedo = resources.Get(item.material.albedoTexture);
            item.normal = resources.Get(item.material.normalTexture);
            item.metallicRoughness = resources.Get(item.material.metallicRoughnessTexture);
            item.ao = resources.Get(item.material.aoTexture);
            item.emissive = resources.Get(item.material.emissiveTexture);
            item.shader = resources.Get(item.material.shader);
        }
        if (item.albedo == nullptr) {
            item.albedo = resources.Get(mesh->DefaultMap(MeshMap::Albedo));
        }
        if (item.normal == nullptr) {
            item.normal = resources.Get(mesh->DefaultMap(MeshMap::Normal));
        }
        if (item.metallicRoughness == nullptr) {
            item.metallicRoughness = resources.Get(mesh->DefaultMap(MeshMap::MetallicRoughness));
        }
        if (item.ao == nullptr) {
            item.ao = resources.Get(mesh->DefaultMap(MeshMap::Occlusion));
        }
        if (item.emissive == nullptr) {
            item.emissive = resources.Get(mesh->DefaultMap(MeshMap::Emissive));
        }

        item.order.transparent =
            item.material.albedo.a < 0.999f || item.material.blend != BlendMode::Alpha;
        item.order.id = entity.id;
        const glm::vec4 view = camera.View() * glm::vec4(sphere.center, 1.0f);
        item.order.viewDepth = -view.z;

        const Skeleton& skeleton = mesh->GetSkeleton();
        if (!skeleton.empty()) {
            const auto wrap = [](float time, float duration, bool loop) {
                if (!(duration > 0.0f)) {
                    return std::max(0.0f, time);
                }
                if (!loop) {
                    return std::clamp(time, 0.0f, duration);
                }
                time = std::fmod(time, duration);
                if (time < 0.0f) {
                    time += duration;
                }
                return time;
            };
            const AnimatorState* state = nullptr;
            if (entity.animator) {
                for (const AnimatorState& candidate : entity.animator->states) {
                    if (candidate.name == entity.animator->current) {
                        state = &candidate;
                        break;
                    }
                }
            }
            const SkeletalClip* clip = state != nullptr ? skeleton.FindClip(state->clip) : nullptr;
            std::vector<JointPose> pose;
            if (clip == nullptr) {
                SampleClip(skeleton, SkeletalClip{}, 0.0f, pose);
            } else {
                const bool loop = state->loop;
                const float time = wrap(entity.animator->time, clip->duration, loop);
                SampleClip(skeleton, *clip, time, pose);
                if (entity.animator->blend < 1.0f && !entity.animator->previous.empty()) {
                    if (const SkeletalClip* previous = skeleton.FindClip(entity.animator->previous)) {
                        std::vector<JointPose> from;
                        const float previousTime = wrap(entity.animator->previousTime, previous->duration, entity.animator->previousLoop);
                        SampleClip(skeleton, *previous, previousTime, from);
                        BlendJointPoses(from, pose, entity.animator->blend, pose);
                    }
                }
            }
            BuildBonePalette(skeleton, pose, item.bones);
        }
        draws.push_back(std::move(item));
    }

    for (const Entity& entity : m_Entities) {
        if (!entity.particles || entity.particles->renderMode != ParticleRenderMode::Mesh ||
            !IsActiveInHierarchy(entity.id)) {
            continue;
        }
        const auto poolIt = m_ParticlePools.find(entity.id);
        if (poolIt == m_ParticlePools.end()) {
            continue;
        }
        const ParticleEmitterComponent& emitter = *entity.particles;
        const Mesh* mesh = emitter.meshPath.empty() ? nullptr : resources.Get(emitter.mesh);
        if (mesh == nullptr) {
            mesh = resources.Get(resources.Primitive(emitter.meshPrimitive));
        }
        if (mesh == nullptr || mesh->IndexCount() == 0) {
            continue;
        }
        const WorldTransform world = GetWorldTransform(entity.id);
        const MeshBounds& local = mesh->Bounds();
        for (const Particle& particle : poolIt->second.particles) {
            if (!ParticleAlive(particle.age, particle.lifetime)) {
                continue;
            }
            const float t = std::clamp(particle.age / particle.lifetime, 0.0f, 1.0f);
            const float size = std::max(glm::mix(particle.sizeStart, particle.sizeEnd, t), 0.0f);
            const glm::vec3 position = ParticleWorldPosition(world, particle.position, emitter.localSpace);
            glm::vec3 axis = particle.spinAxis;
            if (glm::dot(axis, axis) < 1.0e-8f) {
                axis = glm::vec3(0.0f, 1.0f, 0.0f);
            } else {
                axis = glm::normalize(axis);
            }
            const glm::mat4 model = glm::translate(glm::mat4(1.0f), position) *
                glm::mat4_cast(glm::angleAxis(particle.rotation, axis)) *
                glm::scale(glm::mat4(1.0f), glm::vec3(size));
            const Aabb3 bounds = TransformedBounds(local.min, local.max, model);
            const Sphere sphere = BoundingSphere(bounds);
            if (!frustum.Intersects(sphere) && !frustum.Intersects(bounds)) {
                continue;
            }

            DrawItem item;
            item.mesh = mesh;
            item.model = model;
            item.castShadows = false;
            item.material.albedo = glm::mix(particle.colorStart, particle.colorEnd, t);
            item.material.metallic = 0.0f;
            item.material.roughness = 1.0f;
            item.material.blend = emitter.blend;
            item.bounds = bounds;
            item.order.transparent =
                item.material.albedo.a < 0.999f || item.material.blend != BlendMode::Alpha;
            item.order.id = entity.id;
            const glm::vec4 view = camera.View() * glm::vec4(sphere.center, 1.0f);
            item.order.viewDepth = -view.z;
            draws.push_back(std::move(item));
        }
    }

    std::sort(draws.begin(), draws.end(), [](const DrawItem& a, const DrawItem& b) {
        return DrawPrecedes(a.order, b.order);
    });

    Renderer3D::DirectionalLight directional;
    directional.intensity = 0.0f;
    directional.castShadows = false;
    bool anyLight = false;
    bool haveDirectional = false;
    std::array<Renderer3D::PointLight, Renderer3D::kMaxPointLights> points{};
    std::array<Renderer3D::SpotLight, Renderer3D::kMaxSpotLights> spots{};
    int pointCount = 0;
    int spotCount = 0;

    const SkyboxComponent* sky = nullptr;
    for (const Entity& entity : m_Entities) {
        if (!IsActiveInHierarchy(entity.id)) {
            continue;
        }
        if (sky == nullptr && entity.skybox) {
            sky = &(*entity.skybox);
        }
        if (!entity.light3D) {
            continue;
        }
        const WorldTransform world = GetWorldTransform(entity.id);
        glm::vec3 direction = world.rotation * glm::vec3(0.0f, -1.0f, 0.0f);
        if (glm::dot(direction, direction) > 1.0e-8f) {
            direction = glm::normalize(direction);
        } else {
            direction = glm::vec3(0.0f, -1.0f, 0.0f);
        }
        const Light3DComponent& light = *entity.light3D;
        anyLight = true;
        if (light.type == Light3DType::Directional) {
            if (haveDirectional) {
                continue;
            }
            haveDirectional = true;
            directional.direction = direction;
            directional.color = light.color;
            directional.intensity = light.intensity;
            directional.castShadows = light.castShadows;
        } else if (light.type == Light3DType::Point) {
            if (pointCount >= Renderer3D::kMaxPointLights) {
                continue;
            }
            Renderer3D::PointLight& slot = points[static_cast<std::size_t>(pointCount++)];
            slot.position = world.position;
            slot.color = light.color;
            slot.intensity = light.intensity;
            slot.range = light.range;
            slot.castShadows = light.castShadows;
        } else if (pointCount >= 0 && spotCount < Renderer3D::kMaxSpotLights) {
            float inner = std::cos(glm::radians(light.innerAngleDegrees));
            float outer = std::cos(glm::radians(light.outerAngleDegrees));
            if (inner < outer) {
                std::swap(inner, outer);
            }
            Renderer3D::SpotLight& slot = spots[static_cast<std::size_t>(spotCount++)];
            slot.position = world.position;
            slot.direction = direction;
            slot.color = light.color;
            slot.intensity = light.intensity;
            slot.range = light.range;
            slot.innerCos = inner;
            slot.outerCos = outer;
            slot.castShadows = light.castShadows;
        }
    }

    if (!anyLight) {
        directional = Renderer3D::DirectionalLight{};
        directional.castShadows = false;
    }
    renderer.SetDirectionalLight(directional);
    renderer.SetPointLights(std::span<const Renderer3D::PointLight>(points.data(), static_cast<std::size_t>(pointCount)));
    renderer.SetSpotLights(std::span<const Renderer3D::SpotLight>(spots.data(), static_cast<std::size_t>(spotCount)));
    const glm::vec3 sun = haveDirectional || !anyLight ? directional.direction : glm::vec3(0.0f, -1.0f, 0.0f);
    renderer.SetSkybox(sky, sun);

    std::vector<Renderer3D::ShadowCaster> casters;
    casters.reserve(draws.size());
    for (const DrawItem& item : draws) {
        if (item.order.transparent || item.mesh == nullptr || !item.castShadows) {
            continue;
        }
        Renderer3D::ShadowCaster caster;
        caster.mesh = item.mesh;
        caster.model = item.model;
        caster.bounds = item.bounds;
        caster.bones = item.bones;
        casters.push_back(caster);
    }
    renderer.RenderShadows(casters);
    renderer.DrawSkybox();
    for (const DrawItem& item : draws) {
        renderer.Draw(
            *item.mesh,
            item.model,
            item.material,
            item.albedo,
            item.normal,
            item.metallicRoughness,
            item.ao,
            item.emissive,
            item.shader,
            item.order.transparent,
            item.bones);
    }
}

bool Scene::IsInSubtree(EntityId id, EntityId root) const {
    if (root == kNullEntity || id == kNullEntity) {
        return false;
    }

    EntityId current = id;
    int guard = 0;
    while (current != kNullEntity && guard++ <= static_cast<int>(m_Entities.size())) {
        if (current == root) {
            return true;
        }
        const Entity* entity = Find(current);
        if (entity == nullptr) {
            return false;
        }
        current = entity->parent;
    }
    return false;
}

void Scene::CollectDescendants(EntityId id, std::vector<EntityId>& out) const {
    if (std::find(out.begin(), out.end(), id) != out.end()) {
        return;
    }
    out.push_back(id);
    for (EntityId child : Children(id)) {
        CollectDescendants(child, out);
    }
}

void Scene::AppendDepthFirst(EntityId parent, std::vector<EntityId>& out) const {
    for (const Entity& entity : m_Entities) {
        if (entity.parent != parent) {
            continue;
        }
        if (std::find(out.begin(), out.end(), entity.id) != out.end()) {
            continue;
        }
        out.push_back(entity.id);
        AppendDepthFirst(entity.id, out);
    }
}

namespace {

Aabb WorldQuadBoundsXY(const glm::mat4& transform) {
    const glm::vec2 halfX(transform[0].x * 0.5f, transform[0].y * 0.5f);
    const glm::vec2 halfY(transform[1].x * 0.5f, transform[1].y * 0.5f);
    const glm::vec2 center(transform[3].x, transform[3].y);
    const glm::vec2 extent(std::abs(halfX.x) + std::abs(halfY.x), std::abs(halfX.y) + std::abs(halfY.y));
    return Aabb{center - extent, center + extent};
}

}  // namespace

void Scene::UseSurface(
    Renderer2D& renderer,
    const ResourceManager* resources,
    BlendMode blend,
    const ShaderBinding* binding) const {
    const Shader* program = nullptr;
    std::span<const ShaderUniform> uniforms;
    if (binding != nullptr && resources != nullptr) {
        program = resources->Get(binding->shader);
        if (program != nullptr && program->IsValid()) {
            uniforms = binding->uniforms;
        } else {
            program = nullptr;
        }
    }
    renderer.SetDrawState(blend, program, uniforms);
}

void Scene::DrawTilemap(const Entity& entity, Renderer2D& renderer, const ResourceManager& resources) const {
    const TilemapComponent& map = *entity.tilemap;
    const SpriteAsset* asset = resources.Get(map.asset);
    if (asset == nullptr || map.tileSize <= 0.0f || map.columns <= 0 || map.rows <= 0) {
        return;
    }

    const WorldTransform world = GetWorldTransform(entity.id);
    int minX = 0;
    int maxX = map.columns - 1;
    int minY = 0;
    int maxY = map.rows - 1;

    if (const std::optional<Aabb>& cull = renderer.CullBounds()) {
        const float det = glm::determinant(world.matrix);
        if (std::abs(det) > 1.0e-8f) {
            const glm::mat4 inv = glm::inverse(world.matrix);
            const glm::vec2 corners[4] = {
                {cull->min.x, cull->min.y},
                {cull->max.x, cull->min.y},
                {cull->max.x, cull->max.y},
                {cull->min.x, cull->max.y},
            };
            float localMinX = std::numeric_limits<float>::max();
            float localMinY = std::numeric_limits<float>::max();
            float localMaxX = std::numeric_limits<float>::lowest();
            float localMaxY = std::numeric_limits<float>::lowest();
            for (const glm::vec2& corner : corners) {
                const glm::vec4 local = inv * glm::vec4(corner.x, corner.y, world.position.z, 1.0f);
                localMinX = std::min(localMinX, local.x);
                localMinY = std::min(localMinY, local.y);
                localMaxX = std::max(localMaxX, local.x);
                localMaxY = std::max(localMaxY, local.y);
            }
            const float invTile = 1.0f / map.tileSize;
            minX = std::max(0, static_cast<int>(std::floor(localMinX * invTile)));
            maxX = std::min(map.columns - 1, static_cast<int>(std::floor(localMaxX * invTile)));
            minY = std::max(0, static_cast<int>(std::floor(localMinY * invTile)));
            maxY = std::min(map.rows - 1, static_cast<int>(std::floor(localMaxY * invTile)));
            if (minX > maxX || minY > maxY) {
                return;
            }
        }
    }

    const glm::vec4 tint(1.0f);
    const glm::vec4 stepX = world.matrix[0] * map.tileSize;
    const glm::vec4 stepY = world.matrix[1] * map.tileSize;
    glm::mat4 tile = world.matrix;
    tile[0] = stepX;
    tile[1] = stepY;

    for (int y = minY; y <= maxY; ++y) {
        const float fy = static_cast<float>(y) + 0.5f;
        const glm::vec4 rowBase = world.matrix[3] + stepY * fy;
        for (int x = minX; x <= maxX; ++x) {
            const int frame = map.Get(x, y);
            if (frame < 0) {
                continue;
            }
            const TextureRegion region = asset->Frame(frame);
            tile[3] = rowBase + stepX * (static_cast<float>(x) + 0.5f);
            UseSurface(renderer, &resources, map.blend, nullptr);
            renderer.DrawQuad(tile, tint, region.texture, region.uvMin, region.uvMax);
        }
    }
}

void Scene::DrawSprite(const Entity& entity, Renderer2D& renderer, const ResourceManager& resources) const {
    const SpriteComponent& sprite = *entity.sprite;
    const SpriteAsset* asset = resources.Get(sprite.asset);
    glm::vec2 pivot(0.5f, 0.5f);
    if (asset != nullptr) {
        pivot = asset->Metadata().pivot;
    }
    if (sprite.flipX) {
        pivot.x = 1.0f - pivot.x;
    }
    if (sprite.flipY) {
        pivot.y = 1.0f - pivot.y;
    }

    const WorldTransform world = GetWorldTransform(entity.id);
    glm::mat4 drawTransform = world.matrix;
    const glm::vec2 pivotOffset(0.5f - pivot.x, 0.5f - pivot.y);
    if (pivotOffset.x != 0.0f || pivotOffset.y != 0.0f) {
        drawTransform[3] += drawTransform[0] * pivotOffset.x + drawTransform[1] * pivotOffset.y;
    }

    if (const std::optional<Aabb>& cull = renderer.CullBounds()) {
        if (!WorldQuadBoundsXY(drawTransform).Overlaps(*cull)) {
            return;
        }
    }

    UseSurface(renderer, &resources, sprite.blend, &sprite.shader);

    const auto sample = [&](const std::string& animation, int frame, glm::vec2& uvMin, glm::vec2& uvMax, const Texture*& texture) {
        uvMin = sprite.subTexture.uvMin;
        uvMax = sprite.subTexture.uvMax;
        texture = nullptr;
        if (asset != nullptr) {
            int index = frame;
            if (!animation.empty()) {
                const SpriteClip* clip = asset->FindClip(animation);
                if (clip != nullptr && !clip->frames.empty()) {
                    const int count = static_cast<int>(clip->frames.size());
                    int cursor = frame % count;
                    if (cursor < 0) {
                        cursor += count;
                    }
                    index = clip->frames[static_cast<std::size_t>(cursor)];
                }
            }
            const TextureRegion region = asset->Frame(index);
            texture = region.texture;
            uvMin = region.uvMin;
            uvMax = region.uvMax;
        } else if (sprite.asset.IsNull()) {
            texture = resources.Get(sprite.subTexture.texture);
        }
        if (sprite.flipX) {
            std::swap(uvMin.x, uvMax.x);
        }
        if (sprite.flipY) {
            std::swap(uvMin.y, uvMax.y);
        }
    };

    const float weight = std::clamp(sprite.blendWeight, 0.0f, 1.0f);
    const bool fading = !sprite.blendAnimation.empty() && weight > 0.0f && weight < 1.0f;
    if (!sprite.blendAnimation.empty() && weight < 1.0f) {
        glm::vec2 uvMin(0.0f);
        glm::vec2 uvMax(1.0f);
        const Texture* texture = nullptr;
        sample(sprite.blendAnimation, sprite.blendFrame, uvMin, uvMax, texture);
        glm::vec4 tint = sprite.tint;
        if (fading) {
            tint.a *= 1.0f - weight;
        }
        renderer.DrawQuad(drawTransform, tint, texture, uvMin, uvMax);
    }
    if (sprite.blendAnimation.empty() || weight > 0.0f) {
        glm::vec2 uvMin(0.0f);
        glm::vec2 uvMax(1.0f);
        const Texture* texture = nullptr;
        sample(sprite.animation, sprite.frame, uvMin, uvMax, texture);
        glm::vec4 tint = sprite.tint;
        if (fading) {
            tint.a *= weight;
        }
        renderer.DrawQuad(drawTransform, tint, texture, uvMin, uvMax);
    }
}

void Scene::DrawShape(const Entity& entity, Renderer2D& renderer, const ResourceManager& resources) const {
    const ShapeComponent& shape = *entity.shape;
    const WorldTransform world = GetWorldTransform(entity.id);
    if (const std::optional<Aabb>& cull = renderer.CullBounds()) {
        if (!WorldQuadBoundsXY(world.matrix).Overlaps(*cull)) {
            return;
        }
    }
    UseSurface(renderer, &resources, shape.blend, &shape.shader);
    switch (shape.kind) {
    case ShapeKind::Square:
        renderer.DrawQuad(world.matrix, shape.color, nullptr);
        break;
    case ShapeKind::Circle:
        renderer.DrawCircle(world.matrix, shape.color);
        break;
    case ShapeKind::Triangle:
        renderer.DrawTriangle(world.matrix, shape.color);
        break;
    case ShapeKind::Diamond:
        renderer.DrawDiamond(world.matrix, shape.color);
        break;
    case ShapeKind::Hexagon:
        renderer.DrawRegularPolygon(world.matrix, shape.color, 6);
        break;
    case ShapeKind::Star:
        renderer.DrawStar(world.matrix, shape.color);
        break;
    }
}

namespace {

constexpr float kTau = 6.28318530718f;

float SampleSigned(std::mt19937& rng, float variance) {
    if (variance == 0.0f) {
        return 0.0f;
    }
    return std::uniform_real_distribution<float>(-1.0f, 1.0f)(rng) * variance;
}

float SampleUnit(std::mt19937& rng) {
    return std::uniform_real_distribution<float>(0.0f, 1.0f)(rng);
}

glm::vec3 RandomUnitVector(std::mt19937& rng) {
    const float z = std::uniform_real_distribution<float>(-1.0f, 1.0f)(rng);
    const float angle = SampleUnit(rng) * kTau;
    const float radius = std::sqrt(std::max(0.0f, 1.0f - z * z));
    return glm::vec3(radius * std::cos(angle), radius * std::sin(angle), z);
}

void OrthonormalBasis(const glm::vec3& axis, glm::vec3& tangent, glm::vec3& bitangent) {
    const glm::vec3 helper = std::abs(axis.y) < 0.999f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
    tangent = glm::normalize(glm::cross(helper, axis));
    bitangent = glm::cross(axis, tangent);
}

glm::vec3 VariedVelocity(const ParticleEmitterComponent& emitter, std::mt19937& rng) {
    return glm::vec3(
        emitter.velocity.x + SampleSigned(rng, emitter.velocityVariance.x),
        emitter.velocity.y + SampleSigned(rng, emitter.velocityVariance.y),
        emitter.velocity.z + SampleSigned(rng, emitter.velocityVariance.z));
}

int SheetFrame(const ParticleEmitterComponent& emitter, const SpriteAsset* sprite, float age) {
    if (sprite == nullptr || sprite->FrameCount() <= 0 || emitter.sheetFps <= 0.0f) {
        return emitter.frame;
    }
    const int count = sprite->FrameCount();
    int index = emitter.frame + static_cast<int>(std::floor(age * emitter.sheetFps));
    index %= count;
    if (index < 0) {
        index += count;
    }
    return index;
}

}  // namespace

void Scene::DrawParticles(const Entity& entity, Renderer2D& renderer, const ResourceManager& resources) const {
    if (!entity.particles || entity.particles->renderMode == ParticleRenderMode::Mesh) {
        return;
    }
    const ParticleEmitterComponent& emitter = *entity.particles;
    const auto it = m_ParticlePools.find(entity.id);
    if (it == m_ParticlePools.end() || it->second.particles.empty()) {
        return;
    }

    const SpriteAsset* sprite = (!emitter.spritePath.empty()) ? resources.Get(emitter.asset) : nullptr;
    const WorldTransform world = GetWorldTransform(entity.id);
    const Camera* camera = renderer.ActiveCamera();
    const bool depthTest = camera != nullptr && camera->Projection() == ProjectionMode::Perspective;
    const glm::vec3 cameraRight = camera != nullptr ? camera->Right() : glm::vec3(1.0f, 0.0f, 0.0f);
    const glm::vec3 cameraUp = camera != nullptr ? camera->Up() : glm::vec3(0.0f, 1.0f, 0.0f);
    const std::optional<Aabb>& cull = renderer.CullBounds();
    if (depthTest) {
        renderer.SetDepthTest(true);
    }

    for (const Particle& particle : it->second.particles) {
        if (!ParticleAlive(particle.age, particle.lifetime)) {
            continue;
        }
        const float t = std::clamp(particle.age / particle.lifetime, 0.0f, 1.0f);
        const float size = std::max(glm::mix(particle.sizeStart, particle.sizeEnd, t), 0.0f);
        const glm::vec3 position = ParticleWorldPosition(world, particle.position, emitter.localSpace);
        if (cull) {
            const float half = size * 0.5f;
            const Aabb particleBounds{
                glm::vec2(position.x - half, position.y - half),
                glm::vec2(position.x + half, position.y + half),
            };
            if (!particleBounds.Overlaps(*cull)) {
                continue;
            }
        }

        const float c = std::cos(particle.rotation);
        const float s = std::sin(particle.rotation);
        const glm::vec3 axisX = (cameraRight * c + cameraUp * s) * size;
        const glm::vec3 axisY = (cameraUp * c - cameraRight * s) * size;
        glm::mat4 transform(1.0f);
        transform[0] = glm::vec4(axisX, 0.0f);
        transform[1] = glm::vec4(axisY, 0.0f);
        transform[2] = glm::vec4(glm::cross(cameraRight, cameraUp), 0.0f);
        transform[3] = glm::vec4(position, 1.0f);

        const glm::vec4 color = glm::mix(particle.colorStart, particle.colorEnd, t);
        UseSurface(renderer, &resources, emitter.blend, nullptr);
        if (sprite != nullptr) {
            const TextureRegion region = sprite->Frame(SheetFrame(emitter, sprite, particle.age));
            renderer.DrawQuad(transform, color, region.texture, region.uvMin, region.uvMax);
        } else {
            renderer.DrawQuad(transform, color, nullptr);
        }
    }

    if (depthTest) {
        renderer.SetDepthTest(false);
    }
}

void Scene::DrawWorldText(
    const Entity& entity,
    Renderer2D& renderer,
    const ResourceManager& resources,
    const Font* fallback) const {
    if (!entity.text || entity.text->text.empty() || entity.text->size <= 0.0f) {
        return;
    }
    const TextComponent& text = *entity.text;
    const Font* font = resources.Get(text.font);
    if (font == nullptr) {
        font = fallback;
    }
    if (font == nullptr) {
        return;
    }

    const WorldTransform world = GetWorldTransform(entity.id);
    const Camera* camera = renderer.ActiveCamera();
    const bool perspective = camera != nullptr && camera->Projection() == ProjectionMode::Perspective;
    glm::vec3 axisX(1.0f, 0.0f, 0.0f);
    glm::vec3 axisY(0.0f, 1.0f, 0.0f);
    if (text.billboard && camera != nullptr) {
        const float spin = glm::roll(world.rotation);
        const float c = std::cos(spin);
        const float s = std::sin(spin);
        const glm::vec3 right = camera->Right();
        const glm::vec3 up = camera->Up();
        axisX = (right * c + up * s) * world.scale.x;
        axisY = (up * c - right * s) * world.scale.y;
    } else {
        axisX = glm::vec3(world.matrix[0]);
        axisY = glm::vec3(world.matrix[1]);
    }

    const glm::vec2 measured = font->Measure(text.text, text.size, text.align);
    if (measured.x <= 0.0f && measured.y <= 0.0f) {
        return;
    }
    const float ascent = font->Ascent(text.size);
    const glm::vec3 origin = world.position + axisY * (measured.y * 0.5f - ascent);

    if (const std::optional<Aabb>& cull = renderer.CullBounds()) {
        float along = 0.0f;
        if (text.align == TextAlign::Left) {
            along = measured.x * 0.5f;
        } else if (text.align == TextAlign::Right) {
            along = -measured.x * 0.5f;
        }
        const float pad = std::max(text.outline, 0.0f) +
            std::max(std::abs(text.shadowOffset.x), std::abs(text.shadowOffset.y));
        const glm::vec3 center = world.position + axisX * along;
        const glm::vec3 halfX = axisX * (measured.x * 0.5f + pad);
        const glm::vec3 halfY = axisY * (measured.y * 0.5f + pad);
        Aabb bounds;
        bool first = true;
        const glm::vec3 corners[4] = {
            center - halfX - halfY,
            center + halfX - halfY,
            center + halfX + halfY,
            center - halfX + halfY,
        };
        for (const glm::vec3& corner : corners) {
            const glm::vec2 point(corner.x, corner.y);
            if (first) {
                bounds.min = point;
                bounds.max = point;
                first = false;
            } else {
                bounds.min = glm::min(bounds.min, point);
                bounds.max = glm::max(bounds.max, point);
            }
        }
        if (!bounds.Overlaps(*cull)) {
            return;
        }
    }

    if (perspective) {
        renderer.SetDepthTest(true);
    }
    UseSurface(renderer, &resources, text.blend, nullptr);
    TextStyle style;
    style.color = text.color;
    style.outline = text.outline;
    style.outlineColor = text.outlineColor;
    style.shadowOffset = text.shadowOffset;
    style.shadowColor = text.shadowColor;
    font->Draw(renderer, text.text, origin, axisX, axisY, text.size, style, text.align);
    if (perspective) {
        renderer.SetDepthTest(false);
    }
}

Scene::ParticlePool* Scene::PrepareParticlePool(EntityId id) {
    Entity* entity = Find(id);
    if (entity == nullptr || !entity->particles) {
        return nullptr;
    }
    ParticleEmitterComponent& emitter = *entity->particles;
    ParticlePool& pool = m_ParticlePools[id];
    const int maxParticles = std::clamp(emitter.maxParticles, 1, 4096);
    if (pool.particles.size() != static_cast<std::size_t>(maxParticles)) {
        pool.spawnAccumulator = 0.0f;
        pool.particles.clear();
        pool.particles.resize(static_cast<std::size_t>(maxParticles));
        for (Particle& particle : pool.particles) {
            particle.age = -1.0f;
        }
    }
    if (!pool.playbackReady) {
        pool.rng.seed(static_cast<std::uint32_t>(id) * 1664525u + 1013904223u);
        pool.emitting = emitter.playOnStart;
        pool.emissionTime = 0.0f;
        pool.playbackReady = true;
    }
    return &pool;
}

void Scene::SpawnParticle(ParticlePool& pool, const ParticleEmitterComponent& emitter, const WorldTransform& world) {
    if (emitter.lifetime <= 0.0f || pool.particles.empty()) {
        return;
    }

    std::size_t index = 0;
    bool foundDead = false;
    for (std::size_t i = 0; i < pool.particles.size(); ++i) {
        if (pool.particles[i].age < 0.0f) {
            index = i;
            foundDead = true;
            break;
        }
    }
    if (!foundDead) {
        index = 0;
        for (std::size_t i = 1; i < pool.particles.size(); ++i) {
            if (pool.particles[i].age > pool.particles[index].age) {
                index = i;
            }
        }
    }

    const float radius = std::max(emitter.shapeRadius, 0.0f);
    const glm::vec3 varied = VariedVelocity(emitter, pool.rng);
    glm::vec3 localPos(0.0f);
    glm::vec3 localVel = varied;

    switch (emitter.shape) {
    case ParticleShape::Circle: {
        const float angle = SampleUnit(pool.rng) * kTau;
        float distance = radius;
        if (!emitter.shapeEdge) {
            distance *= std::sqrt(SampleUnit(pool.rng));
        }
        localPos = glm::vec3(std::cos(angle) * distance, std::sin(angle) * distance, 0.0f);
        break;
    }
    case ParticleShape::Box:
        localPos = glm::vec3(
            SampleSigned(pool.rng, emitter.shapeSize.x),
            SampleSigned(pool.rng, emitter.shapeSize.y),
            SampleSigned(pool.rng, emitter.shapeSize.z));
        break;
    case ParticleShape::Cone: {
        glm::vec3 axis = varied;
        float speed = glm::length(axis);
        if (speed < 1.0e-6f) {
            axis = glm::vec3(0.0f, 1.0f, 0.0f);
            speed = 0.0f;
        } else {
            axis /= speed;
        }
        glm::vec3 tangent(1.0f, 0.0f, 0.0f);
        glm::vec3 bitangent(0.0f, 0.0f, 1.0f);
        OrthonormalBasis(axis, tangent, bitangent);
        const float maxAngle = glm::radians(std::clamp(emitter.shapeAngleDegrees, 0.0f, 180.0f));
        const float cosMax = std::cos(maxAngle);
        const float cosTheta = cosMax + (1.0f - cosMax) * SampleUnit(pool.rng);
        const float sinTheta = std::sqrt(std::max(0.0f, 1.0f - cosTheta * cosTheta));
        const float phi = SampleUnit(pool.rng) * kTau;
        const glm::vec3 direction =
            axis * cosTheta + tangent * (sinTheta * std::cos(phi)) + bitangent * (sinTheta * std::sin(phi));
        const float disc = radius * std::sqrt(SampleUnit(pool.rng));
        const float discAngle = SampleUnit(pool.rng) * kTau;
        localPos = tangent * (disc * std::cos(discAngle)) + bitangent * (disc * std::sin(discAngle));
        localVel = direction * speed;
        break;
    }
    case ParticleShape::Sphere:
    case ParticleShape::Hemisphere: {
        glm::vec3 direction = RandomUnitVector(pool.rng);
        if (emitter.shape == ParticleShape::Hemisphere && direction.y < 0.0f) {
            direction.y = -direction.y;
        }
        if (glm::dot(direction, direction) > 1.0e-8f) {
            direction = glm::normalize(direction);
        } else {
            direction = glm::vec3(0.0f, 1.0f, 0.0f);
        }
        float distance = radius;
        if (!emitter.shapeEdge) {
            distance *= std::cbrt(SampleUnit(pool.rng));
        }
        localPos = direction * distance;
        localVel = direction * glm::length(varied);
        break;
    }
    case ParticleShape::Point:
        break;
    }

    Particle& particle = pool.particles[index];
    if (emitter.localSpace) {
        particle.position = localPos;
        particle.velocity = localVel;
    } else {
        particle.position = glm::vec3(world.matrix * glm::vec4(localPos, 1.0f));
        particle.velocity = world.rotation * localVel;
    }
    particle.spinAxis = RandomUnitVector(pool.rng);
    particle.rotation = glm::radians(emitter.rotationDegrees + SampleSigned(pool.rng, emitter.rotationVarianceDegrees));
    particle.angularVelocity = glm::radians(
        emitter.angularVelocityDegrees + SampleSigned(pool.rng, emitter.angularVelocityVarianceDegrees));
    particle.age = 0.0f;
    particle.lifetime = emitter.lifetime;
    particle.colorStart = emitter.colorStart;
    particle.colorEnd = emitter.colorEnd;
    particle.sizeStart = emitter.sizeStart;
    particle.sizeEnd = emitter.sizeEnd;
}

void Scene::PlayParticles(EntityId id) {
    ParticlePool* pool = PrepareParticlePool(id);
    if (pool == nullptr) {
        return;
    }
    pool->emitting = true;
    pool->emissionTime = 0.0f;
}

void Scene::StopParticles(EntityId id) {
    ParticlePool* pool = PrepareParticlePool(id);
    if (pool == nullptr) {
        return;
    }
    pool->emitting = false;
}

void Scene::BurstParticles(EntityId id, int count) {
    Entity* entity = Find(id);
    if (entity == nullptr || !entity->particles) {
        return;
    }
    ParticlePool* pool = PrepareParticlePool(id);
    if (pool == nullptr) {
        return;
    }
    const int maxParticles = std::clamp(entity->particles->maxParticles, 1, 4096);
    count = std::clamp(count, 0, maxParticles);
    const WorldTransform world = GetWorldTransform(id);
    for (int i = 0; i < count; ++i) {
        SpawnParticle(*pool, *entity->particles, world);
    }
}

bool Scene::ParticlesPlaying(EntityId id) const {
    const auto it = m_ParticlePools.find(id);
    if (it != m_ParticlePools.end() && it->second.playbackReady) {
        return it->second.emitting;
    }
    const Entity* entity = Find(id);
    return entity != nullptr && entity->particles && entity->particles->playOnStart;
}

void Scene::SimulateParticles(float dt) {
    if (dt <= 0.0f) {
        return;
    }
    for (Entity& entity : m_Entities) {
        if (!entity.particles || !IsActiveInHierarchy(entity.id)) {
            continue;
        }
        ParticlePool* pool = PrepareParticlePool(entity.id);
        if (pool == nullptr) {
            continue;
        }
        ParticleEmitterComponent& emitter = *entity.particles;
        const WorldTransform world = GetWorldTransform(entity.id);
        glm::vec3 gravity(0.0f, emitter.gravityScale, 0.0f);
        if (emitter.localSpace) {
            gravity = glm::inverse(world.rotation) * gravity;
        }
        const float drag = std::max(emitter.drag, 0.0f);
        const float dragScale = drag > 0.0f ? std::exp(-drag * dt) : 1.0f;

        for (Particle& particle : pool->particles) {
            if (particle.age < 0.0f) {
                continue;
            }
            particle.age += dt;
            particle.velocity += gravity * dt;
            particle.velocity *= dragScale;
            particle.position += particle.velocity * dt;
            particle.rotation += particle.angularVelocity * dt;
            if (particle.age >= particle.lifetime) {
                particle.age = -1.0f;
            }
        }

        const bool withinDuration = emitter.looping || pool->emissionTime < std::max(emitter.duration, 0.0f);
        if (!pool->emitting || !withinDuration || emitter.spawnRate <= 0.0f || emitter.lifetime <= 0.0f) {
            if (pool->emitting && !emitter.looping && !withinDuration) {
                pool->emitting = false;
            }
            continue;
        }
        if (!emitter.looping) {
            pool->emissionTime += dt;
        }
        pool->spawnAccumulator += emitter.spawnRate * dt;
        while (pool->spawnAccumulator >= 1.0f) {
            pool->spawnAccumulator -= 1.0f;
            SpawnParticle(*pool, emitter, world);
        }
        if (!emitter.looping && pool->emissionTime >= emitter.duration) {
            pool->emitting = false;
        }
    }
}

std::size_t Scene::ActiveParticleCount(EntityId emitter) const {
    const Entity* entity = Find(emitter);
    if (entity == nullptr || !entity->particles) {
        return 0;
    }
    const auto it = m_ParticlePools.find(emitter);
    if (it == m_ParticlePools.end()) {
        return 0;
    }
    std::size_t count = 0;
    for (const Particle& particle : it->second.particles) {
        if (ParticleAlive(particle.age, particle.lifetime)) {
            ++count;
        }
    }
    return count;
}

std::vector<glm::vec2> Scene::ActiveParticlePositions(EntityId emitter) const {
    const Entity* entity = Find(emitter);
    if (entity == nullptr || !entity->particles) {
        return {};
    }
    const auto it = m_ParticlePools.find(emitter);
    if (it == m_ParticlePools.end()) {
        return {};
    }
    const WorldTransform world = GetWorldTransform(emitter);
    std::vector<glm::vec2> positions;
    positions.reserve(it->second.particles.size());
    for (const Particle& particle : it->second.particles) {
        if (ParticleAlive(particle.age, particle.lifetime)) {
            positions.push_back(XY(ParticleWorldPosition(world, particle.position, entity->particles->localSpace)));
        }
    }
    return positions;
}

std::vector<glm::vec3> Scene::ActiveParticleVelocities(EntityId emitter) const {
    const Entity* entity = Find(emitter);
    if (entity == nullptr || !entity->particles) {
        return {};
    }
    const auto it = m_ParticlePools.find(emitter);
    if (it == m_ParticlePools.end()) {
        return {};
    }
    const WorldTransform world = GetWorldTransform(emitter);
    std::vector<glm::vec3> velocities;
    velocities.reserve(it->second.particles.size());
    for (const Particle& particle : it->second.particles) {
        if (ParticleAlive(particle.age, particle.lifetime)) {
            velocities.push_back(ParticleWorldVelocity(world, particle.velocity, entity->particles->localSpace));
        }
    }
    return velocities;
}

std::vector<float> Scene::ActiveParticleRotations(EntityId emitter) const {
    const Entity* entity = Find(emitter);
    if (entity == nullptr || !entity->particles) {
        return {};
    }
    const auto it = m_ParticlePools.find(emitter);
    if (it == m_ParticlePools.end()) {
        return {};
    }
    std::vector<float> rotations;
    rotations.reserve(it->second.particles.size());
    for (const Particle& particle : it->second.particles) {
        if (ParticleAlive(particle.age, particle.lifetime)) {
            rotations.push_back(particle.rotation);
        }
    }
    return rotations;
}

namespace {

const AnimatorParameter* FindParameter(const AnimatorComponent& animator, const std::string& name) {
    for (const AnimatorParameter& parameter : animator.parameters) {
        if (parameter.name == name) {
            return &parameter;
        }
    }
    return nullptr;
}

AnimatorParameter* FindParameter(AnimatorComponent& animator, const std::string& name) {
    for (AnimatorParameter& parameter : animator.parameters) {
        if (parameter.name == name) {
            return &parameter;
        }
    }
    return nullptr;
}

const AnimatorState* FindState(const AnimatorComponent& animator, const std::string& name) {
    for (const AnimatorState& state : animator.states) {
        if (state.name == name) {
            return &state;
        }
    }
    return nullptr;
}

bool ConditionMatches(const AnimatorCondition& condition, const AnimatorComponent& animator) {
    const AnimatorParameter* parameter = FindParameter(animator, condition.parameter);
    if (parameter == nullptr) {
        return false;
    }
    switch (condition.op) {
    case AnimatorCompare::Greater:
        return parameter->type == AnimatorParamType::Float && parameter->number > condition.threshold;
    case AnimatorCompare::Less:
        return parameter->type == AnimatorParamType::Float && parameter->number < condition.threshold;
    case AnimatorCompare::True:
        if (parameter->type == AnimatorParamType::Trigger) {
            return parameter->trigger;
        }
        return parameter->type == AnimatorParamType::Bool && parameter->boolean;
    case AnimatorCompare::False:
        return parameter->type == AnimatorParamType::Bool && !parameter->boolean;
    }
    return false;
}

void ApplyClip(Entity& entity, const std::string& clip, bool restart) {
    if (!entity.sprite) {
        return;
    }
    if (!restart && entity.sprite->animation == clip) {
        return;
    }
    entity.sprite->animation = clip;
    if (restart) {
        entity.sprite->frame = 0;
        entity.sprite->accumulator = 0.0f;
    }
}

bool DirectionPressed(const ActionMap& actions, const char* name, bool& held) {
    const bool now = actions.ActionValue(name) > 0.5f;
    const bool edge = now && !held;
    held = now;
    return edge;
}

bool PointInRect(const Aabb& bounds, const glm::vec2& point) {
    return point.x >= bounds.min.x && point.x <= bounds.max.x && point.y >= bounds.min.y && point.y <= bounds.max.y;
}

glm::vec2 RectCenter(const Aabb& bounds) {
    return (bounds.min + bounds.max) * 0.5f;
}

const Font* ResolveFont(const ResourceManager* resources, FontHandle handle, const Font& fallback) {
    if (resources != nullptr && !handle.IsNull()) {
        if (const Font* font = resources->Get(handle)) {
            return font;
        }
    }
    return &fallback;
}

TextStyle StyleForUi(const UiComponent& widget, const glm::vec4& color) {
    TextStyle style;
    style.color = color;
    style.outline = widget.outline;
    style.outlineColor = widget.outlineColor;
    style.shadowOffset = widget.shadowOffset;
    style.shadowColor = widget.shadowColor;
    return style;
}

void DrawTextInBounds(
    Renderer2D& renderer,
    const Font& font,
    std::string_view text,
    const Aabb& bounds,
    float size,
    const TextStyle& style,
    TextAlign align) {
    if (text.empty()) {
        return;
    }
    const glm::vec2 center = RectCenter(bounds);
    const glm::vec2 measured = font.Measure(text, size, align);
    const float pad = std::min((bounds.max.x - bounds.min.x) * 0.1f, size * 0.4f);
    float x = center.x;
    if (align == TextAlign::Left) {
        x = bounds.min.x + pad;
    } else if (align == TextAlign::Right) {
        x = bounds.max.x - pad;
    }
    font.Draw(renderer, text, glm::vec2(x, center.y - measured.y * 0.35f), size, style, align);
}

void DrawBorder(Renderer2D& renderer, const Aabb& bounds, float width, const glm::vec4& color) {
    if (width <= 0.0f || color.a <= 0.0f) {
        return;
    }
    const glm::vec2 size = bounds.max - bounds.min;
    const float w = std::min(width, std::min(size.x, size.y) * 0.5f);
    if (w <= 0.0f) {
        return;
    }
    const glm::vec2 center = RectCenter(bounds);
    // Top & bottom edges
    renderer.DrawQuad(glm::vec2(center.x, bounds.max.y - w * 0.5f), 0.0f, glm::vec2(size.x, w), color);
    renderer.DrawQuad(glm::vec2(center.x, bounds.min.y + w * 0.5f), 0.0f, glm::vec2(size.x, w), color);
    // Left & right inner edges
    const float innerHeight = std::max(size.y - w * 2.0f, 0.0f);
    if (innerHeight > 0.0f) {
        renderer.DrawQuad(glm::vec2(bounds.min.x + w * 0.5f, center.y), 0.0f, glm::vec2(w, innerHeight), color);
        renderer.DrawQuad(glm::vec2(bounds.max.x - w * 0.5f, center.y), 0.0f, glm::vec2(w, innerHeight), color);
    }
}

Aabb CameraViewBounds(const Camera& view) {
    return view.ViewBoundsXY();
}

}  // namespace

Aabb UiRectInBounds(const UiComponent& widget, const Aabb& parentBounds) {
    const glm::vec2 parentSize = parentBounds.max - parentBounds.min;
    const glm::vec2 aMin(std::min(widget.anchorMin.x, widget.anchorMax.x), std::min(widget.anchorMin.y, widget.anchorMax.y));
    const glm::vec2 aMax(std::max(widget.anchorMin.x, widget.anchorMax.x), std::max(widget.anchorMin.y, widget.anchorMax.y));
    const glm::vec2 anchorSpan = (aMax - aMin) * parentSize;
    const glm::vec2 size(
        std::max(anchorSpan.x + widget.size.x, 0.0f),
        std::max(anchorSpan.y + widget.size.y, 0.0f));
    const glm::vec2 anchorRef = parentBounds.min + (aMin + (aMax - aMin) * widget.pivot) * parentSize;
    const glm::vec2 origin = anchorRef + widget.offset - widget.pivot * size;
    Aabb bounds;
    bounds.min = origin;
    bounds.max = origin + size;
    return bounds;
}

Aabb UiRect(const UiComponent& widget, const Camera& view) {
    return UiRectInBounds(widget, CameraViewBounds(view));
}

bool Scene::IsUiVisible(EntityId id) const {
    const Entity* current = Find(id);
    if (current == nullptr || !current->ui) {
        return false;
    }
    int guard = 0;
    while (current != nullptr && guard < 64) {
        if (!current->active) {
            return false;
        }
        if (current->ui && !current->ui->visible) {
            return false;
        }
        if (current->parent == kNullEntity) {
            break;
        }
        current = Find(current->parent);
        ++guard;
    }
    return true;
}

Aabb Scene::UiEntityRect(EntityId id, const Camera& view) const {
    const Entity* entity = Find(id);
    if (entity == nullptr || !entity->ui) {
        return CameraViewBounds(view);
    }
    // Walk up to find the nearest ancestor with a UiComponent.
    EntityId parentUi = kNullEntity;
    EntityId cursor = entity->parent;
    int guard = 0;
    while (cursor != kNullEntity && guard < 64) {
        const Entity* ancestor = Find(cursor);
        if (ancestor == nullptr) {
            break;
        }
        if (ancestor->ui) {
            parentUi = ancestor->id;
            break;
        }
        cursor = ancestor->parent;
        ++guard;
    }
    const Aabb parentBounds = parentUi != kNullEntity ? UiEntityRect(parentUi, view) : CameraViewBounds(view);
    return UiRectInBounds(*entity->ui, parentBounds);
}

std::vector<EntityId> Scene::SortedUiEntities() const {
    struct Entry {
        EntityId id = kNullEntity;
        int zOrder = 0;
        int depth = 0;
        std::size_t index = 0;
    };
    std::vector<Entry> entries;
    entries.reserve(m_Entities.size());
    for (std::size_t i = 0; i < m_Entities.size(); ++i) {
        const Entity& entity = m_Entities[i];
        if (!entity.ui || !IsUiVisible(entity.id)) {
            continue;
        }
        int depth = 0;
        EntityId cursor = entity.parent;
        while (cursor != kNullEntity && depth < 64) {
            const Entity* ancestor = Find(cursor);
            if (ancestor == nullptr) {
                break;
            }
            ++depth;
            cursor = ancestor->parent;
        }
        entries.push_back(Entry{entity.id, entity.ui->zOrder, depth, i});
    }
    std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        if (a.zOrder != b.zOrder) {
            return a.zOrder < b.zOrder;
        }
        if (a.depth != b.depth) {
            return a.depth < b.depth;
        }
        return a.index < b.index;
    });
    std::vector<EntityId> result;
    result.reserve(entries.size());
    for (const Entry& entry : entries) {
        result.push_back(entry.id);
    }
    return result;
}

void Scene::BeginPlay() {
    m_UiFocus = kNullEntity;
    m_UiHoldLeft = false;
    m_UiHoldRight = false;
    m_UiHoldUp = false;
    m_UiHoldDown = false;
    m_UiHoldSubmit = false;
    m_UiHoldClick = false;
    m_ParticlePools.clear();
    m_AudioVoices.clear();
    for (Entity& entity : m_Entities) {
        if (entity.animator) {
            entity.animator->current.clear();
            entity.animator->time = 0.0f;
            entity.animator->previousTime = 0.0f;
            entity.animator->previous.clear();
            entity.animator->blend = 1.0f;
            entity.animator->blendDuration = 0.0f;
            entity.animator->blendElapsed = 0.0f;
            entity.animator->previousLoop = true;
            entity.animator->previousSpeed = 1.0f;
            for (AnimatorParameter& parameter : entity.animator->parameters) {
                parameter.trigger = false;
            }
        }
        if (entity.sprite) {
            entity.sprite->blendAnimation.clear();
            entity.sprite->blendFrame = 0;
            entity.sprite->blendAccumulator = 0.0f;
            entity.sprite->blendWeight = 1.0f;
        }
        if (entity.ui) {
            entity.ui->hovered = false;
            entity.ui->focused = false;
            entity.ui->clicked = false;
        }
        if (entity.audioSource) {
            entity.audioSource->voice = {};
            entity.audioSource->started = false;
        }
        if (entity.camera2D) {
            entity.camera2D->trauma = 0.0f;
            entity.camera2D->shakeTime = 0.0f;
            entity.camera2D->shakeOffset = glm::vec2(0.0f);
            entity.camera2D->shakeAngleRadians = 0.0f;
        }
        if (entity.camera3D) {
            entity.camera3D->trauma = 0.0f;
            entity.camera3D->shakeTime = 0.0f;
            entity.camera3D->shakeOffset = glm::vec3(0.0f);
            entity.camera3D->shakeEuler = glm::vec3(0.0f);
            entity.camera3D->hasPose = false;
            entity.camera3D->currentDistance = entity.camera3D->distance;
        }
    }
}

void Scene::UpdateAudio(AudioEngine& audio, const ResourceManager& resources, const Camera& listener) {
    audio.SetListener(listener.Position(), listener.Forward(), listener.Up());

    for (auto it = m_AudioVoices.begin(); it != m_AudioVoices.end();) {
        const Entity* entity = Find(it->first);
        if (entity == nullptr || !entity->audioSource || !IsActiveInHierarchy(entity->id)) {
            audio.Stop(it->second);
            it = m_AudioVoices.erase(it);
        } else {
            ++it;
        }
    }

    for (Entity& entity : m_Entities) {
        if (!entity.audioSource) {
            continue;
        }
        AudioSourceComponent& source = *entity.audioSource;
        if (!IsActiveInHierarchy(entity.id)) {
            if (!source.voice.IsNull()) {
                audio.Stop(source.voice);
                source.voice = {};
            }
            m_AudioVoices.erase(entity.id);
            continue;
        }

        const glm::vec3 worldPos = GetWorldTransform(entity.id).position;
        if (source.playOnStart && !source.started && source.voice.IsNull()) {
            const Sound* clip = resources.Get(source.sound);
            if (clip != nullptr) {
                SpatialAudioParams spatial;
                spatial.position = worldPos;
                spatial.minDistance = source.minDistance;
                spatial.maxDistance = source.maxDistance;
                spatial.rolloff = source.rolloff;
                spatial.model = source.rolloffModel;
                spatial.enabled = source.spatial;

                const std::string_view label = entity.name.empty() ? std::string_view("AudioSource") : std::string_view(entity.name);
                source.voice = audio.PlaySpatial(*clip, source.volume, source.loop, source.bus, spatial, label);
                if (!source.voice.IsNull()) {
                    audio.SetPitch(source.voice, source.pitch);
                    m_AudioVoices[entity.id] = source.voice;
                }
            }
            source.started = true;
            continue;
        }

        if (!source.voice.IsNull()) {
            if (!audio.IsPlaying(source.voice)) {
                source.voice = {};
                m_AudioVoices.erase(entity.id);
            } else {
                audio.SetVolume(source.voice, source.volume);
                audio.SetPitch(source.voice, source.pitch);
                audio.SetLooping(source.voice, source.loop);
                audio.SetSpatializationEnabled(source.voice, source.spatial);
                audio.SetPosition(source.voice, worldPos);
                audio.SetDistanceAttenuation(
                    source.voice,
                    source.minDistance,
                    source.maxDistance,
                    source.rolloff,
                    source.rolloffModel);
                m_AudioVoices[entity.id] = source.voice;
            }
        }
    }
}

void Scene::AdvanceAnimators(float dt, const ResourceManager& resources) {
    const auto wrap = [](float time, float duration, bool loop) {
        if (!(duration > 0.0f)) {
            return std::max(0.0f, time);
        }
        if (!loop) {
            return std::clamp(time, 0.0f, duration);
        }
        time = std::fmod(time, duration);
        if (time < 0.0f) {
            time += duration;
        }
        return time;
    };

    for (Entity& entity : m_Entities) {
        if (!entity.animator || !IsActiveInHierarchy(entity.id)) {
            continue;
        }
        AnimatorComponent& animator = *entity.animator;
        const bool starting = animator.current.empty();
        if (animator.current.empty()) {
            animator.current = animator.entry;
            if (animator.current.empty() && !animator.states.empty()) {
                animator.current = animator.states.front().name;
            }
        }
        const AnimatorState* state = FindState(animator, animator.current);
        if (state == nullptr) {
            continue;
        }

        const AnimatorTransition* taken = nullptr;
        for (const AnimatorTransition& transition : state->transitions) {
            if (transition.to.empty() || transition.conditions.empty()) {
                continue;
            }
            bool matched = true;
            for (const AnimatorCondition& condition : transition.conditions) {
                if (!ConditionMatches(condition, animator)) {
                    matched = false;
                    break;
                }
            }
            if (matched) {
                taken = &transition;
                break;
            }
        }

        bool changed = false;
        if (taken != nullptr) {
            changed = taken->to != animator.current;
            if (changed) {
                animator.previous = state->clip;
                animator.previousTime = animator.time;
                animator.previousLoop = state->loop;
                animator.previousSpeed = state->speed;
                animator.time = 0.0f;
                animator.blendElapsed = 0.0f;
                animator.blendDuration = std::max(0.0f, taken->blendDuration);
                animator.blend = animator.blendDuration > 0.0f ? 0.0f : 1.0f;
                if (entity.sprite && animator.blend < 1.0f) {
                    entity.sprite->blendAnimation = entity.sprite->animation;
                    entity.sprite->blendFrame = entity.sprite->frame;
                    entity.sprite->blendAccumulator = entity.sprite->accumulator;
                    entity.sprite->blendWeight = 0.0f;
                }
            }
            animator.current = taken->to;
            for (const AnimatorCondition& condition : taken->conditions) {
                if (condition.op != AnimatorCompare::True) {
                    continue;
                }
                AnimatorParameter* parameter = FindParameter(animator, condition.parameter);
                if (parameter != nullptr && parameter->type == AnimatorParamType::Trigger) {
                    parameter->trigger = false;
                }
            }
        }

        const AnimatorState* landed = FindState(animator, animator.current);
        if (landed != nullptr) {
            ApplyClip(entity, landed->clip, changed || starting);
        }

        const float speed = landed != nullptr ? landed->speed : 1.0f;
        animator.time += dt * std::max(speed, 0.0f);
        if (animator.blendDuration > 0.0f && animator.blend < 1.0f) {
            animator.blendElapsed += dt;
            animator.blend = std::min(1.0f, animator.blendElapsed / animator.blendDuration);
            animator.previousTime += dt * std::max(animator.previousSpeed, 0.0f);
        } else {
            animator.blend = 1.0f;
        }

        const Skeleton* skeleton = nullptr;
        if (entity.mesh) {
            if (const Mesh* mesh = resources.Get(entity.mesh->mesh)) {
                if (!mesh->GetSkeleton().empty()) {
                    skeleton = &mesh->GetSkeleton();
                }
            }
        }
        if (skeleton != nullptr && landed != nullptr) {
            if (const SkeletalClip* clip = skeleton->FindClip(landed->clip)) {
                animator.time = wrap(animator.time, clip->duration, landed->loop);
            }
        }
        if (skeleton != nullptr && !animator.previous.empty()) {
            if (const SkeletalClip* clip = skeleton->FindClip(animator.previous)) {
                animator.previousTime = wrap(animator.previousTime, clip->duration, animator.previousLoop);
            }
        }
        if (entity.sprite) {
            entity.sprite->blendWeight = animator.blend;
            if (animator.blend >= 1.0f) {
                entity.sprite->blendAnimation.clear();
                entity.sprite->blendFrame = 0;
                entity.sprite->blendAccumulator = 0.0f;
            }
        }
    }
}

void Scene::UpdateUi(const ActionMap* actions, const Camera* view, EventBus* events) {
    for (Entity& entity : m_Entities) {
        if (!entity.ui) {
            continue;
        }
        entity.ui->hovered = false;
        entity.ui->focused = false;
        entity.ui->clicked = false;
    }
    if (view == nullptr) {
        return;
    }

    const std::vector<EntityId> ordered = SortedUiEntities();

    EntityId under = kNullEntity;
    if (m_Pointer.over) {
        for (auto it = ordered.rbegin(); it != ordered.rend(); ++it) {
            const Entity* entity = Find(*it);
            if (entity == nullptr || !entity->ui || entity->ui->kind != UiWidget::Button) {
                continue;
            }
            if (PointInRect(UiEntityRect(entity->id, *view), m_Pointer.world)) {
                under = entity->id;
                break;
            }
        }
    }
    if (Entity* hovered = Find(under); hovered != nullptr && hovered->ui) {
        hovered->ui->hovered = true;
        m_UiFocus = hovered->id;
    }

    const auto activate = [&](Entity& entity) {
        if (!entity.ui || entity.ui->clicked) {
            return;
        }
        entity.ui->clicked = true;
        m_UiFocus = entity.id;
        if (events != nullptr) {
            events->Enqueue(UiClickEvent{entity.id});
        }
    };

    if (actions != nullptr && DirectionPressed(*actions, "ui_click", m_UiHoldClick)) {
        if (Entity* target = Find(under); target != nullptr) {
            activate(*target);
        }
    }

    int dirX = 0;
    int dirY = 0;
    if (actions != nullptr) {
        if (DirectionPressed(*actions, "ui_left", m_UiHoldLeft)) {
            dirX -= 1;
        }
        if (DirectionPressed(*actions, "ui_right", m_UiHoldRight)) {
            dirX += 1;
        }
        if (DirectionPressed(*actions, "ui_down", m_UiHoldDown)) {
            dirY -= 1;
        }
        if (DirectionPressed(*actions, "ui_up", m_UiHoldUp)) {
            dirY += 1;
        }
    }

    if (dirX != 0 || dirY != 0) {
        EntityId next = kNullEntity;
        const Entity* from = Find(m_UiFocus);
        if (from == nullptr || !from->ui || from->ui->kind != UiWidget::Button || !IsUiVisible(from->id)) {
            float best = -1.0e9f;
            for (const EntityId id : ordered) {
                const Entity* entity = Find(id);
                if (entity == nullptr || !entity->ui || entity->ui->kind != UiWidget::Button) {
                    continue;
                }
                const glm::vec2 center = RectCenter(UiEntityRect(entity->id, *view));
                const float score = -(center.x * static_cast<float>(dirX) + center.y * static_cast<float>(dirY));
                if (score > best) {
                    best = score;
                    next = entity->id;
                }
            }
        } else {
            const glm::vec2 origin = RectCenter(UiEntityRect(from->id, *view));
            float best = 1.0e9f;
            for (const EntityId id : ordered) {
                if (id == from->id) {
                    continue;
                }
                const Entity* entity = Find(id);
                if (entity == nullptr || !entity->ui || entity->ui->kind != UiWidget::Button) {
                    continue;
                }
                const glm::vec2 delta = RectCenter(UiEntityRect(entity->id, *view)) - origin;
                const float along = delta.x * static_cast<float>(dirX) + delta.y * static_cast<float>(dirY);
                if (along <= 0.01f) {
                    continue;
                }
                const float lateral = std::abs(delta.x * static_cast<float>(dirY) - delta.y * static_cast<float>(dirX));
                const float score = lateral * 4.0f + along;
                if (score < best) {
                    best = score;
                    next = entity->id;
                }
            }
        }
        if (next != kNullEntity) {
            m_UiFocus = next;
        }
    }

    if (actions != nullptr && DirectionPressed(*actions, "ui_submit", m_UiHoldSubmit)) {
        if (Entity* focused = Find(m_UiFocus);
            focused != nullptr && focused->ui && focused->ui->kind == UiWidget::Button && IsUiVisible(focused->id)) {
            activate(*focused);
        }
    }

    if (Entity* focused = Find(m_UiFocus);
        focused != nullptr && focused->ui && focused->ui->kind == UiWidget::Button && IsUiVisible(focused->id)) {
        focused->ui->focused = true;
    }
}

void Scene::RenderUi(
    Renderer2D& renderer,
    const Font& font,
    const Camera& view,
    const ResourceManager* resources) const {
    const std::vector<EntityId> ordered = SortedUiEntities();
    for (const EntityId id : ordered) {
        const Entity* entity = Find(id);
        if (entity == nullptr || !entity->ui) {
            continue;
        }
        const UiComponent& widget = *entity->ui;
        const Aabb bounds = UiEntityRect(id, view);
        const glm::vec2 center = RectCenter(bounds);
        const glm::vec2 size = bounds.max - bounds.min;

        if (widget.kind == UiWidget::Label) {
            UseSurface(renderer, nullptr, BlendMode::Alpha, nullptr);
            const Font* labelFont = ResolveFont(resources, widget.font, font);
            DrawTextInBounds(
                renderer,
                *labelFont,
                widget.text,
                bounds,
                widget.textSize,
                StyleForUi(widget, widget.color),
                widget.textAlign);
            continue;
        }

        UseSurface(renderer, resources, widget.blend, &widget.shader);

        const Texture* texture = nullptr;
        glm::vec2 uvMin(0.0f, 0.0f);
        glm::vec2 uvMax(1.0f, 1.0f);
        if (resources != nullptr && !widget.asset.IsNull()) {
            if (const SpriteAsset* sprite = resources->Get(widget.asset)) {
                const TextureRegion region = sprite->Frame(widget.frame);
                texture = region.texture;
                uvMin = region.uvMin;
                uvMax = region.uvMax;
            }
        }

        if (widget.kind == UiWidget::Bar) {
            renderer.DrawQuad(center, 0.0f, size, widget.color);
            const float amount = std::clamp(widget.value, 0.0f, 1.0f);
            const float fillWidth = size.x * amount;
            if (fillWidth > 0.0f) {
                renderer.DrawQuad(
                    glm::vec2(bounds.min.x + fillWidth * 0.5f, center.y),
                    0.0f,
                    glm::vec2(fillWidth, size.y),
                    widget.fill);
            }
        } else if (widget.kind == UiWidget::Image) {
            if (texture != nullptr) {
                renderer.DrawQuad(center, 0.0f, size, widget.color, texture, uvMin, uvMax);
            } else {
                renderer.DrawQuad(center, 0.0f, size, widget.color);
            }
        } else {
            glm::vec4 color = widget.color;
            if (widget.kind == UiWidget::Button && (widget.hovered || widget.focused)) {
                if (widget.hoverColor.a > 0.0f) {
                    color = widget.hoverColor;
                } else {
                    color.r = std::min(color.r + 0.16f, 1.0f);
                    color.g = std::min(color.g + 0.16f, 1.0f);
                    color.b = std::min(color.b + 0.16f, 1.0f);
                }
            }
            if (texture != nullptr) {
                renderer.DrawQuad(center, 0.0f, size, color, texture, uvMin, uvMax);
            } else {
                renderer.DrawQuad(center, 0.0f, size, color);
            }
        }

        DrawBorder(renderer, bounds, widget.borderWidth, widget.borderColor);

        if (widget.kind == UiWidget::Button || widget.kind == UiWidget::Bar) {
            UseSurface(renderer, nullptr, BlendMode::Alpha, nullptr);
            const Font* labelFont = ResolveFont(resources, widget.font, font);
            DrawTextInBounds(
                renderer,
                *labelFont,
                widget.text,
                bounds,
                widget.textSize,
                StyleForUi(widget, widget.textColor),
                widget.textAlign);
        }
    }
    UseSurface(renderer, nullptr, BlendMode::Alpha, nullptr);
}

}  // namespace hyko
