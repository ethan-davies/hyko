#include "hyko/AssetPath.h"
#include "hyko/Font.h"
#include "hyko/ResourceManager.h"
#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <filesystem>
#include <iostream>
#include <memory>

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

void CheckMeasure() {
    const std::unique_ptr<hyko::Font> font = hyko::Font::TryLoad(hyko::AssetPath("fonts/Roboto-Regular.ttf"));
    CHECK(font != nullptr);
    if (font == nullptr) {
        return;
    }

    CHECK(font->Measure("", 32.0f) == glm::vec2(0.0f));
    const glm::vec2 hello = font->Measure("Hello", 32.0f);
    const glm::vec2 hi = font->Measure("Hi", 32.0f);
    CHECK(hello.x > hi.x);
    CHECK(hello.y > 0.0f);

    const glm::vec2 left = font->Measure("Hyko", 18.0f, hyko::TextAlign::Left);
    const glm::vec2 center = font->Measure("Hyko", 18.0f, hyko::TextAlign::Center);
    CHECK(left == center);
    CHECK(left.x > 0.0f);

    const glm::vec2 cafe = font->Measure("caf\xC3\xA9", 32.0f);
    const glm::vec2 caf = font->Measure("caf", 32.0f);
    CHECK(cafe.x > caf.x);
    const glm::vec2 oneLine = font->Measure("A", 32.0f);
    const glm::vec2 twoLines = font->Measure("A\nB", 32.0f);
    CHECK(twoLines.y > oneLine.y);
    CHECK(font->Measure("\xE4\xB8\x80", 32.0f) == font->Measure("?", 32.0f));
    CHECK(font->Ascent(32.0f) > 0.0f);
}

void CheckFontCache() {
    hyko::ResourceManager resources;
    const std::filesystem::path path = hyko::AssetPath("fonts/Roboto-Regular.ttf");
    const hyko::FontHandle first = resources.LoadFont(path);
    const hyko::FontHandle second = resources.LoadFont(path);
    CHECK(!first.IsNull());
    CHECK(first == second);
    CHECK(resources.Get(first) != nullptr);
    CHECK(resources.Counts().fonts == 1);
    resources.Unload(first);
    CHECK(resources.Get(second) == nullptr);
    CHECK(resources.Counts().fonts == 0);
}

void CheckSceneRoundTrip() {
    hyko::ResourceManager resources;
    const std::filesystem::path fontFile = hyko::AssetPath("fonts/Roboto-Regular.ttf");
    const hyko::FontHandle font = resources.LoadFont(fontFile);
    CHECK(!font.IsNull());

    hyko::Scene scene;
    const hyko::EntityId label = scene.CreateEntity("Sign");
    CHECK(scene.AddComponent(label, hyko::ComponentType::Text));
    hyko::TextComponent& text = *scene.Find(label)->text;
    text.text = "caf\xC3\xA9";
    text.fontPath = "fonts/Roboto-Regular.ttf";
    text.font = font;
    text.size = 0.8f;
    text.color = glm::vec4(0.2f, 0.4f, 0.6f, 1.0f);
    text.align = hyko::TextAlign::Right;
    text.sortingLayer = "Signs";
    text.orderInLayer = 3;
    text.billboard = true;
    text.outline = 0.04f;
    text.outlineColor = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
    text.shadowOffset = glm::vec2(0.02f, -0.03f);
    text.shadowColor = glm::vec4(0.0f, 0.0f, 0.0f, 0.5f);
    text.blend = hyko::BlendMode::Additive;

    const hyko::EntityId widget = scene.CreateEntity("Caption");
    CHECK(scene.AddComponent(widget, hyko::ComponentType::Ui));
    scene.Find(widget)->ui->kind = hyko::UiWidget::Label;
    scene.Find(widget)->ui->text = "Hello";
    scene.Find(widget)->ui->fontPath = "fonts/Roboto-Regular.ttf";
    scene.Find(widget)->ui->font = font;
    scene.Find(widget)->ui->outline = 0.02f;
    scene.Find(widget)->ui->shadowOffset = glm::vec2(0.01f, -0.01f);
    scene.Find(widget)->ui->shadowColor = glm::vec4(0.0f, 0.0f, 0.0f, 0.8f);

    const hyko::EntityId hidden = scene.CreateEntity("Hidden");
    CHECK(scene.AddComponent(hidden, hyko::ComponentType::Text));
    scene.Find(hidden)->text->text = "Off";
    scene.Find(hidden)->active = false;

    bool sawSign = false;
    bool sawHidden = false;
    for (const hyko::Drawable& drawable : scene.Drawables()) {
        if (drawable.id == label && drawable.text) {
            sawSign = true;
        }
        if (drawable.id == hidden) {
            sawHidden = true;
        }
    }
    CHECK(sawSign);
    CHECK(!sawHidden);

    hyko::SceneAssetLookup lookup;
    lookup.fontFromId = [&](std::string_view id) { return resources.LoadFont(hyko::AssetPath(id)); };
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko_text_roundtrip.hyko";
    glm::vec4 clear(0.1f, 0.2f, 0.3f, 1.0f);
    CHECK(hyko::SaveScene(scene, path, lookup, clear));
    hyko::Scene loaded;
    glm::vec4 loadedClear(0.0f);
    CHECK(hyko::LoadScene(loaded, path, lookup, loadedClear));
    CHECK(loaded == scene);
    const hyko::TextComponent* loadedText = loaded.Find(label)->text ? &*loaded.Find(label)->text : nullptr;
    CHECK(loadedText != nullptr);
    if (loadedText != nullptr) {
        CHECK(loadedText->text == "caf\xC3\xA9");
        CHECK(loadedText->fontPath == "fonts/Roboto-Regular.ttf");
        CHECK(loadedText->font == font);
        CHECK(loadedText->billboard);
        CHECK(loadedText->sortingLayer == "Signs");
        CHECK(loadedText->outline == 0.04f);
    }
    CHECK(loaded.Find(widget)->ui->fontPath == "fonts/Roboto-Regular.ttf");
    CHECK(loaded.Find(widget)->ui->font == font);
    std::filesystem::remove(path);
}

}  // namespace

int main() {
    CheckMeasure();
    CheckFontCache();
    CheckSceneRoundTrip();

    if (g_Failures != 0) {
        std::cerr << g_Failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "ok\n";
    return 0;
}
