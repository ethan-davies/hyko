#include "hyko/ResourceManager.h"
#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"
#include "hyko/SpriteAsset.h"
#include "hyko/Window.h"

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
    CHECK(entity->animator->states[0].loop);
    CHECK(std::abs(entity->animator->states[0].speed - 1.0f) < 1.0e-4f);
    CHECK(std::abs(entity->animator->states[0].transitions[0].blendDuration) < 1.0e-4f);
    std::filesystem::remove(path);

    scene.Find(id)->animator->states[0].loop = false;
    scene.Find(id)->animator->states[0].speed = 2.5f;
    scene.Find(id)->animator->states[0].transitions[0].blendDuration = 0.35f;
    CHECK(hyko::SaveScene(scene, path, lookup, color));
    hyko::Scene authored;
    CHECK(hyko::LoadScene(authored, path, lookup, loadedColor));
    const hyko::AnimatorState& saved = authored.Find(id)->animator->states[0];
    CHECK(!saved.loop);
    CHECK(std::abs(saved.speed - 2.5f) < 1.0e-4f);
    CHECK(std::abs(saved.transitions[0].blendDuration - 0.35f) < 1.0e-4f);
    std::filesystem::remove(path);
}

void CheckCrossfade() {
    hyko::ResourceManager resources;
    hyko::Scene scene;
    const hyko::EntityId id = MakeActor(scene);
    scene.Find(id)->animator->states[0].transitions[0].blendDuration = 0.2f;
    scene.Update(0.016f, resources);
    CHECK(scene.Find(id)->animator->current == "Idle");
    CHECK(scene.Find(id)->sprite->blendAnimation.empty());

    Param(scene, id, "speed")->number = 1.0f;
    scene.Update(0.016f, resources);
    const hyko::Entity* blending = scene.Find(id);
    CHECK(blending->animator->current == "Run");
    CHECK(blending->animator->previous == "idle");
    CHECK(blending->animator->blend > 0.0f && blending->animator->blend < 1.0f);
    CHECK(blending->sprite->animation == "run");
    CHECK(blending->sprite->blendAnimation == "idle");
    CHECK(blending->sprite->blendWeight == blending->animator->blend);

    scene.Update(1.0f, resources);
    const hyko::Entity* settled = scene.Find(id);
    CHECK(settled->animator->current == "Run");
    CHECK(settled->animator->blend >= 1.0f);
    CHECK(settled->sprite->animation == "run");
    CHECK(settled->sprite->blendAnimation.empty());
}

void CheckHoldLastFrame() {
    hyko::Window window(hyko::WindowProps{64, 64, "animator"});
    hyko::ResourceManager resources;
    const hyko::SpriteHandle handle = resources.CreateSprite(4, 4);
    hyko::SpriteAsset* asset = resources.Get(handle);
    CHECK(asset != nullptr);
    if (asset == nullptr) {
        return;
    }
    CHECK(asset->AddFrame());
    CHECK(asset->AddFrame());
    hyko::SpriteClip clip;
    clip.name = "run";
    clip.framesPerSecond = 10.0f;
    clip.frames = {0, 1, 2};
    asset->Clips().push_back(clip);

    hyko::Scene scene;
    const hyko::EntityId id = scene.CreateEntity("Actor");
    CHECK(scene.AddComponent(id, hyko::ComponentType::Sprite));
    CHECK(scene.AddComponent(id, hyko::ComponentType::Animator));
    scene.Find(id)->sprite->asset = handle;
    hyko::AnimatorComponent& animator = *scene.Find(id)->animator;
    animator.entry = "Run";
    animator.states.clear();
    hyko::AnimatorState run;
    run.name = "Run";
    run.clip = "run";
    run.loop = false;
    run.speed = 1.0f;
    animator.states.push_back(std::move(run));

    scene.Update(1.0f, resources);
    CHECK(scene.Find(id)->sprite->animation == "run");
    CHECK(scene.Find(id)->sprite->frame == 2);
    scene.Update(1.0f, resources);
    CHECK(scene.Find(id)->sprite->frame == 2);
}

hyko::SpriteHandle MakeRunClip(hyko::ResourceManager& resources) {
    const hyko::SpriteHandle handle = resources.CreateSprite(4, 4);
    hyko::SpriteAsset* asset = resources.Get(handle);
    CHECK(asset != nullptr);
    if (asset == nullptr) {
        return {};
    }
    CHECK(asset->AddFrame());
    CHECK(asset->AddFrame());
    hyko::SpriteClip clip;
    clip.name = "run";
    clip.framesPerSecond = 10.0f;
    clip.frames = {0, 1, 2};
    asset->Clips().push_back(clip);
    return handle;
}

int CountNamed(const hyko::Scene& scene, const char* name) {
    int count = 0;
    for (const hyko::AnimationNotification& event : scene.AnimationEvents()) {
        if (event.name == name) {
            ++count;
        }
    }
    return count;
}

void CheckExitTime() {
    hyko::Window window(hyko::WindowProps{64, 64, "animator-exit"});
    hyko::ResourceManager resources;
    const hyko::SpriteHandle handle = MakeRunClip(resources);
    CHECK(!handle.IsNull());
    if (handle.IsNull()) {
        return;
    }

    hyko::Scene scene;
    const hyko::EntityId id = scene.CreateEntity("Actor");
    CHECK(scene.AddComponent(id, hyko::ComponentType::Sprite));
    CHECK(scene.AddComponent(id, hyko::ComponentType::Animator));
    scene.Find(id)->sprite->asset = handle;
    hyko::AnimatorComponent& animator = *scene.Find(id)->animator;
    animator.entry = "Run";
    animator.states.clear();
    hyko::AnimatorState run;
    run.name = "Run";
    run.clip = "run";
    run.loop = false;
    hyko::AnimatorTransition done;
    done.to = "Done";
    done.hasExitTime = true;
    done.exitTime = 1.0f;
    run.transitions.push_back(std::move(done));
    animator.states.push_back(std::move(run));
    hyko::AnimatorState idle;
    idle.name = "Done";
    idle.clip = "run";
    animator.states.push_back(std::move(idle));

    scene.Update(0.1f, resources);
    CHECK(scene.Find(id)->animator->current == "Run");
    scene.Update(0.1f, resources);
    CHECK(scene.Find(id)->animator->current == "Run");
    scene.Update(0.1f, resources);
    CHECK(scene.Find(id)->animator->current == "Done");
    CHECK(std::abs(scene.Find(id)->animator->time - 0.1f) < 1.0e-3f);
    scene.Update(0.1f, resources);
    CHECK(scene.Find(id)->animator->current == "Done");

    hyko::Scene gated;
    const hyko::EntityId gatedId = gated.CreateEntity("Gated");
    CHECK(gated.AddComponent(gatedId, hyko::ComponentType::Sprite));
    CHECK(gated.AddComponent(gatedId, hyko::ComponentType::Animator));
    gated.Find(gatedId)->sprite->asset = handle;
    hyko::AnimatorComponent& machine = *gated.Find(gatedId)->animator;
    machine.entry = "Run";
    machine.states.clear();
    machine.parameters.clear();
    hyko::AnimatorParameter go;
    go.name = "go";
    go.type = hyko::AnimatorParamType::Bool;
    machine.parameters.push_back(go);
    hyko::AnimatorState hold;
    hold.name = "Run";
    hold.clip = "run";
    hold.loop = false;
    hyko::AnimatorTransition leave;
    leave.to = "Done";
    leave.hasExitTime = true;
    leave.conditions.push_back(hyko::AnimatorCondition{"go", hyko::AnimatorCompare::True, 0.0f});
    hold.transitions.push_back(std::move(leave));
    machine.states.push_back(std::move(hold));
    hyko::AnimatorState after;
    after.name = "Done";
    machine.states.push_back(std::move(after));

    gated.Update(1.0f, resources);
    CHECK(gated.Find(gatedId)->animator->current == "Run");
    CHECK(std::abs(gated.Find(gatedId)->animator->time - 0.3f) < 1.0e-3f);
    for (hyko::AnimatorParameter& parameter : gated.Find(gatedId)->animator->parameters) {
        if (parameter.name == "go") {
            parameter.boolean = true;
        }
    }
    gated.Update(0.016f, resources);
    CHECK(gated.Find(gatedId)->animator->current == "Done");
    (void)window;
}

void CheckAnimationEvents() {
    hyko::Window window(hyko::WindowProps{64, 64, "animator-events"});
    hyko::ResourceManager resources;
    const hyko::SpriteHandle handle = MakeRunClip(resources);
    CHECK(!handle.IsNull());
    if (handle.IsNull()) {
        return;
    }

    hyko::Scene scene;
    const hyko::EntityId id = scene.CreateEntity("Actor");
    CHECK(scene.AddComponent(id, hyko::ComponentType::Sprite));
    CHECK(scene.AddComponent(id, hyko::ComponentType::Animator));
    scene.Find(id)->sprite->asset = handle;
    hyko::AnimatorComponent& animator = *scene.Find(id)->animator;
    animator.entry = "Run";
    animator.states.clear();
    hyko::AnimatorState run;
    run.name = "Run";
    run.clip = "run";
    run.loop = false;
    run.events.push_back(hyko::AnimationEvent{"start", 0.0f});
    run.events.push_back(hyko::AnimationEvent{"footstep", 0.2f});
    animator.states.push_back(std::move(run));

    scene.Update(0.1f, resources);
    CHECK(CountNamed(scene, "start") == 1);
    CHECK(CountNamed(scene, "footstep") == 0);
    scene.Update(0.1f, resources);
    CHECK(CountNamed(scene, "start") == 0);
    CHECK(CountNamed(scene, "footstep") == 1);
    scene.Update(0.5f, resources);
    CHECK(CountNamed(scene, "footstep") == 0);
    scene.Update(0.5f, resources);
    CHECK(CountNamed(scene, "footstep") == 0);

    hyko::Scene looping;
    const hyko::EntityId loopId = looping.CreateEntity("Loop");
    CHECK(looping.AddComponent(loopId, hyko::ComponentType::Sprite));
    CHECK(looping.AddComponent(loopId, hyko::ComponentType::Animator));
    looping.Find(loopId)->sprite->asset = handle;
    hyko::AnimatorComponent& loopMachine = *looping.Find(loopId)->animator;
    loopMachine.entry = "Run";
    loopMachine.states.clear();
    hyko::AnimatorState cycle;
    cycle.name = "Run";
    cycle.clip = "run";
    cycle.loop = true;
    cycle.events.push_back(hyko::AnimationEvent{"footstep", 0.2f});
    loopMachine.states.push_back(std::move(cycle));

    looping.Update(0.25f, resources);
    CHECK(CountNamed(looping, "footstep") == 1);
    looping.Update(0.2f, resources);
    CHECK(CountNamed(looping, "footstep") == 0);
    looping.Update(0.2f, resources);
    CHECK(CountNamed(looping, "footstep") == 1);
    (void)window;
}

void CheckAnimatorAuthoringRoundTrip() {
    hyko::Scene scene;
    const hyko::EntityId id = MakeActor(scene);
    hyko::AnimatorState& state = scene.Find(id)->animator->states[0];
    state.transitions[0].hasExitTime = true;
    state.transitions[0].exitTime = 0.75f;
    state.events.push_back(hyko::AnimationEvent{"footstep", 0.2f});
    state.graphPlaced = true;
    state.graphX = 120.0f;
    state.graphY = 80.0f;
    scene.Find(id)->animator->current = "Run";

    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko-animator-events.hyko";
    hyko::SceneAssetLookup lookup;
    const glm::vec4 color(0.2f, 0.3f, 0.4f, 1.0f);
    CHECK(hyko::SaveScene(scene, path, lookup, color));
    hyko::Scene loaded;
    glm::vec4 loadedColor(0.0f);
    CHECK(hyko::LoadScene(loaded, path, lookup, loadedColor));
    const hyko::AnimatorState& saved = loaded.Find(id)->animator->states[0];
    CHECK(loaded.Find(id)->animator->current.empty());
    CHECK(saved.transitions[0].hasExitTime);
    CHECK(std::abs(saved.transitions[0].exitTime - 0.75f) < 1.0e-4f);
    CHECK(saved.events.size() == 1);
    CHECK(saved.events[0].name == "footstep");
    CHECK(std::abs(saved.events[0].time - 0.2f) < 1.0e-4f);
    CHECK(saved.graphPlaced);
    CHECK(std::abs(saved.graphX - 120.0f) < 1.0e-3f);
    CHECK(std::abs(saved.graphY - 80.0f) < 1.0e-3f);
    CHECK(!saved.transitions[1].hasExitTime);
    std::filesystem::remove(path);
}

}  // namespace

int main() {
    CheckTransitions();
    CheckRoundTrip();
    CheckCrossfade();
    CheckHoldLastFrame();
    CheckExitTime();
    CheckAnimationEvents();
    CheckAnimatorAuthoringRoundTrip();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " animator checks failed\n";
        return 1;
    }
    std::cout << "animator ok\n";
    return 0;
}
