#include "hyko/ActionMap.h"
#include "hyko/AssetPath.h"
#include "hyko/EventBus.h"
#include "hyko/Events.h"
#include "hyko/OrthographicCamera.h"
#include "hyko/ResourceManager.h"
#include "hyko/Scene.h"

#include <cmath>
#include <iostream>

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

hyko::OrthographicCamera View() {
    hyko::OrthographicCamera camera;
    camera.SetViewport(200, 200);
    camera.SetOrthographicSize(10.0f);
    camera.SetPosition(glm::vec2(0.0f));
    return camera;
}

hyko::EntityId AddButton(hyko::Scene& scene, const char* name, const glm::vec2& offset) {
    const hyko::EntityId id = scene.CreateEntity(name);
    CHECK(scene.AddComponent(id, hyko::ComponentType::Ui));
    hyko::UiComponent& widget = *scene.Find(id)->ui;
    widget.kind = hyko::UiWidget::Button;
    widget.offset = offset;
    widget.size = {2.0f, 1.0f};
    widget.text = name;
    return id;
}

void Press(hyko::ActionMap& actions, hyko::EventBus& bus, hyko::Key key, bool down) {
    hyko::InputSnapshot snapshot;
    if (down) {
        snapshot.keys[static_cast<std::size_t>(key)] = true;
    }
    actions.Update(snapshot, bus);
}

void CheckRect() {
    const hyko::OrthographicCamera camera = View();
    hyko::UiComponent widget;
    widget.size = {2.0f, 1.0f};
    const hyko::Aabb bounds = hyko::UiRect(widget, camera);
    CHECK(bounds.Contains(glm::vec2(0.0f, 0.0f)));
    CHECK(bounds.Contains(glm::vec2(0.9f, 0.4f)));
    CHECK(!bounds.Contains(glm::vec2(3.0f, 0.0f)));
}

void CheckClickAndSubmit() {
    hyko::ResourceManager resources;
    hyko::Scene scene;
    hyko::ActionMap actions;
    CHECK(actions.Load(hyko::AssetPath("input.json")));
    hyko::EventBus bus;
    int clicks = 0;
    hyko::EntityId clicked = hyko::kNullEntity;
    hyko::Subscription subscription = bus.Subscribe<hyko::UiClickEvent>([&](const hyko::UiClickEvent& event) {
        clicks += 1;
        clicked = event.widget;
    });

    const hyko::OrthographicCamera camera = View();
    const hyko::EntityId top = AddButton(scene, "Top", {0.0f, 2.0f});
    const hyko::EntityId bottom = AddButton(scene, "Bottom", {0.0f, -2.0f});

    hyko::InputSnapshot click;
    click.mouse[static_cast<std::size_t>(hyko::MouseButton::Left)] = true;
    actions.Update(click, bus);

    hyko::ViewportPointer pointer;
    pointer.over = true;
    pointer.world = {0.0f, 2.0f};
    scene.Update(0.016f, resources, pointer, &actions, &camera, &bus);
    CHECK(scene.Find(top)->ui->clicked);
    CHECK(scene.Find(top)->ui->focused);
    CHECK(!scene.Find(bottom)->ui->clicked);

    hyko::InputSnapshot release;
    actions.Update(release, bus);
    pointer.over = false;
    scene.Update(0.016f, resources, pointer, &actions, &camera, &bus);
    CHECK(!scene.Find(top)->ui->clicked);

    Press(actions, bus, hyko::Key::Enter, true);
    scene.Update(0.016f, resources, pointer, &actions, &camera, &bus);
    CHECK(scene.Find(top)->ui->clicked);
    CHECK(scene.Find(top)->ui->focused);
    CHECK(!scene.Find(bottom)->ui->clicked);

    bus.Dispatch();
    CHECK(clicks == 2);
    CHECK(clicked == top);
}

void CheckNavigation() {
    hyko::ResourceManager resources;
    hyko::Scene scene;
    hyko::ActionMap actions;
    CHECK(actions.Load(hyko::AssetPath("input.json")));
    hyko::EventBus bus;
    const hyko::OrthographicCamera camera = View();
    const hyko::EntityId top = AddButton(scene, "Top", {0.0f, 2.0f});
    const hyko::EntityId bottom = AddButton(scene, "Bottom", {0.0f, -2.0f});

    hyko::ViewportPointer pointer;
    pointer.over = true;
    pointer.world = {0.0f, 2.0f};
    scene.Update(0.016f, resources, pointer, &actions, &camera, &bus);
    CHECK(scene.Find(top)->ui->focused);

    pointer.over = false;
    Press(actions, bus, hyko::Key::Down, true);
    scene.Update(0.016f, resources, pointer, &actions, &camera, &bus);
    CHECK(scene.Find(bottom)->ui->focused);
    CHECK(!scene.Find(top)->ui->focused);
}

void CheckStretchAndParentLayout() {
    hyko::Scene scene;
    const hyko::OrthographicCamera camera = View();  // [-10, 10] x [-10, 10]

    // Full-stretch panel with 2-unit inset on all sides (size = -4, -4).
    const hyko::EntityId panel = scene.CreateEntity("Panel");
    CHECK(scene.AddComponent(panel, hyko::ComponentType::Ui));
    {
        hyko::UiComponent& ui = *scene.Find(panel)->ui;
        ui.anchorMin = {0.0f, 0.0f};
        ui.anchorMax = {1.0f, 1.0f};
        ui.pivot = {0.5f, 0.5f};
        ui.offset = {0.0f, 0.0f};
        ui.size = {-4.0f, -4.0f};
    }
    const hyko::Aabb panelRect = scene.UiEntityRect(panel, camera);
    CHECK(std::abs(panelRect.min.x - (-8.0f)) < 0.01f);
    CHECK(std::abs(panelRect.max.x - 8.0f) < 0.01f);
    CHECK(std::abs(panelRect.min.y - (-8.0f)) < 0.01f);
    CHECK(std::abs(panelRect.max.y - 8.0f) < 0.01f);

    // Child button anchored to top-right of panel (not screen).
    const hyko::EntityId child = scene.CreateEntity("Child", panel);
    CHECK(scene.AddComponent(child, hyko::ComponentType::Ui));
    {
        hyko::UiComponent& ui = *scene.Find(child)->ui;
        ui.kind = hyko::UiWidget::Button;
        ui.anchorMin = {1.0f, 1.0f};
        ui.anchorMax = {1.0f, 1.0f};
        ui.pivot = {1.0f, 1.0f};
        ui.offset = {0.0f, 0.0f};
        ui.size = {2.0f, 1.0f};
    }
    const hyko::Aabb childRect = scene.UiEntityRect(child, camera);
    CHECK(std::abs(childRect.min.x - 6.0f) < 0.01f);
    CHECK(std::abs(childRect.max.x - 8.0f) < 0.01f);
    CHECK(std::abs(childRect.min.y - 7.0f) < 0.01f);
    CHECK(std::abs(childRect.max.y - 8.0f) < 0.01f);

    // Visibility inheritance.
    CHECK(scene.IsUiVisible(child));
    scene.Find(panel)->ui->visible = false;
    CHECK(!scene.IsUiVisible(panel));
    CHECK(!scene.IsUiVisible(child));
}

void CheckZOrderHitTesting() {
    hyko::ResourceManager resources;
    hyko::Scene scene;
    hyko::ActionMap actions;
    CHECK(actions.Load(hyko::AssetPath("input.json")));
    hyko::EventBus bus;
    const hyko::OrthographicCamera camera = View();

    const hyko::EntityId back = AddButton(scene, "Back", {0.0f, 0.0f});
    const hyko::EntityId front = AddButton(scene, "Front", {0.0f, 0.0f});
    scene.Find(back)->ui->zOrder = 10;
    scene.Find(front)->ui->zOrder = 2;

    hyko::InputSnapshot click;
    click.mouse[static_cast<std::size_t>(hyko::MouseButton::Left)] = true;
    actions.Update(click, bus);

    hyko::ViewportPointer pointer;
    pointer.over = true;
    pointer.world = {0.0f, 0.0f};
    scene.Update(0.016f, resources, pointer, &actions, &camera, &bus);
    CHECK(scene.Find(back)->ui->clicked);
    CHECK(!scene.Find(front)->ui->clicked);
}

}  // namespace

int main() {
    CheckRect();
    CheckClickAndSubmit();
    CheckNavigation();
    CheckStretchAndParentLayout();
    CheckZOrderHitTesting();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " ui checks failed\n";
        return 1;
    }
    std::cout << "ui ok\n";
    return 0;
}
