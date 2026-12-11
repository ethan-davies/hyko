#include "Editor.h"
#include "EditorUtil.h"

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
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

void MoveHierarchyEntities(
    hyko::Scene& scene,
    const std::vector<hyko::EntityId>& moving,
    hyko::EntityId target,
    int kind) {
    const hyko::Entity* sibling = scene.Find(target);
    hyko::EntityId newParent = target;
    if (kind != 1 && sibling != nullptr) {
        newParent = sibling->parent;
    }

    std::vector<hyko::EntityId> allowed;
    allowed.reserve(moving.size());
    for (hyko::EntityId id : moving) {
        if (id == target || !CanDropEntity(scene, id, newParent)) {
            continue;
        }
        allowed.push_back(id);
    }

    if (kind == 1) {
        for (hyko::EntityId id : allowed) {
            scene.MoveToEnd(id, target);
        }
        return;
    }

    for (auto it = allowed.rbegin(); it != allowed.rend(); ++it) {
        if (kind == 0) {
            scene.MoveBefore(*it, target);
        } else {
            scene.MoveAfter(*it, target);
        }
    }
}

}  // namespace

bool Editor::IsSelected(hyko::EntityId id) const {
    return std::find(m_Selection.begin(), m_Selection.end(), id) != m_Selection.end();
}

void Editor::SelectOnly(hyko::EntityId id) {
    m_Selection.clear();
    if (id != hyko::kNullEntity && m_Scene.Find(id) != nullptr) {
        m_Selection.push_back(id);
        m_Selected = id;
        return;
    }
    m_Selected = hyko::kNullEntity;
}

void Editor::AddSelected(hyko::EntityId id) {
    if (id == hyko::kNullEntity || m_Scene.Find(id) == nullptr) {
        return;
    }
    if (!IsSelected(id)) {
        m_Selection.push_back(id);
    }
    m_Selected = id;
}

void Editor::ToggleSelected(hyko::EntityId id) {
    if (id == hyko::kNullEntity || m_Scene.Find(id) == nullptr) {
        return;
    }
    const auto it = std::find(m_Selection.begin(), m_Selection.end(), id);
    if (it == m_Selection.end()) {
        m_Selection.push_back(id);
        m_Selected = id;
        return;
    }
    m_Selection.erase(it);
    if (m_Selected == id) {
        m_Selected = m_Selection.empty() ? hyko::kNullEntity : m_Selection.back();
    }
}

void Editor::SetSelection(std::vector<hyko::EntityId> ids, hyko::EntityId primary) {
    m_Selection.clear();
    m_Selection.reserve(ids.size());
    for (hyko::EntityId id : ids) {
        if (id == hyko::kNullEntity || m_Scene.Find(id) == nullptr || IsSelected(id)) {
            continue;
        }
        m_Selection.push_back(id);
    }
    if (primary != hyko::kNullEntity && IsSelected(primary)) {
        m_Selected = primary;
    } else if (!m_Selection.empty()) {
        m_Selected = m_Selection.back();
    } else {
        m_Selected = hyko::kNullEntity;
    }
}

void Editor::ClearSelection() {
    m_Selection.clear();
    m_Selected = hyko::kNullEntity;
}

void Editor::PruneSelection() {
    std::vector<hyko::EntityId> live;
    live.reserve(m_Selection.size());
    for (hyko::EntityId id : m_Selection) {
        if (m_Scene.Find(id) != nullptr) {
            live.push_back(id);
        }
    }
    m_Selection = std::move(live);
    if (m_Scene.Find(m_Selected) == nullptr) {
        m_Selected = m_Selection.empty() ? hyko::kNullEntity : m_Selection.back();
    }
}

void Editor::ReconcileSelection() {
    PruneSelection();
    if (m_Selected == hyko::kNullEntity) {
        m_Selection.clear();
        return;
    }
    if (!IsSelected(m_Selected)) {
        m_Selection.clear();
        m_Selection.push_back(m_Selected);
    }
}

void Editor::SelectRange(hyko::EntityId from, hyko::EntityId to) {
    std::vector<hyko::EntityId> order;
    const auto walk = [&](auto& self, hyko::EntityId id) -> void {
        order.push_back(id);
        for (hyko::EntityId child : m_Scene.Children(id)) {
            self(self, child);
        }
    };
    for (hyko::EntityId root : m_Scene.Children(hyko::kNullEntity)) {
        walk(walk, root);
    }

    const auto fromIt = std::find(order.begin(), order.end(), from);
    const auto toIt = std::find(order.begin(), order.end(), to);
    if (fromIt == order.end() || toIt == order.end()) {
        SelectOnly(to);
        return;
    }
    if (toIt < fromIt) {
        m_Selection.assign(toIt, fromIt + 1);
    } else {
        m_Selection.assign(fromIt, toIt + 1);
    }
    m_Selected = to;
}

std::vector<hyko::EntityId> Editor::SelectionRoots() const {
    std::vector<hyko::EntityId> roots;
    for (hyko::EntityId id : m_Selection) {
        const hyko::Entity* entity = m_Scene.Find(id);
        if (entity == nullptr) {
            continue;
        }
        bool nested = false;
        hyko::EntityId parent = entity->parent;
        while (parent != hyko::kNullEntity) {
            if (IsSelected(parent)) {
                nested = true;
                break;
            }
            const hyko::Entity* parentEntity = m_Scene.Find(parent);
            if (parentEntity == nullptr) {
                break;
            }
            parent = parentEntity->parent;
        }
        if (!nested) {
            roots.push_back(id);
        }
    }
    return roots;
}

std::vector<hyko::EntityId> Editor::GizmoTargets() const {
    const auto ancestorOfSelected = [&](hyko::EntityId id) {
        if (id == m_Selected) {
            return false;
        }
        const hyko::Entity* selected = m_Scene.Find(m_Selected);
        hyko::EntityId parent = selected != nullptr ? selected->parent : hyko::kNullEntity;
        while (parent != hyko::kNullEntity) {
            if (parent == id) {
                return true;
            }
            const hyko::Entity* parentEntity = m_Scene.Find(parent);
            if (parentEntity == nullptr) {
                break;
            }
            parent = parentEntity->parent;
        }
        return false;
    };

    std::vector<hyko::EntityId> targets;
    for (hyko::EntityId id : SelectionRoots()) {
        if (ancestorOfSelected(id)) {
            continue;
        }
        targets.push_back(id);
    }
    if (m_Selected != hyko::kNullEntity &&
        std::find(targets.begin(), targets.end(), m_Selected) == targets.end()) {
        const hyko::Entity* entity = m_Scene.Find(m_Selected);
        if (entity != nullptr && entity->transform) {
            targets.push_back(m_Selected);
        }
    }
    return targets;
}

void Editor::DrawHierarchy() {
    ImGui::Begin("Hierarchy");

    if (!m_Playing && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput &&
        ImGui::IsKeyPressed(ImGuiKey_Delete)) {
        DestroySelection();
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
    const auto& loadedScenes = m_Scene.LoadedScenes();
    if (!loadedScenes.empty()) {
        std::string sceneToUnload;
        for (std::size_t sceneIdx = 0; sceneIdx < loadedScenes.size(); ++sceneIdx) {
            const hyko::LoadedScene& slot = loadedScenes[sceneIdx];
            const bool isActive = m_Scene.ActiveSceneId() == slot.id;
            const std::string header = isActive
                ? (slot.name + " [Active]##scene_" + slot.id)
                : (slot.name + "##scene_" + slot.id);
            const ImGuiTreeNodeFlags sceneFlags =
                ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
            const bool open = ImGui::TreeNodeEx(header.c_str(), sceneFlags);

            if (!m_Playing && ImGui::BeginPopupContextItem()) {
                if (ImGui::MenuItem("Set Active Scene", nullptr, isActive)) {
                    m_Scene.SetActiveScene(slot.id);
                }
                if (!slot.path.empty() && ImGui::MenuItem("Save Scene")) {
                    hyko::Scene sub = m_Scene.ExtractSubScene(slot.id);
                    hyko::SaveScene(sub, slot.path, AssetLookup(), ClearColorVec());
                }
                if (loadedScenes.size() > 1 && ImGui::MenuItem("Unload Scene")) {
                    sceneToUnload = slot.id;
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Create Entity Here")) {
                    m_Scene.SetActiveScene(slot.id);
                    CreateEntity(hyko::kNullEntity);
                }
                ImGui::EndPopup();
            }

            if (!m_Playing && ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kEntityPayload)) {
                    if (payload->DataSize == static_cast<int>(sizeof(hyko::EntityId))) {
                        hyko::EntityId dragged = hyko::kNullEntity;
                        std::memcpy(&dragged, payload->Data, sizeof(dragged));
                        std::vector<hyko::EntityId> moving = IsSelected(dragged) ? SelectionRoots() : std::vector<hyko::EntityId>{dragged};
                        const Checkpoint before = m_Checkpoint;
                        for (hyko::EntityId id : moving) {
                            m_Scene.MoveEntityToScene(id, slot.id);
                        }
                        CommitIfChanged(before);
                    }
                }
                ImGui::EndDragDropTarget();
            }

            if (open) {
                for (hyko::EntityId root : roots) {
                    const hyko::Entity* entity = m_Scene.Find(root);
                    if (entity == nullptr) {
                        continue;
                    }
                    const bool belongs = entity->sceneId == slot.id || (sceneIdx == 0 && entity->sceneId.empty());
                    if (belongs) {
                        DrawHierarchyNode(root);
                    }
                }
                ImGui::TreePop();
            }
        }
        if (!sceneToUnload.empty()) {
            const Checkpoint before = m_Checkpoint;
            m_Scene.UnloadScene(sceneToUnload);
            ReconcileSelection();
            CommitIfChanged(before);
        }
    } else {
        for (hyko::EntityId root : roots) {
            DrawHierarchyNode(root);
        }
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
                std::vector<hyko::EntityId> moving;
                if (IsSelected(dragged)) {
                    moving = SelectionRoots();
                } else {
                    moving.push_back(dragged);
                }
                for (hyko::EntityId id : moving) {
                    if (CanDropEntity(m_Scene, id, hyko::kNullEntity)) {
                        m_Scene.MoveToEnd(id, hyko::kNullEntity);
                    }
                }
            }
            if (const ImGuiPayload* assetPayload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                const char* text = static_cast<const char*>(assetPayload->Data);
                if (text != nullptr) {
                    const std::filesystem::path droppedPath(text);
                    if (droppedPath.extension() == ".hyko") {
                        hyko::Scene incoming;
                        glm::vec4 incomingClear = ClearColorVec();
                        if (hyko::LoadScene(incoming, droppedPath, AssetLookup(), incomingClear)) {
                            const Checkpoint before = m_Checkpoint;
                            if (m_Scene.LoadedScenes().empty()) {
                                const std::string primaryId = m_ScenePath.empty() ? std::string("main") : MakeAssetId(m_ScenePath);
                                const std::string primaryName = m_ScenePath.empty() ? std::string("Main Scene") : m_ScenePath.stem().string();
                                m_Scene.SetPrimaryScene(primaryId, primaryName, m_ScenePath);
                            }
                            const std::string addId = MakeAssetId(droppedPath);
                            m_Scene.LoadAdditive(std::move(incoming), addId, droppedPath.stem().string(), droppedPath);
                            CommitIfChanged(before);
                        }
                    }
                }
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
    if (id == m_Selected || IsSelected(id)) {
        flags |= ImGuiTreeNodeFlags_Selected;
    }
    if (children.empty()) {
        flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    }
    if (renaming) {
        flags |= ImGuiTreeNodeFlags_AllowOverlap;
    }

    const bool activeInHierarchy = m_Scene.IsActiveInHierarchy(id);
    const bool inPrefab = hyko::PrefabRoot(m_Scene, id) != hyko::kNullEntity;
    if (!activeInHierarchy) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    } else if (inPrefab) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.62f, 0.82f, 1.0f, 1.0f));
    }
    const std::string label = (renaming ? std::string() : name) + "###" + std::to_string(id);
    const bool opened = ImGui::TreeNodeEx(label.c_str(), flags);
    if (!activeInHierarchy || inPrefab) {
        ImGui::PopStyleColor();
    }

    if (!m_Playing && ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen()) {
        const ImGuiIO& io = ImGui::GetIO();
        if (io.KeyShift && m_Selected != hyko::kNullEntity) {
            SelectRange(m_Selected, id);
        } else if (io.KeyCtrl) {
            ToggleSelected(id);
        } else {
            SelectOnly(id);
        }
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
            if (IsSelected(id)) {
                CopySelection();
            } else {
                CopyEntity(id);
            }
        }
        if (ImGui::MenuItem("Paste", "Ctrl+V", false, HasEntityClipboard())) {
            PasteEntity(id);
        }
        if (ImGui::MenuItem("Duplicate", "Ctrl+D")) {
            if (IsSelected(id)) {
                DuplicateSelection();
            } else {
                DuplicateEntity(id);
            }
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Rename")) {
            BeginRename(id);
        }
        if (ImGui::MenuItem("Save as Prefab")) {
            m_SavePrefab = true;
        }
        if (ImGui::MenuItem("Delete")) {
            if (IsSelected(id)) {
                DestroySelection();
            } else {
                DestroyEntity(id);
            }
            removed = true;
        }
        if (!removed && parent != hyko::kNullEntity && ImGui::MenuItem("Unparent")) {
            if (IsSelected(id)) {
                for (hyko::EntityId root : SelectionRoots()) {
                    const hyko::Entity* selected = m_Scene.Find(root);
                    if (selected != nullptr && selected->parent != hyko::kNullEntity) {
                        m_Scene.Reparent(root, hyko::kNullEntity);
                    }
                }
            } else {
                m_Scene.Reparent(id, hyko::kNullEntity);
            }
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
                    std::vector<hyko::EntityId> moving{dragged};
                    if (IsSelected(dragged)) {
                        moving = SelectionRoots();
                    }
                    MoveHierarchyEntities(m_Scene, moving, target, 0);
                }
            } else if (kind == DropKind::After) {
                drawList->AddLine(
                    ImVec2(rowMin.x, rowMax.y),
                    ImVec2(rowMax.x, rowMax.y),
                    IM_COL32(240, 200, 70, 255),
                    2.0f);
                if (payload->IsDelivery()) {
                    std::vector<hyko::EntityId> moving{dragged};
                    if (IsSelected(dragged)) {
                        moving = SelectionRoots();
                    }
                    MoveHierarchyEntities(m_Scene, moving, target, 2);
                }
            } else {
                drawList->AddRectFilled(rowMin, rowMax, IM_COL32(80, 140, 220, 70));
                if (payload->IsDelivery()) {
                    std::vector<hyko::EntityId> moving{dragged};
                    if (IsSelected(dragged)) {
                        moving = SelectionRoots();
                    }
                    MoveHierarchyEntities(m_Scene, moving, target, 1);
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

    const bool is3D = m_ViewportMode == ViewportMode::View3D;
    const bool showGeneral = matches("Create Empty") || matches("Camera");
    if (showGeneral) {
        entry("Create Empty", [&] { CreateEntity(parent); });
        entry("Camera", [&] { CreateCamera(parent); });
    }

    if (!is3D) {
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
    } else {
        const bool show3DShapes = matches("Cube") || matches("Sphere") || matches("Plane") ||
            matches("Cylinder") || matches("Capsule") || matches("Torus");
        if (show3DShapes) {
            if (anyShown) {
                ImGui::Separator();
            }
            entry("Cube", [&] { CreateMeshPrimitive(parent, hyko::MeshPrimitive::Cube); });
            entry("Sphere", [&] { CreateMeshPrimitive(parent, hyko::MeshPrimitive::Sphere); });
            entry("Plane", [&] { CreateMeshPrimitive(parent, hyko::MeshPrimitive::Plane); });
            entry("Cylinder", [&] { CreateMeshPrimitive(parent, hyko::MeshPrimitive::Cylinder); });
            entry("Capsule", [&] { CreateMeshPrimitive(parent, hyko::MeshPrimitive::Capsule); });
            entry("Torus", [&] { CreateMeshPrimitive(parent, hyko::MeshPrimitive::Torus); });
        }
    }

    const bool showOther = (!is3D && (matches("Sprite") || matches("Tilemap"))) ||
        (is3D && (matches("Light 3D") || matches("Skybox"))) || matches("Particle Emitter") ||
        matches("UI Panel") || matches("UI Label") || matches("UI Button") || matches("UI Bar") ||
        matches("UI Image") || matches("UI Slider") || matches("UI Toggle") || matches("UI Text Input") ||
        matches("UI Scroll View") || matches("UI Horizontal Layout") || matches("UI Vertical Layout") ||
        matches("UI Grid Layout");
    if (showOther) {
        if (anyShown) {
            ImGui::Separator();
        }
        if (!is3D) {
            entry("Sprite", [&] {
                const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Sprite"), parent);
                m_Scene.AddComponent(id, hyko::ComponentType::Sprite);
                m_Selected = id;
            });
            entry("Tilemap", [&] {
                const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Tilemap"), parent);
                m_Scene.AddComponent(id, hyko::ComponentType::Tilemap);
                m_Selected = id;
            });
        } else {
            entry("Light 3D", [&] {
                const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Light"), parent);
                m_Scene.AddComponent(id, hyko::ComponentType::Light3D);
                m_Selected = id;
            });
            entry("Skybox", [&] {
                const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Skybox"), parent);
                m_Scene.AddComponent(id, hyko::ComponentType::Skybox);
                m_Selected = id;
            });
        }
        entry("Particle Emitter", [&] {
            const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Particle Emitter"), parent);
            m_Scene.AddComponent(id, hyko::ComponentType::ParticleEmitter);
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
        entry("UI Slider", [&] {
            const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Slider"), parent);
            m_Scene.AddComponent(id, hyko::ComponentType::Ui);
            if (hyko::Entity* entity = m_Scene.Find(id); entity != nullptr && entity->ui) {
                entity->ui->kind = hyko::UiWidget::Slider;
                entity->ui->size = {5.0f, 0.7f};
                entity->ui->value = 0.5f;
            }
            m_Selected = id;
        });
        entry("UI Toggle", [&] {
            const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Toggle"), parent);
            m_Scene.AddComponent(id, hyko::ComponentType::Ui);
            if (hyko::Entity* entity = m_Scene.Find(id); entity != nullptr && entity->ui) {
                entity->ui->kind = hyko::UiWidget::Toggle;
                entity->ui->size = {4.0f, 0.8f};
                entity->ui->text = "Toggle";
                entity->ui->textAlign = hyko::TextAlign::Left;
            }
            m_Selected = id;
        });
        entry("UI Text Input", [&] {
            const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Text Input"), parent);
            m_Scene.AddComponent(id, hyko::ComponentType::Ui);
            if (hyko::Entity* entity = m_Scene.Find(id); entity != nullptr && entity->ui) {
                entity->ui->kind = hyko::UiWidget::TextInput;
                entity->ui->size = {5.0f, 1.0f};
                entity->ui->textAlign = hyko::TextAlign::Left;
                entity->ui->placeholder = "Type here";
            }
            m_Selected = id;
        });
        entry("UI Scroll View", [&] {
            const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Scroll View"), parent);
            m_Scene.AddComponent(id, hyko::ComponentType::Ui);
            if (hyko::Entity* entity = m_Scene.Find(id); entity != nullptr && entity->ui) {
                entity->ui->kind = hyko::UiWidget::ScrollView;
                entity->ui->size = {6.0f, 4.0f};
                entity->ui->contentSize = {6.0f, 8.0f};
            }
            m_Selected = id;
        });
        entry("UI Horizontal Layout", [&] {
            const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Horizontal Layout"), parent);
            m_Scene.AddComponent(id, hyko::ComponentType::Ui);
            if (hyko::Entity* entity = m_Scene.Find(id); entity != nullptr && entity->ui) {
                entity->ui->kind = hyko::UiWidget::HorizontalLayout;
                entity->ui->size = {8.0f, 2.0f};
                entity->ui->spacing = 0.2f;
                entity->ui->padding = {0.2f, 0.2f};
            }
            m_Selected = id;
        });
        entry("UI Vertical Layout", [&] {
            const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Vertical Layout"), parent);
            m_Scene.AddComponent(id, hyko::ComponentType::Ui);
            if (hyko::Entity* entity = m_Scene.Find(id); entity != nullptr && entity->ui) {
                entity->ui->kind = hyko::UiWidget::VerticalLayout;
                entity->ui->size = {4.0f, 6.0f};
                entity->ui->spacing = 0.2f;
                entity->ui->padding = {0.2f, 0.2f};
            }
            m_Selected = id;
        });
        entry("UI Grid Layout", [&] {
            const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName("Grid Layout"), parent);
            m_Scene.AddComponent(id, hyko::ComponentType::Ui);
            if (hyko::Entity* entity = m_Scene.Find(id); entity != nullptr && entity->ui) {
                entity->ui->kind = hyko::UiWidget::GridLayout;
                entity->ui->size = {6.0f, 4.0f};
                entity->ui->spacing = 0.2f;
                entity->ui->padding = {0.2f, 0.2f};
                entity->ui->columns = 3;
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
        if (entity->camera) {
            if (m_ViewportMode == ViewportMode::View3D) {
                entity->camera->projection = hyko::ProjectionMode::Perspective;
                entity->camera->nearClip = hyko::CameraComponent::kPerspectiveNear;
                entity->camera->farClip = hyko::CameraComponent::kPerspectiveFar;
            }
            if (m_Scene.PrimaryCamera() == nullptr) {
                entity->camera->primary = true;
            }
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
    m_Scene.AddComponent(id, hyko::ComponentType::Sprite);
    if (hyko::Entity* entity = m_Scene.Find(id); entity != nullptr && entity->sprite) {
        entity->sprite->shape = kind;
    }
    m_Selected = id;
    return id;
}

hyko::EntityId Editor::CreateMeshPrimitive(hyko::EntityId parent, hyko::MeshPrimitive kind) {
    const char* base = "Mesh";
    switch (kind) {
    case hyko::MeshPrimitive::Cube: base = "Cube"; break;
    case hyko::MeshPrimitive::Sphere: base = "Sphere"; break;
    case hyko::MeshPrimitive::Plane: base = "Plane"; break;
    case hyko::MeshPrimitive::Capsule: base = "Capsule"; break;
    case hyko::MeshPrimitive::Cylinder: base = "Cylinder"; break;
    case hyko::MeshPrimitive::Torus: base = "Torus"; break;
    }
    const hyko::EntityId id = m_Scene.CreateEntity(NextEntityName(base), parent);
    m_Scene.AddComponent(id, hyko::ComponentType::Mesh);
    m_Scene.AddComponent(id, hyko::ComponentType::Material);
    if (hyko::Entity* entity = m_Scene.Find(id); entity != nullptr && entity->mesh) {
        entity->mesh->primitive = kind;
    }
    m_Selected = id;
    return id;
}

void Editor::DestroyEntity(hyko::EntityId id) {
    if (id == hyko::kNullEntity) {
        return;
    }
    m_Scene.DestroyEntity(id);
    PruneSelection();
    if (m_Scene.Find(m_Renaming) == nullptr) {
        m_Renaming = hyko::kNullEntity;
    }
}

void Editor::DestroySelection() {
    const std::vector<hyko::EntityId> roots = SelectionRoots();
    if (roots.empty()) {
        DestroyEntity(m_Selected);
        return;
    }
    for (hyko::EntityId id : roots) {
        m_Scene.DestroyEntity(id);
    }
    if (m_Scene.Find(m_Renaming) == nullptr) {
        m_Renaming = hyko::kNullEntity;
    }
    ClearSelection();
}

void Editor::AppendClipboardTree(hyko::EntityId id) {
    const auto capture = [&](auto& self, hyko::EntityId currentId, int parentIndex) -> void {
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

void Editor::CopyEntity(hyko::EntityId id) {
    if (m_Scene.Find(id) == nullptr) {
        return;
    }
    m_EntityClipboard.clear();
    AppendClipboardTree(id);
}

void Editor::CopySelection() {
    const std::vector<hyko::EntityId> roots = SelectionRoots();
    if (roots.empty()) {
        CopyEntity(m_Selected);
        return;
    }
    m_EntityClipboard.clear();
    for (hyko::EntityId id : roots) {
        AppendClipboardTree(id);
    }
}

hyko::EntityId Editor::PasteEntity(hyko::EntityId parent) {
    if (m_EntityClipboard.empty()) {
        return hyko::kNullEntity;
    }
    if (parent != hyko::kNullEntity && m_Scene.Find(parent) == nullptr) {
        parent = hyko::kNullEntity;
    }

    std::vector<hyko::EntityId> createdIds;
    std::vector<hyko::EntityId> createdRoots;
    createdIds.reserve(m_EntityClipboard.size());
    for (std::size_t i = 0; i < m_EntityClipboard.size(); ++i) {
        const ClipboardEntry& entry = m_EntityClipboard[i];
        const bool root = entry.parentIndex < 0;
        const std::string name = root ? NextEntityName(entry.entity.name) : entry.entity.name;
        const hyko::EntityId newId = m_Scene.CreateEntity(name);
        createdIds.push_back(newId);
        if (root) {
            createdRoots.push_back(newId);
        }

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

    std::unordered_map<hyko::EntityId, hyko::EntityId> remap;
    for (std::size_t index = 0; index < createdIds.size(); ++index) {
        remap.emplace(m_EntityClipboard[index].entity.id, createdIds[index]);
    }
    for (hyko::EntityId created : createdIds) {
        if (hyko::Entity* dst = m_Scene.Find(created)) {
            hyko::RemapEntityReferences(*dst, remap, false);
        }
    }

    const hyko::EntityId rootId = createdRoots.empty() ? createdIds.front() : createdRoots.front();
    SetSelection(createdRoots.empty() ? std::vector<hyko::EntityId>{rootId} : createdRoots, rootId);
    return rootId;
}

void Editor::DuplicateSelection() {
    const std::vector<hyko::EntityId> roots = SelectionRoots();
    if (roots.empty()) {
        if (m_Selected != hyko::kNullEntity) {
            DuplicateEntity(m_Selected);
        }
        return;
    }

    std::vector<ClipboardEntry> saved = std::move(m_EntityClipboard);
    std::vector<hyko::EntityId> created;
    created.reserve(roots.size());
    for (hyko::EntityId id : roots) {
        const hyko::Entity* source = m_Scene.Find(id);
        if (source == nullptr) {
            continue;
        }
        const hyko::EntityId parent = source->parent;
        CopyEntity(id);
        const hyko::EntityId duplicated = PasteEntity(parent);
        if (duplicated != hyko::kNullEntity) {
            created.push_back(duplicated);
        }
    }
    m_EntityClipboard = std::move(saved);
    if (!created.empty()) {
        SetSelection(created, created.back());
    }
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
