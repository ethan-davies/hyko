#include "hyko/ActionMap.h"
#include "hyko/AssetPath.h"
#include "hyko/EventBus.h"
#include "hyko/Events.h"
#include "hyko/Input.h"
#include "hyko/Log.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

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

struct Ping {
    int n = 0;
};

bool Near(float value, float expected) {
    return std::abs(value - expected) < 0.0001f;
}

void SetKey(hyko::InputSnapshot& snapshot, hyko::Key key) {
    snapshot.keys[static_cast<std::size_t>(key)] = true;
}

bool WriteText(const std::filesystem::path& path, std::string_view text) {
    std::ofstream out(path, std::ios::trunc);
    if (!out) {
        return false;
    }
    out << text;
    return static_cast<bool>(out);
}

void CheckBus() {
    hyko::EventBus bus;
    int seen = 0;
    hyko::Subscription held;
    {
        hyko::Subscription original = bus.Subscribe<Ping>([&](const Ping& ping) { seen += ping.n; });
        held = std::move(original);
    }
    bus.Enqueue(Ping{4});
    bus.Dispatch();
    CHECK(seen == 4);

    int delayed = 0;
    hyko::Subscription delay = bus.Subscribe<Ping>([&](const Ping& ping) {
        delayed += ping.n;
        if (ping.n == 1) {
            bus.Enqueue(Ping{2});
        }
    });
    bus.Enqueue(Ping{1});
    bus.Dispatch();
    CHECK(delayed == 1);
    bus.Dispatch();
    CHECK(delayed == 3);

    int calls = 0;
    {
        hyko::Subscription sub = bus.Subscribe<Ping>([&](const Ping&) { ++calls; });
        bus.Enqueue(Ping{});
        bus.Dispatch();
    }
    bus.Enqueue(Ping{});
    bus.Dispatch();
    CHECK(calls == 1);

    int first = 0;
    int second = 0;
    int late = 0;
    hyko::Subscription lateSub;
    hyko::Subscription other;
    hyko::Subscription self = bus.Subscribe<Ping>([&](const Ping&) {
        ++first;
        other.Reset();
        if (!lateSub) {
            lateSub = bus.Subscribe<Ping>([&](const Ping&) { ++late; });
        }
    });
    other = bus.Subscribe<Ping>([&](const Ping&) { ++second; });
    bus.Enqueue(Ping{});
    bus.Dispatch();
    CHECK(first == 1);
    CHECK(second == 1);
    CHECK(late == 0);
    bus.Enqueue(Ping{});
    bus.Dispatch();
    CHECK(first == 2);
    CHECK(second == 1);
    CHECK(late == 1);

    hyko::Subscription orphan;
    {
        hyko::EventBus local;
        orphan = local.Subscribe<Ping>([](const Ping&) {});
        local.Enqueue(Ping{1});
        local.Dispatch();
    }
    orphan.Reset();
}

void CheckActions(const std::filesystem::path& dir) {
    const std::filesystem::path jumpPath = dir / "jump.json";
    CHECK(WriteText(
        jumpPath,
        R"({
  "version": 1,
  "actions": {
    "jump": [ { "key": "Space" }, { "padButton": "A" } ],
    "fire": [ { "mouseButton": "Left" } ]
  }
})"));

    hyko::ActionMap map;
    hyko::EventBus bus;
    CHECK(map.Load(jumpPath));

    std::vector<std::string> pressed;
    std::vector<std::string> released;
    hyko::Subscription pressSub = bus.Subscribe<hyko::ActionPressedEvent>([&](const hyko::ActionPressedEvent& event) {
        pressed.push_back(event.name);
        CHECK(Near(event.value, 1.0f));
    });
    hyko::Subscription releaseSub =
        bus.Subscribe<hyko::ActionReleasedEvent>([&](const hyko::ActionReleasedEvent& event) { released.push_back(event.name); });

    hyko::InputSnapshot down;
    SetKey(down, hyko::Key::Space);
    map.Update(down, bus);
    bus.Dispatch();
    CHECK(map.IsActionHeld("jump"));
    CHECK(map.IsActionPressed("jump"));
    CHECK(!map.IsActionReleased("jump"));
    CHECK(pressed.size() == 1 && pressed[0] == "jump");

    pressed.clear();
    map.Update(down, bus);
    bus.Dispatch();
    CHECK(map.IsActionHeld("jump"));
    CHECK(!map.IsActionPressed("jump"));
    CHECK(pressed.empty());

    map.Update({}, bus);
    bus.Dispatch();
    CHECK(!map.IsActionHeld("jump"));
    CHECK(map.IsActionReleased("jump"));
    CHECK(released.size() == 1 && released[0] == "jump");

    pressed.clear();
    released.clear();
    hyko::InputSnapshot pad;
    pad.pads[0].connected = true;
    pad.pads[0].buttons[static_cast<std::size_t>(hyko::GamepadButton::A)] = true;
    map.Update(pad, bus);
    bus.Dispatch();
    CHECK(map.IsActionHeld("jump"));
    CHECK(map.IsActionPressed("jump"));
    CHECK(pressed.size() == 1);

    hyko::InputSnapshot mouse;
    mouse.mouse[static_cast<std::size_t>(hyko::MouseButton::Left)] = true;
    map.Update(mouse, bus);
    bus.Dispatch();
    CHECK(map.IsActionHeld("fire"));
    CHECK(map.IsActionReleased("jump"));

    const std::filesystem::path badPath = dir / "bad.json";
    CHECK(WriteText(badPath, R"({"version": 1, "actions": {"jump": [{"key": "NotAKey"}]}})"));
    CHECK(!map.Load(badPath));
    map.Update(down, bus);
    bus.Dispatch();
    CHECK(map.IsActionHeld("jump"));

    const std::filesystem::path axisPath = dir / "axis.json";
    CHECK(WriteText(
        axisPath,
        R"({
  "version": 1,
  "actions": {
    "move": [
      { "key": "A", "scale": -1 },
      { "key": "D", "scale": 1 },
      { "key": "Right", "scale": 1 },
      { "padAxis": "LeftX", "deadzone": 0.15 }
    ],
    "soft": [
      { "key": "D", "scale": 0.5 },
      { "padAxis": "LeftX", "deadzone": 0 }
    ],
    "trigger": [ { "padAxis": "LeftTrigger", "deadzone": 0.15 } ]
  }
})"));
    hyko::ActionMap axes;
    CHECK(axes.Load(axisPath));

    hyko::InputSnapshot oppose;
    SetKey(oppose, hyko::Key::A);
    SetKey(oppose, hyko::Key::D);
    axes.Update(oppose, bus);
    CHECK(!axes.IsActionHeld("move"));
    CHECK(Near(axes.ActionValue("move"), 0.0f));

    hyko::InputSnapshot both;
    SetKey(both, hyko::Key::D);
    SetKey(both, hyko::Key::Right);
    axes.Update(both, bus);
    CHECK(Near(axes.ActionValue("move"), 1.0f));

    hyko::InputSnapshot inside;
    inside.pads[0].connected = true;
    inside.pads[0].axes[static_cast<std::size_t>(hyko::GamepadAxis::LeftX)] = 0.1f;
    axes.Update(inside, bus);
    CHECK(Near(axes.ActionValue("move"), 0.0f));

    const float raw = 0.575f;
    const float expected = (raw - 0.15f) / (1.0f - 0.15f);
    hyko::InputSnapshot scaled;
    scaled.pads[0].connected = true;
    scaled.pads[0].axes[static_cast<std::size_t>(hyko::GamepadAxis::LeftX)] = raw;
    axes.Update(scaled, bus);
    CHECK(Near(axes.ActionValue("move"), expected));

    hyko::InputSnapshot replaced;
    replaced.pads[0].connected = true;
    SetKey(replaced, hyko::Key::D);
    replaced.pads[0].axes[static_cast<std::size_t>(hyko::GamepadAxis::LeftX)] = 1.0f;
    axes.Update(replaced, bus);
    CHECK(Near(axes.ActionValue("soft"), 1.0f));

    hyko::InputSnapshot stacked;
    stacked.pads[0].connected = true;
    SetKey(stacked, hyko::Key::D);
    stacked.pads[0].axes[static_cast<std::size_t>(hyko::GamepadAxis::LeftX)] = 0.5f;
    axes.Update(stacked, bus);
    CHECK(Near(axes.ActionValue("soft"), 0.5f));

    hyko::InputSnapshot rested;
    rested.pads[0].connected = true;
    rested.pads[0].axes[static_cast<std::size_t>(hyko::GamepadAxis::LeftTrigger)] = -1.0f;
    axes.Update(rested, bus);
    CHECK(Near(axes.ActionValue("trigger"), 0.0f));

    hyko::InputSnapshot pulled;
    pulled.pads[0].connected = true;
    pulled.pads[0].axes[static_cast<std::size_t>(hyko::GamepadAxis::LeftTrigger)] = 1.0f;
    axes.Update(pulled, bus);
    CHECK(Near(axes.ActionValue("trigger"), 1.0f));

    const std::filesystem::path saved = dir / "saved.json";
    CHECK(axes.Save(saved));
    hyko::ActionMap loaded;
    CHECK(loaded.Load(saved));
    loaded.Update(scaled, bus);
    CHECK(Near(loaded.ActionValue("move"), expected));
    hyko::InputSnapshot below;
    below.pads[0].connected = true;
    below.pads[0].axes[static_cast<std::size_t>(hyko::GamepadAxis::LeftX)] = 0.1f;
    loaded.Update(below, bus);
    CHECK(Near(loaded.ActionValue("move"), 0.0f));
    hyko::InputSnapshot softAxis;
    softAxis.pads[0].connected = true;
    softAxis.pads[0].axes[static_cast<std::size_t>(hyko::GamepadAxis::LeftX)] = 0.5f;
    loaded.Update(softAxis, bus);
    CHECK(Near(loaded.ActionValue("soft"), 0.5f));

    hyko::ActionMap shipped;
    CHECK(shipped.Load(hyko::AssetPath("input.json")));
    hyko::InputSnapshot stickUp;
    stickUp.pads[0].connected = true;
    stickUp.pads[0].axes[static_cast<std::size_t>(hyko::GamepadAxis::LeftY)] = -1.0f;
    shipped.Update(stickUp, bus);
    CHECK(Near(shipped.ActionValue("move_vertical"), 1.0f));
    SetKey(stickUp, hyko::Key::A);
    shipped.Update(stickUp, bus);
    CHECK(Near(shipped.ActionValue("move_horizontal"), -1.0f));

    // Radial deadzone: diagonal below the circle stays at zero.
    hyko::InputSnapshot diagonalInside;
    diagonalInside.pads[0].connected = true;
    diagonalInside.pads[0].axes[static_cast<std::size_t>(hyko::GamepadAxis::LeftX)] = 0.1f;
    diagonalInside.pads[0].axes[static_cast<std::size_t>(hyko::GamepadAxis::LeftY)] = 0.1f;
    axes.Update(diagonalInside, bus);
    CHECK(Near(axes.ActionValue("move"), 0.0f));

    // Slot pinning: only the requested pad feeds the action.
    const std::filesystem::path slotPath = dir / "slot.json";
    CHECK(WriteText(
        slotPath,
        R"({
  "version": 1,
  "actions": {
    "p1": [ { "padButton": "A", "padSlot": 0 } ],
    "p2": [ { "padButton": "A", "padSlot": 1 } ]
  }
})"));
    hyko::ActionMap slots;
    CHECK(slots.Load(slotPath));
    hyko::InputSnapshot dual;
    dual.pads[0].connected = true;
    dual.pads[0].buttons[static_cast<std::size_t>(hyko::GamepadButton::A)] = true;
    dual.pads[1].connected = true;
    slots.Update(dual, bus);
    CHECK(slots.IsActionHeld("p1"));
    CHECK(!slots.IsActionHeld("p2"));
    dual.pads[0].buttons[static_cast<std::size_t>(hyko::GamepadButton::A)] = false;
    dual.pads[1].buttons[static_cast<std::size_t>(hyko::GamepadButton::A)] = true;
    slots.Update(dual, bus);
    CHECK(!slots.IsActionHeld("p1"));
    CHECK(slots.IsActionHeld("p2"));
}

void CheckPads() {
    const hyko::ConnectedPad first{1, "One"};
    const hyko::ConnectedPad second{2, "Two"};
    const hyko::ConnectedPad third{3, "Three"};
    const hyko::ConnectedPad renamed{1, "Renamed"};

    const std::vector<hyko::PadChange> none = hyko::DiffGamepadConnections({}, {});
    CHECK(none.empty());

    const std::vector<hyko::ConnectedPad> added{second, first};
    const std::vector<hyko::PadChange> connected = hyko::DiffGamepadConnections({}, added);
    CHECK(connected.size() == 2);
    CHECK(connected[0].id == 1 && connected[0].connected && connected[0].name == "One");
    CHECK(connected[1].id == 2 && connected[1].connected);

    const std::vector<hyko::ConnectedPad> before{first, second};
    const std::vector<hyko::ConnectedPad> after{renamed, third};
    const std::vector<hyko::PadChange> changed = hyko::DiffGamepadConnections(before, after);
    CHECK(changed.size() == 2);
    CHECK(changed[0].id == 2 && !changed[0].connected && changed[0].name == "Two");
    CHECK(changed[1].id == 3 && changed[1].connected && changed[1].name == "Three");

    const std::vector<hyko::PadChange> cleared = hyko::DiffGamepadConnections(before, {});
    CHECK(cleared.size() == 2);
    CHECK(!cleared[0].connected && !cleared[1].connected);
}

}  // namespace

int main() {
    hyko::InstallDefaultLogSink();
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "hyko-events-test";
    std::error_code error;
    std::filesystem::create_directories(dir, error);
    if (error) {
        std::cerr << "FAIL could not create " << dir << '\n';
        return 1;
    }

    CheckBus();
    CheckActions(dir);
    CheckPads();

    if (g_Failures != 0) {
        std::cerr << g_Failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "ok\n";
    return 0;
}
