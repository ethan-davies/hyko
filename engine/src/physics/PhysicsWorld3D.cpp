#include "hyko/PhysicsWorld3D.h"

#include "physics/PhysicsWorld3DImpl.h"

#include "hyko/EventBus.h"
#include "hyko/Events.h"
#include "hyko/Log.h"
#include "hyko/Mesh.h"
#include "hyko/Scene.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hyko {
PhysicsWorld3D::PhysicsWorld3D()
    : m_Impl(std::make_unique<Impl>()) {}

PhysicsWorld3D::~PhysicsWorld3D() = default;

void PhysicsWorld3D::SetAssetResolver(AssetResolver resolver) {
    m_Impl->resolver = std::move(resolver);
    m_Impl->meshCache.clear();
}

void PhysicsWorld3D::SetGravity(glm::vec3 gravity) {
    m_Impl->gravity = gravity;
    m_Impl->system.SetGravity(ToJolt(gravity));
}

glm::vec3 PhysicsWorld3D::Gravity() const {
    return m_Impl->gravity;
}

void PhysicsWorld3D::SetFixedDeltaTime(float fixedDt) {
    m_Impl->fixedDeltaTime = std::clamp(fixedDt, 1.0f / 240.0f, 0.1f);
}

float PhysicsWorld3D::FixedDeltaTime() const {
    return m_Impl->fixedDeltaTime;
}

void PhysicsWorld3D::Step(Scene& scene, float dt, EventBus* events, FixedStepCallback beforeStep, void* user) {
    if (dt < 0.0f) {
        dt = 0.0f;
    }
    if (!m_Impl->lastSceneSettings || *m_Impl->lastSceneSettings != scene.Physics3D()) {
        m_Impl->lastSceneSettings = scene.Physics3D();
        SetGravity(scene.Physics3D().gravity);
        SetFixedDeltaTime(scene.Physics3D().fixedDeltaTime);
    }
    const float stepDt = m_Impl->fixedDeltaTime;
    m_Impl->contacts.clear();
    m_Impl->Reconcile(scene);
    for (Impl::Record& record : m_Impl->records) {
        record.stepSampled = false;
    }
    m_Impl->NoteDynamicPoses(false);
    m_Impl->accumulator += dt;
    int steps = 0;
    while (m_Impl->accumulator >= stepDt && steps < kMaxFixedSteps) {
        if (beforeStep != nullptr) {
            beforeStep(user, stepDt);
            m_Impl->Reconcile(scene);
        }
        m_Impl->system.Update(stepDt, 1, &m_Impl->tempAllocator, &m_Impl->jobs);
        m_Impl->NoteDynamicPoses(true);
        m_Impl->StepCharacters(scene, stepDt);
        m_Impl->accumulator -= stepDt;
        ++steps;
    }
    if (steps == kMaxFixedSteps && m_Impl->accumulator > stepDt) {
        m_Impl->accumulator = stepDt;
    }
    m_Impl->WriteBodyPoses(scene, steps);
    m_Impl->Publish(events);
}

float PhysicsWorld3D::InterpolationAlpha() const {
    const float step = m_Impl->fixedDeltaTime;
    if (!(step > 0.0f)) {
        return 0.0f;
    }
    return std::clamp(m_Impl->accumulator / step, 0.0f, 1.0f);
}

const std::vector<PhysicsWorld3D::Touch>& PhysicsWorld3D::Contacts() const {
    return m_Impl->contacts;
}
}  // namespace hyko
