#include "hyko/ActionMap.h"
#include "hyko/AssetPath.h"
#include "hyko/EventBus.h"
#include "hyko/Events.h"
#include "hyko/Camera.h"
#include "hyko/ResourceManager.h"
#include "hyko/Scene.h"

#include <array>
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

hyko::Camera View() {
    hyko::Camera camera;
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
    const hyko::Camera camera = View();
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

    const hyko::Camera camera = View();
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
    const hyko::Camera camera = View();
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

void CheckTabCancelNeighborsAndDisabled() {
    hyko::ResourceManager resources;
    hyko::Scene scene;
    hyko::ActionMap actions;
    CHECK(actions.Load(hyko::AssetPath("input.json")));
    hyko::EventBus bus;
    const hyko::Camera camera = View();
    const hyko::EntityId a = AddButton(scene, "A", {-3.0f, 0.0f});
    const hyko::EntityId b = AddButton(scene, "B", {0.0f, 0.0f});
    const hyko::EntityId c = AddButton(scene, "C", {3.0f, 0.0f});
    scene.Find(a)->ui->navRight = b;
    scene.Find(b)->ui->navLeft = a;
    scene.Find(b)->ui->navRight = c;
    scene.Find(c)->ui->disabled = true;

    hyko::ViewportPointer pointer;
    pointer.over = true;
    pointer.world = {-3.0f, 0.0f};
    scene.Update(0.016f, resources, pointer, &actions, &camera, &bus);
    CHECK(scene.Find(a)->ui->focused);

    pointer.over = false;
    Press(actions, bus, hyko::Key::Right, true);
    scene.Update(0.016f, resources, pointer, &actions, &camera, &bus);
    CHECK(scene.Find(b)->ui->focused);

    Press(actions, bus, hyko::Key::Tab, true);
    scene.Update(0.016f, resources, pointer, &actions, &camera, &bus);
    CHECK(scene.Find(a)->ui->focused);

    Press(actions, bus, hyko::Key::Escape, true);
    scene.Update(0.016f, resources, pointer, &actions, &camera, &bus);
    CHECK(!scene.Find(a)->ui->focused);
    CHECK(!scene.Find(b)->ui->focused);

    pointer.over = true;
    pointer.world = {3.0f, 0.0f};
    Press(actions, bus, hyko::Key::Enter, true);
    scene.Update(0.016f, resources, pointer, &actions, &camera, &bus);
    CHECK(!scene.Find(c)->ui->clicked);
    CHECK(!scene.Find(c)->ui->focused);
}

void CheckStretchAndParentLayout() {
    hyko::Scene scene;
    const hyko::Camera camera = View();  // [-10, 10] x [-10, 10]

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

hyko::EntityId AddWidget(hyko::Scene& scene, const char* name, hyko::UiWidget kind, const glm::vec2& size, hyko::EntityId parent = hyko::kNullEntity) {
    const hyko::EntityId id = scene.CreateEntity(name, parent);
    CHECK(scene.AddComponent(id, hyko::ComponentType::Ui));
    hyko::UiComponent& widget = *scene.Find(id)->ui;
    widget.kind = kind;
    widget.size = size;
    return id;
}

void CheckHorizontalLayout() {
    hyko::Scene scene;
    const hyko::Camera camera = View();
    const hyko::EntityId row = AddWidget(scene, "Row", hyko::UiWidget::HorizontalLayout, {10.0f, 2.0f});
    scene.Find(row)->ui->spacing = 1.0f;
    const hyko::EntityId first = AddWidget(scene, "A", hyko::UiWidget::Button, {2.0f, 1.0f}, row);
    const hyko::EntityId second = AddWidget(scene, "B", hyko::UiWidget::Button, {3.0f, 1.0f}, row);
    scene.Find(first)->ui->anchorMin = {0.0f, 0.0f};
    scene.Find(first)->ui->anchorMax = {0.0f, 0.0f};
    scene.Find(first)->ui->offset = {9.0f, 9.0f};

    const hyko::Aabb a = scene.UiEntityRect(first, camera);
    const hyko::Aabb b = scene.UiEntityRect(second, camera);
    CHECK(std::abs(a.min.x - (-5.0f)) < 0.01f);
    CHECK(std::abs(a.max.x - (-3.0f)) < 0.01f);
    CHECK(std::abs(a.min.y - 0.0f) < 0.01f);
    CHECK(std::abs(a.max.y - 1.0f) < 0.01f);
    CHECK(std::abs(b.min.x - (-2.0f)) < 0.01f);
    CHECK(std::abs(b.max.x - 1.0f) < 0.01f);
    CHECK(std::abs(b.max.y - 1.0f) < 0.01f);
}

void CheckGridLayout() {
    hyko::Scene scene;
    const hyko::Camera camera = View();
    const hyko::EntityId grid = AddWidget(scene, "Grid", hyko::UiWidget::GridLayout, {6.0f, 6.0f});
    scene.Find(grid)->ui->columns = 2;
    scene.Find(grid)->ui->spacing = 0.0f;
    const hyko::EntityId a = AddWidget(scene, "A", hyko::UiWidget::Image, {1.0f, 1.0f}, grid);
    const hyko::EntityId b = AddWidget(scene, "B", hyko::UiWidget::Image, {1.0f, 2.0f}, grid);
    const hyko::EntityId c = AddWidget(scene, "C", hyko::UiWidget::Image, {1.0f, 1.0f}, grid);

    const hyko::Aabb first = scene.UiEntityRect(a, camera);
    const hyko::Aabb second = scene.UiEntityRect(b, camera);
    const hyko::Aabb third = scene.UiEntityRect(c, camera);
    CHECK(std::abs(first.min.x - (-3.0f)) < 0.01f);
    CHECK(std::abs(first.max.y - 3.0f) < 0.01f);
    CHECK(std::abs(second.min.x - (-2.0f)) < 0.01f);
    CHECK(std::abs(second.min.y - 1.0f) < 0.01f);
    CHECK(std::abs(third.min.x - (-3.0f)) < 0.01f);
    CHECK(std::abs(third.max.y - 1.0f) < 0.01f);
    CHECK(std::abs(third.min.y - 0.0f) < 0.01f);
}

void CheckSliderDrag() {
    hyko::ResourceManager resources;
    hyko::Scene scene;
    hyko::EventBus bus;
    int clicks = 0;
    hyko::Subscription subscription = bus.Subscribe<hyko::UiClickEvent>([&](const hyko::UiClickEvent&) { clicks += 1; });
    const hyko::Camera camera = View();
    const hyko::EntityId slider = AddWidget(scene, "Slider", hyko::UiWidget::Slider, {4.0f, 1.0f});
    scene.Find(slider)->ui->minValue = 0.0f;
    scene.Find(slider)->ui->maxValue = 10.0f;
    scene.Find(slider)->ui->value = 0.0f;

    hyko::ViewportPointer pointer;
    pointer.over = true;
    pointer.left = true;
    pointer.world = {2.0f, 0.0f};
    scene.Update(0.016f, resources, pointer, nullptr, &camera, &bus);
    CHECK(std::abs(scene.Find(slider)->ui->value - 10.0f) < 0.01f);
    CHECK(!scene.Find(slider)->ui->clicked);

    pointer.left = false;
    scene.Update(0.016f, resources, pointer, nullptr, &camera, &bus);
    CHECK(scene.Find(slider)->ui->clicked);
    bus.Dispatch();
    CHECK(clicks == 1);
}

void CheckToggle() {
    hyko::ResourceManager resources;
    hyko::Scene scene;
    hyko::ActionMap actions;
    CHECK(actions.Load(hyko::AssetPath("input.json")));
    hyko::EventBus bus;
    const hyko::Camera camera = View();
    const hyko::EntityId toggle = AddWidget(scene, "Toggle", hyko::UiWidget::Toggle, {2.0f, 1.0f});

    hyko::InputSnapshot click;
    click.mouse[static_cast<std::size_t>(hyko::MouseButton::Left)] = true;
    actions.Update(click, bus);
    hyko::ViewportPointer pointer;
    pointer.over = true;
    pointer.world = {0.0f, 0.0f};
    scene.Update(0.016f, resources, pointer, &actions, &camera, &bus);
    CHECK(scene.Find(toggle)->ui->checked);
    CHECK(scene.Find(toggle)->ui->clicked);

    actions.Update({}, bus);
    scene.Update(0.016f, resources, pointer, &actions, &camera, &bus);
    pointer.over = true;
    actions.Update(click, bus);
    scene.Update(0.016f, resources, pointer, &actions, &camera, &bus);
    CHECK(!scene.Find(toggle)->ui->checked);
}

void CheckTextInput() {
    hyko::ResourceManager resources;
    hyko::Scene scene;
    const hyko::Camera camera = View();
    const hyko::EntityId field = AddWidget(scene, "Field", hyko::UiWidget::TextInput, {4.0f, 1.0f});
    scene.Find(field)->ui->maxChars = 8;

    hyko::ViewportPointer pointer;
    pointer.over = true;
    pointer.left = true;
    pointer.world = {0.0f, 0.0f};
    scene.Update(0.016f, resources, pointer, nullptr, &camera, nullptr);
    CHECK(scene.Find(field)->ui->focused);

    pointer.left = false;
    pointer.typed = "Hi";
    scene.Update(0.016f, resources, pointer, nullptr, &camera, nullptr);
    CHECK(scene.Find(field)->ui->text == "Hi");

    pointer.typed.clear();
    pointer.keyBackspace = true;
    scene.Update(0.016f, resources, pointer, nullptr, &camera, nullptr);
    CHECK(scene.Find(field)->ui->text == "H");

    pointer.keyBackspace = false;
    pointer.typed = "abcdefg";
    scene.Update(0.016f, resources, pointer, nullptr, &camera, nullptr);
    CHECK(scene.Find(field)->ui->text == "Habcdefg");
}

void CheckScrollHit() {
    hyko::ResourceManager resources;
    hyko::Scene scene;
    const hyko::Camera camera = View();
    const hyko::EntityId view = AddWidget(scene, "Scroll", hyko::UiWidget::ScrollView, {4.0f, 2.0f});
    scene.Find(view)->ui->contentSize = {4.0f, 6.0f};
    const hyko::EntityId child = AddWidget(scene, "Child", hyko::UiWidget::Button, {1.0f, 1.0f}, view);
    hyko::UiComponent& button = *scene.Find(child)->ui;
    button.anchorMin = {0.5f, 0.0f};
    button.anchorMax = {0.5f, 0.0f};
    button.pivot = {0.5f, 0.0f};
    button.offset = {0.0f, 0.0f};

    const hyko::Aabb hidden = scene.UiEntityRect(child, camera);
    CHECK(hidden.max.y < -1.0f);

    hyko::ViewportPointer pointer;
    pointer.over = true;
    pointer.left = true;
    pointer.world = {0.0f, -0.5f};
    scene.Update(0.016f, resources, pointer, nullptr, &camera, nullptr);
    CHECK(!scene.Find(child)->ui->clicked);

    pointer.left = false;
    scene.Update(0.016f, resources, pointer, nullptr, &camera, nullptr);
    scene.Find(view)->ui->scroll.y = 4.0f;
    const hyko::Aabb shown = scene.UiEntityRect(child, camera);
    CHECK(shown.min.y >= -1.01f);
    CHECK(shown.max.y <= 1.01f);

    pointer.left = true;
    pointer.world = {0.0f, (shown.min.y + shown.max.y) * 0.5f};
    scene.Update(0.016f, resources, pointer, nullptr, &camera, nullptr);
    CHECK(scene.Find(child)->ui->clicked);
}

void CheckNineSlice() {
    hyko::Aabb bounds;
    bounds.min = {0.0f, 0.0f};
    bounds.max = {100.0f, 40.0f};
    const std::array<hyko::UiSliceQuad, 9> quads = hyko::BuildNineSlice(
        bounds,
        glm::vec4(10.0f, 10.0f, 8.0f, 8.0f),
        1.0f,
        100.0f,
        40.0f,
        glm::vec2(0.0f),
        glm::vec2(1.0f));
    CHECK(std::abs(quads[0].size.x - 10.0f) < 0.01f);
    CHECK(std::abs(quads[0].size.y - 8.0f) < 0.01f);
    CHECK(std::abs(quads[4].size.x - 80.0f) < 0.01f);
    CHECK(std::abs(quads[4].size.y - 24.0f) < 0.01f);
    CHECK(std::abs(quads[8].size.x - 10.0f) < 0.01f);
    CHECK(std::abs(quads[0].uvMax.x - 0.1f) < 0.01f);
    CHECK(std::abs(quads[0].uvMax.y - 0.2f) < 0.01f);

    bounds.max = {10.0f, 10.0f};
    const std::array<hyko::UiSliceQuad, 9> squeezed = hyko::BuildNineSlice(
        bounds,
        glm::vec4(8.0f, 8.0f, 8.0f, 8.0f),
        1.0f,
        32.0f,
        32.0f,
        glm::vec2(0.0f),
        glm::vec2(1.0f));
    CHECK(std::abs(squeezed[0].size.x - 5.0f) < 0.01f);
    CHECK(std::abs(squeezed[1].size.x) < 0.01f);
    CHECK(std::abs(squeezed[0].size.y - 5.0f) < 0.01f);
}

void CheckScreenScale() {
    hyko::Scene scene;
    hyko::Camera camera;
    camera.SetViewport(200, 100);
    camera.SetProjection(hyko::ProjectionMode::Perspective);
    camera.SetPosition(glm::vec3(0.0f, 0.0f, 5.0f));
    camera.SetFovYDegrees(60.0f);
    camera.SetClipPlanes(0.1f, 100.0f);
    camera.SetUiScale(hyko::UiScaleMode::Screen);
    camera.SetUiReference(glm::ivec2(200, 100));
    camera.SetUiMatch(0.5f);

    const hyko::EntityId widget = AddWidget(scene, "Hud", hyko::UiWidget::Panel, {20.0f, 10.0f});
    const hyko::Aabb rect = scene.UiEntityRect(widget, camera);
    CHECK(std::abs(rect.min.x - 90.0f) < 0.01f);
    CHECK(std::abs(rect.max.x - 110.0f) < 0.01f);
    CHECK(std::abs(rect.min.y - 45.0f) < 0.01f);
    CHECK(std::abs(rect.max.y - 55.0f) < 0.01f);

    const hyko::Aabb world = camera.ViewBoundsXY();
    CHECK(std::abs((world.min.x + world.max.x) * 0.5f) < 1.0f);
    CHECK(rect.min.x > world.max.x);
}

void CheckZOrderHitTesting() {
    hyko::ResourceManager resources;
    hyko::Scene scene;
    hyko::ActionMap actions;
    CHECK(actions.Load(hyko::AssetPath("input.json")));
    hyko::EventBus bus;
    const hyko::Camera camera = View();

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
    CheckTabCancelNeighborsAndDisabled();
    CheckStretchAndParentLayout();
    CheckHorizontalLayout();
    CheckGridLayout();
    CheckSliderDrag();
    CheckToggle();
    CheckTextInput();
    CheckScrollHit();
    CheckNineSlice();
    CheckScreenScale();
    CheckZOrderHitTesting();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " ui checks failed\n";
        return 1;
    }
    std::cout << "ui ok\n";
    return 0;
}
