// The headlights' button, the flash and the switch against the web's (tests/headlamps_reference.json, from
// tools/headlamps-reference.ts)
#include "input/headlight_switch.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>

namespace {

const nlohmann::json& switchReference() {
    static const nlohmann::json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/headlamps_reference.json");
        REQUIRE(in);
        return nlohmann::json::parse(in);
    }();
    return all;
}

} // namespace

TEST_CASE("the headlights' button flashes, and switches when it is held") {
    lcd::HeadlightButton button;
    lcd::FlashTimer timer;
    std::size_t switched = 0;
    for (const nlohmann::json& frame : switchReference()["presses"]) {
        const double now = frame[0].get<double>();
        const bool active = frame[2].get<bool>();
        CAPTURE(now);
        const lcd::HeadlightButton::Step step = button.update(frame[1].get<bool>(), now, active);
        CHECK(step.flash == frame[3].get<bool>());
        CHECK(step.switches == frame[4].get<bool>());
        CHECK(timer.update(step.flash, now, active) == frame[5].get<bool>());
        switched += step.switches ? 1 : 0;
    }
    CHECK(switched > 5);
}

TEST_CASE("a flash that is asked for while the game is paused begins when it goes on") {
    lcd::FlashTimer timer;
    CHECK_FALSE(timer.update(true, 1000.0, false));
    CHECK(timer.update(true, 1400.0, true));
    CHECK(timer.update(false, 1550.0, true));
    CHECK_FALSE(timer.update(false, 1570.0, true));
}

TEST_CASE("the headlights come on in the dark and in rain, unless the player says otherwise") {
    lcd::HeadlightSwitch lights;
    std::size_t on = 0;
    for (const nlohmann::json& moment : switchReference()["auto"]) {
        CHECK(lights.on(moment[0].get<double>(), moment[1].get<double>()) == moment[2].get<bool>());
        on += moment[2].get<bool>() ? 1 : 0;
    }
    CHECK(on > 10);
    CHECK(on < 55);
    CHECK_FALSE(lights.on(6.0, 0.25));
    lights.turn(-10.0, 0.0);
    CHECK_FALSE(lights.on(-10.0, 0.0));
    CHECK_FALSE(lights.on(40.0, 0.0));
    lights.turn(40.0, 0.0);
    CHECK(lights.on(40.0, 0.0));
    CHECK(lights.on(-10.0, 0.0));
    lights.leaveToGame();
    CHECK_FALSE(lights.on(40.0, 0.0));
    CHECK(lights.on(-10.0, 0.0));
}
