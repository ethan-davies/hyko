#include "hyko/Scene.h"

#include "hyko/ActionMap.h"
#include "hyko/AudioEngine.h"
#include "hyko/EventBus.h"
#include "hyko/Events.h"
#include "hyko/Font.h"
#include "hyko/Camera.h"
#include "hyko/Frustum.h"
#include "hyko/Mesh.h"
#include "hyko/PhysicsWorld3D.h"
#include "hyko/Renderer2D.h"
#include "hyko/Renderer3D.h"
#include "hyko/ResourceManager.h"
#include "hyko/Shader.h"
#include "hyko/Shading.h"
#include "hyko/Sound.h"
#include "hyko/SpriteAsset.h"

#include "scene/SceneDetail.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat3x3.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <random>
#include <span>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hyko {
namespace {
const AnimatorParameter* FindParameter(const AnimatorComponent& animator, const std::string& name) {
    for (const AnimatorParameter& parameter : animator.parameters) {
        if (parameter.name == name) {
            return &parameter;
        }
    }
    return nullptr;
}

AnimatorParameter* FindParameter(AnimatorComponent& animator, const std::string& name) {
    for (AnimatorParameter& parameter : animator.parameters) {
        if (parameter.name == name) {
            return &parameter;
        }
    }
    return nullptr;
}

const AnimatorState* FindState(const AnimatorComponent& animator, const std::string& name) {
    for (const AnimatorState& state : animator.states) {
        if (state.name == name) {
            return &state;
        }
    }
    return nullptr;
}

bool ConditionMatches(const AnimatorCondition& condition, const AnimatorComponent& animator) {
    const AnimatorParameter* parameter = FindParameter(animator, condition.parameter);
    if (parameter == nullptr) {
        return false;
    }
    switch (condition.op) {
    case AnimatorCompare::Greater:
        return parameter->type == AnimatorParamType::Float && parameter->number > condition.threshold;
    case AnimatorCompare::Less:
        return parameter->type == AnimatorParamType::Float && parameter->number < condition.threshold;
    case AnimatorCompare::True:
        if (parameter->type == AnimatorParamType::Trigger) {
            return parameter->trigger;
        }
        return parameter->type == AnimatorParamType::Bool && parameter->boolean;
    case AnimatorCompare::False:
        return parameter->type == AnimatorParamType::Bool && !parameter->boolean;
    }
    return false;
}

void ApplyClip(Entity& entity, const std::string& clip, bool restart) {
    if (!entity.sprite) {
        return;
    }
    if (!restart && entity.sprite->animation == clip) {
        return;
    }
    entity.sprite->animation = clip;
    if (restart) {
        entity.sprite->frame = 0;
        entity.sprite->accumulator = 0.0f;
    }
}

bool ConditionsMatch(const AnimatorTransition& transition, const AnimatorComponent& animator) {
    for (const AnimatorCondition& condition : transition.conditions) {
        if (!ConditionMatches(condition, animator)) {
            return false;
        }
    }
    return true;
}

float ClipDuration(const Entity& entity, const std::string& clipName, const ResourceManager& resources) {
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

bool EventAtStart(float time) {
    return time <= 1.0e-4f;
}

template <typename Emit>
void EmitRange(const AnimatorState& state, float from, float to, Emit& emit) {
    if (!(to > from)) {
        return;
    }
    for (const AnimationEvent& event : state.events) {
        if (event.name.empty() || EventAtStart(event.time)) {
            continue;
        }
        if (event.time > from && event.time <= to + 1.0e-4f) {
            emit(event.name);
        }
    }
}

template <typename Emit>
void EmitStart(const AnimatorState& state, Emit& emit) {
    for (const AnimationEvent& event : state.events) {
        if (!event.name.empty() && EventAtStart(event.time)) {
            emit(event.name);
        }
    }
}

// `prev` is the clock before this step. `delta` is seconds advanced at the state's speed.
// Entering fires events at time 0. A loop that lands on the boundary fires them again.
template <typename Emit>
void EmitCrossed(const AnimatorState& state, bool entered, float prev, float delta, float duration, bool loop, Emit& emit) {
    if (entered) {
        EmitStart(state, emit);
    }
    if (!(delta > 0.0f) || !(duration > 0.0f)) {
        return;
    }
    if (prev < 0.0f) {
        prev = 0.0f;
    }
    if (!loop) {
        EmitRange(state, prev, std::min(prev + delta, duration), emit);
        return;
    }
    if (prev > duration) {
        prev = std::fmod(prev, duration);
    }
    if (prev + delta < duration) {
        EmitRange(state, prev, prev + delta, emit);
        return;
    }
    if (prev < duration) {
        EmitRange(state, prev, duration, emit);
    }
    float leftover = prev + delta - duration;
    if (leftover < 0.0f) {
        leftover = 0.0f;
    }
    const int extra = std::min(static_cast<int>(std::floor(leftover / duration)), 256);
    const float rem = leftover - static_cast<float>(extra) * duration;
    for (int index = 0; index < extra; ++index) {
        EmitStart(state, emit);
        EmitRange(state, 0.0f, duration, emit);
    }
    EmitStart(state, emit);
    if (rem > 1.0e-5f) {
        EmitRange(state, 0.0f, rem, emit);
    }
}

bool ExitReached(bool loop, float exitTime, float duration, float prev, float delta, float newTime) {
    if (!(duration > 0.0f)) {
        return false;
    }
    const float exitNorm = std::clamp(exitTime, 0.0f, 1.0f);
    if (!loop && exitNorm >= 0.999f) {
        return newTime >= duration - 1.0e-4f;
    }
    if (loop && exitNorm >= 0.999f) {
        return prev + delta >= duration - 1.0e-4f;
    }
    const float mark = exitNorm * duration;
    if (!loop) {
        return newTime + 1.0e-4f >= mark;
    }
    if (newTime + 1.0e-4f >= mark) {
        return true;
    }
    return prev + delta >= duration - 1.0e-4f;
}
}  // namespace

void Scene::Update(
    float dt,
    const ResourceManager& resources,
    const ViewportPointer& pointer,
    const ActionMap* actions,
    const Camera* view,
    EventBus* events,
    const PhysicsWorld3D* physics) {
    m_Pointer = pointer;
    if (dt < 0.0f) {
        dt = 0.0f;
    }
    m_AnimationEvents.clear();

    AdvanceAnimators(dt, resources);

    for (Entity& entity : m_Entities) {
        if (!entity.sprite || entity.sprite->asset.IsNull() || !IsActiveInHierarchy(entity.id)) {
            continue;
        }
        SpriteComponent& sprite = *entity.sprite;
        if (sprite.animation.empty() && sprite.blendAnimation.empty()) {
            continue;
        }
        const SpriteAsset* asset = resources.Get(sprite.asset);
        if (asset == nullptr || dt <= 0.0f) {
            continue;
        }
        float speed = 1.0f;
        bool loop = true;
        float blendSpeed = entity.animator ? entity.animator->previousSpeed : 1.0f;
        bool blendLoop = entity.animator ? entity.animator->previousLoop : true;
        if (entity.animator) {
            for (const AnimatorState& state : entity.animator->states) {
                if (state.name == entity.animator->current) {
                    speed = state.speed;
                    loop = state.loop;
                    break;
                }
            }
        }
        const auto advance = [](int& frame, float& accumulator, const SpriteClip* clip, float step, bool looping) {
            if (clip == nullptr || clip->frames.empty() || step <= 0.0f) {
                return;
            }
            const float fps = clip->framesPerSecond;
            if (fps <= 0.0f) {
                return;
            }
            const int count = static_cast<int>(clip->frames.size());
            if (frame < 0) {
                frame = 0;
            }
            if (!looping && frame >= count - 1) {
                frame = count - 1;
                accumulator = 0.0f;
                return;
            }
            accumulator += step;
            const float frameDuration = 1.0f / fps;
            while (accumulator >= frameDuration) {
                accumulator -= frameDuration;
                if (frame + 1 >= count) {
                    if (looping) {
                        frame = 0;
                    } else {
                        frame = count - 1;
                        accumulator = 0.0f;
                        break;
                    }
                } else {
                    ++frame;
                }
            }
        };
        if (!sprite.animation.empty()) {
            const SpriteClip* clip = asset->FindClip(sprite.animation);
            const float fps = sprite.framesPerSecond > 0.0f
                ? sprite.framesPerSecond
                : (clip != nullptr ? clip->framesPerSecond : 0.0f);
            if (clip != nullptr && fps > 0.0f) {
                SpriteClip paced = *clip;
                paced.framesPerSecond = fps;
                advance(sprite.frame, sprite.accumulator, &paced, dt * std::max(speed, 0.0f), loop);
            }
        }
        if (!sprite.blendAnimation.empty() && sprite.blendWeight < 1.0f) {
            const SpriteClip* clip = asset->FindClip(sprite.blendAnimation);
            const float fps = sprite.framesPerSecond > 0.0f
                ? sprite.framesPerSecond
                : (clip != nullptr ? clip->framesPerSecond : 0.0f);
            if (clip != nullptr && fps > 0.0f) {
                SpriteClip paced = *clip;
                paced.framesPerSecond = fps;
                advance(sprite.blendFrame, sprite.blendAccumulator, &paced, dt * std::max(blendSpeed, 0.0f), blendLoop);
            }
        }
    }

    SimulateParticles(dt);
    UpdateCamera2D(dt, view);
    UpdateCamera3D(dt, physics);
    UpdateUi(actions, view, events);
}


void Scene::BeginPlay() {
    m_UiFocus = kNullEntity;
    m_UiHoldLeft = false;
    m_UiHoldRight = false;
    m_UiHoldUp = false;
    m_UiHoldDown = false;
    m_UiHoldSubmit = false;
    m_UiHoldClick = false;
    m_ParticlePools.clear();
    m_AudioVoices.clear();
    m_AnimationEvents.clear();
    for (Entity& entity : m_Entities) {
        if (entity.animator) {
            entity.animator->current.clear();
            entity.animator->time = 0.0f;
            entity.animator->previousTime = 0.0f;
            entity.animator->previous.clear();
            entity.animator->blend = 1.0f;
            entity.animator->blendDuration = 0.0f;
            entity.animator->blendElapsed = 0.0f;
            entity.animator->previousLoop = true;
            entity.animator->previousSpeed = 1.0f;
            entity.animator->previousState.clear();
            for (AnimatorParameter& parameter : entity.animator->parameters) {
                parameter.trigger = false;
            }
        }
        if (entity.sprite) {
            entity.sprite->blendAnimation.clear();
            entity.sprite->blendFrame = 0;
            entity.sprite->blendAccumulator = 0.0f;
            entity.sprite->blendWeight = 1.0f;
        }
        if (entity.ui) {
            entity.ui->hovered = false;
            entity.ui->focused = false;
            entity.ui->pressed = false;
            entity.ui->clicked = false;
        }
        if (entity.audioSource) {
            entity.audioSource->voice = {};
            entity.audioSource->started = false;
        }
        if (entity.camera2D) {
            entity.camera2D->trauma = 0.0f;
            entity.camera2D->shakeTime = 0.0f;
            entity.camera2D->shakeOffset = glm::vec2(0.0f);
            entity.camera2D->shakeAngleRadians = 0.0f;
        }
        if (entity.camera3D) {
            entity.camera3D->trauma = 0.0f;
            entity.camera3D->shakeTime = 0.0f;
            entity.camera3D->shakeOffset = glm::vec3(0.0f);
            entity.camera3D->shakeEuler = glm::vec3(0.0f);
            entity.camera3D->hasPose = false;
            entity.camera3D->currentDistance = entity.camera3D->distance;
        }
    }
}

void Scene::UpdateAudio(AudioEngine& audio, const ResourceManager& resources, const Camera& listener) {
    audio.SetListener(listener.Position(), listener.Forward(), listener.Up());

    for (auto it = m_AudioVoices.begin(); it != m_AudioVoices.end();) {
        const Entity* entity = Find(it->first);
        if (entity == nullptr || !entity->audioSource || !IsActiveInHierarchy(entity->id)) {
            audio.Stop(it->second);
            it = m_AudioVoices.erase(it);
        } else {
            ++it;
        }
    }

    for (Entity& entity : m_Entities) {
        if (!entity.audioSource) {
            continue;
        }
        AudioSourceComponent& source = *entity.audioSource;
        if (!IsActiveInHierarchy(entity.id)) {
            if (!source.voice.IsNull()) {
                audio.Stop(source.voice);
                source.voice = {};
            }
            m_AudioVoices.erase(entity.id);
            continue;
        }

        const glm::vec3 worldPos = GetWorldTransform(entity.id).position;
        if (source.playOnStart && !source.started && source.voice.IsNull()) {
            const Sound* clip = resources.Get(source.sound);
            if (clip != nullptr) {
                SpatialAudioParams spatial;
                spatial.position = worldPos;
                spatial.minDistance = source.minDistance;
                spatial.maxDistance = source.maxDistance;
                spatial.rolloff = source.rolloff;
                spatial.model = source.rolloffModel;
                spatial.enabled = source.spatial;

                const std::string_view label = entity.name.empty() ? std::string_view("AudioSource") : std::string_view(entity.name);
                source.voice = audio.PlaySpatial(*clip, source.volume, source.loop, source.bus, spatial, label);
                if (!source.voice.IsNull()) {
                    audio.SetPitch(source.voice, source.pitch);
                    m_AudioVoices[entity.id] = source.voice;
                }
            }
            source.started = true;
            continue;
        }

        if (!source.voice.IsNull()) {
            if (!audio.IsPlaying(source.voice)) {
                source.voice = {};
                m_AudioVoices.erase(entity.id);
            } else {
                audio.SetVolume(source.voice, source.volume);
                audio.SetPitch(source.voice, source.pitch);
                audio.SetLooping(source.voice, source.loop);
                audio.SetSpatializationEnabled(source.voice, source.spatial);
                audio.SetPosition(source.voice, worldPos);
                audio.SetDistanceAttenuation(
                    source.voice,
                    source.minDistance,
                    source.maxDistance,
                    source.rolloff,
                    source.rolloffModel);
                m_AudioVoices[entity.id] = source.voice;
            }
        }
    }
}

void Scene::AdvanceAnimators(float dt, const ResourceManager& resources) {
    const auto wrap = [](float time, float duration, bool loop) {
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
    };

    for (Entity& entity : m_Entities) {
        if (!entity.animator || !IsActiveInHierarchy(entity.id)) {
            continue;
        }
        AnimatorComponent& animator = *entity.animator;
        auto emit = [&](const std::string& name) {
            if (!name.empty()) {
                m_AnimationEvents.push_back(AnimationNotification{entity.id, name});
            }
        };
        const bool starting = animator.current.empty();
        if (animator.current.empty()) {
            animator.current = animator.entry;
            if (animator.current.empty() && !animator.states.empty()) {
                animator.current = animator.states.front().name;
            }
        }
        const AnimatorState* state = FindState(animator, animator.current);
        if (state == nullptr) {
            continue;
        }

        const auto take = [&](const AnimatorTransition& transition, const AnimatorState& from, float outgoingTime) {
            const bool changed = transition.to != animator.current;
            if (changed) {
                animator.previous = from.clip;
                animator.previousState = from.name;
                animator.previousTime = outgoingTime;
                animator.previousLoop = from.loop;
                animator.previousSpeed = from.speed;
                animator.time = 0.0f;
                animator.blendElapsed = 0.0f;
                animator.blendDuration = std::max(0.0f, transition.blendDuration);
                animator.blend = animator.blendDuration > 0.0f ? 0.0f : 1.0f;
                if (entity.sprite && animator.blend < 1.0f) {
                    entity.sprite->blendAnimation = entity.sprite->animation;
                    entity.sprite->blendFrame = entity.sprite->frame;
                    entity.sprite->blendAccumulator = entity.sprite->accumulator;
                    entity.sprite->blendWeight = 0.0f;
                }
            }
            animator.current = transition.to;
            for (const AnimatorCondition& condition : transition.conditions) {
                if (condition.op != AnimatorCompare::True) {
                    continue;
                }
                AnimatorParameter* parameter = FindParameter(animator, condition.parameter);
                if (parameter != nullptr && parameter->type == AnimatorParamType::Trigger) {
                    parameter->trigger = false;
                }
            }
            return changed;
        };

        const AnimatorTransition* immediate = nullptr;
        for (const AnimatorTransition& transition : state->transitions) {
            if (transition.to.empty() || transition.hasExitTime || transition.conditions.empty()) {
                continue;
            }
            if (ConditionsMatch(transition, animator)) {
                immediate = &transition;
                break;
            }
        }

        bool switched = false;
        bool entered = starting;
        if (immediate != nullptr) {
            const float outgoing = animator.time;
            switched = take(*immediate, *state, outgoing);
            if (switched) {
                entered = true;
            }
        }

        const AnimatorState* landed = FindState(animator, animator.current);
        if (landed != nullptr) {
            ApplyClip(entity, landed->clip, switched || starting);
        }

        const float playedFrom = switched ? 0.0f : animator.time;
        const float speed = landed != nullptr ? std::max(landed->speed, 0.0f) : 1.0f;
        const float delta = dt * speed;
        animator.time += delta;
        float duration = 0.0f;
        if (landed != nullptr) {
            duration = ClipDuration(entity, landed->clip, resources);
            if (duration > 0.0f) {
                animator.time = wrap(animator.time, duration, landed->loop);
            }
            EmitCrossed(*landed, entered, playedFrom, delta, duration, landed->loop, emit);
        }

        if (!switched && landed != nullptr) {
            const AnimatorTransition* exitTaken = nullptr;
            for (const AnimatorTransition& transition : landed->transitions) {
                if (transition.to.empty() || !transition.hasExitTime) {
                    continue;
                }
                if (!ExitReached(landed->loop, transition.exitTime, duration, playedFrom, delta, animator.time)) {
                    continue;
                }
                if (!ConditionsMatch(transition, animator)) {
                    continue;
                }
                exitTaken = &transition;
                break;
            }
            if (exitTaken != nullptr) {
                const bool changed = take(*exitTaken, *landed, playedFrom);
                if (changed) {
                    const AnimatorState* next = FindState(animator, animator.current);
                    if (next != nullptr) {
                        const float nextSpeed = std::max(next->speed, 0.0f);
                        const float nextDelta = dt * nextSpeed;
                        animator.time = nextDelta;
                        const float nextDuration = ClipDuration(entity, next->clip, resources);
                        if (nextDuration > 0.0f) {
                            animator.time = wrap(animator.time, nextDuration, next->loop);
                        }
                        ApplyClip(entity, next->clip, true);
                        EmitCrossed(*next, true, 0.0f, nextDelta, nextDuration, next->loop, emit);
                    }
                }
            }
        }

        if (animator.blendDuration > 0.0f && animator.blend < 1.0f) {
            animator.blendElapsed += dt;
            animator.blend = std::min(1.0f, animator.blendElapsed / animator.blendDuration);
            animator.previousTime += dt * std::max(animator.previousSpeed, 0.0f);
        } else {
            animator.blend = 1.0f;
        }

        const Skeleton* skeleton = nullptr;
        if (entity.mesh) {
            if (const Mesh* mesh = resources.Get(entity.mesh->mesh)) {
                if (!mesh->GetSkeleton().empty()) {
                    skeleton = &mesh->GetSkeleton();
                }
            }
        }
        if (skeleton != nullptr && !animator.previous.empty()) {
            if (const SkeletalClip* clip = skeleton->FindClip(animator.previous)) {
                animator.previousTime = wrap(animator.previousTime, clip->duration, animator.previousLoop);
            }
        }
        if (entity.sprite) {
            entity.sprite->blendWeight = animator.blend;
            if (animator.blend >= 1.0f) {
                entity.sprite->blendAnimation.clear();
                entity.sprite->blendFrame = 0;
                entity.sprite->blendAccumulator = 0.0f;
            }
        }
    }
}
}  // namespace hyko
