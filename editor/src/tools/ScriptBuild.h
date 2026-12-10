#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

// Compiles <project>/scripts on a worker thread and keeps the log lines for the main thread.
class ScriptBuild {
public:
    struct SourceEntry {
        std::string relativePath;
        std::filesystem::file_time_type modified{};
        std::uintmax_t size = 0;

        bool operator==(const SourceEntry&) const = default;
    };

    struct SourceSnapshot {
        std::vector<SourceEntry> files;
        std::optional<std::filesystem::file_time_type> newest;

        bool Empty() const { return files.empty(); }
        bool SameFileList(const SourceSnapshot& other) const;
        bool CMakeListsChanged(const SourceSnapshot& other) const;
        bool operator==(const SourceSnapshot&) const = default;
    };

    ScriptBuild() = default;
    ~ScriptBuild();

    ScriptBuild(const ScriptBuild&) = delete;
    ScriptBuild& operator=(const ScriptBuild&) = delete;

    bool Running() const;
    bool LastFailed() const { return m_LastFailed; }
    void ClearFailure() { m_LastFailed = false; }
    bool Start(const std::filesystem::path& scriptsDir, bool forceConfigure = false);
    // Logs queued compiler output. Call from the main thread.
    void Poll();
    // True once after a build that produced a library.
    bool ConsumeSuccess();
    const std::filesystem::path& Output() const { return m_Output; }

    static std::filesystem::path FindLibrary(const std::filesystem::path& scriptsDir);
    // True when the script cache or game library was built with a different compiler or
    // AddressSanitizer setting than this editor. Loading an ASan DLL into an unsanitized
    // process aborts inside the CRT the first time atexit runs.
    static bool StaleToolchain(const std::filesystem::path& scriptsDir);
    // Captures all source and CMake files under scripts, ignoring build/hot/CMakeFiles/.git.
    static SourceSnapshot SnapshotSources(const std::filesystem::path& scriptsDir);
    // Newest source or CMake file under scripts, ignoring the build tree. Empty when there is nothing to compile.
    static std::optional<std::filesystem::file_time_type> NewestSource(const std::filesystem::path& scriptsDir);

private:
    void Push(const std::string& line);
    int Run(const std::filesystem::path& scriptsDir, bool forceConfigure);

    mutable std::mutex m_Mutex;
    std::thread m_Thread;
    std::vector<std::string> m_Pending;
    std::filesystem::path m_ScriptsDir;
    std::filesystem::path m_Output;
    bool m_Running = false;
    bool m_Finished = false;
    bool m_Succeeded = false;
    bool m_LastFailed = false;
    int m_ExitCode = 1;
};
