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
namespace {
bool DirectionPressed(const ActionMap& actions, const char* name, bool& held) {
    const bool now = actions.ActionValue(name) > 0.5f;
    const bool edge = now && !held;
    held = now;
    return edge;
}

bool EdgePressed(bool now, bool& held) {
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

glm::vec2 RectSize(const Aabb& bounds) {
    return glm::max(bounds.max - bounds.min, glm::vec2(0.0f));
}

Aabb IntersectRects(const Aabb& a, const Aabb& b) {
    Aabb out;
    out.min = glm::max(a.min, b.min);
    out.max = glm::min(a.max, b.max);
    if (out.max.x < out.min.x) {
        out.max.x = out.min.x;
    }
    if (out.max.y < out.min.y) {
        out.max.y = out.min.y;
    }
    return out;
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

float TextOriginX(const Font& font, std::string_view text, const Aabb& bounds, float size, TextAlign align) {
    const glm::vec2 measured = font.Measure(text, size, align);
    const float pad = std::min((bounds.max.x - bounds.min.x) * 0.1f, size * 0.4f);
    const glm::vec2 center = RectCenter(bounds);
    if (align == TextAlign::Left) {
        return bounds.min.x + pad;
    }
    if (align == TextAlign::Right) {
        return bounds.max.x - pad - measured.x;
    }
    return center.x - measured.x * 0.5f;
}

void DrawBorder(Renderer2D& renderer, const Aabb& bounds, float width, const glm::vec4& color) {
    if (width <= 0.0f || color.a <= 0.0f) {
        return;
    }
    const glm::vec2 size = RectSize(bounds);
    const float w = std::min(width, std::min(size.x, size.y) * 0.5f);
    if (w <= 0.0f) {
        return;
    }
    const glm::vec2 center = RectCenter(bounds);
    renderer.DrawQuad(glm::vec2(center.x, bounds.max.y - w * 0.5f), 0.0f, glm::vec2(size.x, w), color);
    renderer.DrawQuad(glm::vec2(center.x, bounds.min.y + w * 0.5f), 0.0f, glm::vec2(size.x, w), color);
    const float innerHeight = std::max(size.y - w * 2.0f, 0.0f);
    if (innerHeight > 0.0f) {
        renderer.DrawQuad(glm::vec2(bounds.min.x + w * 0.5f, center.y), 0.0f, glm::vec2(w, innerHeight), color);
        renderer.DrawQuad(glm::vec2(bounds.max.x - w * 0.5f, center.y), 0.0f, glm::vec2(w, innerHeight), color);
    }
}

int CodepointCount(std::string_view text) {
    int count = 0;
    for (unsigned char byte : text) {
        if ((byte & 0xC0u) != 0x80u) {
            ++count;
        }
    }
    return count;
}

int StepCodepoint(std::string_view text, int index, int direction) {
    const int size = static_cast<int>(text.size());
    index = std::clamp(index, 0, size);
    if (direction < 0) {
        if (index <= 0) {
            return 0;
        }
        --index;
        while (index > 0 && (static_cast<unsigned char>(text[static_cast<std::size_t>(index)]) & 0xC0u) == 0x80u) {
            --index;
        }
        return index;
    }
    if (index >= size) {
        return size;
    }
    ++index;
    while (index < size && (static_cast<unsigned char>(text[static_cast<std::size_t>(index)]) & 0xC0u) == 0x80u) {
        ++index;
    }
    return index;
}

void InsertText(std::string& text, int& caret, std::string_view typed, int maxChars) {
    if (typed.empty()) {
        return;
    }
    const int size = static_cast<int>(text.size());
    caret = std::clamp(caret, 0, size);
    const int room = maxChars - CodepointCount(text);
    if (room <= 0) {
        return;
    }
    std::string accepted;
    int taken = 0;
    for (std::size_t i = 0; i < typed.size();) {
        if (taken >= room) {
            break;
        }
        std::size_t next = i + 1;
        while (next < typed.size() && (static_cast<unsigned char>(typed[next]) & 0xC0u) == 0x80u) {
            ++next;
        }
        accepted.append(typed.substr(i, next - i));
        ++taken;
        i = next;
    }
    text.insert(static_cast<std::size_t>(caret), accepted);
    caret += static_cast<int>(accepted.size());
}

void DeleteBeforeCaret(std::string& text, int& caret) {
    const int size = static_cast<int>(text.size());
    caret = std::clamp(caret, 0, size);
    const int previous = StepCodepoint(text, caret, -1);
    if (previous == caret) {
        return;
    }
    text.erase(static_cast<std::size_t>(previous), static_cast<std::size_t>(caret - previous));
    caret = previous;
}

float SliderT(const UiComponent& widget) {
    const float span = widget.maxValue - widget.minValue;
    if (std::abs(span) <= 1.0e-6f) {
        return 0.0f;
    }
    return std::clamp((widget.value - widget.minValue) / span, 0.0f, 1.0f);
}

void SetSliderFromPoint(UiComponent& widget, const Aabb& bounds, const glm::vec2& point) {
    const float width = bounds.max.x - bounds.min.x;
    const float t = width > 1.0e-5f ? std::clamp((point.x - bounds.min.x) / width, 0.0f, 1.0f) : 0.0f;
    widget.value = widget.minValue + (widget.maxValue - widget.minValue) * t;
}

void NudgeSlider(UiComponent& widget, int direction) {
    const float span = widget.maxValue - widget.minValue;
    widget.value = std::clamp(widget.value + span * (static_cast<float>(direction) / 20.0f), std::min(widget.minValue, widget.maxValue), std::max(widget.minValue, widget.maxValue));
}

Aabb ContentBounds(const UiComponent& widget, const Aabb& view) {
    const glm::vec2 viewSize = RectSize(view);
    const glm::vec2 content(std::max(widget.contentSize.x, viewSize.x), std::max(widget.contentSize.y, viewSize.y));
    Aabb box;
    box.min.x = view.min.x - widget.scroll.x;
    box.min.y = view.max.y - content.y + widget.scroll.y;
    box.max = box.min + content;
    return box;
}

void ClampScroll(UiComponent& widget, const Aabb& view) {
    const glm::vec2 viewSize = RectSize(view);
    const glm::vec2 content(std::max(widget.contentSize.x, viewSize.x), std::max(widget.contentSize.y, viewSize.y));
    const glm::vec2 limit = glm::max(content - viewSize, glm::vec2(0.0f));
    widget.scroll = glm::clamp(widget.scroll, glm::vec2(0.0f), limit);
}

glm::vec4 Lighten(glm::vec4 color, float amount = 0.16f) {
    color.r = std::min(color.r + amount, 1.0f);
    color.g = std::min(color.g + amount, 1.0f);
    color.b = std::min(color.b + amount, 1.0f);
    return color;
}

glm::vec4 Darken(glm::vec4 color, float amount = 0.12f) {
    color.r = std::max(color.r - amount, 0.0f);
    color.g = std::max(color.g - amount, 0.0f);
    color.b = std::max(color.b - amount, 0.0f);
    return color;
}

glm::vec4 ResolveUiColor(const UiComponent& widget) {
    if (widget.disabled) {
        if (widget.disabledColor.a > 0.0f) {
            return widget.disabledColor;
        }
        glm::vec4 color = widget.color;
        color.a *= 0.55f;
        return color;
    }
    if (widget.pressed) {
        if (widget.pressedColor.a > 0.0f) {
            return widget.pressedColor;
        }
        return Darken(widget.color);
    }
    if (widget.focused) {
        if (widget.focusedColor.a > 0.0f) {
            return widget.focusedColor;
        }
        if (widget.hoverColor.a > 0.0f) {
            return widget.hoverColor;
        }
        return Lighten(widget.color);
    }
    if (widget.hovered) {
        if (widget.hoverColor.a > 0.0f) {
            return widget.hoverColor;
        }
        return Lighten(widget.color);
    }
    return widget.color;
}

bool CanFocusUi(const Scene& scene, const Entity& entity) {
    return entity.ui && IsUiFocusable(entity.ui->kind) && !entity.ui->disabled && scene.IsUiVisible(entity.id);
}

struct SliceSource {
    const Texture* texture = nullptr;
    glm::vec2 uvMin{0.0f};
    glm::vec2 uvMax{1.0f};
    float frameWidth = 1.0f;
    float frameHeight = 1.0f;
    float pixelsPerUnit = 16.0f;
};

SliceSource ResolveSprite(const ResourceManager* resources, const UiComponent& widget) {
    SliceSource source;
    if (resources == nullptr || widget.asset.IsNull()) {
        return source;
    }
    const SpriteAsset* sprite = resources->Get(widget.asset);
    if (sprite == nullptr) {
        return source;
    }
    const TextureRegion region = sprite->Frame(widget.frame);
    source.texture = region.texture;
    source.uvMin = region.uvMin;
    source.uvMax = region.uvMax;
    source.frameWidth = static_cast<float>(std::max(sprite->FrameWidth(), 1));
    source.frameHeight = static_cast<float>(std::max(sprite->FrameHeight(), 1));
    source.pixelsPerUnit = sprite->Metadata().pixelsPerUnit > 0.0f ? sprite->Metadata().pixelsPerUnit : 16.0f;
    return source;
}

void DrawTexturedQuad(
    Renderer2D& renderer,
    const Aabb& bounds,
    const glm::vec4& color,
    const SliceSource& source,
    bool nineSlice,
    const glm::vec4& slice,
    bool screenSpace) {
    const glm::vec2 center = RectCenter(bounds);
    const glm::vec2 size = RectSize(bounds);
    if (source.texture == nullptr) {
        renderer.DrawQuad(center, 0.0f, size, color);
        return;
    }
    const bool sliced = nineSlice && (slice.x > 0.0f || slice.y > 0.0f || slice.z > 0.0f || slice.w > 0.0f);
    if (!sliced) {
        renderer.DrawQuad(center, 0.0f, size, color, source.texture, source.uvMin, source.uvMax);
        return;
    }
    const float ppu = screenSpace ? 1.0f : source.pixelsPerUnit;
    const std::array<UiSliceQuad, 9> pieces = BuildNineSlice(bounds, slice, ppu, source.frameWidth, source.frameHeight, source.uvMin, source.uvMax);
    for (const UiSliceQuad& piece : pieces) {
        if (piece.size.x <= 1.0e-5f || piece.size.y <= 1.0e-5f) {
            continue;
        }
        renderer.DrawQuad(piece.center, 0.0f, piece.size, color, source.texture, piece.uvMin, piece.uvMax);
    }
}
}  // namespace

Camera MakeUiCamera(const Camera& game) {
    if (game.UiScale() != UiScaleMode::Screen) {
        return game;
    }
    const int vpW = std::max(game.ViewportWidth(), 1);
    const int vpH = std::max(game.ViewportHeight(), 1);
    glm::ivec2 reference = game.UiReference();
    reference.x = std::max(reference.x, 1);
    reference.y = std::max(reference.y, 1);
    const float match = std::clamp(game.UiMatch(), 0.0f, 1.0f);
    const float scaleH = static_cast<float>(vpH) / static_cast<float>(reference.y);
    const float scaleW = static_cast<float>(vpW) / static_cast<float>(reference.x);
    const float scale = std::max(scaleH + (scaleW - scaleH) * match, 1.0e-4f);
    const float canvasW = static_cast<float>(vpW) / scale;
    const float canvasH = static_cast<float>(vpH) / scale;

    Camera ui;
    ui.SetViewportRect(game.ViewportX(), game.ViewportY(), vpW, vpH, game.FramebufferHeight());
    ui.SetProjection(ProjectionMode::Orthographic);
    ui.SetOrthographicSize(canvasH * 0.5f);
    ui.SetPosition(glm::vec2(canvasW * 0.5f, canvasH * 0.5f));
    ui.SetClipPlanes(CameraComponent::kOrthoNear, CameraComponent::kOrthoFar);
    ui.SetUiScale(UiScaleMode::Screen);
    ui.SetUiReference(reference);
    ui.SetUiMatch(match);
    return ui;
}

std::array<UiSliceQuad, 9> BuildNineSlice(
    const Aabb& bounds,
    const glm::vec4& slicePixels,
    float pixelsPerUnit,
    float frameWidth,
    float frameHeight,
    const glm::vec2& uvMin,
    const glm::vec2& uvMax) {
    std::array<UiSliceQuad, 9> quads{};
    const glm::vec2 full = RectSize(bounds);
    if (full.x <= 0.0f || full.y <= 0.0f) {
        return quads;
    }
    const float ppu = pixelsPerUnit > 0.0f ? pixelsPerUnit : 1.0f;
    float left = std::max(slicePixels.x, 0.0f) / ppu;
    float right = std::max(slicePixels.y, 0.0f) / ppu;
    float bottom = std::max(slicePixels.z, 0.0f) / ppu;
    float top = std::max(slicePixels.w, 0.0f) / ppu;
    if (left + right > full.x && left + right > 0.0f) {
        const float fit = full.x / (left + right);
        left *= fit;
        right *= fit;
    }
    if (bottom + top > full.y && bottom + top > 0.0f) {
        const float fit = full.y / (bottom + top);
        bottom *= fit;
        top *= fit;
    }

    const float fw = frameWidth > 0.0f ? frameWidth : 1.0f;
    const float fh = frameHeight > 0.0f ? frameHeight : 1.0f;
    const float uSpan = uvMax.x - uvMin.x;
    const float vSpan = uvMax.y - uvMin.y;
    float uLeft = uvMin.x + uSpan * std::clamp(slicePixels.x / fw, 0.0f, 1.0f);
    float uRight = uvMax.x - uSpan * std::clamp(slicePixels.y / fw, 0.0f, 1.0f);
    float vBottom = uvMin.y + vSpan * std::clamp(slicePixels.z / fh, 0.0f, 1.0f);
    float vTop = uvMax.y - vSpan * std::clamp(slicePixels.w / fh, 0.0f, 1.0f);
    if (uRight < uLeft) {
        const float mid = (uLeft + uRight) * 0.5f;
        uLeft = mid;
        uRight = mid;
    }
    if (vTop < vBottom) {
        const float mid = (vBottom + vTop) * 0.5f;
        vBottom = mid;
        vTop = mid;
    }

    const float xs[4] = {bounds.min.x, bounds.min.x + left, bounds.max.x - right, bounds.max.x};
    const float ys[4] = {bounds.min.y, bounds.min.y + bottom, bounds.max.y - top, bounds.max.y};
    const float us[4] = {uvMin.x, uLeft, uRight, uvMax.x};
    const float vs[4] = {uvMin.y, vBottom, vTop, uvMax.y};
    int index = 0;
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) {
            UiSliceQuad& quad = quads[static_cast<std::size_t>(index++)];
            quad.size = glm::vec2(xs[col + 1] - xs[col], ys[row + 1] - ys[row]);
            quad.center = glm::vec2(xs[col], ys[row]) + quad.size * 0.5f;
            quad.uvMin = glm::vec2(us[col], vs[row]);
            quad.uvMax = glm::vec2(us[col + 1], vs[row + 1]);
        }
    }
    return quads;
}

Aabb UiRectInBounds(const UiComponent& widget, const Aabb& parentBounds) {
    const glm::vec2 parentSize = RectSize(parentBounds);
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
    return UiRectInBounds(widget, MakeUiCamera(view).ViewBoundsXY());
}

namespace {
Aabb LayoutChildRect(const Scene& scene, EntityId childId, const Entity& layoutEntity, const Aabb& layoutBounds) {
    const UiComponent& layout = *layoutEntity.ui;
    const glm::vec2 pad = glm::max(layout.padding, glm::vec2(0.0f));
    const float spacing = std::max(layout.spacing, 0.0f);
    Aabb inner;
    inner.min = layoutBounds.min + pad;
    inner.max = layoutBounds.max - pad;
    if (inner.max.x < inner.min.x) {
        inner.max.x = inner.min.x;
    }
    if (inner.max.y < inner.min.y) {
        inner.max.y = inner.min.y;
    }

    struct Item {
        EntityId id = kNullEntity;
        glm::vec2 size{0.0f};
    };
    std::vector<Item> items;
    for (const EntityId id : scene.Children(layoutEntity.id)) {
        const Entity* child = scene.Find(id);
        if (child == nullptr || !child->active || !child->ui || !child->ui->visible) {
            continue;
        }
        Item item;
        item.id = id;
        item.size = glm::max(child->ui->size, glm::vec2(0.0f));
        items.push_back(item);
    }

    auto place = [&](float x, float top, const glm::vec2& size) {
        Aabb bounds;
        bounds.min = glm::vec2(x, top - size.y);
        bounds.max = bounds.min + size;
        return bounds;
    };

    if (layout.kind == UiWidget::HorizontalLayout) {
        float x = inner.min.x;
        for (const Item& item : items) {
            if (item.id == childId) {
                return place(x, inner.max.y, item.size);
            }
            x += item.size.x + spacing;
        }
    } else if (layout.kind == UiWidget::VerticalLayout) {
        float top = inner.max.y;
        for (const Item& item : items) {
            if (item.id == childId) {
                return place(inner.min.x, top, item.size);
            }
            top -= item.size.y + spacing;
        }
    } else {
        const int columns = std::max(layout.columns, 1);
        int index = -1;
        for (int i = 0; i < static_cast<int>(items.size()); ++i) {
            if (items[static_cast<std::size_t>(i)].id == childId) {
                index = i;
                break;
            }
        }
        if (index >= 0) {
            const int row = index / columns;
            const int col = index % columns;
            float top = inner.max.y;
            for (int r = 0; r < row; ++r) {
                float rowHeight = 0.0f;
                for (int c = 0; c < columns; ++c) {
                    const int slot = r * columns + c;
                    if (slot < static_cast<int>(items.size())) {
                        rowHeight = std::max(rowHeight, items[static_cast<std::size_t>(slot)].size.y);
                    }
                }
                top -= rowHeight + spacing;
            }
            float x = inner.min.x;
            for (int c = 0; c < col; ++c) {
                const int slot = row * columns + c;
                x += items[static_cast<std::size_t>(slot)].size.x + spacing;
            }
            return place(x, top, items[static_cast<std::size_t>(index)].size);
        }
    }
    return UiRectInBounds(*scene.Find(childId)->ui, layoutBounds);
}
}  // namespace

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
    const Camera ui = MakeUiCamera(view);
    if (entity == nullptr || !entity->ui) {
        return ui.ViewBoundsXY();
    }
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
    Aabb parentBounds = parentUi != kNullEntity ? UiEntityRect(parentUi, ui) : ui.ViewBoundsXY();
    if (parentUi != kNullEntity) {
        const Entity* parent = Find(parentUi);
        if (parent != nullptr && parent->ui && parent->ui->kind == UiWidget::ScrollView) {
            parentBounds = ContentBounds(*parent->ui, parentBounds);
        } else if (parent != nullptr && parent->ui && IsUiLayout(parent->ui->kind) && entity->parent == parentUi) {
            return LayoutChildRect(*this, id, *parent, parentBounds);
        }
    }
    return UiRectInBounds(*entity->ui, parentBounds);
}

void Scene::SetUiText(EntityId id, std::string_view text) {
    Entity* entity = Find(id);
    if (entity == nullptr || !entity->ui) {
        return;
    }
    entity->ui->text = std::string(text);
    if (m_UiFocus == id) {
        m_UiCaret = static_cast<int>(entity->ui->text.size());
    }
}

namespace {
bool PointerInsideScroll(const Scene& scene, EntityId id, const Camera& view, const glm::vec2& point) {
    const Entity* current = scene.Find(id);
    int guard = 0;
    while (current != nullptr && guard < 64) {
        if (current->parent == kNullEntity) {
            break;
        }
        const Entity* ancestor = scene.Find(current->parent);
        if (ancestor == nullptr) {
            break;
        }
        if (ancestor->ui && ancestor->ui->kind == UiWidget::ScrollView) {
            if (!PointInRect(scene.UiEntityRect(ancestor->id, view), point)) {
                return false;
            }
        }
        current = ancestor;
        ++guard;
    }
    return true;
}

std::optional<Aabb> ScrollClip(const Scene& scene, EntityId id, const Camera& view) {
    std::optional<Aabb> clip;
    const Entity* current = scene.Find(id);
    int guard = 0;
    while (current != nullptr && guard < 64) {
        if (current->parent == kNullEntity) {
            break;
        }
        const Entity* ancestor = scene.Find(current->parent);
        if (ancestor == nullptr) {
            break;
        }
        if (ancestor->ui && ancestor->ui->kind == UiWidget::ScrollView) {
            const Aabb viewRect = scene.UiEntityRect(ancestor->id, view);
            clip = clip ? IntersectRects(*clip, viewRect) : viewRect;
        }
        current = ancestor;
        ++guard;
    }
    return clip;
}

glm::vec2 PointerInUi(const Camera& ui, const ViewportPointer& pointer) {
    if (ui.UiScale() != UiScaleMode::Screen) {
        return pointer.world;
    }
    const float vpW = static_cast<float>(std::max(ui.ViewportWidth(), 1));
    const float vpH = static_cast<float>(std::max(ui.ViewportHeight(), 1));
    const float fbH = static_cast<float>(std::max(ui.FramebufferHeight(), ui.ViewportHeight()));
    const float localX = pointer.pixels.x - static_cast<float>(ui.ViewportX());
    const float top = fbH - (static_cast<float>(ui.ViewportY()) + vpH);
    const float localY = pointer.pixels.y - top;
    const Aabb canvas = ui.ViewBoundsXY();
    const glm::vec2 size = RectSize(canvas);
    const float nx = localX / vpW;
    const float ny = 1.0f - (localY / vpH);
    return canvas.min + glm::vec2(nx * size.x, ny * size.y);
}
}  // namespace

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
        entity.ui->pressed = false;
        entity.ui->clicked = false;
    }
    if (view == nullptr) {
        return;
    }

    const Camera ui = MakeUiCamera(*view);
    const glm::vec2 point = PointerInUi(ui, m_Pointer);
    const std::vector<EntityId> ordered = SortedUiEntities();
    const EntityId focusBefore = m_UiFocus;

    if (Find(m_UiDrag) == nullptr || !Find(m_UiDrag)->ui) {
        m_UiDrag = kNullEntity;
    }

    const bool leftNow = m_Pointer.left;
    const bool leftPressed = leftNow && !m_UiPointerLeft;
    const bool leftReleased = !leftNow && m_UiPointerLeft;
    m_UiPointerLeft = leftNow;

    const bool pointerMoved = !m_UiHasPointerSample || m_Pointer.world.x != static_cast<float>(m_UiLastPointerX) ||
        m_Pointer.world.y != static_cast<float>(m_UiLastPointerY);
    m_UiLastPointerX = m_Pointer.world.x;
    m_UiLastPointerY = m_Pointer.world.y;
    m_UiHasPointerSample = true;

    auto rectOf = [&](EntityId id) { return UiEntityRect(id, ui); };
    auto focusable = [&](const Entity* entity) {
        return entity != nullptr && CanFocusUi(*this, *entity);
    };

    if (m_UiDrag != kNullEntity && leftNow) {
        if (Entity* dragged = Find(m_UiDrag); dragged != nullptr && dragged->ui && dragged->ui->kind == UiWidget::Slider &&
            !dragged->ui->disabled) {
            SetSliderFromPoint(*dragged->ui, rectOf(dragged->id), point);
        }
    }

    EntityId under = kNullEntity;
    if (m_Pointer.over) {
        for (auto it = ordered.rbegin(); it != ordered.rend(); ++it) {
            const Entity* entity = Find(*it);
            if (!focusable(entity)) {
                continue;
            }
            if (!PointerInsideScroll(*this, entity->id, ui, point)) {
                continue;
            }
            if (PointInRect(rectOf(entity->id), point)) {
                under = entity->id;
                break;
            }
        }
    }
    if (m_UiDrag == kNullEntity) {
        if (Entity* hovered = Find(under); hovered != nullptr && hovered->ui) {
            hovered->ui->hovered = true;
            if (pointerMoved || leftPressed) {
                m_UiFocus = hovered->id;
            }
        }
    } else if (Entity* dragged = Find(m_UiDrag); dragged != nullptr && dragged->ui) {
        dragged->ui->hovered = true;
        m_UiFocus = dragged->id;
    }

    const auto activate = [&](Entity& entity) {
        if (!entity.ui || entity.ui->clicked || entity.ui->disabled) {
            return;
        }
        if (entity.ui->kind == UiWidget::Toggle) {
            entity.ui->checked = !entity.ui->checked;
        }
        entity.ui->clicked = true;
        m_UiFocus = entity.id;
        if (events != nullptr) {
            events->Enqueue(UiClickEvent{entity.id});
        }
    };

    const bool clickEdge = actions != nullptr && DirectionPressed(*actions, "ui_click", m_UiHoldClick);
    if ((clickEdge || leftPressed) && under != kNullEntity) {
        if (Entity* target = Find(under); target != nullptr && target->ui && !target->ui->disabled) {
            if (target->ui->kind == UiWidget::Slider) {
                m_UiDrag = target->id;
                m_UiFocus = target->id;
                SetSliderFromPoint(*target->ui, rectOf(target->id), point);
            } else if (target->ui->kind == UiWidget::TextInput) {
                m_UiFocus = target->id;
            } else if (target->ui->kind == UiWidget::ScrollView) {
                m_UiFocus = target->id;
            } else {
                activate(*target);
            }
        }
    }
    if ((leftNow || (actions != nullptr && actions->IsActionHeld("ui_submit"))) && under != kNullEntity) {
        if (Entity* target = Find(under); target != nullptr && target->ui && !target->ui->disabled &&
            target->ui->kind != UiWidget::ScrollView) {
            target->ui->pressed = true;
        }
    }
    if (Entity* focused = Find(m_UiFocus); focused != nullptr && focused->ui && !focused->ui->disabled &&
        actions != nullptr && actions->IsActionHeld("ui_submit") && focused->ui->kind != UiWidget::ScrollView &&
        focused->ui->kind != UiWidget::Slider) {
        focused->ui->pressed = true;
    }

    if (leftReleased && m_UiDrag != kNullEntity) {
        if (Entity* dragged = Find(m_UiDrag); dragged != nullptr && dragged->ui && IsUiVisible(dragged->id)) {
            activate(*dragged);
        }
        m_UiDrag = kNullEntity;
    }
    if (!leftNow) {
        m_UiDrag = kNullEntity;
    }

    if (m_Pointer.over && m_Pointer.scrollY != 0.0f) {
        for (auto it = ordered.rbegin(); it != ordered.rend(); ++it) {
            Entity* entity = Find(*it);
            if (entity == nullptr || !entity->ui || entity->ui->kind != UiWidget::ScrollView) {
                continue;
            }
            const Aabb viewRect = rectOf(entity->id);
            if (!PointInRect(viewRect, point)) {
                continue;
            }
            const glm::vec2 viewSize = RectSize(viewRect);
            const glm::vec2 content(
                std::max(entity->ui->contentSize.x, viewSize.x),
                std::max(entity->ui->contentSize.y, viewSize.y));
            const float step = std::max(viewSize.y, viewSize.x) * 0.08f * m_Pointer.scrollY;
            if (content.y > viewSize.y + 0.001f) {
                entity->ui->scroll.y -= step;
            } else if (content.x > viewSize.x + 0.001f) {
                entity->ui->scroll.x -= step;
            }
            ClampScroll(*entity->ui, viewRect);
            break;
        }
    }

    const bool textFocused = [&] {
        const Entity* focused = Find(m_UiFocus);
        return focused != nullptr && focused->ui && focused->ui->kind == UiWidget::TextInput && IsUiVisible(focused->id);
    }();
    const bool backspaceEdge = EdgePressed(m_Pointer.keyBackspace, m_UiHoldBackspace);
    const bool textLeftEdge = EdgePressed(m_Pointer.keyLeft, m_UiHoldTextLeft);
    const bool textRightEdge = EdgePressed(m_Pointer.keyRight, m_UiHoldTextRight);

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

    bool movedCaret = false;
    if (textFocused) {
        if (Entity* focused = Find(m_UiFocus); focused != nullptr && focused->ui) {
            if (textLeftEdge) {
                m_UiCaret = StepCodepoint(focused->ui->text, m_UiCaret, -1);
                movedCaret = true;
            }
            if (textRightEdge) {
                m_UiCaret = StepCodepoint(focused->ui->text, m_UiCaret, 1);
                movedCaret = true;
            }
        }
    }

    const bool sliderFocused = [&] {
        const Entity* focused = Find(m_UiFocus);
        return focused != nullptr && focused->ui && focused->ui->kind == UiWidget::Slider && IsUiVisible(focused->id);
    }();

    if (textFocused && dirY == 0 && dirX != 0 && !movedCaret) {
        if (Entity* focused = Find(m_UiFocus); focused != nullptr && focused->ui) {
            m_UiCaret = StepCodepoint(focused->ui->text, m_UiCaret, dirX);
        }
    } else if (sliderFocused && dirY == 0 && dirX != 0) {
        if (Entity* focused = Find(m_UiFocus); focused != nullptr && focused->ui && !focused->ui->disabled) {
            NudgeSlider(*focused->ui, dirX);
        }
    } else if (dirX != 0 || dirY != 0) {
        EntityId next = kNullEntity;
        const Entity* from = Find(m_UiFocus);
        const bool fromFocusable = focusable(from);
        if (fromFocusable && from->ui->kind == UiWidget::ScrollView && dirY != 0) {
            Entity* scroll = Find(m_UiFocus);
            const Aabb viewRect = rectOf(scroll->id);
            const glm::vec2 viewSize = RectSize(viewRect);
            const float step = std::max(viewSize.y, viewSize.x) * 0.12f * static_cast<float>(dirY);
            scroll->ui->scroll.y -= step;
            ClampScroll(*scroll->ui, viewRect);
        } else {
            if (fromFocusable) {
                const EntityId explicitId = dirY > 0   ? from->ui->navUp
                    : dirY < 0                        ? from->ui->navDown
                    : dirX < 0                        ? from->ui->navLeft
                                                      : from->ui->navRight;
                if (explicitId != kNullEntity && focusable(Find(explicitId))) {
                    next = explicitId;
                }
            }
            if (next == kNullEntity) {
                if (!fromFocusable) {
                    float best = -1.0e9f;
                    for (const EntityId id : ordered) {
                        const Entity* entity = Find(id);
                        if (!focusable(entity)) {
                            continue;
                        }
                        const glm::vec2 center = RectCenter(rectOf(entity->id));
                        const float score =
                            -(center.x * static_cast<float>(dirX) + center.y * static_cast<float>(dirY));
                        if (score > best) {
                            best = score;
                            next = entity->id;
                        }
                    }
                } else {
                    const glm::vec2 origin = RectCenter(rectOf(from->id));
                    float best = 1.0e9f;
                    for (const EntityId id : ordered) {
                        if (id == from->id) {
                            continue;
                        }
                        const Entity* entity = Find(id);
                        if (!focusable(entity)) {
                            continue;
                        }
                        const glm::vec2 delta = RectCenter(rectOf(entity->id)) - origin;
                        const float along = delta.x * static_cast<float>(dirX) + delta.y * static_cast<float>(dirY);
                        if (along <= 0.01f) {
                            continue;
                        }
                        const float lateral =
                            std::abs(delta.x * static_cast<float>(dirY) - delta.y * static_cast<float>(dirX));
                        const float score = lateral * 4.0f + along;
                        if (score < best) {
                            best = score;
                            next = entity->id;
                        }
                    }
                }
            }
            if (next != kNullEntity) {
                m_UiFocus = next;
            }
        }
    }

    if (actions != nullptr && DirectionPressed(*actions, "ui_tab", m_UiHoldTab)) {
        std::vector<EntityId> cycle;
        for (const EntityId id : ordered) {
            if (focusable(Find(id))) {
                cycle.push_back(id);
            }
        }
        if (!cycle.empty()) {
            std::size_t index = 0;
            for (std::size_t i = 0; i < cycle.size(); ++i) {
                if (cycle[i] == m_UiFocus) {
                    index = (i + 1) % cycle.size();
                    break;
                }
            }
            m_UiFocus = cycle[index];
        }
    }

    if (actions != nullptr && DirectionPressed(*actions, "ui_cancel", m_UiHoldCancel)) {
        m_UiFocus = kNullEntity;
        m_UiDrag = kNullEntity;
    }

    if (actions != nullptr && DirectionPressed(*actions, "ui_submit", m_UiHoldSubmit)) {
        if (Entity* focused = Find(m_UiFocus); focusable(focused) && focused->ui->kind != UiWidget::Slider &&
            focused->ui->kind != UiWidget::ScrollView) {
            activate(*focused);
        }
    }

    if (Entity* focused = Find(m_UiFocus); focused != nullptr && focused->ui && focused->ui->kind == UiWidget::TextInput && IsUiVisible(focused->id)) {
        if (backspaceEdge) {
            DeleteBeforeCaret(focused->ui->text, m_UiCaret);
        }
        InsertText(focused->ui->text, m_UiCaret, m_Pointer.typed, focused->ui->maxChars);
        m_UiCaret = std::clamp(m_UiCaret, 0, static_cast<int>(focused->ui->text.size()));
    }

    if (m_UiFocus != focusBefore) {
        if (const Entity* focused = Find(m_UiFocus); focused != nullptr && focused->ui && focused->ui->kind == UiWidget::TextInput) {
            m_UiCaret = static_cast<int>(focused->ui->text.size());
        }
    }

    if (Entity* focused = Find(m_UiFocus); focusable(focused)) {
        focused->ui->focused = true;
    } else {
        m_UiFocus = kNullEntity;
    }
}

void Scene::RenderUi(
    Renderer2D& renderer,
    const Font& font,
    const Camera& view,
    const ResourceManager* resources) const {
    const Camera ui = MakeUiCamera(view);
    const bool screen = ui.UiScale() == UiScaleMode::Screen;
    const std::vector<EntityId> ordered = SortedUiEntities();
    for (const EntityId id : ordered) {
        const Entity* entity = Find(id);
        if (entity == nullptr || !entity->ui) {
            continue;
        }
        const UiComponent& widget = *entity->ui;
        const Aabb bounds = UiEntityRect(id, ui);
        const glm::vec2 center = RectCenter(bounds);
        const glm::vec2 size = RectSize(bounds);
        const std::optional<Aabb> clip = ScrollClip(*this, id, ui);
        if (clip) {
            renderer.PushClip(*clip);
        }

        if (widget.kind == UiWidget::Label) {
            UseSurface(renderer, nullptr, BlendMode::Alpha, nullptr);
            const Font* labelFont = ResolveFont(resources, widget.font, font);
            const std::string labelText = (!widget.locId.empty() && m_Localization != nullptr)
                ? m_Localization->Get(widget.locId, widget.text)
                : widget.text;
            DrawTextInBounds(renderer, *labelFont, labelText, bounds, widget.textSize, StyleForUi(widget, widget.color), widget.textAlign);
            if (clip) {
                renderer.PopClip();
            }
            continue;
        }

        UseSurface(renderer, resources, widget.blend, &widget.shader);
        const SliceSource sprite = ResolveSprite(resources, widget);
        const glm::vec4 resolved = ResolveUiColor(widget);

        if (widget.kind == UiWidget::Bar) {
            renderer.DrawQuad(center, 0.0f, size, widget.color);
            const float amount = std::clamp(widget.value, 0.0f, 1.0f);
            const float fillWidth = size.x * amount;
            if (fillWidth > 0.0f) {
                renderer.DrawQuad(glm::vec2(bounds.min.x + fillWidth * 0.5f, center.y), 0.0f, glm::vec2(fillWidth, size.y), widget.fill);
            }
        } else if (widget.kind == UiWidget::Slider) {
            const float trackHeight = std::max(std::min(size.y * 0.35f, size.y), 0.0f);
            renderer.DrawQuad(center, 0.0f, glm::vec2(size.x, trackHeight), widget.color);
            const float t = SliderT(widget);
            const float fillWidth = size.x * t;
            if (fillWidth > 0.0f) {
                renderer.DrawQuad(
                    glm::vec2(bounds.min.x + fillWidth * 0.5f, center.y),
                    0.0f,
                    glm::vec2(fillWidth, trackHeight),
                    widget.fill);
            }
            const float knob = std::min(size.y, std::max(size.x * 0.08f, trackHeight * 1.6f));
            const glm::vec4 knobColor =
                (widget.hovered || widget.focused || widget.pressed) ? resolved : glm::vec4(1.0f);
            renderer.DrawQuad(glm::vec2(bounds.min.x + size.x * t, center.y), 0.0f, glm::vec2(knob, knob), knobColor);
        } else if (widget.kind == UiWidget::Toggle) {
            const float box = std::min(size.x, size.y);
            const Aabb boxBounds{
                glm::vec2(bounds.min.x, center.y - box * 0.5f),
                glm::vec2(bounds.min.x + box, center.y + box * 0.5f),
            };
            renderer.DrawQuad(RectCenter(boxBounds), 0.0f, RectSize(boxBounds), resolved);
            if (widget.checked) {
                const glm::vec2 mark = RectSize(boxBounds) * 0.55f;
                renderer.DrawQuad(RectCenter(boxBounds), 0.0f, mark, widget.fill);
            }
        } else if (widget.kind == UiWidget::Image || widget.kind == UiWidget::Panel || widget.kind == UiWidget::Button ||
            widget.kind == UiWidget::TextInput || widget.kind == UiWidget::ScrollView || IsUiLayout(widget.kind)) {
            const glm::vec4 color = widget.kind == UiWidget::Image || IsUiLayout(widget.kind)
                ? widget.color
                : (widget.kind == UiWidget::Panel ? widget.color : resolved);
            const bool sliced = widget.nineSlice &&
                (widget.kind == UiWidget::Panel || widget.kind == UiWidget::Button || widget.kind == UiWidget::Image);
            DrawTexturedQuad(renderer, bounds, color, sprite, sliced, widget.slice, screen);
            if (widget.kind == UiWidget::ScrollView) {
                const glm::vec2 viewSize = size;
                const glm::vec2 content(std::max(widget.contentSize.x, viewSize.x), std::max(widget.contentSize.y, viewSize.y));
                if (content.y > viewSize.y + 0.001f) {
                    const float limit = content.y - viewSize.y;
                    const float thumbH = std::max(viewSize.y * (viewSize.y / content.y), viewSize.y * 0.12f);
                    const float travel = std::max(viewSize.y - thumbH, 0.0f);
                    const float t = limit > 0.0f ? std::clamp(widget.scroll.y / limit, 0.0f, 1.0f) : 0.0f;
                    const float thumbW = std::min(viewSize.x * 0.06f, 0.18f);
                    const float y = bounds.min.y + travel * t + thumbH * 0.5f;
                    renderer.DrawQuad(glm::vec2(bounds.max.x - thumbW * 0.5f, y), 0.0f, glm::vec2(thumbW, thumbH), widget.fill);
                }
            }
        } else {
            renderer.DrawQuad(center, 0.0f, size, widget.color);
        }

        DrawBorder(renderer, bounds, widget.borderWidth, widget.borderColor);

        const bool hasCaption = widget.kind == UiWidget::Button || widget.kind == UiWidget::Bar || widget.kind == UiWidget::Toggle ||
            widget.kind == UiWidget::TextInput || widget.kind == UiWidget::Slider;
        if (hasCaption) {
            UseSurface(renderer, nullptr, BlendMode::Alpha, nullptr);
            const Font* labelFont = ResolveFont(resources, widget.font, font);
            Aabb textBounds = bounds;
            if (widget.kind == UiWidget::Toggle) {
                const float box = std::min(size.x, size.y);
                textBounds.min.x += box + size.x * 0.06f;
            }
            const bool placeholder = widget.kind == UiWidget::TextInput && widget.text.empty();
            std::string resolvedCaption;
            if (placeholder) {
                resolvedCaption = (!widget.placeholderLocId.empty() && m_Localization != nullptr)
                    ? m_Localization->Get(widget.placeholderLocId, widget.placeholder)
                    : widget.placeholder;
            } else {
                resolvedCaption = (!widget.locId.empty() && m_Localization != nullptr)
                    ? m_Localization->Get(widget.locId, widget.text)
                    : widget.text;
            }
            const std::string_view caption = resolvedCaption;
            glm::vec4 textColor = widget.textColor;
            if (placeholder) {
                textColor.a *= 0.45f;
            }
            DrawTextInBounds(renderer, *labelFont, caption, textBounds, widget.textSize, StyleForUi(widget, textColor), widget.textAlign);
            if (widget.kind == UiWidget::TextInput && widget.focused) {
                const std::string prefix = widget.text.substr(0, static_cast<std::size_t>(std::clamp(m_UiCaret, 0, static_cast<int>(widget.text.size()))));
                const float origin = TextOriginX(*labelFont, caption, textBounds, widget.textSize, widget.textAlign);
                const float caretX = origin + labelFont->Measure(prefix, widget.textSize, TextAlign::Left).x;
                const float caretH = std::min(widget.textSize * 1.15f, size.y * 0.8f);
                renderer.DrawQuad(glm::vec2(caretX, RectCenter(textBounds).y), 0.0f, glm::vec2(std::max(widget.textSize * 0.06f, 0.02f), caretH), widget.textColor);
            }
        }

        if (clip) {
            renderer.PopClip();
        }
    }
    UseSurface(renderer, nullptr, BlendMode::Alpha, nullptr);
}
}  // namespace hyko
