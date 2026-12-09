#include "Editor.h"
#include "EditorUtil.h"

#include <imgui.h>

#include <cfloat>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr const char* kEntityPayload = "HYKO_ENTITY";

bool CanDropEntity(const hyko::Scene& scene, hyko::EntityId dragged, hyko::EntityId newParent) {
    if (scene.Find(dragged) == nullptr) {
        return false;
    }
    hyko::EntityId cursor = newParent;
    while (cursor != hyko::kNullEntity) {
        if (cursor == dragged) {
            return false;
        }
        const hyko::Entity* entity = scene.Find(cursor);
        if (entity == nullptr) {
            return false;
        }
        cursor = entity->parent;
    }
    return true;
}

}  // namespace

void Editor::DrawHierarchy() {
    ImGui::Begin("Hierarchy");

    if (!m_Playing && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput &&
        ImGui::IsKeyPressed(ImGuiKey_Delete)) {
        DestroyEntity(m_Selected);
    }

    if (!m_Playing) {
        ImGui::SetNextWindowSizeConstraints(ImVec2(220.0f, 0.0f), ImVec2(320.0f, 360.0f));
        if (ImGui::BeginPopupContextWindow(
                "HierarchyWindowPopup",
                ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
            if (ImGui::IsWindowAppearing()) {
                m_CreateEntityQuery[0] = '\0';
                m_FocusCreateEntitySearch = true;
            }
            DrawCreateEntityMenu(hyko::kNullEntity);
            if (HasEntityClipboard()) {
                ImGui::Separator();
                if (ImGui::MenuItem("Paste")) {
                    PasteEntity(hyko::kNullEntity);
                }
            }
            ImGui::EndPopup();
        }
    }

    if (m_Scene.Entities().empty()) {
        ImGui::TextDisabled("Right-click to create an entity");
    }

    const std::vector<hyko::EntityId> roots = m_Scene.Children(hyko::kNullEntity);
    for (hyko::EntityId root : roots) {
        DrawHierarchyNode(root);
    }

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    if (avail.y > 0.0f) {
        ImGui::InvisibleButton("##hierarchy_pad", ImVec2(avail.x > 1.0f ? avail.x : 1.0f, avail.y));
        if (!m_Playing) {
            ImGui::SetNextWindowSizeConstraints(ImVec2(220.0f, 0.0f), ImVec2(320.0f, 360.0f));
            if (ImGui::BeginPopupContextItem("HierarchyPadPopup")) {
                if (ImGui::IsWindowAppearing()) {
                    m_CreateEntityQuery[0] = '\0';
                    m_FocusCreateEntitySearch = true;
                }
                DrawCreateEntityMenu(hyko::kNullEntity);
                ImGui::EndPopup();
            }
        }
        if (!m_Playing && ImGui::BeginDragDropTarget()) {
            const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(
                kEntityPayload,
                ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect);
            if (payload != nullptr && payload->DataSize == static_cast<int>(sizeof(hyko::EntityId)) && payload->IsDelivery()) {
                hyko::EntityId dragged = hyko::kNullEntity;
                std::memcpy(&dragged, payload->Data, sizeof(dragged));
                m_Scene.MoveToEnd(dragged, hyko::kNullEntity);
            }
            ImGui::EndDragDropTarget();
        }
    }

    ImGui::End();
}

void Editor::DrawHierarchyNode(hyko::EntityId id) {
    const hyko::Entity* entity = m_Scene.Find(id);
    if (entity == nullptr) {
        return;
    }

    const std::string name = entity->name;
    const hyko::EntityId parent = entity->parent;
    const std::vector<hyko::EntityId> children = m_Scene.Children(id);
    const bool renaming = m_Renaming == id;

    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth |
        ImGuiTreeNodeFlags_DefaultOpen;
    if (m_Selected == id) {
        flags |= ImGuiTreeNodeFlags_Selected;
    }
    if (children.empty()) {
        flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    }
    if (renaming) {
        flags |= ImGuiTreeNodeFlags_AllowOverlap;
    }

    const bool activeInHierarchy = m_Scene.IsActiveInHierarchy(id);
    if (!activeInHierarchy) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    }
    const std::string label = (renaming ? std::string() : name) + "###" + std::to_string(id);
    const bool opened = ImGui::TreeNodeEx(label.c_str(), flags);
    if (!activeInHierarchy) {
        ImGui::PopStyleColor();
    }

    if (!m_Playing && ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen()) {
        m_Selected = id;
    }
    if (!m_Playing && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        BeginRename(id);
    }

    bool removed = false;
    if (!m_Playing && ImGui::BeginPopupContextItem()) {
        ImGui::SetNextWindowSizeConstraints(ImVec2(220.0f, 0.0f), ImVec2(320.0f, 360.0f));
        if (ImGui::BeginMenu("Create Child")) {
            if (ImGui::IsWindowAppearing()) {
                m_CreateEntityQuery[0] = '\0';
                m_FocusCreateEntitySearch = true;
            }
            DrawCreateEntityMenu(id);
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Copy", "Ctrl+C")) {
            CopyEntity(id);
        }
        if (ImGui::MenuItem("Paste", "Ctrl+V", false, HasEntityClipboard())) {
            PasteEntity(id);
        }
        if (ImGui::MenuItem("Duplicate", "Ctrl+D")) {
            DuplicateEntity(id);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Rename")) {
            BeginRename(id);
        }
        if (ImGui::MenuItem("Save as Prefab")) {
            m_SavePrefab = true;
        }
        if (ImGui::MenuItem("Delete")) {
            DestroyEntity(id);
            removed = true;
        }
        if (!removed && parent != hyko::kNullEntity && ImGui::MenuItem("Unparent")) {
            m_Scene.Reparent(id, hyko::kNullEntity);
        }
        ImGui::EndPopup();
    }

    if (removed) {
        if (!children.empty() && opened) {
            ImGui::TreePop();
        }
        return;
    }

    if (!m_Playing && m_Renaming != id) {
        if (ImGui::BeginDragDropSource()) {
            ImGui::SetDragDropPayload(kEntityPayload, &id, sizeof(id));
            ImGui::TextUnformatted(name.c_str());
            ImGui::EndDragDropSource();
        }
    }
    const bool allowInsertAfter = children.empty() || !opened;
    HandleHierarchyDrop(id, allowInsertAfter);

    if (m_Renaming == id) {
        ImGui::SameLine();
        bool skipClose = false;
        if (m_RenameFocus) {
            ImGui::SetKeyboardFocusHere();
            m_RenameFocus = false;
            skipClose = true;
        }
        ImGui::SetNextItemWidth(-1.0f);
        const bool submitted = ImGui::InputText(
            "##rename",
            m_RenameBuffer,
            sizeof(m_RenameBuffer),
            ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        const bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape);
        if (!skipClose && (submitted || ImGui::IsItemDeactivated())) {
            if (!escape && m_RenameBuffer[0] != '\0') {
                m_Scene.Rename(id, m_RenameBuffer);
            }
            m_Renaming = hyko::kNullEntity;
        }
    }

    if (children.empty() || !opened) {
        return;
    }

    for (hyko::EntityId child : children) {
        const hyko::Entity* childEntity = m_Scene.Find(child);
        if (childEntity == nullptr || childEntity->parent != id) {
            continue;
        }
        DrawHierarchyNode(child);
    }
    ImGui::TreePop();
}

void Editor::HandleHierarchyDrop(hyko::EntityId target, bool allowInsertAfter) {
    if (m_Playing) {
        return;
    }
    const ImVec2 rowMin = ImGui::GetItemRectMin();
    const ImVec2 rowMax = ImGui::GetItemRectMax();
    if (!ImGui::BeginDragDropTarget()) {
        return;
    }

    const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(
        kEntityPayload,
        ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect);
    if (payload != nullptr && payload->DataSize == static_cast<int>(sizeof(hyko::EntityId))) {
        hyko::EntityId dragged = hyko::kNullEntity;
        std::memcpy(&dragged, payload->Data, sizeof(dragged));

        const hyko::Entity* sibling = m_Scene.Find(target);
        const float height = std::max(rowMax.y - rowMin.y, 1.0f);
        const float localY = ImGui::GetMousePos().y - rowMin.y;

        enum class DropKind { Before, Into, After };
        DropKind kind = DropKind::Into;
        if (dragged != target && sibling != nullptr && localY < height * 0.5f) {
            kind = DropKind::Before;
        } else if (allowInsertAfter && dragged != target && sibling != nullptr && localY > height * 0.72f) {
            kind = DropKind::After;
        }

        hyko::EntityId newParent = target;
        if (kind != DropKind::Into && sibling != nullptr) {
            newParent = sibling->parent;
        }
        if (CanDropEntity(m_Scene, dragged, newParent)) {
            ImDrawList* drawList = ImGui::GetWindowDrawList();
            if (kind == DropKind::Before) {
                drawList->AddLine(
                    ImVec2(rowMin.x, rowMin.y),
                    ImVec2(rowMax.x, rowMin.y),
                    IM_COL32(240, 200, 70, 255),
                    2.0f);
                if (payload->IsDelivery()) {
                    m_Scene.MoveBefore(dragged, target);
                }
            } else if (kind == DropKind::After) {
                drawList->AddLine(
                    ImVec2(rowMin.x, rowMax.y),
                    ImVec2(rowMax.x, rowMax.y),
                    IM_COL32(240, 200, 70, 255),
                    2.0f);
                if (payload->IsDelivery()) {
                    m_Scene.MoveAfter(dragged, target);
                }
            } else {
                drawList->AddRectFilled(rowMin, rowMax, IM_COL32(80, 140, 220, 70));
                if (payload->IsDelivery()) {
                    m_Scene.MoveToEnd(dragged, target);
                }
            }
        }
    }

    ImGui::EndDragDropTarget();
}

void Editor::DrawCreateEntityMenu(hyko::EntityId parent) {
    if (m_FocusCreateEntitySearch) {
        ImGui::SetKeyboardFocusHere();
        m_FocusCreateEntitySearch = false;
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    const bool submitted = ImGui::InputTextWithHint(
        "##create-entity-search",
        "Search...",
        m_CreateEntityQuery,
        sizeof(m_CreateEntityQuery),
        ImGuiInputTextFlags_EnterReturnsTrue);

    const std::string query = LowerCopy(m_CreateEntityQuery);
    const auto matches = [&](const char* label) {
        return query.empty() || LowerCopy(label).find(query) != std::string::npos;
    };

    bool anyShown = false;
    bool triggered = false;
    auto entry = [&](const char* label, auto&& action) {
        if (!matches(label)) {
            return;
        }
        anyShown = true;
        if (ImGui::MenuItem(label) || (submitted && !triggered)) {
            triggered = true;
            action();
            ImGui::CloseCurrentPopup();
        }
    };

    const bool showGeneral = matches("Create Empty") || matches("Camera");
    if (showGeneral) {
        entry("Create Empty", [&] { CreateEntity(parent); });
        entry("Camera", [&] { CreateCamera(parent); });
    }

    const bool showShapes = matches("Square") || matches("Circle") || matches("Triangle") ||
        matches("Diamond") || matches("Hexagon") || matches("Star");
    if (showShapes) {
        if (anyShown) {
            ImGui::Separator();
        }
        entry("Square", [&] { CreateShape(parent, hyko::ShapeKind::Square); });
        entry("Circle", [&] { CreateShape(parent, hyko::ShapeKind::Circle); });
        entry("Triangle", [&] { CreateShape(parent, hyko::ShapeKind::Triangle); });
        entry("Diamond", [&] { CreateShape(parent, hyko::ShapeKind::Diamond); });
        entry("Hexagon", [&] { CreateShape(parent, hyko::ShapeKind::Hexagon); });
        entry("Star", [&] { CreateShape(parent, hyko::ShapeKind::Star); });
    }

    const bool showOther = matches("Sprite") || matches("Particle Emitter") || matches("Tilemap") ||
        matches("UI Panel") || matches("UI Label") || matches("UI Button");
    if (showOther) {
        if (anyShown) {
            ImGui::Separator();
        }
        entry("Sprite", [&] {
            const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Sprite"), parent);
            m_Scene.AddComponent(id, hyko::ComponentType::Sprite);
            m_Selected = id;
        });
        entry("Particle Emitter", [&] {
            const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Particle Emitter"), parent);
            m_Scene.AddComponent(id, hyko::ComponentType::ParticleEmitter);
            m_Selected = id;
        });
        entry("Tilemap", [&] {
            const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Tilemap"), parent);
            m_Scene.AddComponent(id, hyko::ComponentType::Tilemap);
            m_Selected = id;
        });
        entry("UI Panel", [&] {
            const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Panel"), parent);
            m_Scene.AddComponent(id, hyko::ComponentType::Ui);
            if (hyko::Entity* entity = m_Scene.Find(id); entity != nullptr && entity->ui) {
                entity->ui->kind = hyko::UiWidget::Panel;
            }
            m_Selected = id;
        });
        entry("UI Label", [&] {
            const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Label"), parent);
            m_Scene.AddComponent(id, hyko::ComponentType::Ui);
            if (hyko::Entity* entity = m_Scene.Find(id); entity != nullptr && entity->ui) {
                entity->ui->kind = hyko::UiWidget::Label;
                entity->ui->text = "Label";
            }
            m_Selected = id;
        });
        entry("UI Button", [&] {
            const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Button"), parent);
            m_Scene.AddComponent(id, hyko::ComponentType::Ui);
            if (hyko::Entity* entity = m_Scene.Find(id); entity != nullptr && entity->ui) {
                entity->ui->kind = hyko::UiWidget::Button;
                entity->ui->text = "Button";
            }
            m_Selected = id;
        });
        entry("UI Bar", [&] {
            const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Bar"), parent);
            m_Scene.AddComponent(id, hyko::ComponentType::Ui);
            if (hyko::Entity* entity = m_Scene.Find(id); entity != nullptr && entity->ui) {
                entity->ui->kind = hyko::UiWidget::Bar;
                entity->ui->value = 0.75f;
            }
            m_Selected = id;
        });
        entry("UI Image", [&] {
            const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Image"), parent);
            m_Scene.AddComponent(id, hyko::ComponentType::Ui);
            if (hyko::Entity* entity = m_Scene.Find(id); entity != nullptr && entity->ui) {
                entity->ui->kind = hyko::UiWidget::Image;
                entity->ui->size = {3.0f, 3.0f};
                entity->ui->color = {1.0f, 1.0f, 1.0f, 1.0f};
            }
            m_Selected = id;
        });
    }

    if (!anyShown) {
        ImGui::TextDisabled("No matching items");
    }
}

hyko::EntityId Editor::CreateEntity(hyko::EntityId parent) {
    const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Entity"), parent);
    m_Selected = id;
    return id;
}

hyko::EntityId Editor::CreateCamera(hyko::EntityId parent) {
    const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Camera"), parent);
    m_Scene.AddComponent(id, hyko::ComponentType::Camera);
    if (hyko::Entity* entity = m_Scene.Find(id)) {
        if (entity->camera && m_Scene.PrimaryCamera() == nullptr) {
            entity->camera->primary = true;
        }
    }
    m_Selected = id;
    return id;
}

hyko::EntityId Editor::CreateShape(hyko::EntityId parent, hyko::ShapeKind kind) {
    const char* base = "Shape";
    switch (kind) {
    case hyko::ShapeKind::Square: base = "Square"; break;
    case hyko::ShapeKind::Circle: base = "Circle"; break;
    case hyko::ShapeKind::Triangle: base = "Triangle"; break;
    case hyko::ShapeKind::Diamond: base = "Diamond"; break;
    case hyko::ShapeKind::Hexagon: base = "Hexagon"; break;
    case hyko::ShapeKind::Star: base = "Star"; break;
    }
    const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName(base), parent);
    m_Scene.AddComponent(id, hyko::ComponentType::Shape);
    if (hyko::Entity* entity = m_Scene.Find(id); entity != nullptr && entity->shape) {
        entity->shape->kind = kind;
    }
    m_Selected = id;
    return id;
}

void Editor::DestroyEntity(hyko::EntityId id) {
    if (id == hyko::kNullEntity) {
        return;
    }
    m_Scene.DestroyEntity(id);
    if (m_Scene.Find(m_Selected) == nullptr) {
        m_Selected = hyko::kNullEntity;
    }
    if (m_Scene.Find(m_Renaming) == nullptr) {
        m_Renaming = hyko::kNullEntity;
    }
}

void Editor::CopyEntity(hyko::EntityId id) {
    const hyko::Entity* root = m_Scene.Find(id);
    if (root == nullptr) {
        return;
    }
    m_EntityClipboard.clear();
    auto capture = [&](auto& self, hyko::EntityId currentId, int parentIndex) -> void {
        const hyko::Entity* current = m_Scene.Find(currentId);
        if (current == nullptr) {
            return;
        }
        const int myIndex = static_cast<int>(m_EntityClipboard.size());
        m_EntityClipboard.push_back(ClipboardEntry{*current, parentIndex});
        for (const hyko::EntityId child : m_Scene.Children(currentId)) {
            self(self, child, myIndex);
        }
    };
    capture(capture, id, -1);
}

hyko::EntityId Editor::PasteEntity(hyko::EntityId parent) {
    if (m_EntityClipboard.empty()) {
        return hyko::kNullEntity;
    }
    if (parent != hyko::kNullEntity && m_Scene.Find(parent) == nullptr) {
        parent = hyko::kNullEntity;
    }

    std::vector<hyko::EntityId> createdIds;
    createdIds.reserve(m_EntityClipboard.size());
    for (std::size_t i = 0; i < m_EntityClipboard.size(); ++i) {
        const ClipboardEntry& entry = m_EntityClipboard[i];
        const std::string name = i == 0 ? NextEntityName(entry.entity.name) : entry.entity.name;
        const hyko::EntityId newId = m_Scene.CreateEntity(name);
        createdIds.push_back(newId);

        if (hyko::Entity* dst = m_Scene.Find(newId)) {
            *dst = entry.entity;
            dst->id = newId;
            dst->parent = hyko::kNullEntity;
            dst->name = name;
        }

        const hyko::EntityId targetParent =
            entry.parentIndex >= 0 ? createdIds[static_cast<std::size_t>(entry.parentIndex)] : parent;
        if (targetParent != hyko::kNullEntity) {
            m_Scene.Reparent(newId, targetParent);
        }
    }

    const hyko::EntityId rootId = createdIds.front();
    m_Selected = rootId;
    return rootId;
}

hyko::EntityId Editor::DuplicateEntity(hyko::EntityId id) {
    const hyko::Entity* source = m_Scene.Find(id);
    if (source == nullptr) {
        return hyko::kNullEntity;
    }
    const hyko::EntityId parent = source->parent;
    std::vector<ClipboardEntry> saved = std::move(m_EntityClipboard);
    CopyEntity(id);
    const hyko::EntityId duplicated = PasteEntity(parent);
    m_EntityClipboard = std::move(saved);
    return duplicated;
}

std::string Editor::NextEntityName(std::string_view base) const {
    auto taken = [this](const std::string& name) {
        for (const hyko::Entity& entity : m_Scene.Entities()) {
            if (entity.name == name) {
                return true;
            }
        }
        return false;
    };

    const std::string prefix(base);
    if (!taken(prefix)) {
        return prefix;
    }
    for (int index = 2;; ++index) {
        const std::string name = prefix + " " + std::to_string(index);
        if (!taken(name)) {
            return name;
        }
    }
}

void Editor::BeginRename(hyko::EntityId id) {
    const hyko::Entity* entity = m_Scene.Find(id);
    if (entity == nullptr) {
        return;
    }
    m_Renaming = id;
    m_RenameFocus = true;
    std::snprintf(m_RenameBuffer, sizeof(m_RenameBuffer), "%s", entity->name.c_str());
}
