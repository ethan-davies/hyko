#include "tools/NativeFileDialog.h"

#include "hyko/Log.h"

#include <system_error>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <ole2.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <thread>
#else
#include <cstdio>
#include <cstdlib>
#endif

namespace hyko {
namespace {

void* g_DialogOwner = nullptr;

#if defined(_WIN32)

std::wstring FilterString(const std::vector<FileFilter>& filters) {
    std::wstring result;
    for (const FileFilter& filter : filters) {
        const std::wstring label = std::filesystem::path(filter.label).wstring();
        const std::wstring pattern = std::filesystem::path(filter.pattern).wstring();
        result.append(label);
        result.push_back(L'\0');
        result.append(pattern);
        result.push_back(L'\0');
    }
    result.push_back(L'\0');
    return result;
}

std::wstring DefaultExtension(const std::vector<FileFilter>& filters) {
    if (filters.empty()) {
        return {};
    }
    const std::string& pattern = filters.front().pattern;
    const std::size_t star = pattern.find("*.");
    if (star == std::string::npos) {
        return {};
    }
    std::string extension = pattern.substr(star + 2);
    const std::size_t end = extension.find_first_of("; ");
    if (end != std::string::npos) {
        extension.resize(end);
    }
    return std::filesystem::path(extension).wstring();
}

std::filesystem::path PreparedFolder(const std::filesystem::path& startDirectory) {
    if (startDirectory.empty()) {
        return {};
    }
    std::error_code error;
    std::filesystem::create_directories(startDirectory, error);
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(startDirectory, error);
    return error ? startDirectory : canonical;
}

enum class DialogStatus { Chosen, Cancelled, Unavailable };

struct DialogOutcome {
    DialogStatus status = DialogStatus::Unavailable;
    std::filesystem::path path;
};

struct DialogRequest {
    bool save = false;
    bool pickFolder = false;
    std::vector<FileFilter> filters;
    std::filesystem::path folder;
    std::string defaultName;
};

// Must run on the thread that called OleInitialize. A null owner keeps the shell
// dialog from subclassing or sending messages to the GLFW window.
DialogOutcome ShowLegacyDialog(const DialogRequest& request) {
    DialogOutcome outcome;
    const std::filesystem::path suggested = request.folder.empty() || request.defaultName.empty()
        ? std::filesystem::path(request.defaultName)
        : request.folder / request.defaultName;
    wchar_t buffer[4096] = {};
    const std::wstring suggestedWide = suggested.wstring();
    wcsncpy(buffer, suggestedWide.c_str(), 4095);
    buffer[4095] = L'\0';

    std::wstring filter = FilterString(request.filters);
    std::wstring initial = request.folder.wstring();
    std::wstring title = request.save ? L"Save" : L"Open";
    std::wstring extension = DefaultExtension(request.filters);

    OPENFILENAMEW dialog = {};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = nullptr;
    dialog.lpstrFilter = filter.c_str();
    dialog.lpstrFile = buffer;
    dialog.nMaxFile = 4096;
    dialog.lpstrInitialDir = initial.empty() ? nullptr : initial.c_str();
    dialog.lpstrTitle = title.c_str();
    dialog.lpstrDefExt = extension.empty() ? nullptr : extension.c_str();
    dialog.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | OFN_ENABLESIZING;
    if (request.save) {
        dialog.Flags |= OFN_OVERWRITEPROMPT;
    } else {
        dialog.Flags |= OFN_FILEMUSTEXIST;
    }

    const BOOL chosen = request.save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog);
    if (!chosen) {
        if (CommDlgExtendedError() == 0) {
            outcome.status = DialogStatus::Cancelled;
        }
        return outcome;
    }
    outcome.status = DialogStatus::Chosen;
    outcome.path = std::filesystem::path(buffer);
    return outcome;
}

DialogOutcome ShowExplorerDialog(const DialogRequest& request) {
    DialogOutcome outcome;
    IFileDialog* dialog = nullptr;
    const HRESULT created = CoCreateInstance(
        request.save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_IFileDialog,
        reinterpret_cast<void**>(&dialog));
    if (FAILED(created) || dialog == nullptr) {
        return outcome;
    }

    DWORD options = 0;
    dialog->GetOptions(&options);
    options |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR;
    if (request.pickFolder) {
        // The open dialog starts with FOS_FILEMUSTEXIST. Leaving it set makes a folder picker hang.
        options |= FOS_PICKFOLDERS;
        options &= ~static_cast<DWORD>(FOS_FILEMUSTEXIST);
    } else {
        options |= request.save ? FOS_OVERWRITEPROMPT : FOS_FILEMUSTEXIST;
    }
    dialog->SetOptions(options);
    dialog->SetTitle(request.pickFolder ? L"Select Folder" : (request.save ? L"Save" : L"Open"));

    std::vector<std::wstring> names;
    std::vector<std::wstring> patterns;
    names.reserve(request.filters.size());
    patterns.reserve(request.filters.size());
    for (const FileFilter& filter : request.filters) {
        names.push_back(std::filesystem::path(filter.label).wstring());
        patterns.push_back(std::filesystem::path(filter.pattern).wstring());
    }
    std::vector<COMDLG_FILTERSPEC> specs;
    specs.reserve(names.size());
    for (std::size_t index = 0; index < names.size(); ++index) {
        specs.push_back(COMDLG_FILTERSPEC{names[index].c_str(), patterns[index].c_str()});
    }
    if (!request.pickFolder && !specs.empty()) {
        dialog->SetFileTypes(static_cast<UINT>(specs.size()), specs.data());
        dialog->SetFileTypeIndex(1);
    }
    const std::wstring extension = DefaultExtension(request.filters);
    if (!request.pickFolder && !extension.empty()) {
        dialog->SetDefaultExtension(extension.c_str());
    }

    if (!request.folder.empty()) {
        IShellItem* item = nullptr;
        const HRESULT folderResult = SHCreateItemFromParsingName(
            request.folder.wstring().c_str(),
            nullptr,
            IID_IShellItem,
            reinterpret_cast<void**>(&item));
        if (SUCCEEDED(folderResult) && item != nullptr) {
            dialog->SetFolder(item);
            item->Release();
        }
    }
    if (!request.pickFolder && !request.defaultName.empty()) {
        dialog->SetFileName(std::filesystem::path(request.defaultName).wstring().c_str());
    }

    const HRESULT shown = dialog->Show(nullptr);
    if (shown == HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
        outcome.status = DialogStatus::Cancelled;
    } else if (SUCCEEDED(shown)) {
        IShellItem* result = nullptr;
        if (SUCCEEDED(dialog->GetResult(&result)) && result != nullptr) {
            PWSTR text = nullptr;
            if (SUCCEEDED(result->GetDisplayName(SIGDN_FILESYSPATH, &text)) && text != nullptr) {
                outcome.status = DialogStatus::Chosen;
                outcome.path = std::filesystem::path(text);
                CoTaskMemFree(text);
            }
            result->Release();
        }
    }
    dialog->Release();
    return outcome;
}

DialogOutcome ShowShellDialog(const DialogRequest& request) {
    const DialogOutcome outcome = ShowExplorerDialog(request);
    if (outcome.status != DialogStatus::Unavailable || request.pickFolder) {
        return outcome;
    }
    return ShowLegacyDialog(request);
}

// The shell dialog is created on a background thread, so it cannot use the editor
// window as its owner. Bring the first dialog window forward; the editor thread
// has already allowed this process to take the foreground.
HHOOK g_ForegroundHook = nullptr;
bool g_BroughtDialogForward = false;

LRESULT CALLBACK ForegroundHookProc(int code, WPARAM wParam, LPARAM lParam) {
    (void)lParam;
    if (code == HCBT_ACTIVATE && !g_BroughtDialogForward) {
        g_BroughtDialogForward = true;
        SetForegroundWindow(reinterpret_cast<HWND>(wParam));
    }
    return CallNextHookEx(g_ForegroundHook, code, wParam, lParam);
}

struct ForegroundHook {
    ForegroundHook() {
        g_BroughtDialogForward = false;
        g_ForegroundHook = SetWindowsHookExW(WH_CBT, ForegroundHookProc, nullptr, GetCurrentThreadId());
    }

    ~ForegroundHook() {
        if (g_ForegroundHook != nullptr) {
            UnhookWindowsHookEx(g_ForegroundHook);
            g_ForegroundHook = nullptr;
        }
    }

    ForegroundHook(const ForegroundHook&) = delete;
    ForegroundHook& operator=(const ForegroundHook&) = delete;
};

struct DisabledEditorWindow {
    HWND hwnd = nullptr;

    explicit DisabledEditorWindow(HWND window)
        : hwnd(window) {
        if (hwnd == nullptr) {
            return;
        }
        ReleaseCapture();
        EnableWindow(hwnd, FALSE);
    }

    ~DisabledEditorWindow() {
        if (hwnd == nullptr) {
            return;
        }
        EnableWindow(hwnd, TRUE);
        SetForegroundWindow(hwnd);
    }

    DisabledEditorWindow(const DisabledEditorWindow&) = delete;
    DisabledEditorWindow& operator=(const DisabledEditorWindow&) = delete;
};

// Showing the shell dialog on the editor thread deadlocks: its loop re-enters the
// GLFW window, and the audio engine's WASAPI objects are also bound to that thread.
// This thread only pumps messages so Windows does not treat the editor as hung.
DialogOutcome RunShellDialog(DialogRequest request) {
    DialogOutcome outcome;
    const HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (done == nullptr) {
        return outcome;
    }
    struct CloseEvent {
        HANDLE handle = nullptr;
        explicit CloseEvent(HANDLE event)
            : handle(event) {}
        ~CloseEvent() {
            if (handle != nullptr) {
                CloseHandle(handle);
            }
        }
        CloseEvent(const CloseEvent&) = delete;
        CloseEvent& operator=(const CloseEvent&) = delete;
    } closeEvent(done);

    const HWND owner = g_DialogOwner != nullptr ? static_cast<HWND>(g_DialogOwner) : nullptr;
    DisabledEditorWindow disabled(owner);
    AllowSetForegroundWindow(ASFW_ANY);

    std::thread worker([request = std::move(request), &outcome, done]() {
        struct SignalDone {
            HANDLE event = nullptr;
            ~SignalDone() {
                if (event != nullptr) {
                    SetEvent(event);
                }
            }
        } signal{done};

        const HRESULT ole = OleInitialize(nullptr);
        const bool releaseOle = ole == S_OK || ole == S_FALSE;
        if (FAILED(ole)) {
            return;
        }
        try {
            const ForegroundHook foreground;
            outcome = ShowShellDialog(request);
            (void)foreground;
        } catch (...) {
            outcome = {};
        }
        if (releaseOle) {
            OleUninitialize();
        }
    });

    for (;;) {
        const DWORD wait = MsgWaitForMultipleObjects(1, &done, FALSE, INFINITE, QS_ALLINPUT);
        if (wait == WAIT_OBJECT_0) {
            break;
        }
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) {
                PostQuitMessage(static_cast<int>(message.wParam));
                continue;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (wait == WAIT_FAILED) {
            if (WaitForSingleObject(done, 0) == WAIT_OBJECT_0) {
                break;
            }
            Sleep(1);
        }
    }
    worker.join();
    return outcome;
}

std::optional<std::filesystem::path> ShowWindowsDialog(
    bool save,
    std::vector<FileFilter> filters,
    const std::filesystem::path& startDirectory,
    const std::string& defaultName) {
    const std::filesystem::path folder = PreparedFolder(startDirectory);
    DialogRequest request;
    request.save = save;
    request.filters = std::move(filters);
    request.folder = folder;
    request.defaultName = defaultName;
    const DialogOutcome outcome = RunShellDialog(std::move(request));
    if (outcome.status == DialogStatus::Chosen) {
        return outcome.path;
    }
    if (outcome.status == DialogStatus::Unavailable) {
        Error("The file dialog could not open");
    }
    return std::nullopt;
}

std::filesystem::path ExistingFolder(const std::filesystem::path& startDirectory) {
    if (startDirectory.empty()) {
        return {};
    }
    std::error_code error;
    if (!std::filesystem::is_directory(startDirectory, error) || error) {
        return {};
    }
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(startDirectory, error);
    return error ? startDirectory : canonical;
}

std::optional<std::filesystem::path> ShowWindowsFolder(const std::filesystem::path& startDirectory) {
    DialogRequest request;
    request.pickFolder = true;
    request.folder = ExistingFolder(startDirectory);
    const DialogOutcome outcome = RunShellDialog(std::move(request));
    if (outcome.status == DialogStatus::Chosen) {
        return outcome.path;
    }
    if (outcome.status != DialogStatus::Cancelled) {
        Error("The folder dialog could not open");
    }
    return std::nullopt;
}

void OpenWindowsPath(const std::filesystem::path& path) {
    ShellExecuteW(nullptr, L"open", path.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void RevealWindowsPath(const std::filesystem::path& path) {
    std::error_code error;
    const bool directory = std::filesystem::is_directory(path, error) && !error;
    if (directory) {
        ShellExecuteW(nullptr, L"explore", path.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return;
    }
    const std::wstring parameters = L"/select,\"" + path.wstring() + L"\"";
    ShellExecuteW(nullptr, L"open", L"explorer.exe", parameters.c_str(), nullptr, SW_SHOWNORMAL);
}

#else

std::filesystem::path RememberedDirectory() {
    std::error_code error;
    return std::filesystem::current_path(error);
}

void RestoreDirectory(const std::filesystem::path& directory) {
    if (directory.empty()) {
        return;
    }
    std::error_code error;
    std::filesystem::current_path(directory, error);
}

std::string ShellQuote(const std::string& text) {
    std::string quoted = "'";
    for (char character : text) {
        if (character == '\'') {
            quoted += "'\\''";
        } else {
            quoted += character;
        }
    }
    quoted += "'";
    return quoted;
}

std::string RunCommand(const std::string& command) {
    FILE* pipe = popen(command.c_str(), "r");
    if (pipe == nullptr) {
        return {};
    }
    std::string output;
    char buffer[512];
    while (std::fgets(buffer, sizeof(buffer), pipe) != nullptr) {
        output += buffer;
    }
    const int status = pclose(pipe);
    if (status != 0) {
        return {};
    }
    while (!output.empty() && (output.back() == '\n' || output.back() == '\r')) {
        output.pop_back();
    }
    return output;
}

#if !defined(__APPLE__)
bool CommandExists(const char* name) {
    const std::string command = std::string("command -v ") + name + " >/dev/null 2>&1";
    return std::system(command.c_str()) == 0;
}

std::string FilterPattern(const std::vector<FileFilter>& filters) {
    std::string pattern;
    for (const FileFilter& filter : filters) {
        if (!pattern.empty()) {
            pattern += ' ';
        }
        pattern += filter.pattern;
    }
    return pattern;
}
#endif

std::optional<std::filesystem::path> ShowUnixDialog(
    bool save,
    const std::vector<FileFilter>& filters,
    const std::filesystem::path& startDirectory,
    const std::string& defaultName) {
    const std::filesystem::path previous = RememberedDirectory();
    std::filesystem::path start = startDirectory;
    if (!defaultName.empty()) {
        start /= defaultName;
    }
    const std::string quotedStart = ShellQuote(start.string().empty() ? std::string(".") : start.string());
    std::string command;

#if defined(__APPLE__)
    const auto appleString = [](const std::string& text) {
        std::string quoted = "\"";
        for (char character : text) {
            if (character == '\\' || character == '"') {
                quoted += '\\';
            }
            quoted += character;
        }
        quoted += '"';
        return quoted;
    };
    std::string script = save ? "POSIX path of (choose file name" : "POSIX path of (choose file";
    script += " with prompt ";
    script += save ? "\"Save\"" : "\"Open\"";
    if (!defaultName.empty() && save) {
        script += " default name ";
        script += appleString(defaultName);
    }
    if (!startDirectory.empty()) {
        script += " default location POSIX file ";
        script += appleString(startDirectory.string());
    }
    script += ")";
    command = "osascript -e " + ShellQuote(script);
    (void)filters;
    (void)quotedStart;
#else
    if (CommandExists("zenity")) {
        command = save ? "zenity --file-selection --save --confirm-overwrite" : "zenity --file-selection";
        command += " --title=";
        command += save ? "Save" : "Open";
        command += " --filename=";
        command += quotedStart;
        const std::string pattern = FilterPattern(filters);
        if (!pattern.empty()) {
            command += " --file-filter=";
            command += ShellQuote(pattern);
        }
    } else if (CommandExists("kdialog")) {
        command = save ? "kdialog --getsavefilename " : "kdialog --getopenfilename ";
        command += quotedStart;
        const std::string pattern = FilterPattern(filters);
        if (!pattern.empty()) {
            command += " ";
            command += ShellQuote(pattern);
        }
    } else {
        Error("Install zenity or kdialog to open the system file dialog");
        RestoreDirectory(previous);
        return std::nullopt;
    }
#endif

    const std::string chosen = RunCommand(command);
    RestoreDirectory(previous);
    if (chosen.empty()) {
        return std::nullopt;
    }
    return std::filesystem::path(chosen);
}

std::optional<std::filesystem::path> ShowUnixFolder(const std::filesystem::path& startDirectory) {
    const std::filesystem::path previous = RememberedDirectory();
    const std::string quotedStart = ShellQuote(startDirectory.string().empty() ? std::string(".") : startDirectory.string());
    std::string command;

#if defined(__APPLE__)
    const auto appleString = [](const std::string& text) {
        std::string quoted = "\"";
        for (char character : text) {
            if (character == '\\' || character == '"') {
                quoted += '\\';
            }
            quoted += character;
        }
        quoted += '"';
        return quoted;
    };
    std::string script = "POSIX path of (choose folder with prompt \"Select Folder\"";
    if (!startDirectory.empty()) {
        script += " default location POSIX file ";
        script += appleString(startDirectory.string());
    }
    script += ")";
    command = "osascript -e " + ShellQuote(script);
    (void)quotedStart;
#else
    if (CommandExists("zenity")) {
        command = "zenity --file-selection --directory --title=Select Folder --filename=";
        command += quotedStart;
    } else if (CommandExists("kdialog")) {
        command = "kdialog --getexistingdirectory ";
        command += quotedStart;
    } else {
        Error("Install zenity or kdialog to open the system file dialog");
        RestoreDirectory(previous);
        return std::nullopt;
    }
#endif

    const std::string chosen = RunCommand(command);
    RestoreDirectory(previous);
    if (chosen.empty()) {
        return std::nullopt;
    }
    return std::filesystem::path(chosen);
}

void OpenUnixPath(const std::filesystem::path& path) {
    const std::string quoted = ShellQuote(path.string());
#if defined(__APPLE__)
    std::system(("open " + quoted).c_str());
#else
    std::system(("xdg-open " + quoted).c_str());
#endif
}

void RevealUnixPath(const std::filesystem::path& path) {
#if defined(__APPLE__)
    const std::string quoted = ShellQuote(path.string());
    std::system(("open -R " + quoted).c_str());
#else
    std::error_code error;
    const bool directory = std::filesystem::is_directory(path, error) && !error;
    const std::filesystem::path target = directory || path.parent_path().empty() ? path : path.parent_path();
    const std::string quoted = ShellQuote(target.string());
    std::system(("xdg-open " + quoted).c_str());
#endif
}

#endif

}  // namespace

void SetNativeDialogOwner(void* owner) {
    g_DialogOwner = owner;
}

std::optional<std::filesystem::path> OpenNativeFile(
    std::vector<FileFilter> filters,
    const std::filesystem::path& startDirectory) {
#if defined(_WIN32)
    return ShowWindowsDialog(false, std::move(filters), startDirectory, {});
#else
    return ShowUnixDialog(false, filters, startDirectory, {});
#endif
}

std::optional<std::filesystem::path> SaveNativeFile(
    std::vector<FileFilter> filters,
    const std::filesystem::path& startDirectory,
    const std::string& defaultName) {
#if defined(_WIN32)
    return ShowWindowsDialog(true, std::move(filters), startDirectory, defaultName);
#else
    return ShowUnixDialog(true, filters, startDirectory, defaultName);
#endif
}

std::optional<std::filesystem::path> PickNativeFolder(const std::filesystem::path& startDirectory) {
#if defined(_WIN32)
    return ShowWindowsFolder(startDirectory);
#else
    return ShowUnixFolder(startDirectory);
#endif
}

void RevealNativePath(const std::filesystem::path& path) {
    if (path.empty()) {
        return;
    }
#if defined(_WIN32)
    RevealWindowsPath(path);
#else
    RevealUnixPath(path);
#endif
}

void OpenNativePath(const std::filesystem::path& path) {
    if (path.empty()) {
        return;
    }
#if defined(_WIN32)
    OpenWindowsPath(path);
#else
    OpenUnixPath(path);
#endif
}

}  // namespace hyko
