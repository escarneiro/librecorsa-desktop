#include "content/car_file.hpp"
#include "content/track_file.hpp"
#include "sim/drive_thread.hpp"
#include "sim/driven_car.hpp"
#include "sim/lap_ring.hpp"
#include "sim/own_race.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <thread>

/// The player's car in a race that is worked out elsewhere: when it goes, what it is judged for, where it
/// starts
namespace {

using lcd::DriveThread;
using lcd::OwnRace;
using lcd::RaceCall;
using lcd::RaceFault;
using lcd::RaceState;

const std::filesystem::path kRepository = LCD_REPOSITORY;
const lcd::CarData& bonneville() {
    static const lcd::CarData car = lcd::carOfModel(kRepository / "test-content/cars/pontiac-bonneville-1958"
                                                                  "/cars/bonneville-58/bonneville-58.glb")
                                        .value();
    return car;
}
const lcd::Track& pad() {
    static const lcd::Track track(
        lcd::loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json"));
    return track;
}

std::shared_ptr<const RaceState> raceAt(std::size_t position, std::optional<double> pace = {}) {
    RaceState out;
    out.phase = RaceState::Phase::Racing;
    out.position = position;
    out.lap = 1;
    if (pace)
        out.formation = lcd::Formation{.pace = *pace, .toLine = 300.0};
    out.order.push_back({.car = 63, .player = true});
    return std::make_shared<const RaceState>(std::move(out));
}

lcd::PlayerInput pedal(double throttle, std::optional<double> steer = {}) {
    lcd::PlayerInput out;
    out.throttle = throttle;
    out.steer = steer;
    return out;
}

bool until(DriveThread& drive, const std::function<bool()>& reached, const lcd::PlayerInput& input = {}) {
    for (int i = 0; i < 10'000; i++) {
        drive.set(input);
        if (reached())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

} // namespace

TEST_CASE("own race: the car waits for the host's lights") {
    OwnRace race({.run = 7, .slot = 2, .cars = 4});
    race.step(1000.0);
    // Nobody knows the host's clock yet
    CHECK(race.waits());
    CHECK_FALSE(race.races());
    race.set({.lights = 10.0, .starts = 15.5, .race = raceAt(3)});
    race.step(12.0);
    CHECK(race.waits());
    CHECK_FALSE(race.holds());
    race.step(15.49);
    CHECK_FALSE(race.started());
    race.step(15.5);
    CHECK(race.started());
    CHECK_FALSE(race.waits());
    CHECK(race.races());
    CHECK(race.reading({}, 0.0, false).run == 7);
    CHECK(race.reading({}, 0.0, false).started);
    // Even if the clock is then measured anew
    race.set({.lights = 20.0, .starts = 25.0});
    race.step(16.0);
    CHECK(race.started());
    CHECK_FALSE(race.holds());
    race.set({.over = true});
    CHECK_FALSE(race.races());
    race.set({.out = true});
    CHECK_FALSE(race.races());
}

TEST_CASE("own race: what the computer's drivers have to know of it") {
    OwnRace race({.cars = 3});
    race.set({.lights = 10.0, .starts = 15.0});
    race.step(14.0);
    CHECK_FALSE(race.forComputers(14.0, false).racing);
    race.step(15.0);
    lcd::RoomComputers::Now now = race.forComputers(17.5, false);
    CHECK(now.racing);
    CHECK(now.now == 2.5);
    CHECK_FALSE(now.rolls);
    CHECK_FALSE(now.lastLap);
    CHECK_FALSE((now.flag || now.away || now.lets || now.over));
    CHECK(race.forComputers(17.5, true).away);
    race.set({.starts = 15.0, .flag = true, .lastLap = 4});
    CHECK(race.forComputers(18.0, false).flag);
    CHECK(race.forComputers(18.0, false).lastLap == 4);
    race.set({.starts = 15.0, .over = true, .lets = true});
    CHECK(race.forComputers(18.0, false).lets);
    CHECK(race.forComputers(18.0, false).over);
    race.set({.starts = 15.0, .out = true});
    CHECK(race.forComputers(18.0, false).over);

    // They roll once it is known how fast
    OwnRace rolling({.cars = 3, .rolling = true});
    rolling.set({.starts = 15.0});
    rolling.step(15.0);
    CHECK_FALSE(rolling.forComputers(15.1, false).racing);
    auto state = std::make_shared<lcd::RaceState>();
    state->phase = lcd::RaceState::Phase::Racing;
    state->formation.emplace().pace = 22.0;
    rolling.set({.starts = 15.0, .race = state});
    CHECK(rolling.forComputers(15.2, false).racing);
    CHECK(rolling.forComputers(15.2, false).rolls == 22.0);
}

TEST_CASE("own race: what a close car in front gives one with flaps") {
    lcd::DrivenCar car(lcd::ownCar("lc26"), pad());
    OwnRace race({.cars = 2});
    const auto judged = [&](bool flaps, bool overtake) {
        auto state = std::make_shared<RaceState>();
        state->earnsFlaps = flaps;
        state->earnsOvertake = overtake;
        race.set({.lights = 1.0, .starts = 5.0, .race = state});
        race.judgeFlaps(car);
    };
    judged(true, true);
    CHECK_FALSE(car.raceAids.racing);
    CHECK_FALSE(car.vehicle().flapRules.earned);
    race.step(5.0);
    for (const bool flaps : {false, true})
        for (const bool overtake : {false, true}) {
            judged(flaps, overtake);
            CHECK(car.raceAids.racing);
            CHECK(car.raceAids.earns() == overtake);
            CHECK(car.vehicle().flapRules.earned({}) == flaps);
            CHECK_FALSE(car.raceAids.shut);
        }
    race.set({.over = true});
    race.judgeFlaps(car);
    CHECK_FALSE(car.raceAids.racing);
    CHECK_FALSE(car.raceAids.earns());
}

TEST_CASE("own race: from whom of the others a place can be taken") {
    RaceState race;
    race.order = {{.car = 4},
                  {.car = 0, .inPits = true},
                  {.car = 63, .player = true},
                  {.car = 2, .out = true},
                  {.car = 7, .disqualified = true},
                  {.car = 1},
                  {.car = 3},
                  {.car = 5},
                  {.car = 6},
                  {.car = 40}};
    std::vector<lcd::OnlineCar> seen(8);
    for (std::size_t i = 0; i < seen.size(); i++) {
        seen[i].seen.id = static_cast<int>(i) + 1;
        seen[i].seen.speedKmh = 72.0;
    }
    seen[1].seen.pit = true;
    seen[3].seen.offTrack = true;
    seen[5].safety.hazard = true;
    seen[6].seen.speedKmh = -28.0;
    const std::vector<lcd::LimitsRival> rivals = lcd::rivalsIn(race, seen);
    std::vector<std::size_t> cars;
    std::vector<std::size_t> positions;
    std::vector<std::size_t> racing;
    for (const lcd::LimitsRival& rival : rivals) {
        cars.push_back(rival.car);
        positions.push_back(rival.position);
        if (rival.races())
            racing.push_back(rival.car);
    }
    CHECK(cars == std::vector<std::size_t>{4, 0, 2, 7, 1, 3, 5, 6, 40});
    CHECK(positions == std::vector<std::size_t>{1, 2, 4, 5, 6, 7, 8, 9, 10});
    // Nobody sees the last one: it counts, as far as is known
    CHECK(racing == std::vector<std::size_t>{4, 40});
    CHECK(rivals.front().speed == 20.0);
    CHECK_FALSE(rivals.back().speed);
    CHECK(lcd::rivalsIn(race, {}).size() == 9);
}

TEST_CASE("own race: a start by hand is held from the first light on") {
    OwnRace race({.byHand = true});
    race.set({.lights = 10.0, .starts = 15.0});
    race.step(9.9);
    CHECK(race.waits());
    race.step(10.0);
    CHECK_FALSE(race.waits());
    CHECK(race.holds());
    race.step(15.0);
    CHECK_FALSE(race.holds());
    CHECK(race.started());

    // Nobody holds a car that rolls
    OwnRace rolling({.rolling = true, .byHand = true});
    rolling.set({.lights = 10.0, .starts = 15.0});
    rolling.step(12.0);
    CHECK_FALSE(rolling.holds());
    CHECK(rolling.waits());
}

TEST_CASE("own race: a jumped start costs, a clean one is timed") {
    lcd::DrivenCar car(bonneville(), pad());
    const auto start = [&](double jumps, bool penalties) {
        OwnRace race({.byHand = true, .penalties = penalties});
        race.place(car, nullptr);
        const double from = car.place().s;
        for (int i = 0; i < 1000; i++) {
            const double now = i * 0.01;
            race.set({.lights = 1.0, .starts = 6.0, .race = raceAt(1)});
            race.step(now);
            if (now > 3.0 && now < 3.02)
                car.toPlace(from + jumps, 0.0);
            // Off the clutch a quarter of a second after the lights
            race.judge(0.01, car, pad().length(), {.throttle = 0.4, .clutch = now > 6.25 ? 0.0 : 1.0});
        }
        return race;
    };
    const auto shown = [](const OwnRace& race) {
        RaceState out;
        race.complete(out);
        return out;
    };
    const OwnRace clean = start(0.0, true);
    CHECK(clean.reading({}, 0.0, false).penalty == 0.0);
    CHECK(shown(clean).byHand);
    CHECK_FALSE(shown(clean).jumped);
    REQUIRE(shown(clean).reaction);
    CHECK(*shown(clean).reaction >= 240.0);
    CHECK(*shown(clean).reaction <= 280.0);

    const OwnRace jumped = start(1.0, true);
    CHECK(jumped.reading({}, 0.0, false).penalty == 5.0);
    REQUIRE(jumped.reading({}, 0.0, false).calls.size() == 1);
    CHECK(jumped.reading({}, 0.0, false).calls[0].why == RaceFault::JumpStart);
    CHECK(jumped.reading({}, 0.0, false).calls[0].seconds == 5.0);
    CHECK(shown(jumped).jumped);
    CHECK(shown(jumped).startPenalty == 5.0);
    CHECK_FALSE(shown(jumped).bigPenalty);
    CHECK_FALSE(shown(jumped).reaction);

    const OwnRace far = start(12.0, true);
    CHECK(far.reading({}, 0.0, false).penalty == 10.0);
    CHECK(far.reading({}, 0.0, false).calls.at(0).why == RaceFault::BigJumpStart);
    CHECK(shown(far).bigPenalty);

    // The room doesn't judge
    const OwnRace free = start(12.0, false);
    CHECK(free.reading({}, 0.0, false).penalty == 0.0);
    CHECK(free.reading({}, 0.0, false).calls.empty());
    CHECK(shown(free).startPenalty == 0.0);
}

TEST_CASE("own race: too fast behind the pole car") {
    lcd::DrivenCar car(bonneville(), pad());
    const auto roll = [&](bool autopilot, bool back) {
        OwnRace::Start start{.rolling = true};
        if (back)
            start.backAt = 100.0;
        OwnRace race(start);
        race.set({.lights = 0.0, .starts = 1.0, .race = raceAt(1, 20.0)});
        car.toPlace(100.0, 45.0);
        car.autopilotDrives = autopilot;
        for (int i = 0; i < 1000; i++) {
            race.step(1.0 + i * 0.01);
            race.judge(0.01, car, pad().length(), {});
        }
        return race;
    };
    const OwnRace fast = roll(false, false);
    CHECK(fast.formationPace() == 20.0);
    CHECK(fast.reading({}, 0.0, false).penalty >= 5.0);
    RaceState shown;
    fast.complete(shown);
    CHECK(shown.startPenalty == fast.reading({}, 0.0, false).penalty);
    CHECK_FALSE(shown.byHand);
    CHECK(roll(true, false).reading({}, 0.0, false).penalty == 0.0);
    CHECK(roll(false, true).reading({}, 0.0, false).penalty == 0.0);
}

TEST_CASE("own race: what its driver does wrong adds up") {
    OwnRace race({.penalties = true, .backAt = 50.0});
    CHECK(race.started());
    race.speeding(60.0);
    race.speeding(60.0);
    race.spoil();
    const lcd::LimitsReading limits{.strikes = 3};
    const OwnRace::Reading reading = race.reading(limits, 3.0, true);
    CHECK(reading.penalty == 13.0);
    CHECK(reading.disqualified);
    CHECK(reading.strikes == 3);
    CHECK(reading.spoilt == 1);
    REQUIRE(reading.calls.size() == 2);
    CHECK(reading.calls[1].why == RaceFault::PitSpeeding);
    CHECK(reading.calls[1].limit == 60.0);
    // Not after the flag
    race.set({.over = true});
    race.speeding(60.0);
    CHECK(race.reading({}, 0.0, false).penalty == 10.0);

    OwnRace free({.penalties = false, .backAt = 50.0});
    free.speeding(60.0);
    CHECK(free.reading(limits, 3.0, true).penalty == 0.0);
    CHECK_FALSE(free.reading(limits, 3.0, true).disqualified);
}

TEST_CASE("own race: where the car starts") {
    lcd::DrivenCar car(bonneville(), pad());
    const auto at = [&](const OwnRace::Start& start) {
        OwnRace(start).place(car, nullptr);
        CHECK(car.vehicle().racing);
        CHECK_FALSE(car.autopilotDrives);
        return car.place().s;
    };
    const double front = at({.slot = 0, .cars = 4});
    const double third = at({.slot = 2, .cars = 4});
    CHECK(lcd::wrap(front - third, pad().length()) > 10.0);
    CHECK(lcd::wrap(front - third, pad().length()) < 40.0);
    CHECK(car.place().forwards == doctest::Approx(0.0));
    CHECK(at({.slot = 2, .cars = 4, .backAt = 321.0}) == doctest::Approx(321.0).epsilon(0.01));
    at({.slot = 2, .cars = 4, .rolling = true});
    CHECK(car.place().forwards > 5.0);
}

TEST_CASE("own race: the drive waits, goes, and comes out of it") {
    DriveThread drive(bonneville(), pad());
    using Clock = DriveThread::Clock;
    REQUIRE(until(drive, [&] { return drive.state().steps > 10; }));
    const std::uint64_t placed = drive.state().placements;
    drive.startOwnRace({.run = 5,
                        .slot = 1,
                        .cars = 2,
                        .limits = {.scoring = lcd::LimitsRules::Scoring::Classic, .allowed = 3}});
    REQUIRE(until(drive, [&] { return drive.state().ownRace.has_value(); }));
    CHECK(drive.state().placements > placed);
    CHECK(drive.state().ownRace->run == 5);
    // Nothing is shown before the first word of the race
    CHECK(drive.state().race == nullptr);
    const double from = drive.state().place.s;
    const Clock::time_point starts = Clock::now() + std::chrono::milliseconds(400);
    const std::shared_ptr<const RaceState> race = raceAt(1);
    lcd::PlayerInput flat;
    flat.throttle = 1.0;
    const auto tell = [&](OwnRace::Now now) {
        now.race = race;
        drive.setOwnRace(std::move(now), starts - std::chrono::milliseconds(300), starts);
    };
    bool stood = true;
    REQUIRE(until(
        drive,
        [&] {
            tell({});
            const lcd::DriveState& now = drive.state();
            if (!now.ownRace->started)
                stood = stood && std::abs(now.place.s - from) < 0.05;
            return now.ownRace->started;
        },
        flat));
    CHECK(stood);
    CHECK(Clock::now() >= starts);
    REQUIRE(until(drive, [&] { return drive.state().place.forwards > 3.0; }, flat));
    REQUIRE(drive.state().race != nullptr);
    CHECK(drive.state().race->order.at(0).car == 63);
    // Three warnings of the room's own rules
    CHECK(drive.state().limits.of == 3);
    // No way back in time from a race with others
    const double before = drive.state().place.s;
    drive.flashback(0.0);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(drive.state().place.s >= before);

    drive.setQualifying(lcd::QualifyingReading{.left = 60.0});
    REQUIRE(until(drive, [&] { return drive.state().qualifying.has_value(); }));
    drive.setQualifying({});
    REQUIRE(until(drive, [&] { return !drive.state().qualifying; }));

    drive.endOwnRace();
    REQUIRE(until(drive, [&] { return !drive.state().ownRace; }));
    CHECK(drive.state().race == nullptr);
    REQUIRE(until(drive, [&] { return drive.state().place.forwards > 4.0; }, flat));
}

TEST_CASE("own race: another car's hit breaks something, but not a touch") {
    const auto hit = [](double speed, lcd::DamageLevel level) {
        DriveThread drive(bonneville(), pad());
        drive.startOwnRace({.damage = level, .backAt = 200.0});
        REQUIRE(until(drive, [&] {
            drive.setOwnRace({.race = raceAt(1)}, {}, {});
            return drive.state().race != nullptr;
        }));
        lcd::OnlineCar other;
        other.seen.id = 1;
        other.solid = true;
        other.body.mass = 1500.0;
        other.body.yawInertia = 2500.0;
        REQUIRE(until(drive, [&] {
            const lcd::CarPose pose = drive.pose();
            const lcd::Vector3 nose = rotated({0.0, 0.0, 1.0}, pose.orientation);
            other.seen.position = {pose.position.x - nose.x * 4.8, pose.position.y,
                                   pose.position.z - nose.z * 4.8};
            other.body.at = {other.seen.position.x, other.seen.position.z};
            other.body.height = pose.position.y;
            other.body.forward = {nose.x, nose.z};
            other.body.velocity = {nose.x * speed, nose.z * speed};
            drive.setOnline({other}, DriveThread::Clock::now());
            return drive.state().touched.times > 0;
        }));
        drive.setOnline({}, DriveThread::Clock::now());
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        const lcd::DriveState& now = drive.state();
        return now.damage && now.damage->overall > 0.0;
    };
    CHECK(hit(20.0, lcd::DamageLevel::Full));
    CHECK_FALSE(hit(1.0, lcd::DamageLevel::Full));
    CHECK_FALSE(hit(20.0, lcd::DamageLevel::Off));
}

TEST_CASE("own race: a jumped start and leaving the road, in the drive itself") {
    DriveThread drive(bonneville(), pad());
    using Clock = DriveThread::Clock;
    drive.startOwnRace(
        {.byHand = true, .limits = {.scoring = lcd::LimitsRules::Scoring::Classic, .allowed = 3}});
    REQUIRE(until(drive, [&] { return drive.state().ownRace.has_value(); }));
    const Clock::time_point starts = Clock::now() + std::chrono::milliseconds(1500);
    const std::shared_ptr<const RaceState> race = raceAt(1);
    const auto tell = [&] {
        drive.setOwnRace({.race = race}, starts - std::chrono::milliseconds(1200), starts);
    };
    // It gets away under the lights
    REQUIRE(until(drive, [&] {
        tell();
        return Clock::now() > starts - std::chrono::milliseconds(600);
    }));
    drive.ask([](lcd::DrivenCar& car) { car.toPlace(car.place().s + 1.0); });
    REQUIRE(until(
        drive,
        [&] {
            tell();
            return drive.state().ownRace->started;
        },
        pedal(1.0)));
    REQUIRE(until(drive, [&] { return drive.state().ownRace->penalty > 0.0; }, pedal(1.0)));
    CHECK(drive.state().ownRace->penalty >= 5.0);
    REQUIRE(until(drive, [&] {
        tell();
        return drive.state().race && drive.state().race->startPenalty > 0.0;
    }));
    CHECK(drive.state().race->jumped);
    CHECK(drive.state().race->byHand);
    CHECK(drive.state().race->startPenalty == drive.state().ownRace->penalty);
    const double before = drive.state().ownRace->penalty;
    // Far on in no time: the course was cut, by the room's own rules
    drive.ask([](lcd::DrivenCar& car) { car.toPlace(300.0, 5.0); });
    REQUIRE(until(drive, [&] { return drive.state().ownRace->penalty > before; }, pedal(0.7)));
    CHECK(drive.state().ownRace->penalty >= before + 10.0);
    CHECK(drive.state().ownRace->spoilt == 1);
    CHECK(drive.state().limits.of == 3);
    // Another start has nothing of it
    drive.startOwnRace({.run = 2, .slot = 1, .cars = 2});
    REQUIRE(until(drive, [&] { return drive.state().ownRace->run == 2; }));
    CHECK(drive.state().race == nullptr);
    CHECK(drive.state().ownRace->penalty == 0.0);
    CHECK(drive.state().ownRace->strikes == 0);
    CHECK_FALSE(drive.state().ownRace->started);
}

TEST_CASE("own race: the replay has everybody's distance") {
    DriveThread drive(bonneville(), pad());
    drive.startOwnRace({.backAt = 200.0});
    auto race = std::make_shared<RaceState>(*raceAt(2));
    race->order.resize(2);
    race->order[0] = {.car = 1, .distance = 777.0};
    race->order[1].car = 63;
    race->order[1].player = true;
    lcd::OnlineCar other;
    // Of seat 1
    other.seen.id = 2;
    REQUIRE(until(drive, [&] {
        drive.setOwnRace({.race = race}, {}, {});
        drive.setOnline({other}, DriveThread::Clock::now());
        bool there = false;
        drive.lookAtReplay([&](const lcd::Replay& replay) {
            for (const lcd::ReplayCar& car : replay.at(replay.end()))
                there = there || (car.id == 2 && car.distance == 777.0);
        });
        return there;
    }));
}

TEST_CASE("own race: back in it from the car's box") {
    using Json = nlohmann::json;
    std::ifstream circuit(kRepository / "test-content/tracks/test_pad/track_data.json");
    std::ifstream pits(kRepository / "native/tests/pit_run_reference.json");
    Json raw = Json::parse(circuit);
    const Json made = Json::parse(pits).at("circuits").at(0);
    raw["pitLane"] = made["pitLane"];
    raw["metadata"]["mesh"] = made["mesh"];
    const lcd::Track track(lcd::parseTrack(raw.dump(), "pad"));
    DriveThread drive(bonneville(), track);
    drive.startOwnRace({.slot = 1, .cars = 2, .backAt = 200.0});
    REQUIRE(until(drive, [&] {
        drive.setOwnRace({.race = raceAt(2)}, {}, {});
        return drive.state().race != nullptr;
    }));
    REQUIRE(drive.state().place.pit);
    CHECK(drive.state().ownRace->started);
    CHECK(drive.state().ownRace->penalty == 0.0);
    // Its stops go down at this player's own line, which isn't where the result has put them
    RaceState result = *raceAt(2);
    result.order.insert(result.order.begin(), 3, {.car = 4});
    const auto given = std::make_shared<const RaceState>(result);
    REQUIRE(until(drive, [&] {
        drive.setOwnRace({.race = given}, {}, {});
        return drive.state().race->order.size() == 4;
    }));
    CHECK(drive.state().race->order[3].player);
    CHECK_FALSE(drive.state().race->order[1].box);
}
