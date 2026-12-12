#include "tools/AnimatorGraph.h"

#include "panels/InspectorWidgets.h"

#include "hyko/Mesh.h"
#include "hyko/ResourceManager.h"
#include "hyko/Scene.h"
#include "hyko/SpriteAsset.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

using hyko::editor_detail::AuthoredClipDuration;
using hyko::editor_detail::DragInputFloat;
using hyko::editor_detail::DrawClipField;
using hyko::editor_detail::DrawExitTime;
using hyko::editor_detail::DrawStateEvents;
using hyko::editor_detail::EditText;

namespace {

constexpr float kNodeW = 176.0f;
constexpr float kNodeH = 74.0f;
const ImU32 kCanvas = IM_COL32(24, 26, 31, 255);
const ImU32 kGrid = IM_COL32(42, 46, 54, 255);
const ImU32 kNode = IM_COL32(36, 40, 48, 255);
const ImU32 kHeader = IM_COL32(48, 54, 64, 255);
const ImU32 kHeaderLive = IM_COL32(92, 64, 24, 255);
const ImU32 kAccent = IM_COL32(242, 164, 48, 255);
const ImU32 kEdge = IM_COL32(168, 176, 188, 220);
const ImU32 kText = IM_COL32(230, 232, 236, 255);
const ImU32 kMuted = IM_COL32(150, 156, 166, 255);

struct NodeBox {
    ImVec2 min;
    ImVec2 max;
    ImVec2 input;
    ImVec2 output;
};

ImVec2 Add(ImVec2 a, ImVec2 b) {
    return ImVec2(a.x + b.x, a.y + b.y);
}

ImVec2 Sub(ImVec2 a, ImVec2 b) {
    return ImVec2(a.x - b.x, a.y - b.y);
}

ImVec2 Mul(ImVec2 value, float scale) {
    return ImVec2(value.x * scale, value.y * scale);
}

float Distance(ImVec2 a, ImVec2 b) {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    return std::sqrt(dx * dx + dy * dy);
}

ImVec2 FallbackPos(int index) {
    const int column = index % 4;
    const int row = index / 4;
    return ImVec2(48.0f + static_cast<float>(column) * 230.0f, 48.0f + static_cast<float>(row) * 160.0f);
}

ImVec2 GraphPos(const hyko::AnimatorState& state, int index) {
    if (state.graphPlaced) {
        return ImVec2(state.graphX, state.graphY);
    }
    return FallbackPos(index);
}

bool Contains(ImVec2 min, ImVec2 max, ImVec2 point) {
    return point.x >= min.x && point.x <= max.x && point.y >= min.y && point.y <= max.y;
}

ImVec2 Cubic(ImVec2 p0, ImVec2 c1, ImVec2 c2, ImVec2 p3, float t) {
    const float u = 1.0f - t;
    return Add(Add(Mul(p0, u * u * u), Mul(c1, 3.0f * u * u * t)), Add(Mul(c2, 3.0f * u * t * t), Mul(p3, t * t * t)));
}

std::string FitText(const std::string& text, float width) {
    if (text.empty()) {
        return "State";
    }
    if (ImGui::CalcTextSize(text.c_str()).x <= width) {
        return text;
    }
    std::string cut = text;
    while (cut.size() > 1 && ImGui::CalcTextSize((cut + "...").c_str()).x > width) {
        cut.pop_back();
    }
    return cut + "...";
}

std::string EdgeLabel(const hyko::AnimatorTransition& transition) {
    std::string text;
    if (transition.hasExitTime) {
        if (transition.exitTime >= 0.999f) {
            text = "Exit";
        } else {
            char buffer[32];
            std::snprintf(buffer, sizeof(buffer), "Exit %.0f%%", transition.exitTime * 100.0f);
            text = buffer;
        }
    }
    if (!transition.conditions.empty()) {
        if (!text.empty()) {
            text += " ";
        }
        text += transition.conditions.front().parameter.empty() ? "If" : transition.conditions.front().parameter;
        if (transition.conditions.size() > 1) {
            text += "+";
        }
    }
    if (text.empty()) {
        text = "To";
    }
    return text;
}

std::string UniqueStateName(const hyko::AnimatorComponent& animator) {
    const auto taken = [&](const std::string& name) {
        for (const hyko::AnimatorState& state : animator.states) {
            if (state.name == name) {
                return true;
            }
        }
        return false;
    };
    if (!taken("State")) {
        return "State";
    }
    for (int index = 2; index < 1000; ++index) {
        const std::string name = "State " + std::to_string(index);
        if (!taken(name)) {
            return name;
        }
    }
    return "State";
}

void Retarget(hyko::AnimatorComponent& animator, const std::string& from, const std::string& to) {
    if (from == to) {
        return;
    }
    if (animator.entry == from) {
        animator.entry = to;
    }
    for (hyko::AnimatorState& state : animator.states) {
        for (hyko::AnimatorTransition& transition : state.transitions) {
            if (transition.to == from) {
                transition.to = to;
            }
        }
    }
}

void DeleteState(hyko::AnimatorComponent& animator, int index) {
    if (index < 0 || index >= static_cast<int>(animator.states.size())) {
        return;
    }
    const std::string name = animator.states[static_cast<std::size_t>(index)].name;
    animator.states.erase(animator.states.begin() + index);
    if (animator.entry == name) {
        animator.entry = animator.states.empty() ? std::string() : animator.states.front().name;
    }
    for (hyko::AnimatorState& state : animator.states) {
        std::erase_if(state.transitions, [&](const hyko::AnimatorTransition& transition) { return transition.to == name; });
    }
}

std::string EntityLabel(const hyko::Entity& entity) {
    if (!entity.name.empty()) {
        return entity.name;
    }
    return "Entity " + std::to_string(entity.id);
}

const hyko::Skeleton* EntitySkeleton(const hyko::Entity& entity, hyko::ResourceManager* resources) {
    if (resources == nullptr || !entity.mesh) {
        return nullptr;
    }
    if (const hyko::Mesh* mesh = resources->Get(entity.mesh->mesh)) {
        if (!mesh->GetSkeleton().empty()) {
            return &mesh->GetSkeleton();
        }
    }
    return nullptr;
}

const hyko::SpriteAsset* EntitySprite(const hyko::Entity& entity, hyko::ResourceManager* resources) {
    if (resources == nullptr || !entity.sprite) {
        return nullptr;
    }
    return resources->Get(entity.sprite->asset);
}

void DrawArrow(ImDrawList* draw, ImVec2 tip, ImVec2 from, ImU32 color) {
    ImVec2 direction = Sub(tip, from);
    const float length = Distance(tip, from);
    if (length < 1.0f) {
        direction = ImVec2(1.0f, 0.0f);
    } else {
        direction = Mul(direction, 1.0f / length);
    }
    const ImVec2 side(-direction.y, direction.x);
    const ImVec2 base = Sub(tip, Mul(direction, 11.0f));
    draw->AddTriangleFilled(tip, Add(base, Mul(side, 4.5f)), Sub(base, Mul(side, 4.5f)), color);
}

}  // namespace

void AnimatorGraph::Draw(const Context& context) {
    if (!m_Open) {
        return;
    }
    ImGui::SetNextWindowPos(ImVec2(180.0f, 72.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(980.0f, 640.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Animator###HykoAnimator", &m_Open, ImGuiWindowFlags_NoDocking)) {
        ImGui::End();
        return;
    }
    if (context.scene == nullptr) {
        ImGui::TextUnformatted("No scene");
        ImGui::End();
        return;
    }

    hyko::Scene& scene = *context.scene;
    const hyko::EntityId preferred = context.playing ? context.playSelected : context.selected;
    if (preferred != m_LastPreferred) {
        m_LastPreferred = preferred;
        m_Override = hyko::kNullEntity;
    }
    const auto hasAnimator = [&](hyko::EntityId id) {
        const hyko::Entity* entity = scene.Find(id);
        return entity != nullptr && entity->animator.has_value();
    };
    hyko::EntityId watch = hyko::kNullEntity;
    if (hasAnimator(m_Override)) {
        watch = m_Override;
    } else if (hasAnimator(preferred)) {
        watch = preferred;
    }

    const char* preview = "None";
    std::string previewOwned;
    if (const hyko::Entity* watched = scene.Find(watch)) {
        previewOwned = EntityLabel(*watched);
        preview = previewOwned.c_str();
    }
    ImGui::SetNextItemWidth(260.0f);
    if (ImGui::BeginCombo("Entity", preview)) {
        for (const hyko::Entity& candidate : scene.Entities()) {
            if (!candidate.animator) {
                continue;
            }
            const std::string label = EntityLabel(candidate);
            ImGui::PushID(static_cast<int>(candidate.id));
            if (ImGui::Selectable(label.c_str(), candidate.id == watch)) {
                m_Override = candidate.id;
                watch = candidate.id;
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }

    hyko::Entity* entity = scene.Find(watch);
    if (entity == nullptr || !entity->animator) {
        ImGui::TextDisabled("Select an entity with an Animator.");
        ImGui::End();
        return;
    }
    if (watch != m_Watched) {
        m_Watched = watch;
        m_State = -1;
        m_Edge = -1;
        m_Dragging = false;
        m_Linking = false;
        m_Panning = false;
    }

    hyko::AnimatorComponent& animator = *entity->animator;
    if (m_State >= static_cast<int>(animator.states.size())) {
        m_State = -1;
        m_Edge = -1;
    }
    if (m_State >= 0 && m_Edge >= static_cast<int>(animator.states[static_cast<std::size_t>(m_State)].transitions.size())) {
        m_Edge = -1;
    }

    const hyko::SpriteAsset* sprite = EntitySprite(*entity, context.resources);
    const hyko::Skeleton* skeleton = EntitySkeleton(*entity, context.resources);
    const float spriteFps = entity->sprite ? entity->sprite->framesPerSecond : 0.0f;
    if (context.playing) {
        const hyko::AnimatorState* current = nullptr;
        for (const hyko::AnimatorState& state : animator.states) {
            if (state.name == animator.current) {
                current = &state;
                break;
            }
        }
        const float duration = current != nullptr ? AuthoredClipDuration(sprite, skeleton, current->clip, spriteFps) : 0.0f;
        const float norm = duration > 0.0f ? std::clamp(animator.time / duration, 0.0f, 1.0f) : 0.0f;
        char overlay[160];
        std::snprintf(
            overlay,
            sizeof(overlay),
            "%s  %.0f%%",
            animator.current.empty() ? "..." : animator.current.c_str(),
            norm * 100.0f);
        ImGui::ProgressBar(norm, ImVec2(-1.0f, 0.0f), overlay);
    } else {
        ImGui::TextDisabled("Entry: %s", animator.entry.empty() ? "None" : animator.entry.c_str());
    }

    const float sideWidth = 300.0f;
    ImGui::BeginChild(
        "AnimatorCanvas",
        ImVec2(-sideWidth, 0.0f),
        ImGuiChildFlags_Borders,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 canvas = ImGui::GetContentRegionAvail();
    ImGui::InvisibleButton("AnimatorCanvasInput", canvas);
    const bool canvasHovered = ImGui::IsItemHovered();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(origin, Add(origin, canvas), true);
    draw->AddRectFilled(origin, Add(origin, canvas), kCanvas);
    const float grid = 32.0f * m_Zoom;
    if (grid >= 8.0f) {
        const float x0 = origin.x + std::fmod(m_PanX, grid);
        const float y0 = origin.y + std::fmod(m_PanY, grid);
        for (float x = x0; x < origin.x + canvas.x; x += grid) {
            draw->AddLine(ImVec2(x, origin.y), ImVec2(x, origin.y + canvas.y), kGrid);
        }
        for (float y = y0; y < origin.y + canvas.y; y += grid) {
            draw->AddLine(ImVec2(origin.x, y), ImVec2(origin.x + canvas.x, y), kGrid);
        }
    }

    const auto toScreen = [&](ImVec2 graph) {
        return ImVec2(origin.x + m_PanX + graph.x * m_Zoom, origin.y + m_PanY + graph.y * m_Zoom);
    };
    const auto toGraph = [&](ImVec2 screen) {
        return ImVec2((screen.x - origin.x - m_PanX) / m_Zoom, (screen.y - origin.y - m_PanY) / m_Zoom);
    };

    std::vector<NodeBox> boxes(animator.states.size());
    for (int index = 0; index < static_cast<int>(animator.states.size()); ++index) {
        const ImVec2 local = GraphPos(animator.states[static_cast<std::size_t>(index)], index);
        NodeBox& box = boxes[static_cast<std::size_t>(index)];
        box.min = toScreen(local);
        box.max = Add(box.min, ImVec2(kNodeW * m_Zoom, kNodeH * m_Zoom));
        box.input = ImVec2(box.min.x, (box.min.y + box.max.y) * 0.5f);
        box.output = ImVec2(box.max.x, (box.min.y + box.max.y) * 0.5f);
    }

    const auto hitNode = [&](ImVec2 point) {
        for (int index = static_cast<int>(boxes.size()) - 1; index >= 0; --index) {
            if (Contains(boxes[static_cast<std::size_t>(index)].min, boxes[static_cast<std::size_t>(index)].max, point)) {
                return index;
            }
        }
        return -1;
    };
    const auto hitPin = [&](ImVec2 point) {
        for (int index = 0; index < static_cast<int>(boxes.size()); ++index) {
            if (Distance(point, boxes[static_cast<std::size_t>(index)].output) <= 8.0f) {
                return index;
            }
        }
        return -1;
    };
    const auto edgePoint = [&](int from, int to, float t) {
        const ImVec2 start = boxes[static_cast<std::size_t>(from)].output;
        const ImVec2 end = boxes[static_cast<std::size_t>(to)].input;
        const float bend = std::max(48.0f, std::abs(end.x - start.x) * 0.45f);
        return Cubic(start, ImVec2(start.x + bend, start.y), ImVec2(end.x - bend, end.y), end, t);
    };
    int hitEdgeState = -1;
    int hitEdgeIndex = -1;
    float bestEdge = 8.0f;
    for (int index = 0; index < static_cast<int>(animator.states.size()); ++index) {
        const hyko::AnimatorState& state = animator.states[static_cast<std::size_t>(index)];
        for (int edge = 0; edge < static_cast<int>(state.transitions.size()); ++edge) {
            int target = -1;
            for (int other = 0; other < static_cast<int>(animator.states.size()); ++other) {
                if (animator.states[static_cast<std::size_t>(other)].name == state.transitions[static_cast<std::size_t>(edge)].to) {
                    target = other;
                    break;
                }
            }
            if (target < 0) {
                continue;
            }
            for (int step = 0; step <= 16; ++step) {
                const float distance = Distance(mouse, edgePoint(index, target, static_cast<float>(step) / 16.0f));
                if (distance < bestEdge) {
                    bestEdge = distance;
                    hitEdgeState = index;
                    hitEdgeIndex = edge;
                }
            }
        }
    }

    if (canvasHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) {
        m_Panning = true;
    }
    if (m_Panning) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
            m_PanX += ImGui::GetIO().MouseDelta.x;
            m_PanY += ImGui::GetIO().MouseDelta.y;
        } else {
            m_Panning = false;
        }
    }
    if (canvasHovered && std::abs(ImGui::GetIO().MouseWheel) > 0.0f) {
        const float next = std::clamp(m_Zoom * (ImGui::GetIO().MouseWheel > 0.0f ? 1.1f : 1.0f / 1.1f), 0.4f, 2.0f);
        const ImVec2 before = toGraph(mouse);
        m_Zoom = next;
        m_PanX = mouse.x - origin.x - before.x * m_Zoom;
        m_PanY = mouse.y - origin.y - before.y * m_Zoom;
    }

    if (canvasHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const int pin = hitPin(mouse);
        const int node = hitNode(mouse);
        if (!context.playing && pin >= 0) {
            m_Linking = true;
            m_LinkFrom = pin;
            m_Dragging = false;
            m_State = pin;
            m_Edge = -1;
        } else if (node >= 0) {
            m_State = node;
            m_Edge = -1;
            m_Linking = false;
            m_Dragging = !context.playing;
        } else if (hitEdgeState >= 0) {
            m_State = hitEdgeState;
            m_Edge = hitEdgeIndex;
            m_Dragging = false;
            m_Linking = false;
        } else {
            m_State = -1;
            m_Edge = -1;
            m_Dragging = false;
            m_Linking = false;
        }
    }
    if (m_Dragging && m_State >= 0 && m_State < static_cast<int>(animator.states.size())) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && !context.playing) {
            hyko::AnimatorState& state = animator.states[static_cast<std::size_t>(m_State)];
            if (!state.graphPlaced) {
                const ImVec2 fallback = FallbackPos(m_State);
                state.graphX = fallback.x;
                state.graphY = fallback.y;
                state.graphPlaced = true;
            }
            state.graphX += ImGui::GetIO().MouseDelta.x / m_Zoom;
            state.graphY += ImGui::GetIO().MouseDelta.y / m_Zoom;
        } else {
            m_Dragging = false;
        }
    }
    if (m_Linking && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        if (!context.playing) {
            const int target = hitNode(mouse);
            if (target >= 0 && target != m_LinkFrom && m_LinkFrom >= 0 &&
                m_LinkFrom < static_cast<int>(animator.states.size())) {
                hyko::AnimatorTransition transition;
                transition.to = animator.states[static_cast<std::size_t>(target)].name;
                hyko::AnimatorState& source = animator.states[static_cast<std::size_t>(m_LinkFrom)];
                source.transitions.push_back(std::move(transition));
                m_State = m_LinkFrom;
                m_Edge = static_cast<int>(source.transitions.size()) - 1;
            }
        }
        m_Linking = false;
    }
    if (canvasHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !context.playing) {
        m_MenuState = hitNode(mouse);
        m_MenuEdge = m_MenuState < 0 ? hitEdgeIndex : -1;
        if (m_MenuEdge >= 0) {
            m_MenuState = hitEdgeState;
        }
        const ImVec2 graph = toGraph(mouse);
        m_MenuX = graph.x;
        m_MenuY = graph.y;
        if (m_MenuState >= 0) {
            m_State = m_MenuState;
            m_Edge = m_MenuEdge;
        }
        ImGui::OpenPopup("AnimatorGraphMenu");
    }

    boxes.clear();
    boxes.resize(animator.states.size());
    for (int index = 0; index < static_cast<int>(animator.states.size()); ++index) {
        const ImVec2 local = GraphPos(animator.states[static_cast<std::size_t>(index)], index);
        NodeBox& box = boxes[static_cast<std::size_t>(index)];
        box.min = toScreen(local);
        box.max = Add(box.min, ImVec2(kNodeW * m_Zoom, kNodeH * m_Zoom));
        box.input = ImVec2(box.min.x, (box.min.y + box.max.y) * 0.5f);
        box.output = ImVec2(box.max.x, (box.min.y + box.max.y) * 0.5f);
    }

    for (int index = 0; index < static_cast<int>(animator.states.size()); ++index) {
        const hyko::AnimatorState& state = animator.states[static_cast<std::size_t>(index)];
        for (int edge = 0; edge < static_cast<int>(state.transitions.size()); ++edge) {
            const hyko::AnimatorTransition& transition = state.transitions[static_cast<std::size_t>(edge)];
            int target = -1;
            for (int other = 0; other < static_cast<int>(animator.states.size()); ++other) {
                if (animator.states[static_cast<std::size_t>(other)].name == transition.to) {
                    target = other;
                    break;
                }
            }
            if (target < 0 || boxes.empty()) {
                continue;
            }
            const ImVec2 start = boxes[static_cast<std::size_t>(index)].output;
            const ImVec2 end = boxes[static_cast<std::size_t>(target)].input;
            const float bend = std::max(48.0f, std::abs(end.x - start.x) * 0.45f);
            const ImVec2 c1(start.x + bend, start.y);
            const ImVec2 c2(end.x - bend, end.y);
            const bool live = context.playing && animator.blend < 1.0f && animator.previousState == state.name &&
                transition.to == animator.current;
            const bool selected = index == m_State && edge == m_Edge;
            const ImU32 color = live || selected ? kAccent : kEdge;
            const float thickness = live || selected ? 2.6f : 1.6f;
            draw->AddBezierCubic(start, c1, c2, end, color, thickness, 0);
            DrawArrow(draw, end, c2, color);
            const std::string label = EdgeLabel(transition);
            const ImVec2 mid = Cubic(start, c1, c2, end, 0.5f);
            const ImVec2 text = ImGui::CalcTextSize(label.c_str());
            const ImVec2 pad(4.0f, 2.0f);
            draw->AddRectFilled(Sub(Sub(mid, Mul(text, 0.5f)), pad), Add(Add(mid, Mul(text, 0.5f)), pad), IM_COL32(24, 26, 31, 230), 3.0f);
            draw->AddText(Sub(mid, Mul(text, 0.5f)), color, label.c_str());
        }
    }

    if (m_Linking && m_LinkFrom >= 0 && m_LinkFrom < static_cast<int>(boxes.size())) {
        const ImVec2 start = boxes[static_cast<std::size_t>(m_LinkFrom)].output;
        const float bend = std::max(48.0f, std::abs(mouse.x - start.x) * 0.45f);
        draw->AddBezierCubic(start, ImVec2(start.x + bend, start.y), ImVec2(mouse.x - bend, mouse.y), mouse, kAccent, 2.0f, 0);
    }

    const hyko::AnimatorState* liveState = nullptr;
    for (const hyko::AnimatorState& state : animator.states) {
        if (state.name == animator.current) {
            liveState = &state;
            break;
        }
    }
    const float liveDuration = liveState != nullptr ? AuthoredClipDuration(sprite, skeleton, liveState->clip, spriteFps) : 0.0f;
    for (int index = 0; index < static_cast<int>(animator.states.size()); ++index) {
        const hyko::AnimatorState& state = animator.states[static_cast<std::size_t>(index)];
        const NodeBox& box = boxes[static_cast<std::size_t>(index)];
        const bool live = context.playing && state.name == animator.current;
        const bool selected = index == m_State && m_Edge < 0;
        draw->AddRectFilled(box.min, box.max, kNode, 6.0f);
        const float header = std::min(22.0f * m_Zoom, (box.max.y - box.min.y) * 0.38f);
        draw->AddRectFilled(box.min, ImVec2(box.max.x, box.min.y + header), live ? kHeaderLive : kHeader, 6.0f);
        const ImU32 border = live ? kAccent : (selected ? IM_COL32(120, 168, 230, 255) : IM_COL32(70, 76, 88, 255));
        draw->AddRect(box.min, box.max, border, 6.0f, 0, live ? 2.5f : 1.25f);
        const std::string title = FitText(state.name, (box.max.x - box.min.x) - 16.0f);
        draw->AddText(ImVec2(box.min.x + 8.0f, box.min.y + 4.0f), kText, title.c_str());
        std::string clipLabel = state.clip.empty() ? "No clip" : state.clip;
        if (state.kind == hyko::AnimatorStateKind::BlendTree1D) {
            clipLabel = "1D Blend";
        } else if (state.kind == hyko::AnimatorStateKind::BlendTree2D) {
            clipLabel = "2D Blend";
        }
        draw->AddText(
            ImVec2(box.min.x + 8.0f, box.min.y + header + 6.0f),
            kMuted,
            FitText(clipLabel, (box.max.x - box.min.x) - 16.0f).c_str());
        if (state.name == animator.entry) {
            draw->AddText(ImVec2(box.min.x + 8.0f, box.max.y - 18.0f), kAccent, "Entry");
        }
        if (live && liveDuration > 0.0f) {
            const float norm = std::clamp(animator.time / liveDuration, 0.0f, 1.0f);
            draw->AddRectFilled(
                ImVec2(box.min.x + 2.0f, box.max.y - 4.0f),
                ImVec2(box.min.x + 2.0f + (box.max.x - box.min.x - 4.0f) * norm, box.max.y - 1.0f),
                kAccent);
        }
        draw->AddCircleFilled(box.input, 4.5f, kEdge);
        draw->AddCircleFilled(box.output, 5.5f, kAccent);
    }
    draw->PopClipRect();

    if (ImGui::BeginPopup("AnimatorGraphMenu")) {
        if (m_MenuState < 0) {
            if (ImGui::MenuItem("Add state")) {
                hyko::AnimatorState state;
                state.name = UniqueStateName(animator);
                state.graphPlaced = true;
                state.graphX = m_MenuX;
                state.graphY = m_MenuY;
                if (animator.entry.empty()) {
                    animator.entry = state.name;
                }
                animator.states.push_back(std::move(state));
                m_State = static_cast<int>(animator.states.size()) - 1;
                m_Edge = -1;
            }
        } else if (m_MenuState < static_cast<int>(animator.states.size())) {
            hyko::AnimatorState& state = animator.states[static_cast<std::size_t>(m_MenuState)];
            if (m_MenuEdge >= 0 && m_MenuEdge < static_cast<int>(state.transitions.size())) {
                if (ImGui::MenuItem("Delete transition")) {
                    state.transitions.erase(state.transitions.begin() + m_MenuEdge);
                    if (m_State == m_MenuState && m_Edge == m_MenuEdge) {
                        m_Edge = -1;
                    }
                }
            } else {
                if (ImGui::MenuItem("Set as entry")) {
                    animator.entry = state.name;
                }
                if (ImGui::MenuItem("Delete state")) {
                    DeleteState(animator, m_MenuState);
                    if (m_State == m_MenuState) {
                        m_State = -1;
                        m_Edge = -1;
                    } else if (m_State > m_MenuState) {
                        --m_State;
                    }
                }
            }
        }
        ImGui::EndPopup();
    }
    ImGui::EndChild();

    ImGui::SameLine();
    ImGui::BeginChild("AnimatorDetails", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders);
    if (context.playing) {
        ImGui::BeginDisabled();
    }
    if (m_State < 0 || m_State >= static_cast<int>(animator.states.size())) {
        ImGui::TextDisabled("Select a state or transition.");
    } else {
        hyko::AnimatorState& state = animator.states[static_cast<std::size_t>(m_State)];
        if (m_Edge >= 0 && m_Edge < static_cast<int>(state.transitions.size())) {
            hyko::AnimatorTransition& transition = state.transitions[static_cast<std::size_t>(m_Edge)];
            ImGui::TextUnformatted("Transition");
            ImGui::TextUnformatted("To");
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::BeginCombo("##to", transition.to.empty() ? "State" : transition.to.c_str())) {
                for (const hyko::AnimatorState& other : animator.states) {
                    if (other.name == state.name) {
                        continue;
                    }
                    if (ImGui::Selectable(other.name.c_str(), transition.to == other.name)) {
                        transition.to = other.name;
                    }
                }
                ImGui::EndCombo();
            }
            DragInputFloat("blend", "Blend", &transition.blendDuration, 0.01f, 0.0f, 5.0f, "%.2f s");
            DrawExitTime(transition);
            for (int test = 0; test < static_cast<int>(transition.conditions.size()); ++test) {
                hyko::AnimatorCondition& condition = transition.conditions[static_cast<std::size_t>(test)];
                ImGui::PushID(test);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::BeginCombo("##param", condition.parameter.empty() ? "Parameter" : condition.parameter.c_str())) {
                    for (const hyko::AnimatorParameter& parameter : animator.parameters) {
                        if (ImGui::Selectable(parameter.name.c_str(), condition.parameter == parameter.name)) {
                            condition.parameter = parameter.name;
                        }
                    }
                    ImGui::EndCombo();
                }
                const char* ops[] = {"Greater", "Less", "True", "False"};
                int op = static_cast<int>(condition.op);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##op", &op, ops, 4)) {
                    condition.op = static_cast<hyko::AnimatorCompare>(op);
                }
                if (condition.op == hyko::AnimatorCompare::Greater || condition.op == hyko::AnimatorCompare::Less) {
                    DragInputFloat("threshold", "Threshold", &condition.threshold, 0.02f, 0.0f, 0.0f, "%.3f");
                }
                if (ImGui::SmallButton("Remove condition")) {
                    transition.conditions.erase(transition.conditions.begin() + test);
                    ImGui::PopID();
                    break;
                }
                ImGui::PopID();
            }
            if (ImGui::SmallButton("Add condition")) {
                transition.conditions.push_back(hyko::AnimatorCondition{});
            }
            if (ImGui::SmallButton("Remove transition")) {
                state.transitions.erase(state.transitions.begin() + m_Edge);
                m_Edge = -1;
            }
        } else {
            ImGui::TextUnformatted("State");
            std::string edited = state.name;
            if (EditText("##state-name", edited) && !edited.empty() && edited != state.name) {
                const std::string previous = state.name;
                state.name = edited;
                Retarget(animator, previous, edited);
            }
            const char* kinds[] = {"Clip", "Blend Tree 1D", "Blend Tree 2D"};
            int kind = static_cast<int>(state.kind);
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::Combo("##kind", &kind, kinds, 3)) {
                state.kind = static_cast<hyko::AnimatorStateKind>(kind);
            }
            if (state.kind == hyko::AnimatorStateKind::Clip) {
                ImGui::TextUnformatted("Clip");
                DrawClipField("##clip", state.clip, sprite, skeleton);
            } else {
                ImGui::TextUnformatted("Blend X");
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::BeginCombo(
                        "##blendX",
                        state.blendParameter.empty() ? "Parameter" : state.blendParameter.c_str())) {
                    for (const hyko::AnimatorParameter& parameter : animator.parameters) {
                        if (parameter.type != hyko::AnimatorParamType::Float) {
                            continue;
                        }
                        if (ImGui::Selectable(parameter.name.c_str(), state.blendParameter == parameter.name)) {
                            state.blendParameter = parameter.name;
                        }
                    }
                    ImGui::EndCombo();
                }
                if (state.kind == hyko::AnimatorStateKind::BlendTree2D) {
                    ImGui::TextUnformatted("Blend Y");
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (ImGui::BeginCombo(
                            "##blendY",
                            state.blendParameterY.empty() ? "Parameter" : state.blendParameterY.c_str())) {
                        for (const hyko::AnimatorParameter& parameter : animator.parameters) {
                            if (parameter.type != hyko::AnimatorParamType::Float) {
                                continue;
                            }
                            if (ImGui::Selectable(parameter.name.c_str(), state.blendParameterY == parameter.name)) {
                                state.blendParameterY = parameter.name;
                            }
                        }
                        ImGui::EndCombo();
                    }
                }
                for (int motion = 0; motion < static_cast<int>(state.motions.size()); ++motion) {
                    hyko::BlendTreeMotion& entry = state.motions[static_cast<std::size_t>(motion)];
                    ImGui::PushID(motion);
                    DrawClipField("##motion", entry.clip, sprite, skeleton);
                    if (state.kind == hyko::AnimatorStateKind::BlendTree1D) {
                        DragInputFloat("threshold", "Threshold", &entry.threshold, 0.02f, 0.0f, 0.0f, "%.3f");
                    } else {
                        DragInputFloat("posX", "X", &entry.positionX, 0.02f, 0.0f, 0.0f, "%.3f");
                        DragInputFloat("posY", "Y", &entry.positionY, 0.02f, 0.0f, 0.0f, "%.3f");
                    }
                    if (ImGui::SmallButton("Remove motion")) {
                        state.motions.erase(state.motions.begin() + motion);
                        ImGui::PopID();
                        break;
                    }
                    ImGui::PopID();
                }
                if (ImGui::SmallButton("Add motion")) {
                    state.motions.push_back(hyko::BlendTreeMotion{});
                }
            }
            ImGui::Checkbox("Loop", &state.loop);
            DragInputFloat("speed", "Speed", &state.speed, 0.01f, 0.0f, 8.0f, "%.2f");
            if (ImGui::SmallButton("Set as entry")) {
                animator.entry = state.name;
            }
            DrawStateEvents(state, sprite, skeleton, spriteFps);
            if (ImGui::SmallButton("Delete state")) {
                DeleteState(animator, m_State);
                m_State = -1;
                m_Edge = -1;
            }
        }
    }
    if (context.playing) {
        ImGui::EndDisabled();
    }
    ImGui::EndChild();

    if (!context.playing && !ImGui::GetIO().WantTextInput &&
        ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
        if (m_State >= 0 && m_State < static_cast<int>(animator.states.size())) {
            hyko::AnimatorState& state = animator.states[static_cast<std::size_t>(m_State)];
            if (m_Edge >= 0 && m_Edge < static_cast<int>(state.transitions.size())) {
                state.transitions.erase(state.transitions.begin() + m_Edge);
                m_Edge = -1;
            } else {
                DeleteState(animator, m_State);
                m_State = -1;
                m_Edge = -1;
            }
        }
    }
    ImGui::End();
}
