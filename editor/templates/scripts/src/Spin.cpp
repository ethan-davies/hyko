#include "hyko/Behavior.h"

namespace {

constexpr float kDegreesToRadians = 0.0174532925f;

struct Spin : hyko::Behavior {
    // Degrees per second.
    float speed = 90.0f;

    void OnUpdate(hyko::Context& ctx, float dt) override {
        const hyko::EntityId id = ctx.Entity();
        ctx.SetRotation(id, ctx.Rotation(id) + speed * dt * kDegreesToRadians);
    }
};

HYKO_BEHAVIOR(Spin, HYKO_FIELD(speed));

}  // namespace
