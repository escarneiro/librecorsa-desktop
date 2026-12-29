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
    SDL_JoystickID id() const { return id_; }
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

TEST_CASE("the device that the player chose drives, whatever else is plugged in") {
    lcd::InputDevice wheel = g29(0.0, 0.0, 0.0, 0.0);
    wheel.id = 4;
    lcd::InputDevice pad;
    pad.id = 7;
    pad.gamepad = true;
    pad.axes.resize(6);
    lcd::InputDevice second = pad;
    second.id = 8;
    lcd::InputDevice box;
    box.id = 9;
    box.axes.resize(2);
    using Id = std::optional<std::uint32_t>;
    const auto drives = [&](std::string_view choice, const std::vector<lcd::InputDevice>& devices) {
        return lcd::drivingDevice(devices, {}, choice);
    };
    const std::vector<lcd::InputDevice> all{box, pad, second, wheel};
    CHECK(drives("auto", all) == Id(4));
    CHECK(drives("wheel", all) == Id(4));
    CHECK(drives("controller", all) == Id(7));
    CHECK_FALSE(drives("keyboard", all));
    // Without the wheel the gamepad takes over; without the gamepad the wheel doesn't, as it would move by
    // itself
    CHECK(drives("auto", {box, pad}) == Id(7));
    CHECK(drives("wheel", {box, pad}) == Id(7));
    CHECK_FALSE(drives("controller", {box, wheel}));
    CHECK_FALSE(drives("auto", {box}));
}

TEST_CASE("what the player calibrated goes before a known wheel's axes, on whichever devices") {
    lcd::InputDevice wheel = g29(-0.5, 0.25, -1.0, 0.0);
    wheel.id = 4;
    wheel.name = "G29";
    lcd::InputDevice other;
    other.id = 9;
    other.name = "Pedals";
    other.vendor = 0x0eb7;
    other.product = 0x1;
    other.rotation = 1080.0;
    other.axes = {{0.4, true}, {-0.6, true}, {0.0, false}};
    // Alone, it is a wheel only once its rim is known
    lcd::WheelAxes own;
    own.throttle = lcd::WheelAxis{"0eb7:0001", 1, -0.9, 0.3};
    CHECK_FALSE(lcd::readWheel({other}, own));
    CHECK_FALSE(lcd::isWheel(other, own));
    CHECK(lcd::isWheel(wheel, own));

    lcd::WheelReading read = lcd::readWheel({wheel, other}, own).value();
    CHECK(read.device == 4);
    CHECK(read.steer == -0.5);
    CHECK(read.throttle == -0.6);
    CHECK(read.throttleAxis.idle == -0.9);
    CHECK(read.throttleAxis.full == 0.3);
    CHECK(read.brake == 0.0);
    CHECK(read.brakeAxis.idle == 1.0);
    CHECK(read.brakeAxis.full == -1.0);
    CHECK_FALSE(read.ownClutch);
    // Unplugged, the known wheel's own again
    CHECK(lcd::readWheel({wheel}, own)->throttle == -1.0);
    CHECK(lcd::readWheel({wheel}, own)->throttleAxis.idle == 1.0);

    own.steer = lcd::WheelRim{"0eb7:0001", 0, 0.1, true};
    own.clutch = lcd::WheelAxis{"0eb7:0001", 2, 0.8, -0.8};
    read = lcd::readWheel({wheel, other}, own).value();
    CHECK(read.device == 9);
    CHECK(read.rotation == 1080.0);
    CHECK(read.steer == 0.4);
    CHECK(read.steerAxis.center == 0.1);
    CHECK(read.steerAxis.invert);
    CHECK(read.steerHeard);
    CHECK(read.ownClutch);
    // Not heard: let go, wherever that is
    CHECK(read.clutch == 0.8);
    other.axes[0].heard = false;
    read = lcd::readWheel({other}, own).value();
    CHECK(read.steer == 0.1);
    CHECK_FALSE(read.steerHeard);
    // No brake anywhere: it is up
    CHECK(lcd::pedalValue(read.brake, read.brakeAxis) == 0.0);
    CHECK(lcd::isWheel(other, own));
    // An axis that the device hasn't got
    own.steer->axis = 7;
    CHECK(lcd::readWheel({other}, own)->steer == 0.1);
    // A gamepad of the same make is none
    other.gamepad = true;
    CHECK_FALSE(lcd::readWheel({other}, own));
    CHECK_FALSE(lcd::isWheel(other, own));

    // A known wheel's axis given to another part has no other work
    lcd::WheelAxes moved;
    moved.handbrake = lcd::WheelAxis{"046d:c24f", 1, 1.0, -1.0};
    CHECK_FALSE(lcd::readWheel({wheel}, moved)->clutch);
    CHECK(lcd::leverPulled({wheel}, moved.handbrake) == lcd::pedalValue(0.25, {1.0, -1.0}));
    moved.throttle = lcd::WheelAxis{"046d:c24f", 3, 1.0, -1.0};
    read = lcd::readWheel({wheel}, moved).value();
    CHECK(read.throttle == 0.0);
    CHECK(read.brake == 1.0);
    moved.brake = lcd::WheelAxis{"046d:c24f", 0, 1.0, -1.0};
    CHECK_FALSE(lcd::readWheel({wheel}, moved));
}

TEST_CASE("where each part of the wheel is read is told, for the settings") {
    lcd::InputDevice wheel = g29(0.0, 1.0, 1.0, 1.0);
    wheel.name = "G29";
    lcd::WheelAxes own;
    int axis = 0;
    for (const auto& [part, usual] : {std::pair{lcd::WheelPart::Steer, 0},
                                      {lcd::WheelPart::Throttle, 2},
                                      {lcd::WheelPart::Brake, 3},
                                      {lcd::WheelPart::Clutch, 1}}) {
        CAPTURE(usual);
        const lcd::WheelPlace place = lcd::placeOf(part, {wheel}, own).value();
        CHECK(place.name == "G29");
        CHECK(place.axis == usual);
        CHECK_FALSE(place.own);
        CHECK_FALSE(lcd::placeOf(part, {}, own));
        lcd::WheelAxes mine;
        axis++;
        if (part == lcd::WheelPart::Steer)
            mine.steer = lcd::WheelRim{"0eb7:0001", axis, 0.0, false};
        else
            mine.pedal(part) = lcd::WheelAxis{"0eb7:0001", axis, 0.0, 1.0};
        // Calibrated, and not plugged in
        const lcd::WheelPlace away = lcd::placeOf(part, {wheel}, mine).value();
        CHECK(away.name.empty());
        CHECK(away.axis == axis);
        CHECK(away.own);
        mine.clear(part);
        CHECK(mine == lcd::WheelAxes{});
    }
    CHECK_FALSE(lcd::placeOf(lcd::WheelPart::Handbrake, {wheel}, own));
    own.handbrake = lcd::WheelAxis{"046d:c24f", 1, 1.0, -1.0};
    CHECK(lcd::placeOf(lcd::WheelPart::Handbrake, {wheel}, own)->name == "G29");
    CHECK_FALSE(lcd::placeOf(lcd::WheelPart::Clutch, {wheel}, own));
}

TEST_CASE("a wheel that SDL takes for a gamepad is read as the wheel it is") {
    lcd::InputDevices devices;
    VirtualJoystick rim(SDL_JOYSTICK_TYPE_WHEEL, 4, 6, "Mapped wheel");
    char guid[33];
    SDL_GUIDToString(SDL_GetJoystickGUIDForID(rim.id()), guid, sizeof guid);
    const std::string mapping = std::string(guid) + ",Mapped wheel,a:b0,b:b1,leftx:a0,righttrigger:a2,";
    REQUIRE(SDL_AddGamepadMapping(mapping.c_str()) >= 0);
    REQUIRE(SDL_IsGamepad(rim.id()));
    devices.poll();
    const lcd::InputDevice* found = named(devices, "Mapped wheel");
    REQUIRE(found != nullptr);
    CHECK_FALSE(found->gamepad);
    CHECK(found->axes.size() == 4);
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
