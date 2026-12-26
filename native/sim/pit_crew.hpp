#pragma once

#include "sim/car_recovery.hpp"
#include "sim/driven_car.hpp"
#include "sim/pit_stop.hpp"

#include <functional>
#include <optional>

namespace lcd {

/// A driven car with what works on it from outside: the pits' limiter and crew, and the tow when it can't go on
/// (what the web's `drive-session.ts` does around each step of the car)
class PitCrew {
public:
    /// @param car has to live as long
    /// @param chance from 0 to below 1, new each time
    PitCrew(DrivenCar& car, std::function<double()> chance);

    /// Drives the car on by some seconds
    /// @param towHeld the tow's control is held
    void drive(double seconds, const PlayerInput& input, bool towHeld = false);

    PitStops& stops() { return stops_; }
    DrivenCar& car() { return car_; }
    /// By the prompt's own button on the screen
    void askTow() { towAsked_ = true; }
    /// The car was put on the grid: stops and tows are forgotten
    void newRun();

    /// As the last `drive` left it. None on a circuit without a pit lane, unless the limiter is on
    std::optional<PitReading> pit() const;
    std::optional<RecoveryReading> recovery() const;
    /// How far the tow's control was held, 0 to 1
    double towHold() const { return hold_; }

private:
    void watch(double seconds, const PlayerInput& own, bool towHeld);

    DrivenCar& car_;
    PitStops stops_;
    PitReading reading_;
    ImmobileWatch immobile_;
    std::optional<ImmobileWatch::Found> found_;
    Tow tow_;
    double hold_ = 0.0;
    double takes_ = 0.0;
    bool towAsked_ = false;
    /// Before its next step the car goes to its box, or to the back of the grid
    bool toBox_ = false;
    bool toGrid_ = false;
};

} // namespace lcd
