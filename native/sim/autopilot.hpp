#pragma once

#include "sim/corner_learning.hpp"
#include "sim/driver_aids.hpp"
#include "sim/own_line.hpp"
#include "sim/vehicle.hpp"

#include <optional>

namespace lcd {

/// Where the front tyres give the most as they are loaded now (rad)
double frontPeakSlip(const Vehicle& vehicle);

/// Drives a car round a circuit by itself, on its line and within its limits (the web's `autopilot` in
/// `F12026CarSim.ts`, for a car without a race plan). A car with measured limits learns the corners as it
/// laps
/// (`CornerLearning`). Racing others, with plans and skills, is milestone 8.
class Autopilot {
public:
    /// @param track has to live as long
    /// @param edges see OwnLine
    Autopilot(const CarData& car, const Track& track, const AutopilotEdges* edges = nullptr);

    /// Forgets all but what it has learnt. For when the car is placed.
    void reset();
    /// Lets go of the pedals and the wheel. For when it takes over again after a while.
    void letGo();

    /// For one `Vehicle::step`
    /// @param near where on the lap the car was a moment ago
    /// @param along, sideways as for `DriverAids::apply`
    /// @param offTrack the car was outside the track limits when that was last looked at
    DriverInput drive(const Vehicle& vehicle, std::optional<double> near, DriverAids& aids, double along,
                      double sideways, bool offTrack);

    const OwnLine& line() const { return line_; }
    /// None for a car without measured limits
    const std::optional<CornerLearning>& learning() const { return learning_; }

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
        /// Between where the car points and where it goes (rad)
        double sliding = 0.0;
        /// Of the whole car, positive to the right (rad/s)
        double turning = 0.0;
    };
    /// To aim for (m/s), with the brakes it asks for now, from -1 to 0
    struct Speed {
        double wanted = 0.0;
        double pedal = 0.0;
    };

    double bendTo(const Vehicle& vehicle, const Seen& seen) const;
    Steering steer(const Vehicle& vehicle, const Seen& seen);
    double limitAt(double s, double wet) const;
    Speed wantedSpeed(const Vehicle& vehicle, const Seen& seen) const;
    void learn(const Vehicle& vehicle, const Seen& seen, const Steering& steering, bool offTrack);
    double launchClutch(const Vehicle& vehicle, const DriverAids& aids, const Seen& seen, double throttle,
                        double pedal);

    const Track& track_;
    OwnLine line_;
    std::optional<CornerLearning> learning_;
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
