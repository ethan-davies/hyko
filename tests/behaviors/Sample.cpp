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

struct AnimationListener : hyko::Behavior {
    int hits = 0;
    std::string last;

    void OnAnimationEvent(hyko::Context&, std::string_view name) override {
        hits += 1;
        last = std::string(name);
    }
};

HYKO_BEHAVIOR(AnimationListener, HYKO_FIELD(hits), HYKO_FIELD(last));

HYKO_EXPORT_BEHAVIORS()
