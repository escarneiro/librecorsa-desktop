#include "input/controls.hpp"

#include <SDL3/SDL.h>
#include <doctest/doctest.h>

#include <algorithm>

namespace {

lcd::InputDevice g29(double steer, double clutch, double throttle, double brake) {
    lcd::InputDevice d;
    d.vendor = 0x046d;
    d.product = 0xc24f;
    d.axes = {{steer, true}, {clutch, true}, {throttle, true}, {brake, true}};
    return d;
}

/// A joystick made by SDL, so that the test needs none plugged in
class VirtualJoystick {
public:
    VirtualJoystick(SDL_JoystickType type, Uint16 axes, Uint16 buttons, const char* name) {
        SDL_VirtualJoystickDesc description;
        SDL_INIT_INTERFACE(&description);
        description.type = type;
        description.vendor_id = 0x1234;
        description.product_id = 0x5678;
        description.naxes = axes;
        description.nbuttons = buttons;
        description.name = name;
        id_ = SDL_AttachVirtualJoystick(&description);
        REQUIRE(id_ != 0);
        joystick_ = SDL_OpenJoystick(id_);
    }
    ~VirtualJoystick() { unplug(); }
    VirtualJoystick(const VirtualJoystick&) = delete;
    VirtualJoystick& operator=(const VirtualJoystick&) = delete;

    void unplug() {
        if (joystick_ == nullptr)
            return;
        SDL_CloseJoystick(joystick_);
        SDL_DetachVirtualJoystick(id_);
        joystick_ = nullptr;
    }
    void axis(int which, Sint16 value) { SDL_SetJoystickVirtualAxis(joystick_, which, value); }
    void button(int which, bool down) { SDL_SetJoystickVirtualButton(joystick_, which, down); }

private:
    SDL_JoystickID id_ = 0;
    SDL_Joystick* joystick_ = nullptr;
};

/// Other devices may be plugged into the computer that runs this
const lcd::InputDevice* named(const lcd::InputDevices& devices, const char* name) {
    const auto found = std::ranges::find(devices.all(), name, &lcd::InputDevice::name);
    return found != devices.all().end() ? &*found : nullptr;
}

} // namespace

TEST_CASE("a G29's axes are read as steering and pedals") {
    const lcd::InputDevice wheel = g29(-0.5, 1.0, -1.0, 0.0);
    const lcd::DriverControls c = lcd::readControls(wheel).value();
    CHECK(c.steer == -0.5);
    CHECK(c.clutch == 0.0);
    CHECK(c.throttle == 1.0);
    CHECK(c.brake == 0.5);
}

TEST_CASE("axes that were never heard are at rest") {
    lcd::InputDevice wheel = g29(-1.0, -1.0, -1.0, -1.0);
    for (lcd::InputAxis& a : wheel.axes)
        a.heard = false;
    const lcd::DriverControls c = lcd::readControls(wheel).value();
    CHECK(c.steer == 0.0);
    CHECK(c.throttle == 0.0);
    CHECK(c.brake == 0.0);
    CHECK(c.clutch == 0.0);
    wheel.axes.clear();
    CHECK(lcd::readControls(wheel)->throttle == 0.0);
}

TEST_CASE("a gamepad steers with the left stick and has its pedals on the right one") {
    lcd::InputDevice pad;
    pad.gamepad = true;
    // The triggers, at the end, do nothing
    pad.axes = {{-0.25, true}, {0.9, true}, {0.8, true}, {-0.75, true}, {0.5, true}, {1.0, true}};
    lcd::DriverControls c = lcd::readControls(pad).value();
    CHECK(c.steer == -0.25);
    CHECK(c.throttle == 0.75);
    CHECK(c.brake == 0.0);
    CHECK_FALSE(c.clutch.has_value());
    pad.axes[static_cast<std::size_t>(lcd::GamepadAxis::RightY)].value = 1.0;
    c = lcd::readControls(pad).value();
    CHECK(c.throttle == 0.0);
    CHECK(c.brake == 1.0);
}

TEST_CASE("an unknown device's axes are not guessed at") {
    lcd::InputDevice device;
    device.axes.resize(4);
    CHECK_FALSE(lcd::readControls(device).has_value());
}

TEST_CASE("devices are read, and noticed as they come and go, without SDL's video") {
    lcd::InputDevices devices;
    devices.poll();
    CHECK_FALSE(devices.poll());
    VirtualJoystick wheel(SDL_JOYSTICK_TYPE_WHEEL, 2, 3, "Test wheel");
    wheel.axis(0, SDL_JOYSTICK_AXIS_MIN);
    wheel.axis(1, SDL_JOYSTICK_AXIS_MAX);
    CHECK(devices.poll());
    const lcd::InputDevice* found = named(devices, "Test wheel");
    REQUIRE(found != nullptr);
    CHECK(found->vendor == 0x1234);
    REQUIRE(found->axes.size() == 2);
    REQUIRE(found->buttons.size() == 3);
    CHECK_FALSE(found->gamepad);
    CHECK(found->buttonNames[2] == "2");
    devices.poll();
    CHECK_FALSE(found->axes[0].heard);
    CHECK(found->axes[1].heard);
    CHECK(found->axes[1].value == 1.0);

    wheel.axis(0, 0);
    wheel.button(2, true);
    // SDL takes a virtual joystick's changes over at one update and shows them at the next
    devices.poll();
    CHECK_FALSE(devices.poll());
    found = named(devices, "Test wheel");
    CHECK(found->axes[0].heard);
    CHECK(found->axes[0].value == 0.0);
    CHECK(found->buttons[2]);
    CHECK_FALSE(found->buttons[0]);
    // Back at the lowest value, it is believed
    wheel.axis(0, SDL_JOYSTICK_AXIS_MIN);
    devices.poll();
    devices.poll();
    CHECK(named(devices, "Test wheel")->axes[0].heard);
    CHECK(named(devices, "Test wheel")->axes[0].value == -1.0);

    wheel.unplug();
    CHECK(devices.poll());
    CHECK(named(devices, "Test wheel") == nullptr);
    CHECK(SDL_WasInit(SDL_INIT_VIDEO) == 0);
}

TEST_CASE("a gamepad is read in the same way whatever its make") {
    lcd::InputDevices devices;
    VirtualJoystick pad(SDL_JOYSTICK_TYPE_GAMEPAD, SDL_GAMEPAD_AXIS_COUNT, SDL_GAMEPAD_BUTTON_COUNT,
                        "Test pad");
    // Opens it. SDL takes the triggers as released then, until they change.
    devices.poll();
    devices.poll();
    pad.axis(SDL_GAMEPAD_AXIS_LEFTX, SDL_JOYSTICK_AXIS_MAX);
    pad.axis(SDL_GAMEPAD_AXIS_RIGHTY, SDL_JOYSTICK_AXIS_MIN);
    pad.axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, SDL_JOYSTICK_AXIS_MAX);
    pad.button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
    devices.poll();
    devices.poll();
    const lcd::InputDevice* found = named(devices, "Test pad");
    REQUIRE(found != nullptr);
    CHECK(found->gamepad);
    REQUIRE(found->buttons.size() == SDL_GAMEPAD_BUTTON_COUNT);
    CHECK(found->buttons[SDL_GAMEPAD_BUTTON_LEFT_SHOULDER]);
    CHECK(found->buttonNames[SDL_GAMEPAD_BUTTON_LEFT_SHOULDER] == "leftshoulder");
    CHECK(found->axes[SDL_GAMEPAD_AXIS_LEFT_TRIGGER].value == 0.0);
    CHECK(found->axes[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER].value == 1.0);
    const lcd::DriverControls c = lcd::readControls(*found).value();
    CHECK(c.steer == 1.0);
    CHECK(c.throttle == 1.0);
    CHECK(c.brake == 0.0);
}
