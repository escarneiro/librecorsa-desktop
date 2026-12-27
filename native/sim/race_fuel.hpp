#pragma once

#include "sim/car_data.hpp"
#include "sim/track_ground.hpp"
#include "sim/walls.hpp"

#include <memory>
#include <optional>

/// Fuel for a race that burns it (the web's `race-fuel.ts`): each car starts with what its own consumption needs
/// for the distance and a lap more. None goes in on the way.
namespace lcd {

struct AutopilotEdges;

/// One lap of a car at the fastest pace of the computer's drivers
struct FuelLap {
    /// kg
    double burnt = 0.0;
    double seconds = 0.0;
};

/// Drives a copy of the car, as it comes from its data, round the circuit on rails: its planned line and speeds,
/// without its tyres' and springs' physics
/// @param ground, walls, edges as `DrivenCar`'s
/// @returns nothing for a circuit without laps, or a lap that takes too long
std::optional<FuelLap> driveFuelLap(const CarData& car, const Track& track, Ground* ground = nullptr,
                                    const Walls* walls = nullptr,
                                    std::shared_ptr<const AutopilotEdges> edges = nullptr);

/// How many laps the fuel has to last
/// @param minutes of a race over a time
double fuelLaps(int laps, std::optional<double> minutes, const FuelLap& lap);
/// From a place on the grid to the line ahead, as a share of the lap; 0 for one past the line
double shareToLine(double s, double length);
/// kg, with the lap in reserve
double fuelNeeded(const FuelLap& lap, double laps, double leadIn = 0.0);

/// What a race puts in a car
struct RaceFuel {
    /// kg
    double needed = 0.0;
    /// The player's garage adds its own change to it, or takes it away
    bool ownChange = false;
};
struct FuelLoad {
    /// kg
    double mass = 0.0;
    /// The engine goes on with an empty tank: nobody chose to start with less than it takes
    bool spared = false;
};
FuelLoad fuelLoad(const RaceFuel& race, const GarageData& garage, double change);

} // namespace lcd
