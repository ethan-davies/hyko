#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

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

hyko::EntityId AddSprite(hyko::Scene& scene, const std::string& name, const glm::vec2& position) {
    const hyko::EntityId id = scene.CreateEntity(name);
    CHECK(scene.AddComponent(id, hyko::ComponentType::Sprite));
    scene.Find(id)->transform->position = glm::vec3(position, 0.0f);
    return id;
}

int IndexOf(const std::vector<hyko::Drawable>& drawables, hyko::EntityId id, bool tilemap) {
    for (int index = 0; index < static_cast<int>(drawables.size()); ++index) {
        if (drawables[static_cast<std::size_t>(index)].id == id &&
            drawables[static_cast<std::size_t>(index)].tilemap == tilemap) {
            return index;
        }
    }
    return -1;
}

void CheckOrder() {
    hyko::Scene scene;
    CHECK(scene.AddLayer("Front"));
    CHECK(scene.AddLayer("Flat"));
    CHECK(scene.SetLayerYSort("Default", true));
    CHECK(!scene.SetLayerYSort("Missing", true));

    const hyko::EntityId back = AddSprite(scene, "Back", glm::vec2(0.0f, 0.0f));
    const hyko::EntityId front = AddSprite(scene, "Front", glm::vec2(0.0f, 0.0f));
    scene.Find(front)->sprite->sortingLayer = "Front";

    const hyko::EntityId lowOrder = AddSprite(scene, "LowOrder", glm::vec2(0.0f, -4.0f));
    const hyko::EntityId highOrder = AddSprite(scene, "HighOrder", glm::vec2(0.0f, 4.0f));
    scene.Find(lowOrder)->sprite->orderInLayer = 0;
    scene.Find(highOrder)->sprite->orderInLayer = 1;

    const hyko::EntityId highY = AddSprite(scene, "HighY", glm::vec2(1.0f, 3.0f));
    const hyko::EntityId lowY = AddSprite(scene, "LowY", glm::vec2(1.0f, -2.0f));

    const hyko::EntityId flatLow = AddSprite(scene, "FlatLow", glm::vec2(2.0f, -5.0f));
    const hyko::EntityId flatHigh = AddSprite(scene, "FlatHigh", glm::vec2(2.0f, 5.0f));
    scene.Find(flatLow)->sprite->sortingLayer = "Flat";
    scene.Find(flatHigh)->sprite->sortingLayer = "Flat";

    const std::vector<hyko::Drawable> drawables = scene.Drawables();
    CHECK(IndexOf(drawables, back, false) >= 0);
    CHECK(IndexOf(drawables, front, false) > IndexOf(drawables, back, false));
    CHECK(IndexOf(drawables, lowOrder, false) < IndexOf(drawables, highOrder, false));
    CHECK(IndexOf(drawables, highY, false) < IndexOf(drawables, lowY, false));
    CHECK(IndexOf(drawables, flatLow, false) < IndexOf(drawables, flatHigh, false));

    const std::vector<std::string> hidden{"Front"};
    const std::vector<hyko::Drawable> visible = scene.Drawables(hidden);
    CHECK(IndexOf(visible, front, false) < 0);
    CHECK(IndexOf(visible, back, false) >= 0);
}

void CheckRoundTrip() {
    hyko::Scene scene;
    CHECK(scene.AddLayer("Trees"));
    CHECK(scene.SetLayerYSort("Trees", true));
    const hyko::EntityId sprite = AddSprite(scene, "Oak", glm::vec2(0.0f, 1.0f));
    scene.Find(sprite)->sprite->sortingLayer = "Trees";

    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko-layer-ysort.hyko";
    const glm::vec4 color(0.2f, 0.3f, 0.4f, 1.0f);
    hyko::SceneAssetLookup lookup;
    CHECK(hyko::SaveScene(scene, path, lookup, color));

    hyko::Scene loaded;
    glm::vec4 loadedColor(0.0f);
    CHECK(hyko::LoadScene(loaded, path, lookup, loadedColor));
    CHECK(loaded.LayerYSort("Trees"));
    CHECK(!loaded.LayerYSort("Default"));
    CHECK(loaded.Layers().size() == 2);
    CHECK(loaded.Layers()[1].name == "Trees");
    std::filesystem::remove(path);
}

void CheckStringLayers() {
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko-layers-strings.hyko";
    {
        std::ofstream out(path, std::ios::binary);
        out << "{\n"
               "  \"version\": 2,\n"
               "  \"nextId\": 1,\n"
               "  \"clearColor\": [0.1, 0.2, 0.3, 1.0],\n"
               "  \"layers\": [\"Default\", \"Front\"],\n"
               "  \"entities\": []\n"
               "}\n";
    }

    hyko::Scene scene;
    glm::vec4 color(0.0f);
    hyko::SceneAssetLookup lookup;
    CHECK(hyko::LoadScene(scene, path, lookup, color));
    CHECK(scene.Layers().size() == 2);
    CHECK(scene.Layers()[0].name == "Default");
    CHECK(!scene.Layers()[0].ySort);
    CHECK(scene.Layers()[1].name == "Front");
    CHECK(!scene.Layers()[1].ySort);
    std::filesystem::remove(path);
}

void CheckSpriteFlipRoundTrip() {
    hyko::Scene scene;
    const hyko::EntityId a = AddSprite(scene, "FlippedX", glm::vec2(1.0f, 2.0f));
    scene.Find(a)->sprite->flipX = true;
    scene.Find(a)->sprite->flipY = false;

    const hyko::EntityId b = AddSprite(scene, "FlippedBoth", glm::vec2(-3.0f, 4.0f));
    scene.Find(b)->sprite->flipX = true;
    scene.Find(b)->sprite->flipY = true;

    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko-sprite-flip.hyko";
    const glm::vec4 color(0.1f, 0.1f, 0.1f, 1.0f);
    hyko::SceneAssetLookup lookup;
    CHECK(hyko::SaveScene(scene, path, lookup, color));

    hyko::Scene loaded;
    glm::vec4 loadedColor(0.0f);
    CHECK(hyko::LoadScene(loaded, path, lookup, loadedColor));
    CHECK(loaded == scene);
    CHECK(loaded.Find(a) != nullptr && loaded.Find(a)->sprite->flipX && !loaded.Find(a)->sprite->flipY);
    CHECK(loaded.Find(b) != nullptr && loaded.Find(b)->sprite->flipX && loaded.Find(b)->sprite->flipY);

    loaded.Find(a)->sprite->flipX = false;
    CHECK(loaded != scene);

    std::filesystem::remove(path);
}

}  // namespace

int main() {
    CheckOrder();
    CheckRoundTrip();
    CheckStringLayers();
    CheckSpriteFlipRoundTrip();

    if (g_Failures != 0) {
        std::cerr << g_Failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "ok\n";
    return 0;
}
