#include "assets/MeshPicker.h"

#include "EditorUtil.h"
#include "tools/NativeFileDialog.h"

#include "hyko/Log.h"
#include "hyko/Mesh.h"

#include <nlohmann/json.hpp>

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>

namespace {

constexpr std::array<hyko::MeshPrimitive, 6> kDefaultPrimitives = {
    hyko::MeshPrimitive::Cube,
    hyko::MeshPrimitive::Sphere,
    hyko::MeshPrimitive::Plane,
    hyko::MeshPrimitive::Capsule,
    hyko::MeshPrimitive::Cylinder,
    hyko::MeshPrimitive::Torus,
};

const char* PrimitiveLabel(hyko::MeshPrimitive kind) {
    switch (kind) {
    case hyko::MeshPrimitive::Cube: return "Cube";
    case hyko::MeshPrimitive::Sphere: return "Sphere";
    case hyko::MeshPrimitive::Plane: return "Plane";
    case hyko::MeshPrimitive::Capsule: return "Capsule";
    case hyko::MeshPrimitive::Cylinder: return "Cylinder";
    case hyko::MeshPrimitive::Torus: return "Torus";
    }
    return "Cube";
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

bool InsideDirectory(const std::filesystem::path& path, const std::filesystem::path& root) {
    if (path.empty() || root.empty()) {
        return false;
    }
    std::error_code error;
    const std::filesystem::path relative = std::filesystem::relative(path, root, error);
    return !error && !relative.empty() && relative != "." && !PathEscapes(relative);
}

std::filesystem::path UniqueFile(const std::filesystem::path& directory, const std::filesystem::path& filename) {
    std::filesystem::path candidate = directory / filename;
    std::error_code error;
    const std::string stem = filename.stem().string();
    const std::string ext = filename.extension().string();
    for (int index = 2; std::filesystem::exists(candidate, error) && !error && index < 10000; ++index) {
        candidate = directory / (stem + " " + std::to_string(index) + ext);
    }
    return candidate;
}

void DrawModelThumbnail(ImDrawList* draw, const std::filesystem::path& path, const ImVec2& boxMin, const ImVec2& boxMax) {
    const ImU32 bg = ImGui::GetColorU32(ImVec4(0.16f, 0.17f, 0.20f, 1.0f));
    draw->AddRectFilled(boxMin, boxMax, bg, 3.0f);

    const float w = boxMax.x - boxMin.x;
    const float h = boxMax.y - boxMin.y;
    const ImVec2 center((boxMin.x + boxMax.x) * 0.5f, boxMin.y + h * 0.42f);
    const float r = std::max(8.0f, std::min(w, h) * 0.24f);

    const ImU32 accent = IM_COL32(90, 200, 210, 255);
    const ImU32 fillTop = IM_COL32(90, 200, 210, 85);
    const ImU32 fillLeft = IM_COL32(60, 145, 165, 95);
    const ImU32 fillRight = IM_COL32(45, 110, 130, 110);

    const ImVec2 top(center.x, center.y - r);
    const ImVec2 mid(center.x, center.y);
    const ImVec2 left(center.x - r * 0.88f, center.y - r * 0.48f);
    const ImVec2 right(center.x + r * 0.88f, center.y - r * 0.48f);
    const ImVec2 botLeft(center.x - r * 0.88f, center.y + r * 0.52f);
    const ImVec2 botRight(center.x + r * 0.88f, center.y + r * 0.52f);
    const ImVec2 bot(center.x, center.y + r);

    draw->AddQuadFilled(top, right, mid, left, fillTop);
    draw->AddQuadFilled(left, mid, bot, botLeft, fillLeft);
    draw->AddQuadFilled(mid, right, botRight, bot, fillRight);
    draw->AddQuad(top, right, mid, left, accent, 1.5f);
    draw->AddQuad(left, mid, bot, botLeft, accent, 1.5f);
    draw->AddQuad(mid, right, botRight, bot, accent, 1.5f);

    std::string badge = LowerExtension(path);
    if (!badge.empty() && badge[0] == '.') {
        badge.erase(badge.begin());
    }
    for (char& ch : badge) {
        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    }
    if (badge.empty()) {
        badge = "MESH";
    }
    const ImVec2 badgeSize = ImGui::CalcTextSize(badge.c_str());
    const float barH = 16.0f;
    const ImVec2 barMin(boxMin.x + 4.0f, boxMax.y - barH - 4.0f);
    const ImVec2 barMax(boxMax.x - 4.0f, boxMax.y - 4.0f);
    draw->AddRectFilled(barMin, barMax, IM_COL32(55, 145, 160, 220), 2.5f);
    draw->AddText(
        ImVec2((barMin.x + barMax.x - badgeSize.x) * 0.5f, barMin.y + (barH - badgeSize.y) * 0.5f),
        IM_COL32(245, 250, 255, 255),
        badge.c_str());
}

}  // namespace

void MeshPicker::DrawPrimitivePreview(
    ImDrawList* draw,
    hyko::MeshPrimitive primitive,
    const ImVec2& boxMin,
    const ImVec2& boxMax) {
    const ImU32 bg = ImGui::GetColorU32(ImVec4(0.16f, 0.17f, 0.20f, 1.0f));
    draw->AddRectFilled(boxMin, boxMax, bg, 3.0f);

    const float w = boxMax.x - boxMin.x;
    const float h = boxMax.y - boxMin.y;
    const ImVec2 center((boxMin.x + boxMax.x) * 0.5f, (boxMin.y + boxMax.y) * 0.5f);
    const float r = std::max(6.0f, std::min(w, h) * 0.30f);
    const ImU32 stroke = IM_COL32(150, 200, 255, 255);
    const ImU32 fill = IM_COL32(80, 140, 210, 80);

    switch (primitive) {
    case hyko::MeshPrimitive::Cube: {
        const ImVec2 top(center.x, center.y - r);
        const ImVec2 mid(center.x, center.y);
        const ImVec2 left(center.x - r * 0.88f, center.y - r * 0.48f);
        const ImVec2 right(center.x + r * 0.88f, center.y - r * 0.48f);
        const ImVec2 botLeft(center.x - r * 0.88f, center.y + r * 0.52f);
        const ImVec2 botRight(center.x + r * 0.88f, center.y + r * 0.52f);
        const ImVec2 bot(center.x, center.y + r);
        draw->AddQuadFilled(top, right, mid, left, IM_COL32(110, 175, 240, 95));
        draw->AddQuadFilled(left, mid, bot, botLeft, fill);
        draw->AddQuadFilled(mid, right, botRight, bot, IM_COL32(60, 105, 175, 95));
        draw->AddQuad(top, right, mid, left, stroke, 1.5f);
        draw->AddQuad(left, mid, bot, botLeft, stroke, 1.5f);
        draw->AddQuad(mid, right, botRight, bot, stroke, 1.5f);
        break;
    }
    case hyko::MeshPrimitive::Sphere:
        draw->AddCircleFilled(center, r, fill, 28);
        draw->AddCircle(center, r, stroke, 28, 1.5f);
        draw->AddEllipse(center, ImVec2(r, r * 0.35f), stroke, 0.0f, 24, 1.2f);
        draw->AddEllipse(center, ImVec2(r * 0.38f, r), stroke, 0.0f, 24, 1.2f);
        break;
    case hyko::MeshPrimitive::Plane: {
        const ImVec2 p0(center.x, center.y - r * 0.48f);
        const ImVec2 p1(center.x + r * 1.05f, center.y);
        const ImVec2 p2(center.x, center.y + r * 0.48f);
        const ImVec2 p3(center.x - r * 1.05f, center.y);
        draw->AddQuadFilled(p0, p1, p2, p3, fill);
        draw->AddQuad(p0, p1, p2, p3, stroke, 1.5f);
        break;
    }
    case hyko::MeshPrimitive::Capsule: {
        const float cr = r * 0.52f;
        const float half = r * 0.45f;
        draw->AddRectFilled(ImVec2(center.x - cr, center.y - half), ImVec2(center.x + cr, center.y + half), fill);
        draw->AddCircleFilled(ImVec2(center.x, center.y - half), cr, fill, 20);
        draw->AddCircleFilled(ImVec2(center.x, center.y + half), cr, fill, 20);
        draw->AddLine(ImVec2(center.x - cr, center.y - half), ImVec2(center.x - cr, center.y + half), stroke, 1.5f);
        draw->AddLine(ImVec2(center.x + cr, center.y - half), ImVec2(center.x + cr, center.y + half), stroke, 1.5f);
        draw->PathArcTo(ImVec2(center.x, center.y - half), cr, 3.1415926f, 6.2831853f, 16);
        draw->PathStroke(stroke, 0, 1.5f);
        draw->PathArcTo(ImVec2(center.x, center.y + half), cr, 0.0f, 3.1415926f, 16);
        draw->PathStroke(stroke, 0, 1.5f);
        break;
    }
    case hyko::MeshPrimitive::Cylinder: {
        const float rx = r * 0.72f;
        const float ry = r * 0.28f;
        const float half = r * 0.65f;
        draw->AddRectFilled(ImVec2(center.x - rx, center.y - half), ImVec2(center.x + rx, center.y + half), fill);
        draw->AddEllipseFilled(ImVec2(center.x, center.y - half), ImVec2(rx, ry), IM_COL32(110, 175, 240, 100), 0.0f, 24);
        draw->AddEllipseFilled(ImVec2(center.x, center.y + half), ImVec2(rx, ry), fill, 0.0f, 24);
        draw->AddLine(ImVec2(center.x - rx, center.y - half), ImVec2(center.x - rx, center.y + half), stroke, 1.5f);
        draw->AddLine(ImVec2(center.x + rx, center.y - half), ImVec2(center.x + rx, center.y + half), stroke, 1.5f);
        draw->AddEllipse(ImVec2(center.x, center.y - half), ImVec2(rx, ry), stroke, 0.0f, 24, 1.5f);
        draw->AddEllipse(ImVec2(center.x, center.y + half), ImVec2(rx, ry), stroke, 0.0f, 24, 1.5f);
        break;
    }
    case hyko::MeshPrimitive::Torus:
        draw->AddEllipseFilled(center, ImVec2(r, r * 0.62f), fill, 0.0f, 28);
        draw->AddEllipseFilled(center, ImVec2(r * 0.42f, r * 0.24f), bg, 0.0f, 20);
        draw->AddEllipse(center, ImVec2(r, r * 0.62f), stroke, 0.0f, 28, 1.5f);
        draw->AddEllipse(center, ImVec2(r * 0.42f, r * 0.24f), stroke, 0.0f, 20, 1.5f);
        break;
    }
}

MeshPicker::MeshPicker(hyko::ResourceManager& resources)
    : m_Resources(&resources) {}

void MeshPicker::SetProjectAssets(const std::filesystem::path& assetsRoot) {
    m_AssetsRoot = assetsRoot;
    m_Entries.clear();
    m_SelectedIndex = -1;
    m_SelectedPrimitive.reset();
}

void MeshPicker::SetOpen(bool open) {
    if (open && !m_Open) {
        OpenBrowse();
    } else {
        m_Open = open;
    }
}

void MeshPicker::OpenBrowse() {
    m_OnSelectModel = {};
    m_OnSelectPrimitive = {};
    m_OnClear = {};
    m_Search[0] = '\0';
    m_Open = true;
    Refresh();
    if (m_SelectedIndex < 0 && !m_SelectedPrimitive.has_value()) {
        if (!m_Entries.empty()) {
            m_SelectedIndex = 0;
        } else {
            m_SelectedPrimitive = hyko::MeshPrimitive::Cube;
        }
    }
}

void MeshPicker::Open(
    const std::filesystem::path& currentPath,
    std::optional<hyko::MeshPrimitive> currentPrimitive,
    std::function<void(const std::filesystem::path&, hyko::MeshHandle)> onSelectModel,
    std::function<void(hyko::MeshPrimitive)> onSelectPrimitive,
    std::function<void()> onClear) {
    m_OnSelectModel = std::move(onSelectModel);
    m_OnSelectPrimitive = std::move(onSelectPrimitive);
    m_OnClear = std::move(onClear);
    m_Search[0] = '\0';
    m_Open = true;
    Refresh();

    m_SelectedIndex = -1;
    m_SelectedPrimitive.reset();
    if (!currentPath.empty()) {
        for (int i = 0; i < static_cast<int>(m_Entries.size()); ++i) {
            if (SameFile(m_Entries[static_cast<std::size_t>(i)].path, currentPath)) {
                m_SelectedIndex = i;
                break;
            }
        }
    } else if (currentPrimitive.has_value()) {
        m_SelectedPrimitive = *currentPrimitive;
    }
    if (m_SelectedIndex < 0 && !m_SelectedPrimitive.has_value()) {
        if (!m_Entries.empty()) {
            m_SelectedIndex = 0;
        } else {
            m_SelectedPrimitive = hyko::MeshPrimitive::Cube;
        }
    }
}

void MeshPicker::Refresh() {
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
            if (it->is_regular_file(entryError) && !entryError && IsModelPath(it->path())) {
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
        entry.handle = m_Resources->LoadMesh(path);
        m_Entries.push_back(std::move(entry));
    }
    if (m_SelectedIndex >= static_cast<int>(m_Entries.size())) {
        m_SelectedIndex = m_Entries.empty() ? -1 : 0;
    }
}

std::filesystem::path MeshPicker::ImportModelFile(const std::filesystem::path& source) {
    if (source.empty() || m_AssetsRoot.empty()) {
        return {};
    }
    if (InsideDirectory(source, m_AssetsRoot)) {
        return source;
    }

    const std::filesystem::path modelsDir = m_AssetsRoot / "models";
    std::error_code error;
    std::filesystem::create_directories(modelsDir, error);
    if (error) {
        hyko::Error("Could not create {}: {}", modelsDir.generic_string(), error.message());
        return {};
    }

    const std::filesystem::path dest = UniqueFile(modelsDir, source.filename());
    std::filesystem::copy_file(source, dest, std::filesystem::copy_options::overwrite_existing, error);
    if (error) {
        hyko::Error("Could not import {}: {}", source.generic_string(), error.message());
        return {};
    }

    // For .gltf JSON files, also copy any relative sibling buffers and images referenced by URI.
    if (LowerExtension(source) == ".gltf") {
        std::ifstream in(source);
        nlohmann::json doc;
        try {
            doc = nlohmann::json::parse(in);
        } catch (const nlohmann::json::exception&) {
            doc = nlohmann::json::object();
        }
        const auto copyUri = [&](const std::string& uri) {
            if (uri.empty() || uri.rfind("data:", 0) == 0 || uri.find("://") != std::string::npos) {
                return;
            }
            const std::filesystem::path rel(uri);
            if (rel.is_absolute() || PathEscapes(rel)) {
                return;
            }
            const std::filesystem::path srcDep = source.parent_path() / rel;
            const std::filesystem::path dstDep = dest.parent_path() / rel;
            std::error_code depError;
            if (!std::filesystem::is_regular_file(srcDep, depError) || depError) {
                return;
            }
            if (dstDep.has_parent_path()) {
                std::filesystem::create_directories(dstDep.parent_path(), depError);
            }
            std::filesystem::copy_file(srcDep, dstDep, std::filesystem::copy_options::overwrite_existing, depError);
        };
        if (doc.contains("buffers") && doc["buffers"].is_array()) {
            for (const nlohmann::json& buf : doc["buffers"]) {
                if (buf.is_object() && buf.contains("uri") && buf["uri"].is_string()) {
                    copyUri(buf["uri"].get<std::string>());
                }
            }
        }
        if (doc.contains("images") && doc["images"].is_array()) {
            for (const nlohmann::json& img : doc["images"]) {
                if (img.is_object() && img.contains("uri") && img["uri"].is_string()) {
                    copyUri(img["uri"].get<std::string>());
                }
            }
        }
    }

    hyko::Info("Imported model {}", dest.generic_string());
    return dest;
}

void MeshPicker::ServiceDialogs() {
    if (!m_RequestImport) {
        return;
    }
    m_RequestImport = false;
    if (m_AssetsRoot.empty()) {
        hyko::Warn("Open a project before importing a model");
        return;
    }

    const std::filesystem::path startDir = m_AssetsRoot / "models";
    std::error_code error;
    std::filesystem::create_directories(startDir, error);
    const std::optional<std::filesystem::path> chosen = hyko::OpenNativeFile(
        {{"glTF Model (*.gltf;*.glb)", "*.gltf;*.glb"}},
        startDir);
    if (!chosen) {
        return;
    }
    const std::filesystem::path imported = ImportModelFile(*chosen);
    if (imported.empty()) {
        return;
    }
    Refresh();
    m_SelectedIndex = -1;
    m_SelectedPrimitive.reset();
    for (int i = 0; i < static_cast<int>(m_Entries.size()); ++i) {
        if (SameFile(m_Entries[static_cast<std::size_t>(i)].path, imported)) {
            m_SelectedIndex = i;
            break;
        }
    }
}

void MeshPicker::RequestDelete(const std::filesystem::path& path, hyko::MeshHandle handle) {
    m_PendingDeletePath = path;
    m_PendingDeleteHandle = handle;
    m_OpenDeletePopup = true;
}

void MeshPicker::DrawDeletePopup() {
    if (m_OpenDeletePopup) {
        ImGui::OpenPopup("Delete Mesh###HykoDeleteMeshPicker");
        m_OpenDeletePopup = false;
    }
    if (!ImGui::BeginPopupModal("Delete Mesh###HykoDeleteMeshPicker", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    const std::string filename = m_PendingDeletePath.filename().string();
    ImGui::Text("Delete '%s' from disk?", filename.c_str());
    ImGui::TextDisabled("This removes the model file from your project and cannot be undone.");
    ImGui::Spacing();
    if (ImGui::Button("Delete", ImVec2(110.0f, 0.0f))) {
        const std::filesystem::path target = m_PendingDeletePath;
        const hyko::MeshHandle handle = m_PendingDeleteHandle;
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
            hyko::Info("Deleted mesh {}", target.generic_string());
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

void MeshPicker::Draw() {
    if (!m_Open) {
        return;
    }

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + 170.0f, viewport->Pos.y + 110.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(860.0f, 560.0f), ImGuiCond_FirstUseEver);
    const char* title = (m_OnSelectModel || m_OnSelectPrimitive)
        ? "Select Mesh###HykoMeshPicker"
        : "Mesh Browser###HykoMeshPicker";
    if (!ImGui::Begin(title, &m_Open, ImGuiWindowFlags_NoDocking)) {
        ImGui::End();
        return;
    }

    ImGui::SetNextItemWidth(240.0f);
    ImGui::InputTextWithHint("##mesh-search", "Search name or path...", m_Search, sizeof(m_Search));
    ImGui::SameLine();
    if (ImGui::Button("Refresh")) {
        Refresh();
    }
    ImGui::SameLine();
    if (ImGui::Button("Import Model...")) {
        m_RequestImport = true;
    }
    if (m_OnClear) {
        ImGui::SameLine();
        if (ImGui::Button("Clear Model")) {
            m_OnClear();
            m_Open = false;
            ImGui::End();
            return;
        }
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(110.0f);
    ImGui::SliderFloat("Size", &m_TileSize, 56.0f, 140.0f, "%.0f");

    const std::string query = LowerCopy(m_Search);
    std::vector<hyko::MeshPrimitive> visiblePrimitives;
    for (const hyko::MeshPrimitive kind : kDefaultPrimitives) {
        const std::string name = LowerCopy(PrimitiveLabel(kind));
        if (query.empty() || name.find(query) != std::string::npos || std::string("primitive").find(query) != std::string::npos) {
            visiblePrimitives.push_back(kind);
        }
    }

    std::vector<int> visibleModels;
    visibleModels.reserve(m_Entries.size());
    for (int i = 0; i < static_cast<int>(m_Entries.size()); ++i) {
        const Entry& entry = m_Entries[static_cast<std::size_t>(i)];
        const std::string stem = entry.path.stem().string();
        if (!query.empty() &&
            LowerCopy(stem).find(query) == std::string::npos &&
            LowerCopy(entry.relative).find(query) == std::string::npos) {
            continue;
        }
        visibleModels.push_back(i);
    }

    ImGui::Separator();

    const float inspectorWidth = 260.0f;
    ImGui::BeginChild("MeshPickerGrid", ImVec2(-inspectorWidth - 8.0f, 0.0f), ImGuiChildFlags_Borders);
    DrawGrid(visiblePrimitives, visibleModels);
    ImGui::EndChild();

    ImGui::SameLine();

    ImGui::BeginChild("MeshPickerInspector", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders);
    DrawInspector();
    ImGui::EndChild();

    DrawDeletePopup();

    ImGui::End();
}

void MeshPicker::DrawGrid(
    const std::vector<hyko::MeshPrimitive>& visiblePrimitives,
    const std::vector<int>& visibleModels) {
    if (visiblePrimitives.empty() && visibleModels.empty()) {
        ImGui::TextDisabled("No matching meshes");
        return;
    }

    const float tileW = m_TileSize + 16.0f;
    const float tileH = m_TileSize + 36.0f;
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float avail = ImGui::GetContentRegionAvail().x;
    const int columns = std::max(1, static_cast<int>((avail + spacing) / (tileW + spacing)));

    if (!visiblePrimitives.empty()) {
        ImGui::SeparatorText("Default Primitives");
        int col = 0;
        for (const hyko::MeshPrimitive kind : visiblePrimitives) {
            if (col > 0) {
                ImGui::SameLine();
            }
            col = (col + 1) % columns;

            const char* label = PrimitiveLabel(kind);
            const bool selected = m_SelectedIndex < 0 && m_SelectedPrimitive.has_value() && *m_SelectedPrimitive == kind;

            ImGui::PushID(20000 + static_cast<int>(kind));
            if (ImGui::Selectable("##prim-tile", selected, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(tileW, tileH))) {
                m_SelectedIndex = -1;
                m_SelectedPrimitive = kind;
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && m_OnSelectPrimitive) {
                    m_OnSelectPrimitive(kind);
                    m_Open = false;
                }
            }
            const ImVec2 rectMin = ImGui::GetItemRectMin();
            const ImVec2 rectMax = ImGui::GetItemRectMax();
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                ImGui::TextUnformatted(label);
                ImGui::TextDisabled("Built-in 3D primitive");
                ImGui::EndTooltip();
            }

            ImDrawList* draw = ImGui::GetWindowDrawList();
            const ImVec2 boxMin(rectMin.x + 8.0f, rectMin.y + 6.0f);
            const ImVec2 boxMax(rectMin.x + 8.0f + m_TileSize, rectMin.y + 6.0f + m_TileSize);
            DrawPrimitivePreview(draw, kind, boxMin, boxMax);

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

    ImGui::Spacing();
    ImGui::SeparatorText("Project Meshes (.gltf / .glb)");
    if (visibleModels.empty()) {
        ImGui::TextDisabled(
            m_Entries.empty()
                ? "No .gltf or .glb files in assets/. Click 'Import Model...' to add one."
                : "No matching project meshes");
        return;
    }

    int col = 0;
    for (const int idx : visibleModels) {
        if (col > 0) {
            ImGui::SameLine();
        }
        col = (col + 1) % columns;

        const Entry& entry = m_Entries[static_cast<std::size_t>(idx)];
        const hyko::Mesh* mesh = m_Resources != nullptr ? m_Resources->Get(entry.handle) : nullptr;
        const std::string label = entry.path.stem().string();
        const bool selected = idx == m_SelectedIndex;

        ImGui::PushID(idx);
        if (ImGui::Selectable("##model-tile", selected, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(tileW, tileH))) {
            m_SelectedIndex = idx;
            m_SelectedPrimitive.reset();
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && m_OnSelectModel) {
                m_OnSelectModel(entry.path, entry.handle);
                m_Open = false;
            }
        }
        if (ImGui::BeginPopupContextItem("MeshTileContext")) {
            if (m_OnSelectModel && ImGui::MenuItem("Select")) {
                m_OnSelectModel(entry.path, entry.handle);
                m_Open = false;
            }
            if (ImGui::MenuItem("Delete")) {
                RequestDelete(entry.path, entry.handle);
            }
            ImGui::EndPopup();
        }
        const ImVec2 rectMin = ImGui::GetItemRectMin();
        const ImVec2 rectMax = ImGui::GetItemRectMax();
        if (ImGui::IsItemHovered()) {
            ImGui::BeginTooltip();
            ImGui::TextUnformatted(label.c_str());
            ImGui::TextDisabled("%s", entry.relative.c_str());
            if (mesh != nullptr) {
                ImGui::Text("%u triangle(s)", mesh->IndexCount() / 3u);
                if (!mesh->GetSkeleton().empty()) {
                    ImGui::Text("%zu joint(s), %zu clip(s)",
                        mesh->GetSkeleton().joints.size(),
                        mesh->GetSkeleton().clips.size());
                }
            }
            ImGui::EndTooltip();
        }

        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 boxMin(rectMin.x + 8.0f, rectMin.y + 6.0f);
        const ImVec2 boxMax(rectMin.x + 8.0f + m_TileSize, rectMin.y + 6.0f + m_TileSize);
        DrawModelThumbnail(draw, entry.path, boxMin, boxMax);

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

void MeshPicker::DrawInspector() {
    if (m_SelectedIndex < 0 && m_SelectedPrimitive.has_value()) {
        const hyko::MeshPrimitive kind = *m_SelectedPrimitive;
        ImGui::SeparatorText("Default Primitive");
        ImGui::TextUnformatted(PrimitiveLabel(kind));
        ImGui::TextDisabled("Built-in 3D geometry");
        ImGui::Spacing();
        const float preview = std::min(120.0f, ImGui::GetContentRegionAvail().x);
        const ImVec2 cursor = ImGui::GetCursorScreenPos();
        ImGui::Dummy(ImVec2(preview, preview));
        DrawPrimitivePreview(ImGui::GetWindowDrawList(), kind, cursor, ImVec2(cursor.x + preview, cursor.y + preview));

        if (m_Resources != nullptr) {
            if (const hyko::Mesh* mesh = m_Resources->Get(m_Resources->Primitive(kind))) {
                const glm::vec3 size = mesh->Bounds().max - mesh->Bounds().min;
                ImGui::Text("%u triangle(s)", mesh->IndexCount() / 3u);
                ImGui::Text("Size: %.2f x %.2f x %.2f", size.x, size.y, size.z);
            }
        }
        ImGui::Spacing();
        if (m_OnSelectPrimitive && ImGui::Button("Select", ImVec2(-FLT_MIN, 0.0f))) {
            m_OnSelectPrimitive(kind);
            m_Open = false;
        }
        return;
    }

    if (m_SelectedIndex < 0 || m_SelectedIndex >= static_cast<int>(m_Entries.size())) {
        ImGui::TextDisabled("Select a mesh or import a .gltf/.glb model.");
        return;
    }

    const Entry& entry = m_Entries[static_cast<std::size_t>(m_SelectedIndex)];
    const hyko::Mesh* mesh = m_Resources != nullptr ? m_Resources->Get(entry.handle) : nullptr;

    ImGui::SeparatorText("Model");
    ImGui::TextWrapped("%s", entry.path.stem().string().c_str());
    ImGui::TextDisabled("%s", entry.relative.c_str());

    ImGui::Spacing();
    const float preview = std::min(120.0f, ImGui::GetContentRegionAvail().x);
    const ImVec2 cursor = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(preview, preview));
    DrawModelThumbnail(ImGui::GetWindowDrawList(), entry.path, cursor, ImVec2(cursor.x + preview, cursor.y + preview));

    if (mesh != nullptr) {
        const glm::vec3 size = mesh->Bounds().max - mesh->Bounds().min;
        ImGui::Text("%u triangle(s)", mesh->IndexCount() / 3u);
        ImGui::Text("Bounds: %.2f x %.2f x %.2f", size.x, size.y, size.z);
        const hyko::Skeleton& skeleton = mesh->GetSkeleton();
        if (!skeleton.empty()) {
            ImGui::SeparatorText("Rig");
            ImGui::Text("%zu joint(s) | %zu clip(s)", skeleton.joints.size(), skeleton.clips.size());
            for (const hyko::SkeletalClip& clip : skeleton.clips) {
                ImGui::BulletText("%s (%.2fs)", clip.name.c_str(), clip.duration);
            }
        }
    } else {
        ImGui::TextColored(ImVec4(0.95f, 0.45f, 0.40f, 1.0f), "Could not load mesh");
    }

    ImGui::Spacing();
    if (m_OnSelectModel && mesh != nullptr && ImGui::Button("Select", ImVec2(-FLT_MIN, 0.0f))) {
        m_OnSelectModel(entry.path, entry.handle);
        m_Open = false;
    }
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.60f, 0.18f, 0.18f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.74f, 0.22f, 0.22f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.50f, 0.14f, 0.14f, 1.0f));
    if (ImGui::Button("Delete Mesh", ImVec2(-FLT_MIN, 0.0f))) {
        RequestDelete(entry.path, entry.handle);
    }
    ImGui::PopStyleColor(3);
}
