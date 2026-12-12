#include "hyko/AnimatorPose.h"
#include "hyko/Mesh.h"
#include "hyko/ResourceManager.h"
#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

#include <cmath>
#include <filesystem>
#include <iostream>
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

bool Near(const glm::vec3& a, const glm::vec3& b, float epsilon = 1.0e-3f) {
    return Near(a.x, b.x, epsilon) && Near(a.y, b.y, epsilon) && Near(a.z, b.z, epsilon);
}

hyko::Skeleton MakeChainSkeleton() {
    hyko::Skeleton skeleton;
    hyko::SkeletonJoint root;
    root.name = "root";
    root.parent = -1;
    root.translation = glm::vec3(0.0f);
    root.rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    root.scale = glm::vec3(1.0f);
    root.inverseBind = glm::mat4(1.0f);
    skeleton.joints.push_back(root);

    hyko::SkeletonJoint mid;
    mid.name = "mid";
    mid.parent = 0;
    mid.translation = glm::vec3(0.0f, 1.0f, 0.0f);
    mid.rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    mid.scale = glm::vec3(1.0f);
    mid.inverseBind = glm::mat4(1.0f);
    skeleton.joints.push_back(mid);

    hyko::SkeletonJoint tip;
    tip.name = "tip";
    tip.parent = 1;
    tip.translation = glm::vec3(0.0f, 1.0f, 0.0f);
    tip.rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    tip.scale = glm::vec3(1.0f);
    tip.inverseBind = glm::mat4(1.0f);
    skeleton.joints.push_back(tip);

    hyko::SkeletalClip idle;
    idle.name = "idle";
    idle.duration = 1.0f;
    hyko::SkeletalChannel channel;
    channel.joint = 0;
    channel.path = hyko::SkeletalPath::Translation;
    channel.keys.push_back(hyko::SkeletalKeyframe{0.0f, glm::vec4(0.0f, 0.0f, 0.0f, 0.0f)});
    channel.keys.push_back(hyko::SkeletalKeyframe{1.0f, glm::vec4(0.0f, 0.0f, 0.0f, 0.0f)});
    idle.channels.push_back(channel);
    skeleton.clips.push_back(idle);

    hyko::SkeletalClip walk;
    walk.name = "walk";
    walk.duration = 1.0f;
    hyko::SkeletalChannel walkRoot;
    walkRoot.joint = 0;
    walkRoot.path = hyko::SkeletalPath::Translation;
    walkRoot.keys.push_back(hyko::SkeletalKeyframe{0.0f, glm::vec4(0.0f, 0.0f, 0.0f, 0.0f)});
    walkRoot.keys.push_back(hyko::SkeletalKeyframe{1.0f, glm::vec4(2.0f, 0.0f, 0.0f, 0.0f)});
    walk.channels.push_back(walkRoot);
    hyko::SkeletalChannel walkMid;
    walkMid.joint = 1;
    walkMid.path = hyko::SkeletalPath::Translation;
    walkMid.keys.push_back(hyko::SkeletalKeyframe{0.0f, glm::vec4(0.0f, 1.0f, 0.0f, 0.0f)});
    walkMid.keys.push_back(hyko::SkeletalKeyframe{1.0f, glm::vec4(0.5f, 1.0f, 0.0f, 0.0f)});
    walk.channels.push_back(walkMid);
    skeleton.clips.push_back(walk);

    hyko::SkeletalClip run;
    run.name = "run";
    run.duration = 1.0f;
    hyko::SkeletalChannel runRoot;
    runRoot.joint = 0;
    runRoot.path = hyko::SkeletalPath::Translation;
    runRoot.keys.push_back(hyko::SkeletalKeyframe{0.0f, glm::vec4(0.0f, 0.0f, 0.0f, 0.0f)});
    runRoot.keys.push_back(hyko::SkeletalKeyframe{1.0f, glm::vec4(4.0f, 0.0f, 0.0f, 0.0f)});
    run.channels.push_back(runRoot);
    skeleton.clips.push_back(run);

    hyko::SkeletalClip strafe;
    strafe.name = "strafe";
    strafe.duration = 1.0f;
    hyko::SkeletalChannel strafeRoot;
    strafeRoot.joint = 0;
    strafeRoot.path = hyko::SkeletalPath::Translation;
    strafeRoot.keys.push_back(hyko::SkeletalKeyframe{0.0f, glm::vec4(0.0f, 0.0f, 0.0f, 0.0f)});
    strafeRoot.keys.push_back(hyko::SkeletalKeyframe{1.0f, glm::vec4(0.0f, 0.0f, 2.0f, 0.0f)});
    strafe.channels.push_back(strafeRoot);
    skeleton.clips.push_back(strafe);

    return skeleton;
}

void CheckBlendTree1D() {
    hyko::AnimatorState state;
    state.kind = hyko::AnimatorStateKind::BlendTree1D;
    state.blendParameter = "speed";
    state.motions.push_back(hyko::BlendTreeMotion{"idle", 0.0f, 0.0f, 0.0f});
    state.motions.push_back(hyko::BlendTreeMotion{"walk", 1.0f, 0.0f, 0.0f});
    state.motions.push_back(hyko::BlendTreeMotion{"run", 2.0f, 0.0f, 0.0f});

    std::vector<float> weights;
    hyko::ComputeBlendTreeWeights1D(state, 0.5f, weights);
    CHECK(weights.size() == 3);
    CHECK(Near(weights[0], 0.5f));
    CHECK(Near(weights[1], 0.5f));
    CHECK(Near(weights[2], 0.0f));

    hyko::ComputeBlendTreeWeights1D(state, 1.5f, weights);
    CHECK(Near(weights[0], 0.0f));
    CHECK(Near(weights[1], 0.5f));
    CHECK(Near(weights[2], 0.5f));
}

void CheckBlendTree2D() {
    hyko::AnimatorState state;
    state.kind = hyko::AnimatorStateKind::BlendTree2D;
    state.motions.push_back(hyko::BlendTreeMotion{"idle", 0.0f, 0.0f, 0.0f});
    state.motions.push_back(hyko::BlendTreeMotion{"walk", 0.0f, 1.0f, 0.0f});
    state.motions.push_back(hyko::BlendTreeMotion{"strafe", 0.0f, 0.0f, 1.0f});

    std::vector<float> weights;
    hyko::ComputeBlendTreeWeights2D(state, 0.0f, 0.0f, weights);
    CHECK(weights.size() == 3);
    CHECK(Near(weights[0], 1.0f));
    CHECK(Near(weights[1], 0.0f));
    CHECK(Near(weights[2], 0.0f));

    hyko::ComputeBlendTreeWeights2D(state, 0.5f, 0.5f, weights);
    CHECK(weights[0] > 0.0f);
    CHECK(weights[1] > 0.0f);
    CHECK(weights[2] > 0.0f);
    CHECK(Near(weights[0] + weights[1] + weights[2], 1.0f));
}

void CheckLayerMaskAndAdditive() {
    const hyko::Skeleton skeleton = MakeChainSkeleton();
    std::vector<hyko::JointPose> bind;
    hyko::BindPoseLocals(skeleton, bind);

    std::vector<hyko::JointPose> base = bind;
    base[1].translation = glm::vec3(0.0f, 1.0f, 0.0f);

    std::vector<hyko::JointPose> layer = bind;
    layer[0].translation = glm::vec3(1.0f, 0.0f, 0.0f);
    layer[1].translation = glm::vec3(0.0f, 2.0f, 0.0f);

    hyko::BoneMask mask;
    mask.joints = {"mid"};
    std::vector<float> weights;
    hyko::BuildBoneMaskWeights(skeleton, mask, weights);
    CHECK(Near(weights[0], 0.0f));
    CHECK(Near(weights[1], 1.0f));
    CHECK(Near(weights[2], 0.0f));

    std::vector<hyko::JointPose> overridden = base;
    hyko::OverrideJointPosesMasked(layer, weights, 1.0f, overridden);
    CHECK(Near(overridden[0].translation, base[0].translation));
    CHECK(Near(overridden[1].translation, layer[1].translation));

    std::vector<hyko::JointPose> additive = bind;
    hyko::AddJointPoseDeltas(bind, layer, weights, 1.0f, additive);
    CHECK(Near(additive[0].translation, bind[0].translation));
    CHECK(Near(additive[1].translation, glm::vec3(0.0f, 2.0f, 0.0f)));
}

void CheckRootMotion() {
    hyko::ResourceManager resources;
    hyko::Scene scene;
    const hyko::EntityId id = scene.CreateEntity("Actor");
    CHECK(scene.AddComponent(id, hyko::ComponentType::Animator));
    hyko::Entity* entity = scene.Find(id);
    CHECK(entity != nullptr && entity->transform && entity->animator);

    hyko::AnimatorComponent& animator = *entity->animator;
    animator.applyRootMotion = true;
    animator.entry = "Walk";
    animator.states.clear();
    hyko::AnimatorState walk;
    walk.name = "Walk";
    walk.clip = "walk";
    walk.loop = false;
    animator.states.push_back(walk);
    animator.parameters.clear();

    // Root motion extraction needs a skeleton on the mesh; without a mesh resource the
    // AdvanceAnimators path skips skeletal root motion. Exercise the helpers directly.
    const hyko::Skeleton skeleton = MakeChainSkeleton();
    const hyko::SkeletalClip* clip = skeleton.FindClip("walk");
    CHECK(clip != nullptr);
    std::vector<hyko::JointPose> before;
    std::vector<hyko::JointPose> after;
    hyko::SampleClip(skeleton, *clip, 0.0f, before);
    hyko::SampleClip(skeleton, *clip, 0.5f, after);
    glm::vec3 delta{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    hyko::ExtractRootMotionDelta(before[0], after[0], delta, rotation);
    CHECK(Near(delta, glm::vec3(1.0f, 0.0f, 0.0f)));

    hyko::ZeroRootMotionInPose(skeleton, after);
    CHECK(Near(after[0].translation, skeleton.joints[0].translation));
}

void CheckTwoBoneIk() {
    const hyko::Skeleton skeleton = MakeChainSkeleton();
    std::vector<hyko::JointPose> local;
    hyko::BindPoseLocals(skeleton, local);
    const glm::vec3 target(1.0f, 1.0f, 0.0f);
    const glm::vec3 hint(0.0f, 1.0f, 1.0f);
    hyko::SolveTwoBoneIk(skeleton, 0, 1, 2, target, hint, 1.0f, local);

    std::vector<glm::mat4> worlds;
    hyko::BuildJointWorlds(skeleton, local, worlds);
    const glm::vec3 tip = glm::vec3(worlds[2][3]);
    CHECK(glm::length(tip - target) < 0.15f);
}

void CheckLookAtIk() {
    const hyko::Skeleton skeleton = MakeChainSkeleton();
    std::vector<hyko::JointPose> local;
    hyko::BindPoseLocals(skeleton, local);
    hyko::SolveLookAtIk(skeleton, 2, glm::vec3(1.0f, 2.0f, 0.0f), 1.0f, 90.0f, 60.0f, local);
    CHECK(glm::dot(local[2].rotation, local[2].rotation) > 0.5f);
}

void CheckSerializeBlendAndLayers() {
    hyko::AnimatorComponent animator = hyko::DefaultAnimator();
    animator.applyRootMotion = true;
    animator.states[0].kind = hyko::AnimatorStateKind::BlendTree1D;
    animator.states[0].blendParameter = "speed";
    animator.states[0].motions.push_back(hyko::BlendTreeMotion{"idle", 0.0f, 0.0f, 0.0f});
    animator.states[0].motions.push_back(hyko::BlendTreeMotion{"walk", 1.0f, 0.0f, 0.0f});

    hyko::AnimatorLayer layer;
    layer.name = "Upper";
    layer.weight = 0.75f;
    layer.blend = hyko::AnimatorLayerBlend::Additive;
    layer.mask.joints = {"mid", "tip"};
    layer.entry = "Aim";
    hyko::AnimatorState aim;
    aim.name = "Aim";
    aim.clip = "idle";
    layer.states.push_back(aim);
    animator.layers.push_back(layer);

    hyko::Scene scene;
    const hyko::EntityId id = scene.CreateEntity("Actor");
    CHECK(scene.AddComponent(id, hyko::ComponentType::Animator));
    *scene.Find(id)->animator = animator;
    CHECK(scene.AddComponent(id, hyko::ComponentType::TwoBoneIk));
    scene.Find(id)->twoBoneIk->rootBone = "root";
    scene.Find(id)->twoBoneIk->midBone = "mid";
    scene.Find(id)->twoBoneIk->tipBone = "tip";
    CHECK(scene.AddComponent(id, hyko::ComponentType::LookAtIk));
    scene.Find(id)->lookAtIk->bone = "tip";

    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko-animation-advanced.hyko";
    hyko::SceneAssetLookup lookup;
    const glm::vec4 color(0.1f, 0.2f, 0.3f, 1.0f);
    CHECK(hyko::SaveScene(scene, path, lookup, color));

    hyko::Scene loaded;
    glm::vec4 loadedColor(0.0f);
    CHECK(hyko::LoadScene(loaded, path, lookup, loadedColor));
    const hyko::Entity* entity = loaded.Find(id);
    CHECK(entity != nullptr && entity->animator);
    CHECK(entity->animator->applyRootMotion);
    CHECK(entity->animator->states[0].kind == hyko::AnimatorStateKind::BlendTree1D);
    CHECK(entity->animator->states[0].motions.size() == 2);
    CHECK(entity->animator->layers.size() == 1);
    CHECK(entity->animator->layers[0].blend == hyko::AnimatorLayerBlend::Additive);
    CHECK(entity->animator->layers[0].mask.joints.size() == 2);
    CHECK(entity->twoBoneIk && entity->twoBoneIk->midBone == "mid");
    CHECK(entity->lookAtIk && entity->lookAtIk->bone == "tip");
    std::filesystem::remove(path);
}

}  // namespace

int main() {
    CheckBlendTree1D();
    CheckBlendTree2D();
    CheckLayerMaskAndAdditive();
    CheckRootMotion();
    CheckTwoBoneIk();
    CheckLookAtIk();
    CheckSerializeBlendAndLayers();

    if (g_Failures == 0) {
        std::cout << "AnimationAdvanced: all checks passed\n";
        return 0;
    }
    std::cerr << "AnimationAdvanced: " << g_Failures << " failure(s)\n";
    return 1;
}
