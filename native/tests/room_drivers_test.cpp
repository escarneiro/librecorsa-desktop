#include "net/computer_cars.hpp"
#include "net/room_drivers.hpp"
#include "sim/computer_drivers.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <string>
#include <vector>

/// The computer's drivers in a room: what they are called and wear, their laps in a qualifying in which they
/// don't drive, and what their host tells of their cars
namespace {

namespace net = lcd::net;
using Json = nlohmann::json;

const Json& reference() {
    static const Json made = [] {
        std::ifstream file(std::filesystem::path(LCD_REPOSITORY) /
                           "native/tests/room_drivers_reference.json");
        return Json::parse(file);
    }();
    return made;
}

} // namespace

TEST_CASE("a room's computer drivers: their laps in qualifying are the web's") {
    REQUIRE(reference().size() == 90);
    for (const Json& is : reference()) {
        INFO(is.dump());
        net::RoomSettings settings;
        if (is.contains("skill"))
            settings.computerSkill = is["skill"].get<int>();
        const double skill = net::roomSkill(settings);
        CHECK(skill == is["level"].get<double>());
        const std::vector<net::RoomDriver> drivers = net::computerRoster(is["count"], {}, std::nullopt, {});
        const std::map<std::string, double> laps = net::computerLaps(
            drivers, is["usual"],
            [&](std::size_t place) { return lcd::paceAtSkill(lcd::driverProfiles()[place], skill); },
            is["session"].get<std::string>());
        CHECK(laps == is["laps"].get<std::map<std::string, double>>());
    }
}

TEST_CASE("a room's computer drivers: each wears what is chosen for its place") {
    net::RoomPlayer player;
    player.peer = "peer_0";
    player.code = lcd::driverProfiles()[1].code;
    const std::vector<net::RoomDriver> drivers =
        net::computerRoster(9, std::array{player}, "lc26", [](int place) -> std::optional<std::string> {
            return place == 2 ? std::nullopt : std::optional("livery " + std::to_string(place));
        });
    // Never more than a room holds
    REQUIRE(drivers.size() == 6);
    std::set<std::string> codes{player.code};
    for (std::size_t i = 0; i < drivers.size(); i++) {
        CHECK(drivers[i].id == "bot_" + std::to_string(i + 1));
        CHECK(net::isComputerId(drivers[i].id));
        CHECK(drivers[i].vehicle == "lc26");
        CHECK(drivers[i].livery == (i == 2 ? std::nullopt : std::optional("livery " + std::to_string(i))));
        CHECK(codes.insert(drivers[i].code).second);
        CHECK_FALSE(drivers[i].out);
    }
    CHECK(net::computerRoster(-1, {}, std::nullopt, {}).empty());
}

TEST_CASE("a room's computer drivers: what is told of their cars, and seen of them") {
    const net::RoomDriver driver{
        .id = "bot_2", .name = "Bot", .code = "BOT", .colour = "#123456", .vehicle = "lc26", .livery = "red"};
    lcd::DriveState car;
    car.place.s = 321.5;
    car.place.forwards = -20.0;
    car.place.turning = 0.25;
    car.place.offTrack = true;
    car.throttle = 0.75;
    car.brake = 0.125;
    car.wheelSpeeds = {10.0, 20.0, 30.0, 40.0};
    car.compound = lcd::CompoundSlot::Hard;
    lcd::CarPose pose;
    pose.position = {1.0, 2.0, 3.0};
    pose.orientation = {0.1, 0.2, 0.3, 0.9};
    pose.velocity = {4.0, 5.0, 6.0};
    pose.steering = 0.5;
    lcd::RoomComputers::Reading race;
    race.distance = 1234.5678;
    race.last = 61'000.0;
    race.best = 60'000.0;
    race.finishLaps = 3;
    const auto told = [&] {
        return net::packetOf({.driver = driver, .place = 1, .car = car, .pose = pose, .race = race}, "pad",
                             "race1");
    };
    net::CarPacket packet = told();
    CHECK(packet.peer == "bot_2");
    CHECK(packet.position == std::array{1.0, 2.0, 3.0});
    CHECK(packet.turn == std::array{0.1, 0.2, 0.3, 0.9});
    CHECK(packet.velocity == std::array{4.0, 5.0, 6.0});
    CHECK(packet.spin == std::array{0.0, 0.25, 0.0});
    CHECK(packet.steering == doctest::Approx(0.18));
    CHECK(packet.along == 321.5);
    CHECK(packet.speedKmh == doctest::Approx(72.0));
    CHECK(packet.throttle == 0.75);
    CHECK(packet.brake == 0.125);
    // The right wheels come first there (rpm)
    CHECK(packet.wheelSpeeds[0] == doctest::Approx(190.986));
    CHECK(packet.wheelSpeeds[1] == doctest::Approx(95.493));
    CHECK(packet.wheelSpeeds[2] == doctest::Approx(381.972));
    CHECK(packet.wheelSpeeds[3] == doctest::Approx(286.479));
    CHECK(packet.offTrack);
    CHECK_FALSE(packet.hazard);
    CHECK_FALSE(packet.inPits);
    CHECK(packet.info.code == "BOT");
    CHECK(packet.info.name == "Bot");
    CHECK(packet.info.colour == "#123456");
    CHECK(packet.info.vehicle == "lc26");
    CHECK(packet.info.livery == "red");
    CHECK(packet.info.track == "pad");
    REQUIRE(packet.info.race);
    net::RaceProgress is;
    is.race = "race1";
    is.distance = 1234.6;
    is.best = 60'000.0;
    is.last = 61'000.0;
    is.compound = "hard";
    CHECK(*packet.info.race == is);

    race.lets = race.inPits = true;
    race.finishedAt = 185.25;
    race.lapsAtTimeUp = 2;
    packet = told();
    is.finish = 185.25;
    is.laps = 3;
    is.lapsAtTimeUp = 2;
    CHECK(*packet.info.race == is);

    const net::RemoteCar seen = net::seenAs(packet);
    CHECK(seen.peer == "bot_2");
    CHECK(seen.info == packet.info);
    CHECK(seen.position == pose.position);
    CHECK(seen.turn == pose.orientation);
    CHECK(seen.velocity == pose.velocity);
    CHECK(seen.yawRate == 0.25);
    CHECK(seen.steering == packet.steering);
    CHECK(seen.throttle == 0.75);
    CHECK(seen.brake == 0.125);
    CHECK(seen.wheelSpeeds == packet.wheelSpeeds);
    CHECK(seen.along == 321.5);
    CHECK(seen.speedKmh == packet.speedKmh);
    CHECK(seen.computer);
    CHECK(seen.hazard);
    CHECK(seen.inPits);
    CHECK(seen.offTrack);
    CHECK(seen.solid);
    CHECK_FALSE(seen.silent);
    CHECK_FALSE(seen.faltering);
}
