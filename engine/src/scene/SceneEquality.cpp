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

bool SameSubTexture(const SubTexture& a, const SubTexture& b) {
    return a.texture == b.texture && a.uvMin == b.uvMin && a.uvMax == b.uvMax;
}

bool SameSprite(const SpriteComponent& a, const SpriteComponent& b) {
    return a.tint == b.tint && a.shape == b.shape && a.spritePath == b.spritePath && a.asset == b.asset &&
        a.animation == b.animation && a.frame == b.frame && a.framesPerSecond == b.framesPerSecond &&
        a.accumulator == b.accumulator && a.sortingLayer == b.sortingLayer && a.orderInLayer == b.orderInLayer &&
        a.flipX == b.flipX && a.flipY == b.flipY && a.blend == b.blend && a.shader == b.shader &&
        a.normalMapPath == b.normalMapPath && a.normalMap == b.normalMap &&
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
        a->rectMin == b->rectMin && a->rectMax == b->rectMax && a->primary == b->primary &&
        a->uiScale == b->uiScale && a->uiReference == b->uiReference && a->uiMatch == b->uiMatch;
}

bool SameEntity(const Entity& a, const Entity& b) {
    if (a.id != b.id || a.parent != b.parent || a.name != b.name || a.tag != b.tag || a.active != b.active ||
        a.persistent != b.persistent || a.prefab != b.prefab || !SameOptional(a.transform, b.transform)) {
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
    if (a.navAgent2D != b.navAgent2D || a.navAgent3D != b.navAgent3D || a.offMeshLink3D != b.offMeshLink3D) {
        return false;
    }
    if (a.twoBoneIk != b.twoBoneIk || a.lookAtIk != b.lookAtIk) {
        return false;
    }
    return a.scripts == b.scripts;
}

}  // namespace

bool Scene::operator==(const Scene& other) const {
    if (m_NextId != other.m_NextId || m_Entities.size() != other.m_Entities.size() || m_Layers != other.m_Layers ||
        m_Physics2D != other.m_Physics2D || m_Physics3D != other.m_Physics3D || m_NavMeshBake != other.m_NavMeshBake ||
        m_Lighting2D != other.m_Lighting2D || m_PostProcess != other.m_PostProcess) {
        return false;
    }
    for (std::size_t index = 0; index < m_Entities.size(); ++index) {
        if (!SameEntity(m_Entities[index], other.m_Entities[index])) {
            return false;
        }
    }
    return true;
}
}  // namespace hyko
