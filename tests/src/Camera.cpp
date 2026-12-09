#include "hyko/Camera.h"
#include "hyko/ResourceManager.h"
#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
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

bool Near(float a, float b) {
    return std::abs(a - b) < 1.0e-3f;
}

void CheckProjection() {
    hyko::Camera camera;
    camera.SetViewport(200, 100);
    camera.SetPosition(glm::vec3(3.0f, -2.0f, 0.0f));
    camera.SetOrthographicSize(5.0f);
    camera.SetClipPlanes(hyko::CameraComponent::kOrthoNear, hyko::CameraComponent::kOrthoFar);
    const glm::mat4 viewProjection = camera.ViewProjection();

    glm::vec4 center = viewProjection * glm::vec4(3.0f, -2.0f, 0.0f, 1.0f);
    center /= center.w;
    CHECK(Near(center.x, 0.0f) && Near(center.y, 0.0f));

    glm::vec4 top = viewProjection * glm::vec4(3.0f, 3.0f, 0.0f, 1.0f);
    top /= top.w;
    CHECK(Near(top.y, 1.0f));

    glm::vec2 hit(0.0f);
    CHECK(camera.ScreenToWorld(glm::vec2(100.0f, 50.0f), glm::vec2(200.0f, 100.0f), hit));
    CHECK(Near(hit.x, 3.0f) && Near(hit.y, -2.0f));

    hyko::Camera perspective;
    perspective.SetViewport(200, 200);
    perspective.SetProjection(hyko::ProjectionMode::Perspective);
    perspective.SetPosition(glm::vec3(0.0f, 0.0f, 10.0f));
    perspective.SetFovYDegrees(90.0f);
    perspective.SetClipPlanes(0.1f, 1000.0f);
    glm::vec2 ground(1.0f);
    CHECK(perspective.ScreenToWorld(glm::vec2(100.0f, 100.0f), glm::vec2(200.0f, 200.0f), ground));
    CHECK(Near(ground.x, 0.0f) && Near(ground.y, 0.0f));

    hyko::Ray ray = perspective.ScreenPointToRay(glm::vec2(100.0f, 100.0f), glm::vec2(200.0f, 200.0f));
    CHECK(ray.direction.z < 0.0f);
}

void CheckLegacyCameraFile() {
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko-camera-legacy.hyko";
    {
        std::ofstream out(path, std::ios::binary);
        out << R"({
  "version": 3,
  "nextId": 2,
  "entities": [
    {
      "id": 1,
      "name": "Main Camera",
      "transform": { "position": [1, 2, 0] },
      "camera": { "orthographicSize": 6.5, "primary": true }
    }
  ]
}
)";
    }
    hyko::Scene loaded;
    glm::vec4 color(0.0f);
    hyko::SceneAssetLookup lookup;
    CHECK(hyko::LoadScene(loaded, path, lookup, color));
    const hyko::Entity* entity = loaded.Find(1);
    CHECK(entity != nullptr && entity->camera.has_value());
    CHECK(entity->camera->projection == hyko::ProjectionMode::Orthographic);
    CHECK(entity->camera->orthographicSize == 6.5f);
    CHECK(entity->camera->primary);
    CHECK(entity->camera->rectMin == glm::vec2(0.0f));
    CHECK(entity->camera->rectMax == glm::vec2(1.0f));
    CHECK(entity->camera->nearClip == hyko::CameraComponent::kOrthoNear);
    CHECK(entity->camera->farClip == hyko::CameraComponent::kOrthoFar);

    entity = nullptr;
    hyko::Entity* editable = loaded.Find(1);
    editable->camera->projection = hyko::ProjectionMode::Perspective;
    editable->camera->fovYDegrees = 70.0f;
    editable->camera->nearClip = 0.2f;
    editable->camera->farClip = 250.0f;
    editable->camera->rectMin = glm::vec2(0.25f, 0.0f);
    editable->camera->rectMax = glm::vec2(1.0f, 1.0f);
    CHECK(hyko::SaveScene(loaded, path, lookup, color));
    hyko::Scene roundTrip;
    CHECK(hyko::LoadScene(roundTrip, path, lookup, color));
    const hyko::Entity* again = roundTrip.Find(1);
    CHECK(again != nullptr && again->camera.has_value());
    CHECK(again->camera->projection == hyko::ProjectionMode::Perspective);
    CHECK(again->camera->fovYDegrees == 70.0f);
    CHECK(Near(again->camera->nearClip, 0.2f));
    CHECK(Near(again->camera->farClip, 250.0f));
    CHECK(again->camera->rectMin == glm::vec2(0.25f, 0.0f));
    CHECK(again->camera->rectMax == glm::vec2(1.0f));
    std::filesystem::remove(path);
}

void CheckCameraPasses() {
    hyko::Scene scene;
    const hyko::EntityId mainId = scene.CreateEntity("Main");
    CHECK(scene.AddComponent(mainId, hyko::ComponentType::Camera));
    scene.Find(mainId)->camera->primary = true;

    const hyko::EntityId miniId = scene.CreateEntity("Mini");
    CHECK(scene.AddComponent(miniId, hyko::ComponentType::Camera));
    scene.Find(miniId)->camera->rectMin = glm::vec2(0.75f, 0.75f);
    scene.Find(miniId)->camera->rectMax = glm::vec2(1.0f, 1.0f);

    const hyko::EntityId hiddenId = scene.CreateEntity("Hidden");
    CHECK(scene.AddComponent(hiddenId, hyko::ComponentType::Camera));
    scene.Find(hiddenId)->active = false;

    const std::vector<hyko::CameraPass> passes = scene.CameraPasses(200, 100);
    CHECK(passes.size() == 2);
    CHECK(passes[0].id == mainId);
    CHECK(passes[0].x == 0 && passes[0].y == 0);
    CHECK(passes[0].width == 200 && passes[0].height == 100);
    CHECK(passes[0].drawUi);
    CHECK(passes[1].id == miniId);
    CHECK(passes[1].x == 150 && passes[1].y == 75);
    CHECK(passes[1].width == 50 && passes[1].height == 25);
    CHECK(!passes[1].drawUi);
}

void CheckSetWorldTransform() {
    hyko::Scene scene;
    const hyko::EntityId parent = scene.CreateEntity("Parent");
    scene.Find(parent)->transform->position = glm::vec3(10.0f, 0.0f, 0.0f);
    const hyko::EntityId child = scene.CreateEntity("Child", parent);
    const glm::mat4 desired = glm::translate(glm::mat4(1.0f), glm::vec3(3.0f, 4.0f, 5.0f));
    CHECK(scene.SetWorldTransform(child, desired));
    const hyko::Scene::WorldTransform world = scene.GetWorldTransform(child);
    CHECK(Near(world.position.x, 3.0f) && Near(world.position.y, 4.0f) && Near(world.position.z, 5.0f));
    const glm::vec3 local = scene.Find(child)->transform->position;
    CHECK(Near(local.x, -7.0f) && Near(local.y, 4.0f) && Near(local.z, 5.0f));
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            CHECK(Near(world.matrix[column][row], desired[column][row]));
        }
    }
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
    CheckProjection();
    CheckLegacyCameraFile();
    CheckCameraPasses();
    CheckSetWorldTransform();
    CheckPointer();

    if (g_Failures != 0) {
        std::cerr << g_Failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "ok\n";
    return 0;
}
