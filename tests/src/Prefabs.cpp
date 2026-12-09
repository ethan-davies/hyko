#include "hyko/Prefab.h"
#include "hyko/SceneSerializer.h"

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

const hyko::ScriptField* FindField(const hyko::ScriptComponent& script, const char* name) {
    for (const hyko::ScriptField& field : script.fields) {
        if (field.name == name) {
            return &field;
        }
    }
    return nullptr;
}

void CheckPrefab() {
    hyko::Scene scene;
    const hyko::EntityId parent = scene.CreateEntity("Parent");
    const hyko::EntityId child = scene.CreateEntity("Child", parent);
    scene.Find(parent)->transform->position = glm::vec3(10.0f, 20.0f, 0.0f);
    scene.Find(child)->transform->position = glm::vec3(1.0f, 0.0f, 0.0f);

    hyko::ScriptComponent script;
    script.behavior = "Spin";
    hyko::ScriptField speed;
    speed.name = "speed";
    speed.type = hyko::ScriptFieldType::Float;
    speed.number = 3.5f;
    hyko::ScriptField target;
    target.name = "target";
    target.type = hyko::ScriptFieldType::Entity;
    target.entity = child;
    script.fields.push_back(speed);
    script.fields.push_back(target);
    CHECK(scene.AddScript(parent, script));
    CHECK(!scene.AddScript(parent, script));

    const std::filesystem::path directory = std::filesystem::temp_directory_path() / "hyko_prefab_test";
    std::error_code error;
    std::filesystem::remove_all(directory, error);
    std::filesystem::create_directories(directory, error);
    const std::filesystem::path prefab = directory / "player.prefab";
    const std::filesystem::path scenePath = directory / "scene.hyko";
    CHECK(hyko::SavePrefab(scene, parent, prefab, {}));

    const glm::vec4 clear{0.1f, 0.2f, 0.3f, 1.0f};
    CHECK(hyko::SaveScene(scene, scenePath, {}, clear));
    hyko::Scene loaded;
    glm::vec4 loadedClear{0.0f};
    CHECK(hyko::LoadScene(loaded, scenePath, {}, loadedClear));
    const hyko::Entity* loadedParent = loaded.Find(parent);
    CHECK(loadedParent != nullptr);
    CHECK(loadedParent->scripts.size() == 1);
    CHECK(loadedParent->scripts[0].behavior == "Spin");
    const hyko::ScriptField* loadedSpeed = FindField(loadedParent->scripts[0], "speed");
    CHECK(loadedSpeed != nullptr && loadedSpeed->number == 3.5f);

    hyko::Scene spawned;
    const hyko::EntityId occupant = spawned.CreateEntity("Occupant");
    const hyko::EntityId root = hyko::InstantiatePrefab(spawned, prefab, {}, {5.0f, 6.0f});
    CHECK(root != hyko::kNullEntity);
    CHECK(root != occupant);
    CHECK(spawned.Find(occupant) != nullptr);
    const hyko::Entity* spawnedRoot = spawned.Find(root);
    CHECK(spawnedRoot != nullptr);
    CHECK(spawnedRoot->name == "Parent");
    CHECK(spawnedRoot->transform.has_value());
    CHECK(spawnedRoot->transform->position.x == 5.0f);
    CHECK(spawnedRoot->transform->position.y == 6.0f);
    const std::vector<hyko::EntityId> children = spawned.Children(root);
    CHECK(children.size() == 1);
    const hyko::Entity* spawnedChild = spawned.Find(children[0]);
    CHECK(spawnedChild != nullptr);
    CHECK(spawnedChild->name == "Child");
    CHECK(spawnedChild->parent == root);
    CHECK(spawnedChild->transform->position.x == 1.0f);
    CHECK(spawnedChild->transform->position.y == 0.0f);
    CHECK(spawnedRoot->scripts.size() == 1);
    const hyko::ScriptField* spawnedSpeed = FindField(spawnedRoot->scripts[0], "speed");
    const hyko::ScriptField* spawnedTarget = FindField(spawnedRoot->scripts[0], "target");
    CHECK(spawnedSpeed != nullptr && spawnedSpeed->number == 3.5f);
    CHECK(spawnedTarget != nullptr && spawnedTarget->entity == children[0]);

    std::filesystem::remove_all(directory, error);
}

}  // namespace

int main() {
    CheckPrefab();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " prefab checks failed\n";
        return 1;
    }
    std::cout << "prefab checks passed\n";
    return 0;
}
