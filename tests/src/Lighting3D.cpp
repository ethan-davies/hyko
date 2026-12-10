#include "hyko/Camera.h"
#include "hyko/Frustum.h"
#include "hyko/Mesh.h"
#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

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

void CheckTangents() {
    hyko::MeshData mesh;
    const auto add = [&](const glm::vec3& position, const glm::vec3& normal, const glm::vec2& uv) {
        hyko::MeshVertex vertex;
        vertex.position = position;
        vertex.normal = normal;
        vertex.uv = uv;
        mesh.vertices.push_back(vertex);
    };
    const glm::vec3 normal(0.0f, 0.0f, 1.0f);
    add({0.0f, 0.0f, 0.0f}, normal, {0.0f, 0.0f});
    add({1.0f, 0.0f, 0.0f}, normal, {1.0f, 0.0f});
    add({1.0f, 1.0f, 0.0f}, normal, {1.0f, 1.0f});
    add({0.0f, 1.0f, 0.0f}, normal, {0.0f, 1.0f});
    mesh.indices = {0, 1, 2, 0, 2, 3};
    mesh.GenerateTangents();
    for (const hyko::MeshVertex& vertex : mesh.vertices) {
        CHECK(Near(vertex.tangent.x, 1.0f));
        CHECK(Near(vertex.tangent.y, 0.0f));
        CHECK(Near(vertex.tangent.z, 0.0f));
        CHECK(vertex.tangent.w > 0.0f);
    }
}

void CheckFrustum() {
    hyko::Camera camera;
    camera.SetViewport(256, 256);
    camera.SetProjection(hyko::ProjectionMode::Perspective);
    camera.SetFovYDegrees(60.0f);
    camera.SetClipPlanes(0.1f, 100.0f);
    camera.SetPosition(glm::vec3(0.0f));
    camera.SetRotation(glm::quat(1.0f, 0.0f, 0.0f, 0.0f));

    const hyko::Frustum frustum = hyko::Frustum::FromViewProjection(camera.ViewProjection());
    const hyko::Aabb3 inside{{-0.4f, -0.4f, -6.0f}, {0.4f, 0.4f, -4.0f}};
    const hyko::Aabb3 behind{{-0.4f, -0.4f, 4.0f}, {0.4f, 0.4f, 6.0f}};
    CHECK(frustum.Intersects(inside));
    CHECK(frustum.Intersects(hyko::BoundingSphere(inside)));
    CHECK(!frustum.Intersects(behind));
    CHECK(!frustum.Intersects(hyko::BoundingSphere(behind)));

    const hyko::Aabb3 aside{{20.0f, -0.2f, -3.0f}, {22.0f, 0.2f, -2.0f}};
    CHECK(!frustum.Intersects(aside));
}

void CheckCascades() {
    float splits[4] = {};
    hyko::CascadeSplitDistances(0.1f, 100.0f, 4, 0.5f, splits);
    CHECK(splits[0] > 0.1f);
    CHECK(splits[0] < splits[1]);
    CHECK(splits[1] < splits[2]);
    CHECK(splits[2] < splits[3]);
    CHECK(Near(splits[3], 100.0f));
    CHECK(splits[2] < 100.0f);

    hyko::Camera camera;
    camera.SetViewport(256, 256);
    camera.SetProjection(hyko::ProjectionMode::Perspective);
    camera.SetFovYDegrees(60.0f);
    camera.SetClipPlanes(0.1f, 100.0f);
    camera.SetPosition(glm::vec3(0.0f, 2.0f, 6.0f));
    camera.SetRotation(glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
    glm::vec3 corners[8];
    camera.FrustumCorners(corners);
    hyko::DirectionalCascade cascades[4];
    hyko::BuildDirectionalCascades(corners, camera.NearClip(), camera.FarClip(), glm::vec3(0.0f, -1.0f, 0.0f), 4, 1024.0f, 0.5f, cascades);
    CHECK(cascades[0].splitFar > camera.NearClip());
    CHECK(cascades[0].splitFar < cascades[1].splitFar);
    CHECK(cascades[1].splitFar < cascades[2].splitFar);
    CHECK(cascades[2].splitFar < cascades[3].splitFar);
    CHECK(Near(cascades[3].splitFar, camera.FarClip()));

    const glm::vec3 sample = corners[0] * 0.98f + corners[4] * 0.02f;
    const glm::vec4 clip = cascades[0].viewProjection * glm::vec4(sample, 1.0f);
    CHECK(std::abs(clip.w) > 1.0e-4f);
    const glm::vec3 ndc = glm::vec3(clip) / clip.w;
    CHECK(ndc.x >= -1.05f && ndc.x <= 1.05f);
    CHECK(ndc.y >= -1.05f && ndc.y <= 1.05f);
    CHECK(ndc.z >= -1.05f && ndc.z <= 1.05f);
}

void CheckSort() {
    std::vector<hyko::DrawOrder> items = {
        {false, 5.0f, 2},
        {true, 2.0f, 3},
        {false, 1.0f, 1},
        {true, 8.0f, 4},
        {false, 5.0f, 0},
    };
    std::sort(items.begin(), items.end(), hyko::DrawPrecedes);
    CHECK(!items[0].transparent && items[0].id == 1);
    CHECK(!items[1].transparent && items[1].id == 0);
    CHECK(!items[2].transparent && items[2].id == 2);
    CHECK(items[3].transparent && items[3].id == 4);
    CHECK(items[4].transparent && items[4].id == 3);
}

void CheckSceneRoundTrip() {
    hyko::Scene scene;
    const hyko::EntityId prop = scene.CreateEntity("Prop");
    const hyko::EntityId light = scene.CreateEntity("Sun");
    const hyko::EntityId sky = scene.CreateEntity("Sky");
    CHECK(scene.AddComponent(prop, hyko::ComponentType::Material));
    CHECK(scene.AddComponent(light, hyko::ComponentType::Light3D));
    CHECK(scene.AddComponent(sky, hyko::ComponentType::Skybox));
    hyko::Entity* propEntity = scene.Find(prop);
    hyko::Entity* lightEntity = scene.Find(light);
    hyko::Entity* skyEntity = scene.Find(sky);
    CHECK(propEntity != nullptr && lightEntity != nullptr && skyEntity != nullptr);
    if (propEntity == nullptr || lightEntity == nullptr || skyEntity == nullptr || !propEntity->material ||
        !lightEntity->light3D || !skyEntity->skybox) {
        return;
    }
    propEntity->material->normalPath = "textures/hero_n.png";
    propEntity->material->metallicRoughnessPath = "textures/hero_mr.png";
    propEntity->material->aoPath = "textures/hero_ao.png";
    propEntity->material->emissivePath = "textures/hero_e.png";
    propEntity->material->albedo.a = 0.4f;
    lightEntity->light3D->type = hyko::Light3DType::Spot;
    lightEntity->light3D->color = glm::vec3(0.2f, 0.4f, 0.8f);
    lightEntity->light3D->intensity = 2.5f;
    lightEntity->light3D->range = 12.0f;
    lightEntity->light3D->innerAngleDegrees = 15.0f;
    lightEntity->light3D->outerAngleDegrees = 28.0f;
    lightEntity->light3D->castShadows = false;
    skyEntity->skybox->mode = hyko::SkyboxMode::Hdri;
    skyEntity->skybox->hdriPath = "textures/sky.hdr";
    skyEntity->skybox->exposure = 1.4f;
    skyEntity->skybox->sunSize = 0.05f;
    skyEntity->skybox->ibl = false;
    skyEntity->skybox->zenith = glm::vec3(0.1f, 0.2f, 0.3f);

    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko-lighting-roundtrip.hyko";
    CHECK(hyko::SaveScene(scene, path, {}, glm::vec4(0.0f)));
    hyko::Scene loaded;
    glm::vec4 color(0.0f);
    hyko::SceneAssetLookup lookup;
    lookup.pathFromId = [](std::string_view) { return std::filesystem::path("resolved/sky.hdr"); };
    CHECK(hyko::LoadScene(loaded, path, lookup, color));
    const hyko::Entity* savedProp = loaded.Find(prop);
    const hyko::Entity* savedLight = loaded.Find(light);
    const hyko::Entity* savedSky = loaded.Find(sky);
    CHECK(savedProp != nullptr && savedProp->material);
    CHECK(savedLight != nullptr && savedLight->light3D);
    CHECK(savedSky != nullptr && savedSky->skybox);
    if (savedProp != nullptr && savedProp->material) {
        CHECK(savedProp->material->normalPath == "textures/hero_n.png");
        CHECK(savedProp->material->metallicRoughnessPath == "textures/hero_mr.png");
        CHECK(savedProp->material->aoPath == "textures/hero_ao.png");
        CHECK(savedProp->material->emissivePath == "textures/hero_e.png");
        CHECK(Near(savedProp->material->albedo.a, 0.4f));
    }
    if (savedLight != nullptr && savedLight->light3D) {
        CHECK(savedLight->light3D->type == hyko::Light3DType::Spot);
        CHECK(Near(savedLight->light3D->color.y, 0.4f));
        CHECK(Near(savedLight->light3D->intensity, 2.5f));
        CHECK(Near(savedLight->light3D->range, 12.0f));
        CHECK(Near(savedLight->light3D->innerAngleDegrees, 15.0f));
        CHECK(Near(savedLight->light3D->outerAngleDegrees, 28.0f));
        CHECK(!savedLight->light3D->castShadows);
    }
    if (savedSky != nullptr && savedSky->skybox) {
        CHECK(savedSky->skybox->mode == hyko::SkyboxMode::Hdri);
        CHECK(savedSky->skybox->hdriPath == "textures/sky.hdr");
        CHECK(savedSky->skybox->resolvedHdri == std::filesystem::path("resolved/sky.hdr"));
        CHECK(Near(savedSky->skybox->exposure, 1.4f));
        CHECK(Near(savedSky->skybox->sunSize, 0.05f));
        CHECK(!savedSky->skybox->ibl);
        CHECK(Near(savedSky->skybox->zenith.z, 0.3f));
    }
    std::filesystem::remove(path);

    const std::filesystem::path legacyPath = std::filesystem::temp_directory_path() / "hyko-lighting-legacy.hyko";
    CHECK(WriteText(
        legacyPath,
        R"({
  "version": 3,
  "nextId": 2,
  "clearColor": [0.1, 0.1, 0.1, 1.0],
  "entities": [{"id": 1, "name": "Old", "transform": {"position": [0.0, 0.0, 0.0], "rotation": [0.0, 0.0, 0.0, 1.0], "scale": [1.0, 1.0, 1.0]}, "material": {"albedo": [1.0, 1.0, 1.0, 1.0], "metallic": 0.0, "roughness": 0.5}}]
})"));
    hyko::Scene legacy;
    CHECK(hyko::LoadScene(legacy, legacyPath, {}, color));
    const hyko::Entity* old = legacy.Find(1);
    CHECK(old != nullptr && old->material && !old->light3D && !old->skybox);
    if (old != nullptr && old->material) {
        CHECK(old->material->normalPath.empty());
        CHECK(old->material->normalTexture.IsNull());
    }
    std::filesystem::remove(legacyPath);
}

}  // namespace

int main() {
    CheckTangents();
    CheckFrustum();
    CheckCascades();
    CheckSort();
    CheckSceneRoundTrip();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " failure(s)\n";
        return 1;
    }
    std::cout << "lighting3d ok\n";
    return 0;
}
