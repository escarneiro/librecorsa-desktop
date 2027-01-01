#pragma once

#include "sim/corner_learning.hpp"
#include "sim/driver_aids.hpp"
#include "sim/own_line.hpp"
#include "sim/vehicle.hpp"

#include <limits>
#include <optional>
#include <vector>

namespace lcd {

/// Where the front tyres give the most as they are loaded now (rad)
double frontPeakSlip(const Vehicle& vehicle);

/// Drives a car round a circuit by itself, on its line and within its limits (the web's `autopilot` in
/// `F12026CarSim.ts`, for a car without a race plan). A car with measured limits learns the corners as it laps
/// (`CornerLearning`). A computer driver in a race (`ComputerDrivers`) sets the dials below.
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
    /// What it last asked for, before the aids
    double throttle() const { return throttle_; }
    /// None for a car without measured limits
    const std::optional<CornerLearning>& learning() const { return learning_; }

    /// Metres right of the centreline that it aims for at a place, with its `offset`
    double target(const Vehicle& vehicle, const TrackSample& sample);

    // May change at any time
    /// Of the speed that the line allows
    double pace = 0.8;
    /// 0 to 100. From 70 up on a dry road it brakes later and corners faster, with less of the aids
    double skill = 70.0;
    /// Turns the car harder onto its line than 1, or more softly
    double steeringGain = 1.0;
    /// Never faster than this (m/s). At 0.1 or less a car that stands waits for the start, its engine at the speed to
    /// start off with
    double cap = std::numeric_limits<double>::infinity();
    /// Metres to the right of its line to keep, as far as barriers and the road's edges let it
    double offset = 0.0;
    /// Speeds at even places along the lap to drive in place of its line's (m/s); none without any
    std::vector<double> speeds;

    /// To hold the engine at the speed to start off with
    static double revs(const Vehicle& vehicle, double wet);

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

    double bendTo(const Vehicle& vehicle, const Seen& seen);
    /// How far the skill is over 70, from 0 to 1
    double mastery() const;
    AidDials dials(const CarData& car, double wet) const;
    DriverInput waitForStart(const Vehicle& vehicle, DriverAids& aids, const Seen& seen, double along,
                             double sideways);
    double heldByWalls(const Vehicle& vehicle, double s);
    Steering steer(const Vehicle& vehicle, const Seen& seen);
    double limitAt(double s, double wet) const;
    Speed wantedSpeed(const Vehicle& vehicle, const Seen& seen);
    void learn(const Vehicle& vehicle, const Seen& seen, const Steering& steering, bool offTrack);
    double launchClutch(const Vehicle& vehicle, const DriverAids& aids, const Seen& seen, double throttle,
                        double pedal);

    const Track& track_;
    OwnLine line_;
    std::optional<CornerLearning> learning_;
    double toFront_;
    double toRear_;
    /// How far barriers let it leave its line to the left and to the right (m), at even places. Worked out when first
    /// asked for
    struct WallRoom {
        std::vector<float> left;
        std::vector<float> right;
        double step = 0.0;
    };
    std::optional<WallRoom> wallRoom_;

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
