#pragma once

#include "hyko/ResourceManager.h"
#include "hyko/SpriteAsset.h"

#include <filesystem>
#include <functional>
#include <vector>

class SpriteEditor {
public:
    explicit SpriteEditor(hyko::ResourceManager& resources);

    void Draw();
    void ServiceDialogs();
    void Show() { m_Open = true; }
    void SetOpen(bool open) { m_Open = open; }
    void OpenFile(const std::filesystem::path& path);
    // Empty path clears the sprite list. Save and open start in assets/sprites.
    void SetProjectAssets(const std::filesystem::path& assets);
    bool IsOpen() const { return m_Open; }
    bool IsFocused() const { return m_Focused; }
    bool HasUnsavedChanges() const;
    hyko::SpriteHandle Current() const { return m_Sprite; }
    // The sprite was reloaded from disk. Clears undo when this editor has it open.
    void NoteReloaded(hyko::SpriteHandle handle);
    // Runs `then` now when the sprite is clean. Otherwise asks to save, and runs `then` if the user saves or discards.
    void ConfirmClose(std::function<void()> then);
    bool BlocksShortcuts() const { return m_Browse != Browse::None || m_Prompt != Prompt::None; }
    void Undo();
    void Redo();
    bool Save();

private:
    enum class Tool { Pencil, Eraser, Eyedropper };
    enum class Browse { None, Open, Save, Import };
    enum class Prompt { None, NewSprite, Open, OpenFile, Close };

    void DrawDocument();
    void DrawSpriteList();
    void DrawCanvas();
    void DrawFrames();
    void DrawAnimations();
    void DrawMetadata();
    void DrawPrompt();
    void BeginBrowse(Browse browse);
    void PushUndo();
    void ClampFrame();
    bool Write(const std::filesystem::path& path);
    bool Dirty() const;
    void NewSprite();
    void Load(const std::filesystem::path& path);
    void DiscardEdits();
    void RunPrompt(Prompt prompt);
    void Finish(Prompt prompt);
    std::string UniqueClipName() const;
    hyko::SpriteAsset* Sprite();
    const hyko::SpriteAsset* Sprite() const;
    // Unloads a sprite that was never saved. A saved sprite stays in the manager.
    void DropUnsaved();

    hyko::ResourceManager* m_Resources = nullptr;
    std::filesystem::path m_AssetsRoot;
    hyko::SpriteHandle m_Sprite;
    int m_SavedRevision = 0;
    bool m_Open = false;
    bool m_Focused = false;
    Tool m_Tool = Tool::Pencil;
    float m_Color[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    int m_Frame = 0;
    int m_Zoom = 16;
    bool m_Stroke = false;
    bool m_EditingSize = false;
    bool m_EditingClipName = false;
    bool m_EditingClipFps = false;
    int m_EditWidth = 16;
    int m_EditHeight = 16;
    int m_SelectedClip = 0;
    float m_PreviewTime = 0.0f;
    int m_PreviewFrame = 0;

    std::vector<hyko::SpriteAsset::Snapshot> m_Undo;
    std::vector<hyko::SpriteAsset::Snapshot> m_Redo;
    static constexpr std::size_t kUndoLimit = 32;

    Browse m_Browse = Browse::None;
    Prompt m_Prompt = Prompt::None;
    Prompt m_AfterSave = Prompt::None;
    bool m_RequestDialog = false;
    bool m_OpenPrompt = false;
    std::filesystem::path m_BrowserDir;
    std::filesystem::path m_PendingPath;
    std::function<void()> m_OnResolved;
    char m_FileName[256] = {};
};
