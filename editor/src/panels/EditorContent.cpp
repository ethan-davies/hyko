#include "Editor.h"

#include "EditorUtil.h"
#include "hyko/DataAsset.h"
#include "tools/NativeFileDialog.h"

#include "hyko/Log.h"
#include "hyko/MapImport.h"
#include "hyko/Sound.h"
#include "hyko/SpriteAsset.h"
#include "hyko/Texture.h"

#include <nlohmann/json.hpp>

#include <imgui.h>

#include <fstream>

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

void DrawFileIcon(ImDrawList* draw, const ImVec2& boxMin, const ImVec2& boxMax, const std::filesystem::path& path) {
    const std::string extension = LowerExtension(path);
    ImVec4 accent(0.55f, 0.62f, 0.72f, 1.0f);
    if (extension == ".cpp" || extension == ".h" || extension == ".hpp" || extension == ".cxx" || extension == ".cc" || extension == ".c") {
        accent = ImVec4(0.35f, 0.62f, 0.95f, 1.0f);
    } else if (extension == ".json" || extension == ".hyko") {
        accent = ImVec4(0.95f, 0.78f, 0.28f, 1.0f);
    } else if (extension == ".prefab") {
        accent = ImVec4(0.45f, 0.78f, 0.48f, 1.0f);
    } else if (IsSoundPath(path)) {
        accent = ImVec4(0.72f, 0.48f, 0.92f, 1.0f);
    } else if (extension == ".sprite") {
        accent = ImVec4(0.90f, 0.45f, 0.40f, 1.0f);
    } else if (extension == ".gltf" || extension == ".glb") {
        accent = ImVec4(0.35f, 0.78f, 0.82f, 1.0f);
    }

    const ImU32 page = ImGui::GetColorU32(ImVec4(0.23f, 0.25f, 0.29f, 1.0f));
    const ImU32 fold = ImGui::GetColorU32(accent);
    const ImVec2 min(boxMin.x + 16.0f, boxMin.y + 8.0f);
    const ImVec2 max(boxMax.x - 16.0f, boxMax.y - 8.0f);
    const float foldSize = 12.0f;
    draw->AddRectFilled(min, max, page, 3.0f);
    draw->AddTriangleFilled(
        ImVec2(max.x - foldSize, min.y),
        ImVec2(max.x, min.y),
        ImVec2(max.x, min.y + foldSize),
        ImGui::GetColorU32(ImVec4(0.16f, 0.17f, 0.20f, 1.0f)));
    draw->AddTriangleFilled(
        ImVec2(max.x - foldSize, min.y),
        ImVec2(max.x, min.y + foldSize),
        ImVec2(max.x - foldSize, min.y + foldSize),
        fold);
    const ImU32 line = ImGui::GetColorU32(ImVec4(0.75f, 0.78f, 0.82f, 0.55f));
    for (int row = 0; row < 3; ++row) {
        const float y = min.y + 18.0f + static_cast<float>(row) * 7.0f;
        if (y > max.y - 16.0f) {
            break;
        }
        draw->AddLine(ImVec2(min.x + 6.0f, y), ImVec2(max.x - 8.0f, y), line, 1.0f);
    }
    draw->AddRectFilled(ImVec2(min.x, max.y - 14.0f), max, fold, 3.0f, ImDrawFlags_RoundCornersBottom);
    std::string badge = extension.size() > 1 ? extension.substr(1) : std::string("file");
    for (char& character : badge) {
        character = static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
    }
    if (badge.size() > 4) {
        badge.resize(4);
    }
    const ImVec2 text = ImGui::CalcTextSize(badge.c_str());
    draw->AddText(
        ImVec2((min.x + max.x - text.x) * 0.5f, max.y - 14.0f + (14.0f - text.y) * 0.5f),
        IM_COL32(24, 24, 24, 255),
        badge.c_str());
}

void Editor::CreateContentSprite(const std::filesystem::path& directory) {
    std::filesystem::path path = directory / "sprite.png";
    std::error_code error;
    for (int index = 2; std::filesystem::exists(path, error) && !error && index < 10000; ++index) {
        path = directory / ("sprite " + std::to_string(index) + ".png");
    }
    if (error || std::filesystem::exists(path, error)) {
        hyko::Error("Could not choose a file name in {}", directory.generic_string());
        return;
    }

    const hyko::SpriteHandle handle = m_Resources.CreateSprite(16, 16);
    hyko::SpriteAsset* sprite = m_Resources.Get(handle);
    if (sprite == nullptr || !sprite->Save(path)) {
        m_Resources.Unload(handle);
        hyko::Error("Could not create {}", path.generic_string());
        return;
    }
    m_Resources.BindSprite(handle, sprite->Path());
    if (m_AssetDb.IsLoaded()) {
        m_AssetDb.RegisterAsset(path, true);
    }
    m_SelectedContent = path;
    m_SpriteEditor.Show();
    m_SpriteEditor.OpenFile(path);
}

void Editor::DrawContentBrowser() {
    ImGui::Begin("Content Browser");
    if (!m_Project) {
        ImGui::TextDisabled("Open a project to browse assets");
        ImGui::End();
        return;
    }

    const std::filesystem::path root = m_Project->Root();
    const std::filesystem::path scripts = root / "scripts";
    const auto inside = [](const std::filesystem::path& path, const std::filesystem::path& base) {
        if (path == base) {
            return true;
        }
        std::error_code relativeError;
        const std::filesystem::path relative = std::filesystem::relative(path, base, relativeError);
        return !relativeError && !relative.empty() && relative != "." && !PathEscapes(relative);
    };
    std::error_code error;
    const std::filesystem::path scriptBuild = scripts / "build";
    if (m_ContentDir.empty() || !std::filesystem::exists(m_ContentDir, error) || error || !inside(m_ContentDir, root) ||
        inside(m_ContentDir, scriptBuild)) {
        m_ContentDir = root;
    }

    const bool atRoot = m_ContentDir == root;
    ImGui::BeginDisabled(atRoot);
    if (ImGui::ArrowButton("##content-up", ImGuiDir_Up)) {
        m_ContentDir = m_ContentDir.parent_path();
        m_SelectedContent.clear();
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("Up");
    }
    ImGui::SameLine();

    if (ImGui::SmallButton(m_Project->Name().c_str())) {
        m_ContentDir = root;
        m_SelectedContent.clear();
    }
    std::error_code crumbError;
    const std::filesystem::path crumbRelative = std::filesystem::relative(m_ContentDir, root, crumbError);
    if (!crumbError) {
        std::filesystem::path crumb = root;
        for (const std::filesystem::path& part : crumbRelative) {
            if (part.empty() || part == ".") {
                continue;
            }
            crumb /= part;
            ImGui::SameLine();
            ImGui::TextUnformatted("/");
            ImGui::SameLine();
            ImGui::PushID(crumb.generic_string().c_str());
            if (ImGui::SmallButton(part.string().c_str())) {
                m_ContentDir = crumb;
                m_SelectedContent.clear();
            }
            ImGui::PopID();
        }
    }

    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##content-filter", "Filter", m_ContentFilter, sizeof(m_ContentFilter));
    const std::string filter = LowerCopy(m_ContentFilter);

    struct ContentEntry {
        std::filesystem::path path;
        std::string name;
        bool directory = false;
    };
    std::vector<ContentEntry> entries;
    for (std::filesystem::directory_iterator it(m_ContentDir, std::filesystem::directory_options::skip_permission_denied, error), end;
         !error && it != end;
         it.increment(error)) {
        std::error_code entryError;
        const bool isDirectory = it->is_directory(entryError);
        if (entryError) {
            continue;
        }
        const std::string name = it->path().filename().string();
        if (name.empty() || name[0] == '.') {
            continue;
        }
        if (isDirectory && m_ContentDir == scripts && (name == "build" || name == "hot")) {
            continue;
        }
        if (!isDirectory && LowerExtension(it->path()) == ".meta") {
            continue;
        }
        if (!filter.empty() && LowerCopy(name).find(filter) == std::string::npos) {
            continue;
        }
        entries.push_back(ContentEntry{it->path(), name, isDirectory});
    }
    std::sort(entries.begin(), entries.end(), [](const ContentEntry& a, const ContentEntry& b) {
        if (a.directory != b.directory) {
            return a.directory;
        }
        return LowerCopy(a.name) < LowerCopy(b.name);
    });

    const float tileWidth = 96.0f;
    const float tileHeight = 112.0f;
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    ImGui::BeginChild("ContentTiles", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders);
    if (entries.empty()) {
        ImGui::TextDisabled(filter.empty() ? "This folder is empty" : "No matches");
    }

    const float avail = ImGui::GetContentRegionAvail().x;
    const int columns = std::max(1, static_cast<int>((avail + spacing) / (tileWidth + spacing)));
    int column = 0;
    for (const ContentEntry& entry : entries) {
        if (column > 0) {
            ImGui::SameLine();
        }
        column = (column + 1) % columns;

        ImGui::PushID(entry.path.generic_string().c_str());
        const bool selected = m_SelectedContent == entry.path;
        if (ImGui::Selectable(
                "##tile",
                selected,
                ImGuiSelectableFlags_AllowDoubleClick,
                ImVec2(tileWidth, tileHeight))) {
            m_SelectedContent = entry.path;
        }
        const bool hovered = ImGui::IsItemHovered();
        const bool doubleClicked = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
        const ImVec2 rectMin = ImGui::GetItemRectMin();
        const ImVec2 rectMax = ImGui::GetItemRectMax();
        if (!entry.directory &&
            (IsSpritePath(entry.path) || IsModelPath(entry.path) || IsImagePath(entry.path) || IsSoundPath(entry.path) ||
             IsShaderPath(entry.path) || IsScenePath(entry.path)) &&
            ImGui::BeginDragDropSource()) {
            const std::string payload = entry.path.string();
            ImGui::SetDragDropPayload(kAssetPayload, payload.c_str(), payload.size() + 1);
            ImGui::TextUnformatted(entry.name.c_str());
            ImGui::EndDragDropSource();
        }
        if (!entry.directory && IsPrefabPath(entry.path) && ImGui::BeginDragDropSource()) {
            const std::string payload = entry.path.string();
            ImGui::SetDragDropPayload(kPrefabPayload, payload.c_str(), payload.size() + 1);
            ImGui::TextUnformatted(entry.name.c_str());
            ImGui::EndDragDropSource();
        }
        if (!entry.directory && LowerExtension(entry.path) == ".cpp" && ImGui::BeginDragDropSource()) {
            const std::string payload = entry.path.string();
            ImGui::SetDragDropPayload(kScriptPayload, payload.c_str(), payload.size() + 1);
            ImGui::TextUnformatted(entry.name.c_str());
            ImGui::EndDragDropSource();
        }

        ImDrawList* draw = ImGui::GetWindowDrawList();
        const float box = 64.0f;
        const ImVec2 boxMin(
            rectMin.x + (tileWidth - box) * 0.5f,
            rectMin.y + 8.0f);
        const ImVec2 boxMax(boxMin.x + box, boxMin.y + box);
        if (entry.directory) {
            const ImU32 folder = ImGui::GetColorU32(ImVec4(0.85f, 0.70f, 0.28f, 1.0f));
            const ImU32 tab = ImGui::GetColorU32(ImVec4(0.95f, 0.82f, 0.40f, 1.0f));
            draw->AddRectFilled(
                ImVec2(boxMin.x + 8.0f, boxMin.y + 16.0f),
                ImVec2(boxMax.x - 8.0f, boxMax.y - 10.0f),
                folder,
                3.0f);
            draw->AddRectFilled(
                ImVec2(boxMin.x + 8.0f, boxMin.y + 10.0f),
                ImVec2(boxMin.x + 28.0f, boxMin.y + 18.0f),
                tab,
                2.0f);
        } else if (IsImagePath(entry.path)) {
            const hyko::Texture* texture = m_Resources.Get(m_Resources.LoadTexture(entry.path));
            if (texture != nullptr && texture->Width() > 0 && texture->Height() > 0) {
                const float scale = std::min(box / static_cast<float>(texture->Width()), box / static_cast<float>(texture->Height()));
                const ImVec2 size(static_cast<float>(texture->Width()) * scale, static_cast<float>(texture->Height()) * scale);
                const ImVec2 imageMin(boxMin.x + (box - size.x) * 0.5f, boxMin.y + (box - size.y) * 0.5f);
                draw->AddImage(
                    static_cast<ImTextureID>(texture->Id()),
                    imageMin,
                    ImVec2(imageMin.x + size.x, imageMin.y + size.y),
                    ImVec2(0.0f, 1.0f),
                    ImVec2(1.0f, 0.0f));
            }
        } else {
            DrawFileIcon(draw, boxMin, boxMax, entry.path);
        }

        const ImVec2 textSize = ImGui::CalcTextSize(entry.name.c_str(), nullptr, false, tileWidth - 8.0f);
        const float textWidth = std::min(textSize.x, tileWidth - 8.0f);
        const ImVec2 textPos(rectMin.x + (tileWidth - textWidth) * 0.5f, rectMax.y - textSize.y - 4.0f);
        draw->PushClipRect(ImVec2(rectMin.x + 4.0f, rectMax.y - 40.0f), ImVec2(rectMax.x - 4.0f, rectMax.y - 2.0f), true);
        draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), textPos, ImGui::GetColorU32(ImGuiCol_Text), entry.name.c_str(), nullptr, tileWidth - 8.0f);
        draw->PopClipRect();

        if (doubleClicked) {
            if (entry.directory) {
                m_ContentDir = entry.path;
                m_SelectedContent.clear();
            } else if (IsSpritePath(entry.path)) {
                m_SpriteEditor.Show();
                m_SpriteEditor.OpenFile(entry.path);
            } else if (IsSoundPath(entry.path)) {
                const hyko::Sound* sound = m_Resources.Get(m_Resources.LoadSound(entry.path));
                if (sound != nullptr) {
                    m_Audio.Play(*sound, 1.0f, entry.path.filename().string());
                }
            } else if (LowerExtension(entry.path) == ".tmj" || LowerExtension(entry.path) == ".tmx" ||
                LowerExtension(entry.path) == ".ldtk") {
                ImportMap(entry.path);
            } else if (LowerExtension(entry.path) == ".hyko") {
                m_RecentTarget = entry.path;
                Request(PendingAction::OpenRecent);
            } else if (LowerCopy(entry.name) == "input.json" && m_ContentDir == root) {
                m_InputEditor.Show();
            } else {
                hyko::OpenNativePath(entry.path);
            }
        }
        ImGui::PopID();
    }

    if (ImGui::BeginPopupContextWindow("ContentMenu")) {
        if (ImGui::MenuItem("New Folder")) {
            m_NewContentFolder[0] = '\0';
            m_OpenNewFolder = true;
        }
        if (ImGui::MenuItem("New Sprite")) {
            CreateContentSprite(m_ContentDir);
        }
        if (ImGui::BeginMenu("New Data Asset")) {
            const auto& types = m_Scripts.DataAssetNames();
            if (types.empty()) {
                ImGui::TextDisabled("No HYKO_DATA_ASSET types registered");
            } else {
                for (const std::string& typeName : types) {
                    if (ImGui::MenuItem(typeName.c_str())) {
                        std::filesystem::path target = m_ContentDir / (typeName + ".asset");
                        int suffix = 1;
                        std::error_code ec;
                        while (std::filesystem::exists(target, ec) && !ec) {
                            target = m_ContentDir / (typeName + "_" + std::to_string(suffix++) + ".asset");
                        }
                        hyko::DataAssetDocument doc;
                        doc.type = typeName;
                        m_Scripts.FillDataAssetDefaults(typeName, doc.fields);
                        if (hyko::SaveDataAssetFile(target, doc)) {
                            m_AssetDb.RegisterAsset(target, true);
                            m_SelectedContent = target;
                            ClearSelection();
                        }
                    }
                }
            }
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Refresh")) {
            std::error_code selectedError;
            if (!m_SelectedContent.empty() && !std::filesystem::exists(m_SelectedContent, selectedError)) {
                m_SelectedContent.clear();
            }
        }
        if (ImGui::MenuItem("Show in File Explorer")) {
            hyko::RevealNativePath(m_ContentDir);
        }
        ImGui::EndPopup();
    }
    if (m_OpenNewFolder) {
        ImGui::OpenPopup("New Folder");
        m_OpenNewFolder = false;
    }
    if (ImGui::BeginPopup("New Folder")) {
        ImGui::SetNextItemWidth(220.0f);
        const bool submitted = ImGui::InputText("##folder-name", m_NewContentFolder, sizeof(m_NewContentFolder), ImGuiInputTextFlags_EnterReturnsTrue);
        const std::string folderName = Project::NormalizeName(m_NewContentFolder);
        const bool valid = Project::ValidName(folderName);
        const bool createFolder = ImGui::Button("Create", ImVec2(110.0f, 0.0f)) || submitted;
        if (createFolder) {
            if (valid) {
                const std::filesystem::path folder = m_ContentDir / folderName;
                std::error_code createError;
                if (std::filesystem::exists(folder, createError)) {
                    hyko::Error("Folder {} already exists", folder.generic_string());
                } else if (std::filesystem::create_directory(folder, createError) && !createError) {
                    m_ContentDir = folder;
                    m_SelectedContent.clear();
                    ImGui::CloseCurrentPopup();
                } else {
                    hyko::Error("Could not create {}", folder.generic_string());
                }
            }
        }
        if (!folderName.empty() && !valid) {
            ImGui::TextDisabled("That folder name cannot be used.");
        }
        ImGui::EndPopup();
    }
    ImGui::EndChild();
    ImGui::End();
}

namespace {

bool InsideDirectory(const std::filesystem::path& path, const std::filesystem::path& root) {
    std::error_code error;
    const std::filesystem::path relative = std::filesystem::relative(path, root, error);
    return !error && !relative.empty() && relative != "." && !PathEscapes(relative);
}

std::filesystem::path UniqueFile(const std::filesystem::path& directory, const std::filesystem::path& name) {
    std::filesystem::path path = directory / name;
    std::error_code error;
    const std::string stem = name.stem().string();
    const std::string extension = name.extension().string();
    for (int index = 2; std::filesystem::exists(path, error) && !error && index < 10000; ++index) {
        path = directory / (stem + " " + std::to_string(index) + extension);
    }
    return path;
}

void WriteSpriteGrid(const std::filesystem::path& image, int frameWidth, int frameHeight, int columns, int rows, bool replaceGrid) {
    std::filesystem::path meta = image;
    meta.replace_extension(".meta");
    nlohmann::json document = nlohmann::json::object();
    std::error_code error;
    if (std::filesystem::exists(meta, error) && !error) {
        std::ifstream in(meta);
        try {
            document = nlohmann::json::parse(in);
        } catch (const nlohmann::json::exception&) {
            document = nlohmann::json::object();
        }
        const int existingWidth = document.value("frameWidth", 0);
        const int existingHeight = document.value("frameHeight", 0);
        const int existingColumns = document.value("columns", 0);
        const int existingRows = document.value("rows", 0);
        if (existingWidth == frameWidth && existingHeight == frameHeight && existingColumns == columns && existingRows == rows) {
            return;
        }
        if (!replaceGrid) {
            hyko::Warn("Sprite {} already has a different grid, so the tileset image was left unchanged", image.generic_string());
            return;
        }
    }
    document["version"] = 2;
    document["frameWidth"] = frameWidth;
    document["frameHeight"] = frameHeight;
    document["columns"] = columns;
    document["rows"] = rows;
    if (!document.contains("pixelsPerUnit")) {
        document["pixelsPerUnit"] = hyko::kMapPixelsPerUnit;
    }
    if (!document.contains("pivot")) {
        document["pivot"] = nlohmann::json::array({0.5f, 0.5f});
    }
    if (!document.contains("filter")) {
        document["filter"] = "nearest";
    }
    if (!document.contains("animations")) {
        document["animations"] = nlohmann::json::array();
    }
    std::ofstream out(meta, std::ios::binary);
    if (!out) {
        hyko::Warn("Could not write sprite metadata {}", meta.generic_string());
        return;
    }
    out << document.dump(2) << '\n';
}

}  // namespace

void Editor::ServiceImportMap() {
    if (!m_ImportMapRequested) {
        return;
    }
    m_ImportMapRequested = false;
    if (!m_Project || m_Playing) {
        return;
    }
    const std::optional<std::filesystem::path> chosen = hyko::OpenNativeFile(
        {{"Tile map", "*.tmj;*.tmx;*.ldtk"}}, m_Project->Root());
    if (!chosen) {
        return;
    }
    ImportMap(*chosen);
}

void Editor::ImportMap(const std::filesystem::path& path) {
    if (!m_Project || m_Playing) {
        hyko::Warn("Leave play mode before importing a map");
        return;
    }
    const hyko::ImportedMap imported = hyko::ImportMap(path);
    for (const std::string& warning : imported.warnings) {
        hyko::Warn("{}", warning);
    }
    if (!imported.ok) {
        hyko::Error("Could not import {}", path.generic_string());
        return;
    }

    const std::filesystem::path sprites = m_Project->Sprites();
    std::error_code error;
    std::filesystem::create_directories(sprites, error);
    std::vector<hyko::SpriteHandle> handles(imported.tilesets.size());
    std::vector<std::filesystem::path> images(imported.tilesets.size());
    for (std::size_t index = 0; index < imported.tilesets.size(); ++index) {
        const hyko::ImportedTileset& tileset = imported.tilesets[index];
        if (tileset.image.empty() || !std::filesystem::exists(tileset.image, error) || error) {
            hyko::Warn("Tileset image for {} was not found", tileset.name.empty() ? path.filename().string() : tileset.name);
            continue;
        }
        std::filesystem::path image = tileset.image;
        const bool inside = InsideDirectory(image, m_Project->Root()) || image == m_Project->Root();
        if (!inside) {
            image = UniqueFile(sprites, tileset.image.filename());
            std::filesystem::copy_file(tileset.image, image, std::filesystem::copy_options::overwrite_existing, error);
            if (error) {
                hyko::Warn("Could not copy {}", tileset.image.generic_string());
                continue;
            }
        }
        const bool packed = tileset.margin != 0 || tileset.spacing != 0;
        if (packed) {
            const std::filesystem::path destination = UniqueFile(sprites, image.stem().string() + "_packed.png");
            std::string packError;
            if (!hyko::PackTilesetImage(
                    image, tileset.tileWidth, tileset.tileHeight, tileset.columns, tileset.rows, tileset.margin, tileset.spacing, destination, packError)) {
                hyko::Warn("{}", packError.empty() ? "Could not pack tileset" : packError);
            } else {
                image = destination;
            }
        }
        WriteSpriteGrid(image, tileset.tileWidth, tileset.tileHeight, std::max(1, tileset.columns), std::max(1, tileset.rows), !inside || packed);
        handles[index] = m_Resources.LoadSprite(image);
        images[index] = image;
    }

    const std::string rootName = imported.name.empty() ? path.stem().string() : imported.name;
    const hyko::EntityId root = m_Scene.CreateEntity(rootName.empty() ? "Map" : rootName);
    std::vector<hyko::EntityId> levels;
    if (imported.levels.size() <= 1) {
        if (hyko::Entity* entity = m_Scene.Find(root); entity != nullptr && entity->transform && !imported.levels.empty()) {
            entity->transform->position = glm::vec3(imported.levels.front().position, 0.0f);
        }
        levels.push_back(root);
    } else {
        for (const hyko::ImportedLevel& level : imported.levels) {
            const hyko::EntityId id = m_Scene.CreateEntity(level.name.empty() ? "Level" : level.name, root);
            if (hyko::Entity* entity = m_Scene.Find(id); entity != nullptr && entity->transform) {
                entity->transform->position = glm::vec3(level.position, 0.0f);
            }
            levels.push_back(id);
        }
    }

    for (const hyko::ImportedTileLayer& layer : imported.layers) {
        const int levelIndex = levels.empty() ? 0 : std::clamp(layer.level, 0, static_cast<int>(levels.size()) - 1);
        const hyko::EntityId parent = levels.empty() ? root : levels[static_cast<std::size_t>(levelIndex)];
        const hyko::EntityId id = m_Scene.CreateEntity(layer.name.empty() ? "Tilemap" : layer.name, parent);
        if (!m_Scene.AddComponent(id, hyko::ComponentType::Tilemap)) {
            continue;
        }
        hyko::Entity* entity = m_Scene.Find(id);
        if (entity == nullptr || !entity->tilemap) {
            continue;
        }
        hyko::TilemapComponent& tilemap = *entity->tilemap;
        tilemap.columns = std::max(1, layer.columns);
        tilemap.rows = std::max(1, layer.rows);
        tilemap.cells = layer.cells;
        if (tilemap.cells.size() != static_cast<std::size_t>(tilemap.columns * tilemap.rows)) {
            tilemap.cells.assign(static_cast<std::size_t>(tilemap.columns * tilemap.rows), -1);
        }
        tilemap.orderInLayer = layer.order;
        float pixelsPerUnit = hyko::kMapPixelsPerUnit;
        if (layer.tileset >= 0 && layer.tileset < static_cast<int>(handles.size()) && !handles[static_cast<std::size_t>(layer.tileset)].IsNull()) {
            const hyko::SpriteHandle handle = handles[static_cast<std::size_t>(layer.tileset)];
            tilemap.asset = handle;
            tilemap.spritePath = MakeAssetId(images[static_cast<std::size_t>(layer.tileset)]);
            if (const hyko::SpriteAsset* sprite = m_Resources.Get(handle)) {
                pixelsPerUnit = std::max(sprite->Metadata().pixelsPerUnit, 0.01f);
            }
        }
        tilemap.tileSize = layer.tileSize * (hyko::kMapPixelsPerUnit / pixelsPerUnit);
    }

    for (const hyko::ImportedObject& object : imported.objects) {
        const int levelIndex = levels.empty() ? 0 : std::clamp(object.level, 0, static_cast<int>(levels.size()) - 1);
        const hyko::EntityId parent = levels.empty() ? root : levels[static_cast<std::size_t>(levelIndex)];
        const hyko::EntityId id = m_Scene.CreateEntity(object.name.empty() ? "Object" : object.name, parent);
        if (hyko::Entity* entity = m_Scene.Find(id); entity != nullptr && entity->transform) {
            entity->transform->position = glm::vec3(object.position, 0.0f);
        }
        if (object.frame < 0 || object.tileset < 0 || object.tileset >= static_cast<int>(handles.size())) {
            continue;
        }
        const hyko::SpriteHandle handle = handles[static_cast<std::size_t>(object.tileset)];
        if (handle.IsNull() || !m_Scene.AddComponent(id, hyko::ComponentType::Sprite)) {
            continue;
        }
        hyko::Entity* entity = m_Scene.Find(id);
        if (entity == nullptr || !entity->sprite) {
            continue;
        }
        entity->sprite->asset = handle;
        entity->sprite->spritePath = MakeAssetId(images[static_cast<std::size_t>(object.tileset)]);
        entity->sprite->frame = object.frame;
        entity->sprite->animation.clear();
    }

    m_Selected = root;
}
