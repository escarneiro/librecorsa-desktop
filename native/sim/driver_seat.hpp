#pragma once

#include "sim/driving_view.hpp"

namespace lcd {

/// How far the player has moved one view of a car from where the car has it, and how much wider it sees (the
/// web's settings/camera-nudges.ts)
struct SeatShift {
    // Metres, at most 0.3 each way
    double forwards = 0.0;
    double up = 0.0;
    double right = 0.0;
    // Degrees, at most 20 and 30 each way
    /// + looks up
    double tilt = 0.0;
    double wider = 0.0;

    bool operator==(const SeatShift&) const = default;
};

/// Of one car: the views that can be moved
struct CarSeat {
    SeatShift cockpit;
    SeatShift dash;

    bool operator==(const CarSeat&) const = default;
};

// One press of a key
inline constexpr double kSeatStep = 0.01;
inline constexpr double kSeatTiltStep = 0.5;
inline constexpr double kSeatWiderStep = 1.0;

/// Within what a seat can be moved, to the millimetre and a tenth of a degree
SeatShift keptShift(const SeatShift& shift);
/// Moved on from there
SeatShift shiftedBy(const SeatShift& from, const SeatShift& step);

/// The seat's part for that view, or none for one that can't be moved
SeatShift* shiftOf(CarSeat& seat, DrivingView view);
const SeatShift* shiftOf(const CarSeat& seat, DrivingView view);

inline constexpr double kNarrowestView = 25.0;
inline constexpr double kWidestView = 90.0;

/// The place that the player watches from
/// @param eye the car's own (CarRig::eye)
/// @param seat the player's, for that car
/// @param wider how much wider than the car's own the player has every such view (degrees)
CarEye seatedEye(const CarEye& eye, DrivingView view, const CarSeat& seat, double wider);

} // namespace lcd
