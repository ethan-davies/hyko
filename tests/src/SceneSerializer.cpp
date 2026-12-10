#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <nlohmann/json.hpp>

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

bool Near(float a, float b, float epsilon = 1.0e-4f) {
    return std::abs(a - b) <= epsilon;
}

bool Near(const glm::vec3& a, const glm::vec3& b, float epsilon = 1.0e-4f) {
    return Near(a.x, b.x, epsilon) && Near(a.y, b.y, epsilon) && Near(a.z, b.z, epsilon);
}

bool WriteText(const std::filesystem::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return false;
    }
    out << text;
    return static_cast<bool>(out);
}

void CheckMixed2D3DRoundTrip(const std::filesystem::path& root) {
    hyko::Scene scene;
    hyko::Physics2DSettings physics2D;
    physics2D.gravity = glm::vec2(1.5f, -14.0f);
    physics2D.fixedDeltaTime = 1.0f / 50.0f;
    scene.SetPhysics2D(physics2D);

    hyko::Physics3DSettings physics3D;
    physics3D.gravity = glm::vec3(0.0f, -12.5f, 0.25f);
    physics3D.fixedDeltaTime = 1.0f / 100.0f;
    scene.SetPhysics3D(physics3D);

    CHECK(scene.AddLayer("Foreground"));

    const glm::vec3 parentPos(2.0f, -3.0f, 4.5f);
    const glm::quat parentRot = glm::angleAxis(0.6f, glm::normalize(glm::vec3(0.3f, 0.7f, 0.2f)));
    const hyko::EntityId parent = scene.CreateEntity("Parent");
    hyko::Entity* parentEntity = scene.Find(parent);
    CHECK(parentEntity != nullptr);
    if (parentEntity == nullptr) {
        return;
    }
    parentEntity->transform->position = parentPos;
    parentEntity->transform->rotation = parentRot;
    parentEntity->transform->scale = glm::vec3(1.5f, 2.0f, 0.75f);

    CHECK(scene.AddComponent(parent, hyko::ComponentType::Sprite));
    parentEntity->sprite->flipX = true;
    parentEntity->sprite->flipY = false;
    parentEntity->sprite->sortingLayer = "Foreground";
    parentEntity->sprite->orderInLayer = 7;

    CHECK(scene.AddComponent(parent, hyko::ComponentType::BoxCollider));
    parentEntity->collider->halfExtents = glm::vec2(0.75f, 1.25f);
    CHECK(scene.AddComponent(parent, hyko::ComponentType::Rigidbody));
    parentEntity->rigidbody->gravityScale = 0.5f;

    const hyko::EntityId child = scene.CreateEntity("Child", parent);
    hyko::Entity* childEntity = scene.Find(child);
    CHECK(childEntity != nullptr);
    if (childEntity == nullptr) {
        return;
    }
    childEntity->transform->position = glm::vec3(0.5f, 1.0f, -2.0f);
    CHECK(scene.AddComponent(child, hyko::ComponentType::Mesh));
    childEntity->mesh->primitive = hyko::MeshPrimitive::Cylinder;
    CHECK(scene.AddComponent(child, hyko::ComponentType::Material));
    childEntity->material->albedo = glm::vec4(0.8f, 0.3f, 0.2f, 1.0f);
    childEntity->material->metallic = 0.4f;
    childEntity->material->roughness = 0.35f;
    CHECK(scene.AddComponent(child, hyko::ComponentType::BoxCollider3D));
    childEntity->boxCollider3D->halfExtents = glm::vec3(0.6f, 0.7f, 0.8f);
    CHECK(scene.AddComponent(child, hyko::ComponentType::Rigidbody3D));
    childEntity->rigidbody3D->linearDamping = 0.2f;

    const hyko::EntityId mapId = scene.CreateEntity("Tilemap");
    CHECK(scene.AddComponent(mapId, hyko::ComponentType::Tilemap));
    scene.Find(mapId)->tilemap->Resize(2, 2);
    scene.Find(mapId)->tilemap->Set(1, 0, 3);

    const hyko::EntityId camId = scene.CreateEntity("Cam3D");
    CHECK(scene.AddComponent(camId, hyko::ComponentType::Camera));
    hyko::CameraComponent& cam = *scene.Find(camId)->camera;
    cam.projection = hyko::ProjectionMode::Perspective;
    cam.fovYDegrees = 70.0f;
    cam.nearClip = 0.2f;
    cam.farClip = 250.0f;

    const std::filesystem::path path = root / "mixed_2d_3d.hyko";
    const glm::vec4 clearColor(0.15f, 0.25f, 0.35f, 1.0f);
    CHECK(hyko::SaveScene(scene, path, {}, clearColor));

    hyko::Scene loaded;
    glm::vec4 loadedClear(0.0f);
    CHECK(hyko::LoadScene(loaded, path, {}, loadedClear));
    CHECK(loaded == scene);
    CHECK(Near(loadedClear.x, clearColor.x) && Near(loadedClear.y, clearColor.y) &&
          Near(loadedClear.z, clearColor.z) && Near(loadedClear.w, clearColor.w));

    const hyko::Entity* loadedParent = loaded.Find(parent);
    const hyko::Entity* loadedChild = loaded.Find(child);
    CHECK(loadedParent != nullptr && loadedChild != nullptr);
    if (loadedParent != nullptr && loadedChild != nullptr) {
        CHECK(loadedChild->parent == parent);
        CHECK(Near(loadedParent->transform->position, parentPos));
        CHECK(Near(loadedParent->transform->rotation.w, parentRot.w));
        CHECK(Near(loadedParent->transform->rotation.x, parentRot.x));
        CHECK(loadedParent->sprite && loadedParent->sprite->flipX && loadedParent->sprite->sortingLayer == "Foreground");
        CHECK(loadedChild->mesh && loadedChild->mesh->primitive == hyko::MeshPrimitive::Cylinder);
        CHECK(loadedChild->boxCollider3D && Near(loadedChild->boxCollider3D->halfExtents, glm::vec3(0.6f, 0.7f, 0.8f)));
    }
    const hyko::Entity* loadedMap = loaded.Find(mapId);
    CHECK(loadedMap != nullptr && loadedMap->tilemap && loadedMap->tilemap->Get(1, 0) == 3);
    const hyko::Entity* loadedCam = loaded.Find(camId);
    CHECK(loadedCam != nullptr && loadedCam->camera && loadedCam->camera->projection == hyko::ProjectionMode::Perspective);
    CHECK(Near(loaded.Physics2D().gravity.y, -14.0f));
    CHECK(Near(loaded.Physics3D().gravity.y, -12.5f));
}

void CheckLegacyMigration(const std::filesystem::path& root) {
    const std::filesystem::path v2Path = root / "legacy_v2.hyko";
    const char* v2Text = R"({
  "version": 2,
  "nextId": 2,
  "clearColor": [0.1, 0.2, 0.3, 1.0],
  "entities": [
    {
      "id": 1,
      "name": "Old2D",
      "transform": {
        "position": [3.0, -4.0],
        "rotation": 0.75,
        "scale": [2.0, 0.5]
      }
    }
  ]
})";
    CHECK(WriteText(v2Path, v2Text));

    hyko::Scene v2Loaded;
    glm::vec4 color(0.0f);
    CHECK(hyko::LoadScene(v2Loaded, v2Path, {}, color));
    const hyko::Entity* v2Entity = v2Loaded.Find(1);
    CHECK(v2Entity != nullptr && v2Entity->transform.has_value());
    if (v2Entity != nullptr && v2Entity->transform) {
        CHECK(Near(v2Entity->transform->position, glm::vec3(3.0f, -4.0f, 0.0f)));
        CHECK(Near(v2Entity->transform->scale, glm::vec3(2.0f, 0.5f, 1.0f)));
        CHECK(Near(v2Entity->transform->ZRadians(), 0.75f));
    }

    const std::filesystem::path migratedPath = root / "migrated_v3.hyko";
    CHECK(hyko::SaveScene(v2Loaded, migratedPath, {}, color));
    {
        std::ifstream in(migratedPath);
        CHECK(static_cast<bool>(in));
        nlohmann::json doc;
        in >> doc;
        CHECK(doc.contains("version") && doc["version"] == 3);
        CHECK(doc.contains("entities") && doc["entities"].is_array() && doc["entities"].size() == 1);
        const auto& rot = doc["entities"][0]["transform"]["rotation"];
        CHECK(rot.is_array() && rot.size() == 4);
    }

    const std::filesystem::path v1Path = root / "legacy_v1_sprite.hyko";
    const char* v1Text = R"({
  "version": 1,
  "nextId": 2,
  "clearColor": [0.0, 0.0, 0.0, 1.0],
  "entities": [
    {
      "id": 1,
      "name": "OldSprite",
      "transform": {
        "position": [1.0, 2.0],
        "rotation": 0.0,
        "scale": [1.0, 1.0]
      },
      "sprite": {
        "texture": "textures/legacy.png",
        "tint": [1.0, 0.5, 0.25, 1.0]
      }
    }
  ]
})";
    CHECK(WriteText(v1Path, v1Text));

    hyko::Scene v1Loaded;
    CHECK(hyko::LoadScene(v1Loaded, v1Path, {}, color));
    const hyko::Entity* v1Entity = v1Loaded.Find(1);
    CHECK(v1Entity != nullptr && v1Entity->sprite.has_value());
    if (v1Entity != nullptr && v1Entity->sprite) {
        CHECK(v1Entity->sprite->spritePath.empty());
        CHECK(v1Entity->sprite->asset.IsNull());
        CHECK(Near(v1Entity->sprite->tint.y, 0.5f));
    }
}

void CheckRejectBadVersions(const std::filesystem::path& root) {
    const std::filesystem::path v0Path = root / "bad_v0.hyko";
    const std::filesystem::path v99Path = root / "bad_v99.hyko";
    CHECK(WriteText(v0Path, R"({"version": 0, "nextId": 1, "entities": []})"));
    CHECK(WriteText(v99Path, R"({"version": 99, "nextId": 1, "entities": []})"));

    hyko::Scene scene;
    glm::vec4 color(0.0f);
    CHECK(!hyko::LoadScene(scene, v0Path, {}, color));
    CHECK(!hyko::LoadScene(scene, v99Path, {}, color));
}

}  // namespace

int main() {
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "hyko_scene_serializer_test";
    std::error_code error;
    std::filesystem::remove_all(root, error);
    std::filesystem::create_directories(root, error);

    CheckMixed2D3DRoundTrip(root);
    CheckLegacyMigration(root);
    CheckRejectBadVersions(root);

    std::filesystem::remove_all(root, error);
    if (g_Failures != 0) {
        std::cerr << g_Failures << " scene_serializer checks failed\n";
        return 1;
    }
    std::cout << "scene_serializer ok\n";
    return 0;
}
