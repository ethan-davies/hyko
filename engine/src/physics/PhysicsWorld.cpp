#include "hyko/PhysicsWorld.h"

#include "physics/PhysicsWorldImpl.h"

#include "hyko/Events.h"
#include "hyko/EventBus.h"
#include "hyko/Scene.h"

#include <box2d/box2d.h>

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hyko {
PhysicsWorld::PhysicsWorld()
    : m_Impl(std::make_unique<Impl>()) {}

PhysicsWorld::~PhysicsWorld() = default;

void PhysicsWorld::Step(Scene& scene, float dt, EventBus* events, FixedStepCallback beforeStep, void* user) {
    if (dt < 0.0f) {
        dt = 0.0f;
    }
    if (!m_Impl->lastSceneSettings || *m_Impl->lastSceneSettings != scene.Physics2D()) {
        m_Impl->lastSceneSettings = scene.Physics2D();
        SetGravity(scene.Physics2D().gravity);
        SetFixedDeltaTime(scene.Physics2D().fixedDeltaTime);
    }
    const float stepDt = m_Impl->fixedDeltaTime;
    m_Impl->contacts.clear();
    m_Impl->Reconcile(scene);
    for (Impl::Record& record : m_Impl->records) {
        record.stepSampled = false;
    }
    m_Impl->NoteBodyPoses(false);
    m_Impl->accumulator += dt;
    int steps = 0;
    while (m_Impl->accumulator >= stepDt && steps < kMaxFixedSteps) {
        if (beforeStep != nullptr) {
            beforeStep(user, stepDt);
            m_Impl->Reconcile(scene);
        }
        b2World_Step(m_Impl->world, stepDt, kSubSteps);
        m_Impl->NoteBodyPoses(true);
        m_Impl->CollectEvents(events);
        m_Impl->accumulator -= stepDt;
        ++steps;
    }
    if (steps == kMaxFixedSteps && m_Impl->accumulator > stepDt) {
        m_Impl->accumulator = stepDt;
    }
    m_Impl->WritePoses(scene, steps);
}

float PhysicsWorld::InterpolationAlpha() const {
    const float step = m_Impl->fixedDeltaTime;
    if (!(step > 0.0f)) {
        return 0.0f;
    }
    return std::clamp(m_Impl->accumulator / step, 0.0f, 1.0f);
}
}  // namespace hyko
