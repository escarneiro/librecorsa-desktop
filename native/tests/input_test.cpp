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
    VirtualJoystick() {
        SDL_VirtualJoystickDesc description;
        SDL_INIT_INTERFACE(&description);
        description.type = SDL_JOYSTICK_TYPE_WHEEL;
        description.vendor_id = 0x1234;
        description.product_id = 0x5678;
        description.naxes = 2;
        description.nbuttons = 3;
        description.name = "Test wheel";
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
const lcd::InputDevice* testWheel(const lcd::InputDevices& devices) {
    const auto found = std::ranges::find(devices.all(), "Test wheel", &lcd::InputDevice::name);
    return found != devices.all().end() ? &*found : nullptr;
}

} // namespace

TEST_CASE("a G29's axes are read as steering and pedals") {
    const lcd::InputDevice wheel = g29(-0.5, 1.0, -1.0, 0.0);
    const lcd::WheelLayout* layout = lcd::layoutOf(wheel);
    REQUIRE(layout != nullptr);
    const lcd::DriverControls c = lcd::readControls(wheel, *layout);
    CHECK(c.steer == -0.5);
    CHECK(c.clutch == 0.0);
    CHECK(c.throttle == 1.0);
    CHECK(c.brake == 0.5);
}

TEST_CASE("axes that were never heard are at rest") {
    lcd::InputDevice wheel = g29(-1.0, -1.0, -1.0, -1.0);
    for (lcd::InputAxis& a : wheel.axes)
        a.heard = false;
    const lcd::DriverControls c = lcd::readControls(wheel, *lcd::layoutOf(wheel));
    CHECK(c.steer == 0.0);
    CHECK(c.throttle == 0.0);
    CHECK(c.brake == 0.0);
    CHECK(c.clutch == 0.0);
    wheel.axes.clear();
    CHECK(lcd::readControls(wheel, *lcd::layoutOf(wheel)).throttle == 0.0);
}

TEST_CASE("a known wheel is chosen before other devices") {
    lcd::InputDevice pad;
    pad.name = "pad";
    const std::vector<lcd::InputDevice> both{pad, g29(0, 1, 1, 1)};
    CHECK(lcd::chooseDevice(both) == &both[1]);
    CHECK(lcd::chooseDevice({both.data(), 1}) == both.data());
    CHECK(lcd::chooseDevice({}) == nullptr);
}

TEST_CASE("devices are read, and noticed as they come and go, without SDL's video") {
    lcd::InputDevices devices;
    devices.poll();
    CHECK_FALSE(devices.poll());
    VirtualJoystick wheel;
    wheel.axis(0, SDL_JOYSTICK_AXIS_MIN);
    wheel.axis(1, SDL_JOYSTICK_AXIS_MAX);
    CHECK(devices.poll());
    const lcd::InputDevice* found = testWheel(devices);
    REQUIRE(found != nullptr);
    CHECK(found->vendor == 0x1234);
    REQUIRE(found->axes.size() == 2);
    REQUIRE(found->buttons.size() == 3);
    devices.poll();
    CHECK_FALSE(found->axes[0].heard);
    CHECK(found->axes[1].heard);
    CHECK(found->axes[1].value == 1.0);

    wheel.axis(0, 0);
    wheel.button(2, true);
    // SDL takes a virtual joystick's changes over at one update and shows them at the next
    devices.poll();
    CHECK_FALSE(devices.poll());
    found = testWheel(devices);
    CHECK(found->axes[0].heard);
    CHECK(found->axes[0].value == 0.0);
    CHECK(found->buttons[2]);
    CHECK_FALSE(found->buttons[0]);
    // Back at the lowest value, it is believed
    wheel.axis(0, SDL_JOYSTICK_AXIS_MIN);
    devices.poll();
    devices.poll();
    CHECK(testWheel(devices)->axes[0].heard);
    CHECK(testWheel(devices)->axes[0].value == -1.0);

    wheel.unplug();
    CHECK(devices.poll());
    CHECK(testWheel(devices) == nullptr);
    CHECK(SDL_WasInit(SDL_INIT_VIDEO) == 0);
}
