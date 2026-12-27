#include "content/car_file.hpp"
#include "content/track_file.hpp"
#include "sim/drive_thread.hpp"
#include "sim/lap_ring.hpp"
#include "sim/own_line.hpp"
#include "sim/traffic.hpp"
#include "sim/vehicle_parts.hpp"
#include "sim/weather.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <optional>
#include <thread>
#include <vector>

/// The computer's cars out with the player
namespace {

const std::filesystem::path kRepository = LCD_REPOSITORY;

const lcd::Track& testPad() {
    static const lcd::Track track(
        lcd::loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json"));
    return track;
}

const lcd::Traffic::Wish& threeCars() {
    static const lcd::Traffic::Wish wish{
        .kinds = {lcd::ownCar("nissan-r33-jgtc"), lcd::ownCar("vw-scirocco-gtx")}, .cars = 3, .skill = 90.0};
    return wish;
}

lcd::Weather weatherOf(lcd::WeatherKind kind) {
    return {testPad().length(), {.kind = kind, .hour = 12.0, .pace = 1.0, .seed = 3.0}};
}

/// The player, who stands on the grid, and the others
struct Out {
    lcd::DrivenCar player{threeCars().kinds[1], testPad()};
    lcd::Traffic traffic{threeCars(), testPad(), nullptr, nullptr, player.edges()};

    void drive(double seconds, const lcd::PlayerInput& input = {}) {
        for (int i = 0; i < static_cast<int>(seconds / lcd::kVehicleStep); i++) {
            player.drive(lcd::kVehicleStep, input);
            traffic.drive(lcd::kVehicleStep);
        }
    }
    std::vector<double> places() const {
        std::vector<double> out;
        for (const auto& driver : traffic.drivers())
            out.push_back(driver->car().place().s);
        return out;
    }
};

} // namespace

TEST_CASE("traffic: the computer's cars start all round the lap, each on its line and rolling") {
    Out out;
    REQUIRE(out.traffic.drivers().size() == 3);
    CHECK(out.traffic.drivers()[0]->car().vehicle().car().model ==
          out.traffic.drivers()[2]->car().vehicle().car().model);
    CHECK(out.traffic.drivers()[0]->car().vehicle().car().model !=
          out.traffic.drivers()[1]->car().vehicle().car().model);
    CHECK(out.traffic.drivers()[0]->profile().code != out.traffic.drivers()[1]->profile().code);

    // They wait for their start
    const std::vector<double> before = out.places();
    out.drive(0.5);
    CHECK(out.places() == before);

    out.traffic.start(out.player, 7, lcd::DamageLevel::Off);
    const double length = testPad().length();
    double last = out.player.place().s;
    for (std::size_t i = 0; i < 3; i++) {
        const lcd::DrivenCar& car = out.traffic.drivers()[i]->car();
        const double ahead = lcd::wrap(car.place().s - last, length);
        CHECK(std::abs(ahead - (i == 0 ? 60.0 : (length - 120.0) / 3.0)) < 1.0);
        last = car.place().s;
        CHECK(car.place().forwards >= 7.9);
        const lcd::TrackSample here = testPad().sampleAt(car.place().s);
        CHECK(std::abs(car.place().lateral - lcd::lineOffset(here, lcd::drivenLine(car.vehicle().car()))) <
              0.1);
    }
    // Room behind the player too
    CHECK(lcd::wrap(out.player.place().s - last, length) > 55.0);

    out.drive(20.0);
    for (const auto& driver : out.traffic.drivers()) {
        CHECK(driver->clock().distance() - driver->clock().startedAt() > 300.0);
        CHECK(driver->tally().spins == 0);
    }
}

TEST_CASE("traffic: in a bunch before the player, as fast as it is") {
    lcd::Traffic::Wish wish = threeCars();
    wish.apart = 12.0;
    lcd::DrivenCar player(wish.kinds[1], testPad());
    lcd::Traffic traffic(wish, testPad(), nullptr, nullptr, player.edges());
    for (const double speed : {0.0, 15.0, 500.0}) {
        player.toPlace(300.0, speed);
        traffic.start(player, 7, lcd::DamageLevel::Off);
        for (std::size_t i = 0; i < 3; i++) {
            const lcd::DrivenCar& car = traffic.drivers()[i]->car();
            CHECK(car.place().s - player.place().s ==
                  doctest::Approx(12.0 * static_cast<double>(i + 1)).epsilon(0.02));
            if (speed < 500.0)
                CHECK(car.place().forwards == doctest::Approx(std::max(speed, 8.0)).epsilon(0.01));
            else
                CHECK(car.place().forwards < car.autopilot().line().speedAt(car.place().s) * 0.71);
        }
    }
    // Never farther apart than all round the lap
    wish.apart = 1e6;
    lcd::Traffic wide(wish, testPad(), nullptr, nullptr, player.edges());
    wide.start(player, 7, lcd::DamageLevel::Off);
    CHECK(lcd::wrap(wide.drivers()[2]->car().place().s - player.place().s, testPad().length()) <
          testPad().length() - 55.0);
}

TEST_CASE("traffic: the same seed makes the same drive, also when it starts anew") {
    const auto drive = [](Out& out, std::uint32_t seed) {
        out.player.toGrid();
        out.traffic.start(out.player, seed, lcd::DamageLevel::Off);
        out.drive(15.0);
        return out.places();
    };
    Out one;
    Out two;
    const std::vector<double> places = drive(one, 7);
    CHECK(drive(two, 7) == places);
    Out three;
    CHECK(drive(three, 8) != places);
    // On new tyres again
    const auto worn = [&] { return lcd::stateOf(one.traffic.drivers()[0]->car()).tyres[0].wearPct; };
    CHECK(worn() > 0.0);
    one.traffic.start(one.player, 7, lcd::DamageLevel::Off);
    CHECK(worn() == 0.0);
    CHECK(one.traffic.drivers()[0]->clock().laps() == 0);
}

TEST_CASE("traffic: one weather for all, which the others' tyres sweep dry too") {
    Out out;
    out.player.setWeather(weatherOf(lcd::WeatherKind::Drying));
    lcd::DrivenCar alone(threeCars().kinds[1], testPad());
    alone.setWeather(weatherOf(lcd::WeatherKind::Drying));
    out.traffic.start(out.player, 7, lcd::DamageLevel::Off);
    for (const auto& driver : out.traffic.drivers())
        CHECK(driver->car().compound() == lcd::CompoundSlot::Intermediate);
    out.drive(40.0);
    for (int i = 0; i < 20'000; i++)
        alone.drive(lcd::kVehicleStep, {});
    CHECK(out.player.weather()->water() == alone.weather()->water());
    CHECK(out.player.weather()->lineWater() < alone.weather()->lineWater());
    for (const auto& driver : out.traffic.drivers())
        CHECK(driver->car().vehicle().surroundings.wetness > 0.0);
}

TEST_CASE("traffic: the player feels the spray of a car just ahead") {
    Out out;
    out.player.setWeather(weatherOf(lcd::WeatherKind::HeavyRain));
    out.traffic.start(out.player, 7, lcd::DamageLevel::Off);
    CHECK(lcd::stateOf(out.player).spray == 0.0);
    // Close behind the first
    const lcd::DrivenCar& first = out.traffic.drivers()[0]->car();
    out.player.toPlace(first.place().s - 14.0, first.place().forwards, first.place().lateral);
    out.drive(0.1);
    CHECK(lcd::stateOf(out.player).spray > 0.2);
    CHECK(out.player.vehicle().surroundings.wakeDrag < 1.0);
}

TEST_CASE("traffic: a hit costs the player's car something") {
    lcd::Traffic::Wish wish = threeCars();
    wish.cars = 1;
    // Into the back of the one ahead, which rolls off slowly
    const auto crash = [&wish](lcd::DamageLevel damage) {
        wish.apart = 40.0;
        lcd::DriveThread drive(wish.kinds[1], testPad(), 4.0, nullptr, nullptr, wish);
        drive.askCrew([damage](lcd::PitCrew& crew) { crew.damage().level = damage; });
        drive.startOthers(7, damage);
        drive.ask([](lcd::DrivenCar& car) { car.toPlace(car.place().s + 5.0, 45.0); });
        lcd::PlayerInput full;
        full.throttle = 1.0;
        for (int i = 0; i < 5'000 && drive.state().steps < 1'500; i++) {
            drive.set(full);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return drive.state().damage.has_value();
    };
    CHECK(crash(lcd::DamageLevel::Full));
    CHECK_FALSE(crash(lcd::DamageLevel::Off));
}

TEST_CASE("traffic: they go round a player who stands on the road") {
    lcd::Traffic::Wish wish = threeCars();
    wish.apart = 14.0;
    lcd::DrivenCar player(wish.kinds[1], testPad());
    player.toPlace(100.0, 20.0);
    lcd::Traffic traffic(wish, testPad(), nullptr, nullptr, player.edges());
    traffic.start(player, 7, lcd::DamageLevel::Full);
    // (On its middle, two that come up together wait for each other for good, in the web too)
    player.toPlace(1000.0, 0.0, 3.0);
    std::size_t hits = 0;
    lcd::PlayerInput still;
    still.brake = 1.0;
    for (int i = 0; i < 45'000; i++) {
        player.drive(lcd::kVehicleStep, still);
        traffic.drive(lcd::kVehicleStep);
        hits += traffic.playerHits().size();
    }
    CHECK(hits == 0);
    for (const auto& driver : traffic.drivers()) {
        CAPTURE(driver->car().place().s);
        CAPTURE(driver->clock().laps());
        CHECK(driver->clock().distance() - driver->clock().startedAt() > 2200.0);
        CHECK(driver->damage().overall() == 0.0);
        CHECK(driver->tally().spins == 0);
    }
}

TEST_CASE("traffic: the player's autopilot keeps behind others, and lets go of them when the player drives") {
    lcd::Traffic::Wish wish = threeCars();
    wish.apart = 15.0;
    wish.skill = 0.0;
    lcd::DrivenCar player(wish.kinds[0], testPad());
    player.autopilotDrives = true;
    player.toPlace(100.0, 25.0);
    lcd::Traffic traffic(wish, testPad(), nullptr, nullptr, player.edges());
    traffic.start(player, 7, lcd::DamageLevel::Full);
    double cap = 1000.0;
    std::size_t hits = 0;
    for (int i = 0; i < 20'000; i++) {
        player.drive(lcd::kVehicleStep, {});
        traffic.drive(lcd::kVehicleStep);
        cap = std::min(cap, player.autopilot().cap);
        hits += traffic.playerHits().size();
    }
    // It follows, on their speed
    CHECK(cap < 40.0);
    CHECK(hits == 0);
    CHECK(player.place().forwards > 10.0);
    player.autopilotDrives = false;
    traffic.drive(lcd::kVehicleStep);
    CHECK(player.autopilot().offset == 0.0);
    CHECK(std::isinf(player.autopilot().cap));
}

TEST_CASE("traffic: nobody laps a hill climb") {
    lcd::TrackData data = testPad().data();
    data.pointToPoint = lcd::PointToPoint{.finishS = 2100.0, .endS = 2500.0, .startS = 6000.0};
    const lcd::Track hill(std::move(data));
    lcd::DrivenCar player(threeCars().kinds[1], hill);
    lcd::Traffic traffic(threeCars(), hill, nullptr, nullptr, player.edges());
    CHECK(traffic.drivers().empty());
    traffic.start(player, 1, lcd::DamageLevel::Off);
    traffic.drive(lcd::kVehicleStep);
}

TEST_CASE("traffic: on the drive's thread as without one") {
    lcd::DriveThread drive(threeCars().kinds[1], testPad(), 4.0, nullptr, nullptr, threeCars());
    CHECK(drive.others().empty());
    drive.startOthers(7, lcd::DamageLevel::Off);
    Out out;
    out.traffic.start(out.player, 7, lcd::DamageLevel::Off);
    std::uint64_t steps = 0;
    for (const std::uint64_t moment : {1U, 1500U, 6000U}) {
        for (int i = 0; i < 20'000 && drive.state().steps < moment; i++) {
            drive.set({});
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        const lcd::DriveThread::Clock::time_point now = lcd::DriveThread::Clock::now();
        const std::vector<std::optional<lcd::DriveThread::Other>> others = drive.others(now);
        REQUIRE(others.size() == 3);
        REQUIRE(others[0].has_value());
        // It has gone on since `state`: drive on here too, until the first one is there
        const double s = others[0]->state->place.s;
        while (out.traffic.drivers()[0]->car().place().s != s && steps < moment + 60'000) {
            out.drive(lcd::kVehicleStep * 1.5);
            steps++;
        }
        CAPTURE(steps);
        CHECK(steps >= moment);
        for (std::size_t i = 0; i < 3; i++) {
            const lcd::DrivenCar& car = out.traffic.drivers()[i]->car();
            CHECK(others[i]->state->pose.position == lcd::stateOf(car).pose.position);
            // Carried on to the moment, no further than a few steps go
            CHECK(lcd::length(others[i]->pose.position - others[i]->state->pose.position) <
                  0.051 * lcd::length(others[i]->pose.velocity) + 1e-9);
        }
    }
}
