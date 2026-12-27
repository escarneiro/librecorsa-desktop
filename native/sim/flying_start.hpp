#pragma once

#include "sim/ground.hpp"
#include "sim/track.hpp"
#include "sim/walls.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <vector>

/// Where a car starts a flying lap, already moving (the web's `hotLapStartPoint` and `startPose`)
namespace lcd {

struct FlyingStart {
    /// m along the lap
    double s = 0.0;
    /// No faster than this there (m/s), on a lap with no calm road
    std::optional<double> fastest;
};

/// Before the last corners, on calm road, so that the speed over the line is earned through them
FlyingStart flyingStart(const Track& track);

/// Where a race's rolling start lines up behind the first car (the web's `flyingStartPoint` and
/// `rollingStartSlots`)
struct RollingStart {
    /// The end of the last corner, where that is near (m along the lap)
    std::optional<double> corner;
    /// Of each place in the grid's order, m along the lap
    std::vector<double> places;
};
RollingStart rollingStart(const Track& track, std::size_t cars);
/// The one speed for all of them (m/s): as in the pit lane, or slower where one of their places asks for it
/// @param own the car's own speed at a place (m/s)
double rollingSpeed(const Track& track, const RollingStart& start, const std::function<double(double)>& own);

/// A rolling start's cars are on their line, but for every other one after the first (m to its right)
double rollingAside(std::size_t slot);

/// The outer edges of its tyres to either side of the car's centre, and its axles before and behind it (m)
struct StartFootprint {
    double halfWidth = 0.0;
    double front = 0.0;
    double rear = 0.0;
};

struct StartPlace {
    GroundPoint at;
    double heading = 0.0;
};

/// What `startPlace` puts down
struct StartCar {
    StartFootprint footprint;
    /// Its line, metres right of the centreline at a place of the lap
    std::function<double(double)> line;
    /// Where the middle of the car may be at its start
    double low = 0.0;
    double high = 0.0;
    /// m/s
    double speed = 0.0;
};

/// A car put down at speed runs straight on until its driver reacts: on its line along the road where its
/// tyres stay on the asphalt and clear of the barriers for the first second; else turned and moved a little
/// so that they do.
/// @param ground, walls none where the circuit has no model
StartPlace startPlace(const Track& track, Ground* ground, const Walls* walls, double s, const StartCar& car);

} // namespace lcd
