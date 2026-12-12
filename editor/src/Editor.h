#pragma once

#include "tools/AudioManager.h"
#include "tools/AnimatorGraph.h"
#include "session/EditorConfig.h"
#include "session/Exporter.h"
#include "session/History.h"
#include "tools/InputEditor.h"
#include "tools/PerformanceMonitor.h"
#include "session/Project.h"
#include "tools/ScriptBuild.h"
#include "assets/MeshPicker.h"
#include "assets/SpriteEditor.h"
#include "assets/SpritePicker.h"
#include "assets/UiEditor.h"

#include "hyko/ActionMap.h"
#include "hyko/AssetDatabase.h"
#include "hyko/AudioEngine.h"
#include "hyko/DebugRenderer.h"
#include "hyko/EventBus.h"
#include "hyko/Font.h"
#include "hyko/Framebuffer.h"
#include "hyko/Localization.h"
#include "hyko/GpuProfiler.h"
#include "hyko/Log.h"
#include "hyko/PhysicsWorld.h"
#include "hyko/PhysicsWorld3D.h"
#include "hyko/Lighting2D.h"
#include "hyko/PostProcessStack.h"
#include "hyko/Renderer2D.h"
#include "hyko/Renderer3D.h"
#include "hyko/ResourceManager.h"
#include "hyko/Prefab.h"
#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"
#include "hyko/ScriptRuntime.h"
#include "hyko/Window.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cstdint>

#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

class Editor {
public:
    explicit Editor(bool smoke);
    ~Editor();

    Editor(const Editor&) = delete;
    Editor& operator=(const Editor&) = delete;

    void Run();

private:
    void InitImGui();
    enum class GizmoMode { Translate, Rotate, Scale };
    enum class GizmoHandle { None, Center, AxisX, AxisY, Ring, Corner0, Corner1, Corner2, Corner3 };

    struct GizmoLayout {
        bool valid = false;
        glm::vec2 origin{0.0f, 0.0f};
        glm::vec2 axisX{0.0f, 0.0f};
        glm::vec2 axisY{0.0f, 0.0f};
        glm::vec2 corners[4]{};
        float ringRadius = 56.0f;
    };

    enum class PendingAction { None, NewScene, Open, OpenRecent, Exit, NewProject, OpenProject };
    enum class FileDialog { None, Open, Save };
    enum class TileTool { Brush, Rectangle, Bucket, Eyedropper, Stamp };
    enum class ProjectPrompt { None, Required, Create };
    enum class FolderRequest { None, CreateLocation, OpenProject, ExportGame };

    struct Checkpoint {
        hyko::Scene scene;
        glm::vec4 clearColor{41.0f / 255.0f, 41.0f / 255.0f, 41.0f / 255.0f, 1.0f};
        hyko::EntityId selected = hyko::kNullEntity;
        std::vector<hyko::EntityId> selection;
    };

    struct TransformBaseline {
        hyko::EntityId id = hyko::kNullEntity;
        glm::vec3 localPosition{0.0f};
        glm::quat localRotation{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 localScale{1.0f};
        glm::vec3 worldPosition{0.0f};
        glm::quat worldRotation{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 worldScale{1.0f};
    };

    void UpdateTitle();
    void HandleShortcuts();
    void RecordHistory();
    void CommitIfChanged(const Checkpoint& before);
    void StoreCheckpoint();
    void CloseGesture();
    void Undo();
    void Redo();
    void AfterHistory();
    DocumentPointers DocumentBinding();
    hyko::SceneAssetLookup AssetLookup();
    glm::vec4 ClearColorVec() const;
    void ApplyClearColor(const glm::vec4& color);
    std::string DocumentLabel() const;
    void Request(PendingAction action);
    void Perform(PendingAction action);
    void NewDocument();
    void BeginFileDialog(FileDialog dialog);
    bool Save();
    bool SaveDocument(const std::filesystem::path& path);
    bool LoadDocument(const std::filesystem::path& path);
    void FinishDialogAction();
    void RememberRecent(const std::filesystem::path& path);
    void TryRestoreProject();
    void RememberLastProject();
    void ApplyProject(Project project);
    void LoadProjectInput();
    void DrawProjectUi();
    void ServiceFolderPicker();
    void OpenSpritePickerForSprite(hyko::EntityId entityId);
    void OpenSpritePickerForParticles(hyko::EntityId entityId);
    void OpenSpritePickerForUi(hyko::EntityId entityId);
    void OpenMeshPickerForMesh(hyko::EntityId entityId);
    void OpenMeshPickerForParticles(hyko::EntityId entityId);
    void OpenMeshPickerForCollider(hyko::EntityId entityId);
    bool LoadUiFont(const std::filesystem::path& path);
    void BrowseUiFont();
    const hyko::Font* DefaultFont() const;
    std::filesystem::path ProjectAssets() const;
    std::filesystem::path ScenesDirectory() const;
    std::string MakeAssetId(const std::filesystem::path& path) const;
    std::filesystem::path ResolveAsset(std::string_view id) const;
    void CreateContentSprite(const std::filesystem::path& directory);
    void DrawDocumentPopups();
    void OpenExportDialog();
    void DrawExportPopup();
    void ServiceFileDialog();
    void BeginPlay();
    void StartPlay();
    void StopPlay();
    void BindScriptHost();
    void ApplyEditorMix();
    void PersistEditorMix();
    std::filesystem::path AudioSettingsPath() const;
    void BuildScripts(bool forceConfigure = false);
    void CompileScriptsIfNeeded();
    void PollScriptBuild();
    void LoadProjectScripts();
    void DrawScripts(hyko::Entity& entity);
    bool EditAssetField(hyko::ScriptField& field, const char* label);
    bool EditScriptField(hyko::ScriptField& field, const char* label, const std::vector<std::string>* enumNames);
    bool AddBehavior(hyko::EntityId id, const std::string& name);
    std::string BehaviorForSource(const std::filesystem::path& path) const;
    void ServicePrefabDialog();
    void DropPrefab(const std::filesystem::path& path, const glm::vec2& world);
    void EnsurePrimaryCamera();
    hyko::Camera GameCamera(int width, int height) const;
    hyko::ViewportPointer PlayPointer();

    void UpdateEditorCamera();
    void EndFlyCamera();
    void UpdateGizmos();
    void PaintTilemap();
    void DrawTilePreview();
    void ServiceImportMap();
    void ImportMap(const std::filesystem::path& path);
    bool SelectedTileCell(int& x, int& y) const;
    void BeginPaintCapture();
    void RenderScene();
    void RenderUi();
    void DrawDockspace();
    void DrawViewport();
    void DrawHighlight();
    void DrawCameraFrames();
    void DrawLightGizmos();
    void DrawSceneGizmoIconsAndVolumes();
    void DrawSkeletonOverlay(const hyko::Camera& camera);
    hyko::EntityId PickGizmoIcon() const;
    void DrawGizmos();
    void DrawHierarchy();
    void DrawHierarchyNode(hyko::EntityId id);
    void DrawCreateEntityMenu(hyko::EntityId parent);
    void HandleHierarchyDrop(hyko::EntityId target, bool allowInsertAfter);
    void DrawProperties();
    void DrawPrefabLink(hyko::EntityId id);
    void DrawInspectorTransform(hyko::Entity* entity);
    void DrawInspectorSprite(hyko::Entity* entity);
    void DrawInspectorRender(hyko::Entity* entity);
    void DrawInspectorAudio(hyko::Entity* entity);
    void DrawInspectorPhysics(hyko::Entity* entity);
    void DrawInspectorUi(hyko::Entity* entity);
    void DrawViewportSettings();
    void DrawDebugWindow();
    void DrawLayers();
    void DrawSorting(std::string& layer, int& order);
    void EditBlendMode(hyko::BlendMode& blend);
    void EditShaderSurface(
        std::string& vertexPath,
        std::string& fragmentPath,
        hyko::ShaderHandle& shader,
        std::vector<hyko::ShaderUniform>& uniforms);
    void DrawFramePalette(hyko::SpriteHandle asset, int& selected);
    void DrawContentBrowser();
    void DrawConsole();
    void RegisterConsoleCVars();
    void DrawGrid();
    void DrawGroundGrid();
    void SyncEditorCamera(int width, int height);
    void DrawGizmo3D();
    void DrawColliderOverlay(const hyko::Camera& camera);
    void DrawNavMeshOverlay(const hyko::Camera& camera);
    void DrawAnimatorLabels(const hyko::Camera& camera);
    bool MouseInViewport() const;
    bool TileEraseActive() const;
    bool MouseWorld(glm::vec2& out) const;
    // False when pixel-art upscale is off, or the cursor is in the letterbox.
    bool PixelSceneCursor(glm::vec2& localTopLeft, glm::vec2& scenePixels) const;
    // Full viewport, or the integer present rect when pixel-art upscale is on.
    void PresentWidgetRect(glm::vec2& origin, glm::vec2& size) const;
    glm::vec2 WorldToViewport(const glm::vec2& world) const;
    glm::vec2 WorldToViewport(const glm::vec3& world) const;
    GizmoLayout BuildGizmoLayout() const;
    GizmoHandle PickGizmo(const GizmoLayout& layout, const glm::vec2& mouse) const;
    void BeginGizmoDrag(GizmoHandle handle);
    void ApplyGizmoDrag();
    void OnViewportClick();
    hyko::EntityId PickEntityAt(const glm::vec2& world) const;
    hyko::EntityId PickEntity3D() const;
    bool CameraViewCorners(const hyko::Entity& entity, glm::vec2 corners[4]) const;
    void ClickSelect();
    void SelectOnly(hyko::EntityId id);
    void AddSelected(hyko::EntityId id);
    void ToggleSelected(hyko::EntityId id);
    void SelectRange(hyko::EntityId from, hyko::EntityId to);
    void SetSelection(std::vector<hyko::EntityId> ids, hyko::EntityId primary);
    void ClearSelection();
    void PruneSelection();
    void ReconcileSelection();
    bool IsSelected(hyko::EntityId id) const;
    // Selected entities that are not under another selected entity.
    std::vector<hyko::EntityId> SelectionRoots() const;
    // Roots, plus the primary when it is parented under another selected entity.
    std::vector<hyko::EntityId> GizmoTargets() const;
    void ApplyViewportPick(bool clearOnMiss);
    void BeginMarquee();
    void UpdateMarquee();
    void FinishMarquee();
    void CancelMarquee();
    bool TilemapOwnsViewport() const;
    bool ProjectToViewport(const glm::vec3& world, glm::vec2& screen) const;
    bool ClipSegmentToViewport(const glm::vec3& a, const glm::vec3& b, glm::vec2& outA, glm::vec2& outB) const;
    bool EntityScreenBounds(hyko::EntityId id, glm::vec2& minOut, glm::vec2& maxOut) const;
    void CaptureDragBaselines();
    void ApplyTranslationDelta(const glm::vec2& worldDelta);
    void ApplyLocalRotationDelta(float radians);
    void ApplyLocalScaleRatio(const glm::vec2& ratio);
    void ApplyGizmo3D(const glm::mat4& primaryWorld);
    void ApplyBatchInspectorTransform(
        hyko::EntityId id,
        const glm::vec3& positionBefore,
        const glm::quat& rotationBefore,
        const glm::vec3& scaleBefore);
    void AssignSprite(hyko::SpriteComponent& sprite, hyko::SpriteHandle asset);
    void AssignTileSprite(hyko::TilemapComponent& tilemap, hyko::SpriteHandle asset);

    hyko::EntityId CreateEntity(hyko::EntityId parent);
    hyko::EntityId CreateCamera(hyko::EntityId parent);
    hyko::EntityId CreateShape(hyko::EntityId parent, hyko::ShapeKind kind);
    hyko::EntityId CreateMeshPrimitive(hyko::EntityId parent, hyko::MeshPrimitive kind);
    void DestroyEntity(hyko::EntityId id);
    void DestroySelection();
    void CopyEntity(hyko::EntityId id);
    void CopySelection();
    void AppendClipboardTree(hyko::EntityId id);
    hyko::EntityId PasteEntity(hyko::EntityId parent = hyko::kNullEntity);
    hyko::EntityId DuplicateEntity(hyko::EntityId id);
    void DuplicateSelection();
    bool HasEntityClipboard() const { return !m_EntityClipboard.empty(); }
    std::string NextEntityName(std::string_view base = "Entity") const;
    void BeginRename(hyko::EntityId id);
    bool m_Smoke = false;
    std::shared_ptr<std::vector<hyko::LogMessage>> m_Lines;
    // Destroyed after the window. Window stays ahead of the GL resources.
    hyko::EventBus m_Events;
    hyko::ActionMap m_Actions;
    hyko::Window m_Window;
    hyko::ResourceManager m_Resources;
    hyko::AssetDatabase m_AssetDb;
    std::unordered_map<std::string, std::filesystem::file_time_type> m_PrefabStamps;
    InputEditor m_InputEditor;
    AnimatorGraph m_AnimatorGraph;
    PerformanceMonitor m_Performance;
    AudioManager m_AudioManager;
    SpriteEditor m_SpriteEditor;
    SpritePicker m_SpritePicker;
    MeshPicker m_MeshPicker;
    UiEditor m_UiEditor;
    hyko::AudioEngine m_Audio;
    hyko::Framebuffer m_Framebuffer;
    hyko::Renderer2D m_Renderer;
    hyko::Renderer3D m_Renderer3D;
    hyko::Lighting2D m_Lighting2D;
    hyko::DebugRenderer m_DebugRenderer;
    hyko::GpuProfiler m_GpuProfiler;
    hyko::PostProcessStack m_Post;
    hyko::Scene m_Scene;
    hyko::Localization m_Localization;
    hyko::ScriptRuntime m_Scripts;
    std::unique_ptr<hyko::PhysicsWorld> m_Physics;
    std::unique_ptr<hyko::PhysicsWorld3D> m_Physics3D;
    hyko::FontHandle m_Font;
    std::filesystem::path m_FontPath;
    History m_History;
    Checkpoint m_Checkpoint;
    Checkpoint m_Capture;
    bool m_Capturing = false;
    bool m_Playing = false;
    bool m_Paused = false;
    bool m_StepFrame = false;
    int m_PlayWindowX = 0;
    int m_PlayWindowY = 0;
    int m_PlayWindowW = 0;
    int m_PlayWindowH = 0;
    hyko::DisplayMode m_PlayDisplayMode = hyko::DisplayMode::Windowed;
    hyko::Scene m_PlaySnapshot;
    hyko::EntityId m_PlaySelected = hyko::kNullEntity;
    std::vector<hyko::EntityId> m_PlaySelection;
    std::filesystem::path m_ScenePath;
    EditorConfig m_Config;
    std::optional<Project> m_Project;
    std::vector<std::filesystem::path> m_Recent;
    std::filesystem::path m_RecentTarget;
    std::filesystem::path m_BrowserDir;
    std::filesystem::path m_ContentDir;
    std::filesystem::path m_SelectedContent;
    std::filesystem::path m_ProjectLocation;
    ProjectPrompt m_ProjectPrompt = ProjectPrompt::None;
    FolderRequest m_FolderRequest = FolderRequest::None;
    bool m_ArmProjectPopup = false;
    bool m_ProjectLocationChosen = false;

    struct ClipboardEntry {
        hyko::Entity entity;
        int parentIndex = -1;
    };
    std::vector<ClipboardEntry> m_EntityClipboard;

    bool m_OpenExportPopup = false;
    std::array<char, 128> m_ExportAppName{};
    std::array<char, 128> m_ExportWindowTitle{};
    int m_ExportWindowSize[2] = {1280, 720};
    bool m_ExportPruneAssets = true;
    bool m_ExportPackAssets = false;
    std::array<char, 1024> m_ExportIncludeDirs{};
    std::filesystem::path m_ExportOutputParent;
    std::filesystem::path m_ExportStartScene;
    std::vector<std::filesystem::path> m_ExportScenes;
    mutable std::mutex m_ExportMutex;
    std::thread m_ExportThread;
    bool m_ExportRunning = false;
    bool m_ExportDone = false;
    float m_ExportProgress = 0.0f;
    std::string m_ExportStatus;
    ExportResult m_ExportResult;
    bool m_OpenNewFolder = false;
    char m_ContentFilter[128] = {};
    char m_ProjectName[128] = {};
    ProjectMode m_NewProjectMode = ProjectMode::Mode2D;
    char m_NewContentFolder[128] = {};
    std::string m_ProjectError;
    PendingAction m_Pending = PendingAction::None;
    PendingAction m_AfterSave = PendingAction::None;
    FileDialog m_FileDialog = FileDialog::None;
    bool m_OpenUnsaved = false;
    bool m_OpenFileDialog = false;
    bool m_CloseConfirmed = false;
    char m_FileName[512] = {};
    enum class ViewportMode { View2D, View3D };
    enum class MarqueeState { None, Pending, Active };

    hyko::Camera m_Camera;
    ViewportMode m_ViewportMode = ViewportMode::View2D;
    glm::vec2 m_View2DPosition{0.0f, 0.0f};
    float m_View2DSize = hyko::CameraComponent::kDefaultOrthographicSize;
    glm::vec3 m_OrbitPivot{0.0f};
    float m_OrbitYaw = 0.6f;
    float m_OrbitPitch = 0.4f;
    float m_OrbitDistance = 18.0f;
    float m_OrbitFov = 60.0f;
    glm::vec3 m_FlyPosition{0.0f, 8.0f, 14.0f};
    float m_FlyYaw = 0.6f;
    float m_FlyPitch = 0.4f;
    double m_FlySavedCursorX = 0.0;
    double m_FlySavedCursorY = 0.0;
    double m_FlyLastCursorX = 0.0;
    double m_FlyLastCursorY = 0.0;
    bool m_Orbiting = false;
    bool m_Flying = false;
    bool m_UsingGizmo3D = false;
    hyko::ShaderHandle m_GridShader;
    std::uint32_t m_GridVao = 0;
    glm::vec2 m_SavedCameraPosition{0.0f, 0.0f};
    float m_SavedCameraSize = hyko::CameraComponent::kDefaultOrthographicSize;
    bool m_WarnedMissingCamera = false;
    float m_PlayScrollY = 0.0f;
    float m_ClearColor[4] = {41.0f / 255.0f, 41.0f / 255.0f, 41.0f / 255.0f, 1.0f};
    float m_GridColor[4] = {1.0f, 1.0f, 1.0f, 10.0f / 255.0f};
    glm::vec4 m_SavedClearColor = glm::vec4(0.0f);
    bool m_ImGuiReady = false;
    bool m_ViewportHovered = false;
    bool m_ViewportFocused = false;
    int m_ViewportWidth = 0;
    int m_ViewportHeight = 0;
    glm::vec2 m_ViewportMin{0.0f, 0.0f};
    glm::vec2 m_ViewportMax{0.0f, 0.0f};
    float m_LastMouseX = 0.0f;
    float m_LastMouseY = 0.0f;
    bool m_Panning = false;
    bool m_HandledViewportClick = false;
    int m_PaintButton = -1;
    bool m_VSync = true;
    hyko::ViewMode m_ViewMode = hyko::ViewMode::Lit;
    bool m_ShowColliders = false;
    bool m_ShowNavMesh = false;
    bool m_ShowGizmoIcons = true;
    bool m_ShowAudioVolumes = true;
    bool m_ShowSkeletons = false;
    bool m_ShowAnimatorStates = true;
    bool m_ShowUiInViewport = true;
    bool m_LiveParticles = false;
    bool m_ShowLayers = false;
    bool m_ShowViewportSettings = false;
    bool m_ShowDebug = false;
    std::vector<std::string> m_HiddenLayers;
    GizmoMode m_GizmoMode = GizmoMode::Translate;
    GizmoHandle m_ActiveHandle = GizmoHandle::None;
    glm::vec2 m_DragStartMouseWorld{0.0f, 0.0f};
    glm::vec2 m_DragStartEntityWorld{0.0f, 0.0f};
    glm::vec3 m_DragStartScale{1.0f};
    glm::vec2 m_DragCorner{0.5f, 0.5f};
    glm::quat m_DragStartRotation{1.0f, 0.0f, 0.0f, 0.0f};
    float m_DragStartWorldRotation = 0.0f;
    float m_DragStartAngle = 0.0f;
    std::vector<TransformBaseline> m_DragBaselines;
    bool m_Gizmo3DDrag = false;
    glm::vec3 m_Gizmo3DStartPosition{0.0f};
    glm::quat m_Gizmo3DStartRotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 m_Gizmo3DStartScale{1.0f};
    float m_GridStep = 1.0f;
    float m_RotationSnapDegrees = 15.0f;
    MarqueeState m_Marquee = MarqueeState::None;
    glm::vec2 m_MarqueeAnchor{0.0f};
    glm::vec2 m_MarqueeCurrent{0.0f};
    bool m_MarqueeShift = false;
    bool m_MarqueeCtrl = false;
    std::vector<hyko::EntityId> m_MarqueeBase;
    double m_LastTime = 0.0;
    bool m_HasLastTime = false;
    float m_FrameSeconds = 0.0f;
    hyko::EntityId m_Selected = hyko::kNullEntity;
    hyko::EntityId m_HoveredEntity = hyko::kNullEntity;
    std::vector<hyko::EntityId> m_Selection;
    hyko::EntityId m_Renaming = hyko::kNullEntity;
    hyko::EntityId m_NameEditId = hyko::kNullEntity;
    bool m_RenameFocus = false;
    int m_BrushFrame = 0;
    TileTool m_TileTool = TileTool::Brush;
    int m_ActiveRule = 0;
    int m_RuleMask = 0;
    int m_StampFrame = 0;
    int m_StampColumns = 1;
    int m_StampRows = 1;
    bool m_PaletteDragging = false;
    int m_PaletteAnchorFrame = 0;
    int m_PaintAnchorX = 0;
    int m_PaintAnchorY = 0;
    int m_PaintCellX = 0;
    int m_PaintCellY = 0;
    bool m_PaintHasCell = false;
    int m_StampLastX = 0;
    int m_StampLastY = 0;
    bool m_StampPlaced = false;
    bool m_ImportMapRequested = false;
    int m_LayerEdit = -1;
    char m_LayerEditText[64] = {};
    char m_NewLayer[64] = {};
    char m_RenameBuffer[128] = {};
    char m_NameBuffer[128] = {};
    char m_ComponentQuery[128] = {};
    bool m_FocusComponentSearch = false;
    char m_CreateEntityQuery[128] = {};
    bool m_FocusCreateEntitySearch = false;
    ScriptBuild m_ScriptBuild;
    ScriptBuild::SourceSnapshot m_ScriptSnapshot;
    bool m_ScriptSnapshotValid = false;
    bool m_ToolchainRebuildAttempted = false;
    bool m_ScriptRebuildQueued = false;
    bool m_PlayAfterScripts = false;
    float m_ScriptPoll = 0.0f;
    hyko::Subscription m_WindowFocusSub;
    bool m_SavePrefab = false;
    bool m_ConsoleShowTrace = true;
    bool m_ConsoleShowInfo = true;
    bool m_ConsoleShowWarn = true;
    bool m_ConsoleShowError = true;
    bool m_ConsoleCollapse = false;
    bool m_ConsoleTimestamps = true;
    bool m_ConsoleClearOnPlay = true;
    bool m_ConsoleAutoScroll = true;
    char m_ConsoleFilter[128] = {};
    char m_ConsoleCommand[256] = {};
    std::vector<std::string> m_ConsoleHistory;
    int m_ConsoleHistoryIndex = -1;
};
