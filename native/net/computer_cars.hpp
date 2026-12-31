#pragma once

#include "net/car_packet.hpp"
#include "net/messages.hpp"
#include "net/remote_cars.hpp"
#include "sim/drive_state.hpp"
#include "sim/room_computers.hpp"

#include <string>

/// The computer's drivers in a room as its host tells of them, and sees them itself (the web's `room-ai.ts`)
namespace lcd::net {

/// One of them at one moment, on the host's computer
struct ComputerCar {
    const RoomDriver& driver;
    /// Its place among them
    std::size_t place = 0;
    /// Good for as long as whoever gave it says
    const DriveState& car;
    /// Where it is by now
    CarPose pose;
    RoomComputers::Reading race;
};

/// A car's place, movement, wheels and pedals
void putInto(CarPacket& packet, const DriveState& car, const CarPose& pose);

/// @param race its id
CarPacket packetOf(const ComputerCar& car, const std::string& track, const std::string& race);
/// The same as another player's car is seen, for the host's own race and picture
RemoteCar seenAs(const CarPacket& packet);

} // namespace lcd::net
