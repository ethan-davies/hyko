#include "hyko/Mesh.h"

#include "mesh/MeshBuild.h"

#include "hyko/Log.h"

#include <glad/gl.h>

#include <cgltf.h>

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include "stb_image.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace hyko {
const SkeletalClip* Skeleton::FindClip(std::string_view name) const {
    for (const SkeletalClip& clip : clips) {
        if (clip.name == name) {
            return &clip;
        }
    }
    return nullptr;
}

namespace {
void WritePoseValue(JointPose& pose, SkeletalPath path, const glm::vec4& value) {
    if (path == SkeletalPath::Translation) {
        pose.translation = glm::vec3(value);
        return;
    }
    if (path == SkeletalPath::Scale) {
        pose.scale = glm::vec3(value);
        return;
    }
    glm::quat rotation(value.w, value.x, value.y, value.z);
    if (glm::dot(rotation, rotation) > 1.0e-8f) {
        pose.rotation = glm::normalize(rotation);
    } else {
        pose.rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    }
}

glm::vec4 MixVec4(const glm::vec4& a, const glm::vec4& b, float t) {
    return glm::mix(a, b, t);
}

glm::vec4 CubicValue(const SkeletalKeyframe& a, const SkeletalKeyframe& b, float time) {
    const float span = b.time - a.time;
    if (span <= 1.0e-8f) {
        return a.value;
    }
    const float t = std::clamp((time - a.time) / span, 0.0f, 1.0f);
    const float t2 = t * t;
    const float t3 = t2 * t;
    const glm::vec4 m0 = a.outTangent * span;
    const glm::vec4 m1 = b.inTangent * span;
    return (2.0f * t3 - 3.0f * t2 + 1.0f) * a.value + (t3 - 2.0f * t2 + t) * m0 + (-2.0f * t3 + 3.0f * t2) * b.value +
        (t3 - t2) * m1;
}

void ApplyChannel(const SkeletalChannel& channel, float time, JointPose& pose) {
    if (channel.keys.empty()) {
        return;
    }
    if (channel.keys.size() == 1 || time <= channel.keys.front().time) {
        WritePoseValue(pose, channel.path, channel.keys.front().value);
        return;
    }
    if (time >= channel.keys.back().time) {
        WritePoseValue(pose, channel.path, channel.keys.back().value);
        return;
    }
    std::size_t upper = 1;
    while (upper + 1 < channel.keys.size() && channel.keys[upper].time < time) {
        ++upper;
    }
    const SkeletalKeyframe& a = channel.keys[upper - 1];
    const SkeletalKeyframe& b = channel.keys[upper];
    if (channel.interpolation == SkeletalInterp::Step || b.time <= a.time) {
        WritePoseValue(pose, channel.path, a.value);
        return;
    }
    if (channel.interpolation == SkeletalInterp::CubicSpline) {
        glm::vec4 value = CubicValue(a, b, time);
        if (channel.path == SkeletalPath::Rotation) {
            const glm::quat rotation(value.w, value.x, value.y, value.z);
            if (glm::dot(rotation, rotation) > 1.0e-8f) {
                const glm::quat normalized = glm::normalize(rotation);
                value = glm::vec4(normalized.x, normalized.y, normalized.z, normalized.w);
            }
        }
        WritePoseValue(pose, channel.path, value);
        return;
    }
    const float t = std::clamp((time - a.time) / (b.time - a.time), 0.0f, 1.0f);
    if (channel.path == SkeletalPath::Rotation) {
        const glm::quat from(a.value.w, a.value.x, a.value.y, a.value.z);
        const glm::quat to(b.value.w, b.value.x, b.value.y, b.value.z);
        const glm::quat mixed = glm::normalize(glm::slerp(glm::normalize(from), glm::normalize(to), t));
        WritePoseValue(pose, channel.path, glm::vec4(mixed.x, mixed.y, mixed.z, mixed.w));
        return;
    }
    WritePoseValue(pose, channel.path, MixVec4(a.value, b.value, t));
}

}  // namespace

void SampleClip(const Skeleton& skeleton, const SkeletalClip& clip, float time, std::vector<JointPose>& local) {
    local.resize(skeleton.joints.size());
    for (std::size_t index = 0; index < skeleton.joints.size(); ++index) {
        const SkeletonJoint& joint = skeleton.joints[index];
        local[index].translation = joint.translation;
        local[index].rotation = joint.rotation;
        local[index].scale = joint.scale;
    }
    for (const SkeletalChannel& channel : clip.channels) {
        if (channel.joint < 0 || static_cast<std::size_t>(channel.joint) >= local.size()) {
            continue;
        }
        ApplyChannel(channel, time, local[static_cast<std::size_t>(channel.joint)]);
    }
}

void BlendJointPoses(
    std::span<const JointPose> from,
    std::span<const JointPose> to,
    float toWeight,
    std::vector<JointPose>& out) {
    const float weight = std::clamp(toWeight, 0.0f, 1.0f);
    const std::size_t count = std::max(from.size(), to.size());
    out.resize(count);
    for (std::size_t index = 0; index < count; ++index) {
        const JointPose& a = index < from.size() ? from[index] : JointPose{};
        const JointPose& b = index < to.size() ? to[index] : JointPose{};
        out[index].translation = glm::mix(a.translation, b.translation, weight);
        out[index].scale = glm::mix(a.scale, b.scale, weight);
        out[index].rotation = glm::normalize(glm::slerp(a.rotation, b.rotation, weight));
    }
}

void BlendJointPosesWeighted(
    std::span<const std::vector<JointPose>> poses,
    std::span<const float> weights,
    std::vector<JointPose>& out) {
    if (poses.empty() || weights.empty()) {
        out.clear();
        return;
    }
    float sum = 0.0f;
    for (float weight : weights) {
        sum += std::max(weight, 0.0f);
    }
    if (sum <= 1.0e-8f) {
        out = poses.front();
        return;
    }
    std::size_t count = 0;
    for (const std::vector<JointPose>& pose : poses) {
        count = std::max(count, pose.size());
    }
    out.assign(count, JointPose{});
    for (std::size_t joint = 0; joint < count; ++joint) {
        glm::vec3 translation{0.0f};
        glm::vec3 scale{0.0f};
        glm::quat rotation{0.0f, 0.0f, 0.0f, 0.0f};
        bool haveRotation = false;
        for (std::size_t index = 0; index < poses.size() && index < weights.size(); ++index) {
            const float weight = std::max(weights[index], 0.0f) / sum;
            if (weight <= 1.0e-8f) {
                continue;
            }
            const JointPose& pose = joint < poses[index].size() ? poses[index][joint] : JointPose{};
            translation += pose.translation * weight;
            scale += pose.scale * weight;
            glm::quat q = pose.rotation;
            if (haveRotation && glm::dot(rotation, q) < 0.0f) {
                q = -q;
            }
            rotation = haveRotation ? rotation + q * weight : q * weight;
            haveRotation = true;
        }
        out[joint].translation = translation;
        out[joint].scale = scale;
        out[joint].rotation = haveRotation && glm::dot(rotation, rotation) > 1.0e-8f ? glm::normalize(rotation)
                                                                                      : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    }
}

void AddJointPoseDeltas(
    std::span<const JointPose> bind,
    std::span<const JointPose> layer,
    std::span<const float> maskWeights,
    float weight,
    std::vector<JointPose>& base) {
    const float amount = weight;
    if (std::abs(amount) <= 1.0e-8f) {
        return;
    }
    const std::size_t count = base.size();
    for (std::size_t index = 0; index < count; ++index) {
        const float mask = index < maskWeights.size() ? maskWeights[index] : 1.0f;
        const float w = amount * mask;
        if (std::abs(w) <= 1.0e-8f) {
            continue;
        }
        const JointPose& bindPose = index < bind.size() ? bind[index] : JointPose{};
        const JointPose& layerPose = index < layer.size() ? layer[index] : JointPose{};
        base[index].translation += (layerPose.translation - bindPose.translation) * w;
        base[index].scale += (layerPose.scale - bindPose.scale) * w;
        const glm::quat delta = layerPose.rotation * glm::inverse(bindPose.rotation);
        const glm::quat identity(1.0f, 0.0f, 0.0f, 0.0f);
        const glm::quat mixed = glm::normalize(glm::slerp(identity, delta, std::clamp(w, 0.0f, 1.0f)));
        base[index].rotation = glm::normalize(mixed * base[index].rotation);
    }
}

void OverrideJointPosesMasked(
    std::span<const JointPose> layer,
    std::span<const float> maskWeights,
    float weight,
    std::vector<JointPose>& base) {
    const float amount = std::clamp(weight, 0.0f, 1.0f);
    if (amount <= 1.0e-8f) {
        return;
    }
    for (std::size_t index = 0; index < base.size(); ++index) {
        const float mask = index < maskWeights.size() ? maskWeights[index] : 1.0f;
        const float w = amount * mask;
        if (w <= 1.0e-8f) {
            continue;
        }
        const JointPose& b = index < layer.size() ? layer[index] : JointPose{};
        base[index].translation = glm::mix(base[index].translation, b.translation, w);
        base[index].scale = glm::mix(base[index].scale, b.scale, w);
        base[index].rotation = glm::normalize(glm::slerp(base[index].rotation, b.rotation, w));
    }
}

void BuildJointWorlds(const Skeleton& skeleton, std::span<const JointPose> local, std::vector<glm::mat4>& worlds) {
    const std::size_t count = skeleton.joints.size();
    worlds.assign(count, glm::mat4(1.0f));
    if (count == 0) {
        return;
    }
    std::vector<char> ready(count, 0);
    for (int pass = 0; pass < static_cast<int>(count); ++pass) {
        bool progress = false;
        for (std::size_t index = 0; index < count; ++index) {
            if (ready[index] != 0) {
                continue;
            }
            const int parent = skeleton.joints[index].parent;
            if (parent >= 0 && (static_cast<std::size_t>(parent) >= count || ready[static_cast<std::size_t>(parent)] == 0)) {
                continue;
            }
            const JointPose pose = index < local.size() ? local[index] : JointPose{};
            const glm::mat4 jointLocal = glm::translate(glm::mat4(1.0f), pose.translation) * glm::mat4_cast(pose.rotation) *
                glm::scale(glm::mat4(1.0f), pose.scale);
            if (parent >= 0) {
                worlds[index] = worlds[static_cast<std::size_t>(parent)] * jointLocal;
            } else {
                worlds[index] = skeleton.joints[index].ancestorWorld * jointLocal;
            }
            ready[index] = 1;
            progress = true;
        }
        if (!progress) {
            break;
        }
    }
}

void BuildBonePalette(const Skeleton& skeleton, std::span<const JointPose> local, std::vector<glm::mat4>& palette) {
    const std::size_t count = skeleton.joints.size();
    palette.assign(count, glm::mat4(1.0f));
    if (count == 0) {
        return;
    }
    std::vector<glm::mat4> worlds;
    BuildJointWorlds(skeleton, local, worlds);
    const float det = glm::determinant(skeleton.meshBindWorld);
    const glm::mat4 toMesh = std::abs(det) > 1.0e-8f ? glm::inverse(skeleton.meshBindWorld) : glm::mat4(1.0f);
    for (std::size_t index = 0; index < count; ++index) {
        palette[index] = toMesh * worlds[index] * skeleton.joints[index].inverseBind;
    }
}

int FindJointIndex(const Skeleton& skeleton, std::string_view name) {
    for (std::size_t index = 0; index < skeleton.joints.size(); ++index) {
        if (skeleton.joints[index].name == name) {
            return static_cast<int>(index);
        }
    }
    return -1;
}

void BindPoseLocals(const Skeleton& skeleton, std::vector<JointPose>& local) {
    local.resize(skeleton.joints.size());
    for (std::size_t index = 0; index < skeleton.joints.size(); ++index) {
        local[index].translation = skeleton.joints[index].translation;
        local[index].rotation = skeleton.joints[index].rotation;
        local[index].scale = skeleton.joints[index].scale;
    }
}

void BuildBoneMaskWeights(const Skeleton& skeleton, const BoneMask& mask, std::vector<float>& weights) {
    weights.assign(skeleton.joints.size(), mask.joints.empty() ? 1.0f : 0.0f);
    if (mask.joints.empty()) {
        return;
    }
    for (const std::string& name : mask.joints) {
        const int index = FindJointIndex(skeleton, name);
        if (index >= 0) {
            weights[static_cast<std::size_t>(index)] = 1.0f;
        }
    }
}

namespace {
float AnimatorFloat(const AnimatorComponent& animator, const std::string& name) {
    for (const AnimatorParameter& parameter : animator.parameters) {
        if (parameter.name == name && parameter.type == AnimatorParamType::Float) {
            return parameter.number;
        }
    }
    return 0.0f;
}
}  // namespace

void ComputeBlendTreeWeights1D(const AnimatorState& state, float parameter, std::vector<float>& weights) {
    weights.assign(state.motions.size(), 0.0f);
    if (state.motions.empty()) {
        return;
    }
    if (state.motions.size() == 1) {
        weights[0] = 1.0f;
        return;
    }
    std::vector<std::size_t> order(state.motions.size());
    for (std::size_t index = 0; index < order.size(); ++index) {
        order[index] = index;
    }
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return state.motions[a].threshold < state.motions[b].threshold;
    });
    if (parameter <= state.motions[order.front()].threshold) {
        weights[order.front()] = 1.0f;
        return;
    }
    if (parameter >= state.motions[order.back()].threshold) {
        weights[order.back()] = 1.0f;
        return;
    }
    for (std::size_t index = 0; index + 1 < order.size(); ++index) {
        const std::size_t left = order[index];
        const std::size_t right = order[index + 1];
        const float a = state.motions[left].threshold;
        const float b = state.motions[right].threshold;
        if (parameter < a || parameter > b) {
            continue;
        }
        if (std::abs(b - a) <= 1.0e-8f) {
            weights[right] = 1.0f;
            return;
        }
        const float t = std::clamp((parameter - a) / (b - a), 0.0f, 1.0f);
        weights[left] = 1.0f - t;
        weights[right] = t;
        return;
    }
}

void ComputeBlendTreeWeights2D(
    const AnimatorState& state,
    float parameterX,
    float parameterY,
    std::vector<float>& weights) {
    weights.assign(state.motions.size(), 0.0f);
    if (state.motions.empty()) {
        return;
    }
    if (state.motions.size() == 1) {
        weights[0] = 1.0f;
        return;
    }
    // Distance-weighted freeform blend (inverse distance).
    const glm::vec2 query(parameterX, parameterY);
    float sum = 0.0f;
    for (std::size_t index = 0; index < state.motions.size(); ++index) {
        const glm::vec2 point(state.motions[index].positionX, state.motions[index].positionY);
        const float distance = glm::length(query - point);
        if (distance <= 1.0e-5f) {
            weights.assign(state.motions.size(), 0.0f);
            weights[index] = 1.0f;
            return;
        }
        weights[index] = 1.0f / (distance * distance);
        sum += weights[index];
    }
    if (sum <= 1.0e-8f) {
        weights[0] = 1.0f;
        return;
    }
    for (float& weight : weights) {
        weight /= sum;
    }
}

std::string DominantClipName(const AnimatorState& state, const AnimatorComponent& animator) {
    if (state.kind == AnimatorStateKind::Clip || state.motions.empty()) {
        return state.clip;
    }
    std::vector<float> weights;
    if (state.kind == AnimatorStateKind::BlendTree1D) {
        ComputeBlendTreeWeights1D(state, AnimatorFloat(animator, state.blendParameter), weights);
    } else {
        ComputeBlendTreeWeights2D(
            state,
            AnimatorFloat(animator, state.blendParameter),
            AnimatorFloat(animator, state.blendParameterY),
            weights);
    }
    std::size_t best = 0;
    float bestWeight = -1.0f;
    for (std::size_t index = 0; index < weights.size(); ++index) {
        if (weights[index] > bestWeight) {
            bestWeight = weights[index];
            best = index;
        }
    }
    return state.motions[best].clip;
}

void SampleAnimatorState(
    const Skeleton& skeleton,
    const AnimatorState& state,
    const AnimatorComponent& animator,
    float time,
    std::vector<JointPose>& local) {
    if (state.kind == AnimatorStateKind::Clip || state.motions.empty()) {
        if (const SkeletalClip* clip = skeleton.FindClip(state.clip)) {
            SampleClip(skeleton, *clip, time, local);
        } else {
            SampleClip(skeleton, SkeletalClip{}, 0.0f, local);
        }
        return;
    }
    std::vector<float> weights;
    if (state.kind == AnimatorStateKind::BlendTree1D) {
        ComputeBlendTreeWeights1D(state, AnimatorFloat(animator, state.blendParameter), weights);
    } else {
        ComputeBlendTreeWeights2D(
            state,
            AnimatorFloat(animator, state.blendParameter),
            AnimatorFloat(animator, state.blendParameterY),
            weights);
    }
    std::vector<std::vector<JointPose>> poses;
    poses.reserve(state.motions.size());
    for (const BlendTreeMotion& motion : state.motions) {
        std::vector<JointPose> pose;
        if (const SkeletalClip* clip = skeleton.FindClip(motion.clip)) {
            SampleClip(skeleton, *clip, time, pose);
        } else {
            SampleClip(skeleton, SkeletalClip{}, 0.0f, pose);
        }
        poses.push_back(std::move(pose));
    }
    BlendJointPosesWeighted(poses, weights, local);
}

int RootJointIndex(const Skeleton& skeleton) {
    for (std::size_t index = 0; index < skeleton.joints.size(); ++index) {
        if (skeleton.joints[index].parent < 0) {
            return static_cast<int>(index);
        }
    }
    return skeleton.joints.empty() ? -1 : 0;
}

void ExtractRootMotionDelta(const JointPose& from, const JointPose& to, glm::vec3& translation, glm::quat& rotation) {
    translation = to.translation - from.translation;
    rotation = to.rotation * glm::inverse(from.rotation);
    if (glm::dot(rotation, rotation) > 1.0e-8f) {
        rotation = glm::normalize(rotation);
    } else {
        rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    }
}

void ZeroRootMotionInPose(const Skeleton& skeleton, std::vector<JointPose>& local) {
    const int root = RootJointIndex(skeleton);
    if (root < 0 || static_cast<std::size_t>(root) >= local.size()) {
        return;
    }
    local[static_cast<std::size_t>(root)].translation = skeleton.joints[static_cast<std::size_t>(root)].translation;
}

namespace {
glm::vec3 MatTranslation(const glm::mat4& matrix) {
    return glm::vec3(matrix[3]);
}

glm::quat RotationBetween(const glm::vec3& from, const glm::vec3& to) {
    const glm::vec3 a = glm::normalize(from);
    const glm::vec3 b = glm::normalize(to);
    const float cosTheta = std::clamp(glm::dot(a, b), -1.0f, 1.0f);
    if (cosTheta > 1.0f - 1.0e-6f) {
        return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    }
    if (cosTheta < -1.0f + 1.0e-6f) {
        glm::vec3 axis = glm::cross(glm::vec3(1.0f, 0.0f, 0.0f), a);
        if (glm::dot(axis, axis) < 1.0e-6f) {
            axis = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), a);
        }
        return glm::angleAxis(glm::pi<float>(), glm::normalize(axis));
    }
    const glm::vec3 axis = glm::cross(a, b);
    const float s = std::sqrt((1.0f + cosTheta) * 2.0f);
    return glm::normalize(glm::quat(s * 0.5f, axis.x / s, axis.y / s, axis.z / s));
}
}  // namespace

void SolveTwoBoneIk(
    const Skeleton& skeleton,
    int root,
    int mid,
    int tip,
    const glm::vec3& targetModel,
    const glm::vec3& hintModel,
    float weight,
    std::vector<JointPose>& local) {
    const float amount = std::clamp(weight, 0.0f, 1.0f);
    if (amount <= 1.0e-8f || root < 0 || mid < 0 || tip < 0) {
        return;
    }
    if (static_cast<std::size_t>(root) >= local.size() || static_cast<std::size_t>(mid) >= local.size() ||
        static_cast<std::size_t>(tip) >= local.size()) {
        return;
    }

    const glm::vec3 midLocalOffset = local[static_cast<std::size_t>(mid)].translation;
    const glm::vec3 tipLocalOffset = local[static_cast<std::size_t>(tip)].translation;
    const float upperLen = glm::length(midLocalOffset);
    const float lowerLen = glm::length(tipLocalOffset);
    if (upperLen <= 1.0e-6f || lowerLen <= 1.0e-6f) {
        return;
    }

    std::vector<glm::mat4> worlds;
    BuildJointWorlds(skeleton, local, worlds);
    const glm::vec3 rootPos = MatTranslation(worlds[static_cast<std::size_t>(root)]);

    glm::vec3 toTarget = targetModel - rootPos;
    float targetLen = glm::length(toTarget);
    if (targetLen <= 1.0e-6f) {
        return;
    }
    const float maxLen = upperLen + lowerLen - 1.0e-4f;
    const float minLen = std::abs(upperLen - lowerLen) + 1.0e-4f;
    targetLen = std::clamp(targetLen, minLen, maxLen);
    const glm::vec3 targetDir = glm::normalize(toTarget);

    glm::vec3 bendAxis = glm::cross(targetDir, hintModel - rootPos);
    if (glm::dot(bendAxis, bendAxis) <= 1.0e-8f) {
        bendAxis = glm::cross(targetDir, glm::vec3(0.0f, 0.0f, 1.0f));
        if (glm::dot(bendAxis, bendAxis) <= 1.0e-8f) {
            bendAxis = glm::cross(targetDir, glm::vec3(1.0f, 0.0f, 0.0f));
        }
    }
    bendAxis = glm::normalize(bendAxis);

    const float cosRoot = std::clamp(
        (upperLen * upperLen + targetLen * targetLen - lowerLen * lowerLen) / (2.0f * upperLen * targetLen),
        -1.0f,
        1.0f);
    const float rootOff = std::acos(cosRoot);
    const glm::vec3 desiredMid = rootPos + glm::normalize(glm::angleAxis(rootOff, bendAxis) * targetDir) * upperLen;
    const glm::vec3 desiredTip = rootPos + targetDir * targetLen;

    auto parentWorldOf = [&](int joint) -> glm::mat4 {
        const int parent = skeleton.joints[static_cast<std::size_t>(joint)].parent;
        if (parent >= 0) {
            return worlds[static_cast<std::size_t>(parent)];
        }
        return skeleton.joints[static_cast<std::size_t>(joint)].ancestorWorld;
    };

    auto setAimFromChildOffset = [&](int joint, const glm::vec3& childOffsetLocal, const glm::vec3& desiredChildWorld) {
        const glm::mat4 parentWorld = parentWorldOf(joint);
        const glm::quat parentRot = glm::normalize(glm::quat_cast(parentWorld));
        const glm::vec3 jointPos =
            MatTranslation(parentWorld * glm::translate(glm::mat4(1.0f), local[static_cast<std::size_t>(joint)].translation));
        const glm::vec3 desiredDirWorld = desiredChildWorld - jointPos;
        if (glm::dot(desiredDirWorld, desiredDirWorld) <= 1.0e-8f ||
            glm::dot(childOffsetLocal, childOffsetLocal) <= 1.0e-8f) {
            return;
        }
        // Convert desired world direction into the joint's parent space, then cancel the
        // joint translation so the local rotation aims the child offset.
        const glm::vec3 desiredDirParent = glm::normalize(glm::inverse(parentRot) * glm::normalize(desiredDirWorld));
        const glm::quat desiredLocal = RotationBetween(glm::normalize(childOffsetLocal), desiredDirParent);
        JointPose& pose = local[static_cast<std::size_t>(joint)];
        pose.rotation = glm::normalize(glm::slerp(pose.rotation, desiredLocal, amount));
    };

    setAimFromChildOffset(root, midLocalOffset, desiredMid);
    BuildJointWorlds(skeleton, local, worlds);
    setAimFromChildOffset(mid, tipLocalOffset, desiredTip);
}

void SolveLookAtIk(
    const Skeleton& skeleton,
    int bone,
    const glm::vec3& targetModel,
    float weight,
    float maxYawDegrees,
    float maxPitchDegrees,
    std::vector<JointPose>& local) {
    const float amount = std::clamp(weight, 0.0f, 1.0f);
    if (amount <= 1.0e-8f || bone < 0 || static_cast<std::size_t>(bone) >= local.size()) {
        return;
    }
    std::vector<glm::mat4> worlds;
    BuildJointWorlds(skeleton, local, worlds);
    const glm::vec3 origin = MatTranslation(worlds[static_cast<std::size_t>(bone)]);
    glm::vec3 toTarget = targetModel - origin;
    if (glm::dot(toTarget, toTarget) <= 1.0e-8f) {
        return;
    }
    toTarget = glm::normalize(toTarget);

    glm::mat4 parentWorld(1.0f);
    const int parent = skeleton.joints[static_cast<std::size_t>(bone)].parent;
    if (parent >= 0) {
        parentWorld = worlds[static_cast<std::size_t>(parent)];
    } else {
        parentWorld = skeleton.joints[static_cast<std::size_t>(bone)].ancestorWorld;
    }
    const glm::quat parentRot = glm::normalize(glm::quat_cast(parentWorld));
    const glm::vec3 localDir = glm::normalize(glm::inverse(parentRot) * toTarget);

    float yaw = std::atan2(localDir.x, localDir.z);
    float pitch = std::asin(std::clamp(localDir.y, -1.0f, 1.0f));
    const float maxYaw = glm::radians(std::max(maxYawDegrees, 0.0f));
    const float maxPitch = glm::radians(std::max(maxPitchDegrees, 0.0f));
    yaw = std::clamp(yaw, -maxYaw, maxYaw);
    pitch = std::clamp(pitch, -maxPitch, maxPitch);
    const glm::quat desiredLocal = glm::normalize(glm::quat(glm::vec3(pitch, yaw, 0.0f)));
    local[static_cast<std::size_t>(bone)].rotation =
        glm::normalize(glm::slerp(local[static_cast<std::size_t>(bone)].rotation, desiredLocal, amount));
}

glm::vec3 SkinPosition(
    const glm::vec3& position,
    const glm::uvec4& joints,
    const glm::vec4& weights,
    std::span<const glm::mat4> palette) {
    const float sum = weights.x + weights.y + weights.z + weights.w;
    if (sum <= 1.0e-8f || palette.empty()) {
        return position;
    }
    const auto weighted = [&](std::uint32_t joint, float weight) {
        if (weight == 0.0f || joint >= palette.size()) {
            return glm::mat4(0.0f);
        }
        return palette[joint] * weight;
    };
    const glm::mat4 skin = weighted(joints.x, weights.x) + weighted(joints.y, weights.y) + weighted(joints.z, weights.z) +
        weighted(joints.w, weights.w);
    return glm::vec3(skin * glm::vec4(position, 1.0f));
}
}  // namespace hyko
