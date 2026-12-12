#include "hyko/Navigation3D.h"
#include "hyko/Scene.h"

#include <glm/geometric.hpp>

#include <cmath>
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

hyko::EntityId AddFloor(hyko::Scene& scene, const glm::vec3& position, const glm::vec3& scale) {
    const hyko::EntityId id = scene.CreateEntity("Floor");
    scene.AddComponent(id, hyko::ComponentType::Mesh);
    scene.AddComponent(id, hyko::ComponentType::MeshCollider3D);
    hyko::Entity* entity = scene.Find(id);
    entity->transform->position = position;
    entity->transform->scale = scale;
    // Plane is a unit quad in XZ — better walkable surface than a thin cube top.
    entity->mesh->primitive = hyko::MeshPrimitive::Plane;
    entity->meshCollider3D->primitive = hyko::MeshPrimitive::Plane;
    return id;
}

hyko::EntityId AddBox(hyko::Scene& scene, const glm::vec3& position, const glm::vec3& scale) {
    const hyko::EntityId id = scene.CreateEntity("Box");
    scene.AddComponent(id, hyko::ComponentType::Mesh);
    scene.AddComponent(id, hyko::ComponentType::MeshCollider3D);
    hyko::Entity* entity = scene.Find(id);
    entity->transform->position = position;
    entity->transform->scale = scale;
    entity->mesh->primitive = hyko::MeshPrimitive::Cube;
    entity->meshCollider3D->primitive = hyko::MeshPrimitive::Cube;
    return id;
}

void CheckBakeAndPath() {
    hyko::Scene scene;
    AddFloor(scene, glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(20.0f, 1.0f, 20.0f));
    // Tall wall blocking the direct path through the origin.
    AddBox(scene, glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(1.0f, 2.0f, 8.0f));

    hyko::Navigation3D nav;
    hyko::NavMeshBakeSettings settings;
    settings.agentRadius = 0.3f;
    settings.agentHeight = 1.8f;
    settings.cellSize = 0.2f;
    settings.cellHeight = 0.2f;
    settings.stepHeight = 0.4f;
    CHECK(nav.Bake(scene, settings));
    CHECK(nav.HasMesh());

    const std::vector<glm::vec3> path = nav.FindPath(glm::vec3(-6.0f, 0.2f, 0.0f), glm::vec3(6.0f, 0.2f, 0.0f));
    CHECK(!path.empty());
    if (!path.empty()) {
        CHECK(path.front().x < -2.0f);
        CHECK(path.back().x > 2.0f);
    }

    // Path should detour around the wall (go around in Z).
    bool detoured = false;
    for (const glm::vec3& point : path) {
        if (std::abs(point.z) > 0.75f) {
            detoured = true;
            break;
        }
    }
    CHECK(detoured);
}

hyko::NavMeshBakeSettings TestBakeSettings() {
    hyko::NavMeshBakeSettings settings;
    settings.agentRadius = 0.25f;
    settings.agentHeight = 1.6f;
    settings.cellSize = 0.2f;
    settings.cellHeight = 0.2f;
    settings.stepHeight = 0.4f;
    return settings;
}

void CheckSaveLoad() {
    hyko::Scene scene;
    AddFloor(scene, glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(12.0f, 1.0f, 12.0f));

    hyko::Navigation3D nav;
    CHECK(nav.Bake(scene, TestBakeSettings()));

    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko_nav_test.navmesh";
    CHECK(nav.Save(path));

    hyko::Navigation3D loaded;
    CHECK(loaded.Load(path));
    CHECK(loaded.HasMesh());
    const std::vector<glm::vec3> pathPoints =
        loaded.FindPath(glm::vec3(-2.0f, 0.2f, -2.0f), glm::vec3(2.0f, 0.2f, 2.0f));
    CHECK(!pathPoints.empty());

    std::error_code error;
    std::filesystem::remove(path, error);
}

void CheckAgentMoves() {
    hyko::Scene scene;
    AddFloor(scene, glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(12.0f, 1.0f, 12.0f));

    hyko::Navigation3D nav;
    CHECK(nav.Bake(scene, TestBakeSettings()));

    const hyko::EntityId agentId = scene.CreateEntity("Agent");
    CHECK(scene.AddComponent(agentId, hyko::ComponentType::NavAgent3D));
    hyko::Entity* agent = scene.Find(agentId);
    agent->transform->position = glm::vec3(-2.0f, 0.2f, -2.0f);
    agent->navAgent3D->speed = 6.0f;
    agent->navAgent3D->destination = glm::vec3(2.0f, 0.2f, 2.0f);
    agent->navAgent3D->hasDestination = true;

    const glm::vec3 start = agent->transform->position;
    for (int i = 0; i < 180; ++i) {
        nav.Update(scene, 1.0f / 60.0f);
    }
    agent = scene.Find(agentId);
    CHECK(agent != nullptr);
    CHECK(glm::distance(agent->transform->position, start) > 1.0f);
}

void CheckOffMeshLink() {
    hyko::Scene scene;
    AddFloor(scene, glm::vec3(-4.0f, 0.0f, 0.0f), glm::vec3(3.0f, 1.0f, 3.0f));
    AddFloor(scene, glm::vec3(4.0f, 0.0f, 0.0f), glm::vec3(3.0f, 1.0f, 3.0f));

    const hyko::EntityId linkId = scene.CreateEntity("Link");
    CHECK(scene.AddComponent(linkId, hyko::ComponentType::OffMeshLink3D));
    hyko::Entity* link = scene.Find(linkId);
    link->transform->position = glm::vec3(0.0f);
    link->offMeshLink3D->startOffset = glm::vec3(-2.5f, 0.2f, 0.0f);
    link->offMeshLink3D->endOffset = glm::vec3(2.5f, 0.2f, 0.0f);
    link->offMeshLink3D->radius = 0.4f;
    link->offMeshLink3D->bidirectional = true;

    hyko::Navigation3D nav;
    CHECK(nav.Bake(scene, TestBakeSettings()));
    const std::vector<glm::vec3> path =
        nav.FindPath(glm::vec3(-4.0f, 0.2f, 0.0f), glm::vec3(4.0f, 0.2f, 0.0f));
    CHECK(!path.empty());
}

}  // namespace

int main() {
    CheckBakeAndPath();
    CheckSaveLoad();
    CheckAgentMoves();
    CheckOffMeshLink();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " failure(s)\n";
        return 1;
    }
    std::cout << "Navigation3D ok\n";
    return 0;
}
