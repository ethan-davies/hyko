#include "Editor.h"

#include "EditorUtil.h"
#include "NativeFileDialog.h"

#include "hyko/Sound.h"
#include "hyko/SpriteAsset.h"
#include "hyko/Texture.h"

#include <imgui.h>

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
            (IsSpritePath(entry.path) || IsModelPath(entry.path) || IsImagePath(entry.path) || IsSoundPath(entry.path)) &&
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
