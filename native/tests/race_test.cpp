#include "content/car_file.hpp"
#include "content/track_file.hpp"
#include "sim/computer_drivers.hpp"
#include "sim/cool_down.hpp"
#include "sim/drive_thread.hpp"
#include "sim/race.hpp"
#include "sim/race_order.hpp"
#include "sim/race_timing.hpp"
#include "sim/vehicle_parts.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

/// What a race makes of its cars, and a race on the drive's thread. Whole races beside the web's are in
/// `computer_drivers_test.cpp`; the cases of its own checks (`verify-race-session.ts`,
/// `verify-timed-race.ts`, `verify-cool-down.ts`) are here.
namespace {

const std::filesystem::path kRepository = LCD_REPOSITORY;

const lcd::Track& testPad() {
    static const lcd::Track track(
        lcd::loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json"));
    return track;
}

const lcd::CarData& scirocco() {
    static const lcd::CarData car = lcd::ownCar("vw-scirocco-gtx");
    return car;
}

std::vector<std::size_t> order(std::vector<lcd::Racer> racers, double lap) {
    lcd::putInOrder(racers, lap);
    std::vector<std::size_t> out;
    for (const lcd::Racer& racer : racers)
        out.push_back(racer.car);
    return out;
}

std::vector<lcd::RaceResult> result(std::vector<lcd::Racer> racers, double lap, int laps, bool closed) {
    lcd::putInOrder(racers, lap);
    return lcd::classify(racers, lap, laps, closed);
}

using Places = std::vector<std::size_t>;

/// Only the throttle
lcd::PlayerInput pressed(double throttle) {
    lcd::PlayerInput out;
    out.throttle = throttle;
    return out;
}

/// Goes on with a drive until something holds, or for so long (s)
bool until(lcd::DriveThread& drive, const lcd::PlayerInput& input,
           const std::function<bool(const lcd::DriveState&)>& holds, double seconds = 60.0) {
    const auto start = std::chrono::steady_clock::now();
    while (!holds(drive.state())) {
        if (std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() > seconds)
            return false;
        drive.set(input);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

lcd::RaceState::Phase phase(const lcd::DriveState& car) {
    return car.race->phase;
}

} // namespace

TEST_CASE("a race's order: laps before time, those on the road by their distance, those out last") {
    constexpr double kLap = 4000.0;
    // Five laps: the winner is in after 500 s, a lapped car took its flag 95 s later, a third is on the last
    // lap
    const lcd::Racer winner{
        .car = 0, .distance = 5 * kLap + 50, .finishedAt = 500.0, .finishLaps = 5, .grid = 1};
    const lcd::Racer lapped{
        .car = 1, .distance = 4 * kLap + 10, .finishedAt = 595.0, .finishLaps = 4, .grid = 0};
    const lcd::Racer runs{.car = 2, .distance = 4 * kLap + 3000, .speed = 80.0, .grid = 2};
    const lcd::Racer out{.car = 3, .distance = 5 * kLap - 100, .grid = 3, .out = true};
    const lcd::Racer struck{
        .car = 4, .distance = 5 * kLap + 90, .finishedAt = 480.0, .finishLaps = 5, .disqualified = true};
    CHECK(order({struck, out, lapped, runs, winner}, kLap) == Places{0, 2, 1, 3, 4});

    // Still short of where the lapped one's race ended, it is behind it
    lcd::Racer slow = runs;
    slow.distance = 4 * kLap - 1;
    CHECK(order({slow, lapped, winner}, kLap) == Places{0, 1, 2});
    // Exactly there it isn't past it
    slow.distance = 4 * kLap;
    CHECK(order({slow, lapped, winner}, kLap) == Places{0, 1, 2});

    // Ties go to the better place on the grid
    CHECK(order({{.car = 0, .distance = 1000.0, .grid = 4}, {.car = 1, .distance = 1000.0, .grid = 2}},
                kLap) == Places{1, 0});
    const lcd::Racer heat{.car = 0, .distance = 5 * kLap, .finishedAt = 300.0, .finishLaps = 5, .grid = 5};
    lcd::Racer other = heat;
    other.car = 1;
    other.grid = 1;
    CHECK(order({heat, other}, kLap) == Places{1, 0});
    // With a penalty the first over the line is second; of two with the same time, that one is first
    lcd::Racer punished = heat;
    punished.penalty = 5.0;
    lcd::Racer later = other;
    later.finishedAt = 304.0;
    CHECK(order({punished, later}, kLap) == Places{1, 0});
    later.finishedAt = 305.0;
    CHECK(order({later, punished}, kLap) == Places{0, 1});
}

TEST_CASE("a race's result: gaps on the winner's lap, laps behind it, and who is out") {
    constexpr double kLap = 1000.0;
    const lcd::Racer a{.car = 0, .distance = 3050.0, .finishedAt = 150.0, .finishLaps = 3, .best = 49'000.0};
    const lcd::Racer c{.car = 2, .player = true, .distance = 2100.0, .finishedAt = 170.0, .finishLaps = 2};
    const lcd::Racer b{.car = 1, .distance = 3020.0, .finishedAt = 178.0, .finishLaps = 3, .penalty = 2.0};
    const auto rows = result({a, c, b}, kLap, 3, true);
    REQUIRE(rows.size() == 3);
    CHECK(rows[0].car == 0);
    CHECK(rows[0].time == 150.0);
    CHECK(!rows[0].gap);
    CHECK(rows[0].best == 49'000.0);
    CHECK(rows[1].car == 1);
    CHECK(rows[1].time == 180.0);
    CHECK(rows[1].gap == 30.0);
    CHECK(rows[1].lapsDown == 0);
    CHECK(rows[1].penalty == 2.0);
    CHECK(rows[2].player);
    CHECK(rows[2].lapsDown == 1);
    CHECK(rows[2].laps == 2);
    CHECK(!rows[2].gap);
    CHECK(!rows[2].out);

    SUBCASE("somebody is still on the road") {
        const lcd::Racer d{.car = 3, .distance = 1990.0};
        auto open = result({a, d}, kLap, 3, false);
        CHECK(!open[1].out);
        CHECK(!open[1].time);
        CHECK(open[1].laps == 1);
        CHECK(open[1].lapsDown == 1);
        CHECK(!open[1].why);
        open = result({a, d}, kLap, 3, true);
        CHECK(open[1].out);
        CHECK(open[1].why == lcd::OutReason::TimeLimit);
    }
    SUBCASE("somebody is out") {
        const lcd::Racer d{.car = 3, .distance = 2900.0, .out = true, .why = lcd::OutReason::Damage};
        const auto closed = result({d, c, a}, kLap, 3, true);
        CHECK(closed[2].car == 3);
        CHECK(closed[2].out);
        CHECK(!closed[2].time);
        CHECK(closed[2].why == lcd::OutReason::Damage);
        const lcd::Racer e{.car = 4, .finishedAt = 140.0, .finishLaps = 3, .disqualified = true};
        CHECK(result({e, a}, kLap, 3, true)[1].why == lcd::OutReason::TrackLimits);
    }
    CHECK(result({}, kLap, 3, true).empty());
}

TEST_CASE("a race's result closes when all are in, or a while after the winner") {
    std::vector<lcd::Racer> racers{{.car = 0, .distance = 8000.0, .finishedAt = 100.0, .finishLaps = 2},
                                   {.car = 1, .distance = 7000.0, .speed = 50.0}};
    CHECK(!lcd::resultClosed(racers, 150.0, lcd::kResultCloses));
    CHECK(!lcd::resultClosed(racers, 190.0, lcd::kResultCloses));
    CHECK(lcd::resultClosed(racers, 191.0, lcd::kResultCloses));
    racers[1].out = true;
    CHECK(lcd::resultClosed(racers, 101.0, lcd::kResultCloses));
    racers[0].finishedAt.reset();
    CHECK(!lcd::resultClosed(racers, 1000.0, lcd::kResultCloses));
    CHECK(!lcd::resultClosed({}, 1000.0, lcd::kResultCloses));
}

TEST_CASE("a race over a time: how many laps it will have, its last one, and when its result closes") {
    CHECK(lcd::lapsInTime(30, 100.0) == 19);
    CHECK(lcd::lapsInTime(45, 90.0) == 31);
    CHECK(lcd::lapsInTime(60, 10.0) == lcd::kMostTimedLaps);
    CHECK(lcd::lapsInTime(5, 0.0) == 1);
    CHECK(lcd::lapsInTime(5, NAN) == 1);
    CHECK(lcd::lapsInTime(5, 900.0) == 1);
    CHECK(lcd::lastLapAfter(9) == 10);
    CHECK(lcd::lastLapAfter(0) == 1);
    CHECK(lcd::lastLapAfter(150) == lcd::kMostTimedLaps);
    CHECK(lcd::timedResultCloses(90'000.0) == 135.0);
    CHECK(lcd::timedResultCloses(40'000.0) == 90.0);
    CHECK(lcd::timedResultCloses(std::nullopt) == 90.0);
}

TEST_CASE("a race's gaps are times at the same place") {
    lcd::GapTimer gaps(10.0);
    gaps.pass(10.0, 100.0);
    gaps.pass(12.0, 150.0);
    gaps.pass(12.0, 100.0);
    CHECK(gaps.behindFirst(12.0, 100.0, 50.0) == doctest::Approx(2.0));
    gaps.clear();
    CHECK(gaps.behindFirst(12.0, 100.0, 50.0) == 0.0);
}

TEST_CASE("the drivers' codes in a race: the player's belongs to nobody else") {
    CHECK(lcd::raceCodes(3, "YOU") == std::vector<std::string>{"KIG", "MUS", "NYA"});
    const std::vector<std::string> codes = lcd::raceCodes(11, "MUS");
    CHECK(codes.size() == 11);
    CHECK(codes[0] == "KIG");
    CHECK(std::ranges::count(codes, "MUS") == 0);
}

TEST_CASE("after its race the autopilot takes the player's car round, or it is braked to a stop") {
    constexpr double kFrame = 0.1;
    lcd::DrivenCar car(scirocco(), testPad());
    lcd::CoolDown cool;
    const double pace = car.autopilot().pace;
    cool.update(car, testPad(), false, false, kFrame);
    CHECK(!cool.active());
    CHECK(!car.autopilotDrives);
    car.toPlace(900.0, 30.0);
    cool.update(car, testPad(), true, false, kFrame);
    CHECK(cool.active());
    CHECK(car.autopilotDrives);
    CHECK(car.autopilot().pace == doctest::Approx(0.6 * pace));
    CHECK(cool.input().brake == 0.0);
    // Whatever lets go of the car: the race is still over
    car.autopilotDrives = false;
    cool.update(car, testPad(), true, false, kFrame);
    CHECK(car.autopilotDrives);
    cool.update(car, testPad(), false, false, kFrame);
    CHECK(!cool.active());
    CHECK(!car.autopilotDrives);
    CHECK(car.autopilot().pace == pace);

    SUBCASE("out of the race") {
        cool.update(car, testPad(), true, true, kFrame);
        CHECK(!car.autopilotDrives);
        CHECK(cool.input().brake == 0.2);
        CHECK(cool.input().throttle == 0.0);
    }
    // Steps until it gives up, 1000 for never
    const auto stopsAfter = [&] {
        for (int i = 0; i < 1000; i++) {
            cool.update(car, testPad(), true, false, kFrame);
            if (cool.input().brake > 0.0)
                return i + 1;
        }
        return 1000;
    };
    SUBCASE("it doesn't get going") {
        car.toPlace(900.0, 2.5);
        CHECK(stopsAfter() == doctest::Approx(61).epsilon(0.02));
        CHECK(!car.autopilotDrives);
        cool.update(car, testPad(), false, false, kFrame);
        CHECK(stopsAfter() == doctest::Approx(61).epsilon(0.02));
    }
    SUBCASE("slow, but going") {
        car.toPlace(900.0, 3.5);
        CHECK(stopsAfter() == 1000);
    }
    SUBCASE("far off the road") {
        const double edge = testPad().sampleAt(900.0).width / 2.0;
        car.toPlace(900.0, 20.0, edge + 3.5);
        CHECK(stopsAfter() == doctest::Approx(41).epsilon(0.03));
        car.toPlace(900.0, 20.0, -edge - 2.5);
        cool.update(car, testPad(), false, false, kFrame);
        CHECK(stopsAfter() == 1000);
    }
}

TEST_CASE("qualifying on the drive's thread: alone, then the race on the grid that comes of it") {
    const lcd::Traffic::Wish rivals{.kinds = {scirocco()}, .cars = 3, .skill = 90.0};
    lcd::DriveThread drive(scirocco(), testPad(), 20.0, nullptr, nullptr, rivals);
    lcd::RaceSetup setup;
    setup.opponents = 3;
    setup.place = lcd::RaceSetup::Place::Front;
    setup.byHand = true;
    const auto lined = [](const auto& car) { return car.race && car.race->gridFor; };

    SUBCASE("until the player has enough") {
        drive.startQualifying(100000.0, 5, setup);
        REQUIRE(until(drive, pressed(0.4), [](const auto& car) {
            return car.qualifying && car.qualifying->left < 99995.0;
        }));
        CHECK(!drive.state().race);
        CHECK(drive.others().empty());
        CHECK(!drive.state().qualifying->lastLap);
        CHECK(drive.state().place.forwards > 1.0);
        drive.endQualifying();
    }
    SUBCASE("until its time is up, with the autopilot at the wheel") {
        drive.ask([](lcd::DrivenCar& car) { car.autopilotDrives = true; });
        drive.startQualifying(10.0, 5, setup);
        // No lap of its own counts, so there is no last one to finish
        bool last = false;
        REQUIRE(until(drive, {}, [&](const auto& car) {
            last = last || (car.qualifying && car.qualifying->lastLap);
            return lined(car);
        }));
        CHECK(!last);
    }
    REQUIRE(until(drive, {}, lined));
    const lcd::RaceState race = *drive.state().race;
    CHECK(!drive.state().qualifying);
    CHECK(race.phase == lcd::RaceState::Phase::Lights);
    CHECK(race.lights == 0);
    CHECK(*race.gridFor <= 8.0);
    CHECK(!drive.state().autopilot);
    // The web's lap of this car here (tools/qualifying-reference.ts)
    REQUIRE(race.qualified);
    CHECK(race.qualified->usual == 63918.0);
    CHECK(!race.qualified->best);
    REQUIRE(race.qualifiers.size() == 4);
    CHECK(race.qualifiers.back().player);
    CHECK(race.order.back().player);
    CHECK(drive.others().size() == 3);
    // Nobody drives while it is read; then the lights, and the player's clutch
    const double stood = drive.state().place.s;
    REQUIRE(until(drive, pressed(1.0), [](const auto& car) { return car.race->lights == 1; }));
    CHECK(drive.state().place.s == doctest::Approx(stood).epsilon(1e-6));
    // Again from the same laps
    drive.startRace(5, setup, race.qualified);
    REQUIRE(until(drive, {}, lined));
    for (std::size_t i = 0; i < race.qualifiers.size(); i++) {
        CHECK(drive.state().race->qualifiers[i].car == race.qualifiers[i].car);
        CHECK(drive.state().race->qualifiers[i].lap == race.qualifiers[i].lap);
    }
    // Shown before it by other means, it doesn't wait to be read
    setup.gridShown = true;
    const std::uint64_t before = drive.state().steps;
    drive.startRace(5, setup, race.qualified);
    REQUIRE(until(drive, {}, [](const auto& car) { return car.race && car.race->lights == 1; }));
    CHECK(static_cast<double>(drive.state().steps - before) * lcd::kVehicleStep < 4.0);
    CHECK(drive.state().race->qualifiers.size() == 4);
}

TEST_CASE("a car's usual lap measured beside a drive") {
    lcd::DriveThread drive(scirocco(), testPad(), 20.0);
    CHECK(!drive.state().usualLap);
    drive.measureUsualLap();
    REQUIRE(until(drive, pressed(0.4), [](const auto& car) { return car.usualLap.has_value(); }));
    // As qualifying has it
    CHECK(*drive.state().usualLap == 63918.0);
    CHECK(drive.state().place.forwards > 1.0);
    // While the drive waits, too: a show may be before it
    lcd::DriveThread waits(scirocco(), testPad());
    waits.setPaused(true);
    waits.measureUsualLap();
    REQUIRE(until(waits, {}, [](const auto& car) { return car.usualLap.has_value(); }));
    CHECK(*waits.state().usualLap == 63918.0);
    CHECK(waits.state().steps == 0);
}

TEST_CASE("others than the regular drivers, as a career has them") {
    lcd::Traffic::Wish wish{.kinds = {scirocco()}, .cars = 2, .skill = 90.0};
    wish.drivers = {{.code = "ONE", .colour = 1, .pace = 0.95}, {.code = "TWO", .colour = 2, .pace = 1.0}};
    lcd::DriveThread drive(scirocco(), testPad(), 20.0, nullptr, nullptr, wish);
    lcd::RaceSetup setup;
    setup.opponents = 2;
    setup.order = lcd::RaceSetup::Order::Pace;
    setup.skill = 90.0;
    drive.startRace(5, setup);
    REQUIRE(until(drive, {}, [](const auto& car) { return car.race && car.race->order.size() == 3; }));
    // The second is the quicker one, which none of the regulars in its place is
    CHECK(drive.state().race->order[0].car == 1);
    CHECK(drive.state().race->order[1].car == 0);
    CHECK(drive.state().race->order[2].player);
}

TEST_CASE("qualifying in the rain: the others' usual lap is a wet one") {
    const lcd::Traffic::Wish rivals{.kinds = {scirocco()}, .cars = 1, .skill = 90.0};
    lcd::DriveThread drive(scirocco(), testPad(), 20.0, nullptr, nullptr, rivals);
    lcd::RaceSetup setup;
    setup.opponents = 1;
    double pace = 1.0;
    std::atomic<bool> asked = false;
    drive.ask([&](lcd::DrivenCar& car) {
        lcd::Weather::Start rain;
        rain.kind = lcd::WeatherKind::HeavyRain;
        car.setWeather(lcd::Weather(testPad().length(), rain));
        pace = lcd::paceIn(*car.weather(), car, testPad());
        asked = true;
    });
    drive.startQualifying(5.0, 5, setup);
    REQUIRE(until(drive, {}, [](const auto& car) { return car.race && car.race->gridFor; }));
    REQUIRE(asked);
    CHECK(pace < 0.95);
    // About: the water has changed a little in those seconds
    REQUIRE(drive.state().race->qualified->usual);
    CHECK(*drive.state().race->qualified->usual ==
          doctest::Approx(63918.0 / std::max(0.5, pace)).epsilon(0.02));
}

TEST_CASE("a race on the drive's thread asks the player for its stops") {
    lcd::TrackData data = testPad().data();
    lcd::PitLaneData& pits = data.pitLane.emplace();
    // Beside the main straight, six metres off the road
    for (double s = 100.0; s <= 500.0; s += 10.0) {
        const lcd::TrackSample at = testPad().sampleAt(s);
        const double aside = at.width / 2.0 + 6.0;
        pits.centreline.push_back(
            {at.position.x + at.binormal.x * aside, at.position.y, at.position.z + at.binormal.z * aside});
    }
    const lcd::Track track(data);
    const lcd::Traffic::Wish rivals{.kinds = {scirocco()}, .cars = 3, .skill = 90.0};
    lcd::DriveThread drive(scirocco(), track, 20.0, nullptr, nullptr, rivals);
    lcd::RaceSetup setup;
    setup.laps = 4;
    setup.opponents = 3;
    setup.stops = 1;
    setup.twoCompounds = true;
    drive.startRace(5, setup);
    REQUIRE(until(drive, {}, [](const auto& car) { return car.race && car.pit && car.pit->required == 1; }));
    const lcd::DriveState now = drive.state();
    CHECK(now.pit->twoCompounds == false);
    const lcd::DrivenCar car(scirocco(), track);
    CHECK(now.pit->box == car.pitLane()->boxes[lcd::boxOf(*car.pitLane(), 0, 4)].index);
    drive.ask([](lcd::DrivenCar& mine) { mine.fitCompound(lcd::CompoundSlot::Hard); });
    CHECK(until(drive, {}, [](const auto& state) { return state.pit->twoCompounds == true; }));
}

TEST_CASE("a race on the drive's thread: lights, the player's lap, its result, and the same race again") {
    const lcd::Traffic::Wish rivals{.kinds = {scirocco()}, .cars = 3, .skill = 90.0};
    lcd::DriveThread drive(scirocco(), testPad(), 20.0, nullptr, nullptr, rivals);
    lcd::RaceSetup setup;
    setup.laps = 1;
    setup.opponents = 3;
    setup.damage = lcd::DamageLevel::Off;
    drive.startRace(5, setup);
    lcd::PlayerInput floored;
    floored.throttle = 1.0;
    REQUIRE(until(drive, floored, [](const auto& car) { return car.race && car.race->lights == 5; }));
    const lcd::DriveState grid = drive.state();
    CHECK(phase(grid) == lcd::RaceState::Phase::Lights);
    // Held on the grid, last of four
    CHECK(grid.steps > 1000);
    CHECK(grid.place.forwards == 0.0);
    CHECK(grid.race->position == 4);
    CHECK(grid.race->order.size() == 4);
    CHECK(grid.race->lap == 1);
    CHECK(grid.race->laps == 1);

    drive.ask([](lcd::DrivenCar& car) { car.autopilotDrives = true; });
    REQUIRE(until(drive, {}, [](const auto& car) { return phase(car) == lcd::RaceState::Phase::Racing; }));
    REQUIRE(until(drive, {}, [](const auto& car) { return car.place.forwards > 20.0; }));
    CHECK(drive.state().race->now > 0.0);
    CHECK(!drive.state().coolsDown);
    CHECK(drive.state().race->results.empty());
    REQUIRE(until(drive, {}, [](const auto& car) { return phase(car) == lcd::RaceState::Phase::Finished; }));
    CHECK(drive.state().race->results.size() == 4);
    // The player's hands off the car, however it was driven
    REQUIRE(until(drive, floored, [](const auto& car) { return car.coolsDown; }));
    REQUIRE(until(drive, floored, [](const auto& car) { return car.race->closed; }));
    const lcd::RaceState over = *drive.state().race;
    for (const lcd::RaceResult& row : over.results) {
        CHECK(row.laps == 1);
        CHECK(row.time.has_value());
        CHECK(!row.out);
    }
    CHECK(std::ranges::is_sorted(over.results, {}, [](const lcd::RaceResult& row) { return *row.time; }));

    // The same race: everybody's place again
    drive.ask([](lcd::DrivenCar& car) { car.autopilotDrives = false; });
    drive.startRace(5, setup);
    REQUIRE(until(drive, {}, [](const auto& car) {
        return car.race && phase(car) == lcd::RaceState::Phase::Lights && car.race->lights == 5;
    }));
    for (std::size_t i = 0; i < 4; i++)
        CHECK(drive.state().race->order[i].car == grid.race->order[i].car);
    CHECK(!drive.state().coolsDown);
    CHECK(lcd::length(drive.state().pose.position - grid.pose.position) < 1e-3);

    // A car that breaks is out, and stops
    drive.askCrew([](lcd::PitCrew& crew) {
        crew.damage().level = lcd::DamageLevel::Full;
        lcd::CarDamage::Hit hit;
        hit.speed = 60.0;
        hit.forward = 2.0;
        crew.damage().hit(hit);
    });
    REQUIRE(
        until(drive, floored, [](const auto& car) { return phase(car) == lcd::RaceState::Phase::Finished; }));
    CHECK(!drive.state().wrecked);
    const auto& rows = drive.state().race->results;
    const auto mine = std::ranges::find_if(rows, [](const lcd::RaceResult& row) { return row.player; });
    REQUIRE(mine != rows.end());
    CHECK(mine->out);
    CHECK(mine->why.has_value());

    // Practice has no race
    drive.startOthers(5, lcd::DamageLevel::Off);
    CHECK(until(drive, {}, [](const auto& car) { return car.race == nullptr; }));
}

TEST_CASE("a race on the drive's thread: a start by the clutch") {
    lcd::DriveThread drive(scirocco(), testPad(), 20.0, nullptr, nullptr,
                           lcd::Traffic::Wish{.kinds = {scirocco()}, .cars = 2, .skill = 90.0});
    lcd::RaceSetup setup;
    setup.laps = 1;
    setup.opponents = 2;
    setup.damage = lcd::DamageLevel::Off;
    setup.byHand = true;
    drive.ask([](lcd::DrivenCar& car) {
        car.automaticGearbox = car.automaticClutch = false;
        car.restsInNeutral = true;
    });
    drive.startRace(5, setup);
    lcd::PlayerInput held;
    held.throttle = 0.6;
    held.clutch = 1.0;
    held.hasClutch = true;
    held.shiftUp = true;
    REQUIRE(until(drive, held, [](const auto& car) { return car.race && car.race->lights == 4; }));
    const lcd::DriveState grid = drive.state();
    CHECK(grid.race->byHand);
    CHECK(!grid.race->formation);
    // First gear is in, no other goes in, and the engine turns freely
    CHECK(grid.gear == 1);
    CHECK(grid.engineRpm > 2500.0);
    CHECK(std::abs(grid.place.forwards) < 0.1);
    held.shiftUp = false;

    lcd::PlayerInput released = held;
    released.clutch = 0.0;
    SUBCASE("as the lights go out") {
        REQUIRE(
            until(drive, held, [](const auto& car) { return phase(car) == lcd::RaceState::Phase::Racing; }));
        CHECK(!until(drive, held, [](const auto& car) { return std::abs(car.place.forwards) > 0.2; }, 0.1));
        REQUIRE(until(drive, released, [](const auto& car) { return car.place.forwards > 5.0; }));
        REQUIRE(until(drive, released, [](const auto& car) { return car.race->reaction.has_value(); }));
        CHECK(*drive.state().race->reaction >= 0.0);
        CHECK(drive.state().race->startPenalty == 0.0);
        CHECK(!drive.state().race->jumped);
    }
    SUBCASE("too soon") {
        REQUIRE(until(drive, released, [](const auto& car) { return car.race->jumped; }));
        CHECK(phase(drive.state()) == lcd::RaceState::Phase::Lights);
        REQUIRE(until(drive, released,
                      [](const auto& car) { return phase(car) == lcd::RaceState::Phase::Racing; }));
        REQUIRE(until(drive, released, [](const auto& car) { return car.race->startPenalty > 0.0; }));
        CHECK(!drive.state().race->reaction);
    }
}

TEST_CASE("a race on the drive's thread: a rolling start") {
    lcd::DriveThread drive(scirocco(), testPad(), 20.0, nullptr, nullptr,
                           lcd::Traffic::Wish{.kinds = {scirocco()}, .cars = 2, .skill = 90.0});
    lcd::RaceSetup setup;
    setup.laps = 1;
    setup.opponents = 2;
    setup.damage = lcd::DamageLevel::Off;
    setup.start = lcd::RaceSetup::Start::Rolling;
    setup.place = lcd::RaceSetup::Place::Front;
    lcd::PlayerInput floored;
    floored.throttle = 1.0;
    const auto rolls = [](const lcd::DriveState& car) { return car.race && car.race->formation; };
    const auto green = [](const lcd::DriveState& car) { return car.race && !car.race->formation; };

    SUBCASE("the limiter is on by itself, and off at the green flag") {
        drive.startRace(5, setup);
        REQUIRE(until(drive, floored, rolls));
        const double pace = drive.state().race->formation->pace;
        CHECK(phase(drive.state()) == lcd::RaceState::Phase::Racing);
        CHECK(drive.state().race->limited);
        double fastest = 0.0;
        REQUIRE(until(drive, floored, [&](const auto& car) {
            if (rolls(car))
                fastest = std::max(fastest, car.place.forwards);
            return green(car);
        }));
        CHECK(fastest < pace + 0.5);
        CHECK(fastest > pace - 1.5);
        REQUIRE(until(drive, floored, [&](const auto& car) { return car.place.forwards > pace + 5.0; }));
        CHECK(!drive.state().race->limited);
        CHECK(drive.state().race->startPenalty == 0.0);
    }
    SUBCASE("its driver holds the speed, or doesn't") {
        setup.byHand = true;
        drive.startRace(5, setup);
        REQUIRE(until(drive, floored, rolls));
        CHECK(!drive.state().race->limited);
        CHECK(!drive.state().race->byHand);
        REQUIRE(until(drive, floored, green));
        REQUIRE(until(drive, floored, [](const auto& car) { return car.race->startPenalty > 0.0; }));
        CHECK(drive.state().race->bigPenalty);
    }
    SUBCASE("its driver has the pit limiter do it") {
        setup.byHand = true;
        drive.startRace(5, setup);
        drive.askCrew([](lcd::PitCrew& crew) { crew.stops().toggleLimiter(); });
        REQUIRE(until(drive, floored, [&](const auto& car) { return rolls(car) && car.race->limited; }));
        REQUIRE(until(drive, floored, green));
        CHECK(drive.state().race->startPenalty == 0.0);
        REQUIRE(until(drive, floored, [](const auto& car) { return car.race && !car.race->limited; }));
    }
}
