#include "hyko/Behavior.h"

struct Sample : hyko::Behavior {
    float speed = 1.0f;
    int ticks = 0;

    void OnUpdate(hyko::Context& ctx, float dt) override {
        const hyko::EntityId id = ctx.Entity();
        hyko::Vec2 position = ctx.Position(id);
        position.x += speed * dt;
        ctx.SetPosition(id, position);
        ticks += 1;
    }
};

HYKO_BEHAVIOR(Sample, HYKO_FIELD(speed), HYKO_FIELD(ticks));

HYKO_EXPORT_BEHAVIORS()
