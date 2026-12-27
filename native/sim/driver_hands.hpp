#pragma once

#include <limits>
#include <optional>

/// A computer driver's hands when the car stops doing what the autopilot asks (the web's
/// `ai-car-control.ts`): a knock, a slide past what a driver can catch, a spin, a stop, and the way back.
///
/// The autopilot steers 500 times a second and is never surprised, so by itself it would catch every slide at
/// once. Here a knock begins a human's reaction time, in which the driver holds the wheel and lifts. Then the
/// autopilot gets the car back if it can still be caught. If not, it spins, both feet on the pedals until it
/// stops. It waits for a gap, goes on slowly, turns round first if it has to, and calls the marshals when it
/// can't.
namespace lcd {

/// How the car goes, for the hands
struct HandledCar {
    // m/s, forwards and to the left
    double forwards = 0.0;
    double sideways = 0.0;
    /// rad/s, + to the right, and the road's own at this speed
    double turning = 0.0;
    double roadTurning = 0.0;
    /// From the road's direction to the car's (rad, within half a turn)
    double heading = 0.0;
    /// Metres right of the centreline
    double lateral = 0.0;
    // As last driven
    double steer = 0.0;
    double throttle = 0.0;
    double brake = 0.0;
};

/// Who drives this frame, and how
struct Handled {
    struct Pedals {
        double throttle = 0.0;
        double brake = 0.0;
        double steer = 0.0;
    };
    /// In place of the autopilot
    std::optional<Pedals> byHand;
    /// For the autopilot (m/s)
    double cap = std::numeric_limits<double>::infinity();
};

class DriverHands {
public:
    enum class Mode { Racing, Startled, Spinning, Stopped, Rejoining, Retired };

    /// A hit on a barrier faster than this is a knock (m/s)
    static constexpr double kWallKnock = 4.0;

    /// A quicker driver reacts sooner and catches more (`aiControlTraits`)
    /// @param skill 0 to 100
    /// @param chance from 0 to 1: some are quicker than others
    void become(double skill, double chance);
    /// At a start
    void reset();
    /// The car was hit: begins the reaction time of a driver who is racing
    /// @param strong counts even just after the last one
    void knock(const HandledCar& car, bool strong = false);
    /// It doesn't get on while racing: waits, then goes on as after a spin
    void stall();
    /// Out of the race: stops and stays there
    void retire() { mode_ = Mode::Retired; }
    /// The marshals have moved it
    void moved();

    /// Once a frame
    /// @param clear nobody comes up behind in the next seconds, so that a stopped car may go
    Handled drive(double seconds, const HandledCar& car, bool clear);

    Mode mode() const { return mode_; }
    bool racing() const { return mode_ == Mode::Racing; }
    /// The car goes where it wants, or stands, or is just coming back: the others go round it
    bool lost() const;
    /// Waits to be moved
    bool needsMarshals() const { return needsMarshals_; }

private:
    void waitToRejoin(Mode mode);
    void change(double seconds, const HandledCar& car, bool clear, double speed);
    Handled rejoin(double seconds, const HandledCar& car, double speed);

    Mode mode_ = Mode::Racing;
    /// How long a driver takes to react (s), and how far sideways the car may slide then to be caught (rad)
    double reaction_ = 0.25;
    double catches_ = 0.24;
    /// Seconds of the mode: what is left of the reaction, or since it began
    double timer_ = 0.0;
    /// Seconds without getting on
    double stuck_ = 0.0;
    double sinceCaught_ = std::numeric_limits<double>::infinity();
    Handled::Pedals held_;
    bool turningRound_ = false;
    /// -1 or 1, for all of the turn
    double lock_ = 0.0;
    bool needsMarshals_ = false;
};

} // namespace lcd
