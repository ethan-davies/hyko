#include "Editor.h"

#include "EditorUtil.h"
#include "tools/NativeFileDialog.h"

#include "hyko/AssetPath.h"
#include "hyko/Events.h"

#include <glad/gl.h>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#endif

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <imgui_internal.h>

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr std::size_t kMaxLogLines = 1000;

void RegisterConsoleSink(const std::shared_ptr<std::vector<hyko::LogMessage>>& lines) {
    hyko::AddLogSink([lines](const hyko::LogMessage& message) {
        lines->push_back(message);
        if (lines->size() > kMaxLogLines) {
            lines->erase(lines->begin());
        }
    });
}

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
        return ImVec4(0.60f, 0.60f, 0.60f, 1.0f);
    case hyko::LogLevel::Info:
        return ImVec4(0.90f, 0.90f, 0.90f, 1.0f);
    case hyko::LogLevel::Warn:
        return ImVec4(0.95f, 0.80f, 0.30f, 1.0f);
    case hyko::LogLevel::Error:
        return ImVec4(0.95f, 0.40f, 0.40f, 1.0f);
    }
    return ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
}

}  // namespace

Editor::Editor(bool smoke)
    : m_Smoke(smoke)
    , m_Lines(std::make_shared<std::vector<hyko::LogMessage>>())
    , m_Window((
          RegisterConsoleSink(m_Lines),
          hyko::InstallDefaultLogSink(),
          hyko::WindowProps{1280, 720, "Hyko Editor"}))
    , m_InputEditor(m_Actions, m_Window.GetInput())
    , m_SpriteEditor(m_Resources)
    , m_SpritePicker(m_Resources)
    , m_MeshPicker(m_Resources)
    , m_Framebuffer(m_Window.FramebufferWidth(), m_Window.FramebufferHeight())
    , m_Renderer(
          m_Resources,
          m_Resources.LoadShader(hyko::AssetPath("shaders/quad.vert"), hyko::AssetPath("shaders/quad.frag")))
    , m_Renderer3D(
          m_Resources,
          m_Resources.LoadShader(hyko::AssetPath("shaders/mesh.vert"), hyko::AssetPath("shaders/mesh.frag")))
    , m_Lighting2D(m_Resources)
    , m_Post(m_Resources) {
    m_GridShader = m_Resources.LoadShader(hyko::AssetPath("shaders/grid.vert"), hyko::AssetPath("shaders/grid.frag"));
    glGenVertexArrays(1, &m_GridVao);
    m_Window.SetEventBus(&m_Events);
    m_WindowFocusSub = m_Events.Subscribe<hyko::WindowFocusEvent>([this](const hyko::WindowFocusEvent& event) {
        if (event.focused) {
            m_ScriptPoll = 0.0f;
            CompileScriptsIfNeeded();
        }
    });
    m_View2DSize = 10.0f;
    SyncEditorCamera(m_Framebuffer.Width(), m_Framebuffer.Height());
    LoadUiFont(hyko::AssetPath("fonts/Roboto-Regular.ttf"));
    StoreCheckpoint();
    InitImGui();
    BindScriptHost();
    if (!m_Smoke) {
        TryRestoreProject();
    }
}

Editor::~Editor() {
    EndFlyCamera();
    if (m_GridVao != 0) {
        glDeleteVertexArrays(1, &m_GridVao);
        m_GridVao = 0;
    }
    if (m_ExportThread.joinable()) {
        m_ExportThread.join();
    }
    if (!m_ImGuiReady) {
        return;
    }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    m_ImGuiReady = false;
}

void Editor::InitImGui() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_ViewportsEnable;
    io.ConfigDpiScaleFonts = true;
    io.ConfigDpiScaleViewports = true;
    // Dragging a panel only starts from its tab or title bar, so a slider drag
    // or an empty area in the inspector does not undock the window.
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    io.ConfigDockingTransparentPayload = true;
    io.IniFilename = "imgui.ini";

    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();

    float scale = 1.0f;
    if (GLFWmonitor* monitor = glfwGetPrimaryMonitor()) {
        scale = ImGui_ImplGlfw_GetContentScaleForMonitor(monitor);
    }
    if (scale <= 0.0f) {
        scale = 1.0f;
    }
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
    // Platform windows show the desktop through rounded corners.
    style.WindowRounding = 0.0f;
    style.Colors[ImGuiCol_WindowBg].w = 1.0f;

    ImGui_ImplGlfw_InitForOpenGL(m_Window.NativeHandle(), true);
    ImGui_ImplOpenGL3_Init("#version 330 core");
#if defined(_WIN32)
    hyko::SetNativeDialogOwner(glfwGetWin32Window(m_Window.NativeHandle()));
#endif
    m_ImGuiReady = true;
}

void Editor::Run() {
    using Clock = std::chrono::steady_clock;
    const auto elapsedMs = [](Clock::time_point start, Clock::time_point end) -> float {
        return std::chrono::duration<float, std::milli>(end - start).count();
    };
    int frames = 0;
    while (true) {
        FrameProfileSample profile{};
        const auto tInputStart = Clock::now();
        m_Window.PollEvents();
        m_Audio.Update();
        // WantTextInput and the viewport rect still describe the previous frame.
        // NewFrame clears the text flag before this frame's widgets run.
        hyko::InputGate gate;
        if (!m_Playing) {
            gate.keyboard = false;
            gate.mouseButtons = false;
            gate.gamepad = false;
        } else {
            gate.keyboard = !ImGui::GetIO().WantTextInput;
            gate.mouseButtons = MouseInViewport();
            gate.gamepad = true;
        }
        hyko::PumpInput(m_Window.GetInput(), m_Actions, m_Events, gate);
        profile.inputMs = elapsedMs(tInputStart, Clock::now());
        if (m_Window.ShouldClose()) {
            if (m_Smoke || m_CloseConfirmed || (!m_History.Dirty() && !m_SpriteEditor.HasUnsavedChanges())) {
                break;
            }
            m_Window.CancelClose();
            if (m_Playing) {
                StopPlay();
            }
            m_SpriteEditor.ConfirmClose([this] {
                if (m_History.Dirty()) {
                    m_Pending = PendingAction::Exit;
                    m_OpenUnsaved = true;
                } else {
                    m_CloseConfirmed = true;
                    m_Window.RequestClose();
                }
            });
        }

        const int windowWidth = m_Window.FramebufferWidth();
        const int windowHeight = m_Window.FramebufferHeight();
        if (windowWidth == 0 || windowHeight == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }

        const double now = hyko::Window::GetTime();
        float dt = 0.0f;
        if (m_HasLastTime) {
            dt = static_cast<float>(now - m_LastTime);
        }
        m_LastTime = now;
        m_HasLastTime = true;
        const float rawDt = dt;
        if (dt > 0.25f) {
            dt = 0.25f;
        }
        m_FrameSeconds = dt;
        profile.frameMs = rawDt * 1000.0f;
        profile.fps = rawDt > 0.0f ? 1.0f / rawDt : 0.0f;

        m_SpriteEditor.ServiceDialogs();
        m_MeshPicker.ServiceDialogs();
        ServiceFileDialog();
        ServiceImportMap();
        ServicePrefabDialog();
        ServiceFolderPicker();
        PollScriptBuild();
        if (!m_Smoke) {
            m_ScriptPoll += dt;
            if (m_ScriptPoll >= 0.5f) {
                m_ScriptPoll = 0.0f;
                CompileScriptsIfNeeded();
            }
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        UpdateTitle();
        UpdateEditorCamera();
        UpdateGizmos();
        PaintTilemap();
        if (!m_Playing) {
            m_Scene.SetPoseInterpolation(-1.0f, -1.0f);
        }
        const bool stepFrame = m_Playing && m_Paused && m_StepFrame;
        m_StepFrame = false;
        if (m_Playing && (!m_Paused || stepFrame)) {
            m_Scene.SetPoseInterpolation(-1.0f, -1.0f);
            const float simDt = stepFrame ? hyko::PhysicsWorld::kFixedDeltaTime : dt;
            m_Scene.AdvanceScreenTransition(simDt);
            int width = m_ViewportWidth;
            int height = m_ViewportHeight;
            if (width <= 0 || height <= 0) {
                width = m_Framebuffer.Width();
                height = m_Framebuffer.Height();
            }
            if (width > 0 && height > 0) {
                m_Post.Resize(width, height, m_Scene.PostProcess());
                width = m_Post.SceneWidth();
                height = m_Post.SceneHeight();
            }
            const hyko::ViewportPointer pointer = PlayPointer();
            const hyko::Camera gameView = GameCamera(width, height);
            const float scaledDt = m_Scripts.ScaleDelta(simDt);
            const auto tScriptsStart = Clock::now();
            m_Scripts.Tick(scaledDt);
            if (m_Scripts.IsPlaying()) {
                glm::vec4 clearColor = ClearColorVec();
                const bool switched = m_Scripts.ApplySceneSwitches(4, clearColor) > 0;
                const bool asyncSwapped = m_Scripts.PumpAsyncSceneLoad(clearColor);
                if (switched || asyncSwapped) {
                    ApplyClearColor(clearColor);
                }
            }
            profile.scriptsMs = elapsedMs(tScriptsStart, Clock::now());
            const auto tPhysStart = Clock::now();
            m_Scripts.StepFixed(scaledDt, &m_Events);
            if (stepFrame) {
                m_Scene.SetPoseInterpolation(1.0f, 1.0f);
            } else {
                const float alpha2D = m_Physics ? m_Physics->InterpolationAlpha() : 0.0f;
                const float alpha3D = m_Physics3D ? m_Physics3D->InterpolationAlpha() : 0.0f;
                m_Scene.SetPoseInterpolation(alpha2D, alpha3D);
            }
            profile.physicsMs = elapsedMs(tPhysStart, Clock::now());
            const auto tSceneStart = Clock::now();
            m_Scene.Update(scaledDt, m_Resources, pointer, &m_Actions, &gameView, &m_Events, m_Physics3D.get());
            m_Scripts.DispatchAnimationEvents();
            m_Scene.UpdateAudio(m_Audio, m_Resources, gameView);
            profile.sceneUpdateMs = elapsedMs(tSceneStart, Clock::now());
        }
        if (!m_Playing) {
            const auto tSceneStart = Clock::now();
            m_Scene.SimulateParticles(dt);
            profile.sceneUpdateMs = elapsedMs(tSceneStart, Clock::now());
        }
        const hyko::SpriteHandle skip =
            m_SpriteEditor.HasUnsavedChanges() ? m_SpriteEditor.Current() : hyko::SpriteHandle{};
        for (const hyko::SpriteHandle handle : m_Resources.ReloadChanged(skip)) {
            m_SpriteEditor.NoteReloaded(handle);
        }
        if (m_AssetDb.IsLoaded()) {
            m_AssetDb.PollChanges(true);
            if (!m_Playing) {
                bool prefabChanged = false;
                for (const hyko::Entity& entity : m_Scene.Entities()) {
                    if (entity.prefab.asset.empty()) {
                        continue;
                    }
                    const std::filesystem::path prefabPath = ResolveAsset(entity.prefab.asset);
                    std::error_code err;
                    if (prefabPath.empty() || !std::filesystem::is_regular_file(prefabPath, err) || err) {
                        continue;
                    }
                    const auto writeTime = std::filesystem::last_write_time(prefabPath, err);
                    if (err) {
                        continue;
                    }
                    const std::string key = prefabPath.lexically_normal().generic_string();
                    const auto it = m_PrefabStamps.find(key);
                    if (it == m_PrefabStamps.end()) {
                        m_PrefabStamps[key] = writeTime;
                    } else if (it->second != writeTime) {
                        it->second = writeTime;
                        prefabChanged = true;
                    }
                }
                if (prefabChanged) {
                    hyko::SyncPrefabInstances(m_Scene, AssetLookup());
                    hyko::Info("Hot-reloaded modified prefab instances");
                }
            }
        }
        const auto tRenderStart = Clock::now();
        RenderScene();
        profile.renderMs = elapsedMs(tRenderStart, Clock::now());

        const auto tUiStart = Clock::now();
        RenderUi();
        profile.uiMs = elapsedMs(tUiStart, Clock::now());

        const auto tSwapStart = Clock::now();
        m_Window.SwapBuffers();
        profile.swapMs = elapsedMs(tSwapStart, Clock::now());

        const hyko::Renderer2D::Statistics renderStats = m_Renderer.Stats();
        profile.drawCalls = renderStats.drawCalls;
        profile.quads = renderStats.quadCount;
        const hyko::Renderer3D::Statistics render3DStats = m_Renderer3D.Stats();
        profile.drawCalls3D = render3DStats.drawCalls;
        profile.opaqueDraws3D = render3DStats.opaqueDraws;
        profile.transparentDraws3D = render3DStats.transparentDraws;
        profile.skinnedDraws3D = render3DStats.skinnedDraws;
        profile.triangles3D = render3DStats.triangles;
        profile.vertices3D = render3DStats.vertices;
        profile.shadowDrawCalls3D = render3DStats.shadowDrawCalls;
        profile.shadowTriangles3D = render3DStats.shadowTriangles;
        profile.pointLights3D = render3DStats.pointLights;
        profile.spotLights3D = render3DStats.spotLights;
        profile.shadowLights3D = render3DStats.shadowLights;
        profile.skyboxDrawn3D = render3DStats.skyboxDrawn;
        m_Performance.Record(profile);

        if (m_Smoke && ++frames >= 3) {
            m_Window.RequestClose();
        }
    }
}

void Editor::RenderScene() {
    if (m_ViewportWidth > 0 && m_ViewportHeight > 0 &&
        (m_ViewportWidth != m_Framebuffer.Width() || m_ViewportHeight != m_Framebuffer.Height())) {
        m_Framebuffer.Resize(m_ViewportWidth, m_ViewportHeight);
    }

    const int viewWidth = m_Framebuffer.Width();
    const int viewHeight = m_Framebuffer.Height();
    if (viewWidth <= 0 || viewHeight <= 0) {
        return;
    }
    m_Post.Resize(viewWidth, viewHeight, m_Scene.PostProcess());
    const int width = m_Post.SceneWidth();
    const int height = m_Post.SceneHeight();
    if (width <= 0 || height <= 0) {
        return;
    }

    m_Post.SceneTarget().Bind();
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, width, height);
    glClearColor(m_ClearColor[0], m_ClearColor[1], m_ClearColor[2], m_ClearColor[3]);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    m_Renderer3D.SetViewMode(m_ViewMode);
    if (!m_Playing) {
        SyncEditorCamera(width, height);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        if (m_ViewportMode == ViewportMode::View3D) {
            DrawGroundGrid();
        }
        if (m_ViewMode == hyko::ViewMode::Wireframe) {
            glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
        }
        const float shaderTime = static_cast<float>(hyko::Window::GetTime());
        m_Renderer3D.Begin(m_Camera, shaderTime);
        m_Scene.RenderMeshes(m_Renderer3D, m_Resources);
        if (m_HoveredEntity != hyko::kNullEntity && !IsSelected(m_HoveredEntity)) {
            m_Scene.RenderMeshOutline(
                m_HoveredEntity,
                m_Renderer3D,
                m_Resources,
                glm::vec4(1.0f, 1.0f, 1.0f, 0.70f),
                1.75f,
                width,
                height);
        }
        for (hyko::EntityId id : m_Selection) {
            if (id == m_Selected) {
                continue;
            }
            m_Scene.RenderMeshOutline(
                id,
                m_Renderer3D,
                m_Resources,
                glm::vec4(1.0f, 196.0f / 255.0f, 64.0f / 255.0f, 0.65f),
                1.75f,
                width,
                height);
        }
        if (m_Selected != hyko::kNullEntity) {
            m_Scene.RenderMeshOutline(
                m_Selected,
                m_Renderer3D,
                m_Resources,
                glm::vec4(1.0f, 196.0f / 255.0f, 64.0f / 255.0f, 0.95f),
                2.5f,
                width,
                height);
        }
        m_Renderer3D.End();
        m_Renderer.Begin(m_Camera, true, shaderTime);
        if (m_ViewportMode == ViewportMode::View2D) {
            DrawGrid();
        }
        const hyko::Font* font = DefaultFont();
        m_Scene.Render(m_Renderer, m_Resources, m_HiddenLayers, font);
        DrawColliderOverlay(m_Camera);
        m_Renderer.End();
        if (m_ViewMode != hyko::ViewMode::Unlit) {
            m_Lighting2D.RenderAndComposite(m_Scene, m_Camera, m_Renderer, m_Resources, 0, 0, width, height);
        }

        if (m_ShowUiInViewport && font != nullptr) {
            const hyko::Camera gameView = GameCamera(width, height);
            const hyko::Camera uiView = hyko::MakeUiCamera(gameView);
            m_Renderer.Begin(uiView, false, shaderTime);
            m_Scene.RenderUi(m_Renderer, *font, uiView, &m_Resources);
            m_Renderer.End();
        }
    } else {
        if (m_Scene.PrimaryCamera() == nullptr && !m_WarnedMissingCamera) {
            hyko::Warn("No primary camera. Using a camera at the origin.");
            m_WarnedMissingCamera = true;
        }
        if (m_ViewMode == hyko::ViewMode::Wireframe) {
            glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
        }
        const std::vector<hyko::CameraPass> passes = m_Scene.CameraPasses(width, height);
        glEnable(GL_SCISSOR_TEST);
        bool resetStats = true;
        const float shaderTime = static_cast<float>(hyko::Window::GetTime());
        for (const hyko::CameraPass& pass : passes) {
            glViewport(pass.x, pass.y, pass.width, pass.height);
            glScissor(pass.x, pass.y, pass.width, pass.height);
            glClear(GL_DEPTH_BUFFER_BIT);
            m_Renderer3D.Begin(pass.camera, shaderTime, resetStats);
            m_Scene.RenderMeshes(m_Renderer3D, m_Resources);
            m_Renderer3D.End();
            m_Renderer.Begin(pass.camera, resetStats, shaderTime);
            resetStats = false;
            const hyko::Font* font = DefaultFont();
            m_Scene.Render(m_Renderer, m_Resources, m_HiddenLayers, font);
            DrawColliderOverlay(pass.camera);
            DrawAnimatorLabels(pass.camera);
            m_Renderer.End();
            if (m_ViewMode != hyko::ViewMode::Unlit) {
                m_Lighting2D.RenderAndComposite(
                    m_Scene,
                    pass.camera,
                    m_Renderer,
                    m_Resources,
                    pass.x,
                    pass.y,
                    pass.width,
                    pass.height);
            }
            m_DebugRenderer.Draw(m_Scripts.DebugOverlay(), pass.camera.ViewProjection());
            if (pass.drawUi && font != nullptr) {
                const hyko::Camera uiView = hyko::MakeUiCamera(pass.camera);
                m_Renderer.Begin(uiView, false, shaderTime);
                m_Scene.RenderUi(m_Renderer, *font, uiView, &m_Resources);
                m_Renderer.End();
            }
        }
        glDisable(GL_SCISSOR_TEST);
        glViewport(0, 0, width, height);
    }

    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    m_Framebuffer.Bind();
    m_Post.Apply(m_Scene.PostProcess());
    m_Post.DrawTransition(m_Scene.ScreenTransition());
    m_Framebuffer.Unbind();
}

void Editor::RenderUi() {
    DrawDockspace();
    DrawViewport();
    DrawHierarchy();
    DrawProperties();
    DrawLayers();
    DrawViewportSettings();
    DrawDebugWindow();
    m_SpriteEditor.Draw();
    m_SpritePicker.Draw();
    m_MeshPicker.Draw();
    {
        const int fbW = m_Framebuffer.Width() > 0 ? m_Framebuffer.Width() : 1280;
        const int fbH = m_Framebuffer.Height() > 0 ? m_Framebuffer.Height() : 720;
        UiEditor::Context uiCtx{
            m_Scene,
            m_Resources,
            m_Renderer,
            m_Renderer3D,
            DefaultFont(),
            m_Selected,
            GameCamera(fbW, fbH),
            m_HiddenLayers,
            ClearColorVec(),
            m_Playing,
            [this](hyko::EntityId id) { OpenSpritePickerForUi(id); },
            m_FontPath.filename().string(),
            [this]() { BrowseUiFont(); },
        };
        m_UiEditor.Draw(uiCtx);
    }
    m_InputEditor.Draw();
    AnimatorGraph::Context graph;
    graph.scene = &m_Scene;
    graph.resources = &m_Resources;
    graph.playing = m_Playing;
    graph.selected = m_Selected;
    graph.playSelected = m_PlaySelected;
    m_AnimatorGraph.Draw(graph);
    m_AudioManager.Draw(m_Audio, [this] { PersistEditorMix(); });
    const bool is3DProject = m_Project.has_value() && m_Project->Is3D();
    m_Performance.Draw(m_Scene, m_Resources, is3DProject);
    DrawContentBrowser();
    DrawConsole();
    DrawDocumentPopups();
    DrawProjectUi();
    RecordHistory();

    ImGui::Render();

    const int width = m_Window.FramebufferWidth();
    const int height = m_Window.FramebufferHeight();
    glViewport(0, 0, width, height);
    glClearColor(0.10f, 0.10f, 0.10f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

    if ((ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable) != 0) {
        GLFWwindow* backup = glfwGetCurrentContext();
        ImGui::UpdatePlatformWindows();
        ImGui::RenderPlatformWindowsDefault();
        glfwMakeContextCurrent(backup);
    }
}

void Editor::DrawDockspace() {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::SetNextWindowViewport(viewport->ID);

    ImGuiWindowFlags windowFlags = ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoDocking;
    windowFlags |= ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse;
    windowFlags |= ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove;
    windowFlags |= ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("Dockspace", nullptr, windowFlags);
    ImGui::PopStyleVar(3);

    if (ImGui::BeginMenuBar()) {
        HandleShortcuts();
        if (ImGui::BeginMenu("File")) {
            if (ImGui::MenuItem("New Project...")) {
                Request(PendingAction::NewProject);
            }
            if (ImGui::MenuItem("Open Project...")) {
                Request(PendingAction::OpenProject);
            }
            ImGui::Separator();
            const bool hasProject = m_Project.has_value();
            if (ImGui::MenuItem("New Scene", "Ctrl+N", false, hasProject)) {
                Request(PendingAction::NewScene);
            }
            if (ImGui::MenuItem("Open Scene...", "Ctrl+O", false, hasProject)) {
                Request(PendingAction::Open);
            }
            if (m_ViewportMode == ViewportMode::View2D &&
                ImGui::MenuItem("Import Map...", nullptr, false, hasProject && !m_Playing)) {
                m_ImportMapRequested = true;
            }
            if (ImGui::BeginMenu("Open Recent", hasProject && !m_Recent.empty())) {
                bool any = false;
                for (const std::filesystem::path& path : m_Recent) {
                    std::error_code error;
                    if (!std::filesystem::exists(path, error) || error) {
                        continue;
                    }
                    any = true;
                    if (ImGui::MenuItem(DisplayPath(path).c_str())) {
                        m_RecentTarget = path;
                        Request(PendingAction::OpenRecent);
                    }
                }
                if (!any) {
                    ImGui::TextDisabled("No recent scenes");
                }
                ImGui::EndMenu();
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Save", "Ctrl+S", false, hasProject)) {
                Save();
            }
            if (ImGui::MenuItem("Save As...", nullptr, false, hasProject)) {
                BeginFileDialog(FileDialog::Save);
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Export Game...", nullptr, false, hasProject && !m_Playing)) {
                OpenExportDialog();
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Exit")) {
                Request(PendingAction::Exit);
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Edit")) {
            if (ImGui::MenuItem("Undo", "Ctrl+Z", false, !m_Playing && m_History.CanUndo())) {
                Undo();
            }
            if (ImGui::MenuItem("Redo", "Ctrl+Y", false, !m_Playing && m_History.CanRedo())) {
                Redo();
            }
            ImGui::Separator();
            const bool hasSelection = !m_Playing && m_Selected != hyko::kNullEntity && m_Scene.Find(m_Selected) != nullptr;
            if (ImGui::MenuItem("Copy", "Ctrl+C", false, hasSelection)) {
                CopySelection();
            }
            if (ImGui::MenuItem("Paste", "Ctrl+V", false, !m_Playing && HasEntityClipboard())) {
                PasteEntity();
            }
            if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, hasSelection)) {
                DuplicateSelection();
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Window")) {
            bool spriteEditor = m_SpriteEditor.IsOpen();
            if (ImGui::MenuItem("Sprite Editor", nullptr, &spriteEditor)) {
                m_SpriteEditor.SetOpen(spriteEditor);
            }
            bool meshBrowser = m_MeshPicker.IsOpen();
            if (ImGui::MenuItem("Mesh Browser", nullptr, &meshBrowser)) {
                m_MeshPicker.SetOpen(meshBrowser);
            }
            bool uiEditor = m_UiEditor.IsOpen();
            if (ImGui::MenuItem("UI Editor", nullptr, &uiEditor)) {
                m_UiEditor.SetOpen(uiEditor);
            }
            bool inputEditor = m_InputEditor.IsOpen();
            if (ImGui::MenuItem("Input Map", nullptr, &inputEditor)) {
                m_InputEditor.SetOpen(inputEditor);
            }
            bool animatorGraph = m_AnimatorGraph.IsOpen();
            if (ImGui::MenuItem("Animator", nullptr, &animatorGraph)) {
                m_AnimatorGraph.SetOpen(animatorGraph);
            }
            bool audioManager = m_AudioManager.IsOpen();
            if (ImGui::MenuItem("Audio Manager", nullptr, &audioManager)) {
                m_AudioManager.SetOpen(audioManager);
            }
            if (m_ViewportMode == ViewportMode::View2D) {
                ImGui::MenuItem("Layers", nullptr, &m_ShowLayers);
            }
            ImGui::MenuItem("Viewport Settings", nullptr, &m_ShowViewportSettings);
            ImGui::MenuItem("Debug", nullptr, &m_ShowDebug);
            ImGui::Separator();
            if (ImGui::BeginMenu("Performance")) {
                bool timing = m_Performance.IsTimingOpen();
                if (ImGui::MenuItem("Frame & Timing Monitor", nullptr, &timing)) {
                    m_Performance.SetTimingOpen(timing);
                }
                bool renderer = m_Performance.IsRendererOpen();
                if (ImGui::MenuItem("Renderer & Scene Monitor", nullptr, &renderer)) {
                    m_Performance.SetRendererOpen(renderer);
                }
                ImGui::EndMenu();
            }
            ImGui::EndMenu();
        }
        const std::string documentLabel = DocumentLabel();
        const float labelWidth = ImGui::CalcTextSize(documentLabel.c_str()).x;
        const float right = ImGui::GetWindowWidth() - labelWidth - ImGui::GetStyle().FramePadding.x * 2.0f;
        if (right > ImGui::GetCursorPosX()) {
            ImGui::SameLine(right);
        }
        ImGui::TextUnformatted(documentLabel.c_str());
        ImGui::EndMenuBar();
    }

    const ImGuiID dockspaceId = ImGui::GetID("HykoDockspaceV4");
    if (ImGui::DockBuilderGetNode(dockspaceId) == nullptr) {
        ImGui::DockBuilderRemoveNode(dockspaceId);
        ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockspaceId, ImGui::GetContentRegionAvail());

        ImGuiID center = dockspaceId;
        ImGuiID bottom = 0;
        ImGui::DockBuilderSplitNode(dockspaceId, ImGuiDir_Down, 0.25f, &bottom, &center);
        ImGuiID right = 0;
        ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.22f, &right, &center);
        ImGuiID left = 0;
        ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.22f, &left, &center);
        ImGui::DockBuilderDockWindow("Viewport", center);
        ImGui::DockBuilderDockWindow("Hierarchy", left);
        ImGui::DockBuilderDockWindow("Console", bottom);
        ImGui::DockBuilderDockWindow("Content Browser", bottom);
        ImGui::DockBuilderDockWindow("Audio Manager###HykoAudioManager", bottom);
        ImGui::DockBuilderDockWindow("Properties", right);
        ImGui::DockBuilderFinish(dockspaceId);
    }

    ImGui::DockSpace(dockspaceId, ImVec2(0.0f, 0.0f));
    ImGui::End();
}

void Editor::DrawConsole() {
    ImGui::Begin("Console");
    if (ImGui::Button("Clear")) {
        m_Lines->clear();
    }
    ImGui::Separator();

    ImGui::BeginChild(
        "ConsoleScroll",
        ImVec2(0.0f, 0.0f),
        ImGuiChildFlags_None,
        ImGuiWindowFlags_HorizontalScrollbar);

    const bool atBottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY();
    const std::vector<hyko::LogMessage> lines = *m_Lines;
    for (const hyko::LogMessage& line : lines) {
        ImGui::TextColored(LevelColor(line.level), "[%s] %s", LevelLabel(line.level), line.text.c_str());
    }
    if (atBottom) {
        ImGui::SetScrollHereY(1.0f);
    }

    ImGui::EndChild();
    ImGui::End();
}

void Editor::UpdateTitle() {
    std::string title = "Hyko Editor";
    if (m_Project) {
        title += " - ";
        title += m_Project->Name();
    }
    title += " - ";
    title += DocumentLabel();
    m_Window.SetTitle(title);
}

std::string Editor::DocumentLabel() const {
    std::string label = m_ScenePath.empty() ? std::string("untitled") : m_ScenePath.filename().string();
    if (m_History.Dirty()) {
        label.push_back('*');
    }
    return label;
}

glm::vec4 Editor::ClearColorVec() const {
    return glm::vec4(m_ClearColor[0], m_ClearColor[1], m_ClearColor[2], m_ClearColor[3]);
}

void Editor::ApplyClearColor(const glm::vec4& color) {
    m_ClearColor[0] = color.x;
    m_ClearColor[1] = color.y;
    m_ClearColor[2] = color.z;
    m_ClearColor[3] = color.w;
}

DocumentPointers Editor::DocumentBinding() {
    DocumentPointers pointers;
    pointers.scene = &m_Scene;
    pointers.clearColor = m_ClearColor;
    pointers.selected = &m_Selected;
    pointers.selection = &m_Selection;
    return pointers;
}

void Editor::StoreCheckpoint() {
    m_Checkpoint.scene = m_Scene;
    m_Checkpoint.clearColor = ClearColorVec();
    m_Checkpoint.selected = m_Selected;
    m_Checkpoint.selection = m_Selection;
}

void Editor::CommitIfChanged(const Checkpoint& before) {
    const glm::vec4 color = ClearColorVec();
    if (before.scene == m_Scene && before.clearColor == color) {
        return;
    }
    m_History.Push(std::make_unique<SnapshotCommand>(
        DocumentBinding(),
        before.scene,
        before.clearColor,
        before.selected,
        before.selection,
        m_Scene,
        color,
        m_Selected,
        m_Selection));
}

void Editor::RecordHistory() {
    if (!m_Playing) {
        ReconcileSelection();
    }
    if (m_Playing) {
        return;
    }
    const bool gesture = ImGui::IsAnyItemActive() || m_ActiveHandle != GizmoHandle::None || m_PaintButton >= 0 ||
        m_UiEditor.IsDragging() || m_UsingGizmo3D;
    if (gesture) {
        if (!m_Capturing) {
            m_Capture = m_Checkpoint;
            m_Capturing = true;
        }
        return;
    }
    if (m_Capturing) {
        CommitIfChanged(m_Capture);
        m_Capturing = false;
    } else {
        CommitIfChanged(m_Checkpoint);
    }
    StoreCheckpoint();
}

void Editor::CloseGesture() {
    if (m_Playing) {
        return;
    }
    if (m_Capturing) {
        CommitIfChanged(m_Capture);
        m_Capturing = false;
    } else {
        CommitIfChanged(m_Checkpoint);
    }
    StoreCheckpoint();
}

void Editor::AfterHistory() {
    PruneSelection();
    ReconcileSelection();
    m_Renaming = hyko::kNullEntity;
    m_NameEditId = hyko::kNullEntity;
    m_ActiveHandle = GizmoHandle::None;
    m_PaintButton = -1;
    m_StampPlaced = false;
    m_Capturing = false;
    StoreCheckpoint();
}

void Editor::Undo() {
    if (m_Playing || !m_History.CanUndo()) {
        return;
    }
    m_History.Undo();
    AfterHistory();
}

void Editor::Redo() {
    if (m_Playing || !m_History.CanRedo()) {
        return;
    }
    m_History.Redo();
    AfterHistory();
}

void Editor::HandleShortcuts() {
    if (m_FileDialog != FileDialog::None || m_Pending != PendingAction::None || m_SpriteEditor.BlocksShortcuts() ||
        m_ProjectPrompt != ProjectPrompt::None || m_FolderRequest != FolderRequest::None ||
        ImGui::IsPopupOpen("Create Project", ImGuiPopupFlags_AnyPopupId) ||
        ImGui::IsPopupOpen("Export Game", ImGuiPopupFlags_AnyPopupId)) {
        return;
    }
    const ImGuiInputFlags flags = ImGuiInputFlags_RouteGlobal | ImGuiInputFlags_RouteOverFocused;
    const bool typing = ImGui::GetIO().WantTextInput;
    const bool sprite = m_SpriteEditor.IsFocused();
    if (m_Project && !sprite && !typing && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_N, flags)) {
        Request(PendingAction::NewScene);
    }
    if (m_Project && !sprite && !typing && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_O, flags)) {
        Request(PendingAction::Open);
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S, flags)) {
        if (sprite) {
            m_SpriteEditor.Save();
        } else if (m_InputEditor.IsFocused()) {
            m_InputEditor.Save();
        } else {
            Save();
        }
    }
    if (!typing && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Z, flags)) {
        if (sprite) {
            m_SpriteEditor.Undo();
        } else if (!m_Playing) {
            Undo();
        }
    }
    if (!typing && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Y, flags)) {
        if (sprite) {
            m_SpriteEditor.Redo();
        } else if (!m_Playing) {
            Redo();
        }
    }
    if (!typing && !sprite && !m_InputEditor.IsFocused() && !m_Playing) {
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C, flags)) {
            if (m_Selected != hyko::kNullEntity) {
                CopySelection();
            }
        }
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_V, flags)) {
            if (HasEntityClipboard()) {
                PasteEntity();
            }
        }
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_D, flags)) {
            if (m_Selected != hyko::kNullEntity) {
                DuplicateSelection();
            }
        }
    }
}

bool Editor::LoadUiFont(const std::filesystem::path& path) {
    const hyko::FontHandle loaded = m_Resources.LoadFont(path);
    if (loaded.IsNull()) {
        hyko::Error("Could not load font '{}'", path.generic_string());
        return false;
    }
    m_Font = loaded;
    m_FontPath = path;
    hyko::Info("Loaded UI font '{}'", path.filename().string());
    return true;
}

const hyko::Font* Editor::DefaultFont() const {
    return m_Resources.Get(m_Font);
}

void Editor::BrowseUiFont() {
    std::filesystem::path startDir = m_FontPath.parent_path();
    std::error_code error;
    if (startDir.empty() || !std::filesystem::exists(startDir, error)) {
        startDir = ProjectAssets();
    }
    const std::optional<std::filesystem::path> picked = hyko::OpenNativeFile(
        {{"Font files (*.ttf;*.otf)", "*.ttf;*.otf"}},
        startDir);
    if (picked) {
        LoadUiFont(*picked);
    }
}

hyko::Camera Editor::GameCamera(int width, int height) const {
    const std::vector<hyko::CameraPass> passes = m_Scene.CameraPasses(width, height);
    for (const hyko::CameraPass& pass : passes) {
        if (pass.drawUi) {
            return pass.camera;
        }
    }
    return passes.empty() ? hyko::Camera{} : passes.front().camera;
}

hyko::ViewportPointer Editor::PlayPointer() {
    hyko::ViewportPointer pointer;
    const bool captured = m_Window.CursorLocked();
    pointer.captured = captured;
    const ImGuiIO& io = ImGui::GetIO();
    const float viewW = m_ViewportMax.x - m_ViewportMin.x;
    const float viewH = m_ViewportMax.y - m_ViewportMin.y;
    if (!MouseInViewport() || viewW <= 0.0f || viewH <= 0.0f) {
        m_Window.GetInput().ConsumeText();
        if (captured) {
            pointer.mouseDelta = glm::vec2(io.MouseDelta.x, io.MouseDelta.y);
        }
        return pointer;
    }

    int width = m_ViewportWidth;
    int height = m_ViewportHeight;
    if (width <= 0 || height <= 0) {
        width = m_Framebuffer.Width();
        height = m_Framebuffer.Height();
    }
    if (m_Scene.PostProcess().pixelScale > 1 && m_Post.SceneWidth() > 0 && m_Post.SceneHeight() > 0) {
        width = m_Post.SceneWidth();
        height = m_Post.SceneHeight();
    }
    const std::vector<hyko::CameraPass> passes = m_Scene.CameraPasses(width, height);
    const hyko::CameraPass* view = nullptr;
    for (const hyko::CameraPass& pass : passes) {
        if (pass.drawUi) {
            view = &pass;
            break;
        }
    }
    if (view == nullptr && !passes.empty()) {
        view = &passes.front();
    }
    const ImVec2 mouse = ImGui::GetMousePos();
    glm::vec2 framebufferMouse(
        (mouse.x - m_ViewportMin.x) / viewW * static_cast<float>(width),
        (mouse.y - m_ViewportMin.y) / viewH * static_cast<float>(height));
    if (m_Scene.PostProcess().pixelScale > 1) {
        glm::vec2 sceneLocal(0.0f);
        glm::vec2 scenePixels(0.0f);
        if (!PixelSceneCursor(sceneLocal, scenePixels)) {
            pointer.left = m_Window.GetInput().IsMouseButtonPressed(hyko::MouseButton::Left);
            pointer.right = m_Window.GetInput().IsMouseButtonPressed(hyko::MouseButton::Right);
            pointer.middle = m_Window.GetInput().IsMouseButtonPressed(hyko::MouseButton::Middle);
            pointer.scrollY = m_PlayScrollY;
            if (captured) {
                pointer.mouseDelta = glm::vec2(io.MouseDelta.x, io.MouseDelta.y);
            }
            m_Window.GetInput().ConsumeText();
            return pointer;
        }
        framebufferMouse = sceneLocal;
    }
    if (view != nullptr) {
        pointer.over = view->Contains(height, framebufferMouse);
        pointer.pixels = framebufferMouse;
        if (pointer.over) {
            view->ScreenToWorld(height, framebufferMouse, pointer.world);
        }
    }
    const hyko::Input& input = m_Window.GetInput();
    pointer.left = input.IsMouseButtonPressed(hyko::MouseButton::Left);
    pointer.right = input.IsMouseButtonPressed(hyko::MouseButton::Right);
    pointer.middle = input.IsMouseButtonPressed(hyko::MouseButton::Middle);
    pointer.scrollY = m_PlayScrollY;
    if (pointer.over || captured) {
        float scaleX = static_cast<float>(width) / viewW;
        float scaleY = static_cast<float>(height) / viewH;
        if (m_Scene.PostProcess().pixelScale > 1) {
            glm::vec2 origin(0.0f);
            glm::vec2 present(0.0f);
            PresentWidgetRect(origin, present);
            if (present.x > 0.0f && present.y > 0.0f) {
                scaleX = static_cast<float>(m_Post.SceneWidth()) / present.x;
                scaleY = static_cast<float>(m_Post.SceneHeight()) / present.y;
            }
        }
        pointer.mouseDelta = glm::vec2(io.MouseDelta.x * scaleX, io.MouseDelta.y * scaleY);
    }
    hyko::Input& inputKeys = m_Window.GetInput();
    const bool typing = ImGui::GetIO().WantTextInput;
    pointer.typed = inputKeys.ConsumeText();
    if (typing || !pointer.over) {
        pointer.typed.clear();
    }
    if (pointer.over && !typing) {
        pointer.keyBackspace = inputKeys.IsKeyPressed(hyko::Key::Backspace);
        pointer.keyLeft = inputKeys.IsKeyPressed(hyko::Key::Left);
        pointer.keyRight = inputKeys.IsKeyPressed(hyko::Key::Right);
    }
    return pointer;
}

void Editor::BeginPlay() {
    if (m_Playing) {
        return;
    }
    if (!m_Smoke && m_Project) {
        const std::filesystem::path scripts = m_Project->Root() / "scripts";
        const ScriptBuild::SourceSnapshot snapshot = ScriptBuild::SnapshotSources(scripts);
        const std::filesystem::path library = ScriptBuild::FindLibrary(scripts);
        const bool toolchain = ScriptBuild::StaleToolchain(scripts);
        bool stale = false;
        bool forceConfigure = false;
        if (!snapshot.Empty()) {
            if (library.empty() || toolchain) {
                stale = true;
                forceConfigure = true;
            } else if (m_ScriptSnapshotValid && snapshot != m_ScriptSnapshot) {
                stale = true;
                forceConfigure = !snapshot.SameFileList(m_ScriptSnapshot) || snapshot.CMakeListsChanged(m_ScriptSnapshot);
            } else if (snapshot.newest) {
                std::error_code error;
                const auto built = std::filesystem::last_write_time(library, error);
                stale = error || *snapshot.newest > built;
            }
        }
        if (stale || m_ScriptBuild.Running()) {
            m_PlayAfterScripts = true;
            if (!m_ScriptBuild.Running()) {
                if (!snapshot.Empty()) {
                    m_ScriptSnapshot = snapshot;
                    m_ScriptSnapshotValid = true;
                }
                hyko::Info("Compiling scripts");
                BuildScripts(forceConfigure);
            } else if (stale) {
                m_ScriptRebuildQueued = true;
            }
            return;
        }
    }
    StartPlay();
}

void Editor::StartPlay() {
    if (m_Playing) {
        return;
    }
    EndFlyCamera();
    m_Audio.StopAll();
    const std::filesystem::path audioSettings = AudioSettingsPath();
    if (!audioSettings.empty()) {
        std::error_code error;
        if (std::filesystem::is_regular_file(audioSettings, error) && !error) {
            m_Audio.LoadBuses(audioSettings);
        }
    }
    CloseGesture();
    EnsurePrimaryCamera();
    m_SavedClearColor = ClearColorVec();
    m_SavedCameraPosition = m_View2DPosition;
    m_SavedCameraSize = m_View2DSize;
    m_WarnedMissingCamera = false;
    m_PlayScrollY = 0.0f;
    m_Panning = false;
    m_PlaySnapshot = m_Scene;
    m_Window.GetPosition(m_PlayWindowX, m_PlayWindowY);
    m_PlayWindowW = m_Window.Width();
    m_PlayWindowH = m_Window.Height();
    m_PlayDisplayMode = m_Window.Mode();
    m_PlaySelected = m_Selected;
    m_PlaySelection = m_Selection;
    ClearSelection();
    CancelMarquee();
    m_Gizmo3DDrag = false;
    m_Playing = true;
    m_Paused = false;
    m_StepFrame = false;
    m_Scene.BeginPlay();
    m_Physics = std::make_unique<hyko::PhysicsWorld>();
    m_Physics3D = std::make_unique<hyko::PhysicsWorld3D>();
    m_Physics3D->SetAssetResolver([this](std::string_view id) { return ResolveAsset(id); });
    BindScriptHost();
    m_Scripts.Start();
    m_ActiveHandle = GizmoHandle::None;
    m_PaintButton = -1;
    m_Renaming = hyko::kNullEntity;
}

void Editor::StopPlay() {
    if (!m_Playing) {
        return;
    }
    m_Audio.StopAll();
    ApplyEditorMix();
    m_Scripts.Stop();
    m_Physics.reset();
    m_Physics3D.reset();
    BindScriptHost();
    m_Scene = m_PlaySnapshot;
    m_Scene.SetPoseInterpolation(-1.0f, -1.0f);
    ApplyClearColor(m_SavedClearColor);
    m_View2DPosition = m_SavedCameraPosition;
    m_View2DSize = m_SavedCameraSize;
    SyncEditorCamera(m_Framebuffer.Width(), m_Framebuffer.Height());
    m_WarnedMissingCamera = false;
    m_PlayScrollY = 0.0f;
    m_Panning = false;
    m_Selected = m_PlaySelected;
    m_Selection = m_PlaySelection;
    CancelMarquee();
    m_Gizmo3DDrag = false;
    PruneSelection();
    ReconcileSelection();
    m_Renaming = hyko::kNullEntity;
    m_NameEditId = hyko::kNullEntity;
    m_Playing = false;
    m_Paused = false;
    m_StepFrame = false;
    m_Capturing = false;
    m_ActiveHandle = GizmoHandle::None;
    m_PaintButton = -1;
    StoreCheckpoint();
    m_Window.SetCursorLocked(false);
    m_Window.SetCursorVisible(true);
    if (m_PlayWindowW > 0 && m_PlayWindowH > 0) {
        m_Window.SetWindowedFrame(m_PlayWindowX, m_PlayWindowY, m_PlayWindowW, m_PlayWindowH);
    }
    if (m_Window.Mode() != m_PlayDisplayMode) {
        m_Window.SetDisplayMode(m_PlayDisplayMode);
    } else if (m_PlayDisplayMode == hyko::DisplayMode::Fullscreen && m_PlayWindowW > 0 && m_PlayWindowH > 0) {
        m_Window.SetResolution(m_PlayWindowW, m_PlayWindowH);
    }
}
