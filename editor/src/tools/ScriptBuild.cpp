#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif

#include "tools/ScriptBuild.h"

#include "hyko/Log.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;
#endif

namespace {

#if defined(_WIN32)
std::wstring Widen(std::string_view text) {
    return std::filesystem::path(std::string(text)).wstring();
}

std::wstring Quote(const std::wstring& text) {
    std::wstring out = L"\"";
    for (wchar_t character : text) {
        if (character == L'"') {
            out += L'\\';
        }
        out += character;
    }
    out += L'"';
    return out;
}
#else
std::string ShellQuote(const std::string& text) {
    std::string quoted = "'";
    for (const char character : text) {
        if (character == '\'') {
            quoted += "'\\''";
        } else {
            quoted += character;
        }
    }
    quoted += "'";
    return quoted;
}

int SpawnSetDirectory(posix_spawn_file_actions_t* actions, const char* path) {
#if defined(__APPLE__) || defined(__GLIBC__)
    return posix_spawn_file_actions_addchdir_np(actions, path);
#else
    return posix_spawn_file_actions_addchdir(actions, path);
#endif
}
#endif

void LogBuildLine(const std::string& line) {
    if (line.empty()) {
        return;
    }
    std::string lower = line;
    for (char& character : lower) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    if (lower.find("error") != std::string::npos) {
        hyko::Error("{}", line);
    } else if (lower.find("warning") != std::string::npos) {
        hyko::Warn("{}", line);
    } else {
        hyko::Info("{}", line);
    }
}

bool LooksLikeLibrary(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::is_regular_file(path, error) && !error;
}

#if defined(_WIN32)

int RunProcess(const std::wstring& command, const std::filesystem::path& directory, const std::function<void(const std::string&)>& onLine) {
    SECURITY_ATTRIBUTES security{};
    security.nLength = sizeof(security);
    security.bInheritHandle = TRUE;
    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    if (CreatePipe(&readPipe, &writePipe, &security, 0) == 0) {
        return 1;
    }
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    startup.hStdOutput = writePipe;
    startup.hStdError = writePipe;
    startup.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION process{};
    std::wstring mutableCommand = command;
    const std::wstring folder = directory.wstring();
    const BOOL started = CreateProcessW(
        nullptr,
        mutableCommand.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        folder.c_str(),
        &startup,
        &process);
    CloseHandle(writePipe);
    if (started == 0) {
        CloseHandle(readPipe);
        return 1;
    }

    std::string pending;
    char buffer[512];
    DWORD read = 0;
    while (ReadFile(readPipe, buffer, sizeof(buffer), &read, nullptr) != 0 && read > 0) {
        pending.append(buffer, buffer + read);
        std::size_t newline = pending.find('\n');
        while (newline != std::string::npos) {
            std::string line = pending.substr(0, newline);
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            onLine(line);
            pending.erase(0, newline + 1);
            newline = pending.find('\n');
        }
    }
    if (!pending.empty()) {
        onLine(pending);
    }
    CloseHandle(readPipe);
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);
    return static_cast<int>(code);
}

#else

int RunProcess(const std::string& command, const std::filesystem::path& directory, const std::function<void(const std::string&)>& onLine) {
    int pipes[2] = {-1, -1};
    if (pipe(pipes) != 0) {
        return 1;
    }
    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions) != 0) {
        close(pipes[0]);
        close(pipes[1]);
        return 1;
    }
    bool ready = posix_spawn_file_actions_adddup2(&actions, pipes[1], STDOUT_FILENO) == 0;
    ready = ready && posix_spawn_file_actions_adddup2(&actions, pipes[1], STDERR_FILENO) == 0;
    ready = ready && posix_spawn_file_actions_addclose(&actions, pipes[0]) == 0;
    ready = ready && posix_spawn_file_actions_addclose(&actions, pipes[1]) == 0;
    if (!directory.empty()) {
        ready = ready && SpawnSetDirectory(&actions, directory.c_str()) == 0;
    }
    std::string mutableCommand = command;
    char* argv[] = {const_cast<char*>("sh"), const_cast<char*>("-c"), mutableCommand.data(), nullptr};
    pid_t pid = 0;
    const int spawned = ready ? posix_spawn(&pid, "/bin/sh", &actions, nullptr, argv, environ) : 1;
    posix_spawn_file_actions_destroy(&actions);
    close(pipes[1]);
    if (!ready || spawned != 0) {
        close(pipes[0]);
        return 1;
    }
    std::string pending;
    char buffer[512];
    while (true) {
        const ssize_t read = ::read(pipes[0], buffer, sizeof(buffer));
        if (read <= 0) {
            break;
        }
        pending.append(buffer, buffer + read);
        std::size_t newline = pending.find('\n');
        while (newline != std::string::npos) {
            std::string line = pending.substr(0, newline);
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            onLine(line);
            pending.erase(0, newline + 1);
            newline = pending.find('\n');
        }
    }
    if (!pending.empty()) {
        onLine(pending);
    }
    close(pipes[0]);
    int status = 1;
    waitpid(pid, &status, 0);
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    return 1;
}

#endif

}  // namespace

ScriptBuild::~ScriptBuild() {
    if (m_Thread.joinable()) {
        m_Thread.join();
    }
}

bool ScriptBuild::Running() const {
    std::lock_guard lock(m_Mutex);
    return m_Running;
}

void ScriptBuild::Push(const std::string& line) {
    std::lock_guard lock(m_Mutex);
    m_Pending.push_back(line);
}

static bool SourceFile(const std::filesystem::path& path) {
    std::string extension = path.extension().string();
    for (char& character : extension) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    if (extension == ".cpp" || extension == ".h" || extension == ".hpp" || extension == ".cxx" || extension == ".cc" || extension == ".c") {
        return true;
    }
    std::string name = path.filename().string();
    for (char& character : name) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return name == "cmakelists.txt";
}

std::filesystem::path ScriptBuild::FindLibrary(const std::filesystem::path& scriptsDir) {
    const std::filesystem::path build = scriptsDir / "build";
    const std::filesystem::path config(HYKO_BUILD_CONFIG);
    const char* names[] = {"game.dll", "libgame.dll", "game.so", "libgame.so", "game.dylib", "libgame.dylib"};
    for (const char* name : names) {
        const std::filesystem::path direct = build / name;
        if (LooksLikeLibrary(direct)) {
            return direct;
        }
        const std::filesystem::path configured = build / config / name;
        if (LooksLikeLibrary(configured)) {
            return configured;
        }
    }
    return {};
}

namespace {

std::string Lower(std::string text) {
    for (char& character : text) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return text;
}

std::string ToolName(std::string_view path) {
    std::string text = Lower(std::string(path));
    for (char& character : text) {
        if (character == '\\') {
            character = '/';
        }
    }
    const std::size_t slash = text.find_last_of('/');
    if (slash != std::string::npos) {
        text.erase(0, slash + 1);
    }
    if (text.ends_with(".exe")) {
        text.resize(text.size() - 4);
    }
    return text;
}

std::string CacheEntry(const std::filesystem::path& cache, std::string_view key) {
    std::ifstream input(cache);
    if (!input) {
        return {};
    }
    const std::string prefix = std::string(key) + ":";
    std::string fallback;
    std::string line;
    while (std::getline(input, line)) {
        if (line.empty() || line[0] == '#' || line[0] == '/') {
            continue;
        }
        if (!line.starts_with(prefix)) {
            continue;
        }
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos || eq < prefix.size()) {
            continue;
        }
        const std::string_view type(line.data() + prefix.size(), eq - prefix.size());
        std::string value = line.substr(eq + 1);
        while (!value.empty() && (value.back() == '\r' || value.back() == ' ' || value.back() == '\t')) {
            value.pop_back();
        }
        if (type == "UNINITIALIZED") {
            fallback = std::move(value);
            continue;
        }
        if (type == "INTERNAL") {
            continue;
        }
        return value;
    }
    return fallback;
}

bool BoolMatches(std::string_view cached, bool wanted) {
    const std::string text = Lower(std::string(cached));
    const bool on = text == "on" || text == "1" || text == "true" || text == "yes";
    const bool off = text == "off" || text == "0" || text == "false" || text == "no";
    if (!on && !off) {
        return true;
    }
    return on == wanted;
}

bool LibraryUsesSanitizer(const std::filesystem::path& library) {
    std::ifstream input(library, std::ios::binary);
    if (!input) {
        return false;
    }
    input.seekg(0, std::ios::end);
    const std::streamoff size = input.tellg();
    if (size <= 0) {
        return false;
    }
    std::string data(static_cast<std::size_t>(size), '\0');
    input.seekg(0);
    input.read(data.data(), size);
    return data.find("clang_rt.asan") != std::string::npos || data.find("libasan") != std::string::npos;
}

}  // namespace

bool ScriptBuild::StaleToolchain(const std::filesystem::path& scriptsDir) {
#if HYKO_SANITIZE
    constexpr bool hostSanitized = true;
#else
    constexpr bool hostSanitized = false;
#endif
    const std::filesystem::path library = FindLibrary(scriptsDir);
    if (!library.empty() && LibraryUsesSanitizer(library) != hostSanitized) {
        return true;
    }
    const std::filesystem::path cache = scriptsDir / "build" / "CMakeCache.txt";
    std::error_code error;
    if (!std::filesystem::is_regular_file(cache, error) || error) {
        return false;
    }
    const std::string cachedSanitize = CacheEntry(cache, "HYKO_SANITIZE");
    if (!cachedSanitize.empty() && !BoolMatches(cachedSanitize, hostSanitized)) {
        return true;
    }
    const std::string cachedCompiler = CacheEntry(cache, "CMAKE_CXX_COMPILER");
    const std::string hostCompiler = HYKO_CXX_COMPILER;
    return !cachedCompiler.empty() && !hostCompiler.empty() && ToolName(cachedCompiler) != ToolName(hostCompiler);
}

static bool IsCMakeLists(const std::string& relativePath) {
    std::string lower = relativePath;
    for (char& character : lower) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return lower == "cmakelists.txt" || lower.ends_with("/cmakelists.txt");
}

bool ScriptBuild::SourceSnapshot::SameFileList(const SourceSnapshot& other) const {
    if (files.size() != other.files.size()) {
        return false;
    }
    for (std::size_t index = 0; index < files.size(); ++index) {
        if (files[index].relativePath != other.files[index].relativePath) {
            return false;
        }
    }
    return true;
}

bool ScriptBuild::SourceSnapshot::CMakeListsChanged(const SourceSnapshot& other) const {
    auto findCMake = [](const SourceSnapshot& snapshot, std::vector<const SourceEntry*>& out) {
        for (const SourceEntry& entry : snapshot.files) {
            if (IsCMakeLists(entry.relativePath)) {
                out.push_back(&entry);
            }
        }
    };
    std::vector<const SourceEntry*> a;
    std::vector<const SourceEntry*> b;
    findCMake(*this, a);
    findCMake(other, b);
    if (a.size() != b.size()) {
        return true;
    }
    for (std::size_t index = 0; index < a.size(); ++index) {
        if (*a[index] != *b[index]) {
            return true;
        }
    }
    return false;
}

ScriptBuild::SourceSnapshot ScriptBuild::SnapshotSources(const std::filesystem::path& scriptsDir) {
    SourceSnapshot snapshot;
    std::error_code error;
    if (!std::filesystem::is_directory(scriptsDir, error) || error) {
        return snapshot;
    }
    const auto consider = [&](const std::filesystem::path& file) {
        if (!SourceFile(file)) {
            return;
        }
        const auto written = std::filesystem::last_write_time(file, error);
        if (error) {
            error.clear();
            return;
        }
        const std::uintmax_t size = std::filesystem::file_size(file, error);
        if (error) {
            error.clear();
            return;
        }
        const std::filesystem::path rel = std::filesystem::relative(file, scriptsDir, error);
        if (error) {
            error.clear();
            return;
        }
        snapshot.files.push_back(SourceEntry{rel.generic_string(), written, size});
        if (!snapshot.newest || written > *snapshot.newest) {
            snapshot.newest = written;
        }
    };
    const auto walk = [&](auto& self, const std::filesystem::path& directory) -> void {
        std::error_code iterError;
        for (std::filesystem::directory_iterator it(directory, std::filesystem::directory_options::skip_permission_denied, iterError), end;
             !iterError && it != end;
             it.increment(iterError)) {
            std::error_code entryError;
            if (it->is_directory(entryError)) {
                const std::filesystem::path name = it->path().filename();
                if (name == "build" || name == "hot" || name == "CMakeFiles" || name == ".git") {
                    continue;
                }
                self(self, it->path());
                continue;
            }
            if (!entryError) {
                consider(it->path());
            }
        }
    };
    walk(walk, scriptsDir);
    std::sort(snapshot.files.begin(), snapshot.files.end(), [](const SourceEntry& a, const SourceEntry& b) {
        return a.relativePath < b.relativePath;
    });
    return snapshot;
}

std::optional<std::filesystem::file_time_type> ScriptBuild::NewestSource(const std::filesystem::path& scriptsDir) {
    return SnapshotSources(scriptsDir).newest;
}

int ScriptBuild::Run(const std::filesystem::path& scriptsDir, bool forceConfigure) {
    const std::filesystem::path build = scriptsDir / "build";
    const std::string sanitize = HYKO_SANITIZE ? "ON" : "OFF";
    std::error_code cacheError;
    const bool hasCache = std::filesystem::is_regular_file(build / "CMakeCache.txt", cacheError) && !cacheError;
    const bool toolchain = StaleToolchain(scriptsDir);
    const bool needConfigure = forceConfigure || !hasCache || toolchain;
    if (toolchain && hasCache) {
        // CMake will not switch compilers in an existing cache. Drop it so the
        // next configure uses this editor's compiler and sanitizer flags.
        Push("Script library does not match this editor; reconfiguring");
        std::error_code removeError;
        std::filesystem::remove(build / "CMakeCache.txt", removeError);
        std::filesystem::remove_all(build / "CMakeFiles", removeError);
        std::filesystem::remove(build / "build.ninja", removeError);
        std::filesystem::remove(build / ".ninja_deps", removeError);
        std::filesystem::remove(build / ".ninja_log", removeError);
    }
#if defined(_WIN32)
    if (needConfigure) {
        std::wstring configure = L"cmake -S " + Quote(scriptsDir.wstring()) + L" -B " + Quote(build.wstring()) + L" -G " +
            Quote(Widen(HYKO_GENERATOR));
#if !HYKO_MULTI_CONFIG
        configure += L" -DCMAKE_BUILD_TYPE=" + Quote(Widen(HYKO_BUILD_CONFIG));
#endif
        configure += L" -DCMAKE_C_COMPILER=" + Quote(Widen(HYKO_C_COMPILER));
        configure += L" -DCMAKE_CXX_COMPILER=" + Quote(Widen(HYKO_CXX_COMPILER));
        configure += L" -DHYKO_INCLUDE_DIR=" + Quote(Widen(HYKO_INCLUDE_DIR));
        configure += L" -DHYKO_SANITIZE=" + Quote(Widen(sanitize));
        Push("cmake configure");
        const int configured = RunProcess(configure, scriptsDir, [this](const std::string& line) { Push(line); });
        if (configured != 0) {
            return configured;
        }
    }
    std::wstring buildCommand = L"cmake --build " + Quote(build.wstring());
#if HYKO_MULTI_CONFIG
    buildCommand += L" --config " + Quote(Widen(HYKO_BUILD_CONFIG));
#endif
    Push("cmake --build");
    return RunProcess(buildCommand, scriptsDir, [this](const std::string& line) { Push(line); });
#else
    if (needConfigure) {
        std::string configure = "cmake -S " + ShellQuote(scriptsDir.string()) + " -B " + ShellQuote(build.string()) + " -G " +
            ShellQuote(HYKO_GENERATOR);
#if !HYKO_MULTI_CONFIG
        configure += " -DCMAKE_BUILD_TYPE=" + ShellQuote(HYKO_BUILD_CONFIG);
#endif
        configure += " -DCMAKE_C_COMPILER=" + ShellQuote(HYKO_C_COMPILER);
        configure += " -DCMAKE_CXX_COMPILER=" + ShellQuote(HYKO_CXX_COMPILER);
        configure += " -DHYKO_INCLUDE_DIR=" + ShellQuote(HYKO_INCLUDE_DIR);
        configure += " -DHYKO_SANITIZE=" + ShellQuote(sanitize);
        Push("cmake configure");
        const int configured = RunProcess(configure, scriptsDir, [this](const std::string& line) { Push(line); });
        if (configured != 0) {
            return configured;
        }
    }
    std::string buildCommand = "cmake --build " + ShellQuote(build.string());
#if HYKO_MULTI_CONFIG
    buildCommand += " --config " + ShellQuote(HYKO_BUILD_CONFIG);
#endif
    Push("cmake --build");
    return RunProcess(buildCommand, scriptsDir, [this](const std::string& line) { Push(line); });
#endif
}

bool ScriptBuild::Start(const std::filesystem::path& scriptsDir, bool forceConfigure) {
    {
        std::lock_guard lock(m_Mutex);
        if (m_Running) {
            return false;
        }
    }
    if (m_Thread.joinable()) {
        m_Thread.join();
    }
    {
        std::lock_guard lock(m_Mutex);
        if (m_Running) {
            return false;
        }
        m_Running = true;
        m_Finished = false;
        m_Succeeded = false;
        m_ExitCode = 1;
        m_Output.clear();
        m_ScriptsDir = scriptsDir;
        m_Pending.clear();
    }
    m_Thread = std::thread([this, scriptsDir, forceConfigure] {
        const int code = Run(scriptsDir, forceConfigure);
        std::lock_guard lock(m_Mutex);
        m_ExitCode = code;
        m_Finished = true;
    });
    return true;
}

void ScriptBuild::Poll() {
    std::vector<std::string> lines;
    bool finished = false;
    int code = 1;
    std::filesystem::path scriptsDir;
    {
        std::lock_guard lock(m_Mutex);
        lines.swap(m_Pending);
        finished = m_Finished;
        code = m_ExitCode;
        scriptsDir = m_ScriptsDir;
    }
    for (const std::string& line : lines) {
        LogBuildLine(line);
    }
    if (!finished || !m_Thread.joinable()) {
        return;
    }
    m_Thread.join();
    {
        std::lock_guard lock(m_Mutex);
        m_Finished = false;
        m_Running = false;
    }
    if (code != 0) {
        m_LastFailed = true;
        hyko::Error("Script build failed ({})", code);
        return;
    }
    m_Output = FindLibrary(scriptsDir);
    if (m_Output.empty()) {
        m_LastFailed = true;
        hyko::Error("Script build finished without a game library");
        return;
    }
    m_LastFailed = false;
    m_Succeeded = true;
    hyko::Info("Scripts built {}", m_Output.generic_string());
}

bool ScriptBuild::ConsumeSuccess() {
    if (!m_Succeeded) {
        return false;
    }
    m_Succeeded = false;
    return true;
}
