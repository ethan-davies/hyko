#include "hyko/ResourceManager.h"
#include "hyko/Scene.h"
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

hyko::EntityId MakeActor(hyko::Scene& scene) {
    const hyko::EntityId id = scene.CreateEntity("Actor");
    CHECK(scene.AddComponent(id, hyko::ComponentType::Sprite));
    CHECK(scene.AddComponent(id, hyko::ComponentType::Animator));
    hyko::AnimatorComponent& animator = *scene.Find(id)->animator;
    animator.entry = "Idle";
    animator.states.clear();

    hyko::AnimatorState idle;
    idle.name = "Idle";
    idle.clip = "idle";
    hyko::AnimatorTransition toRun;
    toRun.to = "Run";
    toRun.conditions.push_back(hyko::AnimatorCondition{"speed", hyko::AnimatorCompare::Greater, 0.1f});
    idle.transitions.push_back(std::move(toRun));
    hyko::AnimatorTransition toJump;
    toJump.to = "Jump";
    toJump.conditions.push_back(hyko::AnimatorCondition{"jump", hyko::AnimatorCompare::True, 0.0f});
    idle.transitions.push_back(std::move(toJump));
    animator.states.push_back(std::move(idle));

    hyko::AnimatorState run;
    run.name = "Run";
    run.clip = "run";
    hyko::AnimatorTransition toIdle;
    toIdle.to = "Idle";
    toIdle.conditions.push_back(hyko::AnimatorCondition{"grounded", hyko::AnimatorCompare::False, 0.0f});
    run.transitions.push_back(std::move(toIdle));
    animator.states.push_back(std::move(run));

    hyko::AnimatorState jump;
    jump.name = "Jump";
    jump.clip = "jump";
    animator.states.push_back(std::move(jump));

    animator.parameters.clear();
    animator.parameters.push_back(hyko::AnimatorParameter{"speed", hyko::AnimatorParamType::Float, false, 0.0f, false});
    animator.parameters.push_back(hyko::AnimatorParameter{"grounded", hyko::AnimatorParamType::Bool, true, 0.0f, false});
    animator.parameters.push_back(hyko::AnimatorParameter{"jump", hyko::AnimatorParamType::Trigger, false, 0.0f, false});
    return id;
}

hyko::AnimatorParameter* Param(hyko::Scene& scene, hyko::EntityId id, const char* name) {
    for (hyko::AnimatorParameter& parameter : scene.Find(id)->animator->parameters) {
        if (parameter.name == name) {
            return &parameter;
        }
    }
    return nullptr;
}

void CheckTransitions() {
    hyko::ResourceManager resources;
    hyko::Scene scene;
    const hyko::EntityId id = MakeActor(scene);
    scene.Update(0.016f, resources);

    hyko::Entity* entity = scene.Find(id);
    CHECK(entity->animator->current == "Idle");
    CHECK(entity->sprite->animation == "idle");
    CHECK(entity->sprite->frame == 0);

    Param(scene, id, "speed")->number = 1.0f;
    scene.Update(0.016f, resources);
    CHECK(scene.Find(id)->animator->current == "Run");
    CHECK(scene.Find(id)->sprite->animation == "run");

    Param(scene, id, "grounded")->boolean = false;
    scene.Update(0.016f, resources);
    CHECK(scene.Find(id)->animator->current == "Idle");
    CHECK(scene.Find(id)->sprite->animation == "idle");

    Param(scene, id, "speed")->number = 0.0f;
    Param(scene, id, "jump")->trigger = true;
    scene.Update(0.016f, resources);
    CHECK(scene.Find(id)->animator->current == "Jump");
    CHECK(scene.Find(id)->sprite->animation == "jump");
    CHECK(!Param(scene, id, "jump")->trigger);
}

void CheckRoundTrip() {
    hyko::Scene scene;
    const hyko::EntityId id = MakeActor(scene);
    Param(scene, id, "speed")->number = 2.0f;
    scene.Find(id)->animator->current = "Run";

    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko-animator.hyko";
    hyko::SceneAssetLookup lookup;
    const glm::vec4 color(0.1f, 0.2f, 0.3f, 1.0f);
    CHECK(hyko::SaveScene(scene, path, lookup, color));

    hyko::Scene loaded;
    glm::vec4 loadedColor(0.0f);
    CHECK(hyko::LoadScene(loaded, path, lookup, loadedColor));
    const hyko::Entity* entity = loaded.Find(id);
    CHECK(entity != nullptr && entity->animator);
    CHECK(entity->animator->entry == "Idle");
    CHECK(entity->animator->current.empty());
    CHECK(entity->animator->states.size() == 3);
    CHECK(entity->animator->states[1].clip == "run");
    CHECK(entity->animator->parameters.size() == 3);
    CHECK(entity->animator->parameters[0].number == 2.0f);
    CHECK(!entity->animator->parameters[2].trigger);
    std::filesystem::remove(path);
}

}  // namespace

int main() {
    CheckTransitions();
    CheckRoundTrip();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " animator checks failed\n";
        return 1;
    }
    std::cout << "animator ok\n";
    return 0;
}
