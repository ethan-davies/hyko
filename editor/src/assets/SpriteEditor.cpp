#include "assets/SpriteEditor.h"

#include "tools/NativeFileDialog.h"

#include "hyko/Log.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>

#include <glm/vec4.hpp>

namespace {

std::string LowerExtension(const std::filesystem::path& path) {
    std::string extension = path.extension().string();
    for (char& character : extension) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return extension;
}

bool IsPngPath(const std::filesystem::path& path) {
    return LowerExtension(path) == ".png";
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

std::filesystem::path WithPngExtension(std::filesystem::path path) {
    if (LowerExtension(path) != ".png") {
        path.replace_extension(".png");
    }
    return path;
}

float CanvasScale(int frameWidth, int frameHeight, int zoom) {
    const int longest = std::max(1, std::max(frameWidth, frameHeight));
    const float fitted = 256.0f / static_cast<float>(longest);
    const float factor = static_cast<float>(std::max(zoom, 1)) / 16.0f;
    return std::max(fitted * factor, 0.05f);
}

void AddNearestImage(ImDrawList* drawList, ImTextureID texture, ImVec2 min, ImVec2 max, ImVec2 uv0, ImVec2 uv1, ImU32 tint = IM_COL32_WHITE) {
    const ImDrawCallback nearest = ImGui::GetPlatformIO().DrawCallback_SetSamplerNearest;
    const ImDrawCallback linear = ImGui::GetPlatformIO().DrawCallback_SetSamplerLinear;
    if (nearest != nullptr) {
        drawList->AddCallback(nearest, nullptr);
    }
    drawList->AddImage(texture, min, max, uv0, uv1, tint);
    if (linear != nullptr) {
        drawList->AddCallback(linear, nullptr);
    }
}

void PlotLine(int x0, int y0, int x1, int y1, const auto& plot) {
    const int deltaX = std::abs(x1 - x0);
    const int stepX = x0 < x1 ? 1 : -1;
    const int deltaY = -std::abs(y1 - y0);
    const int stepY = y0 < y1 ? 1 : -1;
    int error = deltaX + deltaY;
    for (;;) {
        plot(x0, y0);
        if (x0 == x1 && y0 == y1) {
            break;
        }
        const int doubled = error * 2;
        if (doubled >= deltaY) {
            error += deltaY;
            x0 += stepX;
        }
        if (doubled <= deltaX) {
            error += deltaX;
            y0 += stepY;
        }
    }
}

bool EllipseInside(int x, int y, int minX, int minY, int maxX, int maxY) {
    const float centerX = (static_cast<float>(minX) + static_cast<float>(maxX)) * 0.5f;
    const float centerY = (static_cast<float>(minY) + static_cast<float>(maxY)) * 0.5f;
    const float radiusX = std::max(0.5f, (static_cast<float>(maxX) - static_cast<float>(minX)) * 0.5f + 0.5f);
    const float radiusY = std::max(0.5f, (static_cast<float>(maxY) - static_cast<float>(minY)) * 0.5f + 0.5f);
    const float nx = (static_cast<float>(x) - centerX) / radiusX;
    const float ny = (static_cast<float>(y) - centerY) / radiusY;
    return nx * nx + ny * ny <= 1.0f;
}

void PlotEllipse(int x0, int y0, int x1, int y1, bool filled, const auto& plot) {
    const int minX = std::min(x0, x1);
    const int maxX = std::max(x0, x1);
    const int minY = std::min(y0, y1);
    const int maxY = std::max(y0, y1);
    for (int y = minY; y <= maxY; ++y) {
        for (int x = minX; x <= maxX; ++x) {
            if (!EllipseInside(x, y, minX, minY, maxX, maxY)) {
                continue;
            }
            if (!filled) {
                const bool edge = x == minX || y == minY || x == maxX || y == maxY ||
                    !EllipseInside(x - 1, y, minX, minY, maxX, maxY) ||
                    !EllipseInside(x + 1, y, minX, minY, maxX, maxY) ||
                    !EllipseInside(x, y - 1, minX, minY, maxX, maxY) ||
                    !EllipseInside(x, y + 1, minX, minY, maxX, maxY);
                if (!edge) {
                    continue;
                }
            }
            plot(x, y);
        }
    }
}

const glm::vec4 kDefaultSwatches[] = {
    {0.00f, 0.00f, 0.00f, 1.0f},
    {1.00f, 1.00f, 1.00f, 1.0f},
    {0.45f, 0.45f, 0.48f, 1.0f},
    {0.85f, 0.16f, 0.18f, 1.0f},
    {0.95f, 0.55f, 0.15f, 1.0f},
    {0.95f, 0.85f, 0.20f, 1.0f},
    {0.30f, 0.75f, 0.30f, 1.0f},
    {0.10f, 0.45f, 0.25f, 1.0f},
    {0.20f, 0.55f, 0.95f, 1.0f},
    {0.12f, 0.22f, 0.55f, 1.0f},
    {0.55f, 0.30f, 0.85f, 1.0f},
    {0.90f, 0.40f, 0.70f, 1.0f},
    {0.55f, 0.35f, 0.20f, 1.0f},
    {0.95f, 0.85f, 0.70f, 1.0f},
    {0.15f, 0.75f, 0.75f, 1.0f},
    {0.00f, 0.00f, 0.00f, 0.0f},
};

void AddPixelSquare(ImDrawList* drawList, ImVec2 min, ImVec2 max, ImU32 color) {
    min.x = std::floor(min.x);
    min.y = std::floor(min.y);
    max.x = std::ceil(max.x);
    max.y = std::ceil(max.y);
    if (max.x <= min.x || max.y <= min.y) {
        return;
    }
    drawList->AddRectFilled(min, max, color);
}

bool ToPixel(float local, float zoom, int& pixel) {
    if (!(zoom > 0.0f) || !std::isfinite(local)) {
        return false;
    }
    const double scaled = static_cast<double>(local) / static_cast<double>(zoom);
    if (!std::isfinite(scaled) || scaled < static_cast<double>(INT_MIN) || scaled > static_cast<double>(INT_MAX)) {
        return false;
    }
    pixel = static_cast<int>(scaled);
    return true;
}

std::uint8_t Channel(float value) {
    return static_cast<std::uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f);
}

}  // namespace

SpriteEditor::SpriteEditor(hyko::ResourceManager& resources)
    : m_Resources(&resources) {}

hyko::SpriteAsset* SpriteEditor::Sprite() {
    return m_Resources->Get(m_Sprite);
}

const hyko::SpriteAsset* SpriteEditor::Sprite() const {
    return m_Resources->Get(m_Sprite);
}

void SpriteEditor::DropUnsaved() {
    hyko::SpriteAsset* sprite = Sprite();
    if (sprite != nullptr && sprite->Path().empty()) {
        m_Resources->Unload(m_Sprite);
        m_Sprite = {};
        m_Undo.clear();
        m_Redo.clear();
    }
}

bool SpriteEditor::Dirty() const {
    return Sprite() != nullptr && Sprite()->Revision() != m_SavedRevision;
}

bool SpriteEditor::HasUnsavedChanges() const {
    return Dirty();
}

void SpriteEditor::NoteReloaded(hyko::SpriteHandle handle) {
    if (handle != m_Sprite || Sprite() == nullptr) {
        return;
    }
    m_Undo.clear();
    m_Redo.clear();
    m_SavedRevision = Sprite()->Revision();
    m_EditWidth = Sprite()->FrameWidth();
    m_EditHeight = Sprite()->FrameHeight();
    ClampFrame();
}

void SpriteEditor::NoteDeleted(const std::filesystem::path& path) {
    if (path.empty()) {
        return;
    }
    if (Sprite() != nullptr && SameFile(Sprite()->Path(), path)) {
        m_Sprite = {};
        m_SavedRevision = 0;
        m_Undo.clear();
        m_Redo.clear();
        m_Frame = 0;
        m_SelectedClip = 0;
    }
}

void SpriteEditor::RequestDelete(const std::filesystem::path& path) {
    if (path.empty()) {
        return;
    }
    m_PendingDelete = path;
    m_OpenDeletePrompt = true;
}

void SpriteEditor::ConfirmClose(std::function<void()> then) {
    if (!Dirty()) {
        if (then) {
            then();
        }
        return;
    }
    m_Open = true;
    m_OnResolved = std::move(then);
    m_Prompt = Prompt::Close;
    m_OpenPrompt = true;
}

void SpriteEditor::Finish(Prompt prompt) {
    RunPrompt(prompt);
    if (prompt == Prompt::Close && m_OnResolved) {
        std::function<void()> resolved = std::move(m_OnResolved);
        m_OnResolved = nullptr;
        resolved();
    }
}

void SpriteEditor::PushUndo() {
    if (Sprite() == nullptr) {
        return;
    }
    m_Redo.clear();
    m_Undo.push_back(Sprite()->Capture());
    if (m_Undo.size() > kUndoLimit) {
        m_Undo.erase(m_Undo.begin());
    }
    Sprite()->Touch();
}

void SpriteEditor::ClampFrame() {
    if (Sprite() == nullptr || Sprite()->FrameCount() <= 0) {
        m_Frame = 0;
        return;
    }
    m_Frame = std::clamp(m_Frame, 0, Sprite()->FrameCount() - 1);
    if (m_SelectedClip >= static_cast<int>(Sprite()->Clips().size())) {
        m_SelectedClip = 0;
    }
}

void SpriteEditor::Undo() {
    if (Sprite() == nullptr || m_Undo.empty()) {
        return;
    }
    m_Redo.push_back(Sprite()->Capture());
    Sprite()->Restore(m_Undo.back());
    m_Undo.pop_back();
    ClampFrame();
}

void SpriteEditor::Redo() {
    if (Sprite() == nullptr || m_Redo.empty()) {
        return;
    }
    m_Undo.push_back(Sprite()->Capture());
    Sprite()->Restore(m_Redo.back());
    m_Redo.pop_back();
    ClampFrame();
}

bool SpriteEditor::Write(const std::filesystem::path& path) {
    if (Sprite() == nullptr) {
        return false;
    }
    if (Sprite()->Metadata().displayName.find_first_not_of(" \t\r\n") == std::string::npos) {
        hyko::Warn("Enter a sprite name in Metadata before saving.");
        return false;
    }
    if (!Sprite()->Save(path)) {
        return false;
    }
    const std::filesystem::path saved = Sprite()->Path();
    m_Resources->BindSprite(m_Sprite, saved);
    m_SavedRevision = Sprite()->Revision();
    hyko::Info("Saved {}", saved.generic_string());
    return true;
}

bool SpriteEditor::Save() {
    if (Sprite() == nullptr) {
        return false;
    }
    if (Sprite()->Path().empty()) {
        BeginBrowse(Browse::Save);
        return false;
    }
    return Write(Sprite()->Path());
}

void SpriteEditor::NewSprite() {
    DropUnsaved();
    m_Sprite = m_Resources->CreateSprite(16, 16);
    if (Sprite() != nullptr) {
        Sprite()->Metadata().displayName = "New Sprite";
    }
    m_SavedRevision = 0;
    m_Frame = 0;
    m_SelectedClip = 0;
    m_PreviewFrame = 0;
    m_PreviewTime = 0.0f;
    m_Undo.clear();
    m_Redo.clear();
    m_EditWidth = 16;
    m_EditHeight = 16;
    m_Open = true;
}

void SpriteEditor::Load(const std::filesystem::path& path) {
    const hyko::SpriteHandle sprite = m_Resources->LoadSprite(path);
    if (sprite.IsNull()) {
        return;
    }
    if (m_Sprite != sprite) {
        DropUnsaved();
        m_Sprite = sprite;
        m_Undo.clear();
        m_Redo.clear();
        m_Frame = 0;
        m_SelectedClip = 0;
        m_PreviewFrame = 0;
        m_PreviewTime = 0.0f;
    }
    m_SavedRevision = Sprite()->Revision();
    m_EditWidth = Sprite()->FrameWidth();
    m_EditHeight = Sprite()->FrameHeight();
    m_Open = true;
}

void SpriteEditor::DiscardEdits() {
    if (Sprite() != nullptr && !Sprite()->Path().empty()) {
        Sprite()->Reload();
    }
    m_Undo.clear();
    m_Redo.clear();
    if (Sprite() != nullptr) {
        m_SavedRevision = Sprite()->Revision();
    }
}

void SpriteEditor::OpenFile(const std::filesystem::path& path) {
    m_Open = true;
    if (Sprite() != nullptr && SameFile(Sprite()->Path(), path)) {
        return;
    }
    if (Dirty()) {
        m_Prompt = Prompt::OpenFile;
        m_PendingPath = path;
        m_OpenPrompt = true;
        return;
    }
    Load(path);
}

std::string SpriteEditor::UniqueClipName() const {
    auto taken = [this](const std::string& name) {
        return Sprite() != nullptr && Sprite()->FindClip(name) != nullptr;
    };
    if (!taken("Animation")) {
        return "Animation";
    }
    for (int index = 2;; ++index) {
        const std::string name = "Animation " + std::to_string(index);
        if (!taken(name)) {
            return name;
        }
    }
}

void SpriteEditor::SetProjectAssets(const std::filesystem::path& assets) {
    m_AssetsRoot = assets;
}

void SpriteEditor::BeginBrowse(Browse browse) {
    m_Browse = browse;
    m_RequestDialog = true;
    if (Sprite() != nullptr && !Sprite()->Path().empty()) {
        m_BrowserDir = Sprite()->Path().parent_path();
    } else if (!m_AssetsRoot.empty()) {
        m_BrowserDir = m_AssetsRoot / "sprites";
    } else {
        std::error_code currentError;
        m_BrowserDir = std::filesystem::current_path(currentError);
    }
    std::error_code error;
    std::filesystem::create_directories(m_BrowserDir, error);
    if (browse == Browse::Save) {
        const std::string name = (Sprite() != nullptr && !Sprite()->Path().empty())
            ? Sprite()->Path().filename().string()
            : std::string("sprite.png");
        std::snprintf(m_FileName, sizeof(m_FileName), "%s", name.c_str());
    }
}

void SpriteEditor::RunPrompt(Prompt prompt) {
    if (prompt == Prompt::NewSprite) {
        NewSprite();
        return;
    }
    if (prompt == Prompt::Open) {
        BeginBrowse(Browse::Open);
        return;
    }
    if (prompt == Prompt::OpenFile) {
        Load(m_PendingPath);
        return;
    }
    if (prompt == Prompt::Close) {
        DropUnsaved();
        m_Open = false;
    }
}

void SpriteEditor::Draw() {
    m_Focused = false;
    const bool wasOpen = m_Open;
    if (m_Open) {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + 80.0f, viewport->Pos.y + 80.0f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(980.0f, 680.0f), ImGuiCond_FirstUseEver);
        ImGui::Begin("Sprite Editor###HykoSpriteEditor", &m_Open, ImGuiWindowFlags_NoDocking);
        DrawDocument();
        m_Focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
        ImGui::End();
    }
    if (wasOpen && !m_Open && Dirty()) {
        m_Open = true;
        m_Prompt = Prompt::Close;
        m_OpenPrompt = true;
    }
    DrawPrompt();
    DrawDeletePrompt();
}

void SpriteEditor::ServiceDialogs() {
    if (!m_RequestDialog || m_Browse == Browse::None) {
        return;
    }
    m_RequestDialog = false;
    const Browse browse = m_Browse;
    m_Browse = Browse::None;

    std::optional<std::filesystem::path> chosen;
    if (browse == Browse::Save) {
        chosen = hyko::SaveNativeFile({{"PNG image", "*.png"}}, m_BrowserDir, m_FileName);
    } else if (browse == Browse::Import) {
        chosen = hyko::OpenNativeFile(
            {{"Image", "*.png;*.jpg;*.jpeg;*.bmp"}},
            m_BrowserDir);
    } else {
        chosen = hyko::OpenNativeFile({{"PNG image", "*.png"}, {"Sprite", "*.sprite"}}, m_BrowserDir);
    }
    if (!chosen) {
        m_AfterSave = Prompt::None;
        m_OnResolved = nullptr;
        return;
    }

    if (browse == Browse::Open) {
        Load(*chosen);
        m_AfterSave = Prompt::None;
        return;
    }
    if (browse == Browse::Import && Sprite() != nullptr) {
        PushUndo();
        if (!Sprite()->ImportImage(*chosen, m_EditWidth, m_EditHeight)) {
            if (!m_Undo.empty()) {
                Sprite()->Restore(m_Undo.back());
                m_Undo.pop_back();
            }
        } else {
            m_Frame = 0;
            m_EditingSize = false;
            m_EditWidth = Sprite()->FrameWidth();
            m_EditHeight = Sprite()->FrameHeight();
        }
        return;
    }
    if (browse == Browse::Save && Write(WithPngExtension(*chosen))) {
        const Prompt follow = m_AfterSave;
        m_AfterSave = Prompt::None;
        if (follow != Prompt::None) {
            Finish(follow);
        }
    }
}

void SpriteEditor::DrawSpriteList() {
    const std::filesystem::path root = m_AssetsRoot;
    std::vector<std::filesystem::path> sprites;
    std::vector<std::filesystem::path> folders;
    std::error_code rootError;
    if (std::filesystem::exists(root, rootError) && !rootError) {
        folders.push_back(root);
    }
    while (!folders.empty()) {
        const std::filesystem::path folder = folders.back();
        folders.pop_back();
        std::error_code error;
        for (std::filesystem::directory_iterator it(folder, std::filesystem::directory_options::skip_permission_denied, error), end;
             !error && it != end;
             it.increment(error)) {
            std::error_code fileError;
            if (it->is_directory(fileError) && !fileError) {
                folders.push_back(it->path());
                continue;
            }
            if (it->is_regular_file(fileError) && !fileError && IsPngPath(it->path())) {
                sprites.push_back(it->path());
            }
        }
    }
    std::sort(sprites.begin(), sprites.end(), [](const std::filesystem::path& a, const std::filesystem::path& b) {
        return a.generic_string() < b.generic_string();
    });

    ImGui::TextUnformatted("Sprites");
    ImGui::BeginChild("SpriteFiles", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders);
    if (root.empty()) {
        ImGui::TextDisabled("Open a project to see sprites");
    } else if (sprites.empty()) {
        ImGui::TextDisabled("No PNG sprites yet");
    }
    for (const std::filesystem::path& path : sprites) {
        std::error_code relativeError;
        const std::filesystem::path relative = std::filesystem::relative(path, root, relativeError);
        const std::string label = (!relativeError && !relative.empty()) ? relative.generic_string() : path.filename().generic_string();
        const bool selected = Sprite() != nullptr && SameFile(Sprite()->Path(), path);
        ImGui::PushID(path.generic_string().c_str());
        if (ImGui::Selectable(label.c_str(), selected)) {
            OpenFile(path);
        }
        if (ImGui::BeginPopupContextItem("SpriteListItemContext")) {
            if (ImGui::MenuItem("Open")) {
                OpenFile(path);
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Delete")) {
                RequestDelete(path);
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
}

void SpriteEditor::DrawDocument() {
    ImGui::BeginChild("SpriteList", ImVec2(220.0f, 0.0f), ImGuiChildFlags_Borders);
    if (ImGui::Button("New", ImVec2(-FLT_MIN, 0.0f))) {
        if (Dirty()) {
            m_Prompt = Prompt::NewSprite;
            m_OpenPrompt = true;
        } else {
            NewSprite();
        }
    }
    DrawSpriteList();
    ImGui::EndChild();
    ImGui::SameLine();

    ImGui::BeginChild("SpriteWork", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
    if (ImGui::Button("Open")) {
        if (Dirty()) {
            m_Prompt = Prompt::Open;
            m_OpenPrompt = true;
        } else {
            BeginBrowse(Browse::Open);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Save")) {
        Save();
    }
    ImGui::SameLine();
    if (ImGui::Button("Save As")) {
        BeginBrowse(Browse::Save);
    }
    ImGui::SameLine();
    if (ImGui::Button("Import PNG") && Sprite() != nullptr) {
        BeginBrowse(Browse::Import);
    }
    if (Sprite() != nullptr && !Sprite()->Path().empty()) {
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.60f, 0.18f, 0.18f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.74f, 0.22f, 0.22f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.50f, 0.14f, 0.14f, 1.0f));
        if (ImGui::Button("Delete")) {
            RequestDelete(Sprite()->Path());
        }
        ImGui::PopStyleColor(3);
    }

    if (Sprite() == nullptr) {
        ImGui::TextDisabled("Create a sprite or pick a PNG from the list.");
        ImGui::EndChild();
        return;
    }

    ClampFrame();
    if (Dirty()) {
        ImGui::TextUnformatted("Unsaved changes");
    } else if (!Sprite()->Path().empty()) {
        ImGui::TextUnformatted(Sprite()->Path().generic_string().c_str());
    } else {
        ImGui::TextDisabled("Not saved yet");
    }

    DrawMetadata();

    ImGui::Separator();
    const auto toolButton = [this](const char* label, Tool tool) {
        const bool active = m_Tool == tool;
        if (active) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.46f, 0.86f, 1.0f));
        }
        if (ImGui::Button(label)) {
            if (m_Tool != tool && m_Moving) {
                BlitSelection(m_MoveX, m_MoveY);
                m_Moving = false;
                m_Stroke = false;
            }
            m_Tool = tool;
            m_ShapeDrag = false;
            m_Selecting = false;
        }
        if (active) {
            ImGui::PopStyleColor();
        }
        ImGui::SameLine();
    };
    toolButton("Pencil", Tool::Pencil);
    toolButton("Eraser", Tool::Eraser);
    toolButton("Pick", Tool::Eyedropper);
    toolButton("Fill", Tool::Bucket);
    toolButton("Line", Tool::Line);
    toolButton("Rect", Tool::Rectangle);
    toolButton("Ellipse", Tool::Ellipse);
    toolButton("Select", Tool::Marquee);
    ImGui::NewLine();
    ImGui::Checkbox("Mirror H", &m_MirrorX);
    ImGui::SameLine();
    ImGui::Checkbox("Mirror V", &m_MirrorY);
    ImGui::SameLine();
    ImGui::Checkbox("Onion skin", &m_OnionSkin);
    ImGui::SetNextItemWidth(180.0f);
    ImGui::ColorEdit4("Color", m_Color, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120.0f);
    ImGui::SliderInt("Zoom", &m_Zoom, 1, 32);
    DrawSwatches();
    if (m_Tool == Tool::Rectangle || m_Tool == Tool::Ellipse) {
        ImGui::TextDisabled("Hold Alt for an outline.");
    }

    if (!m_EditingSize) {
        m_EditWidth = Sprite()->FrameWidth();
        m_EditHeight = Sprite()->FrameHeight();
    }
    ImGui::SetNextItemWidth(120.0f);
    ImGui::InputInt("Frame width", &m_EditWidth);
    const bool widthActive = ImGui::IsItemActive();
    const bool widthDone = ImGui::IsItemDeactivatedAfterEdit();
    ImGui::SetNextItemWidth(120.0f);
    ImGui::InputInt("Frame height", &m_EditHeight);
    const bool heightActive = ImGui::IsItemActive();
    const bool heightDone = ImGui::IsItemDeactivatedAfterEdit();
    const int frameLimit = std::max(1024, std::max(Sprite()->FrameWidth(), Sprite()->FrameHeight()));
    m_EditWidth = std::clamp(m_EditWidth, 1, frameLimit);
    m_EditHeight = std::clamp(m_EditHeight, 1, frameLimit);
    ImGui::SameLine();
    const bool applySize = ImGui::Button("Apply size");
    if ((applySize || widthDone || heightDone) &&
        (m_EditWidth != Sprite()->FrameWidth() || m_EditHeight != Sprite()->FrameHeight())) {
        PushUndo();
        Sprite()->SetFrameSize(m_EditWidth, m_EditHeight);
    }
    m_EditingSize = widthActive || heightActive;
    ImGui::Text("%d x %d grid, %d frames", Sprite()->Columns(), Sprite()->Rows(), Sprite()->FrameCount());

    DrawCanvas();
    DrawFrames();
    DrawAnimations();
    if (Dirty() && !m_Stroke && !ImGui::IsAnyItemActive() && Sprite() != nullptr && !Sprite()->Path().empty()) {
        const std::string& name = Sprite()->Metadata().displayName;
        if (name.find_first_not_of(" \t\r\n") != std::string::npos) {
            Write(Sprite()->Path());
        }
    }
    ImGui::EndChild();
}

void SpriteEditor::DrawMetadata() {
    hyko::SpriteAsset* sprite = Sprite();
    if (sprite == nullptr) {
        return;
    }
    if (!ImGui::CollapsingHeader("Metadata", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    hyko::SpriteMetadata& meta = sprite->Metadata();
    if (meta.displayName.empty() && !sprite->Path().empty()) {
        meta.displayName = sprite->Path().stem().string();
    }

    char nameBuf[128];
    std::snprintf(nameBuf, sizeof(nameBuf), "%s", meta.displayName.c_str());
    const bool nameEmpty = meta.displayName.find_first_not_of(" \t\r\n") == std::string::npos;
    if (nameEmpty) {
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.95f, 0.35f, 0.35f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    }
    ImGui::SetNextItemWidth(220.0f);
    if (ImGui::InputTextWithHint("Name *", "Required", nameBuf, sizeof(nameBuf))) {
        meta.displayName = nameBuf;
        sprite->Touch();
    }
    if (nameEmpty) {
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        ImGui::SameLine();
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
    ImGui::SetNextItemWidth(280.0f);
    if (ImGui::InputTextWithHint("Tags (comma separated)", "player, tile, fx", tagsBuf, sizeof(tagsBuf))) {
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
        sprite->Touch();
    }

    const char* filters[] = {"Nearest (Pixel Art)", "Linear (Smooth)"};
    int filterIdx = meta.filter == hyko::SpriteFilter::Linear ? 1 : 0;
    ImGui::SetNextItemWidth(180.0f);
    if (ImGui::Combo("Filter", &filterIdx, filters, 2)) {
        meta.filter = filterIdx == 1 ? hyko::SpriteFilter::Linear : hyko::SpriteFilter::Nearest;
        sprite->ApplyFilter();
        sprite->Touch();
    }

    ImGui::SetNextItemWidth(180.0f);
    if (ImGui::DragFloat2("Pivot", &meta.pivot.x, 0.01f, 0.0f, 1.0f, "%.2f")) {
        sprite->Touch();
    }

    ImGui::SetNextItemWidth(180.0f);
    const std::string clipPreview = meta.defaultClip.empty() ? std::string("None") : meta.defaultClip;
    if (ImGui::BeginCombo("Default Clip", clipPreview.c_str())) {
        if (ImGui::Selectable("None", meta.defaultClip.empty())) {
            meta.defaultClip.clear();
            sprite->Touch();
        }
        for (const hyko::SpriteClip& clip : sprite->Clips()) {
            if (ImGui::Selectable(clip.name.c_str(), meta.defaultClip == clip.name)) {
                meta.defaultClip = clip.name;
                sprite->Touch();
            }
        }
        ImGui::EndCombo();
    }

    char notesBuf[256];
    std::snprintf(notesBuf, sizeof(notesBuf), "%s", meta.notes.c_str());
    ImGui::SetNextItemWidth(280.0f);
    if (ImGui::InputTextWithHint("Notes", "Optional description", notesBuf, sizeof(notesBuf))) {
        meta.notes = notesBuf;
        sprite->Touch();
    }
}

void SpriteEditor::PaintPixel(int x, int y, std::uint8_t red, std::uint8_t green, std::uint8_t blue, std::uint8_t alpha, bool refresh) {
    hyko::SpriteAsset* sprite = Sprite();
    if (sprite == nullptr) {
        return;
    }
    const int width = sprite->FrameWidth();
    const int height = sprite->FrameHeight();
    const auto put = [&](int px, int py) {
        sprite->SetPixel(m_Frame, px, py, red, green, blue, alpha, false);
    };
    put(x, y);
    if (m_MirrorX) {
        put(width - 1 - x, y);
    }
    if (m_MirrorY) {
        put(x, height - 1 - y);
    }
    if (m_MirrorX && m_MirrorY) {
        put(width - 1 - x, height - 1 - y);
    }
    if (refresh) {
        sprite->RefreshTexture();
    }
}

void SpriteEditor::CommitShape() {
    const bool filled = (m_Tool == Tool::Rectangle || m_Tool == Tool::Ellipse) && !ImGui::GetIO().KeyAlt;
    const std::uint8_t red = m_Tool == Tool::Eraser ? 0 : Channel(m_Color[0]);
    const std::uint8_t green = m_Tool == Tool::Eraser ? 0 : Channel(m_Color[1]);
    const std::uint8_t blue = m_Tool == Tool::Eraser ? 0 : Channel(m_Color[2]);
    const std::uint8_t alpha = m_Tool == Tool::Eraser ? 0 : Channel(m_Color[3]);
    PushUndo();
    const auto plot = [&](int x, int y) { PaintPixel(x, y, red, green, blue, alpha, false); };
    if (m_Tool == Tool::Line) {
        PlotLine(m_ShapeX0, m_ShapeY0, m_ShapeX1, m_ShapeY1, plot);
    } else if (m_Tool == Tool::Rectangle) {
        const int minX = std::min(m_ShapeX0, m_ShapeX1);
        const int maxX = std::max(m_ShapeX0, m_ShapeX1);
        const int minY = std::min(m_ShapeY0, m_ShapeY1);
        const int maxY = std::max(m_ShapeY0, m_ShapeY1);
        for (int y = minY; y <= maxY; ++y) {
            for (int x = minX; x <= maxX; ++x) {
                if (!filled && x != minX && x != maxX && y != minY && y != maxY) {
                    continue;
                }
                plot(x, y);
            }
        }
    } else if (m_Tool == Tool::Ellipse) {
        PlotEllipse(m_ShapeX0, m_ShapeY0, m_ShapeX1, m_ShapeY1, filled, plot);
    }
    if (Sprite() != nullptr) {
        Sprite()->RefreshTexture();
    }
}

void SpriteEditor::FloodAt(int x, int y) {
    hyko::SpriteAsset* sprite = Sprite();
    if (sprite == nullptr) {
        return;
    }
    std::uint8_t targetRed = 0;
    std::uint8_t targetGreen = 0;
    std::uint8_t targetBlue = 0;
    std::uint8_t targetAlpha = 0;
    if (!sprite->GetPixel(m_Frame, x, y, targetRed, targetGreen, targetBlue, targetAlpha)) {
        return;
    }
    const std::uint8_t red = Channel(m_Color[0]);
    const std::uint8_t green = Channel(m_Color[1]);
    const std::uint8_t blue = Channel(m_Color[2]);
    const std::uint8_t alpha = Channel(m_Color[3]);
    if (targetRed == red && targetGreen == green && targetBlue == blue && targetAlpha == alpha) {
        return;
    }
    PushUndo();
    const int width = sprite->FrameWidth();
    const int height = sprite->FrameHeight();
    std::vector<char> seen(static_cast<std::size_t>(width * height), 0);
    std::vector<std::pair<int, int>> stack;
    stack.emplace_back(x, y);
    while (!stack.empty()) {
        const auto [px, py] = stack.back();
        stack.pop_back();
        if (px < 0 || py < 0 || px >= width || py >= height) {
            continue;
        }
        const std::size_t index = static_cast<std::size_t>(py * width + px);
        if (seen[index] != 0) {
            continue;
        }
        std::uint8_t sampleRed = 0;
        std::uint8_t sampleGreen = 0;
        std::uint8_t sampleBlue = 0;
        std::uint8_t sampleAlpha = 0;
        if (!sprite->GetPixel(m_Frame, px, py, sampleRed, sampleGreen, sampleBlue, sampleAlpha) || sampleRed != targetRed ||
            sampleGreen != targetGreen || sampleBlue != targetBlue || sampleAlpha != targetAlpha) {
            continue;
        }
        seen[index] = 1;
        PaintPixel(px, py, red, green, blue, alpha, false);
        stack.emplace_back(px + 1, py);
        stack.emplace_back(px - 1, py);
        stack.emplace_back(px, py + 1);
        stack.emplace_back(px, py - 1);
    }
    sprite->RefreshTexture();
}

void SpriteEditor::DrawSwatches() {
    hyko::SpriteAsset* sprite = Sprite();
    if (sprite == nullptr) {
        return;
    }
    const bool custom = !sprite->Metadata().palette.empty();
    constexpr int kSwatchCount = static_cast<int>(sizeof(kDefaultSwatches) / sizeof(kDefaultSwatches[0]));
    const int count = custom ? static_cast<int>(sprite->Metadata().palette.size()) : kSwatchCount;
    const auto colorAt = [&](int index) {
        if (custom) {
            return sprite->Metadata().palette[static_cast<std::size_t>(index)];
        }
        return kDefaultSwatches[index];
    };
    for (int index = 0; index < count; ++index) {
        if (index > 0) {
            ImGui::SameLine();
        }
        const glm::vec4 color = colorAt(index);
        ImGui::PushID(index);
        const ImVec4 button(color.r, color.g, color.b, std::max(color.a, 0.15f));
        ImGui::PushStyleColor(ImGuiCol_Button, button);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, button);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, button);
        if (ImGui::Button("##swatch", ImVec2(18.0f, 18.0f))) {
            m_Color[0] = color.r;
            m_Color[1] = color.g;
            m_Color[2] = color.b;
            m_Color[3] = color.a;
        }
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
            if (!custom) {
                sprite->Metadata().palette.assign(kDefaultSwatches, kDefaultSwatches + kSwatchCount);
            }
            if (index < static_cast<int>(sprite->Metadata().palette.size())) {
                sprite->Metadata().palette[static_cast<std::size_t>(index)] = glm::vec4(m_Color[0], m_Color[1], m_Color[2], m_Color[3]);
                sprite->Touch();
            }
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Click to use. Right-click to store the current color.");
        }
        ImGui::PopStyleColor(3);
        ImGui::PopID();
    }
    ImGui::SameLine();
    if (ImGui::Button("+")) {
        if (!custom) {
            sprite->Metadata().palette.assign(kDefaultSwatches, kDefaultSwatches + kSwatchCount);
        }
        sprite->Metadata().palette.emplace_back(m_Color[0], m_Color[1], m_Color[2], m_Color[3]);
        sprite->Touch();
    }
}

bool SpriteEditor::InSelection(int x, int y) const {
    return m_HasSelection && x >= m_SelX && y >= m_SelY && x < m_SelX + m_SelW && y < m_SelY + m_SelH;
}

void SpriteEditor::BlitSelection(int destX, int destY) {
    hyko::SpriteAsset* sprite = Sprite();
    if (sprite == nullptr || m_MovePixels.empty() || m_SelW <= 0 || m_SelH <= 0) {
        return;
    }
    const int width = sprite->FrameWidth();
    const int height = sprite->FrameHeight();
    for (int y = 0; y < m_SelH; ++y) {
        for (int x = 0; x < m_SelW; ++x) {
            const int px = destX + x;
            const int py = destY + y;
            if (px < 0 || py < 0 || px >= width || py >= height) {
                continue;
            }
            const std::size_t index = static_cast<std::size_t>((y * m_SelW + x) * 4);
            sprite->SetPixel(m_Frame, px, py, m_MovePixels[index], m_MovePixels[index + 1], m_MovePixels[index + 2], m_MovePixels[index + 3], false);
        }
    }
    sprite->RefreshTexture();
    m_SelX = destX;
    m_SelY = destY;
}

void SpriteEditor::DrawCanvas() {
    const int frameWidth = Sprite()->FrameWidth();
    const int frameHeight = Sprite()->FrameHeight();
    const float scale = CanvasScale(frameWidth, frameHeight, m_Zoom);
    const ImVec2 size(
        std::max(1.0f, static_cast<float>(frameWidth) * scale),
        std::max(1.0f, static_cast<float>(frameHeight) * scale));

    ImGui::InvisibleButton("canvas", size);
    const bool active = ImGui::IsItemActive();
    const ImVec2 origin = ImGui::GetItemRectMin();

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
    constexpr float cell = 8.0f;
    for (float y = origin.y; y < origin.y + size.y; y += cell) {
        for (float x = origin.x; x < origin.x + size.x; x += cell) {
            const int cx = static_cast<int>((x - origin.x) / cell);
            const int cy = static_cast<int>((y - origin.y) / cell);
            const ImU32 color = ((cx + cy) % 2 == 0) ? IM_COL32(48, 48, 52, 255) : IM_COL32(72, 72, 78, 255);
            const float x1 = std::min(x + cell, origin.x + size.x);
            const float y1 = std::min(y + cell, origin.y + size.y);
            drawList->AddRectFilled(ImVec2(x, y), ImVec2(x1, y1), color);
        }
    }

    const auto drawFrame = [&](int index, ImU32 tint) {
        if (index < 0 || index >= Sprite()->FrameCount()) {
            return;
        }
        const hyko::TextureRegion region = Sprite()->Frame(index);
        if (!region.texture) {
            return;
        }
        AddNearestImage(
            drawList,
            static_cast<ImTextureID>(region.texture->Id()),
            origin,
            ImVec2(origin.x + size.x, origin.y + size.y),
            ImVec2(region.uvMin.x, region.uvMax.y),
            ImVec2(region.uvMax.x, region.uvMin.y),
            tint);
    };
    if (m_OnionSkin) {
        drawFrame(m_Frame - 1, IM_COL32(255, 170, 70, 80));
        drawFrame(m_Frame + 1, IM_COL32(70, 160, 255, 70));
    }
    drawFrame(m_Frame, IM_COL32_WHITE);

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    int pixelX = 0;
    int pixelY = 0;
    const bool inside = ToPixel(mouse.x - origin.x, scale, pixelX) && ToPixel(mouse.y - origin.y, scale, pixelY) &&
        pixelX >= 0 && pixelY >= 0 && pixelX < frameWidth && pixelY < frameHeight;
    const auto pixelRect = [&](int x, int y) {
        return ImVec2(origin.x + static_cast<float>(x) * scale, origin.y + static_cast<float>(y) * scale);
    };
    const ImU32 preview = IM_COL32(Channel(m_Color[0]), Channel(m_Color[1]), Channel(m_Color[2]), 180);
    if (m_ShapeDrag) {
        const auto mark = [&](int x, int y) {
            if (x < 0 || y < 0 || x >= frameWidth || y >= frameHeight) {
                return;
            }
            const ImVec2 min = pixelRect(x, y);
            AddPixelSquare(drawList, min, ImVec2(min.x + scale, min.y + scale), preview);
        };
        const bool filled = !ImGui::GetIO().KeyAlt;
        if (m_Tool == Tool::Line) {
            PlotLine(m_ShapeX0, m_ShapeY0, m_ShapeX1, m_ShapeY1, mark);
        } else if (m_Tool == Tool::Rectangle) {
            const int minX = std::min(m_ShapeX0, m_ShapeX1);
            const int maxX = std::max(m_ShapeX0, m_ShapeX1);
            const int minY = std::min(m_ShapeY0, m_ShapeY1);
            const int maxY = std::max(m_ShapeY0, m_ShapeY1);
            for (int y = minY; y <= maxY; ++y) {
                for (int x = minX; x <= maxX; ++x) {
                    if (!filled && x != minX && x != maxX && y != minY && y != maxY) {
                        continue;
                    }
                    mark(x, y);
                }
            }
        } else if (m_Tool == Tool::Ellipse) {
            PlotEllipse(m_ShapeX0, m_ShapeY0, m_ShapeX1, m_ShapeY1, filled, mark);
        }
    }
    if (m_Moving) {
        for (int y = 0; y < m_SelH; ++y) {
            for (int x = 0; x < m_SelW; ++x) {
                const std::size_t index = static_cast<std::size_t>((y * m_SelW + x) * 4);
                const ImVec2 min = pixelRect(m_MoveX + x, m_MoveY + y);
                AddPixelSquare(
                    drawList,
                    min,
                    ImVec2(min.x + scale, min.y + scale),
                    IM_COL32(m_MovePixels[index], m_MovePixels[index + 1], m_MovePixels[index + 2], m_MovePixels[index + 3]));
            }
        }
    }
    if (m_HasSelection || m_Selecting) {
        const int x0 = std::min(m_SelX, m_SelX + m_SelW - 1);
        const int y0 = std::min(m_SelY, m_SelY + m_SelH - 1);
        const int x1 = std::max(m_SelX, m_SelX + m_SelW - 1);
        const int y1 = std::max(m_SelY, m_SelY + m_SelH - 1);
        if (m_SelW > 0 && m_SelH > 0) {
            const ImVec2 min = pixelRect(x0, y0);
            const ImVec2 max = pixelRect(x1 + 1, y1 + 1);
            drawList->AddRect(min, max, IM_COL32(255, 220, 80, 255));
        }
    }
    if (inside && m_Tool != Tool::Eyedropper && m_Tool != Tool::Marquee && !m_ShapeDrag) {
        const ImVec2 min = pixelRect(pixelX, pixelY);
        const ImVec2 max(min.x + scale, min.y + scale);
        if (m_Tool == Tool::Eraser) {
            const float edge = 1.0f;
            AddPixelSquare(drawList, min, ImVec2(max.x, min.y + edge), IM_COL32(255, 255, 255, 255));
            AddPixelSquare(drawList, ImVec2(min.x, max.y - edge), max, IM_COL32(255, 255, 255, 255));
            AddPixelSquare(drawList, min, ImVec2(min.x + edge, max.y), IM_COL32(255, 255, 255, 255));
            AddPixelSquare(drawList, ImVec2(max.x - edge, min.y), max, IM_COL32(255, 255, 255, 255));
        } else {
            AddPixelSquare(drawList, min, max, IM_COL32(Channel(m_Color[0]), Channel(m_Color[1]), Channel(m_Color[2]), Channel(m_Color[3])));
        }
    }
    drawList->PopClipRect();

    if (m_ShapeDrag && inside) {
        m_ShapeX1 = pixelX;
        m_ShapeY1 = pixelY;
    }
    if (m_Selecting && inside) {
        m_SelX = std::min(m_ShapeX0, pixelX);
        m_SelY = std::min(m_ShapeY0, pixelY);
        m_SelW = std::abs(pixelX - m_ShapeX0) + 1;
        m_SelH = std::abs(pixelY - m_ShapeY0) + 1;
    }
    if (m_Moving && inside) {
        m_MoveX = pixelX - m_GrabX;
        m_MoveY = pixelY - m_GrabY;
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && (m_ShapeDrag || m_Moving || m_Selecting)) {
        if (m_ShapeDrag) {
            CommitShape();
            m_ShapeDrag = false;
        }
        if (m_Moving) {
            BlitSelection(m_MoveX, m_MoveY);
            m_Moving = false;
        }
        m_Selecting = false;
        m_Stroke = false;
    }
    if (!inside && !active) {
        return;
    }

    if (m_Tool == Tool::Eyedropper) {
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && inside) {
            std::uint8_t red = 0;
            std::uint8_t green = 0;
            std::uint8_t blue = 0;
            std::uint8_t alpha = 0;
            if (Sprite()->GetPixel(m_Frame, pixelX, pixelY, red, green, blue, alpha)) {
                m_Color[0] = static_cast<float>(red) / 255.0f;
                m_Color[1] = static_cast<float>(green) / 255.0f;
                m_Color[2] = static_cast<float>(blue) / 255.0f;
                m_Color[3] = static_cast<float>(alpha) / 255.0f;
            }
        }
        m_Stroke = false;
        return;
    }

    if (m_Tool == Tool::Bucket) {
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && inside) {
            FloodAt(pixelX, pixelY);
        }
        m_Stroke = false;
        return;
    }

    if (m_Tool == Tool::Line || m_Tool == Tool::Rectangle || m_Tool == Tool::Ellipse) {
        if (ImGui::IsItemActivated() && inside) {
            m_ShapeDrag = true;
            m_ShapeX0 = pixelX;
            m_ShapeY0 = pixelY;
            m_ShapeX1 = pixelX;
            m_ShapeY1 = pixelY;
            m_Stroke = true;
        }
        if (m_ShapeDrag && inside) {
            m_ShapeX1 = pixelX;
            m_ShapeY1 = pixelY;
        }
        if (m_ShapeDrag && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            CommitShape();
            m_ShapeDrag = false;
            m_Stroke = false;
        }
        return;
    }

    if (m_Tool == Tool::Marquee) {
        if (ImGui::IsItemActivated() && inside) {
            if (m_HasSelection && InSelection(pixelX, pixelY)) {
                hyko::SpriteAsset* sprite = Sprite();
                m_MovePixels.resize(static_cast<std::size_t>(m_SelW * m_SelH * 4));
                for (int y = 0; y < m_SelH; ++y) {
                    for (int x = 0; x < m_SelW; ++x) {
                        std::uint8_t red = 0;
                        std::uint8_t green = 0;
                        std::uint8_t blue = 0;
                        std::uint8_t alpha = 0;
                        sprite->GetPixel(m_Frame, m_SelX + x, m_SelY + y, red, green, blue, alpha);
                        const std::size_t index = static_cast<std::size_t>((y * m_SelW + x) * 4);
                        m_MovePixels[index] = red;
                        m_MovePixels[index + 1] = green;
                        m_MovePixels[index + 2] = blue;
                        m_MovePixels[index + 3] = alpha;
                    }
                }
                PushUndo();
                for (int y = 0; y < m_SelH; ++y) {
                    for (int x = 0; x < m_SelW; ++x) {
                        sprite->SetPixel(m_Frame, m_SelX + x, m_SelY + y, 0, 0, 0, 0, false);
                    }
                }
                sprite->RefreshTexture();
                m_Moving = true;
                m_GrabX = pixelX - m_SelX;
                m_GrabY = pixelY - m_SelY;
                m_MoveX = m_SelX;
                m_MoveY = m_SelY;
                m_Stroke = true;
            } else {
                m_Selecting = true;
                m_HasSelection = true;
                m_ShapeX0 = pixelX;
                m_ShapeY0 = pixelY;
                m_SelX = pixelX;
                m_SelY = pixelY;
                m_SelW = 1;
                m_SelH = 1;
                m_Stroke = true;
            }
        }
        if (m_Selecting && inside) {
            m_SelX = std::min(m_ShapeX0, pixelX);
            m_SelY = std::min(m_ShapeY0, pixelY);
            m_SelW = std::abs(pixelX - m_ShapeX0) + 1;
            m_SelH = std::abs(pixelY - m_ShapeY0) + 1;
        }
        if (m_Moving && inside) {
            m_MoveX = pixelX - m_GrabX;
            m_MoveY = pixelY - m_GrabY;
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            m_Selecting = false;
            m_Stroke = false;
        }
        return;
    }

    if (active && ImGui::IsMouseDown(ImGuiMouseButton_Left) && inside && (m_Tool == Tool::Pencil || m_Tool == Tool::Eraser)) {
        if (!m_Stroke) {
            PushUndo();
            m_Stroke = true;
        }
        if (m_Tool == Tool::Eraser) {
            PaintPixel(pixelX, pixelY, 0, 0, 0, 0, true);
        } else {
            PaintPixel(pixelX, pixelY, Channel(m_Color[0]), Channel(m_Color[1]), Channel(m_Color[2]), Channel(m_Color[3]), true);
        }
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        m_Stroke = false;
    }
}

void SpriteEditor::DrawFrames() {
    ImGui::SeparatorText("Frames");
    if (ImGui::Button("Add")) {
        if (Sprite()->FrameCount() < 256) {
            PushUndo();
            if (Sprite()->AddFrame()) {
                m_Frame = Sprite()->FrameCount() - 1;
            }
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Duplicate")) {
        if (Sprite()->FrameCount() < 256) {
            PushUndo();
            if (Sprite()->DuplicateFrame(m_Frame)) {
                ++m_Frame;
            }
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Delete") && Sprite()->FrameCount() > 1) {
        PushUndo();
        if (Sprite()->DeleteFrame(m_Frame)) {
            ClampFrame();
        }
    }

    const hyko::TextureRegion sample = Sprite()->Frame(0);
    const ImTextureID texture = sample.texture ? static_cast<ImTextureID>(sample.texture->Id()) : ImTextureID{};
    if (texture == ImTextureID{}) {
        return;
    }
    const float thumb = 40.0f;
    const float avail = ImGui::GetContentRegionAvail().x;
    const int perRow = std::max(1, static_cast<int>(avail / (thumb + 6.0f)));
    for (int index = 0; index < Sprite()->FrameCount(); ++index) {
        if (index % perRow != 0) {
            ImGui::SameLine();
        }
        const hyko::TextureRegion frame = Sprite()->Frame(index);
        ImGui::PushID(index);
        ImGui::InvisibleButton("##thumb", ImVec2(thumb, thumb));
        AddNearestImage(
            ImGui::GetWindowDrawList(),
            texture,
            ImGui::GetItemRectMin(),
            ImGui::GetItemRectMax(),
            ImVec2(frame.uvMin.x, frame.uvMax.y),
            ImVec2(frame.uvMax.x, frame.uvMin.y));
        if (index == m_Frame) {
            const ImVec2 min = ImGui::GetItemRectMin();
            const ImVec2 max = ImGui::GetItemRectMax();
            AddPixelSquare(ImGui::GetWindowDrawList(), min, ImVec2(max.x, min.y + 2.0f), IM_COL32(80, 180, 255, 255));
            AddPixelSquare(ImGui::GetWindowDrawList(), ImVec2(min.x, max.y - 2.0f), max, IM_COL32(80, 180, 255, 255));
            AddPixelSquare(ImGui::GetWindowDrawList(), min, ImVec2(min.x + 2.0f, max.y), IM_COL32(80, 180, 255, 255));
            AddPixelSquare(ImGui::GetWindowDrawList(), ImVec2(max.x - 2.0f, min.y), max, IM_COL32(80, 180, 255, 255));
        }
        if (ImGui::IsItemClicked()) {
            m_Frame = index;
        }
        ImGui::PopID();
    }
}

void SpriteEditor::DrawAnimations() {
    ImGui::SeparatorText("Animations");
    if (ImGui::Button("Add animation")) {
        PushUndo();
        hyko::SpriteClip clip;
        clip.name = UniqueClipName();
        clip.frames.push_back(m_Frame);
        Sprite()->Clips().push_back(std::move(clip));
        m_SelectedClip = static_cast<int>(Sprite()->Clips().size()) - 1;
        m_PreviewFrame = 0;
        m_PreviewTime = 0.0f;
    }

    std::vector<hyko::SpriteClip>& clips = Sprite()->Clips();
    for (int index = 0; index < static_cast<int>(clips.size()); ++index) {
        ImGui::PushID(index);
        if (ImGui::Selectable(clips[static_cast<std::size_t>(index)].name.c_str(), m_SelectedClip == index)) {
            m_SelectedClip = index;
            m_PreviewFrame = 0;
            m_PreviewTime = 0.0f;
        }
        ImGui::PopID();
    }
    if (clips.empty() || m_SelectedClip < 0 || m_SelectedClip >= static_cast<int>(clips.size())) {
        ImGui::TextDisabled("No animation selected");
        return;
    }

    hyko::SpriteClip& clip = clips[static_cast<std::size_t>(m_SelectedClip)];
    char name[64];
    std::snprintf(name, sizeof(name), "%s", clip.name.c_str());
    ImGui::SetNextItemWidth(-70.0f);
        if (ImGui::InputText("##clip-name", name, sizeof(name)) && name[0] != '\0') {
        if (!m_EditingClipName) {
            PushUndo();
            m_EditingClipName = true;
        }
        Sprite()->Clips()[static_cast<std::size_t>(m_SelectedClip)].name = name;
    }
    if (ImGui::IsItemDeactivated()) {
        m_EditingClipName = false;
    }
    ImGui::SameLine();
    if (ImGui::Button("Remove")) {
        PushUndo();
        Sprite()->Clips().erase(Sprite()->Clips().begin() + m_SelectedClip);
        ClampFrame();
        return;
    }

    float fps = clip.framesPerSecond;
    ImGui::SetNextItemWidth(140.0f);
    if (ImGui::DragFloat("Frames/sec", &fps, 0.1f, 0.0f, 60.0f, "%.1f")) {
        if (!m_EditingClipFps) {
            PushUndo();
            m_EditingClipFps = true;
        }
        Sprite()->Clips()[static_cast<std::size_t>(m_SelectedClip)].framesPerSecond = fps;
    }
    if (ImGui::IsItemDeactivated()) {
        m_EditingClipFps = false;
    }

    if (ImGui::Button("Add current frame")) {
        PushUndo();
        Sprite()->Clips()[static_cast<std::size_t>(m_SelectedClip)].frames.push_back(m_Frame);
    }
    ImGui::SameLine();
    if (ImGui::Button("Clear frames")) {
        PushUndo();
        Sprite()->Clips()[static_cast<std::size_t>(m_SelectedClip)].frames.clear();
    }

    hyko::SpriteClip& live = Sprite()->Clips()[static_cast<std::size_t>(m_SelectedClip)];
    for (int index = 0; index < static_cast<int>(live.frames.size()); ++index) {
        ImGui::PushID(1000 + index);
        ImGui::Text("%d", live.frames[static_cast<std::size_t>(index)]);
        ImGui::SameLine();
        if (ImGui::SmallButton("x")) {
            PushUndo();
            Sprite()->Clips()[static_cast<std::size_t>(m_SelectedClip)].frames.erase(
                Sprite()->Clips()[static_cast<std::size_t>(m_SelectedClip)].frames.begin() + index);
            ImGui::PopID();
            return;
        }
        ImGui::SameLine();
        ImGui::PopID();
    }
    ImGui::NewLine();

    if (live.frames.empty()) {
        ImGui::TextDisabled("This animation has no frames");
        return;
    }
    const float rate = live.framesPerSecond > 0.0f ? live.framesPerSecond : 8.0f;
    m_PreviewTime += ImGui::GetIO().DeltaTime;
    const float step = 1.0f / rate;
    const int count = static_cast<int>(live.frames.size());
    while (m_PreviewTime >= step && count > 0) {
        m_PreviewTime -= step;
        m_PreviewFrame = (m_PreviewFrame + 1) % count;
    }
    if (m_PreviewFrame < 0 || m_PreviewFrame >= count) {
        m_PreviewFrame = 0;
    }
    const hyko::TextureRegion preview = Sprite()->Frame(live.frames[static_cast<std::size_t>(m_PreviewFrame)]);
    if (preview.texture) {
        ImGui::TextUnformatted("Preview");
        ImGui::Dummy(ImVec2(96.0f, 96.0f));
        AddNearestImage(
            ImGui::GetWindowDrawList(),
            static_cast<ImTextureID>(preview.texture->Id()),
            ImGui::GetItemRectMin(),
            ImGui::GetItemRectMax(),
            ImVec2(preview.uvMin.x, preview.uvMax.y),
            ImVec2(preview.uvMax.x, preview.uvMin.y));
    }
}

void SpriteEditor::DrawPrompt() {
    if (m_OpenPrompt) {
        ImGui::OpenPopup("Unsaved Sprite");
        m_OpenPrompt = false;
    }
    if (!ImGui::BeginPopupModal("Unsaved Sprite", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    ImGui::TextUnformatted("Save changes to this sprite?");
    if (ImGui::Button("Save")) {
        const Prompt prompt = m_Prompt;
        if (Sprite() != nullptr && Sprite()->Path().empty()) {
            m_AfterSave = prompt;
            m_Prompt = Prompt::None;
            ImGui::CloseCurrentPopup();
            BeginBrowse(Browse::Save);
        } else if (Save()) {
            m_Prompt = Prompt::None;
            ImGui::CloseCurrentPopup();
            Finish(prompt);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Don't Save")) {
        const Prompt prompt = m_Prompt;
        DiscardEdits();
        m_Prompt = Prompt::None;
        ImGui::CloseCurrentPopup();
        Finish(prompt);
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
        m_Prompt = Prompt::None;
        m_OnResolved = nullptr;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void SpriteEditor::DrawDeletePrompt() {
    if (m_OpenDeletePrompt) {
        ImGui::OpenPopup("Delete Sprite###HykoDeleteSpriteEditor");
        m_OpenDeletePrompt = false;
    }
    if (!ImGui::BeginPopupModal("Delete Sprite###HykoDeleteSpriteEditor", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    const std::string filename = m_PendingDelete.filename().string();
    ImGui::Text("Delete '%s' from disk?", filename.c_str());
    ImGui::TextDisabled("This also removes its .meta file and cannot be undone.");
    ImGui::Spacing();
    if (ImGui::Button("Delete", ImVec2(110.0f, 0.0f))) {
        const std::filesystem::path target = m_PendingDelete;
        m_PendingDelete.clear();
        if (Sprite() != nullptr && SameFile(Sprite()->Path(), target)) {
            m_Resources->Unload(m_Sprite);
            m_Sprite = {};
            m_SavedRevision = 0;
            m_Undo.clear();
            m_Redo.clear();
            m_Frame = 0;
            m_SelectedClip = 0;
        } else {
            const hyko::SpriteHandle loaded = m_Resources->LoadSprite(target);
            if (!loaded.IsNull()) {
                m_Resources->Unload(loaded);
            }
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
        }
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(110.0f, 0.0f))) {
        m_PendingDelete.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}
