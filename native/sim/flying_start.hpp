#pragma once

#include "sim/ground.hpp"
#include "sim/track.hpp"
#include "sim/walls.hpp"

#include <functional>
#include <optional>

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
