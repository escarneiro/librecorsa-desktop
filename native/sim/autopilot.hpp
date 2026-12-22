#pragma once

#include "sim/driver_aids.hpp"
#include "sim/own_line.hpp"
#include "sim/vehicle.hpp"

#include <optional>

namespace lcd {

/// Where the front tyres give the most as they are loaded now (rad)
double frontPeakSlip(const Vehicle& vehicle);

/// Drives a car round a circuit by itself, on its line and within its limits (the web's `autopilot` in
/// `F12026CarSim.ts`, for a car without a race plan). Racing others, with plans and skills, is milestone 8.
class Autopilot {
public:
    /// @param track has to live as long
    /// @param edges see OwnLine
    Autopilot(const CarData& car, const Track& track, const AutopilotEdges* edges = nullptr);

    /// Forgets all. For when the car is placed.
    void reset();
    /// Lets go of the pedals and the wheel. For when it takes over again after a while.
    void letGo();

    /// For one `Vehicle::step`
    /// @param near where on the lap the car was a moment ago
    /// @param along, sideways as for `DriverAids::apply`
    DriverInput drive(const Vehicle& vehicle, std::optional<double> near, DriverAids& aids, double along,
                      double sideways);

    const OwnLine& line() const { return line_; }

    /// Of the speed that the line allows
    double pace = 0.8;

private:
    /// The car as seen from itself
    struct Seen {
        Vector3 left;
        Vector3 forward;
        double speed = 0.0;
        double wet = 0.0;
        Track::Projection on;
    };
    struct Steering {
        /// Of the road wheels, positive to the left (rad)
        double angle = 0.0;
        /// Where the front tyres give the most
        double peak = 0.0;
        /// They can't turn the car as much as asked
        bool atLimit = false;
    };

    double bendTo(const Vehicle& vehicle, const Seen& seen) const;
    Steering steer(const Vehicle& vehicle, const Seen& seen);
    double wantedSpeed(const Vehicle& vehicle, const Seen& seen) const;
    double launchClutch(const Vehicle& vehicle, const DriverAids& aids, const Seen& seen, double throttle,
                        double pedal);

    const Track& track_;
    OwnLine line_;
    double toFront_;
    double toRear_;

    /// Built up over time: the brakes below 0, and the throttle above
    double pedal_ = 0.0;
    double throttle_ = 0.0;
    /// rad
    double turning_ = 0.0;
    bool launching_ = false;
    /// How far the clutch is let in
    double engaged_ = 0.0;
    /// The traction control has stepped in, so the clutch is home
    bool gripping_ = false;
};

} // namespace lcd
