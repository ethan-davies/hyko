#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>

namespace {

int g_Failures = 0;

void Expect(bool condition, const char* expression) {
    if (condition) {
        return;
    }
    std::cerr << "FAIL " << expression << '\n';
    ++g_Failures;
}

#define CHECK(condition) Expect(static_cast<bool>(condition), #condition)

bool Near(float a, float b, float epsilon = 1.0e-3f) {
    return std::abs(a - b) <= epsilon;
}

bool WriteText(const std::filesystem::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return false;
    }
    out << text;
    return static_cast<bool>(out);
}

void TestRoundTrip() {
    hyko::Scene scene;
    hyko::PostProcessSettings settings;
    settings.bloom = true;
    settings.bloomThreshold = 0.8f;
    settings.bloomKnee = 0.25f;
    settings.bloomIntensity = 1.4f;
    settings.bloomRadius = 2.0f;
    settings.aces = true;
    settings.exposure = 1.2f;
    settings.contrast = 1.1f;
    settings.saturation = 0.8f;
    settings.lutPath = "grade.png";
    settings.vignetteIntensity = 0.35f;
    settings.vignetteSmoothness = 0.5f;
    settings.fxaa = true;
    settings.pixelScale = 3;
    settings.transitionColor = glm::vec3(0.1f, 0.2f, 0.3f);
    settings.wipeDirection = glm::vec2(0.0f, 1.0f);
    settings.wipeSoftness = 0.2f;
    scene.SetPostProcess(settings);

    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko-post-roundtrip.hyko";
    glm::vec4 color(0.2f, 0.2f, 0.2f, 1.0f);
    CHECK(hyko::SaveScene(scene, path, {}, color));

    hyko::Scene loaded;
    hyko::SceneAssetLookup lookup;
    lookup.textureFromId = [](std::string_view id) {
        hyko::TextureHandle handle;
        if (id == "grade.png") {
            handle.index = 4;
            handle.generation = 2;
        }
        return handle;
    };
    CHECK(hyko::LoadScene(loaded, path, lookup, color));
    const hyko::PostProcessSettings& saved = loaded.PostProcess();
    CHECK(saved.bloom);
    CHECK(Near(saved.bloomThreshold, 0.8f));
    CHECK(Near(saved.bloomKnee, 0.25f));
    CHECK(Near(saved.bloomIntensity, 1.4f));
    CHECK(Near(saved.bloomRadius, 2.0f));
    CHECK(saved.aces);
    CHECK(Near(saved.exposure, 1.2f));
    CHECK(Near(saved.contrast, 1.1f));
    CHECK(Near(saved.saturation, 0.8f));
    CHECK(saved.lutPath == "grade.png");
    CHECK(saved.lut.index == 4 && saved.lut.generation == 2);
    CHECK(Near(saved.vignetteIntensity, 0.35f));
    CHECK(Near(saved.vignetteSmoothness, 0.5f));
    CHECK(saved.fxaa);
    CHECK(saved.pixelScale == 3);
    CHECK(Near(saved.transitionColor.z, 0.3f));
    CHECK(Near(saved.wipeDirection.y, 1.0f));
    CHECK(Near(saved.wipeSoftness, 0.2f));
    CHECK(loaded.ScreenTransition().kind == hyko::ScreenTransitionKind::None);
    std::filesystem::remove(path);
}

void TestDefaultsAndClamp() {
    const std::filesystem::path legacy = std::filesystem::temp_directory_path() / "hyko-post-legacy.hyko";
    CHECK(WriteText(
        legacy,
        R"({
  "version": 3,
  "nextId": 1,
  "clearColor": [0.1, 0.1, 0.1, 1.0],
  "entities": []
})"));
    hyko::Scene scene;
    hyko::PostProcessSettings enabled;
    enabled.bloom = true;
    enabled.aces = true;
    scene.SetPostProcess(enabled);
    scene.FadeOut(1.0f, glm::vec3(1.0f, 0.0f, 0.0f));
    glm::vec4 color(0.0f);
    CHECK(hyko::LoadScene(scene, legacy, {}, color));
    CHECK(!scene.PostProcess().bloom);
    CHECK(!scene.PostProcess().aces);
    CHECK(scene.PostProcess().pixelScale == 1);
    CHECK(scene.ScreenTransition().kind == hyko::ScreenTransitionKind::None);
    CHECK(!scene.ScreenTransition().playing);
    std::filesystem::remove(legacy);

    const std::filesystem::path clamped = std::filesystem::temp_directory_path() / "hyko-post-clamp.hyko";
    CHECK(WriteText(
        clamped,
        R"({
  "version": 3,
  "nextId": 1,
  "entities": [],
  "postProcess": {"pixelScale": 99, "bloomKnee": 4.0, "vignetteIntensity": -2.0}
})"));
    hyko::Scene scaled;
    CHECK(hyko::LoadScene(scaled, clamped, {}, color));
    CHECK(scaled.PostProcess().pixelScale == 8);
    CHECK(Near(scaled.PostProcess().bloomKnee, 1.0f));
    CHECK(Near(scaled.PostProcess().vignetteIntensity, 0.0f));
    std::filesystem::remove(clamped);
}

void TestTransitionPlayback() {
    hyko::Scene scene;
    hyko::Scene other;
    CHECK(scene == other);
    scene.FadeOut(1.0f, glm::vec3(0.0f));
    CHECK(scene == other);
    CHECK(scene.ScreenTransition().playing);
    CHECK(Near(scene.ScreenTransition().progress, 0.0f));
    scene.AdvanceScreenTransition(0.25f);
    CHECK(Near(scene.ScreenTransition().progress, 0.25f));
    CHECK(scene == other);
    scene.AdvanceScreenTransition(1.0f);
    CHECK(Near(scene.ScreenTransition().progress, 1.0f));
    CHECK(!scene.ScreenTransition().playing);

    scene.FadeIn(1.0f, glm::vec3(0.0f, 0.0f, 0.0f));
    CHECK(Near(scene.ScreenTransition().progress, 1.0f));
    scene.AdvanceScreenTransition(0.25f);
    CHECK(Near(scene.ScreenTransition().progress, 0.75f));

    scene.WipeOut(0.0f, glm::vec2(0.0f, 1.0f), glm::vec3(0.2f, 0.0f, 0.0f));
    CHECK(!scene.ScreenTransition().playing);
    CHECK(scene.ScreenTransition().kind == hyko::ScreenTransitionKind::Wipe);
    CHECK(Near(scene.ScreenTransition().progress, 1.0f));
}

void TestSceneSwitchKeepsPlayback() {
    hyko::Scene current;
    hyko::PostProcessSettings bloom;
    bloom.bloom = true;
    current.SetPostProcess(bloom);
    current.FadeOut(2.0f, glm::vec3(1.0f, 0.0f, 0.0f));
    current.AdvanceScreenTransition(0.5f);

    hyko::Scene incoming;
    hyko::PostProcessSettings graded;
    graded.aces = true;
    graded.exposure = 1.5f;
    incoming.SetPostProcess(graded);
    current.ReplaceKeepingPersistent(std::move(incoming));

    CHECK(!current.PostProcess().bloom);
    CHECK(current.PostProcess().aces);
    CHECK(Near(current.PostProcess().exposure, 1.5f));
    CHECK(current.ScreenTransition().playing);
    CHECK(current.ScreenTransition().kind == hyko::ScreenTransitionKind::Fade);
    CHECK(Near(current.ScreenTransition().progress, 0.25f));
}

}  // namespace

int main() {
    TestRoundTrip();
    TestDefaultsAndClamp();
    TestTransitionPlayback();
    TestSceneSwitchKeepsPlayback();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " post-process checks failed\n";
        return 1;
    }
    std::cout << "post-process ok\n";
    return 0;
}
