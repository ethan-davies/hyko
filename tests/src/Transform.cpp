#include "hyko/Prefab.h"
#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cmath>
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

bool Near(float a, float b) {
    return std::abs(a - b) <= 1.0e-4f;
}

bool Near(const glm::vec3& a, const glm::vec3& b) {
    return Near(a.x, b.x) && Near(a.y, b.y) && Near(a.z, b.z);
}

bool Near(const glm::quat& a, const glm::quat& b) {
    return Near(a.x, b.x) && Near(a.y, b.y) && Near(a.z, b.z) && Near(a.w, b.w);
}

bool WriteText(const std::filesystem::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return false;
    }
    out << text;
    return static_cast<bool>(out);
}

void CheckHierarchy() {
    hyko::Scene scene;
    const hyko::EntityId parent = scene.CreateEntity("Parent");
    const hyko::EntityId child = scene.CreateEntity("Child", parent);
    scene.Find(parent)->transform->position = glm::vec3(10.0f, 0.0f, 0.0f);
    scene.Find(child)->transform->position = glm::vec3(1.0f, 2.0f, 3.0f);

    const hyko::Scene::WorldTransform translated = scene.GetWorldTransform(child);
    CHECK(Near(translated.position, glm::vec3(11.0f, 2.0f, 3.0f)));
    CHECK(Near(scene.WorldToLocal(parent, translated.position), glm::vec3(1.0f, 2.0f, 3.0f)));

    scene.Find(parent)->transform->position = glm::vec3(0.0f);
    scene.Find(parent)->transform->SetZRadians(glm::radians(90.0f));
    scene.Find(child)->transform->position = glm::vec3(1.0f, 0.0f, 0.0f);
    const hyko::Scene::WorldTransform turned = scene.GetWorldTransform(child);
    CHECK(Near(turned.position, glm::vec3(0.0f, 1.0f, 0.0f)));
    CHECK(Near(scene.WorldToLocal(parent, turned.position), glm::vec3(1.0f, 0.0f, 0.0f)));
    const glm::vec2 localXY = scene.WorldToLocal(parent, glm::vec2(turned.position.x, turned.position.y));
    CHECK(Near(localXY.x, 1.0f));
    CHECK(Near(localXY.y, 0.0f));
}

void CheckNegativeScale() {
    hyko::Scene scene;
    const hyko::EntityId id = scene.CreateEntity("Flipped");
    scene.Find(id)->transform->scale = glm::vec3(-2.0f, 1.0f, 1.0f);
    const hyko::Scene::WorldTransform world = scene.GetWorldTransform(id);
    CHECK(Near(world.scale.x, -2.0f));
    CHECK(Near(world.scale.y, 1.0f));
    CHECK(Near(world.ZRadians(), 0.0f));
}

void CheckLegacyScene() {
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko-legacy-transform.hyko";
    const char* text = R"({
  "version": 2,
  "nextId": 2,
  "clearColor": [0.1, 0.2, 0.3, 1.0],
  "entities": [
    {
      "id": 1,
      "name": "Legacy",
      "transform": {
        "position": [4.0, 5.0],
        "rotation": 0.3,
        "scale": [2.0, 3.0]
      }
    }
  ]
}
)";
    CHECK(WriteText(path, text));

    hyko::Scene loaded;
    glm::vec4 color(0.0f);
    CHECK(hyko::LoadScene(loaded, path, {}, color));
    const hyko::Entity* entity = loaded.Find(1);
    CHECK(entity != nullptr && entity->transform.has_value());
    if (entity != nullptr && entity->transform) {
        CHECK(Near(entity->transform->position, glm::vec3(4.0f, 5.0f, 0.0f)));
        CHECK(Near(entity->transform->scale, glm::vec3(2.0f, 3.0f, 1.0f)));
        CHECK(Near(entity->transform->ZRadians(), 0.3f));
    }
    std::filesystem::remove(path);
}

void CheckRoundTrip() {
    hyko::Scene scene;
    const hyko::EntityId id = scene.CreateEntity("Tilted");
    hyko::TransformComponent& transform = *scene.Find(id)->transform;
    transform.position = glm::vec3(1.0f, -2.0f, 4.5f);
    transform.scale = glm::vec3(1.25f, 0.5f, 2.0f);
    const glm::vec3 axis = glm::normalize(glm::vec3(0.2f, 0.5f, 0.8f));
    transform.rotation = glm::angleAxis(0.7f, axis);

    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko-transform-roundtrip.hyko";
    const glm::vec4 color(0.2f, 0.3f, 0.4f, 1.0f);
    CHECK(hyko::SaveScene(scene, path, {}, color));

    hyko::Scene loaded;
    glm::vec4 loadedColor(0.0f);
    CHECK(hyko::LoadScene(loaded, path, {}, loadedColor));
    const hyko::Entity* entity = loaded.Find(id);
    CHECK(entity != nullptr && entity->transform.has_value());
    if (entity != nullptr && entity->transform) {
        CHECK(Near(entity->transform->position, transform.position));
        CHECK(Near(entity->transform->scale, transform.scale));
        CHECK(Near(entity->transform->rotation, transform.rotation));
        CHECK(std::abs(entity->transform->position.z) > 1.0f);
        CHECK(std::abs(entity->transform->ZRadians()) > 1.0e-3f);
        CHECK(std::abs(glm::eulerAngles(entity->transform->rotation).x) > 1.0e-3f);
    }
    std::filesystem::remove(path);
}

void CheckLegacyPrefab() {
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko-legacy-transform.prefab";
    const char* text = R"({
  "version": 1,
  "root": 1,
  "entities": [
    {
      "id": 1,
      "name": "Root",
      "transform": {
        "position": [4.0, 5.0],
        "rotation": 0.5,
        "scale": [1.0, 1.0]
      }
    }
  ]
}
)";
    CHECK(WriteText(path, text));

    hyko::Scene scene;
    const hyko::EntityId root = hyko::InstantiatePrefab(scene, path, {}, glm::vec2(8.0f, 9.0f));
    CHECK(root != hyko::kNullEntity);
    const hyko::Entity* entity = scene.Find(root);
    CHECK(entity != nullptr && entity->transform.has_value());
    if (entity != nullptr && entity->transform) {
        CHECK(Near(entity->transform->position, glm::vec3(8.0f, 9.0f, 0.0f)));
        CHECK(Near(entity->transform->ZRadians(), 0.5f));
        CHECK(Near(entity->transform->scale.z, 1.0f));
    }
    std::filesystem::remove(path);
}

}  // namespace

int main() {
    CheckHierarchy();
    CheckNegativeScale();
    CheckLegacyScene();
    CheckRoundTrip();
    CheckLegacyPrefab();

    if (g_Failures != 0) {
        std::cerr << g_Failures << " transform checks failed\n";
        return 1;
    }
    std::cout << "transform checks passed\n";
    return 0;
}
