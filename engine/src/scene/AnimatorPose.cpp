#include "hyko/AnimatorPose.h"

#include "hyko/Mesh.h"
#include "hyko/ResourceManager.h"
#include "hyko/Scene.h"
#include "hyko/SpriteAsset.h"

#include <algorithm>
#include <cmath>

namespace hyko {
namespace {
const AnimatorState* FindStateIn(const std::vector<AnimatorState>& states, const std::string& name) {
    for (const AnimatorState& state : states) {
        if (state.name == name) {
            return &state;
        }
    }
    return nullptr;
}

float ClipDurationOnEntity(const Entity& entity, const std::string& clipName, const ResourceManager& resources) {
    if (clipName.empty()) {
        return 0.0f;
    }
    if (entity.mesh) {
        if (const Mesh* mesh = resources.Get(entity.mesh->mesh)) {
            const Skeleton& skeleton = mesh->GetSkeleton();
            if (!skeleton.empty()) {
                if (const SkeletalClip* clip = skeleton.FindClip(clipName)) {
                    return clip->duration > 0.0f ? clip->duration : 0.0f;
                }
            }
        }
    }
    if (!entity.sprite || entity.sprite->asset.IsNull()) {
        return 0.0f;
    }
    const SpriteAsset* asset = resources.Get(entity.sprite->asset);
    if (asset == nullptr) {
        return 0.0f;
    }
    const SpriteClip* clip = asset->FindClip(clipName);
    if (clip == nullptr || clip->frames.empty()) {
        return 0.0f;
    }
    const float fps = entity.sprite->framesPerSecond > 0.0f ? entity.sprite->framesPerSecond : clip->framesPerSecond;
    if (!(fps > 0.0f)) {
        return 0.0f;
    }
    return static_cast<float>(clip->frames.size()) / fps;
}

float WrapTime(float time, float duration, bool loop) {
    if (!(duration > 0.0f)) {
        return std::max(0.0f, time);
    }
    if (!loop) {
        return std::clamp(time, 0.0f, duration);
    }
    time = std::fmod(time, duration);
    if (time < 0.0f) {
        time += duration;
    }
    return time;
}

glm::vec3 WorldPoint(const Scene* scene, EntityId entity, const glm::vec3& localFallback) {
    if (scene != nullptr && entity != kNullEntity) {
        return scene->GetWorldTransform(entity).position;
    }
    return localFallback;
}

glm::vec3 ToModelSpace(const glm::mat4& worldFromModel, const glm::vec3& world) {
    const float det = glm::determinant(worldFromModel);
    const glm::mat4 inv = std::abs(det) > 1.0e-8f ? glm::inverse(worldFromModel) : glm::mat4(1.0f);
    return glm::vec3(inv * glm::vec4(world, 1.0f));
}

void SampleLayerPose(
    const Skeleton& skeleton,
    const AnimatorComponent& animator,
    const std::vector<AnimatorState>& states,
    const std::string& current,
    float time,
    bool loop,
    const std::string& previousClip,
    const std::string& previousState,
    float previousTime,
    bool previousLoop,
    float blend,
    std::vector<JointPose>& pose) {
    const AnimatorState* state = FindStateIn(states, current);
    if (state == nullptr) {
        SampleClip(skeleton, SkeletalClip{}, 0.0f, pose);
        return;
    }
    const float duration = [&]() {
        if (state->kind == AnimatorStateKind::Clip) {
            if (const SkeletalClip* clip = skeleton.FindClip(state->clip)) {
                return clip->duration;
            }
            return 0.0f;
        }
        float maxDuration = 0.0f;
        for (const BlendTreeMotion& motion : state->motions) {
            if (const SkeletalClip* clip = skeleton.FindClip(motion.clip)) {
                maxDuration = std::max(maxDuration, clip->duration);
            }
        }
        return maxDuration;
    }();
    const float sampleTime = WrapTime(time, duration, loop);
    SampleAnimatorState(skeleton, *state, animator, sampleTime, pose);

    if (blend >= 1.0f - 1.0e-5f) {
        return;
    }
    std::vector<JointPose> from;
    const AnimatorState* outgoing = FindStateIn(states, previousState);
    if (outgoing != nullptr) {
        float previousDuration = 0.0f;
        if (outgoing->kind == AnimatorStateKind::Clip) {
            if (const SkeletalClip* clip = skeleton.FindClip(outgoing->clip)) {
                previousDuration = clip->duration;
            }
        } else {
            for (const BlendTreeMotion& motion : outgoing->motions) {
                if (const SkeletalClip* clip = skeleton.FindClip(motion.clip)) {
                    previousDuration = std::max(previousDuration, clip->duration);
                }
            }
        }
        SampleAnimatorState(
            skeleton,
            *outgoing,
            animator,
            WrapTime(previousTime, previousDuration, previousLoop),
            from);
        BlendJointPoses(from, pose, blend, pose);
        return;
    }
    if (!previousClip.empty()) {
        if (const SkeletalClip* clip = skeleton.FindClip(previousClip)) {
            SampleClip(skeleton, *clip, WrapTime(previousTime, clip->duration, previousLoop), from);
            BlendJointPoses(from, pose, blend, pose);
        }
    }
}
}  // namespace

float AnimatorStateDuration(
    const Skeleton* skeleton,
    const AnimatorState& state,
    const Entity& entity,
    const ResourceManager& resources) {
    if (state.kind == AnimatorStateKind::Clip || state.motions.empty()) {
        return ClipDurationOnEntity(entity, state.clip, resources);
    }
    float maxDuration = 0.0f;
    for (const BlendTreeMotion& motion : state.motions) {
        float duration = 0.0f;
        if (skeleton != nullptr) {
            if (const SkeletalClip* clip = skeleton->FindClip(motion.clip)) {
                duration = clip->duration;
            }
        }
        if (!(duration > 0.0f)) {
            duration = ClipDurationOnEntity(entity, motion.clip, resources);
        }
        maxDuration = std::max(maxDuration, duration);
    }
    return maxDuration;
}

void EvaluateAnimatorPose(
    const Entity& entity,
    const Skeleton& skeleton,
    const Scene* scene,
    std::vector<JointPose>& local) {
    if (!entity.animator || skeleton.empty()) {
        SampleClip(skeleton, SkeletalClip{}, 0.0f, local);
        return;
    }
    const AnimatorComponent& animator = *entity.animator;
    const AnimatorState* state = FindStateIn(animator.states, animator.current);
    const bool loop = state != nullptr ? state->loop : true;
    SampleLayerPose(
        skeleton,
        animator,
        animator.states,
        animator.current,
        animator.time,
        loop,
        animator.previous,
        animator.previousState,
        animator.previousTime,
        animator.previousLoop,
        animator.blend,
        local);

    std::vector<JointPose> bind;
    BindPoseLocals(skeleton, bind);
    for (const AnimatorLayer& layer : animator.layers) {
        if (layer.weight <= 1.0e-5f || layer.states.empty()) {
            continue;
        }
        std::vector<JointPose> layerPose;
        const AnimatorState* layerState = FindStateIn(layer.states, layer.current);
        const bool loop = layerState != nullptr ? layerState->loop : true;
        SampleLayerPose(
            skeleton,
            animator,
            layer.states,
            layer.current,
            layer.time,
            loop,
            layer.previous,
            layer.previousState,
            layer.previousTime,
            layer.previousLoop,
            layer.blendAmount,
            layerPose);
        std::vector<float> mask;
        BuildBoneMaskWeights(skeleton, layer.mask, mask);
        if (layer.blend == AnimatorLayerBlend::Additive) {
            AddJointPoseDeltas(bind, layerPose, mask, layer.weight, local);
        } else {
            OverrideJointPosesMasked(layerPose, mask, layer.weight, local);
        }
    }

    glm::mat4 modelWorld(1.0f);
    if (scene != nullptr) {
        modelWorld = scene->GetWorldTransform(entity.id).matrix;
    }

    if (entity.twoBoneIk && entity.twoBoneIk->enabled && entity.twoBoneIk->weight > 1.0e-5f) {
        const TwoBoneIkComponent& ik = *entity.twoBoneIk;
        const int root = FindJointIndex(skeleton, ik.rootBone);
        const int mid = FindJointIndex(skeleton, ik.midBone);
        const int tip = FindJointIndex(skeleton, ik.tipBone);
        const glm::vec3 targetWorld = WorldPoint(scene, ik.targetEntity, ik.targetPosition);
        const glm::vec3 hintWorld = WorldPoint(scene, ik.hintEntity, ik.hintPosition);
        SolveTwoBoneIk(
            skeleton,
            root,
            mid,
            tip,
            ToModelSpace(modelWorld, targetWorld),
            ToModelSpace(modelWorld, hintWorld),
            ik.weight,
            local);
    }

    if (entity.lookAtIk && entity.lookAtIk->enabled && entity.lookAtIk->weight > 1.0e-5f) {
        const LookAtIkComponent& ik = *entity.lookAtIk;
        const int bone = FindJointIndex(skeleton, ik.bone);
        const glm::vec3 targetWorld = WorldPoint(scene, ik.targetEntity, ik.targetPosition);
        SolveLookAtIk(
            skeleton,
            bone,
            ToModelSpace(modelWorld, targetWorld),
            ik.weight,
            ik.maxYawDegrees,
            ik.maxPitchDegrees,
            local);
    }

    if (animator.applyRootMotion) {
        ZeroRootMotionInPose(skeleton, local);
    }
}

}  // namespace hyko
