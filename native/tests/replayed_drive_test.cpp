// What the drive's thread records of its cars, and a recorded car as one that is drawn
#include "content/car_file.hpp"
#include "content/replayed_car.hpp"
#include "content/track_file.hpp"
#include "sim/drive_thread.hpp"
#include "sim/race.hpp"
#include "sim/vehicle_parts.hpp"
#include "sim/walls.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <thread>
#include <utility>
#include <vector>

using namespace lcd;

namespace {

const std::filesystem::path kRepository = LCD_REPOSITORY;

const Track& testPad() {
    static const Track track(loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json"));
    return track;
}

const CarData& scirocco() {
    static const CarData car = ownCar("vw-scirocco-gtx");
    return car;
}

bool until(DriveThread& drive, const std::function<bool()>& holds, const PlayerInput& input = {}) {
    for (int i = 0; i < 40'000; i++) {
        drive.set(input);
        if (holds())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

/// Once it has stopped
Replay recorded(DriveThread& drive) {
    drive.setPaused(true);
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    Replay out;
    drive.lookAtReplay([&out](const Replay& replay) { out = replay; });
    return out;
}

/// Paused there, or it would have driven on before anybody looks
bool wentBack(DriveThread& drive, double time) {
    drive.setPaused(true);
    drive.flashback(time);
    for (int i = 0; i < 100; i++)
        // (a moment at that very time stays, whatever its last digit)
        if (recorded(drive).end() <= time + 1e-6)
            return true;
    return false;
}

double nearest(double value) {
    return static_cast<double>(static_cast<float>(value));
}

} // namespace

TEST_CASE("replay: the drive records what the car did, twenty times a second") {
    DriveThread drive(scirocco(), testPad(), 20.0);
    drive.ask([](DrivenCar& car) { car.autopilotDrives = true; });
    REQUIRE(until(drive, [&] { return drive.state().steps >= 10'000; }));
    const Replay replay = recorded(drive);
    REQUIRE(replay.size() == (drive.state().steps + 24) / 25);
    CHECK(replay.start() == 0.0);
    CHECK(replay.cars() == std::vector{ReplayCar::kPlayer});
    DrivenCar expected(scirocco(), testPad());
    expected.autopilotDrives = true;
    std::size_t wrong = 0;
    for (std::size_t i = 0; i < replay.size(); i++) {
        for (int step = 0; step < (i == 0 ? 1 : 25); step++)
            expected.drive(kVehicleStep, {});
        const double time = replay.timeAt(i);
        CHECK(time == doctest::Approx(static_cast<double>(i) * 0.05));
        const std::vector<ReplayCar> cars = replay.at(time);
        REQUIRE(cars.size() == 1);
        const DriveState now = stateOf(expected);
        ReplayCar me;
        me.position = {nearest(now.place.position.x), nearest(now.place.position.y),
                       nearest(now.place.position.z)};
        const Quaternion& turn = now.pose.orientation;
        me.orientation = {nearest(turn.x), nearest(turn.y), nearest(turn.z), nearest(turn.w)};
        me.speedKmh = nearest(std::max(0.0, now.place.forwards * 3.6));
        me.steering = nearest(now.pose.steering);
        me.throttle = nearest(now.throttle);
        me.brake = nearest(now.brake);
        me.gear = now.gear;
        me.rpm = nearest(now.engineRpm);
        me.s = nearest(now.place.s);
        me.outLap = now.times.outLap;
        me.lap = me.outLap ? 0 : now.times.lap;
        me.offTrack = now.place.offTrack;
        wrong += cars[0] == me ? 0 : 1;
    }
    CHECK(wrong == 0);
    CHECK(replay.at(replay.end())[0].speedKmh > 50.0);

    // Repaired and put back: another run
    drive.askCrew([](PitCrew& crew) {
        crew.newRun();
        crew.car().toGrid();
    });
    // As soon as the drive thread gets to it, which on a busy computer takes a while
    CHECK(until(drive, [&] { return recorded(drive).size() == 0; }));
    drive.setPaused(false);
    REQUIRE(until(drive, [&] { return drive.state().steps >= 13'000; }));
    const Replay again = recorded(drive);
    CHECK(again.start() == 0.0);
    CHECK(again.length() < 20.0);
}

TEST_CASE("replay: a race is recorded from its grid to the player's flag, with what happened in it") {
    const Traffic::Wish rivals{.kinds = {scirocco()}, .cars = 3, .skill = 90.0};
    DriveThread drive(scirocco(), testPad(), 20.0, nullptr, nullptr, rivals);
    // Cars that roll about before it belong to another run
    drive.startOthers(3, DamageLevel::Off);
    REQUIRE(until(drive, [&] { return drive.state().steps > 2000; }));
    CHECK(recorded(drive).cars() == std::vector{0, 1, 2, 3});
    drive.setPaused(false);
    RaceSetup setup;
    setup.laps = 1;
    setup.opponents = 3;
    setup.damage = DamageLevel::Off;
    drive.startRace(5, setup);
    PlayerInput floored;
    floored.throttle = 1.0;
    // Straight into those ahead, then the autopilot
    REQUIRE(until(drive, [&] { return drive.state().race && drive.state().race->now > 6.0; }, floored));
    drive.ask([](DrivenCar& car) { car.autopilotDrives = true; });
    REQUIRE(until(drive, [&] { return drive.state().race->phase == RaceState::Phase::Finished; }));
    const double raced = drive.state().race->now;
    const std::uint64_t steps = drive.state().steps;
    REQUIRE(until(drive, [&] { return drive.state().steps > steps + 2000; }));
    CHECK(drive.state().coolsDown);
    const Replay replay = recorded(drive);
    CHECK(replay.start() == 0.0);
    CHECK(replay.cars() == std::vector{0, 1, 2, 3});
    // The lights come before it, and the lap after it isn't in it
    CHECK(replay.length() > raced);
    CHECK(replay.length() < raced + 15.0);

    const std::vector<ReplayCar> grid = replay.at(1.0);
    REQUIRE(grid.size() == 4);
    for (const ReplayCar& car : grid) {
        CHECK(car.speedKmh < 1.0);
        CHECK(car.distance);
    }
    const auto me = [](const std::vector<ReplayCar>& cars) {
        return *std::ranges::find(cars, ReplayCar::kPlayer, &ReplayCar::id);
    };
    const std::vector<ReplayCar> flag = replay.at(replay.end());
    CHECK(*me(flag).distance > testPad().length() - 60.0);
    CHECK(*me(flag).distance - *me(grid).distance > testPad().length() - 60.0);
    // The others' laps are nobody's, but for their distance
    CHECK(!flag[0].lap != !flag[1].lap);

    int bests = 0;
    for (const ReplayMoment& moment : replay.moments()) {
        if (moment.kind != ReplayMoment::Kind::Best)
            continue;
        bests++;
        CHECK(moment.value > 20'000.0);
    }
    CHECK(bests > 0);
}

TEST_CASE("flashback: the drive goes on from a moment of its replay, as broken as it was then") {
    DriveThread drive(scirocco(), testPad(), 20.0);
    drive.ask([](DrivenCar& car) { car.autopilotDrives = true; });
    const auto drivenFor = [&](std::uint64_t steps) {
        return until(drive, [&] { return drive.state().steps >= steps; });
    };
    REQUIRE(drivenFor(3000));
    drive.askCrew([](PitCrew& crew) {
        crew.damage().level = DamageLevel::Full;
        crew.damage().hit({.left = 0.0, .forward = 2.7, .speed = 14.0, .wall = true});
    });
    REQUIRE(drivenFor(6000));
    REQUIRE(drive.state().damage);
    const DamageReading broken = *drive.state().damage;
    const Replay before = recorded(drive);
    REQUIRE(before.end() > 11.0);
    CHECK(drive.state().times.counts);
    const auto goesBack = [&](double time) {
        REQUIRE(wentBack(drive, time));
        CHECK(recorded(drive).end() > time - 0.06);
        const DriveState now = drive.state();
        const ReplayCar then = before.at(time)[0];
        CHECK(length(now.place.position - then.position) < 0.5);
        CHECK(now.place.forwards * 3.6 == doctest::Approx(then.speedKmh).epsilon(0.02));
        CHECK(!now.times.counts);
        CHECK(!now.autopilot);
        return now;
    };
    // After the hit, then before it
    const auto late = goesBack(9.0);
    REQUIRE(late.damage);
    CHECK(*late.damage == broken);
    CHECK(!goesBack(3.0).damage);
    // It is recorded on from there
    const std::uint64_t steps = drive.state().steps;
    drive.setPaused(false);
    REQUIRE(drivenFor(steps + 1000));
    const Replay after = recorded(drive);
    CHECK(after.end() ==
          doctest::Approx(3.0 + static_cast<double>(drive.state().steps - steps) * 0.002).epsilon(0.03));
    for (std::size_t i = 1; i < after.size(); i++)
        CHECK(after.timeAt(i) - after.timeAt(i - 1) == doctest::Approx(0.05).epsilon(0.05));
}

TEST_CASE("flashback: back over the line it is the lap before, and neither that one nor the next counts") {
    DriveThread drive(scirocco(), testPad(), 40.0);
    drive.ask([](DrivenCar& car) { car.toFlyingStart(); });
    REQUIRE(until(drive, [&] { return drive.state().times.outLap; }));
    const auto autopilotFor = [&](const std::function<bool()>& reached) {
        // A flashback gives the car to the player
        return until(drive, [&] {
            drive.ask([](DrivenCar& car) { car.autopilotDrives = true; });
            return reached();
        });
    };
    REQUIRE(autopilotFor([&] { return !drive.state().times.outLap; }));
    const int first = drive.state().times.lap;
    // (the replay finds a lap half a second into it)
    REQUIRE(autopilotFor(
        [&] { return drive.state().times.lap == first + 1 && drive.state().times.now > 1000.0; }));
    const std::vector<Replay::Lap> laps = recorded(drive).laps();
    REQUIRE(laps.size() == 2);
    const auto goBack = [&](double time) {
        REQUIRE(wentBack(drive, time));
        return drive.state().times;
    };
    const LapTimes before = goBack(laps[1].time - 3.0);
    CHECK(before.lap == first);
    CHECK(!before.outLap);
    CHECK(!before.counts);
    // Rolling once more over the line, and that lap is lost too: the autopilot isn't judged
    drive.setPaused(false);
    REQUIRE(until(drive, [&] { return drive.state().times.lap == first + 1; }));
    REQUIRE(until(drive, [&] { return drive.state().times.now > 100.0; }));
    CHECK(!drive.state().times.counts);
    // Before the first lap it is the way to the line again
    const LapTimes out = goBack(laps[0].time - 2.0);
    CHECK(out.outLap);
    CHECK(out.lap == first);
}

TEST_CASE("flashback: the other cars in practice go back too") {
    const Traffic::Wish rivals{.kinds = {scirocco()}, .cars = 3, .skill = 70.0};
    DriveThread drive(scirocco(), testPad(), 20.0, nullptr, nullptr, rivals);
    drive.startOthers(3, DamageLevel::Off);
    REQUIRE(until(drive, [&] { return drive.state().steps >= 5000; }));
    const Replay before = recorded(drive);
    REQUIRE(wentBack(drive, 4.0));
    const std::vector<ReplayCar> then = before.at(4.0);
    const auto others = drive.others();
    REQUIRE(others.size() == 3);
    for (std::size_t i = 0; i < others.size(); i++) {
        REQUIRE(others[i]);
        const auto was = std::ranges::find(then, static_cast<int>(i) + 1, &ReplayCar::id);
        const auto later = before.at(before.end());
        const auto went = std::ranges::find(later, static_cast<int>(i) + 1, &ReplayCar::id);
        CHECK(length(others[i]->state->place.position - was->position) < 1.0);
        CHECK(length(went->position - was->position) > 20.0);
    }
}

TEST_CASE("flashback: the pit crew forgets a tow, and a wreck is whole again") {
    DrivenCar car(scirocco(), testPad());
    PitCrew crew(car, [] { return 0.5; });
    crew.damage().level = DamageLevel::Full;
    const auto drive = [&](double seconds, const PlayerInput& input = {}) {
        for (int i = 0; i < static_cast<int>(seconds / kVehicleStep); i++)
            crew.drive(kVehicleStep, input);
    };
    drive(0.5);
    crew.damage().hit({.left = 0.0, .forward = 2.7, .speed = 60.0});
    drive(8.0);
    REQUIRE(crew.damaged());
    REQUIRE(crew.wrecked());
    CHECK(car.vehicle().damage.drag > 1.0);
    crew.goBack({});
    CHECK(!crew.damaged());
    CHECK(!crew.wrecked());
    CHECK(car.vehicle().damage.drag == 1.0);
    CHECK(car.vehicle().damage.grip == std::array{1.0, 1.0, 1.0, 1.0});

    // On its way to be towed: beside the road, and it stands
    car.toPlace(car.place().s, 0.0, testPad().sampleAt(car.place().s).width / 2.0 + 8.0, true);
    drive(20.0);
    REQUIRE(crew.recovery());
    crew.askTow();
    drive(0.1);
    REQUIRE(crew.stops().holdsCar());
    crew.goBack({});
    CHECK(!crew.stops().holdsCar());
    CHECK(!crew.recovery());
    CHECK(crew.towHold() == 0.0);
    drive(0.5);
    CHECK(!crew.stops().holdsCar());
    CHECK(!crew.recovery());
}

TEST_CASE("flashback: a race goes back whole once it is on, and not before") {
    const Traffic::Wish rivals{.kinds = {scirocco()}, .cars = 3, .skill = 90.0};
    DriveThread drive(scirocco(), testPad(), 20.0, nullptr, nullptr, rivals);
    RaceSetup setup;
    setup.laps = 2;
    setup.opponents = 3;
    setup.damage = DamageLevel::Full;
    drive.startRace(5, setup);
    drive.ask([](DrivenCar& car) { car.autopilotDrives = true; });
    REQUIRE(until(drive, [&] { return drive.state().race && drive.state().race->lights > 1; }));
    const double waited = recorded(drive).end();
    drive.flashback(0.1);
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    CHECK(recorded(drive).end() >= waited);
    drive.setPaused(false);
    REQUIRE(until(drive, [&] { return drive.state().race->now > 9.0; }));
    CHECK(!drive.state().damage);
    drive.askCrew([](PitCrew& crew) { crew.damage().hit({.left = 0.0, .forward = 2.7, .speed = 14.0}); });
    REQUIRE(until(drive, [&] { return drive.state().race->now > 12.0; }));
    CHECK(drive.state().damage);
    // Held, or the race runs on between the two readings
    drive.setPaused(true);
    const Replay before = recorded(drive);
    const double raced = drive.state().race->now;
    const double time = before.end() - 6.0;
    REQUIRE(wentBack(drive, time));
    CHECK(drive.state().race->now == doctest::Approx(raced - 6.0).epsilon(0.02));
    CHECK(!drive.state().damage);
    const std::vector<ReplayCar> then = before.at(time);
    const auto others = drive.others();
    REQUIRE(others.size() == 3);
    REQUIRE(then.size() == 4);
    for (std::size_t i = 0; i < others.size(); i++) {
        CAPTURE(i);
        REQUIRE(others[i]);
        const auto was = std::ranges::find(then, static_cast<int>(i) + 1, &ReplayCar::id);
        CHECK(length(others[i]->state->place.position - was->position) < 1.0);
    }
}

TEST_CASE("flashback: a qualifying is not gone back in") {
    const Traffic::Wish rivals{.kinds = {scirocco()}, .cars = 3, .skill = 90.0};
    DriveThread drive(scirocco(), testPad(), 20.0, nullptr, nullptr, rivals);
    RaceSetup setup;
    setup.opponents = 3;
    drive.startQualifying(600.0, 5, setup);
    REQUIRE(until(drive, [&] { return drive.state().qualifying && drive.state().qualifying->left < 595.0; }));
    const double driven = recorded(drive).end();
    drive.flashback(1.0);
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    CHECK(driven > 3.0);
    CHECK(recorded(drive).end() >= driven);
}

TEST_CASE("replay: the player's touch of another car is a moment of it") {
    const Traffic::Wish rivals{.kinds = {scirocco()}, .cars = 2, .skill = 20.0, .apart = 10.0};
    DriveThread drive(scirocco(), testPad(), 20.0, nullptr, nullptr, rivals);
    drive.ask([](DrivenCar& car) { car.toFlyingStart(); });
    drive.startOthers(3, DamageLevel::Off);
    PlayerInput floored;
    floored.throttle = 1.0;
    const auto touched = [&] {
        bool out = false;
        drive.lookAtReplay([&](const Replay& replay) {
            out = std::ranges::any_of(replay.moments(), [](const ReplayMoment& moment) {
                return moment.kind == ReplayMoment::Kind::Contact && moment.value > 1.5 &&
                       moment.car != ReplayCar::kPlayer && moment.other == ReplayCar::kPlayer;
            });
        });
        return out;
    };
    CHECK(until(drive, [&] { return touched() || drive.state().steps > 20'000; }, floored));
    CHECK(touched());
}

TEST_CASE("replay: a hit against a wall is a moment of it, a brush isn't") {
    // Across the road, ahead of the car
    const double s = DrivenCar(scirocco(), testPad()).place().s;
    const auto wallAt = [&](double ahead) {
        const TrackSample at = testPad().sampleAt(std::fmod(s + ahead, testPad().length()));
        const Vector3 left = at.position - at.binormal * 8.0 - Vector3{0.0, 1.0, 0.0};
        const Vector3 right = at.position + at.binormal * 8.0 - Vector3{0.0, 1.0, 0.0};
        const Vector3 up{0.0, 3.0, 0.0};
        const std::vector<Vector3> corners{left, right, right + up, left, right + up, left + up};
        return Walls(corners);
    };
    // As far as it takes to be fast, and too near to be
    for (const auto& [ahead, hits] : {std::pair{60.0, true}, std::pair{2.4, false}}) {
        CAPTURE(ahead);
        const Walls walls = wallAt(ahead);
        // Before the drive, which writes them to its end
        std::atomic<std::uint64_t> met = 0;
        // (walls count only on a ground of their own)
        TrackGround ground(testPad());
        DriveThread drive(scirocco(), testPad(), 20.0, &ground, &walls);
        PlayerInput floored;
        floored.throttle = 1.0;
        REQUIRE(until(
            drive,
            [&] {
                drive.ask([&met](DrivenCar& car) { met = car.wallImpacts(); });
                return met > 0 && drive.state().steps > 4000;
            },
            floored));
        const Replay replay = recorded(drive);
        const auto moments = replay.moments();
        const auto wall = std::ranges::find(moments, ReplayMoment::Kind::Wall, &ReplayMoment::kind);
        REQUIRE((wall != moments.end()) == hits);
        if (!hits)
            continue;
        CHECK(wall->car == ReplayCar::kPlayer);
        CHECK(!wall->other);
        CHECK(wall->value > 8.0);
        // As it stopped
        CHECK(replay.at(wall->time - 0.2)[0].speedKmh > replay.at(wall->time + 0.2)[0].speedKmh + 20.0);
    }
}

TEST_CASE("replay: a recorded car is drawn where it was, its wheels on the road") {
    Model model = loadModel(kRepository / "test-content/cars/pontiac-bonneville-1958/cars/bonneville-58"
                                          "/bonneville-58.glb");
    const CarRig rig(model);
    const CarWheels wheels(model);
    ReplayCar car;
    car.position = {40.0, 5.0, -7.0};
    car.orientation = aroundAxis({0.0, 1.0, 0.0}, 0.7);
    car.speedKmh = 90.0;
    car.steering = 0.5;
    car.throttle = 0.75;
    car.brake = 1.2;
    car.gear = 3;
    car.rpm = 4100.0;
    car.s = 321.0;
    car.lap = 4;
    car.offTrack = true;
    DriveState like;
    like.times.lap = 9;
    like.times.best = 80'000.0;
    like.fuel = 12.0;
    like.place.s = 5.0;
    like.throttle = 0.1;
    like.wetness = 0.4;
    like.spray = 0.6;
    like.stalled = true;
    like.tyres[2].dirt = 0.3;
    for (WheelPose& wheel : like.pose.wheels)
        wheel.spin = 2.0;
    FlatGround ground(4.9);
    const DriveState out = replayed(car, {1.0, 0.0, 2.0}, like, {rig, wheels, 0.25, 0.6}, 10.0, -2.0, ground);
    CHECK(out.pose.position == car.position);
    CHECK(out.pose.orientation == car.orientation);
    CHECK(out.pose.velocity == Vector3{1.0, 0.0, 2.0});
    CHECK(out.pose.steering == 0.5);
    CHECK(out.pose.longitudinalG == 0.0);
    CHECK(out.pose.lateralG == 0.0);
    CHECK(out.pose.verticalG == 1.0);
    CHECK(out.place.position == car.position);
    CHECK(out.place.s == 321.0);
    CHECK(out.place.forwards == doctest::Approx(25.0));
    CHECK(out.place.offTrack);
    const auto seats = rig.seatedWheels(wheels.tyres());
    for (std::size_t i = 0; i < kWheels; i++) {
        CAPTURE(i);
        const WheelPose& wheel = out.pose.wheels[i];
        const double radius = wheels.tyres()[i]->radius;
        CHECK(*wheel.road == doctest::Approx(4.9));
        CHECK(wheel.stand->hub.z == doctest::Approx(seats[i]->centre.z + 0.25));
        // To the right
        CHECK(wheel.steer == (i < 2 ? doctest::Approx(-0.3) : doctest::Approx(0.0)));
        CHECK(wheel.spin == doctest::Approx(2.0 + 10.0 / radius));
        CHECK(wheel.stand->spinSpeed == doctest::Approx(-50.0 / radius));
        CHECK(out.wheelSpeeds[i] == wheel.stand->spinSpeed);
        CHECK(out.wheelPlaces[i].y == doctest::Approx(wheel.hubHeight));
        CHECK(distance(out.wheelPlaces[i], car.position) == doctest::Approx(length(wheel.stand->hub)));
        CHECK(out.slips[i].load == (i < 2 ? 3200.0 : 3800.0));
        CHECK(out.slips[i].ratio == 0.0);
        CHECK(out.surfaces[i] == Surface::Road);
        CHECK(out.slides[i].slip == 0.0);
    }
    CHECK(out.gear == 3);
    CHECK(out.engineRpm == 4100.0);
    CHECK(out.throttle == 0.75);
    CHECK(out.brake == 1.0);
    CHECK(out.boostBar == 2.5);
    CHECK(std::isnan(out.shaftSpeed));
    CHECK(!out.stalled);
    CHECK(out.spray == 0.0);
    CHECK(out.times.lap == 4);
    // Nobody recorded these
    CHECK(out.times.best == 80'000.0);
    CHECK(out.fuel == 12.0);
    CHECK(out.wetness == 0.4);
    CHECK(out.tyres[2].dirt == 0.3);

    car.s.reset();
    car.lap.reset();
    car.throttle = -0.5;
    car.brake = -0.5;
    car.speedKmh = -1.0;
    car.rpm = -1.0;
    const DriveState bare = replayed(car, {}, like, {rig, wheels}, 0.0, 1.0, ground);
    CHECK(bare.place.s == 5.0);
    CHECK(bare.times.lap == 9);
    CHECK(bare.throttle == 0.0);
    CHECK(bare.brake == 0.0);
    CHECK(bare.place.forwards == 0.0);
    CHECK(bare.engineRpm == 0.0);
}

/// Of a drive among the most cars there are
TEST_CASE("replay: recording 31 other cars costs next to nothing") {
    std::vector<ReplayCar> cars(32);
    for (std::size_t i = 0; i < cars.size(); i++)
        cars[i].id = static_cast<int>(i);
    Replay replay;
    const auto start = std::chrono::steady_clock::now();
    double longest = 0.0;
    constexpr int kMoments = 24'500;
    for (int i = 0; i < kMoments; i++) {
        const auto before = std::chrono::steady_clock::now();
        replay.record(i * 0.05, cars);
        longest = std::max(longest,
                           std::chrono::duration<double>(std::chrono::steady_clock::now() - before).count());
    }
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    MESSAGE((took / kMoments * 1e6) << " us each, " << (longest * 1e3) << " ms at most, "
                                    << (static_cast<double>(replay.bytes()) / 1e6) << " MB");
    CHECK(replay.full());
    CHECK(replay.length() == doctest::Approx(1200.0));
    // One block more than the 20 minutes fill
    CHECK(replay.bytes() < 55'000'000);
    // Of the 50 ms between two: with room for a busy computer
    CHECK(took / kMoments < 0.0005);
}
