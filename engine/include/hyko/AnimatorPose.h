#pragma once

#include "hyko/Mesh.h"

#include <vector>

namespace hyko {

struct Entity;
class ResourceManager;
class Scene;

float AnimatorStateDuration(
    const Skeleton* skeleton,
    const AnimatorState& state,
    const Entity& entity,
    const ResourceManager& resources);

// Full pose: base layer (+ crossfade) → additional layers → IK → optional root zeroing.
void EvaluateAnimatorPose(
    const Entity& entity,
    const Skeleton& skeleton,
    const Scene* scene,
    std::vector<JointPose>& local);

}  // namespace hyko
