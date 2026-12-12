#include "hyko/Scene.h"

#include "hyko/ActionMap.h"
#include "hyko/AudioEngine.h"
#include "hyko/EventBus.h"
#include "hyko/Events.h"
#include "hyko/Font.h"
#include "hyko/Localization.h"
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

    const auto drawUntexturedOrQuad = [&](const glm::vec4& tint, const Texture* texture, const glm::vec2& uvMin, const glm::vec2& uvMax) {
        if (texture != nullptr) {
            renderer.DrawQuad(drawTransform, tint, texture, uvMin, uvMax);
            return;
        }
        switch (sprite.shape) {
        case ShapeKind::Square:
            renderer.DrawQuad(drawTransform, tint, nullptr);
            break;
        case ShapeKind::Circle:
            renderer.DrawCircle(drawTransform, tint);
            break;
        case ShapeKind::Triangle:
            renderer.DrawTriangle(drawTransform, tint);
            break;
        case ShapeKind::Diamond:
            renderer.DrawDiamond(drawTransform, tint);
            break;
        case ShapeKind::Hexagon:
            renderer.DrawRegularPolygon(drawTransform, tint, 6);
            break;
        case ShapeKind::Star:
            renderer.DrawStar(drawTransform, tint);
            break;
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
        drawUntexturedOrQuad(tint, texture, uvMin, uvMax);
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
        drawUntexturedOrQuad(tint, texture, uvMin, uvMax);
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


void Scene::DrawWorldText(
    const Entity& entity,
    Renderer2D& renderer,
    const ResourceManager& resources,
    const Font* fallback) const {
    if (!entity.text || entity.text->size <= 0.0f) {
        return;
    }
    const TextComponent& text = *entity.text;
    const std::string display = (!text.locId.empty() && m_Localization != nullptr)
        ? m_Localization->Get(text.locId, text.text)
        : text.text;
    if (display.empty()) {
        return;
    }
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

    const glm::vec2 measured = font->Measure(display, text.size, text.align);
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
    font->Draw(renderer, display, origin, axisX, axisY, text.size, style, text.align);
    if (perspective) {
        renderer.SetDepthTest(false);
    }
}
}  // namespace hyko
