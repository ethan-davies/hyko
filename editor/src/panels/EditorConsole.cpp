#include "Editor.h"

#include "hyko/CVar.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#include <shellapi.h>
#endif

namespace {

const char* LevelLabel(hyko::LogLevel level) {
    switch (level) {
    case hyko::LogLevel::Trace:
        return "trace";
    case hyko::LogLevel::Info:
        return "info";
    case hyko::LogLevel::Warn:
        return "warn";
    case hyko::LogLevel::Error:
        return "error";
    }
    return "info";
}

ImVec4 LevelColor(hyko::LogLevel level) {
    switch (level) {
    case hyko::LogLevel::Trace:
        return ImVec4(0.62f, 0.65f, 0.70f, 1.0f);
    case hyko::LogLevel::Info:
        return ImVec4(0.86f, 0.90f, 0.94f, 1.0f);
    case hyko::LogLevel::Warn:
        return ImVec4(0.95f, 0.78f, 0.30f, 1.0f);
    case hyko::LogLevel::Error:
        return ImVec4(0.96f, 0.38f, 0.36f, 1.0f);
    }
    return ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
}

bool ContainsCaseInsensitive(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) {
        return true;
    }
    auto it = std::search(
        haystack.begin(),
        haystack.end(),
        needle.begin(),
        needle.end(),
        [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
        });
    return it != haystack.end();
}

void OpenSourceFile(const std::string& file, int line) {
    if (file.empty()) {
        return;
    }
#if defined(_WIN32)
    // Prefer VS Code / Cursor CLI if available, otherwise open with default shell association.
    if (line > 0) {
        const std::string args = "--goto \"" + file + ":" + std::to_string(line) + "\"";
        HINSTANCE res = ShellExecuteA(nullptr, "open", "code", args.c_str(), nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<std::intptr_t>(res) > 32) {
            return;
        }
    }
    ShellExecuteA(nullptr, "open", file.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#elif defined(__APPLE__)
    const std::string cmd = "open \"" + file + "\"";
    (void)std::system(cmd.c_str());
#else
    const std::string cmd = "xdg-open \"" + file + "\" &";
    (void)std::system(cmd.c_str());
#endif
}

struct CommandBarState {
    std::vector<std::string>* history = nullptr;
    int* historyIndex = nullptr;
};

int CommandInputCallback(ImGuiInputTextCallbackData* data) {
    auto* state = static_cast<CommandBarState*>(data->UserData);
    if (state == nullptr) {
        return 0;
    }
    if (data->EventFlag == ImGuiInputTextFlags_CallbackCompletion) {
        const std::string_view current(data->Buf, static_cast<std::size_t>(data->BufTextLen));
        const auto matches = hyko::CVarRegistry::Global().Complete(current);
        if (matches.size() == 1) {
            data->DeleteChars(0, data->BufTextLen);
            data->InsertChars(0, matches[0].c_str());
            data->InsertChars(data->BufTextLen, " ");
        } else if (matches.size() > 1) {
            // Complete longest common prefix and log candidates.
            std::string prefix = matches[0];
            for (std::size_t i = 1; i < matches.size(); ++i) {
                std::size_t j = 0;
                while (j < prefix.size() && j < matches[i].size() && prefix[j] == matches[i][j]) {
                    ++j;
                }
                prefix.resize(j);
            }
            if (prefix.size() > current.size()) {
                data->DeleteChars(0, data->BufTextLen);
                data->InsertChars(0, prefix.c_str());
            } else {
                std::string list;
                for (std::size_t i = 0; i < matches.size(); ++i) {
                    if (i > 0) {
                        list += ", ";
                    }
                    list += matches[i];
                }
                hyko::Info("Completions: {}", list);
            }
        }
    } else if (data->EventFlag == ImGuiInputTextFlags_CallbackHistory) {
        if (state->history == nullptr || state->history->empty()) {
            return 0;
        }
        const int count = static_cast<int>(state->history->size());
        int idx = *state->historyIndex;
        if (data->EventKey == ImGuiKey_UpArrow) {
            if (idx < 0) {
                idx = count - 1;
            } else if (idx > 0) {
                --idx;
            }
        } else if (data->EventKey == ImGuiKey_DownArrow) {
            if (idx >= 0) {
                ++idx;
                if (idx >= count) {
                    idx = -1;
                }
            }
        }
        *state->historyIndex = idx;
        data->DeleteChars(0, data->BufTextLen);
        if (idx >= 0 && idx < count) {
            data->InsertChars(0, (*state->history)[static_cast<std::size_t>(idx)].c_str());
        }
    }
    return 0;
}

bool DrawFilterBadge(const char* label, int count, bool& enabled, ImVec4 activeColor) {
    ImGui::PushStyleColor(
        ImGuiCol_Button,
        enabled ? ImVec4(activeColor.x * 0.35f, activeColor.y * 0.35f, activeColor.z * 0.35f, 0.90f)
                : ImVec4(0.18f, 0.18f, 0.20f, 0.60f));
    ImGui::PushStyleColor(ImGuiCol_Text, enabled ? activeColor : ImVec4(0.50f, 0.52f, 0.55f, 1.0f));
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%s (%d)", label, count);
    const bool clicked = ImGui::SmallButton(buf);
    ImGui::PopStyleColor(2);
    if (clicked) {
        enabled = !enabled;
    }
    return clicked;
}

}  // namespace

void Editor::RegisterConsoleCVars() {
    auto& cvars = hyko::CVarRegistry::Global();

    cvars.RegisterBool(
        "r.wireframe",
        m_ViewMode == hyko::ViewMode::Wireframe,
        "Toggle wireframe rendering in the viewport",
        [this](const hyko::CVarValue& val) {
            if (const auto* b = std::get_if<bool>(&val)) {
                m_ViewMode = *b ? hyko::ViewMode::Wireframe : hyko::ViewMode::Lit;
            }
        });

    cvars.RegisterBool(
        "phys.debug",
        m_ShowColliders,
        "Toggle 2D/3D physics collider, contact, and raycast overlays",
        [this](const hyko::CVarValue& val) {
            if (const auto* b = std::get_if<bool>(&val)) {
                m_ShowColliders = *b;
            }
        });

    cvars.RegisterBool(
        "nav.show",
        m_ShowNavMesh,
        "Toggle baked NavMesh polygon overlay",
        [this](const hyko::CVarValue& val) {
            if (const auto* b = std::get_if<bool>(&val)) {
                m_ShowNavMesh = *b;
            }
        });

    cvars.RegisterFloat(
        "time.scale",
        1.0f,
        "Global play-mode time scale multiplier",
        [this](const hyko::CVarValue& val) {
            if (const auto* f = std::get_if<float>(&val)) {
                m_Scripts.SetTimeScale(std::max(0.0f, *f));
            }
        });

    cvars.RegisterCommand(
        "scene.load",
        "Load a scene file: scene.load <path>",
        [this](std::span<const std::string_view> args) -> std::string {
            if (args.empty()) {
                return "Usage: scene.load <path>";
            }
            std::filesystem::path target = ResolveAsset(args[0]);
            std::error_code err;
            if (!std::filesystem::is_regular_file(target, err) || err) {
                target = std::filesystem::path(args[0]);
            }
            if (LoadDocument(target)) {
                return "Loaded scene: " + target.generic_string();
            }
            return "Failed to load scene: " + target.generic_string();
        });

    cvars.RegisterCommand(
        "clear",
        "Clear the console log",
        [this](std::span<const std::string_view>) -> std::string {
            if (m_Lines) {
                m_Lines->clear();
            }
            return {};
        });

    cvars.RegisterCommand(
        "cvar.list",
        "List all registered CVars",
        [](std::span<const std::string_view>) -> std::string {
            const auto vars = hyko::CVarRegistry::Global().ListVars();
            std::ostringstream oss;
            for (const auto& v : vars) {
                oss << v.name << " = " << hyko::CVarRegistry::FormatValue(v.value);
                if (!v.description.empty()) {
                    oss << "  -- " << v.description;
                }
                oss << '\n';
            }
            return oss.str();
        });

    cvars.RegisterCommand(
        "help",
        "List available commands and CVars",
        [](std::span<const std::string_view>) -> std::string {
            auto& reg = hyko::CVarRegistry::Global();
            std::ostringstream oss;
            oss << "Commands:\n";
            for (const auto& [name, desc] : reg.ListCommands()) {
                oss << "  " << name;
                if (!desc.empty()) {
                    oss << " - " << desc;
                }
                oss << '\n';
            }
            oss << "CVars:\n";
            for (const auto& v : reg.ListVars()) {
                oss << "  " << v.name << " = " << hyko::CVarRegistry::FormatValue(v.value);
                if (!v.description.empty()) {
                    oss << " - " << v.description;
                }
                oss << '\n';
            }
            return oss.str();
        });
}

void Editor::DrawConsole() {
    ImGui::Begin("Console");

    const std::vector<hyko::LogMessage> lines = m_Lines ? *m_Lines : std::vector<hyko::LogMessage>{};
    int traceCount = 0;
    int infoCount = 0;
    int warnCount = 0;
    int errorCount = 0;
    for (const hyko::LogMessage& line : lines) {
        switch (line.level) {
        case hyko::LogLevel::Trace:
            ++traceCount;
            break;
        case hyko::LogLevel::Info:
            ++infoCount;
            break;
        case hyko::LogLevel::Warn:
            ++warnCount;
            break;
        case hyko::LogLevel::Error:
            ++errorCount;
            break;
        }
    }

    // Toolbar row
    if (ImGui::SmallButton("Clear")) {
        if (m_Lines) {
            m_Lines->clear();
        }
    }
    ImGui::SameLine();
    ImGui::Checkbox("Collapse", &m_ConsoleCollapse);
    ImGui::SameLine();
    ImGui::Checkbox("Timestamps", &m_ConsoleTimestamps);
    ImGui::SameLine();
    ImGui::Checkbox("Clear on Play", &m_ConsoleClearOnPlay);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(160.0f);
    ImGui::InputTextWithHint("##ConsoleSearch", "Search...", m_ConsoleFilter, sizeof(m_ConsoleFilter));
    ImGui::SameLine();
    DrawFilterBadge("Info", infoCount, m_ConsoleShowInfo, LevelColor(hyko::LogLevel::Info));
    ImGui::SameLine();
    DrawFilterBadge("Warn", warnCount, m_ConsoleShowWarn, LevelColor(hyko::LogLevel::Warn));
    ImGui::SameLine();
    DrawFilterBadge("Error", errorCount, m_ConsoleShowError, LevelColor(hyko::LogLevel::Error));
    ImGui::SameLine();
    DrawFilterBadge("Trace", traceCount, m_ConsoleShowTrace, LevelColor(hyko::LogLevel::Trace));

    ImGui::Separator();

    const float footerHeight = ImGui::GetFrameHeightWithSpacing() + 6.0f;
    ImGui::BeginChild(
        "ConsoleScroll",
        ImVec2(0.0f, -footerHeight),
        ImGuiChildFlags_None,
        ImGuiWindowFlags_HorizontalScrollbar);

    const bool atBottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 2.0f;
    const std::string_view search(m_ConsoleFilter);

    struct DisplayRow {
        const hyko::LogMessage* msg = nullptr;
        int count = 1;
    };
    std::vector<DisplayRow> rows;
    rows.reserve(lines.size());
    std::unordered_map<std::string, std::size_t> collapseMap;

    for (const hyko::LogMessage& line : lines) {
        if (line.level == hyko::LogLevel::Trace && !m_ConsoleShowTrace) {
            continue;
        }
        if (line.level == hyko::LogLevel::Info && !m_ConsoleShowInfo) {
            continue;
        }
        if (line.level == hyko::LogLevel::Warn && !m_ConsoleShowWarn) {
            continue;
        }
        if (line.level == hyko::LogLevel::Error && !m_ConsoleShowError) {
            continue;
        }
        if (!search.empty() && !ContainsCaseInsensitive(line.text, search) &&
            !ContainsCaseInsensitive(line.file, search)) {
            continue;
        }
        if (m_ConsoleCollapse) {
            std::string key = std::string(LevelLabel(line.level)) + "|" + line.text;
            const auto it = collapseMap.find(key);
            if (it != collapseMap.end()) {
                rows[it->second].count += 1;
                rows[it->second].msg = &line;
                continue;
            }
            collapseMap.emplace(std::move(key), rows.size());
        }
        rows.push_back(DisplayRow{&line, 1});
    }

    for (std::size_t i = 0; i < rows.size(); ++i) {
        const hyko::LogMessage& line = *rows[i].msg;
        ImGui::PushID(static_cast<int>(i));

        if (m_ConsoleTimestamps && !line.timestamp.empty()) {
            ImGui::TextDisabled("[%s]", line.timestamp.c_str());
            ImGui::SameLine();
        }
        if (m_ConsoleCollapse && rows[i].count > 1) {
            ImGui::TextColored(ImVec4(0.55f, 0.78f, 0.98f, 1.0f), "(%d)", rows[i].count);
            ImGui::SameLine();
        }
        ImGui::TextColored(LevelColor(line.level), "[%s] %s", LevelLabel(line.level), line.text.c_str());

        if (!line.file.empty() && line.line > 0) {
            ImGui::SameLine();
            const std::string shortFile = std::filesystem::path(line.file).filename().string();
            char locLabel[160];
            std::snprintf(locLabel, sizeof(locLabel), "%s:%d", shortFile.c_str(), line.line);
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.45f, 0.72f, 0.98f, 1.0f));
            if (ImGui::SmallButton(locLabel)) {
                OpenSourceFile(line.file, line.line);
            }
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Open %s:%d", line.file.c_str(), line.line);
            }
        }
        ImGui::PopID();
    }

    if (m_ConsoleAutoScroll && atBottom) {
        ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();

    ImGui::Separator();

    // Command bar
    CommandBarState cbState{&m_ConsoleHistory, &m_ConsoleHistoryIndex};
    ImGui::SetNextItemWidth(-70.0f);
    const ImGuiInputTextFlags inputFlags =
        ImGuiInputTextFlags_EnterReturnsTrue |
        ImGuiInputTextFlags_CallbackCompletion |
        ImGuiInputTextFlags_CallbackHistory;
    bool execute = ImGui::InputTextWithHint(
        "##ConsoleCommand",
        "Command or CVar (Tab to autocomplete, 'help' for list)...",
        m_ConsoleCommand,
        sizeof(m_ConsoleCommand),
        inputFlags,
        CommandInputCallback,
        &cbState);
    ImGui::SameLine();
    if (ImGui::Button("Run", ImVec2(-FLT_MIN, 0.0f))) {
        execute = true;
    }

    if (execute && m_ConsoleCommand[0] != '\0') {
        const std::string cmdLine(m_ConsoleCommand);
        m_ConsoleCommand[0] = '\0';
        if (m_ConsoleHistory.empty() || m_ConsoleHistory.back() != cmdLine) {
            m_ConsoleHistory.push_back(cmdLine);
        }
        m_ConsoleHistoryIndex = -1;
        hyko::Info("> {}", cmdLine);
        const hyko::CommandExecResult result = hyko::CVarRegistry::Global().Execute(cmdLine);
        if (!result.output.empty()) {
            std::istringstream iss(result.output);
            std::string outLine;
            while (std::getline(iss, outLine)) {
                if (!outLine.empty()) {
                    if (result.ok) {
                        hyko::Info("{}", outLine);
                    } else {
                        hyko::Error("{}", outLine);
                    }
                }
            }
        }
        ImGui::SetKeyboardFocusHere(-1);
    }

    ImGui::End();
}
