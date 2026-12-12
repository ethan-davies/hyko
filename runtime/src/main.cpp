#include "hyko/Application.h"

#include <glad/gl.h>
#include "hyko/AssetDatabase.h"
#include "hyko/AssetPack.h"
#include "hyko/AssetPath.h"
#include "hyko/AudioEngine.h"
#include "hyko/CVar.h"
#include "hyko/Font.h"
#include "hyko/Localization.h"
#include "hyko/Log.h"
#include "hyko/Camera.h"
#include "hyko/Navigation3D.h"
#include "hyko/DebugRenderer.h"
#include "hyko/Lighting2D.h"
#include "hyko/PostProcessStack.h"
#include "hyko/PhysicsWorld.h"
#include "hyko/PhysicsWorld3D.h"
#include "hyko/Prefab.h"
#include "hyko/Renderer2D.h"
#include "hyko/Renderer3D.h"
#include "hyko/ResourceManager.h"
#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"
#include "hyko/ScriptRuntime.h"
#include "hyko/UserData.h"
#include "hyko/Window.h"

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using json = nlohmann::json;

struct RuntimeConfig {
    std::filesystem::path projectRoot;
    std::string name = "Hyko Game";
    std::string windowTitle;
    std::filesystem::path startScene;
    std::string assetPack = "game.pak";
    int width = 1280;
    int height = 720;
    hyko::DisplayMode displayMode = hyko::DisplayMode::Windowed;
    std::string icon;
    bool smoke = false;
#if !defined(NDEBUG)
    bool devConsole = true;
#else
    bool devConsole = false;
#endif
};

std::filesystem::path ResolveRelative(const std::filesystem::path& root, const std::string& stored) {
    if (stored.empty()) {
        return {};
    }
    const std::filesystem::path p(stored);
    if (p.is_absolute()) {
        return p;
    }
    return root / p;
}

bool LoadManifest(const std::filesystem::path& root, RuntimeConfig& config) {
    const std::filesystem::path candidates[] = {
        root / "game.json",
        root / "hyko.project",
    };
    for (const std::filesystem::path& manifest : candidates) {
        std::error_code error;
        if (!std::filesystem::is_regular_file(manifest, error) || error) {
            continue;
        }
        std::ifstream in(manifest);
        if (!in) {
            continue;
        }
        json doc;
        try {
            doc = json::parse(in);
        } catch (const json::exception& ex) {
            hyko::Error("Could not parse {}: {}", manifest.generic_string(), ex.what());
            return false;
        }
        if (!doc.is_object()) {
            continue;
        }
        if (doc.contains("name") && doc["name"].is_string()) {
            const std::string name = doc["name"].get<std::string>();
            if (!name.empty()) {
                config.name = name;
            }
        }
        if (doc.contains("startScene") && doc["startScene"].is_string()) {
            config.startScene = ResolveRelative(root, doc["startScene"].get<std::string>());
        } else if (doc.contains("lastScene") && doc["lastScene"].is_string()) {
            config.startScene = ResolveRelative(root, doc["lastScene"].get<std::string>());
        }
        if (doc.contains("assets") && doc["assets"].is_string()) {
            const std::string pack = doc["assets"].get<std::string>();
            if (!pack.empty()) {
                config.assetPack = pack;
            }
        }
        if (doc.contains("window") && doc["window"].is_object()) {
            const json& win = doc["window"];
            if (win.contains("title") && win["title"].is_string()) {
                const std::string title = win["title"].get<std::string>();
                if (!title.empty()) {
                    config.windowTitle = title;
                }
            }
            if (win.contains("width") && win["width"].is_number_integer()) {
                const int w = win["width"].get<int>();
                if (w > 0) {
                    config.width = w;
                }
            }
            if (win.contains("height") && win["height"].is_number_integer()) {
                const int h = win["height"].get<int>();
                if (h > 0) {
                    config.height = h;
                }
            }
            if (win.contains("mode") && win["mode"].is_string()) {
                const std::string mode = win["mode"].get<std::string>();
                if (mode == "fullscreen") {
                    config.displayMode = hyko::DisplayMode::Fullscreen;
                } else if (mode == "borderless") {
                    config.displayMode = hyko::DisplayMode::Borderless;
                } else {
                    config.displayMode = hyko::DisplayMode::Windowed;
                }
            }
            if (win.contains("icon") && win["icon"].is_string()) {
                config.icon = win["icon"].get<std::string>();
            }
        }
        return true;
    }
    return false;
}

std::filesystem::path SaveFile(const RuntimeConfig& config, const std::string& fileName) {
    const std::filesystem::path base = hyko::UserDataDirectory(config.name);
    if (!base.empty()) {
        return base / "saves" / fileName;
    }
    return config.projectRoot / "saves" / fileName;
}

std::filesystem::path AudioSettingsFile(const RuntimeConfig& config) {
    return SaveFile(config, "audio-settings.json");
}

std::filesystem::path FindGameLibrary(const std::filesystem::path& root) {
    const char* names[] = {"game.dll", "libgame.dll", "game.so", "libgame.so", "game.dylib", "libgame.dylib"};
    std::error_code error;
    for (const char* name : names) {
        const std::filesystem::path direct = root / name;
        if (std::filesystem::is_regular_file(direct, error) && !error) {
            return direct;
        }
        error.clear();
    }
    return {};
}

class RuntimeApp : public hyko::Application {
public:
    explicit RuntimeApp(RuntimeConfig config)
        : hyko::Application(hyko::WindowProps{
              config.width,
              config.height,
              config.windowTitle.empty() ? config.name : config.windowTitle})
        , m_Config(std::move(config))
        , m_Shader(m_Resources.LoadShader(
              hyko::AssetPath("shaders/quad.vert"),
              hyko::AssetPath("shaders/quad.frag")))
        , m_Renderer(m_Resources, m_Shader)
        , m_MeshShader(m_Resources.LoadShader(
              hyko::AssetPath("shaders/mesh.vert"),
              hyko::AssetPath("shaders/mesh.frag")))
        , m_Renderer3D(m_Resources, m_MeshShader)
        , m_Lighting2D(m_Resources)
        , m_Post(m_Resources) {
        if (!m_Config.assetPack.empty()) {
            const std::filesystem::path pack = m_Config.projectRoot / m_Config.assetPack;
            std::error_code packError;
            if (std::filesystem::is_regular_file(pack, packError) && !packError) {
                hyko::MountAssetPack(pack);
            }
        }
        if (!m_AssetDb.LoadIndex(m_Config.projectRoot, m_Config.projectRoot / "asset_database.json")) {
            m_AssetDb.Scan(m_Config.projectRoot, false);
        }
        if (m_Config.displayMode != hyko::DisplayMode::Windowed) {
            GetWindow().SetDisplayMode(m_Config.displayMode);
        }
        if (!m_Config.icon.empty()) {
            const std::filesystem::path iconPath = ResolveRelative(m_Config.projectRoot, m_Config.icon);
            if (!GetWindow().SetIcon(iconPath)) {
                hyko::Warn("Could not load window icon {}", iconPath.generic_string());
            }
        }
        std::error_code error;
        const std::filesystem::path audioSettings = AudioSettingsFile(m_Config);
        if (std::filesystem::is_regular_file(audioSettings, error) && !error) {
            m_Audio.LoadBuses(audioSettings);
        }
        error.clear();
        const std::filesystem::path inputFile = m_Config.projectRoot / "input.json";
        if (std::filesystem::is_regular_file(inputFile, error) && !error) {
            Actions().Load(inputFile);
        }
        error.clear();
        const std::filesystem::path userRoot = hyko::UserDataDirectory(m_Config.name);
        const std::filesystem::path overrideFile =
            !userRoot.empty() ? userRoot / "input-overrides.json" : m_Config.projectRoot / "input-overrides.json";
        if (std::filesystem::is_regular_file(overrideFile, error) && !error) {
            Actions().LoadOverrides(overrideFile);
        }
        error.clear();
        const std::filesystem::path localeJson = m_Config.projectRoot / "assets" / "locale" / "strings.json";
        const std::filesystem::path localeCsv = m_Config.projectRoot / "assets" / "locale" / "strings.csv";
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
            !userRoot.empty() ? userRoot / "locale.json" : m_Config.projectRoot / "locale.json";
        m_Localization.LoadPreference(localePref);
        m_Scene.SetLocalization(&m_Localization);

        const std::filesystem::path fontPath = hyko::AssetPath("fonts/Roboto-Regular.ttf");
        if (std::filesystem::is_regular_file(fontPath, error) && !error) {
            m_Font = m_Resources.LoadFont(fontPath);
        }

        m_Physics = std::make_unique<hyko::PhysicsWorld>();
        m_Physics3D = std::make_unique<hyko::PhysicsWorld3D>();
        m_Physics3D->SetAssetResolver([this](std::string_view id) { return ResolveAsset(id); });
        BindScriptHost();

        const std::filesystem::path library = FindGameLibrary(m_Config.projectRoot);
        if (!library.empty()) {
            if (!m_Scripts.Load(library)) {
                hyko::Warn("Failed to load game library {}", library.generic_string());
            }
        }

        glm::vec4 clearColor{41.0f / 255.0f, 41.0f / 255.0f, 41.0f / 255.0f, 1.0f};
        if (!m_Config.startScene.empty() && hyko::FileExists(m_Config.startScene)) {
            if (!hyko::LoadScene(m_Scene, m_Config.startScene, AssetLookup(), clearColor)) {
                hyko::Error("Failed to load start scene {}", m_Config.startScene.generic_string());
                m_Scene.Reset({}, 1);
            } else {
                hyko::LoadNavMeshForScene(m_Scene, m_Config.startScene, m_Scripts.Navigation());
            }
        } else {
            hyko::Warn("No start scene found in {}", m_Config.projectRoot.generic_string());
            m_Scene.Reset({}, 1);
        }
        SetClearColor(clearColor.r, clearColor.g, clearColor.b, clearColor.a);
        m_ClearColor = clearColor;

        if (m_Scene.PrimaryCamera() == nullptr) {
            hyko::Warn("Scene has no primary camera; falling back to default camera at origin");
        }

        RegisterRuntimeCVars();
        if (m_Config.devConsole) {
            hyko::AddLogSink([this](const hyko::LogMessage& msg) {
                m_DevLog.push_back(msg.text);
                if (m_DevLog.size() > 12) {
                    m_DevLog.erase(m_DevLog.begin());
                }
            });
        }

        m_Scripts.Start();
    }

    ~RuntimeApp() override {
        m_Scripts.Stop();
        m_Scripts.Unload();
    }

protected:
    void OnUpdate(float dt) override {
        if (m_Config.devConsole) {
            UpdateDevConsole();
        }
        m_Scene.SetPoseInterpolation(-1.0f, -1.0f);
        m_Scene.AdvanceScreenTransition(dt);
        m_Audio.Update();
        const int fbW = GetWindow().FramebufferWidth();
        const int fbH = GetWindow().FramebufferHeight();
        if (fbW > 0 && fbH > 0) {
            m_Post.Resize(fbW, fbH, m_Scene.PostProcess());
        }
        const int cameraWidth = std::max(m_Post.SceneWidth(), 1);
        const int cameraHeight = std::max(m_Post.SceneHeight(), 1);
        const std::vector<hyko::CameraPass> passes = m_Scene.CameraPasses(cameraWidth, cameraHeight);
        const hyko::CameraPass* gamePass = nullptr;
        for (const hyko::CameraPass& pass : passes) {
            if (pass.drawUi) {
                gamePass = &pass;
                break;
            }
        }
        if (gamePass == nullptr && !passes.empty()) {
            gamePass = &passes.front();
        }
        const hyko::Camera gameView = gamePass != nullptr ? gamePass->camera : hyko::Camera{};
        const hyko::ViewportPointer pointer = CurrentPointer(gamePass, cameraWidth, cameraHeight);

        const float scaledDt = m_Scripts.ScaleDelta(dt);
        m_Scripts.Tick(scaledDt);
        if (m_Scripts.IsPlaying()) {
            glm::vec4 clearColor = m_ClearColor;
            const bool switched = m_Scripts.ApplySceneSwitches(4, clearColor) > 0;
            const bool asyncSwapped = m_Scripts.PumpAsyncSceneLoad(clearColor);
            if (switched || asyncSwapped) {
                m_ClearColor = clearColor;
                SetClearColor(clearColor.r, clearColor.g, clearColor.b, clearColor.a);
            }
        }
        m_Scripts.StepFixed(scaledDt, &Events());
        const float alpha2D = m_Physics ? m_Physics->InterpolationAlpha() : 0.0f;
        const float alpha3D = m_Physics3D ? m_Physics3D->InterpolationAlpha() : 0.0f;
        m_Scene.SetPoseInterpolation(alpha2D, alpha3D);
        m_Scene.Update(scaledDt, m_Resources, pointer, &Actions(), &gameView, &Events(), m_Physics3D.get());
        m_Scripts.DispatchAnimationEvents();
        m_Scene.UpdateAudio(m_Audio, m_Resources, gameView);
    }

    void OnRender(float) override {
        const int fbW = GetWindow().FramebufferWidth();
        const int fbH = GetWindow().FramebufferHeight();
        if (fbW <= 0 || fbH <= 0) {
            return;
        }
        GLint destination = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &destination);
        m_Post.Resize(fbW, fbH, m_Scene.PostProcess());
        const int sceneW = m_Post.SceneWidth();
        const int sceneH = m_Post.SceneHeight();
        if (sceneW <= 0 || sceneH <= 0) {
            return;
        }

        m_Post.SceneTarget().Bind();
        glDisable(GL_SCISSOR_TEST);
        glViewport(0, 0, sceneW, sceneH);
        glClearColor(m_ClearColor.r, m_ClearColor.g, m_ClearColor.b, m_ClearColor.a);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

        const std::vector<hyko::CameraPass> passes = m_Scene.CameraPasses(sceneW, sceneH);
        glEnable(GL_SCISSOR_TEST);
        bool resetStats = true;
        const float shaderTime = static_cast<float>(hyko::Window::GetTime());
        const bool wireframe = m_Wireframe;
        m_Renderer3D.SetViewMode(wireframe ? hyko::ViewMode::Wireframe : hyko::ViewMode::Lit);
        for (const hyko::CameraPass& pass : passes) {
            glViewport(pass.x, pass.y, pass.width, pass.height);
            glScissor(pass.x, pass.y, pass.width, pass.height);
            glClear(GL_DEPTH_BUFFER_BIT);
            if (wireframe) {
                glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
            }
            m_Renderer3D.Begin(pass.camera, shaderTime);
            m_Scene.RenderMeshes(m_Renderer3D, m_Resources);
            m_Renderer3D.End();
            if (wireframe) {
                glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
            }
            m_Renderer.Begin(pass.camera, resetStats, shaderTime);
            resetStats = false;
            const hyko::Font* font = m_Resources.Get(m_Font);
            m_Scene.Render(m_Renderer, m_Resources, {}, font);
            m_Renderer.End();
            m_Lighting2D.RenderAndComposite(
                m_Scene,
                pass.camera,
                m_Renderer,
                m_Resources,
                pass.x,
                pass.y,
                pass.width,
                pass.height);
            m_DebugRenderer.Draw(m_Scripts.DebugOverlay(), pass.camera.ViewProjection());
            const hyko::Font* uiFont = m_Resources.Get(m_Font);
            if (pass.drawUi && uiFont != nullptr) {
                const hyko::Camera uiView = hyko::MakeUiCamera(pass.camera);
                m_Renderer.Begin(uiView, false, shaderTime);
                m_Scene.RenderUi(m_Renderer, *uiFont, uiView, &m_Resources);
                m_Renderer.End();
            }
        }
        glDisable(GL_SCISSOR_TEST);
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(destination));
        glViewport(0, 0, fbW, fbH);
        m_Post.Apply(m_Scene.PostProcess());
        m_Post.DrawTransition(m_Scene.ScreenTransition());
        if (m_Config.devConsole && m_DevConsoleOpen) {
            DrawDevConsole(fbW, fbH, shaderTime);
        }

        if (m_Config.smoke) {
            ++m_Frames;
            if (m_Frames >= 3) {
                Close();
            }
        }
    }

private:
    std::filesystem::path ResolveAsset(std::string_view id) const {
        if (id.empty()) {
            return {};
        }
        if (m_AssetDb.IsLoaded() && hyko::IsValidGuid(id)) {
            const std::filesystem::path resolved = m_AssetDb.Resolve(id);
            if (!resolved.empty()) {
                return resolved;
            }
        }
        const std::filesystem::path p(id);
        if (p.is_absolute()) {
            return p;
        }
        std::error_code error;
        const std::filesystem::path inAssets = m_Config.projectRoot / "assets" / p;
        if (std::filesystem::exists(inAssets, error) && !error) {
            return inAssets;
        }
        error.clear();
        const std::filesystem::path inRoot = m_Config.projectRoot / p;
        if (std::filesystem::exists(inRoot, error) && !error) {
            return inRoot;
        }
        return inAssets;
    }

    hyko::SceneAssetLookup AssetLookup() {
        hyko::SceneAssetLookup lookup;
        lookup.spriteFromId = [this](std::string_view id) {
            if (id.empty()) {
                return hyko::SpriteHandle{};
            }
            return m_Resources.LoadSprite(ResolveAsset(id));
        };
        lookup.meshFromId = [this](std::string_view id) {
            if (id.empty()) {
                return hyko::MeshHandle{};
            }
            return m_Resources.LoadMesh(ResolveAsset(id));
        };
        lookup.textureFromId = [this](std::string_view id) {
            if (id.empty()) {
                return hyko::TextureHandle{};
            }
            return m_Resources.LoadTexture(ResolveAsset(id));
        };
        lookup.pathFromId = [this](std::string_view id) { return ResolveAsset(id); };
        lookup.shaderFromPaths = [this](std::string_view vertex, std::string_view fragment) {
            if (vertex.empty() || fragment.empty()) {
                return hyko::ShaderHandle{};
            }
            return m_Resources.LoadShader(ResolveAsset(vertex), ResolveAsset(fragment));
        };
        lookup.soundFromId = [this](std::string_view id) {
            if (id.empty()) {
                return hyko::SoundHandle{};
            }
            return m_Resources.LoadSound(ResolveAsset(id));
        };
        lookup.fontFromId = [this](std::string_view id) {
            if (id.empty()) {
                return hyko::FontHandle{};
            }
            return m_Resources.LoadFont(ResolveAsset(id));
        };
        return lookup;
    }

    void BindScriptHost() {
        hyko::ScriptRuntime::Services services;
        services.scene = &m_Scene;
        services.actions = &Actions();
        services.input = &GetWindow().GetInput();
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
            return SaveFile(m_Config, std::string(slot) + ".save.json");
        };
        services.audioSettingsPath = [this]() { return AudioSettingsFile(m_Config); };
        services.inputOverridesPath = [this]() {
            const std::filesystem::path userRoot = hyko::UserDataDirectory(m_Config.name);
            if (!userRoot.empty()) {
                return userRoot / "input-overrides.json";
            }
            return m_Config.projectRoot / "input-overrides.json";
        };
        services.window = &GetWindow();
        m_Scripts.Bind(std::move(services));
    }

    hyko::ViewportPointer CurrentPointer(const hyko::CameraPass* pass, int framebufferWidth, int framebufferHeight) {
        hyko::ViewportPointer pointer;
        if (framebufferWidth <= 0 || framebufferHeight <= 0 || pass == nullptr) {
            return pointer;
        }
        hyko::Input& input = GetWindow().GetInput();
        const bool captured = GetWindow().CursorLocked();
        pointer.captured = captured;
        double mouseX = 0.0;
        double mouseY = 0.0;
        input.GetMousePosition(mouseX, mouseY);
        double scrollX = 0.0;
        double scrollY = 0.0;
        input.ConsumeScroll(scrollX, scrollY);
        (void)scrollX;

        const glm::vec2 mouse(static_cast<float>(mouseX), static_cast<float>(mouseY));
        const int windowHeight = GetWindow().FramebufferHeight();
        float sceneX = mouse.x;
        float sceneY = mouse.y;
        const bool inside = m_Post.SceneWidth() > 0 && m_Post.MapToScene(mouse.x, mouse.y, windowHeight, sceneX, sceneY);
        const glm::vec2 cursor(sceneX, sceneY);
        pointer.pixels = cursor;
        pointer.over = inside && pass->Contains(framebufferHeight, cursor);
        if (pointer.over) {
            pass->ScreenToWorld(framebufferHeight, cursor, pointer.world);
        }
        pointer.left = input.IsMouseButtonPressed(hyko::MouseButton::Left);
        pointer.right = input.IsMouseButtonPressed(hyko::MouseButton::Right);
        pointer.middle = input.IsMouseButtonPressed(hyko::MouseButton::Middle);
        pointer.typed = input.ConsumeText();
        if (!pointer.over) {
            pointer.typed.clear();
        } else {
            pointer.keyBackspace = input.IsKeyPressed(hyko::Key::Backspace);
            pointer.keyLeft = input.IsKeyPressed(hyko::Key::Left);
            pointer.keyRight = input.IsKeyPressed(hyko::Key::Right);
        }
        pointer.scrollY = static_cast<float>(scrollY);
        const bool tracking = pointer.over || captured;
        if (tracking && m_HasPointer) {
            glm::vec2 delta(static_cast<float>(mouseX) - m_LastPointer.x, static_cast<float>(mouseY) - m_LastPointer.y);
            int presentX = 0;
            int presentY = 0;
            int presentWidth = 0;
            int presentHeight = 0;
            m_Post.PresentRect(presentX, presentY, presentWidth, presentHeight);
            if (presentWidth > 0 && presentHeight > 0) {
                delta.x *= static_cast<float>(framebufferWidth) / static_cast<float>(presentWidth);
                delta.y *= static_cast<float>(framebufferHeight) / static_cast<float>(presentHeight);
            }
            pointer.mouseDelta = delta;
        }
        m_HasPointer = tracking;
        if (tracking) {
            m_LastPointer = glm::vec2(static_cast<float>(mouseX), static_cast<float>(mouseY));
        }
        return pointer;
    }

    void RegisterRuntimeCVars() {
        auto& cvars = hyko::CVarRegistry::Global();
        cvars.RegisterBool("r.wireframe", false, "Toggle wireframe rendering", [this](const hyko::CVarValue& val) {
            if (const auto* b = std::get_if<bool>(&val)) {
                m_Wireframe = *b;
            }
        });
        cvars.RegisterBool("phys.debug", false, "Toggle physics debug overlay", [this](const hyko::CVarValue& val) {
            if (const auto* b = std::get_if<bool>(&val)) {
                m_PhysDebug = *b;
            }
        });
        cvars.RegisterFloat("time.scale", 1.0f, "Global time scale", [this](const hyko::CVarValue& val) {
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
                const std::filesystem::path target = ResolveAsset(args[0]);
                glm::vec4 clearColor = m_ClearColor;
                if (hyko::LoadScene(m_Scene, target, AssetLookup(), clearColor)) {
                    m_ClearColor = clearColor;
                    SetClearColor(clearColor.r, clearColor.g, clearColor.b, clearColor.a);
                    return "Loaded scene: " + target.generic_string();
                }
                return "Failed to load scene: " + target.generic_string();
            });
        cvars.RegisterCommand(
            "help",
            "List commands and CVars",
            [](std::span<const std::string_view>) -> std::string {
                auto& reg = hyko::CVarRegistry::Global();
                std::string out = "Commands: ";
                for (const auto& [name, _] : reg.ListCommands()) {
                    out += name + " ";
                }
                out += "| CVars: ";
                for (const auto& v : reg.ListVars()) {
                    out += v.name + " ";
                }
                return out;
            });
    }

    void UpdateDevConsole() {
        hyko::Input& input = GetWindow().GetInput();
        const bool graveDown = input.IsKeyPressed(hyko::Key::GraveAccent);
        if (graveDown && !m_DevGraveWasDown) {
            m_DevConsoleOpen = !m_DevConsoleOpen;
            (void)input.ConsumeText();
        }
        m_DevGraveWasDown = graveDown;
        if (!m_DevConsoleOpen) {
            return;
        }
        const std::string typed = input.ConsumeText();
        for (char c : typed) {
            if (c != '`' && c != '~' && c >= 32 && c < 127) {
                m_DevInput.push_back(c);
            }
        }
        const bool backspaceDown = input.IsKeyPressed(hyko::Key::Backspace);
        if (backspaceDown && !m_DevBackspaceWasDown && !m_DevInput.empty()) {
            m_DevInput.pop_back();
        }
        m_DevBackspaceWasDown = backspaceDown;

        const bool tabDown = input.IsKeyPressed(hyko::Key::Tab);
        if (tabDown && !m_DevTabWasDown && !m_DevInput.empty()) {
            const auto matches = hyko::CVarRegistry::Global().Complete(m_DevInput);
            if (!matches.empty()) {
                m_DevInput = matches[0] + " ";
            }
        }
        m_DevTabWasDown = tabDown;

        const bool enterDown = input.IsKeyPressed(hyko::Key::Enter);
        if (enterDown && !m_DevEnterWasDown && !m_DevInput.empty()) {
            const std::string cmd = m_DevInput;
            m_DevInput.clear();
            hyko::Info("> {}", cmd);
            const auto res = hyko::CVarRegistry::Global().Execute(cmd);
            if (!res.output.empty()) {
                if (res.ok) {
                    hyko::Info("{}", res.output);
                } else {
                    hyko::Error("{}", res.output);
                }
            }
        }
        m_DevEnterWasDown = enterDown;
    }

    void DrawDevConsole(int fbW, int fbH, float shaderTime) {
        const hyko::Font* font = m_Resources.Get(m_Font);
        if (font == nullptr || fbW <= 0 || fbH <= 0) {
            return;
        }
        hyko::Camera overlayCam;
        overlayCam.SetOrthographicSize(static_cast<float>(fbH) * 0.5f);
        overlayCam.SetViewport(fbW, fbH);
        overlayCam.SetPosition(glm::vec2(static_cast<float>(fbW) * 0.5f, static_cast<float>(fbH) * 0.5f));

        const float panelH = std::min(static_cast<float>(fbH) * 0.45f, 260.0f);
        const float topY = static_cast<float>(fbH);
        const float bottomY = topY - panelH;
        m_Renderer.Begin(overlayCam, false, shaderTime);
        m_Renderer.DrawQuad(
            glm::vec2(static_cast<float>(fbW) * 0.5f, topY - panelH * 0.5f),
            0.0f,
            glm::vec2(static_cast<float>(fbW), panelH),
            glm::vec4(0.06f, 0.07f, 0.09f, 0.88f));
        m_Renderer.DrawQuad(
            glm::vec2(static_cast<float>(fbW) * 0.5f, bottomY + 14.0f),
            0.0f,
            glm::vec2(static_cast<float>(fbW) - 16.0f, 24.0f),
            glm::vec4(0.12f, 0.14f, 0.18f, 0.95f));

        float y = topY - 20.0f;
        for (const std::string& line : m_DevLog) {
            if (y < bottomY + 34.0f) {
                break;
            }
            font->Draw(m_Renderer, line, glm::vec2(12.0f, y), 14.0f, glm::vec4(0.85f, 0.90f, 0.95f, 1.0f));
            y -= 17.0f;
        }
        const std::string prompt = "> " + m_DevInput + "_";
        font->Draw(m_Renderer, prompt, glm::vec2(14.0f, bottomY + 8.0f), 15.0f, glm::vec4(0.45f, 0.90f, 0.60f, 1.0f));
        m_Renderer.End();
    }

    RuntimeConfig m_Config;
    hyko::ResourceManager m_Resources;
    hyko::AssetDatabase m_AssetDb;
    hyko::ShaderHandle m_Shader;
    hyko::Renderer2D m_Renderer;
    hyko::ShaderHandle m_MeshShader;
    hyko::Renderer3D m_Renderer3D;
    hyko::Lighting2D m_Lighting2D;
    hyko::DebugRenderer m_DebugRenderer;
    hyko::PostProcessStack m_Post;
    hyko::AudioEngine m_Audio;
    hyko::FontHandle m_Font;
    std::unique_ptr<hyko::PhysicsWorld> m_Physics;
    std::unique_ptr<hyko::PhysicsWorld3D> m_Physics3D;
    hyko::Scene m_Scene;
    hyko::Localization m_Localization;
    hyko::ScriptRuntime m_Scripts;
    glm::vec4 m_ClearColor{41.0f / 255.0f, 41.0f / 255.0f, 41.0f / 255.0f, 1.0f};
    int m_Frames = 0;
    bool m_HasPointer = false;
    glm::vec2 m_LastPointer{0.0f, 0.0f};
    bool m_Wireframe = false;
    bool m_PhysDebug = false;
    bool m_DevConsoleOpen = false;
    bool m_DevGraveWasDown = false;
    bool m_DevBackspaceWasDown = false;
    bool m_DevTabWasDown = false;
    bool m_DevEnterWasDown = false;
    std::string m_DevInput;
    std::vector<std::string> m_DevLog;
};

}  // namespace

int main(int argc, char** argv) {
    RuntimeConfig config;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--smoke") {
            config.smoke = true;
        } else if (arg == "--dev-console") {
            config.devConsole = true;
        } else if (arg == "--project" && i + 1 < argc) {
            config.projectRoot = std::filesystem::path(argv[++i]);
        }
    }

    if (config.projectRoot.empty()) {
        config.projectRoot = hyko::ExecutableDir();
    }
    if (config.projectRoot.empty()) {
        config.projectRoot = std::filesystem::current_path();
    }

    std::error_code error;
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(config.projectRoot, error);
    if (!error && !canonical.empty()) {
        config.projectRoot = canonical;
    }

    if (!LoadManifest(config.projectRoot, config)) {
        hyko::Warn("No game.json or hyko.project found in {}", config.projectRoot.generic_string());
    }

    try {
        RuntimeApp app(std::move(config));
        app.Run();
    } catch (const std::exception& ex) {
        hyko::Error("Fatal: {}", ex.what());
        return 1;
    }
    return 0;
}
