// Waiting for the button, stick or lever that the player gives to an action: what counts as pressed against
// the web version (tests/bindings_reference.json, from tools/bindings-reference.ts), and the rest with
// made-up devices
#include "input/controls.hpp"
#include "input/input_capture.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <fstream>
#include <string>
#include <vector>

using namespace lcd;

namespace {

using Json = nlohmann::json;
using Wants = InputCapture::Wants;

PadReading padIn(const Json& v) {
    PadReading out{.leftX = v["axes"][0],
                   .leftY = v["axes"][1],
                   .rightX = v["axes"][2],
                   .rightY = v["axes"][3],
                   .leftTrigger = v["left"],
                   .rightTrigger = v["right"],
                   .buttons = {}};
    for (const int b : v["down"].get<std::vector<int>>())
        out.buttons.set(static_cast<std::size_t>(b));
    out.buttons[kLeftTriggerButton] = out.leftTrigger > kTriggerPressed;
    out.buttons[kRightTriggerButton] = out.rightTrigger > kTriggerPressed;
    return out;
}

InputDevice gamepad() {
    InputDevice d;
    d.id = 1;
    d.gamepad = true;
    d.axes.assign(6, {0.0, true});
    d.buttons.assign(15, false);
    return d;
}

InputDevice wheel() {
    InputDevice d;
    d.id = 2;
    d.vendor = 0x046d;
    d.product = 0xc24f;
    d.axes = {{0.0, true}, {1.0, true}, {1.0, true}, {1.0, true}};
    d.buttons.assign(25, false);
    d.hats = {0};
    return d;
}

InputDevice handbrake() {
    InputDevice d;
    d.id = 3;
    d.vendor = 0x0eb7;
    d.product = 0x1;
    d.axes = {{0.0, false}, {0.1, true}};
    d.buttons.assign(2, false);
    return d;
}

} // namespace

TEST_CASE("a button or a stick's push is caught as in the web version") {
    std::ifstream in(std::string(LCD_REPOSITORY) + "/native/tests/bindings_reference.json");
    REQUIRE(in);
    const Json reference = Json::parse(in);
    int sticks = 0;
    int buttons = 0;
    for (const Json& run : reference["captureRuns"]) {
        const PadReading rest = padIn(run["first"]);
        PadReading before = rest;
        for (const Json& f : run["frames"]) {
            CAPTURE(f);
            const PadReading now = padIn(f);
            const std::optional<int> button = newlyPressedButton(before, now);
            REQUIRE(button.has_value() != f["button"].is_null());
            if (button)
                REQUIRE(*button == f["button"].get<int>());
            const std::optional<PedalSource> pedal = newlyPressedPedal(rest, before, now);
            REQUIRE(pedal.has_value() != f["pedal"].is_null());
            if (pedal) {
                REQUIRE(pedal->axis == (f["pedal"]["kind"] == "axis"));
                REQUIRE(pedal->number == f["pedal"][pedal->axis ? "axis" : "button"].get<int>());
                if (pedal->axis)
                    REQUIRE(pedal->sign == f["pedal"]["sign"].get<int>());
                (pedal->axis ? sticks : buttons)++;
            }
            before = now;
        }
    }
    CHECK(sticks > 300);
    CHECK(buttons > 300);
}

TEST_CASE(
    "a capture waits for a press, gives up after a while, and keeps the menus still until it is let go") {
    InputDevice pad = gamepad();
    InputCapture capture;
    CHECK_FALSE(capture.holdsMenus({pad}, 0.0));
    // The button that opened it is still down
    pad.buttons[0] = true;
    capture.start(Wants::PadButton, {pad}, 0.0);
    CHECK(capture.running());
    CHECK(capture.holdsMenus({pad}, 0.0));
    CHECK_FALSE(capture.update({pad}, 10.0).padButton);
    pad.buttons[0] = false;
    CHECK_FALSE(capture.update({pad}, 20.0).padButton);
    // The left shoulder is 9 in SDL, 4 in a browser
    pad.buttons[9] = true;
    CHECK(capture.update({pad}, 30.0).padButton == 4);
    // Refused, it goes on: held, it isn't pressed again
    CHECK_FALSE(capture.update({pad}, 40.0).padButton);
    capture.stop(50.0);
    CHECK_FALSE(capture.running());
    CHECK(capture.holdsMenus({pad}, 60.0));
    pad.buttons[9] = false;
    CHECK_FALSE(capture.holdsMenus({pad}, 70.0));
    // Once free, they stay so
    pad.buttons[9] = true;
    CHECK_FALSE(capture.holdsMenus({pad}, 80.0));

    // A stuck button holds them for two seconds only
    capture.start(Wants::PadButton, {pad}, 100.0);
    capture.stop(200.0);
    CHECK(capture.holdsMenus({pad}, 2199.0));
    CHECK_FALSE(capture.holdsMenus({pad}, 2200.0));

    // Nothing pressed
    capture.start(Wants::Key, {pad}, 3000.0);
    capture.update({pad}, 8999.0);
    CHECK(capture.running());
    capture.update({pad}, 9000.0);
    CHECK_FALSE(capture.running());

    // One plugged in meanwhile starts from what it says first
    capture.start(Wants::PadButton, {}, 10000.0);
    CHECK_FALSE(capture.update({pad}, 10010.0).padButton);
    pad.buttons[1] = true;
    CHECK(capture.update({pad}, 10020.0).padButton == 1);
}

TEST_CASE("a pedal's place is a stick's push too, and the stick has to come back before the menus go on") {
    InputDevice pad = gamepad();
    InputCapture capture;
    capture.start(Wants::PadPedal, {pad}, 0.0);
    pad.axes[static_cast<std::size_t>(GamepadAxis::RightY)].value = -0.7;
    CHECK(capture.update({pad}, 10.0).pedal == PedalSource{true, 3, -1});
    capture.stop(20.0);
    CHECK(capture.holdsMenus({pad}, 30.0));
    pad.axes[static_cast<std::size_t>(GamepadAxis::RightY)].value = -0.2;
    CHECK_FALSE(capture.holdsMenus({pad}, 40.0));
    capture.start(Wants::PadPedal, {pad}, 50.0);
    pad.axes[static_cast<std::size_t>(GamepadAxis::RightTrigger)].value = 0.5;
    CHECK(capture.update({pad}, 60.0).pedal == PedalSource{false, 7, 0});
}

TEST_CASE("a wheel's and other devices' buttons and hats are caught, a gamepad's not") {
    InputDevice pad = gamepad();
    InputDevice rim = wheel();
    InputDevice lever = handbrake();
    InputCapture capture;
    rim.buttons[3] = true;
    capture.start(Wants::DeviceButton, {pad, rim, lever}, 0.0);
    pad.buttons[2] = true;
    CHECK_FALSE(capture.update({pad, rim, lever}, 10.0).button);
    lever.buttons[1] = true;
    CHECK(capture.update({pad, rim, lever}, 20.0).button == WheelButton{"0eb7:0001", 1, -1, 0});
    CHECK_FALSE(capture.update({pad, rim, lever}, 30.0).button);
    rim.buttons[3] = false;
    CHECK_FALSE(capture.update({pad, rim, lever}, 40.0).button);
    rim.buttons[3] = true;
    CHECK(capture.update({pad, rim, lever}, 50.0).button == WheelButton{"046d:c24f", 3, -1, 0});
    // Between two directions neither is meant
    rim.hats = {kHatUp | kHatRight};
    CHECK_FALSE(capture.update({pad, rim, lever}, 60.0).button);
    rim.hats = {kHatRight};
    CHECK(capture.update({pad, rim, lever}, 70.0).button == WheelButton{"046d:c24f", -1, 0, kHatRight});
    CHECK_FALSE(capture.update({pad, rim, lever}, 80.0).button);
    capture.stop(90.0);
    rim.buttons[3] = lever.buttons[1] = pad.buttons[2] = false;
    CHECK(capture.holdsMenus({pad, rim, lever}, 100.0));
    rim.hats = {0};
    CHECK_FALSE(capture.holdsMenus({pad, rim, lever}, 110.0));
}

TEST_CASE("a handbrake lever is caught once pulled and let go, with how far it goes") {
    InputDevice pad = gamepad();
    InputDevice rim = wheel();
    InputDevice lever = handbrake();
    InputCapture capture;
    capture.start(Wants::Lever, {pad, rim, lever}, 0.0);
    // The rim, the pedals and a gamepad's sticks are no levers
    for (InputAxis& axis : rim.axes)
        axis.value = -1.0;
    pad.axes[0].value = 1.0;
    CHECK_FALSE(capture.update({pad, rim, lever}, 10.0).lever);
    rim.axes = wheel().axes;
    pad.axes[0].value = 0.0;
    CHECK_FALSE(capture.update({pad, rim, lever}, 20.0).lever);
    // An axis that hadn't said anything: its made-up 0 is no rest
    lever.axes[0] = {-0.98, true};
    CHECK_FALSE(capture.update({pad, rim, lever}, 30.0).lever);
    // A nudge isn't a pull
    lever.axes[0].value = -0.6;
    CHECK_FALSE(capture.update({pad, rim, lever}, 40.0).lever);
    lever.axes[0].value = -0.98;
    CHECK_FALSE(capture.update({pad, rim, lever}, 50.0).lever);
    lever.axes[0].value = 0.3;
    CHECK_FALSE(capture.update({pad, rim, lever}, 5900.0).lever);
    lever.axes[0].value = 0.82;
    // Pulled further, it has its time again
    CHECK_FALSE(capture.update({pad, rim, lever}, 5950.0).lever);
    lever.axes[0].value = 0.4;
    CHECK_FALSE(capture.update({pad, rim, lever}, 6100.0).lever);
    lever.axes[0].value = -0.9;
    CHECK(capture.update({pad, rim, lever}, 6200.0).lever == WheelAxis{"0eb7:0001", 0, -0.98, 0.82});
    // One that goes down as it is pulled
    capture.start(Wants::Lever, {lever}, 10000.0);
    lever.axes[1].value = -0.9;
    CHECK_FALSE(capture.update({lever}, 10010.0).lever);
    lever.axes[1].value = 0.1;
    CHECK(capture.update({lever}, 10020.0).lever == WheelAxis{"0eb7:0001", 1, 0.1, -0.9});
}
