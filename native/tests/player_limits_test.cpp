#include "content/car_file.hpp"
#include "content/track_file.hpp"
#include "core/jsmath.hpp"
#include "sim/drive_thread.hpp"
#include "sim/driven_car.hpp"
#include "sim/pit_crew.hpp"
#include "sim/player_limits.hpp"
#include "sim/race.hpp"
#include "sim/track_ground.hpp"
#include "sim/traffic.hpp"
#include "sim/walls.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <thread>

/// The track limits on the player's own car, alone and in a race, and what a race makes of penalties. Its
/// rules are tested beside the web's in `track_limits_test.cpp`, and whole races in
/// `computer_drivers_test.cpp`.
namespace {

using namespace lcd;
using Phase = RaceState::Phase;

constexpr double kStep = 0.002;

const Track& testPad() {
    static const Track track(
        loadTrack(std::filesystem::path(LCD_REPOSITORY) / "test-content/tracks/test_pad/track_data.json"));
    return track;
}

const CarData& scirocco() {
    static const CarData car = ownCar("vw-scirocco-gtx");
    return car;
}

/// Metres right of the middle where all four wheels are off
double wellOff(double s) {
    return testPad().sampleAt(s).width / 2.0 + 6.0;
}

/// The player's car alone
struct Alone {
    DrivenCar car{scirocco(), testPad()};
    PlayerLimits limits{car, testPad()};

    explicit Alone(std::optional<LimitsRules> rules = {}) {
        car.toGrid();
        limits.newRun(rules);
        // Over the line, onto a lap that counts
        car.toPlace(testPad().length() - 5.0, 40.0);
        go(0.5);
    }
    void go(double seconds) {
        for (double t = 0.0; t < seconds; t += kStep) {
            car.drive(kStep, {});
            limits.judge(kStep);
        }
    }
};

/// A race of the player's against three
struct Against {
    DrivenCar car{scirocco(), testPad()};
    CarDamage damage{[] { return 0.5; }};
    Traffic others{
        {.kinds = {scirocco()}, .cars = 3, .skill = 60.0}, testPad(), nullptr, nullptr, car.edges()};

    explicit Against(LimitsRules rules = {}) {
        others.setPlayerDamage(damage);
        RaceSetup setup;
        setup.opponents = 3;
        setup.laps = 5;
        setup.limits = rules;
        damage.level = setup.damage;
        others.startRace(car, 7, setup);
        while (race().phase() == Phase::Lights)
            others.drive(kStep);
        go(1.0);
    }
    Race& race() { return *others.race(); }
    void go(double seconds) {
        PlayerInput input;
        input.throttle = 1.0;
        for (double t = 0.0; t < seconds; t += kStep) {
            car.drive(kStep, input);
            others.drive(kStep);
        }
    }
    RaceState::Standing mine() {
        const RaceState now = race().state();
        return *std::ranges::find(now.order, true, &RaceState::Standing::player);
    }
};

/// Goes on with a drive until something holds, or for so long (s)
bool until(DriveThread& drive, const PlayerInput& input, const std::function<bool(const DriveState&)>& holds,
           double seconds = 30.0) {
    const auto start = std::chrono::steady_clock::now();
    while (!holds(drive.state())) {
        if (std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() > seconds)
            return false;
        drive.set(input);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

} // namespace

TEST_CASE("alone, leaving the track costs the lap at once, but not the autopilot's") {
    Alone drive;
    REQUIRE(drive.car.times().counts);
    CHECK(drive.limits.reading().of == 3);
    CHECK(drive.limits.reading().strikes == 0);
    CHECK(!drive.car.judgedLater);

    SUBCASE("the player's") {
        const double s = drive.car.place().s + 1.0;
        drive.car.toPlace(s, 30.0, wellOff(s));
        drive.car.autopilotDrives = false;
        drive.go(0.6);
        CHECK(drive.car.place().offTrack);
        CHECK(!drive.car.times().counts);
        CHECK(drive.limits.reading().strikes == 1);
        REQUIRE(drive.limits.reading().call);
        CHECK(drive.limits.reading().call->kind == LimitsCall::Kind::LapDeleted);
        CHECK(drive.limits.reading().penalty == 0.0);
    }
    SUBCASE("the autopilot's") {
        drive.car.autopilotDrives = true;
        const double s = drive.car.place().s + 1.0;
        drive.car.toPlace(s, 30.0, wellOff(s));
        for (double t = 0.0; t < 0.3; t += kStep) {
            drive.car.drive(kStep, {});
            drive.limits.judge(kStep);
        }
        CHECK(drive.car.place().offTrack);
        CHECK(drive.limits.reading().strikes == 0);
        CHECK(!drive.limits.reading().call);
    }
}

TEST_CASE("in a race the lap waits for the judging, and what was gained comes back or costs a point") {
    Alone drive(LimitsRules{.scoring = LimitsRules::Scoring::Strikes, .allowed = 4});
    CHECK(drive.car.judgedLater);
    CHECK(drive.limits.reading().of == 4);
    CHECK(!drive.car.undecided);
    const double s = drive.car.place().s + 1.0;
    drive.car.toPlace(s, 30.0, wellOff(s));
    drive.limits.moved();
    drive.go(0.6);
    REQUIRE(drive.car.place().offTrack);
    CHECK(drive.car.undecided);
    REQUIRE(drive.limits.reading().pending);
    CHECK(drive.limits.reading().pending->stage == LimitsReading::Pending::Stage::Off);

    // The next run knows nothing of it
    drive.limits.newRun();
    CHECK(!drive.car.undecided);
    CHECK(!drive.car.judgedLater);
    CHECK(!drive.limits.reading().pending);
    CHECK(drive.limits.reading().of == 3);
}

TEST_CASE("a short cut costs seconds, a tow doesn't") {
    Alone drive(LimitsRules{});
    const double s = drive.car.place().s;
    REQUIRE(s > 0.0);
    // To behind the grid from the second half of the lap, forwards as the lap is counted
    drive.car.toPlace(testPad().length() * 0.7, 20.0);
    drive.limits.moved();
    drive.go(3.0);
    CHECK(drive.limits.reading().penalty == 0.0);
    drive.car.toBackOfGrid();
    SUBCASE("a tow") {
        drive.limits.moved();
        drive.go(3.0);
        CHECK(drive.limits.reading().penalty == 0.0);
        CHECK(drive.limits.reading().strikes == 0);
    }
    SUBCASE("a jump that nobody told of") {
        drive.go(3.0);
        CHECK(drive.limits.reading().penalty >= 10.0);
    }
}

TEST_CASE("a race adds the player's penalties, of the limits and of race control") {
    Against drive;
    Race& race = drive.race();
    REQUIRE(race.phase() == Phase::Racing);
    CHECK(drive.mine().penalty == 0.0);
    CHECK(race.playerPosition() == race.state().position);
    CHECK(race.state().calls.empty());

    race.penalise(5.0, RaceFault::PitSpeeding, 60.0);
    CHECK(drive.mine().penalty == 5.0);
    REQUIRE(race.state().calls.size() == 1);
    CHECK(race.state().calls.front().why == RaceFault::PitSpeeding);
    CHECK(race.state().calls.front().limit == 60.0);
    CHECK(race.state().calls.front().seconds == 5.0);
    // The limits' is the sum so far
    race.judgeLimits(10.0, false);
    race.judgeLimits(10.0, false);
    CHECK(drive.mine().penalty == 15.0);
    // They have a notice of their own
    CHECK(race.state().calls.size() == 1);
    // Two at once, the newest first
    race.penalise(5.0, RaceFault::PitSpeeding, 60.0);
    race.penalise(10.0, RaceFault::BigJumpStart);
    REQUIRE(race.state().calls.size() == 2);
    CHECK(race.state().calls.front().why == RaceFault::BigJumpStart);
    CHECK(drive.mine().penalty == 30.0);
    // Until they have been read
    drive.go(6.1);
    CHECK(race.state().calls.empty());
}

TEST_CASE("a race keeps the player's trips off the road, and the laps the autopilot drove, by lap") {
    Against drive(LimitsRules{.scoring = LimitsRules::Scoring::Strikes, .allowed = 4});
    PlayerLimits limits(drive.car, testPad());
    limits.newRun(LimitsRules{.scoring = LimitsRules::Scoring::Strikes, .allowed = 4});
    const auto go = [&](double seconds) {
        // Off the throttle: nothing is owed for it
        for (double t = 0.0; t < seconds; t += kStep) {
            drive.car.drive(kStep, {});
            limits.judge(kStep, &drive.race());
            drive.others.drive(kStep);
        }
    };
    go(1.0);
    CHECK(limits.marks().off.empty());
    CHECK(limits.marks().strikes.empty());
    CHECK(limits.marks().autopilot.empty());
    CHECK(drive.race().playerLap() == 1);

    // On the grass, behind all others, as a place gained would have to be given back
    const double s = drive.car.place().s - 5.0;
    drive.car.toPlace(s, 30.0, wellOff(s));
    limits.moved();
    go(0.6);
    REQUIRE(drive.car.place().offTrack);
    REQUIRE(limits.reading().pending);
    // Nobody steers: back onto the middle of the road until it has been judged
    for (int i = 0; i < 60 && limits.marks().off.empty(); i++) {
        drive.car.toPlace(drive.car.place().s - 2.0, 20.0);
        go(0.1);
    }
    CHECK(limits.marks().off == std::vector{1});
    CHECK(limits.marks().strikes.empty());

    drive.car.autopilotDrives = true;
    go(1.0);
    drive.car.autopilotDrives = false;
    go(0.5);
    drive.car.autopilotDrives = true;
    go(0.5);
    CHECK(limits.marks().autopilot == std::vector{drive.race().playerLap()});
    limits.newRun(LimitsRules{});
    CHECK(limits.marks().off.empty());
    CHECK(limits.marks().autopilot.empty());

    // A short cut costs time, so it counts as both
    drive.car.autopilotDrives = false;
    drive.car.toPlace(testPad().length() * 0.7, 20.0);
    limits.moved();
    go(3.0);
    CHECK(limits.marks().strikes.empty());
    drive.car.toBackOfGrid();
    go(3.0);
    REQUIRE(limits.reading().penalty >= 10.0);
    CHECK(limits.marks().off.size() == 1);
    CHECK(limits.marks().strikes == limits.marks().off);
}

TEST_CASE("a race knows from whom a place can be taken, and who has touched the player") {
    Against drive;
    drive.go(12.0);
    Race& race = drive.race();
    const auto of = [&](std::size_t car) {
        const Race::Around around = race.around();
        return *std::ranges::find(around.rivals, car, &LimitsRival::car);
    };
    const Race::Around at = race.around();
    REQUIRE(at.rivals.size() == 3);
    REQUIRE(at.position == race.state().position);
    CHECK_FALSE(at.touched);
    for (const LimitsRival& rival : at.rivals) {
        const RaceState now = race.state();
        CHECK(now.order[rival.position - 1].car == rival.car);
        CHECK(rival.races());
        CHECK(rival.speed == drive.others.drivers()[rival.car]->car().place().forwards);
    }

    DrivenCar& other = drive.others.drivers()[0]->car();
    SUBCASE("not from one beside the road") {
        const double s = other.place().s;
        other.toPlace(s, 30.0, wellOff(s));
        drive.go(0.01);
        CHECK(of(0).offTrack);
        CHECK_FALSE(of(0).races());
    }
    SUBCASE("not from one that stands") {
        other.toPlace(other.place().s, 0.0);
        drive.go(0.01);
        CHECK(of(0).hazard);
        CHECK(of(1).races());
    }
    SUBCASE("a touch counts for as long as the step, if it is felt") {
        drive.car.toPlace(other.place().s - 5.5, other.place().forwards + 8.0, other.place().lateral);
        int touches = 0;
        for (int i = 0; i < 500 && touches == 0; i++) {
            drive.go(kStep);
            touches += race.around().touched ? 1 : 0;
        }
        REQUIRE(touches == 1);
        drive.car.toPlace(other.place().s + 300.0, 30.0);
        drive.go(0.01);
        CHECK_FALSE(race.around().touched);
    }
}

TEST_CASE("three times over the limit the race is over") {
    Against drive;
    Race& race = drive.race();
    race.judgeLimits(20.0, true);
    CHECK(race.phase() == Phase::Finished);
    CHECK(race.playerIsOut());
    const RaceState::Standing mine = drive.mine();
    CHECK(mine.disqualified);
    CHECK(mine.why == OutReason::TrackLimits);
    const auto& rows = race.state().results;
    const auto row = std::ranges::find(rows, true, &RaceResult::player);
    REQUIRE(row != rows.end());
    CHECK(row->disqualified);
    CHECK(row + 1 == rows.end());
    REQUIRE(race.state().calls.size() == 1);
    CHECK(race.state().calls.front().why == RaceFault::TrackLimits);
    race.judgeLimits(20.0, true);
    CHECK(race.state().calls.size() == 1);
}

TEST_CASE("a player's car that can't go on is out of the race, and race control says so once") {
    Against drive;
    drive.damage.level = DamageLevel::Full;
    drive.damage.hit({.left = 0.0, .forward = 2.0, .speed = 60.0});
    REQUIRE(drive.damage.out());
    drive.go(0.01);
    Race& race = drive.race();
    CHECK(race.phase() == Phase::Finished);
    CHECK(drive.mine().out);
    CHECK(!drive.mine().disqualified);
    REQUIRE(race.state().calls.size() == 1);
    CHECK(race.state().calls.front().kind == RaceCall::Kind::Out);
    CHECK(race.state().calls.front().car == 3);
}

TEST_CASE("the crew counts its runs, and says what a barrier broke and that it moved the car") {
    DrivenCar car(scirocco(), testPad());
    PitCrew crew(car, [] { return 0.5; });
    const std::uint64_t before = crew.runs();
    crew.newRun();
    crew.newRun();
    CHECK(crew.runs() == before + 2);
    crew.drive(kStep, {});
    CHECK(!crew.wallBroke());
    CHECK(!crew.placed());
    CHECK(!crew.speeding());
}

TEST_CASE("the crew tells what a barrier broke, for as long as the step") {
    // Across the road, 60 m ahead
    const TrackSample at = testPad().sampleAt(160.0);
    const auto corner = [&at](double right, double up) {
        return Vector3{at.position.x + at.binormal.x * right, at.position.y + up,
                       at.position.z + at.binormal.z * right};
    };
    const std::array corners{corner(-8.0, -1.0), corner(8.0, -1.0), corner(8.0, 2.0),
                             corner(-8.0, -1.0), corner(8.0, 2.0),  corner(-8.0, 2.0)};
    const Walls walls{std::span<const Vector3>(corners)};
    // (walls count only on a ground of their own)
    TrackGround ground(testPad());
    DrivenCar car(scirocco(), testPad(), &ground, &walls);
    PitCrew crew(car, [] { return 0.5; });
    crew.damage().level = DamageLevel::Full;
    car.toPlace(100.0, 40.0);
    const PlayerInput input;
    int broke = 0;
    for (int i = 0; i < 2000 && broke == 0; i++) {
        crew.drive(kStep, input);
        if (crew.wallBroke())
            broke++;
    }
    REQUIRE(broke == 1);
    CHECK(*crew.wallBroke() > 0.0);
    CHECK(crew.damaged()->overall > 0.0);
    // Leaning on it at rest is no contact
    CHECK(car.wallContact() > 0.0);
    PlayerInput pushes;
    pushes.throttle = 0.3;
    for (int i = 0; i < 1000; i++)
        car.drive(kStep, pushes);
    const double contact = car.wallContact();
    for (int i = 0; i < 1000; i++)
        car.drive(kStep, pushes);
    REQUIRE(std::abs(car.place().forwards) < 1.0);
    CHECK(car.wallContact() == contact);
    crew.newRun();
    CHECK(!crew.wallBroke());

    // A hit that the crew hasn't seen when the car is put elsewhere counts for nothing
    car.toPlace(100.0, 40.0);
    CHECK(car.wallContact() == 0.0);
    for (const std::uint64_t before = car.wallImpacts(); car.wallImpacts() == before;)
        car.drive(kStep, input);
    CHECK(car.lastImpact());
    car.toPlace(20.0, 10.0);
    CHECK(!car.lastImpact());
    crew.drive(kStep, input);
    CHECK(!crew.wallBroke());
    CHECK(!crew.damaged());
}

TEST_CASE("speeding in the pits costs five seconds in a race, once a visit") {
    using Json = nlohmann::json;
    const std::filesystem::path repository = LCD_REPOSITORY;
    const auto read = [](const std::filesystem::path& file) {
        std::ifstream in(file);
        REQUIRE(in);
        return Json::parse(in);
    };
    Json raw = read(repository / "test-content/tracks/test_pad/track_data.json");
    raw["pitLane"] =
        read(repository / "native/tests/pit_road_reference.json").at("circuits").at(10)["pitLane"];
    const Track track(parseTrack(raw.dump(), "pad"));
    DriveThread drive(scirocco(), track, 20.0, nullptr, nullptr,
                      Traffic::Wish{.kinds = {scirocco()}, .cars = 1, .skill = 50.0});
    RaceSetup setup;
    setup.opponents = 1;
    drive.startRace(3, setup);
    REQUIRE(until(drive, {}, [](const auto& car) { return car.race && car.race->phase == Phase::Racing; }));
    drive.ask([](DrivenCar& car) {
        REQUIRE(car.pitLane() != nullptr);
        car.toPitBox(0);
        // Out of it, far too fast
        const double yaw = car.pitLane()->boxes[0].yaw;
        car.shove({.move = {}, .velocity = {js::sin(yaw) * 40.0, js::cos(yaw) * 40.0}, .turning = 0.0});
    });
    REQUIRE(until(drive, {}, [](const auto& car) { return !car.race->calls.empty(); }));
    const RaceState race = *drive.state().race;
    CHECK(race.calls.front().why == RaceFault::PitSpeeding);
    CHECK(race.calls.front().limit == drive.state().pit->limitKmh);
    const auto mine = std::ranges::find(race.order, true, &RaceState::Standing::player);
    CHECK(mine->penalty == 5.0);
}

TEST_CASE("on the drive's thread a race has its own limits, and practice the usual ones") {
    DriveThread drive(scirocco(), testPad(), 20.0, nullptr, nullptr,
                      Traffic::Wish{.kinds = {scirocco()}, .cars = 1, .skill = 50.0});
    REQUIRE(until(drive, {}, [](const auto& car) { return car.steps > 100; }));
    CHECK(drive.state().limits.of == 3);
    RaceSetup setup;
    setup.opponents = 1;
    setup.limits = {.scoring = LimitsRules::Scoring::Strikes, .allowed = 4};
    drive.startRace(3, setup);
    REQUIRE(until(drive, {}, [](const auto& car) { return car.race != nullptr; }));
    CHECK(drive.state().limits.of == 4);
    REQUIRE(until(drive, {}, [](const auto& car) { return car.race->phase == Phase::Racing; }));
    // Across the infield
    drive.ask([](DrivenCar& car) { car.toPlace(testPad().length() * 0.4, 30.0); });
    REQUIRE(until(drive, {}, [](const auto& car) { return car.limits.penalty > 0.0; }));
    REQUIRE(until(drive, {}, [](const auto& car) {
        return std::ranges::any_of(car.race->order,
                                   [](const auto& it) { return it.player && it.penalty > 0.0; });
    }));
    CHECK(drive.state().limits.call->kind == LimitsCall::Kind::Penalty);
    drive.startOthers(3, DamageLevel::Off);
    REQUIRE(until(drive, {}, [](const auto& car) { return car.race == nullptr; }));
    REQUIRE(until(drive, {}, [](const auto& car) { return car.limits.of == 3; }));
    CHECK(drive.state().limits.penalty == 0.0);
}
