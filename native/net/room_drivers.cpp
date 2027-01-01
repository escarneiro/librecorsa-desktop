#include "net/room_drivers.hpp"

#include "core/jsmath.hpp"
#include "net/driver_code.hpp"
#include "sim/computer_drivers.hpp"
#include "sim/dice.hpp"
#include "sim/qualifying.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <utility>

// Ported from the web version's src/lib/sim/room-ai-roster.ts and room-ai-qualifying.ts

namespace lcd::net {

namespace {

/// Drivers whose program doesn't say how many they race race so many at most
constexpr int kMostOnce = 2;
/// By how much luck changes a driver's pace in one qualifying
constexpr double kLuck = 0.012;

std::string colourText(std::uint32_t colour) {
    std::array<char, 8> out{};
    std::snprintf(out.data(), out.size(), "#%06x", static_cast<unsigned>(colour & 0xffffffU));
    return out.data();
}

} // namespace

double roomSkill(const RoomSettings& settings) {
    return settings.computerSkill ? js::max(0.0, js::min(100.0, static_cast<double>(*settings.computerSkill)))
                                  : kUsualRoomSkill;
}

std::string computerId(int place) {
    return "bot_" + std::to_string(place + 1);
}

std::vector<RoomDriver> computerRoster(int count, std::span<const RoomPlayer> players,
                                       const std::optional<std::string>& vehicle,
                                       const std::function<std::optional<std::string>(int place)>& livery) {
    const int most = std::clamp(count, 0, kMostRoomDrivers);
    std::vector<CodeEntry> given;
    for (const RoomPlayer& one : players)
        given.push_back({one.peer, one.code, one.name});
    for (int i = 0; i < most; i++) {
        const std::string& code = driverProfiles()[static_cast<std::size_t>(i)].code;
        given.push_back({computerId(i), code, code});
    }
    const std::vector<std::pair<std::string, std::string>> codes = ownCodes(given);
    std::vector<RoomDriver> out;
    for (int i = 0; i < most; i++) {
        RoomDriver one;
        one.id = computerId(i);
        one.code = codes[players.size() + static_cast<std::size_t>(i)].second;
        one.name = one.code;
        one.colour = colourText(driverProfiles()[static_cast<std::size_t>(i)].colour);
        one.vehicle = vehicle;
        if (livery)
            one.livery = livery(i);
        out.push_back(std::move(one));
    }
    return out;
}

int mostComputersOf(const Hello& hello) {
    return hello.mostComputerDrivers.value_or(hello.knowsComputerDrivers ? kMostOnce : 0);
}

std::map<std::string, double> computerLaps(std::span<const RoomDriver> drivers, double usual,
                                           const std::function<double(std::size_t place)>& pace,
                                           std::string_view session) {
    Dice dice(seedOf(session));
    std::map<std::string, double> out;
    for (std::size_t i = 0; i < drivers.size(); i++)
        out[drivers[i].id] = qualifyingLap(usual, pace(i) * (1.0 + dice.around() * kLuck));
    return out;
}

} // namespace lcd::net
