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
    const Entity* parentEntity = parent != kNullEntity ? Find(parent) : nullptr;
    if (parentEntity == nullptr) {
        parent = kNullEntity;
    }

    Entity entity;
    entity.id = m_NextId++;
    entity.parent = parent;
    entity.name = std::move(name);
    entity.sceneId = parentEntity != nullptr ? parentEntity->sceneId : m_ActiveSceneId;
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

        const auto remapField = [&](auto& self, ScriptField& field) -> void {
            if (field.type == ScriptFieldType::Entity) {
                if (field.entity == kNullEntity) {
                    return;
                }
                const auto fit = remap.find(field.entity);
                field.entity = fit != remap.end() ? fit->second : kNullEntity;
                return;
            }
            if (field.type == ScriptFieldType::Vector) {
                for (ScriptField& element : field.elements) {
                    self(self, element);
                }
            }
        };
        for (ScriptComponent& script : entity.scripts) {
            for (ScriptField& field : script.fields) {
                remapField(remapField, field);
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
    m_LoadedScenes = std::move(incoming.m_LoadedScenes);
    m_ActiveSceneId = std::move(incoming.m_ActiveSceneId);
    m_Layers = std::move(layers);
    m_PostProcess = incoming.m_PostProcess;
    m_NextId = nextId;
    if (m_NextId == kNullEntity) {
        m_NextId = 1;
    }
    m_Pointer = {};
    m_ParticlePools.clear();
}

void Scene::SetPrimaryScene(std::string id, std::string name, std::filesystem::path path) {
    const std::string oldPrimary = m_LoadedScenes.empty() ? std::string{} : m_LoadedScenes.front().id;
    for (Entity& entity : m_Entities) {
        if (entity.sceneId.empty() || entity.sceneId == oldPrimary) {
            entity.sceneId = id;
        }
    }
    if (m_LoadedScenes.empty()) {
        m_LoadedScenes.push_back(LoadedScene{id, std::move(name), std::move(path)});
    } else {
        m_LoadedScenes.front() = LoadedScene{id, std::move(name), std::move(path)};
    }
    if (m_ActiveSceneId.empty() || m_ActiveSceneId == oldPrimary) {
        m_ActiveSceneId = std::move(id);
    }
}

bool Scene::LoadAdditive(Scene incoming, std::string id, std::string name, std::filesystem::path path) {
    if (id.empty() || IsSceneLoaded(id)) {
        return false;
    }
    if (m_LoadedScenes.empty()) {
        m_LoadedScenes.push_back(LoadedScene{"", "Main Scene", {}});
    }

    EntityId nextId = m_NextId;
    if (nextId == kNullEntity) {
        nextId = 1;
    }
    std::unordered_map<EntityId, EntityId> remap;
    remap.reserve(incoming.m_Entities.size());
    for (const Entity& entity : incoming.m_Entities) {
        remap.emplace(entity.id, nextId++);
    }

    m_Entities.reserve(m_Entities.size() + incoming.m_Entities.size());
    for (Entity& entity : incoming.m_Entities) {
        const auto it = remap.find(entity.id);
        if (it == remap.end()) {
            continue;
        }
        entity.id = it->second;
        entity.sceneId = id;
        if (entity.parent != kNullEntity) {
            const auto pit = remap.find(entity.parent);
            entity.parent = pit != remap.end() ? pit->second : kNullEntity;
        }
        if (entity.camera2D && entity.camera2D->followTarget != kNullEntity) {
            const auto fit = remap.find(entity.camera2D->followTarget);
            entity.camera2D->followTarget = fit != remap.end() ? fit->second : kNullEntity;
        }
        const auto remapField = [&](auto& self, ScriptField& field) -> void {
            if (field.type == ScriptFieldType::Entity) {
                if (field.entity == kNullEntity) {
                    return;
                }
                const auto fit = remap.find(field.entity);
                field.entity = fit != remap.end() ? fit->second : kNullEntity;
                return;
            }
            if (field.type == ScriptFieldType::Vector) {
                for (ScriptField& element : field.elements) {
                    self(self, element);
                }
            }
        };
        for (ScriptComponent& script : entity.scripts) {
            for (ScriptField& field : script.fields) {
                remapField(remapField, field);
            }
        }
        m_Entities.push_back(std::move(entity));
    }

    for (const SortingLayer& layer : incoming.m_Layers) {
        if (!layer.name.empty() && LayerByName(m_Layers, layer.name) < 0) {
            m_Layers.push_back(layer);
        }
    }

    m_NextId = nextId;
    m_LoadedScenes.push_back(LoadedScene{std::move(id), std::move(name), std::move(path)});
    RebuildEntityIndex();
    return true;
}

bool Scene::UnloadScene(std::string_view id) {
    const auto slotIt = std::find_if(
        m_LoadedScenes.begin(),
        m_LoadedScenes.end(),
        [&](const LoadedScene& slot) { return slot.id == id; });
    if (slotIt == m_LoadedScenes.end()) {
        return false;
    }

    // Persistent entities and their descendants survive unload.
    std::vector<EntityId> keepList;
    for (const Entity& entity : m_Entities) {
        if (entity.persistent) {
            CollectDescendants(entity.id, keepList);
        }
    }
    std::unordered_set<EntityId> keepSet(keepList.begin(), keepList.end());

    std::unordered_set<EntityId> removed;
    for (const Entity& entity : m_Entities) {
        if (entity.sceneId == id && !keepSet.contains(entity.id)) {
            removed.insert(entity.id);
        }
    }

    m_Entities.erase(
        std::remove_if(
            m_Entities.begin(),
            m_Entities.end(),
            [&](const Entity& entity) { return removed.contains(entity.id); }),
        m_Entities.end());

    m_LoadedScenes.erase(slotIt);
    const std::string fallbackId = m_LoadedScenes.empty() ? std::string{} : m_LoadedScenes.front().id;
    for (Entity& entity : m_Entities) {
        if (removed.contains(entity.parent)) {
            entity.parent = kNullEntity;
        }
        if (entity.sceneId == id) {
            entity.sceneId = fallbackId;
        }
    }
    if (m_ActiveSceneId == id) {
        m_ActiveSceneId = fallbackId;
    }
    RebuildEntityIndex();
    return true;
}

bool Scene::SetActiveScene(std::string_view id) {
    if (!IsSceneLoaded(id)) {
        return false;
    }
    m_ActiveSceneId = std::string(id);
    return true;
}

bool Scene::IsSceneLoaded(std::string_view id) const {
    return std::any_of(
        m_LoadedScenes.begin(),
        m_LoadedScenes.end(),
        [&](const LoadedScene& slot) { return slot.id == id; });
}

bool Scene::MoveEntityToScene(EntityId id, std::string_view targetSceneId) {
    Entity* root = Find(id);
    if (root == nullptr) {
        return false;
    }
    if (root->parent != kNullEntity) {
        const Entity* parent = Find(root->parent);
        if (parent == nullptr || parent->sceneId != targetSceneId) {
            root->parent = kNullEntity;
        }
    }
    std::vector<EntityId> subtree;
    CollectDescendants(id, subtree);
    for (EntityId memberId : subtree) {
        if (Entity* member = Find(memberId)) {
            member->sceneId = std::string(targetSceneId);
        }
    }
    return true;
}

Scene Scene::ExtractSubScene(std::string_view id) const {
    Scene out;
    const bool isPrimary = !m_LoadedScenes.empty() && m_LoadedScenes.front().id == id;
    std::vector<Entity> copied;
    for (const Entity& entity : m_Entities) {
        if (entity.sceneId == id || (isPrimary && entity.sceneId.empty())) {
            copied.push_back(entity);
        }
    }
    out.Reset(std::move(copied), m_NextId);
    out.SetLayers(m_Layers);
    out.SetPhysics2D(m_Physics2D);
    out.SetPhysics3D(m_Physics3D);
    out.SetNavMeshBake(m_NavMeshBake);
    out.SetLighting2D(m_Lighting2D);
    out.SetPostProcess(m_PostProcess);
    return out;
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


std::vector<EntityId> Scene::Children(EntityId parent) const {
    std::vector<EntityId> children;
    for (const Entity& entity : m_Entities) {
        if (entity.parent == parent) {
            children.push_back(entity.id);
        }
    }
    return children;
}

void Scene::SetPoseInterpolation(float alpha2D, float alpha3D) {
    m_PoseAlpha2D = alpha2D;
    m_PoseAlpha3D = alpha3D;
}

TransformComponent Scene::VisualLocal(const TransformComponent& transform) const {
    const float alpha = transform.smoothing == PoseSmoothing::Physics2D ? m_PoseAlpha2D : m_PoseAlpha3D;
    if (transform.smoothing == PoseSmoothing::Off || !(alpha >= 0.0f)) {
        return transform;
    }
    const float t = std::clamp(alpha, 0.0f, 1.0f);
    TransformComponent visual = transform;
    visual.position = glm::mix(transform.previousPosition, transform.position, t);
    visual.rotation = glm::normalize(glm::slerp(transform.previousRotation, transform.rotation, t));
    return visual;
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
        chain.push_back(entity->transform ? VisualLocal(*entity->transform) : TransformComponent{});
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
}  // namespace hyko
