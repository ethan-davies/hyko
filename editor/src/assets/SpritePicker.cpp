#include "assets/SpritePicker.h"

#include "EditorUtil.h"

#include "hyko/Log.h"
#include "hyko/SpriteAsset.h"
#include "hyko/Texture.h"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>

namespace {

constexpr float kPi = 3.14159265358979323846f;

constexpr std::array<hyko::ShapeKind, 6> kDefaultShapes = {
    hyko::ShapeKind::Square,
    hyko::ShapeKind::Circle,
    hyko::ShapeKind::Triangle,
    hyko::ShapeKind::Diamond,
    hyko::ShapeKind::Hexagon,
    hyko::ShapeKind::Star,
};

const char* ShapeName(hyko::ShapeKind shape) {
    switch (shape) {
    case hyko::ShapeKind::Square: return "Square";
    case hyko::ShapeKind::Circle: return "Circle";
    case hyko::ShapeKind::Triangle: return "Triangle";
    case hyko::ShapeKind::Diamond: return "Diamond";
    case hyko::ShapeKind::Hexagon: return "Hexagon";
    case hyko::ShapeKind::Star: return "Star";
    }
    return "Square";
}

bool SameFile(const std::filesystem::path& a, const std::filesystem::path& b) {
    if (a.empty() || b.empty()) {
        return false;
    }
    std::error_code error;
    if (std::filesystem::equivalent(a, b, error) && !error) {
        return true;
    }
    return a.lexically_normal().generic_string() == b.lexically_normal().generic_string();
}

void DrawSpriteThumbnail(ImDrawList* draw, const hyko::SpriteAsset* asset, const ImVec2& boxMin, const ImVec2& boxMax) {
    const ImU32 bg = ImGui::GetColorU32(ImVec4(0.16f, 0.17f, 0.20f, 1.0f));
    draw->AddRectFilled(boxMin, boxMax, bg, 3.0f);
    if (asset == nullptr || asset->GetTexture() == nullptr || asset->FrameWidth() <= 0 || asset->FrameHeight() <= 0) {
        return;
    }
    const float boxW = boxMax.x - boxMin.x;
    const float boxH = boxMax.y - boxMin.y;
    const float fw = static_cast<float>(asset->FrameWidth());
    const float fh = static_cast<float>(asset->FrameHeight());
    const float scale = std::min((boxW - 6.0f) / fw, (boxH - 6.0f) / fh);
    const ImVec2 size(fw * scale, fh * scale);
    const ImVec2 imgMin(boxMin.x + (boxW - size.x) * 0.5f, boxMin.y + (boxH - size.y) * 0.5f);
    const hyko::TextureRegion frame = asset->Frame(0);
    draw->AddImage(
        static_cast<ImTextureID>(asset->GetTexture()->Id()),
        imgMin,
        ImVec2(imgMin.x + size.x, imgMin.y + size.y),
        ImVec2(frame.uvMin.x, frame.uvMax.y),
        ImVec2(frame.uvMax.x, frame.uvMin.y));
}

}  // namespace

void SpritePicker::DrawShapePreview(
    ImDrawList* draw,
    hyko::ShapeKind shape,
    const ImVec2& boxMin,
    const ImVec2& boxMax,
    ImU32 color) {
    const ImU32 bg = ImGui::GetColorU32(ImVec4(0.16f, 0.17f, 0.20f, 1.0f));
    draw->AddRectFilled(boxMin, boxMax, bg, 3.0f);

    const float boxW = boxMax.x - boxMin.x;
    const float boxH = boxMax.y - boxMin.y;
    const ImVec2 center((boxMin.x + boxMax.x) * 0.5f, (boxMin.y + boxMax.y) * 0.5f);
    const float radius = std::max(4.0f, std::min(boxW, boxH) * 0.34f);

    switch (shape) {
    case hyko::ShapeKind::Square:
        draw->AddRectFilled(
            ImVec2(center.x - radius, center.y - radius),
            ImVec2(center.x + radius, center.y + radius),
            color);
        break;
    case hyko::ShapeKind::Circle:
        draw->AddCircleFilled(center, radius, color, 32);
        break;
    case hyko::ShapeKind::Triangle: {
        const ImVec2 pts[3] = {
            ImVec2(center.x, center.y - radius),
            ImVec2(center.x + radius, center.y + radius * 0.85f),
            ImVec2(center.x - radius, center.y + radius * 0.85f),
        };
        draw->AddTriangleFilled(pts[0], pts[1], pts[2], color);
        break;
    }
    case hyko::ShapeKind::Diamond: {
        const ImVec2 pts[4] = {
            ImVec2(center.x, center.y - radius),
            ImVec2(center.x + radius, center.y),
            ImVec2(center.x, center.y + radius),
            ImVec2(center.x - radius, center.y),
        };
        draw->AddConvexPolyFilled(pts, 4, color);
        break;
    }
    case hyko::ShapeKind::Hexagon: {
        ImVec2 pts[6];
        for (int i = 0; i < 6; ++i) {
            const float angle = -kPi * 0.5f + static_cast<float>(i) * (2.0f * kPi / 6.0f);
            pts[i] = ImVec2(center.x + std::cos(angle) * radius, center.y + std::sin(angle) * radius);
        }
        draw->AddConvexPolyFilled(pts, 6, color);
        break;
    }
    case hyko::ShapeKind::Star: {
        const float inner = radius * 0.42f;
        ImVec2 pts[10];
        for (int i = 0; i < 10; ++i) {
            const float angle = -kPi * 0.5f + static_cast<float>(i) * (kPi / 5.0f);
            const float r = (i % 2 == 0) ? radius : inner;
            pts[i] = ImVec2(center.x + std::cos(angle) * r, center.y + std::sin(angle) * r);
        }
        for (int i = 0; i < 10; ++i) {
            draw->AddTriangleFilled(center, pts[i], pts[(i + 1) % 10], color);
        }
        break;
    }
    }
}

SpritePicker::SpritePicker(hyko::ResourceManager& resources)
    : m_Resources(&resources) {}

void SpritePicker::SetProjectAssets(const std::filesystem::path& assetsRoot) {
    m_AssetsRoot = assetsRoot;
    m_Entries.clear();
    m_SelectedIndex = -1;
    m_SelectedShape.reset();
}

void SpritePicker::Open(
    const std::filesystem::path& currentPath,
    std::function<void(hyko::SpriteHandle)> onSelect,
    std::function<void()> onClear,
    std::function<void(const std::filesystem::path&)> onEditInSpriteEditor,
    std::function<void()> onCreateNew,
    std::optional<hyko::ShapeKind> currentShape,
    std::function<void(hyko::ShapeKind)> onSelectShape,
    std::function<void(const std::filesystem::path&)> onDeleteSprite) {
    m_OnSelect = std::move(onSelect);
    m_OnClear = std::move(onClear);
    m_OnEditInSpriteEditor = std::move(onEditInSpriteEditor);
    m_OnCreateNew = std::move(onCreateNew);
    m_OnSelectShape = std::move(onSelectShape);
    m_OnDeleteSprite = std::move(onDeleteSprite);
    m_Search[0] = '\0';
    m_ActiveTag.clear();
    m_Open = true;
    Refresh();

    m_SelectedIndex = -1;
    m_SelectedShape.reset();
    if (!currentPath.empty()) {
        for (int i = 0; i < static_cast<int>(m_Entries.size()); ++i) {
            if (SameFile(m_Entries[static_cast<std::size_t>(i)].path, currentPath)) {
                m_SelectedIndex = i;
                break;
            }
        }
    } else if (m_OnSelectShape && currentShape.has_value()) {
        m_SelectedShape = *currentShape;
    }
    if (m_SelectedIndex < 0 && !m_SelectedShape.has_value()) {
        if (!m_Entries.empty()) {
            m_SelectedIndex = 0;
        } else if (m_OnSelectShape) {
            m_SelectedShape = hyko::ShapeKind::Square;
        }
    }
}

void SpritePicker::Refresh() {
    m_Entries.clear();
    if (m_AssetsRoot.empty() || m_Resources == nullptr) {
        return;
    }

    std::vector<std::filesystem::path> files;
    std::vector<std::filesystem::path> stack;
    std::error_code rootError;
    if (std::filesystem::exists(m_AssetsRoot, rootError) && !rootError) {
        stack.push_back(m_AssetsRoot);
    }
    while (!stack.empty()) {
        const std::filesystem::path folder = stack.back();
        stack.pop_back();
        std::error_code error;
        for (std::filesystem::directory_iterator it(folder, std::filesystem::directory_options::skip_permission_denied, error), end;
             !error && it != end;
             it.increment(error)) {
            std::error_code entryError;
            if (it->is_directory(entryError) && !entryError) {
                stack.push_back(it->path());
                continue;
            }
            if (it->is_regular_file(entryError) && !entryError && IsSpritePath(it->path())) {
                files.push_back(it->path());
            }
        }
    }

    std::sort(files.begin(), files.end(), [](const std::filesystem::path& a, const std::filesystem::path& b) {
        return LowerCopy(a.generic_string()) < LowerCopy(b.generic_string());
    });

    m_Entries.reserve(files.size());
    for (const std::filesystem::path& path : files) {
        std::error_code relError;
        const std::filesystem::path rel = std::filesystem::relative(path, m_AssetsRoot, relError);
        Entry entry;
        entry.path = path;
        entry.relative = (!relError && !rel.empty()) ? rel.generic_string() : path.filename().generic_string();
        entry.handle = m_Resources->LoadSprite(path);
        m_Entries.push_back(std::move(entry));
    }
    if (m_SelectedIndex >= static_cast<int>(m_Entries.size())) {
        m_SelectedIndex = m_Entries.empty() ? -1 : 0;
    }
}

void SpritePicker::RequestDelete(const std::filesystem::path& path, hyko::SpriteHandle handle) {
    m_PendingDeletePath = path;
    m_PendingDeleteHandle = handle;
    m_OpenDeletePopup = true;
}

void SpritePicker::DrawDeletePopup() {
    if (m_OpenDeletePopup) {
        ImGui::OpenPopup("Delete Sprite###HykoDeleteSpritePicker");
        m_OpenDeletePopup = false;
    }
    if (!ImGui::BeginPopupModal("Delete Sprite###HykoDeleteSpritePicker", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    const std::string filename = m_PendingDeletePath.filename().string();
    ImGui::Text("Delete '%s' from disk?", filename.c_str());
    ImGui::TextDisabled("This also removes its .meta file and cannot be undone.");
    ImGui::Spacing();
    if (ImGui::Button("Delete", ImVec2(110.0f, 0.0f))) {
        const std::filesystem::path target = m_PendingDeletePath;
        const hyko::SpriteHandle handle = m_PendingDeleteHandle;
        m_PendingDeletePath.clear();
        m_PendingDeleteHandle = {};
        if (!handle.IsNull() && m_Resources != nullptr) {
            m_Resources->Unload(handle);
        }
        std::error_code error;
        std::filesystem::remove(target, error);
        if (error) {
            hyko::Error("Could not delete {}: {}", target.generic_string(), error.message());
        } else {
            std::filesystem::path meta = target;
            meta.replace_extension(".meta");
            std::error_code metaError;
            std::filesystem::remove(meta, metaError);
            hyko::Info("Deleted sprite {}", target.generic_string());
            if (m_OnDeleteSprite) {
                m_OnDeleteSprite(target);
            }
        }
        Refresh();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(110.0f, 0.0f))) {
        m_PendingDeletePath.clear();
        m_PendingDeleteHandle = {};
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void SpritePicker::Draw() {
    if (!m_Open) {
        return;
    }

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + 150.0f, viewport->Pos.y + 100.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(860.0f, 560.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Select Sprite###HykoSpritePicker", &m_Open, ImGuiWindowFlags_NoDocking)) {
        ImGui::End();
        return;
    }

    ImGui::SetNextItemWidth(240.0f);
    ImGui::InputTextWithHint("##sprite-search", "Search name, tag, or path...", m_Search, sizeof(m_Search));
    ImGui::SameLine();
    if (ImGui::Button("Refresh")) {
        Refresh();
    }
    ImGui::SameLine();
    if (ImGui::Button("New Sprite") && m_OnCreateNew) {
        m_OnCreateNew();
        Refresh();
    }
    if (m_OnClear) {
        ImGui::SameLine();
        if (ImGui::Button("Clear Sprite")) {
            m_OnClear();
            m_Open = false;
            ImGui::End();
            return;
        }
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(110.0f);
    ImGui::SliderFloat("Size", &m_TileSize, 56.0f, 140.0f, "%.0f");

    // Collect unique tags across all sprites.
    std::set<std::string> allTags;
    for (const Entry& entry : m_Entries) {
        const hyko::SpriteAsset* asset = m_Resources->Get(entry.handle);
        if (asset == nullptr) {
            continue;
        }
        for (const std::string& tag : asset->Metadata().tags) {
            if (!tag.empty()) {
                allTags.insert(tag);
            }
        }
    }

    if (!allTags.empty()) {
        const bool allSelected = m_ActiveTag.empty();
        if (allSelected) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        }
        if (ImGui::SmallButton("All")) {
            m_ActiveTag.clear();
        }
        if (allSelected) {
            ImGui::PopStyleColor();
        }
        for (const std::string& tag : allTags) {
            ImGui::SameLine();
            const bool active = m_ActiveTag == tag;
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            }
            if (ImGui::SmallButton(tag.c_str())) {
                m_ActiveTag = active ? std::string() : tag;
            }
            if (active) {
                ImGui::PopStyleColor();
            }
        }
    }

    const std::string query = LowerCopy(m_Search);
    std::vector<hyko::ShapeKind> visibleShapes;
    if (m_OnSelectShape && m_ActiveTag.empty()) {
        for (const hyko::ShapeKind shape : kDefaultShapes) {
            const std::string name = LowerCopy(ShapeName(shape));
            if (query.empty() || name.find(query) != std::string::npos || std::string("shape").find(query) != std::string::npos) {
                visibleShapes.push_back(shape);
            }
        }
    }

    std::vector<int> visibleSprites;
    visibleSprites.reserve(m_Entries.size());
    for (int i = 0; i < static_cast<int>(m_Entries.size()); ++i) {
        const Entry& entry = m_Entries[static_cast<std::size_t>(i)];
        const hyko::SpriteAsset* asset = m_Resources->Get(entry.handle);
        const std::string displayName = asset != nullptr ? asset->DisplayName() : entry.path.stem().string();

        if (!m_ActiveTag.empty()) {
            bool hasTag = false;
            if (asset != nullptr) {
                for (const std::string& tag : asset->Metadata().tags) {
                    if (tag == m_ActiveTag) {
                        hasTag = true;
                        break;
                    }
                }
            }
            if (!hasTag) {
                continue;
            }
        }

        if (!query.empty()) {
            bool match = LowerCopy(displayName).find(query) != std::string::npos ||
                LowerCopy(entry.relative).find(query) != std::string::npos;
            if (!match && asset != nullptr) {
                for (const std::string& tag : asset->Metadata().tags) {
                    if (LowerCopy(tag).find(query) != std::string::npos) {
                        match = true;
                        break;
                    }
                }
            }
            if (!match) {
                continue;
            }
        }
        visibleSprites.push_back(i);
    }

    ImGui::Separator();

    const float inspectorWidth = 260.0f;
    ImGui::BeginChild("SpritePickerGrid", ImVec2(-inspectorWidth - 8.0f, 0.0f), ImGuiChildFlags_Borders);
    DrawGrid(visibleShapes, visibleSprites);
    ImGui::EndChild();

    ImGui::SameLine();

    ImGui::BeginChild("SpritePickerInspector", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders);
    DrawInspector();
    ImGui::EndChild();

    DrawDeletePopup();

    ImGui::End();
}

void SpritePicker::DrawGrid(
    const std::vector<hyko::ShapeKind>& visibleShapes,
    const std::vector<int>& visibleSprites) {
    if (visibleShapes.empty() && visibleSprites.empty()) {
        ImGui::TextDisabled(m_Entries.empty() ? "No sprites found in assets/" : "No matching sprites");
        return;
    }

    const float tileW = m_TileSize + 16.0f;
    const float tileH = m_TileSize + 36.0f;
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float avail = ImGui::GetContentRegionAvail().x;
    const int columns = std::max(1, static_cast<int>((avail + spacing) / (tileW + spacing)));

    if (!visibleShapes.empty()) {
        ImGui::SeparatorText("Default Shapes");
        int col = 0;
        for (const hyko::ShapeKind shape : visibleShapes) {
            if (col > 0) {
                ImGui::SameLine();
            }
            col = (col + 1) % columns;

            const char* label = ShapeName(shape);
            const bool selected = m_SelectedIndex < 0 && m_SelectedShape.has_value() && *m_SelectedShape == shape;

            ImGui::PushID(10000 + static_cast<int>(shape));
            if (ImGui::Selectable("##shape-tile", selected, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(tileW, tileH))) {
                m_SelectedIndex = -1;
                m_SelectedShape = shape;
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && m_OnSelectShape) {
                    m_OnSelectShape(shape);
                    m_Open = false;
                }
            }
            const ImVec2 rectMin = ImGui::GetItemRectMin();
            const ImVec2 rectMax = ImGui::GetItemRectMax();
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                ImGui::TextUnformatted(label);
                ImGui::TextDisabled("Built-in default shape");
                ImGui::EndTooltip();
            }

            ImDrawList* draw = ImGui::GetWindowDrawList();
            const ImVec2 boxMin(rectMin.x + 8.0f, rectMin.y + 6.0f);
            const ImVec2 boxMax(rectMin.x + 8.0f + m_TileSize, rectMin.y + 6.0f + m_TileSize);
            DrawShapePreview(draw, shape, boxMin, boxMax);

            if (selected) {
                draw->AddRect(rectMin, rectMax, IM_COL32(80, 185, 255, 255), 3.0f, 0, 2.0f);
            }

            const ImVec2 textSize = ImGui::CalcTextSize(label, nullptr, false, tileW - 8.0f);
            const float textW = std::min(textSize.x, tileW - 8.0f);
            const ImVec2 textPos(rectMin.x + (tileW - textW) * 0.5f, boxMax.y + 4.0f);
            draw->PushClipRect(ImVec2(rectMin.x + 4.0f, boxMax.y + 2.0f), ImVec2(rectMax.x - 4.0f, rectMax.y - 2.0f), true);
            draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), textPos, ImGui::GetColorU32(ImGuiCol_Text), label, nullptr, tileW - 8.0f);
            draw->PopClipRect();

            ImGui::PopID();
        }
    }

    if (!visibleSprites.empty()) {
        if (!visibleShapes.empty()) {
            ImGui::Spacing();
            ImGui::SeparatorText("Project Sprites");
        }
        int col = 0;
        for (const int idx : visibleSprites) {
            if (col > 0) {
                ImGui::SameLine();
            }
            col = (col + 1) % columns;

            const Entry& entry = m_Entries[static_cast<std::size_t>(idx)];
            const hyko::SpriteAsset* asset = m_Resources->Get(entry.handle);
            const std::string label = asset != nullptr ? asset->DisplayName() : entry.path.stem().string();
            const bool selected = idx == m_SelectedIndex;

            ImGui::PushID(idx);
            if (ImGui::Selectable("##tile", selected, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(tileW, tileH))) {
                m_SelectedIndex = idx;
                m_SelectedShape.reset();
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && m_OnSelect) {
                    m_OnSelect(entry.handle);
                    m_Open = false;
                }
            }
            if (ImGui::BeginPopupContextItem("SpriteTileContext")) {
                if (ImGui::MenuItem("Select") && m_OnSelect) {
                    m_OnSelect(entry.handle);
                    m_Open = false;
                }
                if (m_OnEditInSpriteEditor && ImGui::MenuItem("Edit in Sprite Editor")) {
                    m_OnEditInSpriteEditor(entry.path);
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Delete")) {
                    RequestDelete(entry.path, entry.handle);
                }
                ImGui::EndPopup();
            }
            const ImVec2 rectMin = ImGui::GetItemRectMin();
            const ImVec2 rectMax = ImGui::GetItemRectMax();
            if (ImGui::IsItemHovered() && asset != nullptr) {
                ImGui::BeginTooltip();
                ImGui::TextUnformatted(label.c_str());
                ImGui::TextDisabled("%s", entry.relative.c_str());
                ImGui::Text("%dx%d, %d frame(s)", asset->FrameWidth(), asset->FrameHeight(), asset->FrameCount());
                ImGui::EndTooltip();
            }

            ImDrawList* draw = ImGui::GetWindowDrawList();
            const ImVec2 boxMin(rectMin.x + 8.0f, rectMin.y + 6.0f);
            const ImVec2 boxMax(rectMin.x + 8.0f + m_TileSize, rectMin.y + 6.0f + m_TileSize);
            DrawSpriteThumbnail(draw, asset, boxMin, boxMax);

            if (selected) {
                draw->AddRect(rectMin, rectMax, IM_COL32(80, 185, 255, 255), 3.0f, 0, 2.0f);
            }

            const ImVec2 textSize = ImGui::CalcTextSize(label.c_str(), nullptr, false, tileW - 8.0f);
            const float textW = std::min(textSize.x, tileW - 8.0f);
            const ImVec2 textPos(rectMin.x + (tileW - textW) * 0.5f, boxMax.y + 4.0f);
            draw->PushClipRect(ImVec2(rectMin.x + 4.0f, boxMax.y + 2.0f), ImVec2(rectMax.x - 4.0f, rectMax.y - 2.0f), true);
            draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), textPos, ImGui::GetColorU32(ImGuiCol_Text), label.c_str(), nullptr, tileW - 8.0f);
            draw->PopClipRect();

            ImGui::PopID();
        }
    }
}

void SpritePicker::DrawInspector() {
    if (m_SelectedIndex < 0 && m_SelectedShape.has_value()) {
        const hyko::ShapeKind shape = *m_SelectedShape;
        ImGui::SeparatorText("Default Shape");
        ImGui::TextUnformatted(ShapeName(shape));
        ImGui::TextDisabled("Built-in procedural shape. Use Color on the Sprite component to tint it.");
        ImGui::Spacing();
        const float preview = std::min(120.0f, ImGui::GetContentRegionAvail().x);
        const ImVec2 cursor = ImGui::GetCursorScreenPos();
        ImGui::Dummy(ImVec2(preview, preview));
        DrawShapePreview(ImGui::GetWindowDrawList(), shape, cursor, ImVec2(cursor.x + preview, cursor.y + preview));
        ImGui::Spacing();
        if (ImGui::Button("Select", ImVec2(-FLT_MIN, 0.0f)) && m_OnSelectShape) {
            m_OnSelectShape(shape);
            m_Open = false;
        }
        return;
    }

    if (m_SelectedIndex < 0 || m_SelectedIndex >= static_cast<int>(m_Entries.size())) {
        ImGui::TextDisabled("Select a sprite or default shape to inspect or assign.");
        return;
    }

    const Entry& entry = m_Entries[static_cast<std::size_t>(m_SelectedIndex)];
    hyko::SpriteAsset* asset = m_Resources->Get(entry.handle);
    if (asset == nullptr) {
        ImGui::TextDisabled("Could not load sprite");
        return;
    }

    hyko::SpriteMetadata& meta = asset->Metadata();
    if (meta.displayName.empty() && !asset->Path().empty()) {
        meta.displayName = asset->Path().stem().string();
    }

    ImGui::SeparatorText("Metadata");
    bool metaChanged = false;
    char nameBuf[128];
    std::snprintf(nameBuf, sizeof(nameBuf), "%s", meta.displayName.c_str());
    const bool nameEmpty = meta.displayName.find_first_not_of(" \t\r\n") == std::string::npos;
    ImGui::TextUnformatted("Name *");
    if (nameEmpty) {
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.95f, 0.35f, 0.35f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputTextWithHint("##meta-name", "Required", nameBuf, sizeof(nameBuf))) {
        meta.displayName = nameBuf;
        metaChanged = true;
    }
    if (nameEmpty) {
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        ImGui::TextColored(ImVec4(0.95f, 0.40f, 0.40f, 1.0f), "Name is required");
    }

    std::string joinedTags;
    for (std::size_t i = 0; i < meta.tags.size(); ++i) {
        if (i > 0) {
            joinedTags += ", ";
        }
        joinedTags += meta.tags[i];
    }
    char tagsBuf[256];
    std::snprintf(tagsBuf, sizeof(tagsBuf), "%s", joinedTags.c_str());
    ImGui::TextUnformatted("Tags");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputTextWithHint("##meta-tags", "player, enemy, tile", tagsBuf, sizeof(tagsBuf))) {
        meta.tags.clear();
        std::string current;
        for (const char* p = tagsBuf; *p != '\0'; ++p) {
            if (*p == ',') {
                while (!current.empty() && current.front() == ' ') current.erase(current.begin());
                while (!current.empty() && current.back() == ' ') current.pop_back();
                if (!current.empty()) meta.tags.push_back(current);
                current.clear();
            } else {
                current.push_back(*p);
            }
        }
        while (!current.empty() && current.front() == ' ') current.erase(current.begin());
        while (!current.empty() && current.back() == ' ') current.pop_back();
        if (!current.empty()) meta.tags.push_back(current);
        metaChanged = true;
    }

    const char* filters[] = {"Nearest", "Linear"};
    int filterIdx = meta.filter == hyko::SpriteFilter::Linear ? 1 : 0;
    ImGui::TextUnformatted("Filter");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::Combo("##meta-filter", &filterIdx, filters, 2)) {
        meta.filter = filterIdx == 1 ? hyko::SpriteFilter::Linear : hyko::SpriteFilter::Nearest;
        asset->ApplyFilter();
        metaChanged = true;
    }

    char notesBuf[256];
    std::snprintf(notesBuf, sizeof(notesBuf), "%s", meta.notes.c_str());
    ImGui::TextUnformatted("Notes");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputTextWithHint("##meta-notes", "Optional notes", notesBuf, sizeof(notesBuf))) {
        meta.notes = notesBuf;
        metaChanged = true;
    }

    if (metaChanged && !nameEmpty) {
        asset->SaveMetadata();
    }

    ImGui::Separator();
    const float preview = std::min(120.0f, ImGui::GetContentRegionAvail().x);
    const ImVec2 cursor = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(preview, preview));
    DrawSpriteThumbnail(ImGui::GetWindowDrawList(), asset, cursor, ImVec2(cursor.x + preview, cursor.y + preview));

    ImGui::TextDisabled("%s", entry.relative.c_str());
    ImGui::Text("%dx%d px | %d frame(s) | %zu clip(s)",
        asset->FrameWidth(),
        asset->FrameHeight(),
        asset->FrameCount(),
        asset->Clips().size());

    ImGui::Spacing();
    if (ImGui::Button("Select", ImVec2(-FLT_MIN, 0.0f)) && m_OnSelect) {
        m_OnSelect(entry.handle);
        m_Open = false;
    }
    if (ImGui::Button("Edit in Sprite Editor", ImVec2(-FLT_MIN, 0.0f)) && m_OnEditInSpriteEditor) {
        m_OnEditInSpriteEditor(entry.path);
    }
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.60f, 0.18f, 0.18f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.74f, 0.22f, 0.22f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.50f, 0.14f, 0.14f, 1.0f));
    if (ImGui::Button("Delete Sprite", ImVec2(-FLT_MIN, 0.0f))) {
        RequestDelete(entry.path, entry.handle);
    }
    ImGui::PopStyleColor(3);
}
