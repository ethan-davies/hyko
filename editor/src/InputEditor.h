#pragma once

#include "hyko/ActionMap.h"
#include "hyko/Input.h"

#include <filesystem>
#include <string>

class InputEditor {
public:
    InputEditor(hyko::ActionMap& actions, hyko::Input& input);

    void SetInputPath(const std::filesystem::path& path);
    void Draw();

    void Show() { m_Open = true; }
    void SetOpen(bool open) { m_Open = open; }
    bool IsOpen() const { return m_Open; }
    bool IsFocused() const { return m_Focused; }
    bool HasUnsavedChanges() const { return m_Dirty; }
    bool Save();
    bool Reload();

private:
    void DrawActionList();
    void DrawActionDetails(const hyko::InputSnapshot& snapshot);
    void PollListen(hyko::ActionMap::Action& action, const hyko::InputSnapshot& snapshot);

    hyko::ActionMap* m_Actions = nullptr;
    hyko::Input* m_Input = nullptr;
    std::filesystem::path m_Path;
    bool m_Open = false;
    bool m_Focused = false;
    bool m_Dirty = false;
    std::string m_SelectedAction;
    char m_Filter[128] = {};
    char m_NewActionName[128] = {};
    char m_RenameBuffer[128] = {};
    std::string m_RenameTarget;
    int m_ListeningBinding = -1;
    hyko::InputSnapshot m_ListenBaseline{};
    std::string m_Status;
};
