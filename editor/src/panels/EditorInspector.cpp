#include "Editor.h"

#include "EditorUtil.h"
#include "hyko/DataAsset.h"

#include "tools/NativeFileDialog.h"

#include "hyko/AssetPath.h"
#include "hyko/Log.h"
#include "hyko/Mesh.h"
#include "hyko/Navigation3D.h"
#include "hyko/Shader.h"
#include "hyko/SpriteAsset.h"
#include "hyko/TilemapOps.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "panels/InspectorWidgets.h"

using namespace hyko::editor_detail;

const char* AssetKindLabel(int kind) {
    switch (static_cast<hyko::AssetKind>(kind)) {
    case hyko::AssetKind::Sprite:
        return "Sprite";
    case hyko::AssetKind::Mesh:
        return "Mesh";
    case hyko::AssetKind::Material:
        return "Material";
    case hyko::AssetKind::Prefab:
        return "Prefab";
    case hyko::AssetKind::Sound:
        return "Sound";
    case hyko::AssetKind::Scene:
        return "Scene";
    case hyko::AssetKind::DataAsset:
        return "DataAsset";
    }
    return "Asset";
}

bool AssetPathMatches(int kind, const std::filesystem::path& path) {
    switch (static_cast<hyko::AssetKind>(kind)) {
    case hyko::AssetKind::Sprite:
        return IsSpritePath(path);
    case hyko::AssetKind::Mesh:
        return IsModelPath(path);
    case hyko::AssetKind::Material:
        return IsImagePath(path);
    case hyko::AssetKind::Prefab:
        return IsPrefabPath(path);
    case hyko::AssetKind::Sound:
        return IsSoundPath(path);
    case hyko::AssetKind::Scene:
        return IsScenePath(path);
    case hyko::AssetKind::DataAsset:
        return LowerExtension(path) == ".asset";
    }
    return false;
}

hyko::ScriptField MakeScriptElement(const hyko::ScriptField& parent) {
    hyko::ScriptField element;
    element.type = static_cast<hyko::ScriptFieldType>(parent.elementType);
    if (element.type == hyko::ScriptFieldType::Color) {
        element.color = glm::vec4(1.0f);
    }
    if (element.type == hyko::ScriptFieldType::Asset) {
        element.assetKind = parent.elements.empty() ? static_cast<int>(hyko::AssetKind::Sprite) : parent.elements.back().assetKind;
    }
    return element;
}

bool Editor::EditAssetField(hyko::ScriptField& field, const char* label) {
    bool changed = false;
    ImGui::TextUnformatted(label);
    ImGui::SameLine();
    ImGui::TextDisabled("%s", AssetKindLabel(field.assetKind));
    const std::string shown = field.text.empty() ? std::string("None") : field.text;
    ImGui::TextUnformatted(shown.c_str());
    if (ImGui::BeginDragDropTarget()) {
        const bool prefab = field.assetKind == static_cast<int>(hyko::AssetKind::Prefab);
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(prefab ? kPrefabPayload : kAssetPayload)) {
            const char* text = static_cast<const char*>(payload->Data);
            if (text != nullptr && AssetPathMatches(field.assetKind, std::filesystem::path(text))) {
                field.text = MakeAssetId(std::filesystem::path(text));
                changed = true;
            }
        }
        ImGui::EndDragDropTarget();
    }
    if (!field.text.empty() && ImGui::SmallButton("Clear")) {
        field.text.clear();
        changed = true;
    }
    return changed;
}

bool EditEnumField(hyko::ScriptField& field, const char* label, const std::vector<std::string>& names) {
    if (names.empty()) {
        return DragInputInt(label, label, &field.integer, 0.15f, 0, 0);
    }
    const int count = static_cast<int>(names.size());
    int index = field.integer;
    if (index < 0 || index >= count) {
        index = 0;
    }
    bool changed = false;
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo(label, names[static_cast<std::size_t>(index)].c_str())) {
        for (int nameIndex = 0; nameIndex < count; ++nameIndex) {
            if (ImGui::Selectable(names[static_cast<std::size_t>(nameIndex)].c_str(), nameIndex == field.integer)) {
                field.integer = nameIndex;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}

bool Editor::EditScriptField(hyko::ScriptField& field, const char* label, const std::vector<std::string>* enumNames) {
    bool changed = false;
    switch (field.type) {
    case hyko::ScriptFieldType::Bool:
        changed = ImGui::Checkbox(label, &field.boolean);
        break;
    case hyko::ScriptFieldType::Int:
        changed = DragInputInt(label, label, &field.integer, 0.15f, 0, 0);
        break;
    case hyko::ScriptFieldType::Float:
        changed = DragInputFloat(label, label, &field.number, 0.05f, 0.0f, 0.0f, "%.3f");
        break;
    case hyko::ScriptFieldType::Vec2: {
        ImGui::TextUnformatted(label);
        const AxisEdit edit = DragAxes(label, &field.vec.x, 0.05f, 0.0f, 0.0f);
        changed = edit.x || edit.y;
        break;
    }
    case hyko::ScriptFieldType::Vec3: {
        ImGui::TextUnformatted(label);
        const AxisEdit3 edit = DragAxes3(label, &field.vec3.x, 0.05f, 0.0f, 0.0f);
        changed = edit.x || edit.y || edit.z;
        break;
    }
    case hyko::ScriptFieldType::Color: {
        float color[4] = {field.color.x, field.color.y, field.color.z, field.color.w};
        if (ImGui::ColorEdit4(label, color, ImGuiColorEditFlags_AlphaBar)) {
            field.color = glm::vec4(color[0], color[1], color[2], color[3]);
            changed = true;
        }
        break;
    }
    case hyko::ScriptFieldType::String: {
        char buffer[512];
        std::snprintf(buffer, sizeof(buffer), "%s", field.text.c_str());
        ImGui::TextUnformatted(label);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputText("##text", buffer, sizeof(buffer))) {
            field.text = buffer;
            changed = true;
        }
        break;
    }
    case hyko::ScriptFieldType::Entity: {
        std::uint64_t value = field.entity;
        ImGui::TextUnformatted(label);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputScalar("##entity", ImGuiDataType_U64, &value)) {
            field.entity = value;
            changed = true;
        }
        break;
    }
    case hyko::ScriptFieldType::Asset:
        changed = EditAssetField(field, label);
        break;
    case hyko::ScriptFieldType::Enum:
        changed = EditEnumField(field, label, enumNames != nullptr ? *enumNames : field.enumNames);
        break;
    case hyko::ScriptFieldType::Vector: {
        const std::string title = std::string(label) + " (" + std::to_string(field.elements.size()) + ")";
        if (ImGui::TreeNodeEx(title.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
            int removeAt = -1;
            for (int index = 0; index < static_cast<int>(field.elements.size()); ++index) {
                ImGui::PushID(index);
                if (ImGui::SmallButton("Remove")) {
                    removeAt = index;
                }
                ImGui::SameLine();
                const std::string elementLabel = "[" + std::to_string(index) + "]";
                const std::vector<std::string>* names =
                    field.elementType == static_cast<int>(hyko::ScriptFieldType::Enum) ? &field.enumNames : nullptr;
                changed = EditScriptField(field.elements[static_cast<std::size_t>(index)], elementLabel.c_str(), names) ||
                    changed;
                ImGui::PopID();
            }
            if (removeAt >= 0) {
                field.elements.erase(field.elements.begin() + removeAt);
                changed = true;
            }
            if (ImGui::SmallButton("Add")) {
                field.elements.push_back(MakeScriptElement(field));
                changed = true;
            }
            ImGui::TreePop();
        }
        break;
    }
    }
    return changed;
}



void Editor::EditBlendMode(hyko::BlendMode& blend) {
    const char* modes[] = {"Alpha", "Additive", "Multiply"};
    int index = static_cast<int>(blend);
    ImGui::TextUnformatted("Blend");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::Combo("##blend-mode", &index, modes, 3)) {
        blend = static_cast<hyko::BlendMode>(index);
    }
}

void Editor::EditShaderSurface(
    std::string& vertexPath,
    std::string& fragmentPath,
    hyko::ShaderHandle& shader,
    std::vector<hyko::ShaderUniform>& uniforms) {
    const auto reload = [&]() {
        if (vertexPath.empty() || fragmentPath.empty()) {
            shader = {};
            if (vertexPath.empty() && fragmentPath.empty()) {
                uniforms.clear();
            }
            return;
        }
        shader = m_Resources.LoadShader(ResolveAsset(vertexPath), ResolveAsset(fragmentPath));
        const hyko::Shader* program = m_Resources.Get(shader);
        if (program != nullptr && program->IsValid()) {
            MergeReflectedUniforms(*program, uniforms);
        }
    };
    const auto acceptShader = [&](const std::filesystem::path& file) {
        const std::string extension = LowerExtension(file);
        if (extension == ".vert") {
            vertexPath = MakeAssetId(file);
            reload();
        } else if (extension == ".frag") {
            fragmentPath = MakeAssetId(file);
            reload();
        }
    };
    const auto dropTarget = [&]() {
        if (!ImGui::BeginDragDropTarget()) {
            return;
        }
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
            const char* text = static_cast<const char*>(payload->Data);
            if (text != nullptr) {
                acceptShader(std::filesystem::path(text));
            }
        }
        ImGui::EndDragDropTarget();
    };

    ImGui::TextUnformatted("Vertex shader");
    if (EditText("##shader-vert", vertexPath, 512)) {
        reload();
    }
    dropTarget();
    ImGui::TextUnformatted("Fragment shader");
    if (EditText("##shader-frag", fragmentPath, 512)) {
        reload();
    }
    dropTarget();
    if ((!vertexPath.empty() || !fragmentPath.empty()) && ImGui::SmallButton("Clear shader")) {
        vertexPath.clear();
        fragmentPath.clear();
        shader = {};
        uniforms.clear();
    }
    if (!vertexPath.empty() && !fragmentPath.empty()) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Reload shader")) {
            hyko::Shader* program = m_Resources.Get(shader);
            if (program == nullptr) {
                reload();
            } else if (program->Reload()) {
                MergeReflectedUniforms(*program, uniforms);
            }
        }
    }
    SectionNote("Leave both paths empty to use the built-in shader. Drop a .vert or .frag file to assign it.");

    for (hyko::ShaderUniform& uniform : uniforms) {
        ImGui::PushID(uniform.name.c_str());
        ImGui::TextUnformatted(uniform.name.c_str());
        ImGui::SetNextItemWidth(-FLT_MIN);
        switch (uniform.type) {
        case hyko::ShaderUniformType::Float:
            ImGui::DragFloat("##value", &uniform.value.x, 0.01f);
            break;
        case hyko::ShaderUniformType::Vec2:
            ImGui::DragFloat2("##value", &uniform.value.x, 0.01f);
            break;
        case hyko::ShaderUniformType::Vec3:
            if (NameHasColor(uniform.name)) {
                ImGui::ColorEdit3("##value", &uniform.value.x);
            } else {
                ImGui::DragFloat3("##value", &uniform.value.x, 0.01f);
            }
            break;
        case hyko::ShaderUniformType::Vec4:
            if (NameHasColor(uniform.name)) {
                ImGui::ColorEdit4("##value", &uniform.value.x, ImGuiColorEditFlags_AlphaBar);
            } else {
                ImGui::DragFloat4("##value", &uniform.value.x, 0.01f);
            }
            break;
        case hyko::ShaderUniformType::Int: {
            int number = static_cast<int>(std::lround(uniform.value.x));
            if (ImGui::DragInt("##value", &number, 0.1f)) {
                uniform.value.x = static_cast<float>(number);
            }
            break;
        }
        case hyko::ShaderUniformType::Bool: {
            bool enabled = uniform.value.x != 0.0f;
            if (ImGui::Checkbox("##value", &enabled)) {
                uniform.value.x = enabled ? 1.0f : 0.0f;
            }
            break;
        }
        case hyko::ShaderUniformType::Texture:
            if (EditText("##texture", uniform.texturePath, 512)) {
                uniform.texture = uniform.texturePath.empty() ? hyko::TextureHandle{}
                                                              : m_Resources.LoadTexture(ResolveAsset(uniform.texturePath));
            }
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                    const char* text = static_cast<const char*>(payload->Data);
                    if (text != nullptr) {
                        const std::filesystem::path file(text);
                        if (IsImagePath(file)) {
                            uniform.texturePath = MakeAssetId(file);
                            uniform.texture = m_Resources.LoadTexture(file);
                        }
                    }
                }
                ImGui::EndDragDropTarget();
            }
            if (!uniform.texturePath.empty() && ImGui::SmallButton("Clear texture")) {
                uniform.texturePath.clear();
                uniform.texture = {};
            }
            break;
        }
        ImGui::PopID();
    }
}

void Editor::DrawPrefabLink(hyko::EntityId id) {
    const hyko::EntityId nearest = hyko::PrefabRoot(m_Scene, id);
    if (nearest == hyko::kNullEntity) {
        return;
    }
    if (!m_Playing) {
        hyko::CapturePrefabOverrides(m_Scene, AssetLookup());
    }
    const hyko::Entity* entity = m_Scene.Find(id);
    const hyko::Entity* root = m_Scene.Find(nearest);
    if (entity == nullptr || root == nullptr || root->prefab.asset.empty()) {
        return;
    }

    const auto overridesFor = [](const hyko::Entity& owner, hyko::EntityId localId) {
        std::vector<hyko::PrefabOverride> matches;
        for (const hyko::PrefabOverride& over : owner.prefab.overrides) {
            if (over.localId == localId) {
                matches.push_back(over);
            }
        }
        return matches;
    };

    ImGui::SeparatorText("Prefab");
    ImGui::TextWrapped("%s", root->prefab.asset.c_str());
    if (ImGui::Button("Apply to Prefab")) {
        hyko::ApplyPrefab(m_Scene, nearest, AssetLookup());
        return;
    }
    ImGui::SameLine();
    if (ImGui::Button("Revert")) {
        hyko::RevertPrefab(m_Scene, nearest, AssetLookup());
        return;
    }

    const hyko::EntityId localId = entity->prefab.localId;
    for (const hyko::PrefabOverride& over : overridesFor(*root, localId)) {
        ImGui::PushID(over.path.c_str());
        const std::string label = over.removed ? over.path + " removed" : over.path;
        ImGui::TextUnformatted(label.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Apply")) {
            hyko::ApplyPrefabOverride(m_Scene, nearest, over.localId, over.path, AssetLookup());
            ImGui::PopID();
            return;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Revert")) {
            hyko::RevertPrefabOverride(m_Scene, nearest, over.localId, over.path, AssetLookup());
            ImGui::PopID();
            return;
        }
        ImGui::PopID();
    }

    const hyko::EntityId outerId = hyko::OuterPrefabRoot(m_Scene, nearest);
    const hyko::Entity* outer = m_Scene.Find(outerId);
    if (outer == nullptr || outer->prefab.asset.empty()) {
        return;
    }
    ImGui::SeparatorText("Nested In");
    ImGui::TextWrapped("%s", outer->prefab.asset.c_str());
    if (ImGui::Button("Apply to Nested Prefab")) {
        hyko::ApplyPrefab(m_Scene, outerId, AssetLookup());
        return;
    }
    ImGui::SameLine();
    if (ImGui::Button("Revert Nested")) {
        hyko::RevertPrefab(m_Scene, outerId, AssetLookup());
        return;
    }
    if (entity->prefab.outerLocalId == hyko::kNullEntity) {
        return;
    }
    for (const hyko::PrefabOverride& over : overridesFor(*outer, entity->prefab.outerLocalId)) {
        ImGui::PushID(over.path.c_str());
        const std::string label = over.removed ? over.path + " removed" : over.path;
        ImGui::TextUnformatted(label.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Apply##outer")) {
            hyko::ApplyPrefabOverride(m_Scene, outerId, over.localId, over.path, AssetLookup());
            ImGui::PopID();
            return;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Revert##outer")) {
            hyko::RevertPrefabOverride(m_Scene, outerId, over.localId, over.path, AssetLookup());
            ImGui::PopID();
            return;
        }
        ImGui::PopID();
    }
}

void Editor::DrawProperties() {
    ImGui::Begin("Properties");
    if (m_Playing) {
        ImGui::BeginDisabled();
    }

    hyko::Entity* entity = m_Scene.Find(m_Selected);
    if (entity == nullptr) {
        std::error_code fileErr;
        if (!m_SelectedContent.empty() && std::filesystem::is_regular_file(m_SelectedContent, fileErr) && !fileErr) {
            static std::filesystem::path s_InspectedAsset;
            static hyko::AssetMeta s_EditedMeta;
            if (s_InspectedAsset != m_SelectedContent) {
                s_InspectedAsset = m_SelectedContent;
                s_EditedMeta = hyko::EnsureAssetMeta(m_SelectedContent);
            }
            ImGui::SeparatorText("Asset Import Settings");
            ImGui::Text("File: %s", m_SelectedContent.filename().generic_string().c_str());
            ImGui::TextDisabled("Type: %s", hyko::AssetTypeName(s_EditedMeta.type));
            ImGui::TextDisabled("GUID: %s", s_EditedMeta.guid.c_str());
            ImGui::Spacing();

            bool changed = false;
            if (s_EditedMeta.type == hyko::AssetType::Texture) {
                const char* filters[] = {"Linear", "Nearest"};
                int filterIdx = s_EditedMeta.texture.filter == hyko::TextureFilterMode::Nearest ? 1 : 0;
                if (ImGui::Combo("Filter##asset_tex_filter", &filterIdx, filters, 2)) {
                    s_EditedMeta.texture.filter = filterIdx == 1 ? hyko::TextureFilterMode::Nearest : hyko::TextureFilterMode::Linear;
                    changed = true;
                }
                const char* wraps[] = {"Clamp to Edge", "Repeat", "Mirrored Repeat"};
                int wrapIdx = s_EditedMeta.texture.wrap == hyko::TextureWrapMode::Repeat ? 1
                    : (s_EditedMeta.texture.wrap == hyko::TextureWrapMode::MirroredRepeat ? 2 : 0);
                if (ImGui::Combo("Wrap##asset_tex_wrap", &wrapIdx, wraps, 3)) {
                    s_EditedMeta.texture.wrap = wrapIdx == 1 ? hyko::TextureWrapMode::Repeat
                        : (wrapIdx == 2 ? hyko::TextureWrapMode::MirroredRepeat : hyko::TextureWrapMode::ClampToEdge);
                    changed = true;
                }
                if (ImGui::Checkbox("Generate Mipmaps##asset_tex_mip", &s_EditedMeta.texture.mipmaps)) {
                    changed = true;
                }
                if (ImGui::Checkbox("sRGB Color Space##asset_tex_srgb", &s_EditedMeta.texture.srgb)) {
                    changed = true;
                }
            } else if (s_EditedMeta.type == hyko::AssetType::Mesh) {
                if (ImGui::DragFloat("Scale##asset_mesh_scale", &s_EditedMeta.mesh.scale, 0.01f, 0.001f, 1000.0f, "%.3f")) {
                    changed = true;
                }
                const char* axes[] = {"Y-Up", "Z-Up"};
                int axisIdx = s_EditedMeta.mesh.upAxis == hyko::MeshUpAxis::Z ? 1 : 0;
                if (ImGui::Combo("Up Axis##asset_mesh_up", &axisIdx, axes, 2)) {
                    s_EditedMeta.mesh.upAxis = axisIdx == 1 ? hyko::MeshUpAxis::Z : hyko::MeshUpAxis::Y;
                    changed = true;
                }
            } else if (s_EditedMeta.type == hyko::AssetType::Audio) {
                if (ImGui::Checkbox("Streaming##asset_audio_stream", &s_EditedMeta.audio.streaming)) {
                    changed = true;
                }
                const char* comps[] = {"None", "Vorbis", "ADPCM"};
                int compIdx = s_EditedMeta.audio.compression == hyko::AudioCompressionHint::Vorbis ? 1
                    : (s_EditedMeta.audio.compression == hyko::AudioCompressionHint::Adpcm ? 2 : 0);
                if (ImGui::Combo("Compression##asset_audio_comp", &compIdx, comps, 3)) {
                    s_EditedMeta.audio.compression = compIdx == 1 ? hyko::AudioCompressionHint::Vorbis
                        : (compIdx == 2 ? hyko::AudioCompressionHint::Adpcm : hyko::AudioCompressionHint::None);
                    changed = true;
                }
            } else if (s_EditedMeta.type == hyko::AssetType::Sprite) {
                if (ImGui::DragFloat("Pixels Per Unit##asset_spr_ppu", &s_EditedMeta.sprite.pixelsPerUnit, 1.0f, 1.0f, 512.0f, "%.1f")) {
                    changed = true;
                }
                const char* filters[] = {"Linear", "Nearest"};
                int filterIdx = s_EditedMeta.sprite.filter == hyko::TextureFilterMode::Nearest ? 1 : 0;
                if (ImGui::Combo("Filter##asset_spr_filter", &filterIdx, filters, 2)) {
                    s_EditedMeta.sprite.filter = filterIdx == 1 ? hyko::TextureFilterMode::Nearest : hyko::TextureFilterMode::Linear;
                    changed = true;
                }
            }

            if (changed || ImGui::Button("Apply Import Settings")) {
                if (hyko::SaveAssetMeta(m_SelectedContent, s_EditedMeta)) {
                    m_Resources.ReloadAsset(m_SelectedContent);
                }
            }

            if (s_EditedMeta.type == hyko::AssetType::DataAsset) {
                static std::filesystem::path s_InspectedDataPath;
                static hyko::DataAssetDocument s_InspectedDataDoc;
                if (s_InspectedDataPath != m_SelectedContent) {
                    s_InspectedDataPath = m_SelectedContent;
                    s_InspectedDataDoc = {};
                    hyko::LoadDataAssetFile(m_SelectedContent, s_InspectedDataDoc);
                }
                if (!s_InspectedDataDoc.type.empty()) {
                    m_Scripts.MergeDataAssetFields(s_InspectedDataDoc.type, s_InspectedDataDoc.fields);
                    ImGui::Spacing();
                    ImGui::SeparatorText(("DataAsset: " + s_InspectedDataDoc.type).c_str());
                    bool dataChanged = false;
                    for (std::size_t idx = 0; idx < s_InspectedDataDoc.fields.size(); ++idx) {
                        ImGui::PushID(static_cast<int>(idx));
                        hyko::ScriptField& field = s_InspectedDataDoc.fields[idx];
                        if (EditScriptField(field, field.name.c_str(), field.enumNames.empty() ? nullptr : &field.enumNames)) {
                            dataChanged = true;
                        }
                        ImGui::PopID();
                    }
                    if (dataChanged) {
                        hyko::SaveDataAssetFile(m_SelectedContent, s_InspectedDataDoc);
                    }
                }
            }
        } else {
            ImGui::SeparatorText("Entity");
            ImGui::TextUnformatted("No entity selected");
        }
    } else {
        if (m_Selection.size() > 1) {
            ImGui::TextDisabled("%d entities selected", static_cast<int>(m_Selection.size()));
        }
        ImGui::SeparatorText("Entity");
        bool active = entity->active;
        if (ImGui::Checkbox("Active##entity_active", &active)) {
            m_Scene.SetActive(entity->id, active);
        }
        const ImGuiID nameId = ImGui::GetID("##name");
        const bool editingName = ImGui::GetActiveID() == nameId;
        if (m_NameEditId != entity->id ||
            (!editingName && std::strcmp(m_NameBuffer, entity->name.c_str()) != 0)) {
            m_NameEditId = entity->id;
            std::snprintf(m_NameBuffer, sizeof(m_NameBuffer), "%s", entity->name.c_str());
        }
        ImGui::TextUnformatted("Name");
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputText("##name", m_NameBuffer, sizeof(m_NameBuffer))) {
            if (m_NameBuffer[0] != '\0') {
                m_Scene.Rename(entity->id, m_NameBuffer);
            }
        }
        char tagBuffer[128]{};
        std::snprintf(tagBuffer, sizeof(tagBuffer), "%s", entity->tag.c_str());
        ImGui::TextUnformatted("Tag");
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputText("##tag", tagBuffer, sizeof(tagBuffer))) {
            m_Scene.SetTag(entity->id, tagBuffer);
        }
        bool persistent = entity->persistent;
        if (ImGui::Checkbox("Persistent (DontDestroyOnLoad)", &persistent)) {
            m_Scene.SetPersistent(entity->id, persistent);
        }

        DrawPrefabLink(entity->id);
        entity = m_Scene.Find(m_Selected);
        if (entity == nullptr) {
            if (m_Playing) {
                ImGui::EndDisabled();
            }
            ImGui::End();
            return;
        }

        if (!m_Playing && !entity->transform) {
            m_Scene.AddComponent(entity->id, hyko::ComponentType::Transform);
        }
        DrawInspectorTransform(entity);
        DrawInspectorSprite(entity);
        DrawInspectorRender(entity);
        DrawInspectorAudio(entity);
        DrawInspectorPhysics(entity);
        DrawInspectorUi(entity);
    }

    if (m_Playing) {
        ImGui::EndDisabled();
    }
    if (entity != nullptr) {
        DrawScripts(*entity);
        ImGui::Dummy(ImVec2(0.0f, 8.0f));
        if (m_Playing) {
            ImGui::BeginDisabled();
        }
        if (ImGui::Button("Add Component", ImVec2(-FLT_MIN, 0.0f))) {
            m_ComponentQuery[0] = '\0';
            m_FocusComponentSearch = true;
            ImGui::OpenPopup("AddComponent");
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("Search for a component, or drop a script file here.");
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(240.0f, 0.0f), ImVec2(360.0f, 320.0f));
        if (ImGui::BeginPopup("AddComponent")) {
            if (m_FocusComponentSearch) {
                ImGui::SetKeyboardFocusHere();
                m_FocusComponentSearch = false;
            }
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputTextWithHint("##component-search", "Search components", m_ComponentQuery, sizeof(m_ComponentQuery));
            const std::string query = LowerCopy(m_ComponentQuery);
            const auto matches = [&](const std::string& name) {
                return query.empty() || LowerCopy(name).find(query) != std::string::npos;
            };
            const bool is3D = m_ViewportMode == ViewportMode::View3D;
            bool builtinListed = false;
            if (is3D && !entity->mesh && matches("Mesh")) {
                builtinListed = true;
                if (ImGui::MenuItem("Mesh")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Mesh);
                }
            }
            if (is3D && !entity->material && matches("Material")) {
                builtinListed = true;
                if (ImGui::MenuItem("Material")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Material);
                }
            }
            if (!entity->audioSource && matches("Audio Source")) {
                builtinListed = true;
                if (ImGui::MenuItem("Audio Source")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::AudioSource);
                }
            }
            if (!is3D && !entity->sprite && matches("Sprite")) {
                builtinListed = true;
                if (ImGui::MenuItem("Sprite")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Sprite);
                }
            }
            if (!is3D && !entity->camera2D && matches("Camera 2D Controller")) {
                builtinListed = true;
                if (ImGui::MenuItem("Camera 2D Controller")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Camera2DController);
                }
            }
            if (is3D && !entity->camera3D && matches("Camera 3D Controller")) {
                builtinListed = true;
                if (ImGui::MenuItem("Camera 3D Controller")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Camera3DController);
                }
            }
            if (!is3D && !entity->light2D && matches("Light 2D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Light 2D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Light2D);
                }
            }
            if (is3D && !entity->light3D && matches("Light 3D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Light 3D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Light3D);
                }
            }
            if (is3D && !entity->skybox && matches("Skybox")) {
                builtinListed = true;
                if (ImGui::MenuItem("Skybox")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Skybox);
                }
            }
            if (!is3D && !entity->shadowCaster2D && matches("Shadow Caster 2D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Shadow Caster 2D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::ShadowCaster2D);
                }
            }
            if (!is3D && !entity->collider && matches("Box Collider")) {
                builtinListed = true;
                if (ImGui::MenuItem("Box Collider")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::BoxCollider);
                }
            }
            if (!is3D && !entity->circleCollider && matches("Circle Collider 2D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Circle Collider 2D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::CircleCollider2D);
                }
            }
            if (!is3D && !entity->capsuleCollider && matches("Capsule Collider 2D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Capsule Collider 2D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::CapsuleCollider2D);
                }
            }
            if (!is3D && !entity->polygonCollider && matches("Polygon Collider 2D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Polygon Collider 2D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::PolygonCollider2D);
                }
            }
            if (!is3D && !entity->joint2D && matches("Joint 2D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Joint 2D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Joint2D);
                }
            }
            if (!is3D && !entity->rigidbody && matches("Rigidbody")) {
                builtinListed = true;
                if (ImGui::MenuItem("Rigidbody")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Rigidbody);
                }
            }
            if (is3D && !entity->boxCollider3D && matches("Box Collider 3D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Box Collider 3D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::BoxCollider3D);
                }
            }
            if (is3D && !entity->sphereCollider3D && matches("Sphere Collider 3D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Sphere Collider 3D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::SphereCollider3D);
                }
            }
            if (is3D && !entity->capsuleCollider3D && matches("Capsule Collider 3D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Capsule Collider 3D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::CapsuleCollider3D);
                }
            }
            if (is3D && !entity->convexHullCollider3D && matches("Convex Hull Collider 3D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Convex Hull Collider 3D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::ConvexHullCollider3D);
                }
            }
            if (is3D && !entity->meshCollider3D && matches("Mesh Collider 3D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Mesh Collider 3D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::MeshCollider3D);
                }
            }
            if (is3D && !entity->rigidbody3D && matches("Rigidbody 3D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Rigidbody 3D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Rigidbody3D);
                }
            }
            if (is3D && !entity->joint3D && matches("Joint 3D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Joint 3D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Joint3D);
                }
            }
            if (is3D && !entity->character3D && matches("Character Controller 3D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Character Controller 3D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::CharacterController3D);
                }
            }
            if (!is3D && !entity->navAgent2D && matches("Nav Agent 2D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Nav Agent 2D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::NavAgent2D);
                }
            }
            if (is3D && !entity->navAgent3D && matches("Nav Agent 3D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Nav Agent 3D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::NavAgent3D);
                }
            }
            if (is3D && !entity->offMeshLink3D && matches("Off Mesh Link 3D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Off Mesh Link 3D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::OffMeshLink3D);
                }
            }
            if (is3D && !entity->twoBoneIk && matches("Two Bone IK")) {
                builtinListed = true;
                if (ImGui::MenuItem("Two Bone IK")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::TwoBoneIk);
                }
            }
            if (is3D && !entity->lookAtIk && matches("Look At IK")) {
                builtinListed = true;
                if (ImGui::MenuItem("Look At IK")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::LookAtIk);
                }
            }
            if (!entity->animator && matches("Animator")) {
                builtinListed = true;
                if (ImGui::MenuItem("Animator")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Animator);
                }
            }
            if (!entity->ui && matches("UI")) {
                builtinListed = true;
                if (ImGui::MenuItem("UI")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Ui);
                }
            }
            if (!entity->text && matches("Text")) {
                builtinListed = true;
                if (ImGui::MenuItem("Text")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Text);
                }
            }
            if (!entity->particles && matches("Particles")) {
                builtinListed = true;
                if (ImGui::MenuItem("Particles")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::ParticleEmitter);
                }
            }
            const std::vector<std::string>& behaviors = m_Scripts.BehaviorNames();
            int available = 0;
            for (const std::string& name : behaviors) {
                bool present = false;
                for (const hyko::ScriptComponent& script : entity->scripts) {
                    if (script.behavior == name) {
                        present = true;
                        break;
                    }
                }
                if (!present) {
                    ++available;
                }
            }
            const bool browseAll = query.empty() && available <= 8;
            int shown = 0;
            int hidden = 0;
            if (!behaviors.empty() && (browseAll || !query.empty())) {
                ImGui::Separator();
            }
            for (const std::string& name : behaviors) {
                bool present = false;
                for (const hyko::ScriptComponent& script : entity->scripts) {
                    if (script.behavior == name) {
                        present = true;
                        break;
                    }
                }
                if (present || !matches(name + " (Script)")) {
                    continue;
                }
                if (!browseAll && query.empty()) {
                    continue;
                }
                if (shown >= 12) {
                    ++hidden;
                    continue;
                }
                ++shown;
                const std::string label = name + " (Script)";
                if (ImGui::MenuItem(label.c_str())) {
                    AddBehavior(entity->id, name);
                }
            }
            if (behaviors.empty()) {
                ImGui::Separator();
                ImGui::TextDisabled(m_ScriptBuild.Running() ? "Compiling scripts..." : "No behaviors compiled");
            } else if (query.empty() && available > 8) {
                ImGui::Separator();
                ImGui::TextDisabled("Type to search %d scripts", available);
            } else if (hidden > 0) {
                ImGui::TextDisabled("%d more. Keep typing.", hidden);
            } else if (!query.empty() && shown == 0 && !builtinListed) {
                ImGui::TextDisabled("No matches");
            }
            ImGui::EndPopup();
        }
        if (m_Playing) {
            ImGui::EndDisabled();
        }
        if (!m_Playing) {
            const ImRect dropRect = ImGui::GetCurrentWindow()->InnerRect;
            if (ImGui::BeginDragDropTargetCustom(dropRect, ImGui::GetID("property-script-drop"))) {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kScriptPayload)) {
                    const char* text = static_cast<const char*>(payload->Data);
                    if (text != nullptr) {
                        const std::string behavior = BehaviorForSource(std::filesystem::path(text));
                        if (behavior.empty()) {
                            hyko::Warn("{} is not a loaded behavior", std::filesystem::path(text).filename().string());
                        } else {
                            AddBehavior(entity->id, behavior);
                        }
                    }
                }
                ImGui::EndDragDropTarget();
            }
        }
    }
    ImGui::End();
}

void Editor::DrawScripts(hyko::Entity& entity) {
    for (std::size_t index = 0; index < entity.scripts.size();) {
        hyko::ScriptComponent& script = entity.scripts[index];
        ImGui::PushID(static_cast<int>(index));
        m_Scripts.MergeFields(script);
        const std::string header = script.behavior + " (Script)###" + script.behavior;
        const SectionMenu menu = DrawSectionHeader(header.c_str(), true);
        if (menu.remove) {
            if (m_Playing) {
                m_Scripts.RemoveInstance(entity.id, script.behavior);
            }
            const std::string behavior = script.behavior;
            ImGui::PopID();
            m_Scene.RemoveScript(entity.id, behavior);
            continue;
        }
        if (menu.reset) {
            m_Scripts.FillDefaults(script);
            if (m_Playing) {
                m_Scripts.PushFields(entity.id);
            }
        }
        if (menu.open) {
            if (!m_Scripts.HasBehavior(script.behavior)) {
                ImGui::TextColored(
                    ImVec4(0.95f, 0.75f, 0.25f, 1.0f),
                    "Behavior '%s' is not loaded. Build scripts.",
                    script.behavior.c_str());
            }
            bool changed = false;
            for (hyko::ScriptField& field : script.fields) {
                ImGui::PushID(field.name.c_str());
                changed = EditScriptField(field, field.name.c_str(), nullptr) || changed;
                ImGui::PopID();
            }
            if (changed && m_Playing) {
                m_Scripts.PushFields(entity.id);
            }
        }
        ImGui::PopID();
        ++index;
    }
}

std::string Editor::BehaviorForSource(const std::filesystem::path& path) const {
    if (LowerExtension(path) != ".cpp") {
        return {};
    }
    const std::string stem = LowerCopy(path.stem().string());
    if (stem.empty()) {
        return {};
    }
    for (const std::string& name : m_Scripts.BehaviorNames()) {
        if (LowerCopy(name) == stem) {
            return name;
        }
    }
    return {};
}

bool Editor::AddBehavior(hyko::EntityId id, const std::string& name) {
    if (m_Playing || name.empty() || !m_Scripts.HasBehavior(name)) {
        return false;
    }
    hyko::ScriptComponent component;
    component.behavior = name;
    m_Scripts.FillDefaults(component);
    return m_Scene.AddScript(id, std::move(component));
}

void Editor::DrawDebugWindow() {
    if (!m_ShowDebug) {
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + 220.0f, viewport->Pos.y + 140.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(320.0f, 260.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Debug###HykoDebug", &m_ShowDebug, ImGuiWindowFlags_NoDocking)) {
        ImGui::End();
        return;
    }

    ImGui::SeparatorText("Rendering");
    if (ImGui::Checkbox("VSync", &m_VSync)) {
        m_Window.SetVSync(m_VSync);
    }
    bool wireframe = m_ViewMode == hyko::ViewMode::Wireframe;
    if (ImGui::Checkbox("Wireframe", &wireframe)) {
        m_ViewMode = wireframe ? hyko::ViewMode::Wireframe : hyko::ViewMode::Lit;
    }
    if (ImGui::Button("Reload Shader", ImVec2(-FLT_MIN, 0.0f))) {
        if (m_Renderer.ReloadShader()) {
            hyko::Info("Shader reloaded");
        }
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Recompile the built-in quad shader; a failed compile keeps the previous one.");
    }

    ImGui::SeparatorText("Overlays");
    ImGui::Checkbox("Colliders", &m_ShowColliders);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Draw 2D/3D collider & trigger wireframes, contact points, and raycasts.");
    }
    ImGui::Checkbox("NavMesh", &m_ShowNavMesh);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Draw baked 3D NavMesh polygon edges.");
    }
    ImGui::Checkbox("Gizmo Icons", &m_ShowGizmoIcons);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Draw selectable billboard icons for Lights, AudioSources, and Cameras.");
    }
    ImGui::Checkbox("Audio Volumes", &m_ShowAudioVolumes);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Draw min/max rolloff spheres/circles for spatial AudioSource components.");
    }
    ImGui::Checkbox("3D Bone Skeletons", &m_ShowSkeletons);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Draw bone hierarchy and joint markers for skinned 3D meshes.");
    }
    if (m_ViewportMode == ViewportMode::View2D) {
        ImGui::Checkbox("Animator states", &m_ShowAnimatorStates);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("While playing, draw each animator state above its entity.");
        }
    }
    ImGui::Checkbox("UI overlay", &m_ShowUiInViewport);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Preview scene UI in the editor viewport (anchored to the game camera).");
    }

    ImGui::SeparatorText("Navigation 3D");
    hyko::NavMeshBakeSettings bake = m_Scene.NavMeshBake();
    DragInputFloat("nav-radius", "Agent radius", &bake.agentRadius, 0.01f, 0.05f, 5.0f, "%.2f");
    DragInputFloat("nav-height", "Agent height", &bake.agentHeight, 0.01f, 0.1f, 10.0f, "%.2f");
    DragInputFloat("nav-slope", "Max slope", &bake.maxSlopeDegrees, 0.2f, 1.0f, 90.0f, "%.1f");
    DragInputFloat("nav-step", "Step height", &bake.stepHeight, 0.01f, 0.0f, 2.0f, "%.2f");
    DragInputFloat("nav-cell", "Cell size", &bake.cellSize, 0.01f, 0.05f, 2.0f, "%.2f");
    DragInputFloat("nav-cellh", "Cell height", &bake.cellHeight, 0.01f, 0.05f, 2.0f, "%.2f");
    if (bake != m_Scene.NavMeshBake()) {
        m_Scene.SetNavMeshBake(bake);
    }
    if (ImGui::Button("Bake NavMesh", ImVec2(-FLT_MIN, 0.0f))) {
        std::filesystem::path scenePath = m_ScenePath;
        if (scenePath.empty()) {
            scenePath = std::filesystem::temp_directory_path() / "hyko_nav.hyko";
        }
        if (hyko::BakeNavMeshToSidecar(m_Scene, scenePath, m_Scripts.Navigation())) {
            hyko::Info("NavMesh baked to {}", m_Scene.NavMeshBake().assetPath);
        } else {
            hyko::Warn("NavMesh bake failed");
        }
    }
    if (!bake.assetPath.empty()) {
        ImGui::TextWrapped("Asset: %s", bake.assetPath.c_str());
    }

    ImGui::End();
}

void Editor::DrawViewportSettings() {
    if (!m_ShowViewportSettings) {
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + 180.0f, viewport->Pos.y + 120.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(360.0f, 600.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Viewport Settings###HykoViewportSettings", &m_ShowViewportSettings, ImGuiWindowFlags_NoDocking)) {
        ImGui::End();
        return;
    }

    ImGui::SeparatorText("Viewport");
    ImGui::TextUnformatted("Background");
    if (m_Playing) {
        ImGui::BeginDisabled();
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::ColorEdit4("##clear", m_ClearColor, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoLabel);
    if (m_Playing) {
        ImGui::EndDisabled();
    }
    ImGui::TextUnformatted("Grid color");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::ColorEdit4("##grid-color", m_GridColor, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoLabel);
    ImGui::TextUnformatted("Grid step");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::DragFloat("##grid-step", &m_GridStep, 0.01f, 0.01f, 100.0f, "%.2f");
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Hold Ctrl while dragging a gizmo to snap movement and scale to this step.");
    }
    ImGui::TextUnformatted("Rotation snap");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::DragFloat("##rotation-snap", &m_RotationSnapDegrees, 0.1f, 1.0f, 180.0f, "%.1f deg");
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Hold Ctrl while rotating to snap by this angle.");
    }
    ImGui::Spacing();
    ImGui::Text("UI Font: %s", m_FontPath.empty() ? "(none)" : m_FontPath.filename().string().c_str());
    if (ImGui::Button("Browse Font...")) {
        BrowseUiFont();
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset Font")) {
        LoadUiFont(hyko::AssetPath("fonts/Roboto-Regular.ttf"));
    }

    if (m_ViewportMode == ViewportMode::View2D) {
        ImGui::SeparatorText("2D Lighting");
        hyko::Lighting2DSettings lighting = m_Scene.Lighting2D();
        bool lightingChanged = false;
        lightingChanged |= ImGui::Checkbox("Enable 2D Lighting", &lighting.enabled);
        lightingChanged |= ImGui::ColorEdit3("Ambient Color", &lighting.ambientColor.x);
        lightingChanged |= ImGui::DragFloat("Ambient Intensity", &lighting.ambientIntensity, 0.02f, 0.0f, 5.0f);
        lightingChanged |= ImGui::Checkbox("Enable 2D Shadows", &lighting.enableShadows);
        if (lightingChanged) {
            m_Scene.SetLighting2D(lighting);
        }
    }

    ImGui::SeparatorText("Post Processing");
    hyko::PostProcessSettings post = m_Scene.PostProcess();
    bool postChanged = false;
    postChanged |= ImGui::Checkbox("Bloom", &post.bloom);
    postChanged |= ImGui::DragFloat("Bloom Threshold", &post.bloomThreshold, 0.01f, 0.0f, 8.0f);
    postChanged |= ImGui::DragFloat("Bloom Knee", &post.bloomKnee, 0.01f, 0.0f, 1.0f);
    postChanged |= ImGui::DragFloat("Bloom Intensity", &post.bloomIntensity, 0.01f, 0.0f, 8.0f);
    postChanged |= ImGui::DragFloat("Bloom Radius", &post.bloomRadius, 0.01f, 0.0f, 8.0f);
    postChanged |= ImGui::Checkbox("ACES Tone Mapping", &post.aces);
    postChanged |= ImGui::DragFloat("Exposure", &post.exposure, 0.01f, 0.0f, 8.0f);
    postChanged |= ImGui::DragFloat("Contrast", &post.contrast, 0.01f, 0.0f, 4.0f);
    postChanged |= ImGui::DragFloat("Saturation", &post.saturation, 0.01f, 0.0f, 4.0f);
    postChanged |= ImGui::DragFloat("Vignette", &post.vignetteIntensity, 0.01f, 0.0f, 1.0f);
    postChanged |= ImGui::DragFloat("Vignette Smoothness", &post.vignetteSmoothness, 0.01f, 0.0f, 1.0f);
    postChanged |= ImGui::Checkbox("FXAA", &post.fxaa);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Skipped while pixel-art upscale is above 1.");
    }
    postChanged |= ImGui::SliderInt("Pixel Scale", &post.pixelScale, 1, 8);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("1 is full resolution. Higher values render smaller and nearest-upscale with black bars.");
    }
    ImGui::TextUnformatted("Color LUT");
    if (EditText("##post-lut", post.lutPath, 512)) {
        post.lut = post.lutPath.empty() ? hyko::TextureHandle{} : m_Resources.LoadTexture(ResolveAsset(post.lutPath));
        postChanged = true;
    }
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
            const char* text = static_cast<const char*>(payload->Data);
            if (text != nullptr) {
                post.lutPath = MakeAssetId(std::filesystem::path(text));
                post.lut = post.lutPath.empty() ? hyko::TextureHandle{} : m_Resources.LoadTexture(ResolveAsset(post.lutPath));
                postChanged = true;
            }
        }
        ImGui::EndDragDropTarget();
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Horizontal strip LUT. Height is N and width is N*N, usually 16.");
    }
    postChanged |= ImGui::ColorEdit3("Transition Color", &post.transitionColor.x);
    postChanged |= ImGui::DragFloat2("Wipe Direction", &post.wipeDirection.x, 0.01f, -1.0f, 1.0f);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("(1, 0) covers left to right. (0, 1) covers from the bottom.");
    }
    postChanged |= ImGui::DragFloat("Wipe Softness", &post.wipeSoftness, 0.01f, 0.0f, 1.0f);
    if (postChanged) {
        m_Scene.SetPostProcess(post);
    }

    if (m_Playing) {
        ImGui::BeginDisabled();
    }
    const char* transitionNames[] = {"None", "Fade", "Wipe"};
    int transitionKind = static_cast<int>(m_Scene.ScreenTransition().kind);
    if (transitionKind < 0 || transitionKind > 2) {
        transitionKind = 0;
    }
    bool previewChanged = ImGui::Combo("Transition", &transitionKind, transitionNames, IM_ARRAYSIZE(transitionNames));
    float cover = m_Scene.ScreenTransition().progress;
    previewChanged |= ImGui::SliderFloat("Cover", &cover, 0.0f, 1.0f);
    if (m_Playing) {
        ImGui::EndDisabled();
    } else if (previewChanged || postChanged) {
        m_Scene.SetScreenTransitionPreview(static_cast<hyko::ScreenTransitionKind>(transitionKind), cover);
    }
    ImGui::End();
}

void Editor::DrawLayers() {
    if (!m_ShowLayers) {
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + 160.0f, viewport->Pos.y + 120.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(360.0f, 340.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Layers###HykoLayers", &m_ShowLayers, ImGuiWindowFlags_NoDocking)) {
        ImGui::End();
        return;
    }
    if (m_Playing) {
        ImGui::BeginDisabled();
    }
    const std::vector<hyko::SortingLayer> layers = m_Scene.Layers();
    for (int index = 0; index < static_cast<int>(layers.size()); ++index) {
        ImGui::PushID(index);
        const hyko::SortingLayer& layer = layers[static_cast<std::size_t>(index)];
        bool visible = std::find(m_HiddenLayers.begin(), m_HiddenLayers.end(), layer.name) == m_HiddenLayers.end();
        if (ImGui::Checkbox("##visible", &visible)) {
            if (visible) {
                m_HiddenLayers.erase(
                    std::remove(m_HiddenLayers.begin(), m_HiddenLayers.end(), layer.name),
                    m_HiddenLayers.end());
            } else {
                m_HiddenLayers.push_back(layer.name);
            }
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Show this layer in the viewport");
        }
        ImGui::SameLine();
        bool ySort = layer.ySort;
        if (ImGui::Checkbox("Y", &ySort)) {
            m_Scene.SetLayerYSort(layer.name, ySort);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Sort by Y. Sprites that share an order draw lower-on-screen in front.");
        }
        ImGui::SameLine();
        if (ImGui::ArrowButton("up", ImGuiDir_Up) && index > 0) {
            m_Scene.MoveLayer(index, index - 1);
            ImGui::PopID();
            break;
        }
        ImGui::SameLine();
        if (ImGui::ArrowButton("down", ImGuiDir_Down) && index + 1 < static_cast<int>(layers.size())) {
            m_Scene.MoveLayer(index, index + 1);
            ImGui::PopID();
            break;
        }
        ImGui::SameLine();

        char buffer[64];
        if (m_LayerEdit == index) {
            std::snprintf(buffer, sizeof(buffer), "%s", m_LayerEditText);
        } else {
            std::snprintf(buffer, sizeof(buffer), "%s", layer.name.c_str());
        }
        ImGui::SetNextItemWidth(std::max(40.0f, ImGui::GetContentRegionAvail().x - 58.0f));
        if (ImGui::InputText("##layer", buffer, sizeof(buffer))) {
            m_LayerEdit = index;
            std::snprintf(m_LayerEditText, sizeof(m_LayerEditText), "%s", buffer);
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            const std::string previous = layer.name;
            if (m_Scene.RenameLayer(previous, buffer)) {
                for (std::string& hidden : m_HiddenLayers) {
                    if (hidden == previous) {
                        hidden = buffer;
                    }
                }
            }
            m_LayerEdit = -1;
        }
        std::size_t usageCount = 0;
        for (const hyko::Entity& ent : m_Scene.Entities()) {
            if (ent.sprite && ent.sprite->sortingLayer == layer.name) {
                ++usageCount;
            }
            if (ent.shape && ent.shape->sortingLayer == layer.name) {
                ++usageCount;
            }
            if (ent.particles && ent.particles->sortingLayer == layer.name) {
                ++usageCount;
            }
            if (ent.tilemap && ent.tilemap->sortingLayer == layer.name) {
                ++usageCount;
            }
            if (ent.text && ent.text->sortingLayer == layer.name) {
                ++usageCount;
            }
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%zu", usageCount);
        ImGui::SameLine();
        const bool canDelete = layer.name != "Default" && layers.size() > 1 && !m_Scene.LayerInUse(layer.name);
        if (!canDelete) {
            ImGui::BeginDisabled();
        }
        if (ImGui::Button("X")) {
            m_Scene.RemoveLayer(layer.name);
            m_HiddenLayers.erase(
                std::remove(m_HiddenLayers.begin(), m_HiddenLayers.end(), layer.name),
                m_HiddenLayers.end());
            if (!canDelete) {
                ImGui::EndDisabled();
            }
            ImGui::PopID();
            break;
        }
        if (!canDelete) {
            ImGui::EndDisabled();
        }
        ImGui::PopID();
    }

    ImGui::Separator();
    ImGui::SetNextItemWidth(std::max(40.0f, ImGui::GetContentRegionAvail().x - 48.0f));
    ImGui::InputTextWithHint("##new-layer", "New layer", m_NewLayer, sizeof(m_NewLayer));
    ImGui::SameLine();
    if (ImGui::Button("Add") && m_NewLayer[0] != '\0') {
        if (m_Scene.AddLayer(m_NewLayer)) {
            m_NewLayer[0] = '\0';
        }
    }
    if (m_Playing) {
        ImGui::EndDisabled();
    }
    ImGui::End();
}

void Editor::DrawSorting(std::string& layer, int& order) {
    const std::vector<hyko::SortingLayer> layers = m_Scene.Layers();
    std::string preview = layer.empty() ? std::string("Default") : layer;
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##sorting-layer", preview.c_str())) {
        for (const hyko::SortingLayer& entry : layers) {
            if (ImGui::Selectable(entry.name.c_str(), entry.name == layer)) {
                layer = entry.name;
            }
        }
        ImGui::EndCombo();
    }
    DragInputInt("order", "Order", &order, 0.2f, -1000, 1000);
}

void Editor::DrawFramePalette(hyko::SpriteHandle handle, int& selected) {
    const hyko::SpriteAsset* asset = m_Resources.Get(handle);
    if (asset == nullptr || asset->GetTexture() == nullptr || asset->FrameCount() <= 0) {
        return;
    }
    selected = std::clamp(selected, 0, asset->FrameCount() - 1);
    if (m_StampFrame < 0 || m_StampFrame >= asset->FrameCount() || m_StampColumns < 1 || m_StampRows < 1) {
        m_StampFrame = selected;
        m_StampColumns = 1;
        m_StampRows = 1;
    }
    const int sheetColumns = std::max(1, asset->Columns());
    const int sheetRows = std::max(1, asset->Rows());
    const ImTextureID texture = static_cast<ImTextureID>(asset->GetTexture()->Id());
    const float thumb = 36.0f;
    const float gap = 4.0f;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 size(sheetColumns * (thumb + gap), sheetRows * (thumb + gap));
    ImGui::InvisibleButton("tile-palette", size);
    const bool active = ImGui::IsItemActive();
    const bool started = ImGui::IsItemActivated();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const auto frameAt = [&](const ImVec2& point, int& column, int& row) {
        column = static_cast<int>((point.x - origin.x) / (thumb + gap));
        row = static_cast<int>((point.y - origin.y) / (thumb + gap));
        column = std::clamp(column, 0, sheetColumns - 1);
        row = std::clamp(row, 0, sheetRows - 1);
        const int frame = row * sheetColumns + column;
        if (frame >= asset->FrameCount()) {
            column = (asset->FrameCount() - 1) % sheetColumns;
            row = (asset->FrameCount() - 1) / sheetColumns;
        }
    };
    if (started) {
        int column = 0;
        int row = 0;
        frameAt(mouse, column, row);
        m_PaletteDragging = true;
        m_PaletteAnchorFrame = row * sheetColumns + column;
    }
    int anchorColumn = m_PaletteAnchorFrame % sheetColumns;
    int anchorRow = m_PaletteAnchorFrame / sheetColumns;
    int hoverColumn = anchorColumn;
    int hoverRow = anchorRow;
    if (m_PaletteDragging && active) {
        frameAt(mouse, hoverColumn, hoverRow);
    }
    if (m_PaletteDragging && !active) {
        m_PaletteDragging = false;
    }
    if (started || (m_PaletteDragging && active)) {
        const int minColumn = std::min(anchorColumn, hoverColumn);
        const int maxColumn = std::max(anchorColumn, hoverColumn);
        const int minRow = std::min(anchorRow, hoverRow);
        const int maxRow = std::max(anchorRow, hoverRow);
        m_StampColumns = maxColumn - minColumn + 1;
        m_StampRows = maxRow - minRow + 1;
        m_StampFrame = minRow * sheetColumns + minColumn;
        selected = m_StampFrame;
        hyko::Entity* entity = m_Scene.Find(m_Selected);
        if (entity != nullptr && entity->tilemap && entity->tilemap->autoTile && !entity->tilemap->rules.empty() &&
            m_StampColumns == 1 && m_StampRows == 1) {
            hyko::AutoTileRule& rule = entity->tilemap->rules[static_cast<std::size_t>(
                std::clamp(m_ActiveRule, 0, static_cast<int>(entity->tilemap->rules.size()) - 1))];
            const int mask = std::clamp(m_RuleMask, 0, 15);
            rule.frames[static_cast<std::size_t>(mask)] = selected;
        }
    }
    ImDrawList* draw = ImGui::GetWindowDrawList();
    for (int index = 0; index < asset->FrameCount(); ++index) {
        const int column = index % sheetColumns;
        const int row = index / sheetColumns;
        const ImVec2 min(origin.x + column * (thumb + gap), origin.y + row * (thumb + gap));
        const ImVec2 max(min.x + thumb, min.y + thumb);
        const hyko::TextureRegion frame = asset->Frame(index);
        draw->AddImage(texture, min, max, ImVec2(frame.uvMin.x, frame.uvMax.y), ImVec2(frame.uvMax.x, frame.uvMin.y));
    }
    const int minColumn = m_StampFrame % sheetColumns;
    const int minRow = m_StampFrame / sheetColumns;
    const ImVec2 boxMin(origin.x + minColumn * (thumb + gap), origin.y + minRow * (thumb + gap));
    const ImVec2 boxMax(
        origin.x + (minColumn + m_StampColumns) * (thumb + gap) - gap,
        origin.y + (minRow + m_StampRows) * (thumb + gap) - gap);
    draw->AddRect(boxMin, boxMax, IM_COL32(80, 220, 255, 255), 0.0f, 0, 2.0f);
}

void Editor::AssignSprite(hyko::SpriteComponent& sprite, hyko::SpriteHandle asset) {
    const hyko::SpriteAsset* loaded = m_Resources.Get(asset);
    if (loaded == nullptr) {
        return;
    }
    sprite.spritePath = MakeAssetId(loaded->Path());
    sprite.asset = asset;
    if (!loaded->Metadata().defaultClip.empty() && loaded->FindClip(loaded->Metadata().defaultClip) != nullptr) {
        sprite.animation = loaded->Metadata().defaultClip;
    } else {
        sprite.animation.clear();
    }
    sprite.frame = 0;
    sprite.accumulator = 0.0f;
    sprite.framesPerSecond = 0.0f;
    sprite.subTexture = {};
}

void Editor::AssignTileSprite(hyko::TilemapComponent& tilemap, hyko::SpriteHandle asset) {
    const hyko::SpriteAsset* loaded = m_Resources.Get(asset);
    if (loaded == nullptr) {
        return;
    }
    tilemap.spritePath = MakeAssetId(loaded->Path());
    tilemap.asset = asset;
    m_BrushFrame = 0;
}
