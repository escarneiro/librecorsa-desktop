#include "hud/start_board.hpp"

#include <doctest/doctest.h>

#include <limits>

// A race's start on the HUD, worked out by hand from the web's StartLights.tsx and LaunchCue.tsx

namespace {

using lcd::Formation;
using lcd::FormationGauge;
using lcd::hud::SpeedUnit;
using Stage = Formation::Stage;

} // namespace

TEST_CASE("a rolling start's board says how fast to go, and counts down to the green flag") {
    Formation formation{.stage = Stage::Rolling, .pace = 80.0 / 3.6, .toLine = 200.0};
    auto board = lcd::hud::rollingBoard(formation, 80.04, true, SpeedUnit::Kmh);
    CHECK(board.limit == 80);
    CHECK(board.unit == "km/h");
    CHECK(board.headline == "Rolling start");
    CHECK(board.line == "Hold 80 km/h");
    CHECK(board.speed == "80.0");
    CHECK(board.gauge.zone == FormationGauge::Zone::Hold);
    CHECK(board.gauge == lcd::formationGauge(80.04, 80.0 / 3.6));
    CHECK_FALSE(board.count);
    CHECK(board.limited);

    formation.stage = Stage::Ready;
    board = lcd::hud::rollingBoard(formation, 40.0, false, SpeedUnit::Kmh);
    CHECK(board.headline == "Get ready for green");
    CHECK(board.line == "Speed up to 80 km/h");
    CHECK_FALSE(board.count);
    CHECK_FALSE(board.limited);
    for (const auto& [stage, count] : {std::pair{Stage::Three, 3}, {Stage::Two, 2}, {Stage::One, 1}}) {
        formation.stage = stage;
        CHECK(lcd::hud::rollingBoard(formation, 80.0, false, SpeedUnit::Kmh).count == count);
    }

    // In miles, and with a speed that isn't one
    board = lcd::hud::rollingBoard(formation, 160.9344, false, SpeedUnit::Mph);
    CHECK(board.limit == 50);
    CHECK(board.line == "Slow down: limit 50 mph");
    CHECK(board.speed == "100.0");
    board =
        lcd::hud::rollingBoard(formation, std::numeric_limits<double>::quiet_NaN(), false, SpeedUnit::Kmh);
    CHECK(board.speed == "0.0");
}

TEST_CASE("the launch cue follows the clutch and the revs") {
    const std::array<double, 2> revs{4000.0, 5000.0};
    auto cue = lcd::hud::launchCue(0.5, 1000.0, revs);
    CHECK(cue.clutch == 0.5);
    CHECK_FALSE(cue.clutchIn);
    CHECK(cue.revs == 0.25);
    CHECK_FALSE(cue.revsUp);
    cue = lcd::hud::launchCue(0.9, 4000.0, revs);
    CHECK(cue.clutchIn);
    CHECK(cue.revs == 1.0);
    CHECK(cue.revsUp);
    cue = lcd::hud::launchCue(0.89, 6000.0, revs);
    CHECK_FALSE(cue.clutchIn);
    CHECK(cue.revs == 1.0);
    CHECK(lcd::hud::launchCue(1.0, std::numeric_limits<double>::quiet_NaN(), revs).revs == 0.0);
    CHECK(lcd::hud::launchCue(1.0, -50.0, revs).revs == 0.0);
}

TEST_CASE("why a car is out, in the web's words") {
    using lcd::OutReason;
    CHECK(lcd::hud::outWords(OutReason::Damage) == "Terminal damage");
    CHECK(lcd::hud::outWords(OutReason::Collision) == "Collision damage");
    CHECK(lcd::hud::outWords(OutReason::Wall) == "Barrier impact");
    CHECK(lcd::hud::outWords(OutReason::Suspension) == "Suspension failure");
    CHECK(lcd::hud::outWords(OutReason::TrackLimits) == "Track limits");
    CHECK(lcd::hud::outWords(OutReason::TimeLimit) == "Time expired");
}
