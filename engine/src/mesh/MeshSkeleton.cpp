#include "hyko/Mesh.h"

#include "mesh/MeshBuild.h"

#include "hyko/Log.h"

#include <glad/gl.h>

#include <cgltf.h>

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/mat4x4.hpp>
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

void BuildBonePalette(const Skeleton& skeleton, std::span<const JointPose> local, std::vector<glm::mat4>& palette) {
    const std::size_t count = skeleton.joints.size();
    palette.assign(count, glm::mat4(1.0f));
    if (count == 0) {
        return;
    }
    std::vector<glm::mat4> worlds(count, glm::mat4(1.0f));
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
    const float det = glm::determinant(skeleton.meshBindWorld);
    const glm::mat4 toMesh = std::abs(det) > 1.0e-8f ? glm::inverse(skeleton.meshBindWorld) : glm::mat4(1.0f);
    for (std::size_t index = 0; index < count; ++index) {
        palette[index] = toMesh * worlds[index] * skeleton.joints[index].inverseBind;
    }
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
