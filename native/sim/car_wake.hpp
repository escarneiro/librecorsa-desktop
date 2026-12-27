#pragma once

#include <span>

/// The air behind other cars (the web's `aero-wake.ts`): less drag close behind one, the tow, and less
/// downforce, most of all at the front
namespace lcd {

/// A car on the circuit, as the air behind it goes by it
struct WakeCar {
    /// Metres along the lap, and right of the centreline
    double s = 0.0;
    double lateral = 0.0;
    /// m/s, forwards
    double speed = 0.0;
};

/// What a car drives in. As it stands, nobody is ahead
struct Wake {
    // Shares of what it would be alone
    double drag = 1.0;
    double frontDownforce = 1.0;
    double rearDownforce = 1.0;
    /// The water that the cars ahead would throw up here if the road were wet all over: 1 is all that counts,
    /// and there may be more
    double spray = 0.0;

    bool operator==(const Wake&) const = default;
};

/// How far behind a car it ends (m)
inline constexpr double kWakeReach = 130.0;

/// @param cars all on the circuit; `me` may be among them, and feels nothing of itself
/// @param length the lap's (m)
Wake wakeAt(const WakeCar& me, std::span<const WakeCar> cars, double length);

/// How much of a wake's spray hits the car, from 0 to 1
/// @param wetness of the road under it, from 0 to 1
double sprayIn(const Wake& wake, double wetness);

} // namespace lcd
