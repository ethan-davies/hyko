#include "session/Exporter.h"

#include "hyko/AssetDatabase.h"
#include "hyko/AssetPack.h"
#include "hyko/AssetPath.h"
#include "hyko/AssetRefs.h"
#include "hyko/Log.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#else
#include <sys/wait.h>
#endif

namespace {

using json = nlohmann::json;

#if defined(_WIN32)
std::wstring Widen(std::string_view text) {
    return std::filesystem::path(std::string(text)).wstring();
}

std::wstring QuoteW(const std::wstring& text) {
    std::wstring out = L"\"";
    for (wchar_t ch : text) {
        if (ch == L'"') {
            out += L'\\';
        }
        out += ch;
    }
    out += L'"';
    return out;
}

int RunCommand(const std::wstring& command, const std::filesystem::path& directory) {
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION process{};
    std::wstring mutableCmd = command;
    const std::wstring folder = directory.wstring();
    const BOOL started = CreateProcessW(
        nullptr,
        mutableCmd.data(),
        nullptr,
        nullptr,
        FALSE,
        CREATE_NO_WINDOW,
        nullptr,
        folder.c_str(),
        &startup,
        &process);
    if (started == 0) {
        return 1;
    }
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);
    return static_cast<int>(code);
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

int RunCommand(const std::string& command, const std::filesystem::path& directory) {
    std::string full = command;
    if (!directory.empty()) {
        full = "cd " + ShellQuote(directory.string()) + " && " + command;
    }
    const int status = std::system(full.c_str());
    if (status < 0) {
        return 1;
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    return 1;
}
#endif

bool SharedLibraryFile(const std::filesystem::path& path) {
    std::string name = path.filename().string();
    for (char& character : name) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    if (name.ends_with(".dll") || name.ends_with(".dylib")) {
        return true;
    }
    return name.ends_with(".so") || name.find(".so.") != std::string::npos;
}

bool CopyDirectoryContents(const std::filesystem::path& src, const std::filesystem::path& dst, std::string& errorOut) {
    std::error_code error;
    if (!std::filesystem::is_directory(src, error) || error) {
        return true;
    }
    std::filesystem::create_directories(dst, error);
    if (error) {
        errorOut = "Could not create " + dst.generic_string() + ": " + error.message();
        return false;
    }
    for (std::filesystem::recursive_directory_iterator it(src, error), end; !error && it != end; it.increment(error)) {
        const std::filesystem::path rel = std::filesystem::relative(it->path(), src, error);
        if (error) {
            errorOut = "Could not traverse " + src.generic_string();
            return false;
        }
        const std::filesystem::path target = dst / rel;
        if (it->is_directory()) {
            std::filesystem::create_directories(target, error);
        } else if (it->is_regular_file()) {
            std::filesystem::create_directories(target.parent_path(), error);
            std::filesystem::copy_file(it->path(), target, std::filesystem::copy_options::overwrite_existing, error);
        }
        if (error) {
            errorOut = "Could not copy " + target.generic_string() + ": " + error.message();
            return false;
        }
    }
    return true;
}

struct ShippedFile {
    std::filesystem::path source;
    std::string key;
};

void AddShipped(
    std::vector<ShippedFile>& out,
    std::unordered_set<std::string>& seen,
    const std::filesystem::path& source,
    std::string key) {
    for (char& character : key) {
        if (character == '\\') {
            character = '/';
        }
    }
    while (!key.empty() && key.front() == '/') {
        key.erase(key.begin());
    }
    if (key.empty() || key.find("..") != std::string::npos) {
        return;
    }
    std::error_code error;
    if (!std::filesystem::is_regular_file(source, error) || error) {
        return;
    }
    if (!seen.insert(key).second) {
        return;
    }
    out.push_back(ShippedFile{source, std::move(key)});
}

void AddTree(
    std::vector<ShippedFile>& out,
    std::unordered_set<std::string>& seen,
    const std::filesystem::path& directory,
    const std::string& keyPrefix) {
    std::error_code error;
    if (!std::filesystem::is_directory(directory, error) || error) {
        return;
    }
    for (std::filesystem::recursive_directory_iterator it(directory, error), end; !error && it != end; it.increment(error)) {
        if (!it->is_regular_file()) {
            continue;
        }
        const std::filesystem::path rel = std::filesystem::relative(it->path(), directory, error);
        if (error) {
            return;
        }
        const std::string key = keyPrefix.empty() ? rel.generic_string() : keyPrefix + "/" + rel.generic_string();
        AddShipped(out, seen, it->path(), key);
    }
}

std::vector<std::string> IncludeLines(const std::string& text) {
    std::vector<std::string> lines;
    std::string current;
    for (char character : text) {
        if (character == '\n' || character == '\r') {
            if (!current.empty()) {
                lines.push_back(current);
            }
            current.clear();
            continue;
        }
        current.push_back(character);
    }
    if (!current.empty()) {
        lines.push_back(current);
    }
    return lines;
}

bool ShipProjectContent(
    const Project& project,
    const ExportOptions& options,
    const std::filesystem::path& exportDir,
    std::string& error) {
    std::vector<ShippedFile> shipped;
    std::unordered_set<std::string> seen;
    if (options.pruneAssets) {
        for (const std::string& relative : hyko::CollectReferencedAssets(project.Root())) {
            AddShipped(shipped, seen, project.Root() / std::filesystem::path(relative), relative);
        }
        for (const std::string& line : IncludeLines(options.includeDirectories)) {
            std::filesystem::path folder(line);
            if (folder.empty() || folder.is_absolute()) {
                continue;
            }
            bool escapes = false;
            for (const std::filesystem::path& part : folder) {
                if (part == "..") {
                    escapes = true;
                }
            }
            if (escapes) {
                continue;
            }
            const std::string prefix = "assets/" + folder.generic_string();
            AddTree(shipped, seen, project.Assets() / folder, prefix);
        }
    } else {
        AddTree(shipped, seen, project.Assets(), "assets");
        AddTree(shipped, seen, project.Scenes(), "scenes");
        std::error_code iterError;
        for (std::filesystem::directory_iterator it(project.Root(), iterError), end; !iterError && it != end;
             it.increment(iterError)) {
            if (it->is_regular_file() && it->path().extension() == ".hyko") {
                AddShipped(shipped, seen, it->path(), it->path().filename().generic_string());
            }
        }
    }

    hyko::AssetDatabase assetDb;
    assetDb.Scan(project.Root(), false);
    const std::filesystem::path dbTemp = exportDir / "asset_database.json";
    if (assetDb.AssetCount() > 0 && assetDb.SaveIndex(dbTemp)) {
        AddShipped(shipped, seen, dbTemp, "asset_database.json");
    }

    if (options.packAssets) {
        std::vector<hyko::PackFile> packed;
        packed.reserve(shipped.size());
        for (const ShippedFile& file : shipped) {
            packed.push_back(hyko::PackFile{file.key, file.source});
        }
        const bool ok = hyko::AssetPack::Write(exportDir / "game.pak", packed, error);
        std::error_code rmErr;
        std::filesystem::remove(dbTemp, rmErr);
        return ok;
    }

    for (const ShippedFile& file : shipped) {
        const std::filesystem::path target = exportDir / std::filesystem::path(file.key);
        std::error_code copyError;
        std::filesystem::create_directories(target.parent_path(), copyError);
        std::filesystem::copy_file(file.source, target, std::filesystem::copy_options::overwrite_existing, copyError);
        if (copyError) {
            error = "Could not copy " + file.key + ": " + copyError.message();
            return false;
        }
    }
    return true;
}

std::filesystem::path LocateRuntimeExecutable() {
    std::error_code error;
#if defined(HYKO_RUNTIME_EXE)
    const std::filesystem::path configured(HYKO_RUNTIME_EXE);
    if (std::filesystem::is_regular_file(configured, error) && !error) {
        return configured;
    }
    error.clear();
#endif
    const std::filesystem::path exeDir = hyko::ExecutableDir();
    if (!exeDir.empty()) {
#if defined(_WIN32)
        constexpr const char* kName = "hyko_runtime.exe";
#else
        constexpr const char* kName = "hyko_runtime";
#endif
        const std::filesystem::path candidates[] = {
            exeDir / kName,
            exeDir.parent_path() / "runtime" / kName,
        };
        for (const std::filesystem::path& candidate : candidates) {
            if (std::filesystem::is_regular_file(candidate, error) && !error) {
                return candidate;
            }
            error.clear();
        }
    }
    return {};
}

bool BuildScriptsRelease(const std::filesystem::path& scriptsDir, std::filesystem::path& libraryOut, std::string& errorOut) {
    const std::filesystem::path buildDir = scriptsDir / "build-release";
#if defined(_WIN32)
    std::wstring configure = L"cmake -S " + QuoteW(scriptsDir.wstring()) +
        L" -B " + QuoteW(buildDir.wstring()) +
        L" -G " + QuoteW(Widen(HYKO_GENERATOR));
#if !HYKO_MULTI_CONFIG
    configure += L" -DCMAKE_BUILD_TYPE=Release";
#endif
    configure += L" -DCMAKE_C_COMPILER=" + QuoteW(Widen(HYKO_C_COMPILER));
    configure += L" -DCMAKE_CXX_COMPILER=" + QuoteW(Widen(HYKO_CXX_COMPILER));
    configure += L" -DHYKO_INCLUDE_DIR=" + QuoteW(Widen(HYKO_INCLUDE_DIR));
    configure += L" -DHYKO_SANITIZE=OFF";
    if (RunCommand(configure, scriptsDir) != 0) {
        errorOut = "Failed to configure scripts in Release mode";
        return false;
    }
    std::wstring buildCmd = L"cmake --build " + QuoteW(buildDir.wstring());
#if HYKO_MULTI_CONFIG
    buildCmd += L" --config Release";
#endif
    if (RunCommand(buildCmd, scriptsDir) != 0) {
        errorOut = "Failed to build scripts in Release mode";
        return false;
    }
#else
    std::string configure = "cmake -S " + ShellQuote(scriptsDir.string()) +
        " -B " + ShellQuote(buildDir.string()) +
        " -G " + ShellQuote(HYKO_GENERATOR);
#if !HYKO_MULTI_CONFIG
    configure += " -DCMAKE_BUILD_TYPE=Release";
#endif
    configure += " -DCMAKE_C_COMPILER=" + ShellQuote(HYKO_C_COMPILER);
    configure += " -DCMAKE_CXX_COMPILER=" + ShellQuote(HYKO_CXX_COMPILER);
    configure += " -DHYKO_INCLUDE_DIR=" + ShellQuote(HYKO_INCLUDE_DIR);
    configure += " -DHYKO_SANITIZE=OFF";
    if (RunCommand(configure, scriptsDir) != 0) {
        errorOut = "Failed to configure scripts in Release mode";
        return false;
    }
    std::string buildCmd = "cmake --build " + ShellQuote(buildDir.string());
#if HYKO_MULTI_CONFIG
    buildCmd += " --config Release";
#endif
    if (RunCommand(buildCmd, scriptsDir) != 0) {
        errorOut = "Failed to build scripts in Release mode";
        return false;
    }
#endif

    const char* names[] = {"game.dll", "libgame.dll", "game.so", "libgame.so", "game.dylib", "libgame.dylib"};
    std::error_code error;
    for (const char* name : names) {
        const std::filesystem::path direct = buildDir / name;
        if (std::filesystem::is_regular_file(direct, error) && !error) {
            libraryOut = direct;
            return true;
        }
        error.clear();
        const std::filesystem::path multi = buildDir / "Release" / name;
        if (std::filesystem::is_regular_file(multi, error) && !error) {
            libraryOut = multi;
            return true;
        }
        error.clear();
    }
    errorOut = "Release script build finished without producing a game library";
    return false;
}

}  // namespace

ExportResult ExportGameProject(
    const Project& project,
    const ExportOptions& options,
    const ExportProgressCallback& onProgress) {
    auto report = [&](float progress, const std::string& status) {
        if (onProgress) {
            onProgress(progress, status);
        }
    };

    ExportResult result;
    const std::string appName = Project::NormalizeName(
        options.appName.empty() ? project.Name() : options.appName);
    if (!Project::ValidName(appName)) {
        result.error = "App name '" + appName + "' is not a valid folder/file name.";
        return result;
    }
    if (options.outputParent.empty()) {
        result.error = "Choose an output folder first.";
        return result;
    }

    report(0.05f, "Locating runtime executable...");
    const std::filesystem::path runtimeExe = LocateRuntimeExecutable();
    if (runtimeExe.empty()) {
        result.error = "Could not locate hyko_runtime executable. Build the hyko_runtime target first.";
        return result;
    }

    if (std::string_view(HYKO_BUILD_CONFIG) != "Release") {
        hyko::Warn("Exporting using {} runtime. For shipping, build with -DCMAKE_BUILD_TYPE=Release.", HYKO_BUILD_CONFIG);
    }

    const std::filesystem::path exportDir = options.outputParent / appName;
    std::error_code error;
    std::filesystem::create_directories(exportDir, error);
    if (error) {
        result.error = "Could not create export folder " + exportDir.generic_string() + ": " + error.message();
        return result;
    }

    // 1. Copy runtime executable and sibling runtime DLLs.
    report(0.15f, "Copying runtime executable and libraries...");
#if defined(_WIN32)
    const std::filesystem::path targetExe = exportDir / (appName + ".exe");
#else
    const std::filesystem::path targetExe = exportDir / appName;
#endif
    std::filesystem::copy_file(runtimeExe, targetExe, std::filesystem::copy_options::overwrite_existing, error);
    if (error) {
        result.error = "Could not copy runtime executable: " + error.message();
        return result;
    }

    const std::filesystem::path runtimeDir = runtimeExe.parent_path();
    for (std::filesystem::directory_iterator it(runtimeDir, error), end; !error && it != end; it.increment(error)) {
        if (!it->is_regular_file()) {
            continue;
        }
        if (SharedLibraryFile(it->path())) {
            std::filesystem::copy_file(
                it->path(),
                exportDir / it->path().filename(),
                std::filesystem::copy_options::overwrite_existing,
                error);
            if (error) {
                result.error = "Could not copy runtime library " + it->path().filename().string() + ": " + error.message();
                return result;
            }
        }
    }

    // 2. Build and copy game scripts if present.
    const std::filesystem::path scriptsDir = project.Root() / "scripts";
    if (std::filesystem::is_regular_file(scriptsDir / "CMakeLists.txt", error) && !error) {
        report(0.35f, "Compiling scripts in Release mode...");
        hyko::Info("Building scripts in Release mode for export...");
        std::filesystem::path gameLib;
        if (!BuildScriptsRelease(scriptsDir, gameLib, result.error)) {
            return result;
        }
        report(0.65f, "Copying game library...");
        std::filesystem::copy_file(
            gameLib,
            exportDir / gameLib.filename(),
            std::filesystem::copy_options::overwrite_existing,
            error);
        if (error) {
            result.error = "Could not copy game library: " + error.message();
            return result;
        }
    }

    // 3. Bundle built-in engine assets (shaders, fonts).
    report(0.75f, "Bundling engine assets...");
    const std::filesystem::path engineAssetsDst = exportDir / "engine_assets";
    if (!CopyDirectoryContents(hyko::AssetPath("shaders"), engineAssetsDst / "shaders", result.error) ||
        !CopyDirectoryContents(hyko::AssetPath("fonts"), engineAssetsDst / "fonts", result.error)) {
        return result;
    }

    // 4. Bundle project assets and scenes, then input.json.
    report(0.85f, options.packAssets ? "Packing project assets..." : "Bundling project assets and scenes...");
    if (!ShipProjectContent(project, options, exportDir, result.error)) {
        return result;
    }

    const std::filesystem::path inputFile = project.Root() / "input.json";
    if (std::filesystem::is_regular_file(inputFile, error) && !error) {
        std::filesystem::copy_file(inputFile, exportDir / "input.json", std::filesystem::copy_options::overwrite_existing, error);
        if (error) {
            result.error = "Could not copy input.json: " + error.message();
            return result;
        }
    }

    // 5. Write game.json manifest.
    report(0.95f, "Writing game.json manifest...");
    std::string relScene;
    const std::filesystem::path chosenScene = !options.startScene.empty() ? options.startScene : project.LastScene();
    if (!chosenScene.empty()) {
        const std::filesystem::path rel = std::filesystem::relative(chosenScene, project.Root(), error);
        if (!error && !rel.empty()) {
            relScene = rel.generic_string();
        } else {
            relScene = chosenScene.filename().generic_string();
        }
    }

    const std::string windowTitle = options.windowTitle.empty() ? appName : options.windowTitle;
    const int width = std::max(320, options.windowWidth);
    const int height = std::max(240, options.windowHeight);

    json manifest = {
        {"name", appName},
        {"startScene", relScene},
        {"window", {{"title", windowTitle}, {"width", width}, {"height", height}}},
    };
    if (options.packAssets) {
        manifest["assets"] = "game.pak";
    }
    const std::filesystem::path manifestPath = exportDir / "game.json";
    std::ofstream out(manifestPath, std::ios::trunc);
    if (!out) {
        result.error = "Could not write " + manifestPath.generic_string();
        return result;
    }
    out << manifest.dump(2) << '\n';
    if (!out) {
        result.error = "Could not write " + manifestPath.generic_string();
        return result;
    }

    report(1.0f, "Export complete!");
    result.ok = true;
    result.outputDir = exportDir;
    hyko::Info("Exported {} to {}", appName, exportDir.generic_string());
    return result;
}

void OpenFolderInFileManager(const std::filesystem::path& folder) {
    if (folder.empty()) {
        return;
    }
#if defined(_WIN32)
    ShellExecuteW(nullptr, L"open", folder.wstring().c_str(), nullptr, nullptr, SW_SHOWDEFAULT);
#elif defined(__APPLE__)
    const std::string cmd = "open " + ShellQuote(folder.string());
    (void)std::system(cmd.c_str());
#else
    const std::string cmd = "xdg-open " + ShellQuote(folder.string()) + " &";
    (void)std::system(cmd.c_str());
#endif
}
