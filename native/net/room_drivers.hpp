#pragma once

#include "net/messages.hpp"

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// The computer's drivers in a private room, as its lobby lists them (the web's `room-ai-roster.ts`). Their
/// cars drive on the host's computer alone
namespace lcd::net {

/// Unless the host lowers it: the best
inline constexpr double kUsualRoomSkill = 100.0;
double roomSkill(const RoomSettings& settings);

/// "bot_1" for the first
std::string computerId(int place);

/// The first `count` of the regular drivers, each with a code that none of the players has
/// @param players the room's, by id
/// @param vehicle what all of them drive
/// @param livery of the driver in that place, if any
std::vector<RoomDriver> computerRoster(int count, std::span<const RoomPlayer> players,
                                       const std::optional<std::string>& vehicle,
                                       const std::function<std::optional<std::string>(int place)>& livery);

/// How many of them a member's program races, by what it said of itself: one from before there were more
/// than two doesn't say
int mostComputersOf(const Hello& hello);

/// Their laps in a qualifying in which they don't drive (ms), from one lap by the autopilot in the host's car
/// @param usual that lap (ms), as the weather makes it now
/// @param pace of the driver in that place
/// @param session whose name makes their luck
std::map<std::string, double> computerLaps(std::span<const RoomDriver> drivers, double usual,
                                           const std::function<double(std::size_t place)>& pace,
                                           std::string_view session);

} // namespace lcd::net
