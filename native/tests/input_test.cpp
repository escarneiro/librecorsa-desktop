#include "input/controls.hpp"
#include "input/wheel_driver.hpp"

#include <SDL3/SDL.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <unistd.h>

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

TEST_CASE("the buttons bound on a wheel and on what is beside it are read, and a lever for the handbrake") {
    lcd::InputDevice wheel = g29(0.0, 1.0, 1.0, 1.0);
    wheel.buttons.resize(25);
    wheel.hats = {0};
    CHECK(lcd::deviceKey(wheel) == "046d:c24f");
    const lcd::WheelButtons& usual = lcd::defaultWheelButtons();
    CHECK(lcd::readButtons({wheel}, usual, std::nullopt).held.none());
    const auto only = [&](lcd::PadAction action) {
        lcd::ActionSet out;
        lcd::add(out, action);
        return lcd::readButtons({wheel}, usual, std::nullopt).held == out;
    };
    wheel.buttons[4] = true;
    CHECK(only(lcd::PadAction::ShiftUp));
    wheel.buttons[4] = false;
    wheel.buttons[5] = true;
    CHECK(only(lcd::PadAction::ShiftDown));
    wheel.buttons[5] = false;
    wheel.buttons[9] = true;
    CHECK(only(lcd::PadAction::Pause));
    wheel.buttons[9] = false;
    wheel.hats = {lcd::kHatLeft};
    CHECK(only(lcd::PadAction::MfdPrev));
    CHECK(
        lcd::readButtons({wheel}, usual, std::nullopt).menu[static_cast<std::size_t>(lcd::MenuButton::Left)]);
    wheel.hats = {lcd::kHatUp | lcd::kHatRight};
    const lcd::ActionSet both = lcd::readButtons({wheel}, usual, std::nullopt).held;
    CHECK(both.count() == 2);
    CHECK(has(both, lcd::PadAction::MfdUp));
    CHECK(has(both, lcd::PadAction::MfdNext));

    // A handbrake of another make, with a button on it
    lcd::InputDevice lever;
    lever.vendor = 0x0eb7;
    lever.product = 0x1;
    lever.axes = {{0.2, true}, {-1.0, false}};
    // Its fifth isn't the wheel's paddle
    lever.buttons = {false, true, false, false, true};
    CHECK(lcd::readButtons({wheel, lever}, usual, std::nullopt).held == both);
    lcd::WheelButtons bound = usual;
    bound[static_cast<std::size_t>(lcd::PadAction::Restart)] = lcd::WheelButton{"0eb7:0001", 1, -1, 0};
    bound[static_cast<std::size_t>(lcd::PadAction::Hud)] = lcd::WheelButton{"0eb7:0001", 7, -1, 0};
    bound[static_cast<std::size_t>(lcd::PadAction::Camera)] = lcd::WheelButton{"0eb7:0001", -1, 2, 1};
    lcd::DeviceButtons now =
        lcd::readButtons({wheel, lever}, bound, lcd::WheelAxis{"0eb7:0001", 0, -0.8, 1.0});
    CHECK(has(now.held, lcd::PadAction::Restart));
    CHECK_FALSE(has(now.held, lcd::PadAction::Hud));
    CHECK_FALSE(has(now.held, lcd::PadAction::Camera));
    CHECK(now.lever == lcd::pedalValue(0.2, {-0.8, 1.0}));
    CHECK(now.lever > 0.5);
    // Not heard, not there, or on another device
    for (const lcd::WheelAxis& other :
         {lcd::WheelAxis{"0eb7:0001", 1, 1.0, -1.0}, lcd::WheelAxis{"0eb7:0001", 5, 0.0, 1.0},
          lcd::WheelAxis{"0eb7:0002", 0, -0.8, 1.0}})
        CHECK(lcd::readButtons({wheel, lever}, bound, other).lever == 0.0);
    // A gamepad's buttons aren't read here
    lever.gamepad = true;
    now = lcd::readButtons({lever}, bound, lcd::WheelAxis{"0eb7:0001", 0, -0.8, 1.0});
    CHECK(now.held.none());
    CHECK(now.lever == 0.0);
}

TEST_CASE("a G29 is read for driving with its pedals at rest until heard, and its driver's rotation") {
    lcd::InputDevice wheel = g29(-0.5, 0.25, -1.0, 0.0);
    wheel.rotation = 540.0;
    lcd::InputDevice pad;
    pad.gamepad = true;
    pad.axes.resize(6);
    CHECK_FALSE(lcd::readWheel({}));
    CHECK_FALSE(lcd::readWheel({pad}));
    const lcd::WheelReading read = lcd::readWheel({pad, wheel}).value();
    CHECK(read.steer == -0.5);
    CHECK(read.throttle == -1.0);
    CHECK(read.brake == 0.0);
    CHECK(read.clutch == 0.25);
    CHECK(read.rotation == 540.0);
    wheel.rotation.reset();
    for (lcd::InputAxis& a : wheel.axes)
        a.heard = false;
    const lcd::WheelReading rest = lcd::readWheel({wheel}).value();
    CHECK_FALSE(rest.rotation);
    CHECK(rest.steer == 0.0);
    CHECK(rest.throttle == 1.0);
    CHECK(rest.brake == 1.0);
    CHECK(rest.clutch == 1.0);
    // Without its buttons and axes
    wheel.buttons.clear();
    wheel.axes.clear();
    const lcd::WheelReading bare = lcd::readWheel({wheel}).value();
    CHECK(bare.throttle == 1.0);
    // Nor is a G29 a gamepad to drive with
    CHECK_FALSE(lcd::readPad({wheel}));
}

TEST_CASE("a wheel's rotation is read where its Linux driver keeps it") {
    namespace fs = std::filesystem;
    const fs::path system = fs::temp_directory_path() / ("lcd-wheel-" + std::to_string(::getpid()));
    fs::remove_all(system);
    const fs::path event = system / "class/input/event13/device/device";
    const fs::path hidraw = system / "class/hidraw/hidraw4/device";
    fs::create_directories(event);
    fs::create_directories(hidraw);
    const auto write = [](const fs::path& file, const char* text) { std::ofstream(file) << text; };
    write(event / "range", "900\n");
    write(hidraw / "range", "540");

    const auto file = lcd::rotationFile("/dev/input/event13", system.string());
    REQUIRE(file);
    CHECK(lcd::readRotation(*file) == 900.0);
    const auto raw = lcd::rotationFile("/dev/hidraw4", system.string());
    REQUIRE(raw);
    CHECK(lcd::readRotation(*raw) == 540.0);
    CHECK_FALSE(lcd::rotationFile("/dev/input/event12", system.string()));
    CHECK_FALSE(lcd::rotationFile("/dev/input/js0", system.string()));
    CHECK_FALSE(lcd::rotationFile("", system.string()));
    for (const char* wrong : {"", "wide", "900 degrees", "-900", "20", "99999", "9999999999999"}) {
        CAPTURE(wrong);
        write(event / "range", wrong);
        CHECK_FALSE(lcd::readRotation(*file));
    }
    write(event / "range", "39");
    CHECK_FALSE(lcd::readRotation(*file));
    write(event / "range", "40");
    CHECK(lcd::readRotation(*file) == 40.0);
    write(event / "range", "3601");
    CHECK_FALSE(lcd::readRotation(*file));
    write(event / "range", "3600");
    CHECK(lcd::readRotation(*file) == 3600.0);
    write(event / "range", " 1080 \n");
    CHECK(lcd::readRotation(*file) == 1080.0);
    fs::remove_all(system);
    CHECK_FALSE(lcd::readRotation(*file));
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
