#include "hyko/Prefab.h"
#include "hyko/SceneSerializer.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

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

hyko::EntityId ChildNamed(const hyko::Scene& scene, hyko::EntityId parent, const char* name) {
    for (hyko::EntityId child : scene.Children(parent)) {
        const hyko::Entity* entity = scene.Find(child);
        if (entity != nullptr && entity->name == name) {
            return child;
        }
    }
    return hyko::kNullEntity;
}

const hyko::ScriptField* Field(const hyko::Entity* entity, const char* behavior, const char* name) {
    if (entity == nullptr) {
        return nullptr;
    }
    for (const hyko::ScriptComponent& script : entity->scripts) {
        if (script.behavior != behavior) {
            continue;
        }
        return FindField(script, name);
    }
    return nullptr;
}

void SetSpeed(hyko::Entity* entity, float speed) {
    hyko::ScriptField* field = nullptr;
    for (hyko::ScriptComponent& script : entity->scripts) {
        if (script.behavior == "Patrol") {
            for (hyko::ScriptField& item : script.fields) {
                if (item.name == "speed") {
                    field = &item;
                }
            }
        }
    }
    CHECK(field != nullptr);
    if (field != nullptr) {
        field->number = speed;
    }
}

hyko::ScriptComponent Patrol(float speed) {
    hyko::ScriptComponent script;
    script.behavior = "Patrol";
    hyko::ScriptField field;
    field.name = "speed";
    field.type = hyko::ScriptFieldType::Float;
    field.number = speed;
    script.fields.push_back(field);
    return script;
}

void CheckStableIds() {
    hyko::Scene scene;
    const hyko::EntityId root = scene.CreateEntity("Root");
    const hyko::EntityId child = scene.CreateEntity("Child", root);
    scene.Find(root)->mesh = hyko::MeshComponent{};
    scene.Find(root)->mesh->meshPath = "models/crate.glb";
    scene.Find(root)->mesh->primitive = hyko::MeshPrimitive::Sphere;

    const std::filesystem::path directory = std::filesystem::temp_directory_path() / "hyko_prefab_ids";
    std::error_code error;
    std::filesystem::remove_all(directory, error);
    std::filesystem::create_directories(directory, error);
    const std::filesystem::path prefab = directory / "root.prefab";
    CHECK(hyko::SavePrefab(scene, root, prefab, {}));
    const hyko::EntityId firstChildId = scene.Find(child)->prefab.localId;
    CHECK(firstChildId != hyko::kNullEntity);
    CHECK(scene.Find(root)->prefab.asset == prefab.generic_string());

    scene.CreateEntity("Extra", root);
    CHECK(hyko::SavePrefab(scene, root, prefab, {}));
    CHECK(scene.Find(child)->prefab.localId == firstChildId);
    const hyko::EntityId extra = ChildNamed(scene, root, "Extra");
    CHECK(extra != hyko::kNullEntity);
    CHECK(scene.Find(extra)->prefab.localId != hyko::kNullEntity);
    CHECK(scene.Find(extra)->prefab.localId != firstChildId);

    hyko::Scene spawned;
    const hyko::EntityId copy = hyko::InstantiatePrefab(spawned, prefab, {}, {1.0f, 2.0f});
    CHECK(spawned.Find(copy)->mesh.has_value());
    CHECK(spawned.Find(copy)->mesh->meshPath == "models/crate.glb");
    CHECK(spawned.Find(copy)->mesh->primitive == hyko::MeshPrimitive::Sphere);
    CHECK(spawned.Find(copy)->prefab.localId != hyko::kNullEntity);
    std::filesystem::remove_all(directory, error);
}

void CheckOverrides() {
    hyko::Scene scene;
    const hyko::EntityId root = scene.CreateEntity("Enemy");
    scene.CreateEntity("Child", root);
    scene.Find(root)->transform->position = glm::vec3(10.0f, 20.0f, 0.0f);
    scene.Find(root)->sprite = hyko::SpriteComponent{};
    scene.Find(root)->sprite->tint = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f);
    CHECK(scene.AddScript(root, Patrol(1.0f)));

    const std::filesystem::path directory = std::filesystem::temp_directory_path() / "hyko_prefab_overrides";
    std::error_code error;
    std::filesystem::remove_all(directory, error);
    std::filesystem::create_directories(directory, error);
    const std::filesystem::path prefab = directory / "enemy.prefab";
    const std::filesystem::path scenePath = directory / "scene.hyko";
    CHECK(hyko::SavePrefab(scene, root, prefab, {}));

    hyko::Scene spawned;
    const hyko::EntityId first = hyko::InstantiatePrefab(spawned, prefab, {}, {5.0f, 6.0f});
    const hyko::EntityId second = hyko::InstantiatePrefab(spawned, prefab, {}, {8.0f, 9.0f});
    spawned.Find(first)->sprite->tint = glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);
    SetSpeed(spawned.Find(first), 9.0f);
    spawned.Find(second)->sprite->tint = glm::vec4(0.0f, 0.0f, 1.0f, 1.0f);

    CHECK(hyko::SaveScene(spawned, scenePath, {}, glm::vec4(0.0f)));
    std::ifstream prefabFile(prefab);
    std::stringstream buffer;
    buffer << prefabFile.rdbuf();
    prefabFile.close();
    std::string text = buffer.str();
    const std::string childName = "\"name\": \"Child\"";
    const std::size_t nameAt = text.find(childName);
    CHECK(nameAt != std::string::npos);
    if (nameAt != std::string::npos) {
        text.replace(nameAt, childName.size(), "\"name\": \"Renamed\"");
    }
    std::ofstream rewritten(prefab, std::ios::binary | std::ios::trunc);
    rewritten << text;
    rewritten.close();

    hyko::Scene loaded;
    glm::vec4 clear{0.0f};
    CHECK(hyko::LoadScene(loaded, scenePath, {}, clear));
    const hyko::Entity* loadedFirst = loaded.Find(first);
    CHECK(loadedFirst != nullptr);
    CHECK(loadedFirst->prefab.asset == prefab.generic_string());
    CHECK(loadedFirst->sprite->tint.x == 1.0f);
    CHECK(loadedFirst->sprite->tint.y == 0.0f);
    CHECK(Field(loadedFirst, "Patrol", "speed") != nullptr);
    CHECK(Field(loadedFirst, "Patrol", "speed")->number == 9.0f);
    CHECK(loadedFirst->transform->position.x == 5.0f);
    CHECK(loadedFirst->transform->position.y == 6.0f);
    CHECK(ChildNamed(loaded, first, "Renamed") != hyko::kNullEntity);
    const hyko::Entity* loadedSecond = loaded.Find(second);
    CHECK(loadedSecond != nullptr);
    CHECK(loadedSecond->sprite->tint.z == 1.0f);
    CHECK(loadedSecond->transform->position.x == 8.0f);

    CHECK(hyko::RevertPrefab(loaded, first, {}));
    const hyko::Entity* reverted = loaded.Find(first);
    CHECK(reverted->sprite->tint.x == 1.0f);
    CHECK(reverted->sprite->tint.y == 1.0f);
    CHECK(Field(reverted, "Patrol", "speed")->number == 1.0f);
    CHECK(reverted->transform->position.x == 10.0f);
    CHECK(reverted->transform->position.y == 20.0f);

    hyko::Scene applyScene;
    const hyko::EntityId applyA = hyko::InstantiatePrefab(applyScene, prefab, {}, {5.0f, 6.0f});
    const hyko::EntityId applyB = hyko::InstantiatePrefab(applyScene, prefab, {}, {8.0f, 9.0f});
    SetSpeed(applyScene.Find(applyA), 4.0f);
    applyScene.Find(applyB)->sprite->tint = glm::vec4(0.0f, 0.0f, 1.0f, 1.0f);
    CHECK(hyko::ApplyPrefab(applyScene, applyA, {}));
    CHECK(applyScene.Find(applyB)->transform->position.x == 8.0f);
    CHECK(applyScene.Find(applyB)->transform->position.y == 9.0f);
    CHECK(applyScene.Find(applyB)->sprite->tint.z == 1.0f);
    CHECK(Field(applyScene.Find(applyB), "Patrol", "speed")->number == 4.0f);
    CHECK(Field(applyScene.Find(applyA), "Patrol", "speed")->number == 4.0f);
    std::filesystem::remove_all(directory, error);
}

void CheckAddedAndRemoved() {
    hyko::Scene scene;
    const hyko::EntityId root = scene.CreateEntity("Root");
    scene.CreateEntity("Old", root);
    const std::filesystem::path directory = std::filesystem::temp_directory_path() / "hyko_prefab_structure";
    std::error_code error;
    std::filesystem::remove_all(directory, error);
    std::filesystem::create_directories(directory, error);
    const std::filesystem::path prefab = directory / "root.prefab";
    CHECK(hyko::SavePrefab(scene, root, prefab, {}));

    hyko::Scene spawned;
    const hyko::EntityId first = hyko::InstantiatePrefab(spawned, prefab, {}, {1.0f, 1.0f});
    const hyko::EntityId second = hyko::InstantiatePrefab(spawned, prefab, {}, {2.0f, 2.0f});
    const hyko::EntityId oldChild = ChildNamed(spawned, first, "Old");
    CHECK(oldChild != hyko::kNullEntity);
    spawned.DestroyEntity(oldChild);
    spawned.CreateEntity("New", second);
    CHECK(hyko::ApplyPrefab(spawned, second, {}));
    CHECK(ChildNamed(spawned, first, "Old") == hyko::kNullEntity);
    CHECK(ChildNamed(spawned, first, "New") != hyko::kNullEntity);
    CHECK(ChildNamed(spawned, second, "New") != hyko::kNullEntity);
    CHECK(spawned.Find(first)->transform->position.x == 1.0f);
    std::filesystem::remove_all(directory, error);
}

void CheckNested() {
    const std::filesystem::path directory = std::filesystem::temp_directory_path() / "hyko_prefab_nested";
    std::error_code error;
    std::filesystem::remove_all(directory, error);
    std::filesystem::create_directories(directory, error);
    const std::filesystem::path gunPath = directory / "gun.prefab";
    const std::filesystem::path enemyPath = directory / "enemy.prefab";

    hyko::Scene gunScene;
    const hyko::EntityId gun = gunScene.CreateEntity("Gun");
    gunScene.CreateEntity("Barrel", gun);
    CHECK(gunScene.AddScript(gun, Patrol(1.0f)));
    CHECK(hyko::SavePrefab(gunScene, gun, gunPath, {}));

    hyko::Scene enemyScene;
    const hyko::EntityId enemy = enemyScene.CreateEntity("Enemy");
    const hyko::EntityId nested = hyko::InstantiatePrefab(enemyScene, gunPath, {}, {1.0f, 2.0f});
    CHECK(enemyScene.Reparent(nested, enemy));
    SetSpeed(enemyScene.Find(nested), 7.0f);
    CHECK(hyko::SavePrefab(enemyScene, enemy, enemyPath, {}));

    std::ifstream enemyFile(enemyPath);
    std::stringstream enemyBuffer;
    enemyBuffer << enemyFile.rdbuf();
    enemyFile.close();
    const std::string enemyText = enemyBuffer.str();
    CHECK(enemyText.find("\"prefab\": \"" + gunPath.generic_string() + "\"") != std::string::npos);
    CHECK(enemyText.find("\"name\": \"Barrel\"") == std::string::npos);

    hyko::Scene standalone;
    const hyko::EntityId standaloneGun = hyko::InstantiatePrefab(standalone, gunPath, {}, {0.0f, 0.0f});
    SetSpeed(standalone.Find(standaloneGun), 3.0f);
    standalone.CreateEntity("Scope", standaloneGun);
    CHECK(hyko::ApplyPrefab(standalone, standaloneGun, {}));

    hyko::Scene spawned;
    const hyko::EntityId spawnedEnemy = hyko::InstantiatePrefab(spawned, enemyPath, {}, {4.0f, 5.0f});
    const hyko::EntityId spawnedGun = ChildNamed(spawned, spawnedEnemy, "Gun");
    CHECK(spawnedGun != hyko::kNullEntity);
    CHECK(spawned.Find(spawnedGun)->prefab.asset == gunPath.generic_string());
    CHECK(Field(spawned.Find(spawnedGun), "Patrol", "speed")->number == 7.0f);
    CHECK(ChildNamed(spawned, spawnedGun, "Barrel") != hyko::kNullEntity);
    CHECK(ChildNamed(spawned, spawnedGun, "Scope") != hyko::kNullEntity);

    hyko::Entity sample;
    hyko::ScriptComponent script = Patrol(0.0f);
    script.fields[0].type = hyko::ScriptFieldType::Entity;
    script.fields[0].entity = 5;
    sample.scripts.push_back(script);
    hyko::RemapEntityReferences(sample, {{5, 9}}, false);
    CHECK(sample.scripts[0].fields[0].entity == 9);
    std::filesystem::remove_all(directory, error);
}

void CheckFieldOverride() {
    hyko::Scene scene;
    const hyko::EntityId root = scene.CreateEntity("Enemy");
    scene.Find(root)->transform->position = glm::vec3(1.0f, 1.0f, 0.0f);
    CHECK(scene.AddScript(root, Patrol(1.0f)));
    const std::filesystem::path directory = std::filesystem::temp_directory_path() / "hyko_prefab_field";
    std::error_code error;
    std::filesystem::remove_all(directory, error);
    std::filesystem::create_directories(directory, error);
    const std::filesystem::path prefab = directory / "enemy.prefab";
    CHECK(hyko::SavePrefab(scene, root, prefab, {}));

    hyko::Scene spawned;
    const hyko::EntityId first = hyko::InstantiatePrefab(spawned, prefab, {}, {5.0f, 6.0f});
    const hyko::EntityId second = hyko::InstantiatePrefab(spawned, prefab, {}, {8.0f, 9.0f});
    SetSpeed(spawned.Find(first), 9.0f);
    hyko::CapturePrefabOverrides(spawned, {});
    const hyko::EntityId localId = spawned.Find(first)->prefab.localId;
    CHECK(hyko::RevertPrefabOverride(spawned, first, localId, "scripts.Patrol.speed", {}));
    CHECK(Field(spawned.Find(first), "Patrol", "speed")->number == 1.0f);
    CHECK(spawned.Find(first)->transform->position.x == 5.0f);
    CHECK(spawned.Find(first)->transform->position.y == 6.0f);

    SetSpeed(spawned.Find(first), 6.0f);
    CHECK(hyko::ApplyPrefabOverride(spawned, first, localId, "scripts.Patrol.speed", {}));
    CHECK(Field(spawned.Find(first), "Patrol", "speed")->number == 6.0f);
    CHECK(Field(spawned.Find(second), "Patrol", "speed")->number == 6.0f);
    CHECK(spawned.Find(second)->transform->position.x == 8.0f);
    CHECK(spawned.Find(second)->transform->position.y == 9.0f);
    std::filesystem::remove_all(directory, error);
}

void CheckLegacyPrefabLink() {
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko-legacy-link.prefab";
    const char* text = R"({
  "version": 1,
  "root": 1,
  "entities": [
    {"id": 1, "name": "Root", "parent": 0},
    {"id": 2, "name": "Child", "parent": 1}
  ]
}
)";
    std::ofstream out(path, std::ios::binary);
    out << text;
    out.close();
    hyko::Scene scene;
    const hyko::EntityId root = hyko::InstantiatePrefab(scene, path, {}, {3.0f, 4.0f});
    CHECK(root != hyko::kNullEntity);
    CHECK(scene.Find(root)->prefab.asset == path.generic_string());
    CHECK(scene.Find(root)->prefab.localId == 1);
    const hyko::EntityId child = ChildNamed(scene, root, "Child");
    CHECK(child != hyko::kNullEntity);
    CHECK(scene.Find(child)->prefab.localId == 2);
    CHECK(scene.Find(root)->transform->position.x == 3.0f);
    std::filesystem::remove(path);
}

}  // namespace

int main() {
    CheckPrefab();
    CheckStableIds();
    CheckOverrides();
    CheckAddedAndRemoved();
    CheckNested();
    CheckFieldOverride();
    CheckLegacyPrefabLink();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " prefab checks failed\n";
        return 1;
    }
    std::cout << "prefab checks passed\n";
    return 0;
}
