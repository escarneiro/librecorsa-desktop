#include "content/track_file.hpp"
#include "sim/dice.hpp"
#include "sim/lap_clock.hpp"
#include "sim/pit_run.hpp"
#include "sim/track.hpp"
#include "sim/tyre_calls.hpp"

#include <doctest/doctest.h>

#include <nlohmann/json.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

/// Against what the web's own code did (tools/pit-run-reference.ts), to the last bit
namespace {

using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

const Json& reference() {
    static const Json made = [] {
        std::ifstream in(kRepository / "native/tests/pit_run_reference.json");
        REQUIRE(in.is_open());
        return Json::parse(in);
    }();
    return made;
}

lcd::Track circuitOf(const Json& entry) {
    std::ifstream in(kRepository / "test-content/tracks/test_pad/track_data.json");
    Json raw = Json::parse(in);
    raw["pitLane"] = entry["pitLane"];
    raw["metadata"]["mesh"] = entry["mesh"];
    if (entry.contains("pitboxes"))
        raw["metadata"]["pitboxes"] = entry["pitboxes"];
    return lcd::Track(lcd::parseTrack(raw.dump(), "pad"));
}

std::vector<double> told(const lcd::PitRun& run, const lcd::PitRun::Step& step, double i) {
    const lcd::PitRun::Place& at = step.place;
    return {i,
            at.x,
            at.z,
            at.yaw,
            at.speed,
            at.laneM,
            at.offset,
            static_cast<double>(run.phase()),
            run.left(),
            step.served ? 1.0 : 0.0,
            step.released ? 1.0 : 0.0};
}

void drive(const lcd::PitLane& lane, const Json& of) {
    lcd::Dice dice(of["seed"].get<std::uint32_t>());
    std::optional<lcd::PitBox> box;
    if (!of["box"].is_null())
        box = lane.boxes.at(of["box"]);
    if (box && of.contains("offset"))
        box->offset = of["offset"];
    lcd::PitRun run(lane, box ? &*box : nullptr, of["x"], of["z"], of["speedMs"],
                    {.repair = of["repairS"]}, dice);
    double out = 0.0;
    int i = 0;
    for (const Json& web : of["steps"]) {
        lcd::PitRun::Step step;
        for (; i <= web[0].get<int>(); i++) {
            const bool clear = out < of["busy"][0] || out >= of["busy"][1];
            out += run.phase() == lcd::PitRun::Phase::Out ? 1.0 : 0.0;
            step = run.step(of["dt"], clear);
            if (i < web[0].get<int>())
                REQUIRE_FALSE((step.served || step.released));
        }
        REQUIRE(told(run, step, i - 1) == web.get<std::vector<double>>());
    }
    CHECK(of["steps"].back().back() == 1);
}

} // namespace

TEST_CASE("the computer's drivers go down the pit lane as in the web") {
    for (const Json& entry : reference().at("circuits")) {
        const lcd::Track track = circuitOf(entry);
        const auto lane = lcd::PitLane::build(*track.data().pitLane, track, track.data().pitBoxes);
        REQUIRE(lane);
        CHECK(lcd::lanePassesLine(*lane) == entry["passesLine"].get<bool>());
        for (const Json& of : entry["near"]) {
            const lcd::PitLane::Nearest at = lane->nearest(of[0], of[1], of[2]);
            CHECK(at.laneM == of[3].get<double>());
            CHECK(at.offset == of[4].get<double>());
        }
        for (const Json& of : entry["before"])
            CHECK(lane->entryS(of[0]) == of[1].get<double>());
        for (const Json& of : entry["boxes"])
            CHECK(lcd::boxOf(*lane, of[0], of[1]) == of[2].get<std::size_t>());
        for (const Json& of : entry["runs"])
            drive(*lane, of);
    }
}

TEST_CASE("the computer's drivers mean to stop when the web's do") {
    for (const Json& of : reference().at("plans")) {
        CAPTURE(of.dump());
        lcd::Dice dice(of[2].get<std::uint32_t>());
        CHECK(lcd::plannedStops(of[0], of[1], dice) == of[3].get<std::vector<int>>());
    }
    for (const Json& of : reference().at("own")) {
        CAPTURE(of.dump());
        const auto why = lcd::ownStop(of[0], of[3].get<bool>() ? std::optional(of[1].get<double>()) : std::nullopt, of[2]);
        CHECK((why == lcd::StopReason::Damage) == (of[4] == "damage"));
        CHECK((why == lcd::StopReason::Tyres) == (of[4] == "tyres"));
    }
}

TEST_CASE("the computer's drivers call for tyres as the web's do while the weather changes") {
    int went = 0;
    for (const Json& race : reference().at("races")) {
        lcd::TyreCalls calls;
        calls.reset(race["seed"].get<std::uint32_t>());
        const auto codes = race["codes"].get<std::vector<std::string>>();
        for (const Json& step : race["steps"]) {
            const double now = step[0];
            for (std::size_t i = 0; i < codes.size(); i++) {
                const Json& of = step[2][i];
                CAPTURE(now);
                CAPTURE(codes[i]);
                CAPTURE(of.dump());
                const auto tyres = static_cast<lcd::CompoundSlot>(of[0].get<int>());
                const lcd::TyreCalls::Call call = calls.update(now, step[1],
                                                               {.code = codes[i],
                                                                .tyres = tyres,
                                                                .rank = i,
                                                                .lapsDone = of[1],
                                                                .lapsLeft = of[2],
                                                                .racing = of[3] == 1});
                REQUIRE(static_cast<int>(call.tyres) == of[5].get<int>());
                REQUIRE(call.change == (of[6] == 1));
                REQUIRE(call.due == (of[7] == 1));
                const auto forStop = calls.forStop(codes[i], tyres);
                REQUIRE((forStop ? static_cast<int>(*forStop) : -1) == of[8].get<int>());
                REQUIRE(calls.mayEnter(codes[i], now, of[4] == 1) == (of[9] == 1));
                if (of[10] == 1)
                    calls.turnedAway(codes[i], now);
                if (of[10] == 2) {
                    calls.entered(codes[i], now);
                    calls.stopped(codes[i], now, of[1], static_cast<lcd::CompoundSlot>(of[11].get<int>()));
                    went++;
                }
            }
        }
    }
    CHECK(went > 20);
}

TEST_CASE("a lap clock goes back: laps since then never were, nor the flag") {
    lcd::LapClock clock(1000.0);
    clock.start(900.0);
    double now = 0.0;
    const auto driveTo = [&](double distance, double speed, lcd::LapClock::Finish finish) {
        while (clock.distance() < distance) {
            now += 0.1;
            clock.update(std::fmod(clock.distance() + speed * 0.1 + 1000.0, 1000.0), now, finish);
        }
    };
    driveTo(1500.0, 50.0, {.laps = 3.0});
    const double first = clock.last().value();
    driveTo(2500.0, 60.0, {.laps = 3.0});
    const double second = clock.best().value();
    CHECK(second < first);
    const double then = now;
    driveTo(3500.0, 80.0, {.laps = 3.0});
    REQUIRE(clock.finishedAt());
    REQUIRE(clock.best().value() < second);
    clock.goBack(500.0, then, 2499.0);
    CHECK(clock.distance() == doctest::Approx(2500.0));
    CHECK(clock.laps() == 2);
    CHECK(!clock.finishedAt());
    CHECK(clock.finishLaps() == 0);
    CHECK(clock.last() == second);
    CHECK(clock.best() == second);
    // The distance isn't known: from the last place
    clock.goBack(200.0, then - 5.0, std::nullopt);
    CHECK(clock.distance() == doctest::Approx(2200.0));
    CHECK(clock.lapsBy(1e9) == 2);
    // Behind the first line
    clock.goBack(950.0, 0.5, -50.0);
    CHECK(clock.laps() == 0);
    CHECK(!clock.last());
    CHECK(!clock.best());
    now = 0.5;
    driveTo(1010.0, 50.0, {});
    CHECK(clock.last() == 21500.0);
    // A flag before the moment stays
    lcd::LapClock over(1000.0);
    over.start(990.0);
    over.update(20.0, 1.0, {});
    over.update(500.0, 11.0, {});
    over.update(900.0, 25.0, {});
    over.update(10.0, 30.0, {.flag = true});
    REQUIRE(over.finishedAt());
    over.goBack(100.0, 31.0, 1100.0);
    CHECK(over.finishedAt() == 30.0);
}

TEST_CASE("tyre calls go back: who stopped, entered or was turned away since never did") {
    using lcd::CompoundSlot;
    lcd::TyreCalls calls;
    calls.reset(3);
    const auto due = [&](double now, double water) {
        const lcd::TyreCalls::Car car{
            .code = "ABC", .tyres = CompoundSlot::Soft, .rank = 3, .lapsDone = 5, .lapsLeft = 20};
        return calls.update(now, water, car).due;
    };
    due(1.0, 0.0);
    calls.entered("ABC", 100.0);
    calls.turnedAway("DEF", 101.0);
    CHECK(!calls.mayEnter("DEF", 101.5, false));
    calls.goBack(90.0);
    CHECK(calls.mayEnter("DEF", 90.0, false));
    // Entered before it: that stays
    calls.entered("ABC", 80.0);
    calls.goBack(80.5);
    CHECK(!calls.mayEnter("DEF", 80.5, false));
    // A stop since then is no reason to stay out for long
    lcd::TyreCalls same = calls;
    calls.stopped("ABC", 95.0, 5, CompoundSlot::Soft);
    calls.goBack(90.0);
    int late = 0;
    int asked = 0;
    for (double now = 90.0; now < 160.0; now += 0.5) {
        const bool here = due(now, 3.0);
        const lcd::TyreCalls::Car car{
            .code = "ABC", .tyres = CompoundSlot::Soft, .rank = 3, .lapsDone = 5, .lapsLeft = 20};
        const bool there = same.update(now, 3.0, car).due;
        late += here != there ? 1 : 0;
        asked += there ? 1 : 0;
    }
    CHECK(asked > 0);
    CHECK(late == 0);
}
