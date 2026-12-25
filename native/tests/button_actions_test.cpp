// What bound buttons, pedals and keys do as they are held, against the web version
// (tests/bindings_reference.json, from tools/bindings-reference.ts)
#include "input/button_actions.hpp"
#include "input/driving.hpp"
#include "input/free_look.hpp"
#include "input/keys_down.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <string>
#include <vector>

using namespace lcd;

namespace {

using Json = nlohmann::json;

const Json& reference() {
    static const Json json = [] {
        std::ifstream in(std::string(LCD_REPOSITORY) + "/native/tests/bindings_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return json;
}

std::optional<PedalSource> sourceIn(const Json& v) {
    if (v.is_null())
        return std::nullopt;
    if (v["kind"] == "axis")
        return PedalSource{true, v["axis"], v["sign"]};
    return PedalSource{false, v["button"], 0};
}

std::vector<std::string> named(const ActionSet& set) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < kPadActions; i++)
        if (set[i])
            out.emplace_back(idOf(static_cast<PadAction>(i)));
    std::ranges::sort(out);
    return out;
}

} // namespace

TEST_CASE("bound buttons and pedals do as the web's DeviceInputReader has them") {
    int presses = 0;
    for (const Json& run : reference()["deviceRuns"]) {
        PadButtons buttons;
        std::array<int, kPadActions> onWheel{};
        for (std::size_t i = 0; i < kPadActions; i++) {
            const char* id = idOf(static_cast<PadAction>(i));
            if (const Json& b = run["buttons"][id]; !b.is_null())
                buttons[i] = b.get<int>();
            onWheel[i] = run["wheelButtons"][id].is_null() ? -1 : run["wheelButtons"][id].get<int>();
        }
        const std::array sources{sourceIn(run["sources"]["throttle"]), sourceIn(run["sources"]["brake"]),
                                 sourceIn(run["sources"]["clutch"])};
        ButtonActions actions;
        for (const Json& f : run["frames"]) {
            std::optional<PadReading> pad;
            const bool wheel = !f["wheel"].is_null();
            if (!f["pad"].is_null()) {
                pad = PadReading{.leftX = f["pad"]["axes"][0],
                                 .leftY = f["pad"]["axes"][1],
                                 .rightX = f["pad"]["axes"][2],
                                 .rightY = f["pad"]["axes"][3],
                                 .leftTrigger = f["pad"]["left"],
                                 .rightTrigger = f["pad"]["right"],
                                 .buttons = {}};
                // Beside a wheel the web reads none of them
                for (const int b : f["pad"]["down"].get<std::vector<int>>())
                    pad->buttons.set(static_cast<std::size_t>(b));
            }
            ActionSet bound;
            if (wheel)
                for (std::size_t i = 0; i < kPadActions; i++)
                    if (std::ranges::find(f["wheel"], Json(onWheel[i])) != f["wheel"].end())
                        bound.set(i);
            const ButtonActions::Frame now =
                actions.update(buttons, wheel ? std::nullopt : pad, wheel, bound);
            CAPTURE(f);
            REQUIRE(named(now.held) == f["held"].get<std::vector<std::string>>());
            REQUIRE(named(now.pressed) == f["pressed"].get<std::vector<std::string>>());
            presses += static_cast<int>(now.pressed.count());
            if (pad && !wheel)
                for (std::size_t i = 0; i < 3; i++)
                    CHECK(padPedal(*pad, sources[i], run["deadzone"]) == f["pedals"][i].get<double>());
        }
    }
    CHECK(presses > 1500);
}

TEST_CASE("the keys held act as the web's PhysicalKeys has them") {
    int busy = 0;
    for (const Json& run : reference()["holdRuns"]) {
        KeyBindings bindings;
        for (std::size_t i = 0; i < kWebKeyActions; i++)
            bindings[i] = run["keys"][idOf(static_cast<KeyAction>(i))].get<std::vector<std::string>>();
        const auto lookup = keyLookup(bindings);
        KeysDown keys;
        for (const Json& step : run["steps"]) {
            const std::string way = step["way"];
            const std::string owner = step["owner"];
            if (way == "clear")
                keys.clear();
            else if (way == "up")
                keys.release(step["code"]);
            else
                keys.press(step["code"],
                           owner == "drive"  ? KeysDown::Owner::Drive
                           : owner == "menu" ? KeysDown::Owner::Menu
                                             : KeysDown::Owner::SeatPanel,
                           way == "repeat", step["alt"]);
            const HeldKeys now = keys.held(lookup);
            std::vector<std::string> held;
            for (const auto& [on, id] : {std::pair{now.throttle, "throttle"},
                                         {now.brake, "brake"},
                                         {now.left, "steerLeft"},
                                         {now.right, "steerRight"},
                                         {now.halfThrottle, "throttleHalf"},
                                         {now.halfBrake, "brakeHalf"},
                                         {now.clutch, "clutch"},
                                         {now.handbrake, "handbrake"},
                                         {now.gearUp, "shiftUp"},
                                         {keys.flash(lookup), "headlightFlash"}})
                if (on)
                    held.emplace_back(id);
            std::ranges::sort(held);
            // Not in the port yet
            std::vector<std::string> theirs = step["held"].get<std::vector<std::string>>();
            std::erase(theirs, "boostHold");
            CAPTURE(step);
            REQUIRE(held == theirs);
            busy += held.size() > 1 ? 1 : 0;
        }
    }
    CHECK(busy > 500);
}

TEST_CASE("the right stick turns the head as the web's stickToLook does") {
    const Json& looks = reference()["looks"];
    REQUIRE(looks.size() == 2000);
    for (const Json& l : looks) {
        const LookAngles now = stickToLook(l[0], l[1], {.range = l[2], .invertY = l[3]});
        CAPTURE(l);
        CHECK(now.yaw == l[4].get<double>());
        CHECK(now.pitch == l[5].get<double>());
    }
    const double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK(stickToLook(nan, 1.0, {}).pitch == 0.0);
    CHECK(stickToLook(1.0, 0.0, {.range = nan}).yaw == stickToLook(1.0, 0.0, {}).yaw);
}

TEST_CASE("beside a wheel a gamepad drives nothing, but its other buttons go on") {
    ButtonActions actions;
    PadButtons buttons;
    PadReading pad;
    // Past the triggers, which go by how far they are pulled
    int number = 8;
    for (const PadAction action : {PadAction::ShiftUp, PadAction::Neutral, PadAction::Handbrake,
                                   PadAction::Boost, PadAction::Overtake, PadAction::Pause, PadAction::Hud}) {
        buttonOf(buttons, action) = number;
        pad.buttons.set(static_cast<std::size_t>(number++));
    }
    CHECK(actions.update(buttons, pad, false, {}).held.count() == 7);
    CHECK(named(actions.update(buttons, pad, true, {}).held) == std::vector<std::string>{"hud", "pause"});
}

TEST_CASE("what a menu does with a key doesn't go on into the drive") {
    const std::map<std::string, KeyAction> lookup{{"Backspace", KeyAction::Throttle},
                                                  {"KeyW", KeyAction::Brake}};
    KeysDown keys;
    keys.press("Backspace", KeysDown::Owner::Menu, false, false);
    keys.press("KeyW", KeysDown::Owner::Menu, false, false);
    CHECK_FALSE(keys.held(lookup).throttle);
    CHECK(keys.held(lookup).brake);
    // Still held as the menu closes, it is the drive's by the keyboard's own repeating
    keys.press("Backspace", KeysDown::Owner::Drive, true, false);
    CHECK(keys.held(lookup).throttle);
}

TEST_CASE("a button box's press counts in the frame the gamepad is unplugged") {
    ButtonActions actions;
    actions.update({}, PadReading{}, false, {});
    ActionSet box;
    add(box, PadAction::Hud);
    CHECK(named(actions.update({}, std::nullopt, false, box).pressed) == std::vector<std::string>{"hud"});
    // Held on as the gamepad comes back, it is no new press
    CHECK(actions.update({}, PadReading{}, false, box).pressed.none());
}
