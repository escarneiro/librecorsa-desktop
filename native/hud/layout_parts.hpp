#pragma once

#include "hud/blade.hpp"
#include "hud/tyre_card.hpp"
#include "sim/race.hpp"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// What more than one of the web version's HUD layouts shows, worked out as they do: a strip of rev lights,
/// the session's line with the flag (`SessionStrip` in `TracksideHud.tsx`), the cars near on the road
/// (`relativeCars` in `third-party-data.ts`), the four tyres with their brakes (`Tyres`). UTF-8.
namespace lcd::hud {

/// Rev lights from the left: each one's colour, or none while it is dark (`revLights`)
std::vector<std::optional<Tone>> revStrip(double rpm, const std::array<double, 2>& range, int count);

/// "11 480", as a rev counter reads (`rpmText`)
std::string spacedRevs(double rpm);
/// Of a dial on which the shift point is at 90 %: 0 to 1 (`revPct`)
double revDial(double rpm, double full);

/// "12:05", "1:02:05" (`formatClock`)
std::string sessionClock(double seconds);

struct SessionStrip {
    std::string clock;
    /// "Green", "Double yellow"..., empty outside a race; chequered beside the last lap and the finish
    std::string flag;
    Tone tone = Tone::Slate;
    bool chequered = false;
    std::string lap;
    bool lastLap = false;

    bool operator==(const SessionStrip&) const = default;
};
/// @param race nullptr outside one
/// @param seconds driven, or left of a qualifying
/// @param lap what the lap is called outside a race
SessionStrip sessionStrip(const RaceState* race, double seconds, std::string_view lap);

/// A car near on the road, whatever its place
struct RoadRow {
    std::size_t car = 0;
    bool player = false;
    int position = 0;
    /// "+1.204", empty for the player and at the lights
    std::string gap;
    /// "+1L", or empty
    std::string laps;
    /// The gap's change, once known; and whether it is to the player's good (1), isn't (-1) or stays (0)
    std::string change;
    int trend = 0;
    /// To it along the road, as the Endurance layout counts it: "−1.204" for a car ahead
    std::string road;

    bool operator==(const RoadRow&) const = default;
};
/// The farthest ahead first, at most `each` a side; empty without another
/// @param lap the player's best or last lap (ms), by which metres become seconds
std::vector<RoadRow> roadRows(const RaceState& race, double lapLength, std::optional<double> lap,
                              std::size_t each = 3);

/// A tyre with its brake
struct TyreBlock {
    std::string temperature;
    Rgb fill;
    /// The words on it are light
    bool lightInk = false;
    bool flat = false;
    std::string pressure;
    Rgb brake;
    std::string brakeTemperature;

    bool operator==(const TyreBlock&) const = default;
};
std::array<TyreBlock, kWheels> tyreBlocks(const std::array<TyreReading, kWheels>& tyres,
                                          const std::array<double, 2>& window,
                                          const std::array<bool, kWheels>& flat, TemperatureUnit temperature,
                                          PressureUnit pressure);

} // namespace lcd::hud
