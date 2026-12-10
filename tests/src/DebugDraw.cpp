#include "hyko/Behavior.h"
#include "hyko/DebugDraw.h"
#include "hyko/Scene.h"
#include "hyko/ScriptRuntime.h"

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

#include <cmath>
#include <iostream>
#include <limits>

namespace {

int g_Failures = 0;

void Expect(bool condition, const char* expression) {
    if (condition) {
        return;
    }
    std::cerr << "FAIL " << expression << '\n';
    ++g_Failures;
}

#define CHECK(condition) Expect(static_cast<bool>(condition), #condition)

bool Near(const glm::vec3& value, const glm::vec3& expected) {
    return glm::dot(value - expected, value - expected) < 1.0e-8f;
}

bool HasEdge(const hyko::DebugDraw& draw, const glm::vec3& a, const glm::vec3& b) {
    for (const hyko::DebugSegment& segment : draw.Segments()) {
        if ((Near(segment.a, a) && Near(segment.b, b)) || (Near(segment.a, b) && Near(segment.b, a))) {
            return true;
        }
    }
    return false;
}

const glm::vec4 kWhite{1.0f, 1.0f, 1.0f, 1.0f};

void CheckShapes() {
    static_assert(hyko::DebugDraw::kCircleSegments == 32);
    static_assert(hyko::DebugDraw::kSphereSegments == 24);

    hyko::DebugDraw draw;
    draw.Line(glm::vec3(0.0f), glm::vec3(0.0f), kWhite, 0.0f);
    draw.Circle(glm::vec3(0.0f), 0.0f, kWhite, 0.0f);
    draw.Circle(glm::vec3(0.0f), -2.0f, kWhite, 0.0f);
    draw.Sphere(glm::vec3(0.0f), 0.0f, kWhite, 0.0f);
    draw.Rect(glm::vec2(0.0f), glm::vec2(0.0f), 0.0f, kWhite, 0.0f);
    draw.Box(glm::vec3(0.0f), glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), kWhite, 0.0f);
    CHECK(draw.Segments().empty());

    draw.Line(glm::vec3(0.0f), glm::vec3(1.0f, 0.0f, 0.0f), kWhite, std::numeric_limits<float>::quiet_NaN());
    CHECK(draw.Segments().size() == 1);
    CHECK(draw.Segments()[0].oneShot);
    draw.Clear();

    draw.Rect(glm::vec2(0.0f), glm::vec2(1.0f, 2.0f), 0.0f, kWhite, 0.0f);
    CHECK(draw.Segments().size() == 4);
    CHECK(HasEdge(draw, glm::vec3(-1.0f, -2.0f, 0.0f), glm::vec3(1.0f, -2.0f, 0.0f)));
    CHECK(HasEdge(draw, glm::vec3(1.0f, -2.0f, 0.0f), glm::vec3(1.0f, 2.0f, 0.0f)));
    draw.Clear();

    const glm::vec3 circleCenter(3.0f, 4.0f, 5.0f);
    draw.Circle(circleCenter, 2.0f, kWhite, 0.0f);
    CHECK(draw.Segments().size() == static_cast<std::size_t>(hyko::DebugDraw::kCircleSegments));
    bool touchesStart = false;
    for (const hyko::DebugSegment& segment : draw.Segments()) {
        if (Near(segment.a, circleCenter + glm::vec3(2.0f, 0.0f, 0.0f)) ||
            Near(segment.b, circleCenter + glm::vec3(2.0f, 0.0f, 0.0f))) {
            touchesStart = true;
        }
    }
    CHECK(touchesStart);
    draw.Clear();

    draw.Box(glm::vec3(0.0f), glm::vec3(1.0f, 2.0f, 3.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), kWhite, 0.0f);
    CHECK(draw.Segments().size() == 12);
    CHECK(HasEdge(draw, glm::vec3(-1.0f, -2.0f, -3.0f), glm::vec3(1.0f, -2.0f, -3.0f)));
    draw.Clear();

    draw.Sphere(glm::vec3(0.0f, 1.0f, 0.0f), 0.5f, kWhite, 0.0f);
    CHECK(draw.Segments().size() == static_cast<std::size_t>(hyko::DebugDraw::kSphereSegments) * 3);
    draw.Clear();

    draw.Line(glm::vec3(0.0f), glm::vec3(1.0f, 0.0f, 0.0f), kWhite, 0.0f);
    draw.Line(glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f), kWhite, 0.5f);
    draw.Expire(0.2f);
    CHECK(draw.Segments().size() == 1);
    CHECK(!draw.Segments()[0].oneShot);
    CHECK(std::abs(draw.Segments()[0].remaining - 0.3f) < 1.0e-4f);
    draw.Expire(0.3f);
    CHECK(draw.Segments().empty());
}

struct DebugPainter : hyko::Behavior {
    int frames = 0;

    void OnUpdate(hyko::Context& ctx, float) override {
        if (frames == 0) {
            ctx.DebugLine(hyko::Vec2{0.0f, 0.0f}, hyko::Vec2{1.0f, 0.0f});
            ctx.DebugRect({0.0f, 0.0f}, {1.0f, 2.0f});
            ctx.DebugCircle(hyko::Vec2{3.0f, 4.0f}, 2.0f);
            ctx.DebugBox({0.0f, 0.0f, 0.0f}, {1.0f, 2.0f, 3.0f});
            ctx.DebugSphere({0.0f, 1.0f, 0.0f}, 0.5f);
            ctx.DebugLine(hyko::Vec3{0.0f, 0.0f, 0.0f}, hyko::Vec3{0.0f, 0.0f, 2.0f}, hyko::kDebugColor, 1.0f);
        }
        frames += 1;
    }
};

HYKO_BEHAVIOR(DebugPainter);
HYKO_EXPORT_BEHAVIORS()

void RegisterAll(hyko::ScriptRuntime& runtime) {
    hyko::HykoRegisterApi api;
    api.user = &runtime;
    api.add = [](void* user, const hyko::HykoBehaviorDesc* desc) {
        static_cast<hyko::ScriptRuntime*>(user)->Register(*desc);
    };
    HykoRegister(&api);
}

void CheckScriptQueue() {
    hyko::Scene scene;
    hyko::ScriptRuntime runtime;
    hyko::ScriptRuntime::Services services;
    services.scene = &scene;
    runtime.Bind(std::move(services));
    RegisterAll(runtime);

    const hyko::EntityId id = scene.CreateEntity("Painter");
    hyko::ScriptComponent component;
    component.behavior = "DebugPainter";
    CHECK(runtime.FillDefaults(component));
    CHECK(scene.AddScript(id, std::move(component)));
    runtime.Start();
    CHECK(runtime.DebugOverlay().Segments().empty());

    runtime.Tick(0.25f);
    const std::size_t expected = 1 + 4 + static_cast<std::size_t>(hyko::DebugDraw::kCircleSegments) + 12 +
        static_cast<std::size_t>(hyko::DebugDraw::kSphereSegments) * 3 + 1;
    CHECK(runtime.DebugOverlay().Segments().size() == expected);
    CHECK(HasEdge(runtime.DebugOverlay(), glm::vec3(-1.0f, -2.0f, 0.0f), glm::vec3(1.0f, -2.0f, 0.0f)));
    CHECK(HasEdge(runtime.DebugOverlay(), glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, 2.0f)));
    bool sawDefault = false;
    for (const hyko::DebugSegment& segment : runtime.DebugOverlay().Segments()) {
        if (std::abs(segment.color.r - hyko::kDebugColor.r) < 1.0e-5f &&
            std::abs(segment.color.g - hyko::kDebugColor.g) < 1.0e-5f) {
            sawDefault = true;
        }
    }
    CHECK(sawDefault);

    runtime.Tick(0.25f);
    CHECK(runtime.DebugOverlay().Segments().size() == 1);
    CHECK(!runtime.DebugOverlay().Segments()[0].oneShot);
    CHECK(std::abs(runtime.DebugOverlay().Segments()[0].remaining - 0.75f) < 1.0e-4f);
    CHECK(Near(runtime.DebugOverlay().Segments()[0].a, glm::vec3(0.0f, 0.0f, 0.0f)));
    CHECK(Near(runtime.DebugOverlay().Segments()[0].b, glm::vec3(0.0f, 0.0f, 2.0f)));

    runtime.Stop();
    CHECK(runtime.DebugOverlay().Segments().empty());
}

}  // namespace

int main() {
    CheckShapes();
    CheckScriptQueue();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " failure(s)\n";
        return 1;
    }
    std::cout << "debug draw ok\n";
    return 0;
}
