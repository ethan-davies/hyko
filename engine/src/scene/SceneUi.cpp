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
