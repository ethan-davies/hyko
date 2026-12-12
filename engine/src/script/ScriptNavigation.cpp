#include "script/ScriptRuntimeImpl.h"

#include "hyko/Navigation2D.h"
#include "hyko/Navigation3D.h"

#include <algorithm>

namespace hyko {

int ScriptRuntime::Impl::FindPath2D(
    const HykoVec2* start,
    const HykoVec2* goal,
    int allowDiagonal,
    HykoVec2* out,
    int capacity) {
    if (services.scene == nullptr || start == nullptr || goal == nullptr || out == nullptr || capacity <= 0) {
        return 0;
    }
    NavGrid2D grid;
    if (!BuildNavGrid2D(*services.scene, kNullEntity, grid)) {
        return 0;
    }
    NavPathOptions2D options;
    options.allowDiagonal = allowDiagonal != 0;
    options.cornerCutPrevention = true;
    const std::vector<glm::vec2> path =
        grid.FindPath(glm::vec2(start->x, start->y), glm::vec2(goal->x, goal->y), options);
    const int count = std::min(static_cast<int>(path.size()), capacity);
    for (int i = 0; i < count; ++i) {
        out[i] = HykoVec2{path[static_cast<std::size_t>(i)].x, path[static_cast<std::size_t>(i)].y};
    }
    return count;
}

int ScriptRuntime::Impl::SetNavDestination2D(EntityId id, const HykoVec2* goal) {
    if (services.scene == nullptr || goal == nullptr) {
        return 0;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr) {
        return 0;
    }
    if (!entity->navAgent2D) {
        if (!services.scene->AddComponent(id, ComponentType::NavAgent2D)) {
            return 0;
        }
        entity = services.scene->Find(id);
        if (entity == nullptr || !entity->navAgent2D) {
            return 0;
        }
    }
    entity->navAgent2D->destination = glm::vec2(goal->x, goal->y);
    entity->navAgent2D->hasDestination = true;
    entity->navAgent2D->pathDirty = true;
    entity->navAgent2D->path.clear();
    entity->navAgent2D->waypointIndex = 0;
    return 1;
}

void ScriptRuntime::Impl::ClearNavDestination2D(EntityId id) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->navAgent2D) {
        return;
    }
    entity->navAgent2D->hasDestination = false;
    entity->navAgent2D->pathDirty = false;
    entity->navAgent2D->path.clear();
    entity->navAgent2D->waypointIndex = 0;
}

int ScriptRuntime::Impl::NavAgentHasPath2D(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->navAgent2D) {
        return 0;
    }
    return (!entity->navAgent2D->path.empty() || entity->navAgent2D->hasDestination) ? 1 : 0;
}

int ScriptRuntime::Impl::FindPath3D(const HykoVec3* start, const HykoVec3* goal, HykoVec3* out, int capacity) {
    if (navigation3D == nullptr || start == nullptr || goal == nullptr || out == nullptr || capacity <= 0) {
        return 0;
    }
    const std::vector<glm::vec3> path = navigation3D->FindPath(
        glm::vec3(start->x, start->y, start->z),
        glm::vec3(goal->x, goal->y, goal->z));
    const int count = std::min(static_cast<int>(path.size()), capacity);
    for (int i = 0; i < count; ++i) {
        out[i] = HykoVec3{
            path[static_cast<std::size_t>(i)].x,
            path[static_cast<std::size_t>(i)].y,
            path[static_cast<std::size_t>(i)].z};
    }
    return count;
}

int ScriptRuntime::Impl::SetNavDestination3D(EntityId id, const HykoVec3* goal) {
    if (services.scene == nullptr || goal == nullptr) {
        return 0;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr) {
        return 0;
    }
    if (!entity->navAgent3D) {
        if (!services.scene->AddComponent(id, ComponentType::NavAgent3D)) {
            return 0;
        }
        entity = services.scene->Find(id);
        if (entity == nullptr || !entity->navAgent3D) {
            return 0;
        }
    }
    entity->navAgent3D->destination = glm::vec3(goal->x, goal->y, goal->z);
    entity->navAgent3D->hasDestination = true;
    if (navigation3D != nullptr) {
        navigation3D->RequestMove(id, entity->navAgent3D->destination);
    }
    return 1;
}

void ScriptRuntime::Impl::ClearNavDestination3D(EntityId id) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->navAgent3D) {
        return;
    }
    entity->navAgent3D->hasDestination = false;
    if (navigation3D != nullptr) {
        navigation3D->ClearMove(id);
    }
}

int ScriptRuntime::Impl::NavAgentHasPath3D(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->navAgent3D) {
        return 0;
    }
    return entity->navAgent3D->hasDestination ? 1 : 0;
}

int ScriptRuntime::Impl::BakeNavMesh3D() {
    if (services.scene == nullptr || navigation3D == nullptr) {
        return 0;
    }
    return navigation3D->Bake(*services.scene, services.scene->NavMeshBake()) ? 1 : 0;
}

}  // namespace hyko
