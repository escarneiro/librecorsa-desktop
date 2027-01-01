#include "net/computer_cars.hpp"

#include "core/jsmath.hpp"
#include "sim/car_data.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace lcd::net {

namespace {

/// rad/s for each turn a minute
constexpr double kPerRpm = std::numbers::pi / 30.0;
/// The packets name the wheels from the right
constexpr std::array<std::size_t, kWheels> kToldAs{1, 0, 3, 2};

} // namespace

void putInto(CarPacket& packet, const DriveState& car, const CarPose& pose) {
    packet.position = {pose.position.x, pose.position.y, pose.position.z};
    const Quaternion& turn = pose.orientation;
    packet.turn = {turn.x, turn.y, turn.z, turn.w};
    packet.along = car.place.s;
    packet.inPits = car.place.pit.has_value();
    packet.offTrack = car.place.offTrack;
    packet.velocity = {pose.velocity.x, pose.velocity.y, pose.velocity.z};
    packet.spin = {0.0, car.place.turning, 0.0};
    packet.steering = pose.steering * kToldLock;
    for (std::size_t i = 0; i < kWheels; i++)
        packet.wheelSpeeds[kToldAs[i]] = car.wheelSpeeds[i] / kPerRpm;
    packet.throttle = car.throttle;
    packet.brake = car.brake;
    packet.speedKmh = std::abs(car.place.forwards) * 3.6;
}

CarPacket packetOf(const ComputerCar& car, const std::string& track, const std::string& race) {
    CarPacket out;
    putInto(out, car.car, car.pose);
    out.peer = car.driver.id;
    out.hazard = car.race.lets;
    out.inPits = car.race.inPits;
    out.info.code = car.driver.code;
    out.info.colour = car.driver.colour;
    out.info.name = car.driver.name;
    out.info.vehicle = car.driver.vehicle;
    out.info.livery = car.driver.livery;
    out.info.track = track;
    RaceProgress& is = out.info.race.emplace();
    is.race = race;
    is.distance = js::round(car.race.distance * 10.0) / 10.0;
    is.finish = car.race.finishedAt;
    if (car.race.finishedAt)
        is.laps = car.race.finishLaps;
    is.best = car.race.best;
    is.last = car.race.last;
    is.compound = kCompoundSlotNames[static_cast<std::size_t>(car.car.compound)];
    is.lapsAtTimeUp = car.race.lapsAtTimeUp;
    return out;
}

RemoteCar seenAs(const CarPacket& packet) {
    RemoteCar out;
    out.peer = packet.peer;
    out.info = packet.info;
    out.position = {packet.position[0], packet.position[1], packet.position[2]};
    out.turn = {packet.turn[0], packet.turn[1], packet.turn[2], packet.turn[3]};
    out.velocity = {packet.velocity[0], packet.velocity[1], packet.velocity[2]};
    out.yawRate = packet.spin[1];
    out.steering = packet.steering;
    out.throttle = packet.throttle;
    out.brake = packet.brake;
    out.wheelSpeeds = packet.wheelSpeeds;
    out.along = packet.along;
    out.speedKmh = packet.speedKmh;
    out.computer = true;
    out.hazard = packet.hazard;
    out.inPits = packet.inPits;
    out.offTrack = packet.offTrack;
    out.solid = true;
    return out;
}

} // namespace lcd::net
