#include "hyko/Camera.h"
#include "hyko/PhysicsWorld3D.h"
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

void CheckCamera2DFollowAndDeadzone() {
    hyko::Scene scene;
    hyko::ResourceManager resources;
    const hyko::EntityId target = scene.CreateEntity("Target");
    const hyko::EntityId cam = scene.CreateEntity("Cam");
    scene.AddComponent(cam, hyko::ComponentType::Camera);
    scene.AddComponent(cam, hyko::ComponentType::Camera2DController);
    scene.Find(cam)->camera->primary = true;
    scene.Find(cam)->camera2D->followTarget = target;
    scene.Find(cam)->camera2D->deadzone = glm::vec2(2.0f, 1.0f);
    scene.Find(cam)->camera2D->smoothTime = 0.0f;

    // Target inside deadzone should not move camera.
    scene.Find(target)->transform->position = glm::vec3(1.5f, 0.5f, 0.0f);
    scene.Update(0.016f, resources);
    CHECK(Near(scene.Find(cam)->transform->position.x, 0.0f));
    CHECK(Near(scene.Find(cam)->transform->position.y, 0.0f));

    // Target outside deadzone should pull camera to edge of deadzone.
    scene.Find(target)->transform->position = glm::vec3(5.0f, 0.5f, 0.0f);
    scene.Update(0.016f, resources);
    CHECK(Near(scene.Find(cam)->transform->position.x, 3.0f));
    CHECK(Near(scene.Find(cam)->transform->position.y, 0.0f));

    // Smooth follow moves partway toward target.
    scene.Find(cam)->camera2D->smoothTime = 0.2f;
    scene.Find(cam)->camera2D->deadzone = glm::vec2(0.0f, 0.0f);
    scene.Find(target)->transform->position = glm::vec3(10.0f, 0.0f, 0.0f);
    scene.Update(0.1f, resources);
    const float x = scene.Find(cam)->transform->position.x;
    CHECK(x > 3.0f && x < 10.0f);
}

void CheckCamera2DBoundsClamping() {
    hyko::Scene scene;
    hyko::ResourceManager resources;
    const hyko::EntityId cam = scene.CreateEntity("Cam");
    scene.AddComponent(cam, hyko::ComponentType::Camera);
    scene.AddComponent(cam, hyko::ComponentType::Camera2DController);
    scene.Find(cam)->camera->orthographicSize = 5.0f;
    scene.Find(cam)->camera2D->clampToBounds = true;
    scene.Find(cam)->camera2D->boundsMin = glm::vec2(-20.0f, -10.0f);
    scene.Find(cam)->camera2D->boundsMax = glm::vec2(20.0f, 10.0f);
    scene.Find(cam)->transform->position = glm::vec3(100.0f, -50.0f, 0.0f);

    hyko::Camera view;
    view.SetViewport(1000, 1000);  // aspect = 1.0 -> halfW = 5, halfH = 5
    scene.Update(0.016f, resources, {}, nullptr, &view);
    CHECK(Near(scene.Find(cam)->transform->position.x, 15.0f));
    CHECK(Near(scene.Find(cam)->transform->position.y, -5.0f));
}

void CheckCamera2DShakeAndPixelPerfect() {
    hyko::Scene scene;
    hyko::ResourceManager resources;
    const hyko::EntityId cam = scene.CreateEntity("Cam");
    scene.AddComponent(cam, hyko::ComponentType::Camera);
    scene.AddComponent(cam, hyko::ComponentType::Camera2DController);
    scene.Find(cam)->camera->primary = true;
    scene.Find(cam)->transform->position = glm::vec3(1.03f, -2.07f, 0.0f);
    scene.Find(cam)->camera2D->pixelPerfect = true;
    scene.Find(cam)->camera2D->pixelsPerUnit = 10.0f;

    const std::vector<hyko::CameraPass> snapped = scene.CameraPasses(1000, 1000);
    CHECK(!snapped.empty());
    CHECK(Near(snapped[0].camera.Position().x, 1.0f));
    CHECK(Near(snapped[0].camera.Position().y, -2.1f));

    // Trauma-based screen shake.
    scene.Find(cam)->camera2D->pixelPerfect = false;
    scene.Find(cam)->camera2D->traumaDecay = 1.0f;
    CHECK(scene.AddCameraShake(hyko::kNullEntity, 0.8f));
    scene.Update(0.05f, resources);
    CHECK(scene.Find(cam)->camera2D->trauma < 0.8f);
    const std::vector<hyko::CameraPass> shaken = scene.CameraPasses(1000, 1000);
    CHECK(!shaken.empty());
    const glm::vec3 delta = shaken[0].camera.Position() - scene.Find(cam)->transform->position;
    CHECK(std::abs(delta.x) > 1e-4f || std::abs(delta.y) > 1e-4f);

    // Decay to zero.
    scene.Update(2.0f, resources);
    CHECK(Near(scene.Find(cam)->camera2D->trauma, 0.0f));
    CHECK(Near(scene.Find(cam)->camera2D->shakeOffset.x, 0.0f));
    CHECK(Near(scene.Find(cam)->camera2D->shakeOffset.y, 0.0f));
}

void CheckLighting2DRoundTrip() {
    hyko::Scene scene;
    hyko::Lighting2DSettings lighting;
    lighting.enabled = true;
    lighting.ambientColor = glm::vec3(0.2f, 0.25f, 0.35f);
    lighting.ambientIntensity = 0.75f;
    lighting.enableShadows = true;
    scene.SetLighting2D(lighting);

    const hyko::EntityId cam = scene.CreateEntity("Cam");
    scene.AddComponent(cam, hyko::ComponentType::Camera);
    scene.AddComponent(cam, hyko::ComponentType::Camera2DController);
    scene.Find(cam)->camera2D->deadzone = glm::vec2(1.5f, 0.75f);
    scene.Find(cam)->camera2D->pixelPerfect = true;
    scene.Find(cam)->camera2D->pixelsPerUnit = 32.0f;

    const hyko::EntityId light = scene.CreateEntity("Torch");
    scene.AddComponent(light, hyko::ComponentType::Light2D);
    scene.Find(light)->light2D->type = hyko::Light2DType::Spot;
    scene.Find(light)->light2D->color = glm::vec3(1.0f, 0.6f, 0.2f);
    scene.Find(light)->light2D->intensity = 2.5f;
    scene.Find(light)->light2D->radius = 8.0f;
    scene.Find(light)->light2D->castShadows = true;

    const hyko::EntityId wall = scene.CreateEntity("Wall");
    scene.AddComponent(wall, hyko::ComponentType::ShadowCaster2D);
    scene.Find(wall)->shadowCaster2D->halfExtents = glm::vec2(2.0f, 0.5f);

    const std::filesystem::path file = std::filesystem::temp_directory_path() / "hyko_camera2d_lighting_test.hyko";
    glm::vec4 clearColor(0.1f, 0.1f, 0.1f, 1.0f);
    CHECK(hyko::SaveScene(scene, file, {}, clearColor));

    hyko::Scene loaded;
    glm::vec4 loadedClear(0.0f);
    CHECK(hyko::LoadScene(loaded, file, {}, loadedClear));
    CHECK(loaded == scene);
    std::error_code ec;
    std::filesystem::remove(file, ec);
}

hyko::EntityId AddFollowCamera(hyko::Scene& scene, hyko::EntityId target) {
    const hyko::EntityId camera = scene.CreateEntity("Camera");
    CHECK(scene.AddComponent(camera, hyko::ComponentType::Camera));
    CHECK(scene.AddComponent(camera, hyko::ComponentType::Camera3DController));
    hyko::Camera3DControllerComponent& ctrl = *scene.Find(camera)->camera3D;
    ctrl.target = target;
    ctrl.pivotOffset = glm::vec3(0.0f);
    ctrl.eyeOffset = glm::vec3(0.0f);
    ctrl.yawDegrees = 0.0f;
    ctrl.pitchDegrees = 0.0f;
    ctrl.distance = 4.0f;
    ctrl.positionSmoothTime = 0.0f;
    ctrl.rotationSmoothTime = 0.0f;
    ctrl.collisionPullback = false;
    ctrl.mouseLook = false;
    return camera;
}

void CheckCamera3DPlacement() {
    hyko::Scene scene;
    hyko::ResourceManager resources;
    const hyko::EntityId target = scene.CreateEntity("Target");
    const hyko::EntityId camera = AddFollowCamera(scene, target);
    scene.Update(0.016f, resources);
    const glm::vec3 position = scene.GetWorldTransform(camera).position;
    CHECK(Near(position.x, 0.0f) && Near(position.y, 0.0f) && Near(position.z, 4.0f));

    scene.Find(camera)->camera3D->pitchDegrees = 15.0f;
    scene.Find(camera)->camera3D->hasPose = false;
    scene.Update(0.016f, resources);
    const glm::vec3 raised = scene.GetWorldTransform(camera).position;
    CHECK(raised.y > 0.5f);
    CHECK(raised.z > 0.0f && raised.z < 4.0f);
}

void CheckCamera3DDamping() {
    hyko::Scene scene;
    hyko::ResourceManager resources;
    const hyko::EntityId target = scene.CreateEntity("Target");
    const hyko::EntityId camera = AddFollowCamera(scene, target);
    scene.Update(0.016f, resources);

    scene.Find(target)->transform->position.x = 10.0f;
    scene.Find(camera)->camera3D->positionSmoothTime = 0.2f;
    scene.Update(0.1f, resources);
    const glm::vec3 position = scene.GetWorldTransform(camera).position;
    CHECK(position.x > 2.0f && position.x < 6.0f);
    CHECK(Near(position.y, 0.0f) && Near(position.z, 4.0f));
}

void CheckCamera3DFirstPerson() {
    hyko::Scene scene;
    hyko::ResourceManager resources;
    const hyko::EntityId target = scene.CreateEntity("Target");
    scene.Find(target)->transform->position = glm::vec3(5.0f, 0.0f, -2.0f);
    const hyko::EntityId camera = AddFollowCamera(scene, target);
    hyko::Camera3DControllerComponent& ctrl = *scene.Find(camera)->camera3D;
    ctrl.mode = hyko::Camera3DMode::FirstPerson;
    ctrl.eyeOffset = glm::vec3(0.0f, 1.6f, 0.5f);
    ctrl.distance = 9.0f;
    scene.Update(0.016f, resources);
    const glm::vec3 position = scene.GetWorldTransform(camera).position;
    CHECK(Near(position.x, 5.0f) && Near(position.y, 1.6f) && Near(position.z, -1.5f));
}

void CheckCamera3DShake() {
    hyko::Scene scene;
    hyko::ResourceManager resources;
    const hyko::EntityId target = scene.CreateEntity("Target");
    const hyko::EntityId camera = AddFollowCamera(scene, target);
    scene.Update(0.016f, resources);
    const glm::vec3 posed = scene.GetWorldTransform(camera).position;
    CHECK(scene.AddCameraShake(camera, 1.0f));
    scene.Update(1.0f / 60.0f, resources);
    const glm::vec3 still = scene.GetWorldTransform(camera).position;
    CHECK(Near(still.x, posed.x) && Near(still.y, posed.y) && Near(still.z, posed.z));
    CHECK(glm::length(scene.Find(camera)->camera3D->shakeOffset) > 0.01f);
    CHECK(scene.Find(camera)->camera3D->trauma < 1.0f);

    const std::vector<hyko::CameraPass> passes = scene.CameraPasses(64, 64);
    CHECK(!passes.empty());
    if (!passes.empty()) {
        CHECK(glm::length(passes.front().camera.Position() - still) > 0.01f);
    }
}

void CheckCamera3DPullback() {
    hyko::Scene scene;
    hyko::Physics3DSettings settings;
    settings.gravity = glm::vec3(0.0f);
    scene.SetPhysics3D(settings);
    hyko::PhysicsWorld3D world;

    const hyko::EntityId wall = scene.CreateEntity("Wall");
    scene.Find(wall)->transform->position = glm::vec3(0.0f, 0.0f, 2.0f);
    CHECK(scene.AddComponent(wall, hyko::ComponentType::BoxCollider3D));
    scene.Find(wall)->boxCollider3D->halfExtents = glm::vec3(2.0f, 2.0f, 0.25f);
    scene.Find(wall)->boxCollider3D->categoryBits = hyko::PhysicsLayer3D::World;

    const hyko::EntityId target = scene.CreateEntity("Target");
    const hyko::EntityId camera = AddFollowCamera(scene, target);
    hyko::Camera3DControllerComponent& ctrl = *scene.Find(camera)->camera3D;
    ctrl.distance = 6.0f;
    ctrl.collisionPullback = true;
    ctrl.collisionRadius = 0.2f;
    world.Step(scene, 1.0f / 60.0f, nullptr);

    hyko::ResourceManager resources;
    scene.Update(1.0f / 60.0f, resources, {}, nullptr, nullptr, nullptr, &world);
    const glm::vec3 position = scene.GetWorldTransform(camera).position;
    if (!(position.z < 4.0f)) {
        std::cerr << "pullback z " << position.z << '\n';
    }
    CHECK(Near(position.x, 0.0f) && Near(position.y, 0.0f));
    CHECK(position.z > 0.3f && position.z < 4.0f);
}

void CheckCamera3DRoundTrip() {
    hyko::Scene scene;
    const hyko::EntityId target = scene.CreateEntity("Target");
    const hyko::EntityId camera = AddFollowCamera(scene, target);
    hyko::Camera3DControllerComponent& ctrl = *scene.Find(camera)->camera3D;
    ctrl.mode = hyko::Camera3DMode::FirstPerson;
    ctrl.eyeOffset = glm::vec3(0.0f, 2.0f, 0.25f);
    ctrl.yawDegrees = 40.0f;
    ctrl.distance = 7.5f;
    ctrl.collisionPullback = false;
    ctrl.mouseSensitivity = 0.4f;

    const std::filesystem::path file = std::filesystem::temp_directory_path() / "hyko_camera3d_test.hyko";
    glm::vec4 clearColor(0.1f, 0.1f, 0.1f, 1.0f);
    CHECK(hyko::SaveScene(scene, file, {}, clearColor));
    hyko::Scene loaded;
    glm::vec4 loadedClear(0.0f);
    CHECK(hyko::LoadScene(loaded, file, {}, loadedClear));
    CHECK(loaded == scene);
    const hyko::Camera3DControllerComponent* saved = &loaded.Find(camera)->camera3D.value();
    CHECK(saved->mode == hyko::Camera3DMode::FirstPerson);
    CHECK(saved->target == target);
    CHECK(Near(saved->eyeOffset.y, 2.0f) && Near(saved->eyeOffset.z, 0.25f));
    CHECK(Near(saved->yawDegrees, 40.0f));
    CHECK(Near(saved->distance, 7.5f));
    CHECK(!saved->collisionPullback);
    std::error_code ec;
    std::filesystem::remove(file, ec);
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
    CheckCamera2DFollowAndDeadzone();
    CheckCamera2DBoundsClamping();
    CheckCamera2DShakeAndPixelPerfect();
    CheckLighting2DRoundTrip();
    CheckCamera3DPlacement();
    CheckCamera3DDamping();
    CheckCamera3DFirstPerson();
    CheckCamera3DShake();
    CheckCamera3DPullback();
    CheckCamera3DRoundTrip();

    if (g_Failures != 0) {
        std::cerr << g_Failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "ok\n";
    return 0;
}
