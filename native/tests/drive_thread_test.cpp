#include "content/car_file.hpp"
#include "content/recorded_drive.hpp"
#include "content/track_file.hpp"
#include "sim/day_clock.hpp"
#include "sim/drive_thread.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <numbers>
#include <string>
#include <optional>
#include <thread>

namespace {

using lcd::DriveThread;

const std::filesystem::path kRepository = LCD_REPOSITORY;

const lcd::CarData& bonneville() {
    static const lcd::CarData car = lcd::carOfModel(kRepository / "test-content/cars/pontiac-bonneville-1958"
                                                                  "/cars/bonneville-58/bonneville-58.glb")
                                        .value();
    return car;
}

const lcd::Track& testPad() {
    static const lcd::Track track(
        lcd::loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json"));
    return track;
}

void sleepMs(int ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

/// Keeps driving until this is true
bool until(DriveThread& drive, const std::function<bool()>& reached, const lcd::PlayerInput& input = {}) {
    for (int i = 0; i < 20'000; i++) {
        drive.set(input);
        if (reached())
            return true;
        sleepMs(1);
    }
    return false;
}

void checkSame(const lcd::DriveState& a, const lcd::DriveState& b) {
    CHECK(a.pose.position == b.pose.position);
    CHECK(a.pose.orientation == b.pose.orientation);
    CHECK(a.pose.velocity == b.pose.velocity);
    for (std::size_t i = 0; i < lcd::kWheels; i++) {
        CHECK(a.pose.wheels[i].spin == b.pose.wheels[i].spin);
        CHECK(a.wheelSpeeds[i] == b.wheelSpeeds[i]);
    }
    CHECK(a.place.s == b.place.s);
    CHECK(a.times.now == b.times.now);
    CHECK(a.engineRpm == b.engineRpm);
    CHECK(a.gear == b.gear);
}

} // namespace

TEST_CASE("a reader gets whole values, and never an older one after a newer") {
    struct Value {
        std::array<std::uint64_t, 64> same{};
    };
    lcd::Latest<Value> latest;
    CHECK(latest.read().same[0] == 0);
    constexpr std::uint64_t last = 300'000;
    std::thread writer([&] {
        for (std::uint64_t i = 1; i <= last; i++) {
            latest.next().same.fill(i);
            latest.publish();
        }
    });
    std::uint64_t before = 0;
    int torn = 0;
    int older = 0;
    while (before < last) {
        const Value& value = latest.read();
        torn += std::ranges::count(value.same, value.same[0]) != 64;
        older += value.same[0] < before;
        before = value.same[0];
    }
    writer.join();
    CHECK(torn == 0);
    CHECK(older == 0);
}

TEST_CASE("a drive on its thread is the same as without one") {
    DriveThread drive(bonneville(), testPad(), 20.0);
    drive.ask([](lcd::DrivenCar& car) { car.autopilotDrives = true; });
    lcd::DrivenCar expected(bonneville(), testPad());
    expected.autopilotDrives = true;
    std::uint64_t steps = 0;
    for (const std::uint64_t moment : {1U, 2000U, 9000U, 20'000U}) {
        REQUIRE(until(drive, [&] { return drive.state().steps >= moment; }));
        const lcd::DriveState now = drive.state();
        for (; steps < now.steps; steps++)
            expected.drive(lcd::kVehicleStep, {});
        CAPTURE(steps);
        checkSame(now, lcd::stateOf(expected));
    }
    CHECK(drive.state().place.forwards > 5.0);
}

TEST_CASE("the hour goes on with the drive, and warms the car's surroundings") {
    // On tyres that a garage would warm, so that they start as the air when they aren't
    lcd::CarData data = bonneville();
    for (auto& compound : data.compounds)
        compound.front.pressure.blanketTemperature = compound.rear.pressure.blanketTemperature = 70.0;
    lcd::DrivenCar car(data, testPad());
    CHECK(!lcd::stateOf(car).weather);
    CHECK(lcd::stateOf(car).air == 27.0);
    CHECK(lcd::stateOf(car).road == 41.0);

    // An hour each minute, from the dawn's cold
    lcd::Weather day(testPad().length(), {.hour = 6.3, .pace = 60.0});
    car.setWeather(day);
    CHECK(lcd::stateOf(car).weather.value().hour == 6.3);
    CHECK(lcd::stateOf(car).air == day.air());
    CHECK(lcd::stateOf(car).road == day.road());
    car.toGrid();
    // Tyres put on cold are as warm as that air, not as the golden hour's
    for (const lcd::TyreReading& tyre : lcd::stateOf(car).tyres)
        CHECK(tyre.temp == std::round(day.air()));
    for (int i = 0; i < 600; i++) {
        car.drive(0.1, {});
        day.advance(0.1);
    }
    const lcd::DriveState now = lcd::stateOf(car);
    CHECK(now.weather.value().hour == doctest::Approx(7.3).epsilon(1e-4));
    CHECK(now.air == doctest::Approx(day.air()).epsilon(1e-4));
    CHECK(now.road == doctest::Approx(day.road()).epsilon(1e-4));
    CHECK(now.air > lcd::airTemperature(6.3));
}

TEST_CASE("poses are those of the recorded lap") {
    const std::filesystem::path file = kRepository / "native/traces/test-pad-lap.lctrace";
    if (!std::filesystem::exists(file)) {
        MESSAGE("not checked: there is no " << file.string());
        return;
    }
    const lcd::RecordedDrive recording(file);
    const lcd::CarShape shape = lcd::shapeOf(bonneville());
    CHECK(shape.wheelbase == doctest::Approx(recording.shape().wheelbase));
    CHECK(shape.gravityHeight == doctest::Approx(recording.shape().gravityHeight));
    CHECK(shape.middle == doctest::Approx(recording.shape().middle));

    lcd::DrivenCar car(bonneville(), testPad());
    car.autopilotDrives = true;
    const auto near = [](double value) { return doctest::Approx(value).epsilon(1e-6).scale(1.0); };
    for (int step = 1; step <= 20'000; step++) {
        car.drive(lcd::kVehicleStep, {});
        if (step % 997 != 0)
            continue;
        CAPTURE(step);
        const lcd::CarPose ours = lcd::stateOf(car).pose;
        // The recording's first row is of the car before its first step
        const lcd::CarPose theirs = recording.at(step * lcd::kVehicleStep);
        CHECK(lcd::distance(ours.position, theirs.position) < 1e-6);
        CHECK(lcd::distance(ours.velocity, theirs.velocity) < 1e-6);
        CHECK(ours.orientation.y == near(theirs.orientation.y));
        for (std::size_t i = 0; i < lcd::kWheels; i++) {
            CHECK(ours.wheels[i].hubHeight == near(theirs.wheels[i].hubHeight));
            CHECK(ours.wheels[i].steer == near(theirs.wheels[i].steer));
            CHECK(ours.wheels[i].spin == near(theirs.wheels[i].spin));
        }
        CHECK(ours.steering == near(theirs.steering));
        CHECK(ours.longitudinalG == near(theirs.longitudinalG));
        CHECK(ours.lateralG == near(theirs.lateralG));
        CHECK(ours.verticalG == near(theirs.verticalG));
    }
}

TEST_CASE("a pose carried on is close to the one that comes") {
    lcd::DrivenCar car(bonneville(), testPad());
    car.autopilotDrives = true;
    for (int step = 0; step < 10'000; step++)
        car.drive(lcd::kVehicleStep, {});
    const lcd::DriveState before = lcd::stateOf(car);
    REQUIRE(before.place.forwards > 15.0);
    for (int step = 0; step < 5; step++)
        car.drive(lcd::kVehicleStep, {});
    const lcd::CarPose later = lcd::stateOf(car).pose;
    const lcd::CarPose carried = lcd::carriedOn(before, 5 * lcd::kVehicleStep);
    CHECK(lcd::distance(before.pose.position, later.position) > 0.1);
    CHECK(lcd::distance(carried.position, later.position) < 0.002);
    const auto turned = [](const lcd::CarPose& a, const lcd::CarPose& b) {
        return lcd::distance(lcd::rotated({0.0, 0.0, 1.0}, a.orientation),
                             lcd::rotated({0.0, 0.0, 1.0}, b.orientation));
    };
    CHECK(turned(carried, later) < 0.001);
    for (std::size_t i = 0; i < lcd::kWheels; i++)
        CHECK(std::abs(std::remainder(carried.wheels[i].spin - later.wheels[i].spin,
                                      2.0 * std::numbers::pi)) < 0.01);
    CHECK(lcd::carriedOn(before, 0.0).position == before.pose.position);
    // The road under it goes the way the car does
    for (std::size_t i = 0; i < lcd::kWheels; i++) {
        REQUIRE(before.pose.wheels[i].road);
        CHECK(*carried.wheels[i].road - *before.pose.wheels[i].road ==
              doctest::Approx(before.pose.velocity.y * 5 * lcd::kVehicleStep));
    }
}

TEST_CASE("a car that rises takes its wheels along") {
    lcd::DriveState state;
    state.pose.velocity = {0.0, 2.0, 0.0};
    // A hub on its own way up, seen from the car
    lcd::TyreStand& stand = state.pose.wheels[lcd::kRightRear].stand.emplace();
    stand.hub = {0.0, 0.3, 0.0};
    stand.hubSpeed = -1.0;
    const lcd::CarPose later = lcd::carriedOn(state, 0.01);
    CHECK(later.wheels[lcd::kRightRear].stand->hub.y == doctest::Approx(0.29));
    CHECK(later.position.y == doctest::Approx(0.02));
    for (const lcd::WheelPose& wheel : later.wheels)
        CHECK(wheel.hubHeight == doctest::Approx(0.02));
}

TEST_CASE("a pose is of the moment asked for") {
    DriveThread drive(bonneville(), testPad());
    drive.ask([](lcd::DrivenCar& car) { car.toPlace(100.0, 30.0); });
    lcd::PlayerInput input;
    input.throttle = 0.5;
    REQUIRE(until(drive, [&] { return drive.state().steps > 50; }, input));
    const auto now = DriveThread::Clock::now();
    const auto at = [&](int ms) { return drive.pose(now + std::chrono::milliseconds(ms)).position; };
    const lcd::Vector3 here = at(0);
    CHECK(lcd::distance(here, at(20)) == doctest::Approx(0.6).epsilon(0.1));
    // It doesn't guess far ahead
    CHECK(lcd::distance(here, at(10'000)) < 2.5);
}

TEST_CASE("the car waits when it is paused, and when nobody drives") {
    DriveThread drive(bonneville(), testPad());
    sleepMs(60);
    CHECK(drive.state().steps == 0);

    lcd::PlayerInput input;
    input.throttle = 1.0;
    REQUIRE(until(drive, [&] { return drive.state().steps > 100; }, input));
    drive.setPaused(true);
    sleepMs(60);
    const std::uint64_t paused = drive.state().steps;
    const lcd::Vector3 place = drive.pose().position;
    REQUIRE(until(drive, [n = 0]() mutable { return n++ > 60; }, input));
    CHECK(drive.state().steps == paused);
    CHECK(drive.pose().position == place);
    // Changes reach a car that waits
    drive.ask([](lcd::DrivenCar& car) { car.toPlace(700.0); });
    REQUIRE(until(drive, [&] { return std::abs(drive.state().place.s - 700.0) < 5.0; }));
    CHECK(drive.state().steps == paused);

    // Longer than a thread could make up for
    sleepMs(400);
    drive.setPaused(false);
    REQUIRE(until(drive, [&] { return drive.state().steps > paused + 50; }, input));
    // The pause doesn't count as time lost
    CHECK(drive.stats().missed == 0);
    sleepMs(static_cast<int>(DriveThread::kQuietSeconds * 1000.0) + 150);
    const std::uint64_t quiet = drive.state().steps;
    sleepMs(60);
    CHECK(drive.state().steps == quiet);
    REQUIRE(until(drive, [&] { return drive.state().steps > quiet; }, input));
    CHECK(drive.stats().missed == 0);
}

TEST_CASE("another player's car is felt, counted and recorded") {
    DriveThread drive(bonneville(), testPad());
    REQUIRE(until(drive, [&] { return drive.state().steps > 100; }));
    const std::uint64_t placements = drive.state().placements;
    lcd::OnlineCar other;
    other.seen.id = 2;
    other.solid = true;
    other.body.mass = 1000.0;
    other.body.yawInertia = 1500.0;
    // Somewhat into it from behind
    const auto about = [&] {
        const lcd::CarPose pose = drive.pose();
        const lcd::Vector3 nose = rotated({0.0, 0.0, 1.0}, pose.orientation);
        other.seen.position = {pose.position.x - nose.x * 4.8, pose.position.y,
                               pose.position.z - nose.z * 4.8};
        other.body.at = {other.seen.position.x, other.seen.position.z};
        other.body.height = pose.position.y;
        other.body.forward = {nose.x, nose.z};
        other.body.velocity = {nose.x * 4.0, nose.z * 4.0};
        drive.setOnline({other}, DriveThread::Clock::now());
        return drive.state().touched.times > 0;
    };
    REQUIRE(until(drive, about));
    CHECK(drive.state().touched.car == 2);
    CHECK(drive.state().touched.speed > 1.0);
    // Pushed on by it
    CHECK(until(drive, [&] { return about() && drive.state().place.forwards > 0.2; }));
    drive.setOnline({}, DriveThread::Clock::now());
    sleepMs(20);
    const std::uint64_t touches = drive.state().touched.times;
    REQUIRE(until(drive, [&, n = 0]() mutable { return n++ > 60; }));
    CHECK(drive.state().touched.times == touches);
    CHECK(drive.state().placements == placements);
}

TEST_CASE("a room's computer drivers race on while their host is away") {
    const auto computers = std::make_shared<lcd::OwnRace::Start::Computers>(lcd::OwnRace::Start::Computers{
        .start = {.seed = 7, .places = {1, 2}, .slot = 0, .cars = 3, .laps = 3}, .car = bonneville()});
    DriveThread drive(bonneville(), testPad());
    CHECK(drive.computers().empty());
    drive.startOwnRace({.run = 5, .cars = 3, .computers = computers});
    REQUIRE(until(drive, [&] {
        const lcd::DriveState& now = drive.state();
        return now.ownRace && now.ownRace->run == 5;
    }));
    const auto lights = DriveThread::Clock::now() + std::chrono::milliseconds(100);
    const auto starts = lights + std::chrono::milliseconds(200);
    drive.setOwnRace({}, lights, starts);
    // On the grid, one behind the other, until it starts
    std::vector<DriveThread::Computer> they = drive.computers();
    REQUIRE(they.size() == 2);
    const double first = they[0].race.distance;
    CHECK(first < 0.0);
    CHECK(they[1].race.distance < first);
    REQUIRE(until(drive, [&] { return drive.computers()[0].race.distance > first + 3.0; }));
    CHECK(DriveThread::Clock::now() > starts);

    // The host's car stands where it was, theirs go on
    drive.setPaused(true);
    sleepMs(60);
    const std::uint64_t steps = drive.state().steps;
    const double had = drive.computers()[1].race.distance;
    REQUIRE(until(drive, [&] { return drive.computers()[1].race.distance > had + 40.0; }));
    CHECK(drive.state().steps == steps);
    REQUIRE(drive.computers()[1].car);
    CHECK(drive.computers()[1].car->state->place.forwards > 5.0);
    // Carried on to the moment of the picture
    const auto now = DriveThread::Clock::now();
    const std::vector<DriveThread::Computer> late = drive.computers(now + std::chrono::milliseconds(8));
    REQUIRE(late[0].car);
    CHECK(length(late[0].car->pose.position - late[0].car->state->pose.position) > 0.01);
    drive.setPaused(false);

    // A touch is told with the id that the picture has given the car
    std::vector<lcd::OnlineCar> cars(2);
    for (std::size_t i = 0; i < 2; i++) {
        cars[i].seen.id = 11 + static_cast<int>(i);
        cars[i].computer = i;
        cars[i].solid = true;
    }
    // Too close before a quick one for it to go round
    const auto inItsWay = [&, asked = 0]() mutable {
        drive.setOnline(cars, DriveThread::Clock::now());
        const DriveThread::Computer it = drive.computers()[0];
        if (it.car && it.car->state->place.forwards > 15.0 && asked++ % 1500 == 0)
            drive.ask([s = it.car->state->place.s](lcd::DrivenCar& car) { car.toPlace(s + 16.0, 1.0); });
        return drive.state().touched.times > 0;
    };
    REQUIRE(until(drive, inItsWay));
    CHECK(drive.state().touched.car >= 11);
    CHECK(drive.state().touched.car <= 12);

    // Once more, with the same ones, and the host away before the lights
    drive.startOwnRace({.run = 6, .cars = 3, .computers = computers});
    REQUIRE(until(drive, [&] {
        const lcd::DriveState& state = drive.state();
        return state.ownRace && state.ownRace->run == 6;
    }));
    CHECK(drive.computers().size() == 2);
    CHECK(drive.computers()[0].race.distance == doctest::Approx(first));
    drive.setPaused(true);
    sleepMs(30);
    const auto next = DriveThread::Clock::now() + std::chrono::milliseconds(50);
    drive.setOwnRace({}, next, next + std::chrono::milliseconds(50));
    CHECK(until(drive, [&] { return drive.computers()[0].race.distance > first + 3.0; }));

    drive.endOwnRace();
    CHECK(until(drive, [&] { return drive.computers().empty(); }));
}

TEST_CASE("each gear change is made once") {
    DriveThread drive(bonneville(), testPad());
    drive.ask([](lcd::DrivenCar& car) { car.automaticGearbox = false; });
    REQUIRE(until(drive, [&] { return drive.state().steps > 50; }));
    REQUIRE(drive.state().gear == 1);
    lcd::PlayerInput up;
    up.shiftUp = true;
    // The next `set` comes before any step could be made
    drive.set(up);
    drive.set({});
    REQUIRE(until(drive, [&] { return drive.state().gear == 2; }));
    const std::uint64_t then = drive.state().steps;
    REQUIRE(until(drive, [&] { return drive.state().steps > then + 500; }));
    CHECK(drive.state().gear == 2);

    // Also while the car waits
    drive.setPaused(true);
    sleepMs(30);
    drive.set(up);
    drive.set({});
    sleepMs(30);
    CHECK(drive.state().gear == 2);
    drive.setPaused(false);
    CHECK(until(drive, [&] { return drive.state().gear == 3; }));
}

TEST_CASE("time that a thread can't make up for is counted") {
    DriveThread drive(bonneville(), testPad());
    REQUIRE(until(drive, [&] { return drive.state().steps > 20; }));
    const auto start = DriveThread::Clock::now();
    const std::uint64_t atStart = drive.state().steps;
    // Holds the thread up from inside
    drive.ask([](lcd::DrivenCar&) { sleepMs(500); });
    const std::uint64_t before = drive.state().steps;
    REQUIRE(until(drive, [&] { return drive.state().steps > before + 150; }));
    const lcd::DriveStats stats = drive.stats();
    const double passed = std::chrono::duration<double>(DriveThread::Clock::now() - start).count();
    // Each step was either made or missed
    CHECK(std::abs(static_cast<double>(stats.steps - atStart + stats.missed) - passed / lcd::kVehicleStep) <
          50.0);
    // 500 ms late, of which 250 are made up for
    CHECK(stats.missed > 100);
    CHECK(stats.missed < 1000);
    CHECK(stats.late >= 1);
    CHECK(stats.longestDelayMs > 450.0);
}

/// The plan's check is an hour of driving: LCD_DRIVE_SECONDS=3600, at the clock's pace unless LCD_DRIVE_PACE
/// says otherwise (sanitizers are too slow to keep up with many times the pace)
TEST_CASE("a long drive misses no step") {
    const auto setting = [](const char* name, double usual) {
        const char* text = std::getenv(name);
        return text != nullptr ? std::atof(text) : usual;
    };
    const double seconds = setting("LCD_DRIVE_SECONDS", 4.0);
    const double pace = setting("LCD_DRIVE_PACE", 1.0);
    DriveThread drive(bonneville(), testPad(), pace);
    drive.ask([](lcd::DrivenCar& car) { car.autopilotDrives = true; });
    const auto steps = static_cast<std::uint64_t>(seconds / lcd::kVehicleStep);
    const auto start = DriveThread::Clock::now();
    int jumps = 0;
    lcd::Vector3 last = drive.pose().position;
    int laps = 0;
    std::uint64_t before = 0;
    while (drive.state().steps < steps) {
        // As a program that draws 60 pictures a second
        drive.set({});
        sleepMs(16);
        const lcd::CarPose pose = drive.pose();
        // 100 m/s is more than this car can do
        jumps += lcd::distance(pose.position, last) > 100.0 * 0.25 * pace;
        last = pose.position;
        laps = std::max(laps, drive.state().times.lap);
        REQUIRE(drive.state().steps >= before);
        before = drive.state().steps;
        REQUIRE(std::chrono::duration<double>(DriveThread::Clock::now() - start).count() <
                seconds / pace * 1.5 + 30.0);
    }
    const double took = std::chrono::duration<double>(DriveThread::Clock::now() - start).count();
    const lcd::DriveStats stats = drive.stats();
    MESSAGE(stats.steps << " steps in " << took << " s, " << stats.missed << " missed, " << stats.late
                        << " times over " << DriveThread::kLateMs << " ms late, " << stats.longestDelayMs
                        << " ms at most, " << stats.stepMs * 1000.0 << " us a step, lap " << laps);
    CHECK(stats.missed == 0);
    CHECK(jumps == 0);
    CHECK(took == doctest::Approx(static_cast<double>(stats.steps) * lcd::kVehicleStep / pace).epsilon(0.03));
}

namespace {

/// Counts what the drive gives a wheel
class PretendWheel : public lcd::ForceOutput {
public:
    void play(const lcd::FfbShaped& force) override {
        plays++;
        last = force.force;
        playing = true;
    }
    void release() override {
        releases++;
        playing = false;
    }
    std::atomic<int> plays = 0;
    std::atomic<int> releases = 0;
    std::atomic<double> last = 0.0;
    std::atomic<bool> playing = false;
};

/// The wheel's input of a player with a rim turned so far (degrees)
lcd::PlayerInput onTheWheel() {
    lcd::PlayerInput input;
    input.steer = 0.0;
    input.steeringWheel = true;
    input.throttle = 0.5;
    return input;
}

/// Drives on with the rim at an angle until this is true
bool feelUntil(DriveThread& drive, const std::function<bool()>& reached, std::optional<double> rim,
               const lcd::PlayerInput& input = onTheWheel()) {
    for (int i = 0; i < 20'000; i++) {
        drive.set(input, rim);
        if (reached())
            return true;
        sleepMs(1);
    }
    return false;
}

} // namespace

TEST_CASE("the wheel's force plays while the player drives with it, and only then") {
    PretendWheel wheel;
    {
        DriveThread drive(bonneville(), testPad());
        drive.setForce(&wheel);
        CHECK(feelUntil(drive, [&] { return wheel.plays > 200; }, 0.0));
        CHECK(wheel.playing);

        SUBCASE("the rim past the car's lock pulls it back") {
            // 900 degrees lock to lock: 470 is 20 past, the soft lock's full force
            CHECK(feelUntil(drive, [&] { return wheel.last < -0.9; }, 470.0));
            CHECK(feelUntil(drive, [&] { return wheel.last > 0.9; }, -470.0));
        }
        SUBCASE("its meter follows it, and starts over when asked") {
            CHECK(feelUntil(
                drive,
                [&] {
                    const auto force = drive.state().force;
                    return force && force->force < -0.9 && force->peak > 0.9;
                },
                470.0));
            CHECK(drive.state().steerInput == std::optional(0.0));
            CHECK(drive.state().steeringLock > 5.0);
            CHECK(drive.state().steeringLock < 90.0);
            // Let go, it falls from the peak
            CHECK(feelUntil(drive, [&] { return std::abs(drive.state().force->force) < 0.5; }, 0.0));
            CHECK(drive.state().force->peak > 0.5);
            drive.resetForceMeter();
            CHECK(feelUntil(drive, [&] { return drive.state().force->peak < 0.5; }, 0.0));
        }
        SUBCASE("paused") {
            drive.setPaused(true);
            CHECK(feelUntil(drive, [&] { return !wheel.playing; }, 0.0));
            CHECK(feelUntil(drive, [&] { return !drive.state().force; }, 0.0));
            const int plays = wheel.plays;
            sleepMs(50);
            CHECK(wheel.plays == plays);
            drive.setPaused(false);
            CHECK(feelUntil(drive, [&] { return wheel.playing.load(); }, 0.0));
        }
        SUBCASE("nobody drives any more") {
            // The program hangs or is hidden: no frames
            const int releases = wheel.releases;
            for (int i = 0; i < 1000 && wheel.releases == releases; i++)
                sleepMs(1);
            CHECK_FALSE(wheel.playing);
        }
        SUBCASE("the autopilot drives") {
            drive.ask([](lcd::DrivenCar& car) { car.autopilotDrives = true; });
            CHECK(feelUntil(drive, [&] { return !wheel.playing; }, 0.0));
            CHECK(feelUntil(drive, [&] { return !drive.state().force && !drive.state().steerInput; }, 0.0));
        }
        SUBCASE("keys or a stick, or a wheel that can't be read") {
            // What the player steers with is told as it is given, by whichever it was
            lcd::PlayerInput stick;
            stick.stick = -0.5;
            CHECK(feelUntil(
                drive, [&] { return drive.state().steerInput == std::optional(-0.5); }, 0.0, stick));
            lcd::PlayerInput right;
            right.keys = 1.0;
            CHECK(
                feelUntil(drive, [&] { return drive.state().steerInput == std::optional(1.0); }, 0.0, right));
            lcd::PlayerInput keys;
            keys.keys = 0.0;
            CHECK(feelUntil(drive, [&] { return !wheel.playing; }, 0.0, keys));
            CHECK(feelUntil(drive, [&] { return wheel.playing.load(); }, 0.0));
            CHECK(feelUntil(drive, [&] { return !wheel.playing; }, std::nullopt));
        }
        SUBCASE("the force is taken away") {
            drive.setForce(nullptr);
            CHECK_FALSE(wheel.playing);
            const int plays = wheel.plays;
            for (int i = 0; i < 100; i++) {
                drive.set(onTheWheel(), 0.0);
                sleepMs(1);
            }
            CHECK(wheel.plays == plays);
        }
    }
    // The drive is over
    CHECK_FALSE(wheel.playing);
}
