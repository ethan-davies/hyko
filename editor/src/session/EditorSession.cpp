#include "Editor.h"

#include "EditorUtil.h"
#include "session/Exporter.h"
#include "tools/NativeFileDialog.h"

#include "hyko/AssetPath.h"
#include "hyko/Navigation3D.h"
#include "hyko/UserData.h"

#include <imgui.h>

#include <glm/vec4.hpp>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr glm::vec4 kDefaultClearColor{41.0f / 255.0f, 41.0f / 255.0f, 41.0f / 255.0f, 1.0f};

std::filesystem::path UserSaveFile(
    const std::string& appName,
    const std::filesystem::path& projectRoot,
    const std::string& fileName) {
    const std::filesystem::path base = hyko::UserDataDirectory(appName);
    if (!base.empty()) {
        return base / "saves" / fileName;
    }
    return projectRoot / "saves" / fileName;
}

std::filesystem::path WithSceneExtension(std::filesystem::path path) {
    if (LowerExtension(path) != ".hyko") {
        path += ".hyko";
    }
    return path;
}

}  // namespace

hyko::SceneAssetLookup Editor::AssetLookup() {
    hyko::SceneAssetLookup lookup;
    lookup.spriteFromId = [this](std::string_view id) -> hyko::SpriteHandle {
        if (id.empty()) {
            return {};
        }
        return m_Resources.LoadSprite(ResolveAsset(id));
    };
    lookup.meshFromId = [this](std::string_view id) -> hyko::MeshHandle {
        if (id.empty()) {
            return {};
        }
        return m_Resources.LoadMesh(ResolveAsset(id));
    };
    lookup.textureFromId = [this](std::string_view id) -> hyko::TextureHandle {
        if (id.empty()) {
            return {};
        }
        return m_Resources.LoadTexture(ResolveAsset(id));
    };
    lookup.pathFromId = [this](std::string_view id) { return ResolveAsset(id); };
    lookup.shaderFromPaths = [this](std::string_view vertex, std::string_view fragment) -> hyko::ShaderHandle {
        if (vertex.empty() || fragment.empty()) {
            return {};
        }
        return m_Resources.LoadShader(ResolveAsset(vertex), ResolveAsset(fragment));
    };
    lookup.soundFromId = [this](std::string_view id) -> hyko::SoundHandle {
        if (id.empty()) {
            return {};
        }
        return m_Resources.LoadSound(ResolveAsset(id));
    };
    lookup.fontFromId = [this](std::string_view id) -> hyko::FontHandle {
        if (id.empty()) {
            return {};
        }
        return m_Resources.LoadFont(ResolveAsset(id));
    };
    lookup.serializeId = [this](std::string_view id) -> std::string {
        return m_AssetDb.IsLoaded() ? m_AssetDb.CanonicalId(id) : std::string(id);
    };
    return lookup;
}

void Editor::EnsurePrimaryCamera() {
    if (m_Scene.PrimaryCamera() != nullptr) {
        return;
    }
    const hyko::EntityId cameraId = m_Scene.CreateEntity("Main Camera");
    m_Scene.AddComponent(cameraId, hyko::ComponentType::Camera);
    hyko::Entity* camera = m_Scene.Find(cameraId);
    if (camera == nullptr) {
        return;
    }
    if (camera->transform) {
        camera->transform->position = m_ViewportMode == ViewportMode::View3D ? glm::vec3(0.0f, 2.0f, 8.0f) : glm::vec3(0.0f);
        camera->transform->rotation = glm::quat{1.0f, 0.0f, 0.0f, 0.0f};
        camera->transform->scale = glm::vec3(1.0f);
    }
    if (camera->camera) {
        if (m_ViewportMode == ViewportMode::View3D) {
            camera->camera->projection = hyko::ProjectionMode::Perspective;
            camera->camera->nearClip = hyko::CameraComponent::kPerspectiveNear;
            camera->camera->farClip = hyko::CameraComponent::kPerspectiveFar;
        } else {
            camera->camera->projection = hyko::ProjectionMode::Orthographic;
            camera->camera->orthographicSize = hyko::CameraComponent::kDefaultOrthographicSize;
        }
        camera->camera->primary = true;
    }
}

void Editor::NewDocument() {
    m_Scene.Reset({}, 1);
    EnsurePrimaryCamera();
    ApplyClearColor(kDefaultClearColor);
    ClearSelection();
    CancelMarquee();
    m_Renaming = hyko::kNullEntity;
    m_NameEditId = hyko::kNullEntity;
    m_ScenePath.clear();
    m_History.Clear();
    m_Capturing = false;
    m_ActiveHandle = GizmoHandle::None;
    m_PaintButton = -1;
    StoreCheckpoint();
}

bool Editor::SaveDocument(const std::filesystem::path& path) {
    hyko::Scene& scene = m_Playing ? m_PlaySnapshot : m_Scene;
    if (!hyko::SaveScene(scene, path, AssetLookup(), ClearColorVec())) {
        return false;
    }
    m_ScenePath = path;
    m_History.MarkSaved();
    RememberRecent(path);
    hyko::Info("Saved {}", DisplayPath(path));
    return true;
}

bool Editor::Save() {
    if (!m_Project) {
        return false;
    }
    if (m_ScenePath.empty()) {
        BeginFileDialog(FileDialog::Save);
        return false;
    }
    return SaveDocument(m_ScenePath);
}

bool Editor::LoadDocument(const std::filesystem::path& path) {
    hyko::Scene loaded;
    glm::vec4 color = ClearColorVec();
    if (!hyko::LoadScene(loaded, path, AssetLookup(), color)) {
        return false;
    }
    m_Scene = std::move(loaded);
    EnsurePrimaryCamera();
    ApplyClearColor(color);
    ClearSelection();
    CancelMarquee();
    m_Renaming = hyko::kNullEntity;
    m_NameEditId = hyko::kNullEntity;
    m_ScenePath = path;
    m_History.Clear();
    m_Capturing = false;
    m_ActiveHandle = GizmoHandle::None;
    m_PaintButton = -1;
    StoreCheckpoint();
    RememberRecent(path);
    hyko::LoadNavMeshForScene(m_Scene, path, m_Scripts.Navigation());
    hyko::Info("Opened {}", DisplayPath(path));
    return true;
}

void Editor::BeginFileDialog(FileDialog dialog) {
    if (!m_Project) {
        return;
    }
    const std::filesystem::path scenes = ScenesDirectory();
    std::error_code error;
    std::filesystem::create_directories(scenes, error);
    if (dialog == FileDialog::Save && !m_ScenePath.empty() && m_ScenePath.has_parent_path()) {
        m_BrowserDir = m_ScenePath.parent_path();
    } else if (!error) {
        m_BrowserDir = scenes;
    } else {
        m_BrowserDir = std::filesystem::path(HYKO_ASSET_DIR).parent_path();
    }

    m_FileName[0] = '\0';
    if (dialog == FileDialog::Save && !m_ScenePath.empty()) {
        std::snprintf(m_FileName, sizeof(m_FileName), "%s", m_ScenePath.filename().string().c_str());
    }
    m_FileDialog = dialog;
    m_OpenFileDialog = true;
}

void Editor::FinishDialogAction() {
    if (m_AfterSave == PendingAction::None) {
        return;
    }
    const PendingAction action = m_AfterSave;
    m_AfterSave = PendingAction::None;
    Perform(action);
}

void Editor::Perform(PendingAction action) {
    switch (action) {
    case PendingAction::NewScene:
        NewDocument();
        break;
    case PendingAction::Open:
        BeginFileDialog(FileDialog::Open);
        break;
    case PendingAction::OpenRecent: {
        std::filesystem::path target = m_RecentTarget;
        std::filesystem::path projectDir;
        if (!target.empty()) {
            std::filesystem::path probe = target.parent_path();
            while (!probe.empty()) {
                std::error_code probeError;
                if (std::filesystem::is_regular_file(probe / "hyko.project", probeError) && !probeError) {
                    projectDir = probe;
                    break;
                }
                const std::filesystem::path parent = probe.parent_path();
                if (parent == probe) {
                    break;
                }
                probe = parent;
            }
        }
        bool differentProject = false;
        if (!projectDir.empty()) {
            if (!m_Project) {
                differentProject = true;
            } else {
                std::error_code eqError;
                differentProject = !std::filesystem::equivalent(projectDir, m_Project->Root(), eqError) || eqError;
            }
        }
        if (differentProject) {
            if (std::optional<Project> project = Project::Open(projectDir)) {
                ApplyProject(std::move(*project));
                std::error_code eqError;
                if (m_ScenePath.empty() || !std::filesystem::equivalent(m_ScenePath, target, eqError) || eqError) {
                    LoadDocument(target);
                }
                break;
            }
        }
        LoadDocument(target);
        break;
    }
    case PendingAction::Exit:
        m_CloseConfirmed = true;
        m_Window.RequestClose();
        break;
    case PendingAction::NewProject:
        m_ProjectName[0] = '\0';
        m_ProjectLocation.clear();
        m_ProjectLocationChosen = false;
        m_ProjectError.clear();
        m_ProjectPrompt = ProjectPrompt::Create;
        m_ArmProjectPopup = true;
        break;
    case PendingAction::OpenProject:
        m_FolderRequest = FolderRequest::OpenProject;
        break;
    case PendingAction::None:
        break;
    }
}

void Editor::Request(PendingAction action) {
    if (m_Playing) {
        StopPlay();
    }
    if (m_History.Dirty()) {
        m_Pending = action;
        m_OpenUnsaved = true;
        return;
    }
    Perform(action);
}

void Editor::RememberRecent(const std::filesystem::path& path) {
    if (m_Project) {
        m_Project->RememberScene(path);
    }
    m_Config.RememberScene(path);
    m_Recent = m_Config.RecentScenes();
}

std::filesystem::path Editor::ProjectAssets() const {
    if (m_Project) {
        return m_Project->Assets();
    }
    return hyko::AssetPath("");
}

std::filesystem::path Editor::ScenesDirectory() const {
    if (m_Project) {
        return m_Project->Scenes();
    }
    return std::filesystem::path(HYKO_ASSET_DIR).parent_path() / "scenes";
}

std::string Editor::MakeAssetId(const std::filesystem::path& path) const {
    const std::filesystem::path root = ProjectAssets();
    if (root.empty()) {
        return path.generic_string();
    }
    std::error_code error;
    const std::filesystem::path relative = std::filesystem::relative(path, root, error);
    if (!error && !relative.empty() && !PathEscapes(relative)) {
        return relative.generic_string();
    }
    return path.generic_string();
}

std::filesystem::path Editor::ResolveAsset(std::string_view id) const {
    if (m_AssetDb.IsLoaded() && hyko::IsValidGuid(id)) {
        const std::filesystem::path resolved = m_AssetDb.Resolve(id);
        if (!resolved.empty()) {
            return resolved;
        }
    }
    const std::filesystem::path file{std::string(id)};
    if (file.is_absolute()) {
        return file;
    }
    return ProjectAssets() / file;
}

void Editor::RememberLastProject() {
    if (!m_Project) {
        return;
    }
    m_Config.SetLastProject(m_Project->Root());
}

void Editor::ApplyEditorMix() {
    const EditorConfig::AudioMix& mix = m_Config.Mix();
    m_Audio.SetBusVolume(hyko::AudioBus::Master, mix.master);
    m_Audio.SetBusVolume(hyko::AudioBus::Music, mix.music);
    m_Audio.SetBusVolume(hyko::AudioBus::Sfx, mix.sfx);
    m_Audio.SetBusMuted(hyko::AudioBus::Master, mix.masterMuted);
    m_Audio.SetBusMuted(hyko::AudioBus::Music, mix.musicMuted);
    m_Audio.SetBusMuted(hyko::AudioBus::Sfx, mix.sfxMuted);
}

void Editor::PersistEditorMix() {
    if (m_Playing) {
        return;
    }
    EditorConfig::AudioMix mix;
    mix.master = m_Audio.BusVolume(hyko::AudioBus::Master);
    mix.music = m_Audio.BusVolume(hyko::AudioBus::Music);
    mix.sfx = m_Audio.BusVolume(hyko::AudioBus::Sfx);
    mix.masterMuted = m_Audio.BusMuted(hyko::AudioBus::Master);
    mix.musicMuted = m_Audio.BusMuted(hyko::AudioBus::Music);
    mix.sfxMuted = m_Audio.BusMuted(hyko::AudioBus::Sfx);
    m_Config.SetMix(mix);
}

std::filesystem::path Editor::AudioSettingsPath() const {
    if (!m_Project) {
        return {};
    }
    return UserSaveFile(m_Project->Name(), m_Project->Root(), "audio-settings.json");
}

void Editor::TryRestoreProject() {
    m_Config.Load();
    ApplyEditorMix();
    m_Recent = m_Config.RecentScenes();

    const std::filesystem::path& lastProject = m_Config.LastProject();
    if (lastProject.empty()) {
        m_ProjectPrompt = ProjectPrompt::Required;
        return;
    }
    std::optional<Project> project = Project::Open(lastProject);
    if (!project) {
        hyko::Warn("Could not reopen the last project");
        m_ProjectPrompt = ProjectPrompt::Required;
        return;
    }
    ApplyProject(std::move(*project));
}

void Editor::ApplyProject(Project project) {
    EndFlyCamera();
    if (m_Playing) {
        StopPlay();
    }
    m_Scripts.Unload();
    m_Project = std::move(project);
    m_AssetDb.Scan(m_Project->Root(), true);
    m_PrefabStamps.clear();
    m_View2DPosition = {0.0f, 0.0f};
    m_View2DSize = 10.0f;
    m_OrbitPivot = {0.0f, 0.0f, 0.0f};
    m_OrbitYaw = 0.6f;
    m_OrbitPitch = 0.4f;
    m_OrbitDistance = 18.0f;
    m_OrbitFov = 60.0f;
    m_FlyPosition = {0.0f, 8.0f, 14.0f};
    m_FlyYaw = 0.6f;
    m_FlyPitch = 0.4f;
    m_Panning = false;
    m_Orbiting = false;
    m_UsingGizmo3D = false;
    m_Gizmo3DDrag = false;
    m_ActiveHandle = GizmoHandle::None;
    m_ViewportMode = m_Project->Is3D() ? ViewportMode::View3D : ViewportMode::View2D;
    if (m_ViewportMode == ViewportMode::View3D) {
        m_ShowLayers = false;
    }
    SyncEditorCamera(m_Framebuffer.Width(), m_Framebuffer.Height());
    m_ScriptSnapshot = {};
    m_ScriptSnapshotValid = false;
    m_ToolchainRebuildAttempted = false;
    m_ScriptRebuildQueued = false;
    m_PlayAfterScripts = false;
    m_ScriptBuild.ClearFailure();
    m_Project->EnsureScripts();
    LoadProjectInput();
    m_SpriteEditor.SetProjectAssets(m_Project->Assets());
    m_SpritePicker.SetProjectAssets(m_Project->Assets());
    m_MeshPicker.SetProjectAssets(m_Project->Assets());
    m_ContentDir = m_Project->Root();
    m_SelectedContent.clear();
    m_ContentFilter[0] = '\0';
    m_Recent = m_Config.RecentScenes();
    RememberLastProject();
    m_ProjectPrompt = ProjectPrompt::None;
    m_ArmProjectPopup = false;
    m_ProjectError.clear();

    const std::filesystem::path last = m_Project->LastScene();
    std::error_code error;
    if (!last.empty() && std::filesystem::exists(last, error) && !error) {
        if (!LoadDocument(last)) {
            NewDocument();
        }
    } else {
        NewDocument();
    }
    LoadProjectScripts();
    CompileScriptsIfNeeded();
    UpdateTitle();
}

void Editor::BindScriptHost() {
    hyko::ScriptRuntime::Services services;
    services.scene = &m_Scene;
    services.actions = &m_Actions;
    services.input = &m_Window.GetInput();
    services.localization = &m_Localization;
    services.physics = m_Physics.get();
    services.physics3D = m_Physics3D.get();
    services.resources = &m_Resources;
    services.audio = &m_Audio;
    services.resolve = [this](std::string_view id) { return ResolveAsset(id); };
    services.instantiate = [this](std::string_view id, hyko::Vec2 position) {
        return hyko::InstantiatePrefab(
            m_Scene,
            ResolveAsset(id),
            AssetLookup(),
            glm::vec2(position.x, position.y),
            id);
    };
    services.spriteFromId = [this](std::string_view id) {
        if (id.empty()) {
            return hyko::SpriteHandle{};
        }
        return m_Resources.LoadSprite(ResolveAsset(id));
    };
    services.meshFromId = [this](std::string_view id) {
        if (id.empty()) {
            return hyko::MeshHandle{};
        }
        return m_Resources.LoadMesh(ResolveAsset(id));
    };
    services.textureFromId = [this](std::string_view id) {
        if (id.empty()) {
            return hyko::TextureHandle{};
        }
        return m_Resources.LoadTexture(ResolveAsset(id));
    };
    services.shaderFromPaths = [this](std::string_view vertex, std::string_view fragment) {
        if (vertex.empty() || fragment.empty()) {
            return hyko::ShaderHandle{};
        }
        return m_Resources.LoadShader(ResolveAsset(vertex), ResolveAsset(fragment));
    };
    services.soundFromId = [this](std::string_view id) {
        if (id.empty()) {
            return hyko::SoundHandle{};
        }
        return m_Resources.LoadSound(ResolveAsset(id));
    };
    services.fontFromId = [this](std::string_view id) {
        if (id.empty()) {
            return hyko::FontHandle{};
        }
        return m_Resources.LoadFont(ResolveAsset(id));
    };
    services.pathFromId = [this](std::string_view id) { return ResolveAsset(id); };
    services.saveSlotPath = [this](std::string_view slot) -> std::filesystem::path {
        if (!m_Project) {
            return {};
        }
        return UserSaveFile(m_Project->Name(), m_Project->Root(), std::string(slot) + ".save.json");
    };
    services.audioSettingsPath = [this]() { return AudioSettingsPath(); };
    services.inputOverridesPath = [this]() {
        if (!m_Project) {
            return std::filesystem::path{};
        }
        const std::filesystem::path userRoot = hyko::UserDataDirectory(m_Project->Name());
        if (!userRoot.empty()) {
            return userRoot / "input-overrides.json";
        }
        return m_Project->Root() / "input-overrides.json";
    };
    services.window = &m_Window;
    m_Scripts.Bind(std::move(services));
}

void Editor::BuildScripts(bool forceConfigure) {
    if (!m_Project) {
        hyko::Warn("Open a project before building scripts");
        return;
    }
    if (m_ScriptBuild.Running()) {
        return;
    }
    if (!m_Project->EnsureScripts()) {
        return;
    }
    hyko::Info("Compiling scripts...");
    m_ScriptBuild.Start(m_Project->Root() / "scripts", forceConfigure);
}

void Editor::CompileScriptsIfNeeded() {
    if (m_Smoke || !m_Project) {
        return;
    }
    const std::filesystem::path scripts = m_Project->Root() / "scripts";
    ScriptBuild::SourceSnapshot snapshot = ScriptBuild::SnapshotSources(scripts);
    if (snapshot.Empty()) {
        return;
    }
    if (m_ScriptBuild.Running()) {
        if (!m_ScriptSnapshotValid || snapshot != m_ScriptSnapshot) {
            m_ScriptRebuildQueued = true;
        }
        return;
    }
    const std::filesystem::path library = ScriptBuild::FindLibrary(scripts);
    const bool snapshotChanged = m_ScriptSnapshotValid && snapshot != m_ScriptSnapshot;
    if (snapshotChanged) {
        m_ToolchainRebuildAttempted = false;
    }
    const bool toolchain = ScriptBuild::StaleToolchain(scripts);
    bool stale = library.empty() || snapshotChanged || toolchain;
    if (!stale && snapshot.newest) {
        std::error_code error;
        const auto built = std::filesystem::last_write_time(library, error);
        stale = error || *snapshot.newest > built;
    }
    if (!stale) {
        m_ScriptSnapshot = std::move(snapshot);
        m_ScriptSnapshotValid = true;
        return;
    }
    if (m_ScriptSnapshotValid && !snapshotChanged && (!toolchain || m_ToolchainRebuildAttempted)) {
        return;
    }
    const bool forceConfigure = library.empty() || !m_ScriptSnapshotValid || toolchain ||
        !snapshot.SameFileList(m_ScriptSnapshot) || snapshot.CMakeListsChanged(m_ScriptSnapshot);
    if (toolchain) {
        m_ToolchainRebuildAttempted = true;
    }
    m_ScriptSnapshot = std::move(snapshot);
    m_ScriptSnapshotValid = true;
    BuildScripts(forceConfigure);
}

void Editor::PollScriptBuild() {
    const bool wasRunning = m_ScriptBuild.Running();
    m_ScriptBuild.Poll();
    if (m_ScriptBuild.ConsumeSuccess()) {
        BindScriptHost();
        m_Scripts.Load(m_ScriptBuild.Output());
        if (m_ScriptRebuildQueued) {
            m_ScriptRebuildQueued = false;
            CompileScriptsIfNeeded();
            if (m_ScriptBuild.Running()) {
                return;
            }
        }
        if (m_PlayAfterScripts) {
            m_PlayAfterScripts = false;
            BeginPlay();
        }
        return;
    }
    if (wasRunning && !m_ScriptBuild.Running()) {
        if (m_ScriptRebuildQueued) {
            m_ScriptRebuildQueued = false;
            CompileScriptsIfNeeded();
            if (m_ScriptBuild.Running()) {
                return;
            }
        }
        if (m_PlayAfterScripts) {
            m_PlayAfterScripts = false;
        }
    }
}

void Editor::LoadProjectScripts() {
    if (!m_Project) {
        return;
    }
    const std::filesystem::path scripts = m_Project->Root() / "scripts";
    const std::filesystem::path library = ScriptBuild::FindLibrary(scripts);
    // An AddressSanitizer game.dll loaded into this process aborts on the next atexit.
    if (library.empty() || ScriptBuild::StaleToolchain(scripts)) {
        return;
    }
    BindScriptHost();
    m_Scripts.Load(library);
}

void Editor::DropPrefab(const std::filesystem::path& path, const glm::vec2& world) {
    if (m_Playing) {
        return;
    }
    const hyko::EntityId id = hyko::InstantiatePrefab(m_Scene, path, AssetLookup(), world, MakeAssetId(path));
    if (id == hyko::kNullEntity) {
        return;
    }
    m_Selected = id;
}

void Editor::ServicePrefabDialog() {
    if (!m_SavePrefab) {
        return;
    }
    m_SavePrefab = false;
    if (!m_Project || m_Playing || m_Scene.Find(m_Selected) == nullptr) {
        return;
    }
    const hyko::Entity* entity = m_Scene.Find(m_Selected);
    const std::filesystem::path directory = ProjectAssets() / "prefabs";
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    const std::string name = entity->name.empty() ? std::string("Prefab") : entity->name;
    const std::optional<std::filesystem::path> chosen =
        hyko::SaveNativeFile({{"Prefab", "*.prefab"}}, directory, name + ".prefab");
    if (!chosen) {
        return;
    }
    std::filesystem::path path = *chosen;
    if (path.extension().empty()) {
        path += ".prefab";
    }
    if (hyko::SavePrefab(m_Scene, entity->id, path, AssetLookup(), MakeAssetId(path))) {
        hyko::Info("Saved prefab {}", path.generic_string());
    }
}

void Editor::LoadProjectInput() {
    m_Actions.Clear();
    if (!m_Project) {
        m_InputEditor.SetInputPath({});
        return;
    }
    const std::filesystem::path path = m_Project->Root() / "input.json";
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error) || error) {
        hyko::Warn("No input map at {}", path.generic_string());
    } else {
        m_Actions.Load(path);
    }
    error.clear();
    const std::filesystem::path userRoot = hyko::UserDataDirectory(m_Project->Name());
    const std::filesystem::path overrideFile =
        !userRoot.empty() ? userRoot / "input-overrides.json" : m_Project->Root() / "input-overrides.json";
    if (std::filesystem::is_regular_file(overrideFile, error) && !error) {
        m_Actions.LoadOverrides(overrideFile);
    }
    m_InputEditor.SetInputPath(path);

    m_Localization.Clear();
    error.clear();
    const std::filesystem::path localeJson = m_Project->Root() / "assets" / "locale" / "strings.json";
    const std::filesystem::path localeCsv = m_Project->Root() / "assets" / "locale" / "strings.csv";
    if (std::filesystem::is_regular_file(localeJson, error) && !error) {
        m_Localization.Load(localeJson);
    } else {
        error.clear();
        if (std::filesystem::is_regular_file(localeCsv, error) && !error) {
            m_Localization.Load(localeCsv);
        }
    }
    error.clear();
    const std::filesystem::path localePref =
        !userRoot.empty() ? userRoot / "locale.json" : m_Project->Root() / "locale.json";
    m_Localization.LoadPreference(localePref);
    m_Scene.SetLocalization(&m_Localization);
}

void Editor::ServiceFolderPicker() {
    if (m_FolderRequest == FolderRequest::None) {
        return;
    }
    const FolderRequest request = m_FolderRequest;
    m_FolderRequest = FolderRequest::None;

    std::filesystem::path start;
    if (request == FolderRequest::CreateLocation && m_ProjectLocationChosen) {
        start = m_ProjectLocation;
    } else if (m_Project && m_Project->Root().has_parent_path()) {
        start = m_Project->Root().parent_path();
    }
    const std::optional<std::filesystem::path> chosen = hyko::PickNativeFolder(start);
    if (!chosen) {
        return;
    }
    if (request == FolderRequest::CreateLocation) {
        m_ProjectLocation = *chosen;
        m_ProjectLocationChosen = true;
        m_ProjectError.clear();
        return;
    }
    if (request == FolderRequest::ExportGame) {
        m_ExportOutputParent = *chosen;
        return;
    }

    std::optional<Project> project = Project::Open(*chosen);
    if (!project) {
        m_ProjectError = "That folder is not a Hyko project.";
        return;
    }
    ApplyProject(std::move(*project));
}

void Editor::OpenSpritePickerForSprite(hyko::EntityId entityId) {
    std::filesystem::path current;
    std::optional<hyko::ShapeKind> currentShape;
    if (const hyko::Entity* entity = m_Scene.Find(entityId); entity != nullptr && entity->sprite) {
        if (!entity->sprite->spritePath.empty()) {
            current = ResolveAsset(entity->sprite->spritePath);
        } else {
            currentShape = entity->sprite->shape;
        }
    }
    m_SpritePicker.Open(
        current,
        [this, entityId](hyko::SpriteHandle handle) {
            if (m_Playing) {
                return;
            }
            hyko::Entity* entity = m_Scene.Find(entityId);
            if (entity != nullptr && entity->sprite) {
                AssignSprite(*entity->sprite, handle);
            }
        },
        [this, entityId]() {
            if (m_Playing) {
                return;
            }
            hyko::Entity* entity = m_Scene.Find(entityId);
            if (entity != nullptr && entity->sprite) {
                entity->sprite->spritePath.clear();
                entity->sprite->asset = {};
                entity->sprite->animation.clear();
                entity->sprite->frame = 0;
                entity->sprite->accumulator = 0.0f;
                entity->sprite->framesPerSecond = 0.0f;
            }
        },
        [this](const std::filesystem::path& path) {
            m_SpriteEditor.Show();
            m_SpriteEditor.OpenFile(path);
        },
        [this]() {
            const std::filesystem::path dir = m_Project ? m_Project->Sprites() : ProjectAssets();
            std::error_code error;
            std::filesystem::create_directories(dir, error);
            CreateContentSprite(dir);
        },
        currentShape,
        [this, entityId](hyko::ShapeKind shape) {
            if (m_Playing) {
                return;
            }
            hyko::Entity* entity = m_Scene.Find(entityId);
            if (entity != nullptr && entity->sprite) {
                entity->sprite->spritePath.clear();
                entity->sprite->asset = {};
                entity->sprite->animation.clear();
                entity->sprite->frame = 0;
                entity->sprite->accumulator = 0.0f;
                entity->sprite->framesPerSecond = 0.0f;
                entity->sprite->subTexture = {};
                entity->sprite->shape = shape;
            }
        },
        [this](const std::filesystem::path& path) {
            m_SpriteEditor.NoteDeleted(path);
        });
}

void Editor::OpenSpritePickerForParticles(hyko::EntityId entityId) {
    std::filesystem::path current;
    if (const hyko::Entity* entity = m_Scene.Find(entityId);
        entity != nullptr && entity->particles && !entity->particles->spritePath.empty()) {
        current = ResolveAsset(entity->particles->spritePath);
    }
    m_SpritePicker.Open(
        current,
        [this, entityId](hyko::SpriteHandle handle) {
            if (m_Playing) {
                return;
            }
            hyko::Entity* entity = m_Scene.Find(entityId);
            const hyko::SpriteAsset* loaded = m_Resources.Get(handle);
            if (entity != nullptr && entity->particles && loaded != nullptr) {
                entity->particles->spritePath = MakeAssetId(loaded->Path());
                entity->particles->asset = handle;
                entity->particles->frame = 0;
            }
        },
        [this, entityId]() {
            if (m_Playing) {
                return;
            }
            hyko::Entity* entity = m_Scene.Find(entityId);
            if (entity != nullptr && entity->particles) {
                entity->particles->spritePath.clear();
                entity->particles->asset = {};
                entity->particles->frame = 0;
            }
        },
        [this](const std::filesystem::path& path) {
            m_SpriteEditor.Show();
            m_SpriteEditor.OpenFile(path);
        },
        [this]() {
            const std::filesystem::path dir = m_Project ? m_Project->Sprites() : ProjectAssets();
            std::error_code error;
            std::filesystem::create_directories(dir, error);
            CreateContentSprite(dir);
        },
        std::nullopt,
        {},
        [this](const std::filesystem::path& path) {
            m_SpriteEditor.NoteDeleted(path);
        });
}

void Editor::OpenSpritePickerForUi(hyko::EntityId entityId) {
    std::filesystem::path current;
    if (const hyko::Entity* entity = m_Scene.Find(entityId);
        entity != nullptr && entity->ui && !entity->ui->spritePath.empty()) {
        current = ResolveAsset(entity->ui->spritePath);
    }
    m_SpritePicker.Open(
        current,
        [this, entityId](hyko::SpriteHandle handle) {
            if (m_Playing) {
                return;
            }
            hyko::Entity* entity = m_Scene.Find(entityId);
            const hyko::SpriteAsset* loaded = m_Resources.Get(handle);
            if (entity != nullptr && entity->ui && loaded != nullptr) {
                entity->ui->spritePath = MakeAssetId(loaded->Path());
                entity->ui->asset = handle;
                entity->ui->frame = 0;
            }
        },
        [this, entityId]() {
            if (m_Playing) {
                return;
            }
            hyko::Entity* entity = m_Scene.Find(entityId);
            if (entity != nullptr && entity->ui) {
                entity->ui->spritePath.clear();
                entity->ui->asset = {};
                entity->ui->frame = 0;
            }
        },
        [this](const std::filesystem::path& path) {
            m_SpriteEditor.Show();
            m_SpriteEditor.OpenFile(path);
        },
        [this]() {
            const std::filesystem::path dir = m_Project ? m_Project->Sprites() : ProjectAssets();
            std::error_code error;
            std::filesystem::create_directories(dir, error);
            CreateContentSprite(dir);
        },
        std::nullopt,
        {},
        [this](const std::filesystem::path& path) {
            m_SpriteEditor.NoteDeleted(path);
        });
}

void Editor::OpenMeshPickerForMesh(hyko::EntityId entityId) {
    std::filesystem::path current;
    std::optional<hyko::MeshPrimitive> currentPrimitive;
    if (const hyko::Entity* entity = m_Scene.Find(entityId); entity != nullptr && entity->mesh) {
        if (!entity->mesh->meshPath.empty()) {
            current = ResolveAsset(entity->mesh->meshPath);
        } else {
            currentPrimitive = entity->mesh->primitive;
        }
    }
    m_MeshPicker.Open(
        current,
        currentPrimitive,
        [this, entityId](const std::filesystem::path& path, hyko::MeshHandle handle) {
            if (m_Playing) {
                return;
            }
            hyko::Entity* entity = m_Scene.Find(entityId);
            if (entity == nullptr || !entity->mesh) {
                return;
            }
            const Checkpoint before = m_Checkpoint;
            entity->mesh->meshPath = MakeAssetId(path);
            entity->mesh->mesh = handle;
            CommitIfChanged(before);
        },
        [this, entityId](hyko::MeshPrimitive kind) {
            if (m_Playing) {
                return;
            }
            hyko::Entity* entity = m_Scene.Find(entityId);
            if (entity == nullptr || !entity->mesh) {
                return;
            }
            const Checkpoint before = m_Checkpoint;
            entity->mesh->primitive = kind;
            entity->mesh->meshPath.clear();
            entity->mesh->mesh = {};
            CommitIfChanged(before);
        },
        [this, entityId]() {
            if (m_Playing) {
                return;
            }
            hyko::Entity* entity = m_Scene.Find(entityId);
            if (entity == nullptr || !entity->mesh) {
                return;
            }
            const Checkpoint before = m_Checkpoint;
            entity->mesh->meshPath.clear();
            entity->mesh->mesh = {};
            CommitIfChanged(before);
        });
}

void Editor::OpenMeshPickerForParticles(hyko::EntityId entityId) {
    std::filesystem::path current;
    std::optional<hyko::MeshPrimitive> currentPrimitive;
    if (const hyko::Entity* entity = m_Scene.Find(entityId); entity != nullptr && entity->particles) {
        if (!entity->particles->meshPath.empty()) {
            current = ResolveAsset(entity->particles->meshPath);
        } else {
            currentPrimitive = entity->particles->meshPrimitive;
        }
    }
    m_MeshPicker.Open(
        current,
        currentPrimitive,
        [this, entityId](const std::filesystem::path& path, hyko::MeshHandle handle) {
            if (m_Playing) {
                return;
            }
            hyko::Entity* entity = m_Scene.Find(entityId);
            if (entity == nullptr || !entity->particles) {
                return;
            }
            const Checkpoint before = m_Checkpoint;
            entity->particles->meshPath = MakeAssetId(path);
            entity->particles->mesh = handle;
            CommitIfChanged(before);
        },
        [this, entityId](hyko::MeshPrimitive kind) {
            if (m_Playing) {
                return;
            }
            hyko::Entity* entity = m_Scene.Find(entityId);
            if (entity == nullptr || !entity->particles) {
                return;
            }
            const Checkpoint before = m_Checkpoint;
            entity->particles->meshPrimitive = kind;
            entity->particles->meshPath.clear();
            entity->particles->mesh = {};
            CommitIfChanged(before);
        },
        [this, entityId]() {
            if (m_Playing) {
                return;
            }
            hyko::Entity* entity = m_Scene.Find(entityId);
            if (entity == nullptr || !entity->particles) {
                return;
            }
            const Checkpoint before = m_Checkpoint;
            entity->particles->meshPath.clear();
            entity->particles->mesh = {};
            CommitIfChanged(before);
        });
}

void Editor::OpenMeshPickerForCollider(hyko::EntityId entityId) {
    std::filesystem::path current;
    std::optional<hyko::MeshPrimitive> currentPrimitive;
    if (const hyko::Entity* entity = m_Scene.Find(entityId); entity != nullptr && entity->meshCollider3D) {
        if (!entity->meshCollider3D->meshPath.empty()) {
            current = ResolveAsset(entity->meshCollider3D->meshPath);
        } else {
            currentPrimitive = entity->meshCollider3D->primitive;
        }
    }
    m_MeshPicker.Open(
        current,
        currentPrimitive,
        [this, entityId](const std::filesystem::path& path, hyko::MeshHandle) {
            if (m_Playing) {
                return;
            }
            hyko::Entity* entity = m_Scene.Find(entityId);
            if (entity == nullptr || !entity->meshCollider3D) {
                return;
            }
            const Checkpoint before = m_Checkpoint;
            entity->meshCollider3D->meshPath = MakeAssetId(path);
            CommitIfChanged(before);
        },
        [this, entityId](hyko::MeshPrimitive kind) {
            if (m_Playing) {
                return;
            }
            hyko::Entity* entity = m_Scene.Find(entityId);
            if (entity == nullptr || !entity->meshCollider3D) {
                return;
            }
            const Checkpoint before = m_Checkpoint;
            entity->meshCollider3D->primitive = kind;
            entity->meshCollider3D->meshPath.clear();
            CommitIfChanged(before);
        },
        [this, entityId]() {
            if (m_Playing) {
                return;
            }
            hyko::Entity* entity = m_Scene.Find(entityId);
            if (entity == nullptr || !entity->meshCollider3D) {
                return;
            }
            const Checkpoint before = m_Checkpoint;
            entity->meshCollider3D->meshPath.clear();
            CommitIfChanged(before);
        });
}

void Editor::DrawProjectUi() {
    if (m_ProjectPrompt == ProjectPrompt::Required &&
        !ImGui::IsPopupOpen("Create Project", ImGuiPopupFlags_AnyPopupId)) {
        ImGui::OpenPopup("Create Project");
    }
    if (m_ArmProjectPopup) {
        ImGui::OpenPopup("Create Project");
        m_ArmProjectPopup = false;
    }
    const bool popupOpen = ImGui::IsPopupOpen("Create Project", ImGuiPopupFlags_AnyPopupId);
    if (m_ProjectPrompt == ProjectPrompt::None && !popupOpen) {
        return;
    }

    // True means the window stays open. ImGui sets this false when the close button is pressed.
    bool open = true;
    bool* closeButton = m_ProjectPrompt == ProjectPrompt::Required ? nullptr : &open;
    ImGui::SetNextWindowSize(ImVec2(460.0f, 0.0f), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Create Project", closeButton, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (!open) {
            m_ProjectPrompt = ProjectPrompt::None;
        }
        return;
    }
    if (m_ProjectPrompt == ProjectPrompt::None) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }

    ImGui::TextUnformatted("Create a project directly inside the folder you choose.");
    ImGui::Spacing();
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##project-name", "Project name", m_ProjectName, sizeof(m_ProjectName));
    const std::string name = Project::NormalizeName(m_ProjectName);
    if (!name.empty() && !Project::ValidName(name)) {
        ImGui::TextDisabled("Use a valid project name without : * ? \" < > | or slashes.");
    }

    ImGui::Spacing();
    ImGui::TextUnformatted("Project Type");
    int projectMode = m_NewProjectMode == ProjectMode::Mode3D ? 1 : 0;
    if (ImGui::RadioButton("2D", &projectMode, 0)) {
        m_NewProjectMode = ProjectMode::Mode2D;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("3D", &projectMode, 1)) {
        m_NewProjectMode = ProjectMode::Mode3D;
    }
    ImGui::TextDisabled("Project type is fixed after creation.");

    ImGui::Spacing();
    ImGui::TextUnformatted("Location");
    if (m_ProjectLocationChosen) {
        ImGui::TextWrapped("%s", m_ProjectLocation.generic_string().c_str());
    } else {
        ImGui::TextDisabled("No folder selected");
    }
    if (ImGui::Button("Browse...")) {
        m_FolderRequest = FolderRequest::CreateLocation;
    }
    if (!m_ProjectLocationChosen) {
        ImGui::TextDisabled("Choose an empty folder before creating the project.");
    }

    if (!m_ProjectError.empty()) {
        ImGui::Spacing();
        ImGui::TextWrapped("%s", m_ProjectError.c_str());
    }

    ImGui::Spacing();
    const bool canCreate = m_ProjectLocationChosen && Project::ValidName(name);
    ImGui::BeginDisabled(!canCreate);
    if (ImGui::Button("Create", ImVec2(120.0f, 0.0f))) {
        std::optional<Project> created = Project::Create(m_ProjectLocation, name, m_NewProjectMode);
        if (!created) {
            m_ProjectError = "Could not create that project. See the console for details.";
        } else {
            ApplyProject(std::move(*created));
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Open Project", ImVec2(120.0f, 0.0f))) {
        m_FolderRequest = FolderRequest::OpenProject;
    }
    ImGui::SameLine();
    if (m_ProjectPrompt == ProjectPrompt::Required) {
        if (ImGui::Button("Exit", ImVec2(120.0f, 0.0f))) {
            m_CloseConfirmed = true;
            m_Window.RequestClose();
        }
    } else if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f))) {
        m_ProjectPrompt = ProjectPrompt::None;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void Editor::DrawDocumentPopups() {
    if (m_OpenUnsaved) {
        ImGui::OpenPopup("Unsaved Changes");
        m_OpenUnsaved = false;
    }

    if (ImGui::BeginPopupModal("Unsaved Changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("This scene has unsaved changes.");
        ImGui::Spacing();
        if (ImGui::Button("Save", ImVec2(110.0f, 0.0f))) {
            if (m_ScenePath.empty()) {
                m_AfterSave = m_Pending;
                m_Pending = PendingAction::None;
                ImGui::CloseCurrentPopup();
                BeginFileDialog(FileDialog::Save);
            } else if (SaveDocument(m_ScenePath)) {
                ImGui::CloseCurrentPopup();
                const PendingAction action = m_Pending;
                m_Pending = PendingAction::None;
                Perform(action);
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Don't Save", ImVec2(110.0f, 0.0f))) {
            ImGui::CloseCurrentPopup();
            const PendingAction action = m_Pending;
            m_Pending = PendingAction::None;
            Perform(action);
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(110.0f, 0.0f))) {
            ImGui::CloseCurrentPopup();
            m_Pending = PendingAction::None;
        }
        ImGui::EndPopup();
    }

    DrawExportPopup();
}

void Editor::OpenExportDialog() {
    if (!m_Project) {
        return;
    }
    {
        std::lock_guard lock(m_ExportMutex);
        if (m_ExportRunning) {
            m_OpenExportPopup = true;
            return;
        }
    }
    if (m_ExportThread.joinable()) {
        m_ExportThread.join();
    }

    const std::string& name = m_Project->Name();
    std::snprintf(m_ExportAppName.data(), m_ExportAppName.size(), "%s", name.c_str());
    std::snprintf(m_ExportWindowTitle.data(), m_ExportWindowTitle.size(), "%s", name.c_str());
    m_ExportWindowSize[0] = 1280;
    m_ExportWindowSize[1] = 720;
    m_ExportPruneAssets = m_Project->PruneExportedAssets();
    m_ExportPackAssets = m_Project->PackExportedAssets();
    std::snprintf(
        m_ExportIncludeDirs.data(),
        m_ExportIncludeDirs.size(),
        "%s",
        m_Project->ExportIncludeDirectories().c_str());

    if (m_ExportOutputParent.empty() && m_Project->Root().has_parent_path()) {
        m_ExportOutputParent = m_Project->Root().parent_path() / "exports";
    }

    m_ExportScenes.clear();
    std::error_code error;
    auto collectScenes = [&](const std::filesystem::path& dir, bool recursive) {
        if (!std::filesystem::is_directory(dir, error) || error) {
            error.clear();
            return;
        }
        if (recursive) {
            for (std::filesystem::recursive_directory_iterator it(dir, error), end; !error && it != end; it.increment(error)) {
                if (it->is_regular_file() && it->path().extension() == ".hyko") {
                    m_ExportScenes.push_back(it->path());
                }
            }
        } else {
            for (std::filesystem::directory_iterator it(dir, error), end; !error && it != end; it.increment(error)) {
                if (it->is_regular_file() && it->path().extension() == ".hyko") {
                    m_ExportScenes.push_back(it->path());
                }
            }
        }
        error.clear();
    };
    collectScenes(m_Project->Root(), false);
    collectScenes(m_Project->Scenes(), true);
    std::sort(m_ExportScenes.begin(), m_ExportScenes.end());

    m_ExportStartScene = !m_ScenePath.empty() ? m_ScenePath : m_Project->LastScene();
    if (m_ExportStartScene.empty() && !m_ExportScenes.empty()) {
        m_ExportStartScene = m_ExportScenes.front();
    }

    {
        std::lock_guard lock(m_ExportMutex);
        m_ExportDone = false;
        m_ExportProgress = 0.0f;
        m_ExportStatus.clear();
        m_ExportResult = {};
    }
    m_OpenExportPopup = true;
}

void Editor::DrawExportPopup() {
    if (m_OpenExportPopup) {
        ImGui::OpenPopup("Export Game");
        m_OpenExportPopup = false;
    }

    ImGui::SetNextWindowSize(ImVec2(500.0f, 0.0f), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Export Game", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }

    bool running = false;
    bool done = false;
    float progress = 0.0f;
    std::string status;
    ExportResult result;
    {
        std::lock_guard lock(m_ExportMutex);
        running = m_ExportRunning;
        done = m_ExportDone;
        progress = m_ExportProgress;
        status = m_ExportStatus;
        result = m_ExportResult;
    }
    if (!running && done && m_ExportThread.joinable()) {
        m_ExportThread.join();
    }

    ImGui::BeginDisabled(running);

    ImGui::InputText("App Name", m_ExportAppName.data(), m_ExportAppName.size());
    ImGui::InputText("Window Title", m_ExportWindowTitle.data(), m_ExportWindowTitle.size());
    ImGui::InputInt2("Window Size", m_ExportWindowSize);
    m_ExportWindowSize[0] = std::max(320, m_ExportWindowSize[0]);
    m_ExportWindowSize[1] = std::max(240, m_ExportWindowSize[1]);

    auto sceneLabel = [&](const std::filesystem::path& scene) -> std::string {
        if (scene.empty()) {
            return "(none)";
        }
        if (m_Project) {
            std::error_code error;
            const std::filesystem::path rel = std::filesystem::relative(scene, m_Project->Root(), error);
            if (!error && !rel.empty()) {
                return rel.generic_string();
            }
        }
        return scene.filename().generic_string();
    };

    const std::string currentSceneLabel = sceneLabel(m_ExportStartScene);
    if (ImGui::BeginCombo("Start Scene", currentSceneLabel.c_str())) {
        for (const std::filesystem::path& candidate : m_ExportScenes) {
            const bool selected = candidate == m_ExportStartScene;
            const std::string label = sceneLabel(candidate);
            if (ImGui::Selectable(label.c_str(), selected)) {
                m_ExportStartScene = candidate;
            }
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }

    const std::string outputDisplay = m_ExportOutputParent.empty()
        ? "(choose a folder)"
        : m_ExportOutputParent.generic_string();
    ImGui::Text("Output Folder: %s", outputDisplay.c_str());
    ImGui::SameLine();
    if (ImGui::Button("Browse...")) {
        m_FolderRequest = FolderRequest::ExportGame;
    }
    ImGui::Checkbox("Only referenced assets", &m_ExportPruneAssets);
    ImGui::Checkbox("Pack assets into game.pak", &m_ExportPackAssets);
    ImGui::InputTextMultiline(
        "Include folders",
        m_ExportIncludeDirs.data(),
        m_ExportIncludeDirs.size(),
        ImVec2(-1.0f, 60.0f));
    ImGui::TextDisabled("One assets/ folder per line. Used when pruning, for files scripts open by name.");

    ImGui::EndDisabled();

    ImGui::Separator();

    if (running || done) {
        ImGui::ProgressBar(progress, ImVec2(-1.0f, 0.0f));
        if (!status.empty()) {
            ImGui::TextWrapped("%s", status.c_str());
        }
    }

    if (done) {
        ImGui::Spacing();
        if (result.ok) {
            ImGui::TextColored(ImVec4(0.35f, 0.85f, 0.45f, 1.0f), "Export succeeded!");
            ImGui::TextWrapped("Output: %s", result.outputDir.generic_string().c_str());
        } else {
            ImGui::TextColored(ImVec4(0.95f, 0.35f, 0.35f, 1.0f), "Export failed:");
            ImGui::TextWrapped("%s", result.error.c_str());
        }
    }

    ImGui::Spacing();

    const std::string trimmedName = Project::NormalizeName(m_ExportAppName.data());
    const bool valid = Project::ValidName(trimmedName) && !m_ExportOutputParent.empty() && m_Project.has_value();

    if (!running) {
        ImGui::BeginDisabled(!valid);
        if (ImGui::Button(done && !result.ok ? "Retry Export" : "Export", ImVec2(120.0f, 0.0f))) {
            if (m_ExportThread.joinable()) {
                m_ExportThread.join();
            }
            ExportOptions options;
            options.appName = trimmedName;
            options.windowTitle = m_ExportWindowTitle.data();
            options.windowWidth = m_ExportWindowSize[0];
            options.windowHeight = m_ExportWindowSize[1];
            options.startScene = m_ExportStartScene;
            options.outputParent = m_ExportOutputParent;
            options.pruneAssets = m_ExportPruneAssets;
            options.packAssets = m_ExportPackAssets;
            options.includeDirectories = m_ExportIncludeDirs.data();
            if (m_Project) {
                m_Project->SetExportSettings(m_ExportPruneAssets, m_ExportPackAssets, options.includeDirectories);
            }

            const Project projectCopy = *m_Project;
            {
                std::lock_guard lock(m_ExportMutex);
                m_ExportRunning = true;
                m_ExportDone = false;
                m_ExportProgress = 0.0f;
                m_ExportStatus = "Starting export...";
                m_ExportResult = {};
            }
            m_ExportThread = std::thread([this, projectCopy, options]() {
                const ExportResult res = ExportGameProject(
                    projectCopy,
                    options,
                    [this](float p, const std::string& msg) {
                        std::lock_guard lock(m_ExportMutex);
                        m_ExportProgress = p;
                        m_ExportStatus = msg;
                    });
                std::lock_guard lock(m_ExportMutex);
                m_ExportResult = res;
                m_ExportRunning = false;
                m_ExportDone = true;
                if (!res.ok) {
                    m_ExportStatus = "Export failed.";
                }
            });
        }
        ImGui::EndDisabled();

        if (done && result.ok) {
            ImGui::SameLine();
            if (ImGui::Button("Open Folder", ImVec2(120.0f, 0.0f))) {
                OpenFolderInFileManager(result.outputDir);
            }
        }

        ImGui::SameLine();
        if (ImGui::Button("Close", ImVec2(100.0f, 0.0f))) {
            ImGui::CloseCurrentPopup();
        }
    } else {
        ImGui::TextDisabled("Exporting, please wait...");
    }

    ImGui::EndPopup();
}

void Editor::ServiceFileDialog() {
    if (!m_OpenFileDialog) {
        return;
    }
    m_OpenFileDialog = false;
    const bool saving = m_FileDialog == FileDialog::Save;
    m_FileDialog = FileDialog::None;

    const std::string defaultName = m_FileName[0] != '\0' ? std::string(m_FileName) : std::string("scene.hyko");
    const std::vector<hyko::FileFilter> filters{{"Hyko scene", "*.hyko"}};
    const std::optional<std::filesystem::path> chosen = saving
        ? hyko::SaveNativeFile(filters, m_BrowserDir, defaultName)
        : hyko::OpenNativeFile(filters, m_BrowserDir);
    if (!chosen) {
        m_AfterSave = PendingAction::None;
        return;
    }

    const std::filesystem::path path = saving ? WithSceneExtension(*chosen) : *chosen;
    const bool done = saving ? SaveDocument(path) : LoadDocument(path);
    if (done && saving) {
        FinishDialogAction();
    }
}
