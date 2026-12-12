#include "hyko/Navigation2D.h"
#include "hyko/Scene.h"

#include <cmath>
#include <iostream>
#include <unordered_map>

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

hyko::TilemapComponent MakeOpenMap(int columns, int rows) {
    hyko::TilemapComponent map;
    map.Resize(columns, rows);
    map.tileSize = 1.0f;
    return map;
}

void CheckCorridor() {
    hyko::TilemapComponent map = MakeOpenMap(5, 3);
    // Wall down the middle with a gap.
    map.Set(2, 0, 1);
    map.Set(2, 2, 1);

    hyko::NavGrid2D grid;
    grid.Build(map, glm::vec2(0.0f), 1.0f, 1.0f);
    CHECK(grid.Walkable(0, 1));
    CHECK(!grid.Walkable(2, 0));
    CHECK(grid.Walkable(2, 1));

    const std::vector<glm::vec2> path = grid.FindPath(glm::vec2(0.5f, 1.5f), glm::vec2(4.5f, 1.5f));
    CHECK(!path.empty());
    CHECK(path.front().x < 1.0f);
    CHECK(path.back().x > 4.0f);
}

void CheckCornerCut() {
    hyko::TilemapComponent map = MakeOpenMap(3, 3);
    map.Set(1, 0, 1);
    map.Set(0, 1, 1);

    hyko::NavGrid2D grid;
    grid.Build(map, glm::vec2(0.0f), 1.0f, 1.0f);

    hyko::NavPathOptions2D options;
    options.allowDiagonal = true;
    options.cornerCutPrevention = true;
    // From (0,0) to (1,1) — diagonal would cut the corner through two solids.
    const std::vector<glm::vec2> blocked = grid.FindPath(glm::vec2(0.5f, 0.5f), glm::vec2(1.5f, 1.5f), options);
    CHECK(blocked.empty());

    options.cornerCutPrevention = false;
    const std::vector<glm::vec2> allowed = grid.FindPath(glm::vec2(0.5f, 0.5f), glm::vec2(1.5f, 1.5f), options);
    CHECK(!allowed.empty());
}

void CheckTerrainCosts() {
    hyko::TilemapComponent map = MakeOpenMap(5, 1);
    map.terrain.assign(5, -1);
    map.SetTerrainAt(1, 0, 0);
    map.SetTerrainAt(2, 0, 0);
    map.SetTerrainAt(3, 0, 0);

    hyko::NavGrid2D grid;
    grid.Build(map, glm::vec2(0.0f), 1.0f, 1.0f);

    hyko::NavPathOptions2D cheap;
    cheap.allowDiagonal = false;
    cheap.terrainCosts[0] = 1.0f;
    const std::vector<glm::vec2> direct = grid.FindPath(glm::vec2(0.5f, 0.5f), glm::vec2(4.5f, 0.5f), cheap);
    CHECK(direct.size() == 5);

    hyko::TilemapComponent tall = MakeOpenMap(5, 3);
    tall.terrain.assign(15, -1);
    // Expensive middle row corridor; cheap detour via y=2.
    for (int x = 1; x <= 3; ++x) {
        tall.SetTerrainAt(x, 1, 1);
        tall.SetTerrainAt(x, 2, 0);
    }
    hyko::NavGrid2D detourGrid;
    detourGrid.Build(tall, glm::vec2(0.0f), 1.0f, 1.0f);
    hyko::NavPathOptions2D costly;
    costly.allowDiagonal = false;
    costly.terrainCosts[0] = 1.0f;
    costly.terrainCosts[1] = 50.0f;
    const std::vector<glm::vec2> detour =
        detourGrid.FindPath(glm::vec2(0.5f, 1.5f), glm::vec2(4.5f, 1.5f), costly);
    CHECK(!detour.empty());
    bool usedCheapLane = false;
    for (const glm::vec2& point : detour) {
        if (point.y > 2.0f) {
            usedCheapLane = true;
            break;
        }
    }
    CHECK(usedCheapLane);
}

void CheckAgentSteering() {
    hyko::Scene scene;
    const hyko::EntityId mapId = scene.CreateEntity("Map");
    CHECK(scene.AddComponent(mapId, hyko::ComponentType::Tilemap));
    hyko::TilemapComponent& map = *scene.Find(mapId)->tilemap;
    map.Resize(6, 1);
    map.tileSize = 1.0f;

    const hyko::EntityId agentId = scene.CreateEntity("Agent");
    CHECK(scene.AddComponent(agentId, hyko::ComponentType::NavAgent2D));
    hyko::Entity* agentEntity = scene.Find(agentId);
    agentEntity->transform->position = glm::vec3(0.5f, 0.5f, 0.0f);
    hyko::NavAgent2DComponent& agent = *agentEntity->navAgent2D;
    agent.speed = 10.0f;
    agent.stoppingDistance = 0.05f;
    agent.tilemapEntity = mapId;
    agent.destination = glm::vec2(5.5f, 0.5f);
    agent.hasDestination = true;
    agent.pathDirty = true;

    for (int i = 0; i < 120; ++i) {
        hyko::UpdateNavigation2D(scene, 1.0f / 60.0f);
    }

    agentEntity = scene.Find(agentId);
    CHECK(agentEntity != nullptr);
    CHECK(!agentEntity->navAgent2D->hasDestination);
    CHECK(std::abs(agentEntity->transform->position.x - 5.5f) < 0.2f);
}

}  // namespace

int main() {
    CheckCorridor();
    CheckCornerCut();
    CheckTerrainCosts();
    CheckAgentSteering();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " failure(s)\n";
        return 1;
    }
    std::cout << "Navigation2D ok\n";
    return 0;
}
