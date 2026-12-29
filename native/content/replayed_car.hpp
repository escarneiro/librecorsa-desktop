#pragma once

#include "content/car_rig.hpp"
#include "content/car_wheels.hpp"
#include "sim/drive_state.hpp"
#include "sim/ground.hpp"
#include "sim/replay.hpp"

namespace lcd {

/// Whose model it is that a replay shows
struct ReplayedModel {
    const CarRig& rig;
    const CarWheels& wheels;
    /// Of its CarShape
    double middle = 0.0;
    /// Of its front wheels at full lock (rad)
    double lock = 0.0;
};

/// A recorded car, for all that draws a driven one or plays its sound. It has only what was recorded: it
/// doesn't lean, its suspension rests on the road, no tyre slides and no kerb is felt.
/// @param velocity m/s
/// @param like the car as it is now: its tyres, its fuel, the day and all else that isn't recorded
/// @param rolled how far its wheels have turned since then (m)
/// @param wheels how fast they turn, as a share of what goes with its speed (ReplayPlayer::wheels)
DriveState replayed(const ReplayCar& car, const Vector3& velocity, const DriveState& like,
                    const ReplayedModel& model, double rolled, double wheels, Ground& ground);

} // namespace lcd
