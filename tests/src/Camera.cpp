#include "hyko/ResourceManager.h"
#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <filesystem>
#include <iostream>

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

void CheckPrimary() {
    hyko::Scene scene;
    CHECK(scene.PrimaryCamera() == nullptr);

    const hyko::EntityId wide = scene.CreateEntity("Wide");
    const hyko::EntityId follow = scene.CreateEntity("Follow");
    CHECK(scene.AddComponent(wide, hyko::ComponentType::Camera));
    CHECK(scene.AddComponent(follow, hyko::ComponentType::Camera));
    CHECK(scene.PrimaryCamera() == nullptr);

    hyko::Entity* followEntity = scene.Find(follow);
    CHECK(followEntity != nullptr && followEntity->camera.has_value());
    followEntity->camera->primary = true;
    followEntity->camera->orthographicSize = 4.0f;

    const hyko::Entity* primary = scene.PrimaryCamera();
    CHECK(primary != nullptr);
    CHECK(primary->id == follow);
    CHECK(scene.Find(wide) != nullptr && scene.Find(wide)->camera.has_value());
    CHECK(!scene.Find(wide)->camera->primary);

    CHECK(scene.RemoveComponent(follow, hyko::ComponentType::Camera));
    CHECK(scene.PrimaryCamera() == nullptr);
    CHECK(!scene.Find(wide)->camera->primary);
    CHECK(scene.AddComponent(follow, hyko::ComponentType::Camera));
    scene.Find(follow)->camera->primary = true;
    scene.Find(follow)->camera->orthographicSize = 4.0f;

    hyko::Entity* wideEntity = scene.Find(wide);
    wideEntity->camera->primary = true;
    CHECK(scene.PrimaryCamera() != nullptr);
    CHECK(scene.PrimaryCamera()->id == wide);

    hyko::Scene edited = scene;
    CHECK(edited == scene);
    edited.Find(follow)->camera->orthographicSize = 8.0f;
    CHECK(edited != scene);

    CHECK(scene.RemoveComponent(wide, hyko::ComponentType::Camera));
    CHECK(scene.PrimaryCamera() != nullptr);
    CHECK(scene.PrimaryCamera()->id == follow);
    CHECK(scene.RemoveComponent(follow, hyko::ComponentType::Camera));
    CHECK(scene.PrimaryCamera() == nullptr);
    CHECK(scene.Find(wide) != nullptr);
    CHECK(!scene.Find(wide)->camera.has_value());
}

void CheckRoundTrip() {
    hyko::Scene scene;
    const hyko::EntityId mainId = scene.CreateEntity("Main Camera");
    hyko::Entity* mainEntity = scene.Find(mainId);
    CHECK(mainEntity != nullptr && mainEntity->transform.has_value());
    mainEntity->transform->position = glm::vec3(3.0f, -2.0f, 0.0f);
    CHECK(scene.AddComponent(mainId, hyko::ComponentType::Camera));
    mainEntity->camera->orthographicSize = 6.5f;
    mainEntity->camera->primary = true;

    const hyko::EntityId otherId = scene.CreateEntity("Other");
    CHECK(scene.AddComponent(otherId, hyko::ComponentType::Camera));
    scene.Find(otherId)->camera->orthographicSize = 2.0f;

    const hyko::EntityId parent = scene.CreateEntity("Rig");
    scene.Find(parent)->transform->position = glm::vec3(10.0f, 0.0f, 0.0f);
    const hyko::EntityId child = scene.CreateEntity("Child Camera", parent);
    CHECK(scene.AddComponent(child, hyko::ComponentType::Camera));
    scene.Find(child)->transform->position = glm::vec3(1.0f, 2.0f, 0.0f);
    scene.Find(child)->camera->primary = true;
    scene.Find(mainId)->camera->primary = false;
    const glm::vec3 world = scene.GetWorldTransform(child).position;
    CHECK(world.x == 11.0f && world.y == 2.0f);
    CHECK(scene.PrimaryCamera() != nullptr);
    CHECK(scene.PrimaryCamera()->id == child);

    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko-camera-roundtrip.hyko";
    const glm::vec4 color(0.2f, 0.3f, 0.4f, 1.0f);
    hyko::SceneAssetLookup lookup;
    CHECK(hyko::SaveScene(scene, path, lookup, color));

    hyko::Scene loaded;
    glm::vec4 loadedColor(0.0f);
    CHECK(hyko::LoadScene(loaded, path, lookup, loadedColor));
    const hyko::Entity* primary = loaded.PrimaryCamera();
    CHECK(primary != nullptr);
    CHECK(primary->id == child);
    CHECK(primary->name == "Child Camera");
    CHECK(primary->camera->primary);
    CHECK(primary->camera->orthographicSize == hyko::CameraComponent::kDefaultOrthographicSize);
    CHECK(loaded.GetWorldTransform(child).position.x == 11.0f);
    CHECK(loaded.GetWorldTransform(child).position.y == 2.0f);

    const hyko::Entity* mainLoaded = loaded.Find(mainId);
    CHECK(mainLoaded != nullptr && mainLoaded->camera.has_value());
    CHECK(!mainLoaded->camera->primary);
    CHECK(mainLoaded->camera->orthographicSize == 6.5f);
    CHECK(mainLoaded->transform->position == glm::vec3(3.0f, -2.0f, 0.0f));
    CHECK(mainLoaded->name == "Main Camera");

    const hyko::Entity* other = loaded.Find(otherId);
    CHECK(other != nullptr && other->camera.has_value());
    CHECK(!other->camera->primary);
    CHECK(other->camera->orthographicSize == 2.0f);
    CHECK(loadedColor == color);
    std::filesystem::remove(path);

    hyko::Scene bare;
    const hyko::EntityId sprite = bare.CreateEntity("Sprite");
    CHECK(bare.AddComponent(sprite, hyko::ComponentType::Sprite));
    const std::filesystem::path barePath = std::filesystem::temp_directory_path() / "hyko-camera-none.hyko";
    CHECK(hyko::SaveScene(bare, barePath, lookup, color));
    hyko::Scene bareLoaded;
    CHECK(hyko::LoadScene(bareLoaded, barePath, lookup, loadedColor));
    CHECK(bareLoaded.PrimaryCamera() == nullptr);
    CHECK(bareLoaded.Find(sprite) != nullptr);
    CHECK(!bareLoaded.Find(sprite)->camera.has_value());
    std::filesystem::remove(barePath);
}

void CheckPointer() {
    hyko::Scene scene;
    hyko::ResourceManager resources;
    hyko::ViewportPointer pointer;
    pointer.over = true;
    pointer.world = glm::vec2(4.0f, -1.5f);
    pointer.left = true;
    pointer.middle = true;
    pointer.scrollY = 2.0f;
    scene.Update(0.0f, resources, pointer);
    CHECK(scene.Pointer().over);
    CHECK(scene.Pointer().world == glm::vec2(4.0f, -1.5f));
    CHECK(scene.Pointer().left);
    CHECK(!scene.Pointer().right);
    CHECK(scene.Pointer().middle);
    CHECK(scene.Pointer().scrollY == 2.0f);

    scene.Update(0.0f, resources, {});
    CHECK(!scene.Pointer().over);
    CHECK(!scene.Pointer().left);
    CHECK(scene.Pointer().scrollY == 0.0f);
}

}  // namespace

int main() {
    CheckPrimary();
    CheckRoundTrip();
    CheckPointer();

    if (g_Failures != 0) {
        std::cerr << g_Failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "ok\n";
    return 0;
}
