#pragma once

#include "sim/driven_car.hpp"

namespace lcd {

/// After the player's race the autopilot takes the car round, unhurried; one that is out, or that the
/// autopilot can't get round, is braked to a stop (the web's `CoolDown`)
class CoolDown {
public:
    bool active() const { return mode_ != Mode::Off; }
    /// Before each step of the car
    /// @param over the player's race is
    /// @param out the car can't go on
    void update(DrivenCar& car, const Track& track, bool over, bool out, double seconds);
    /// What the car is driven with meanwhile, whatever the player does
    PlayerInput input() const;

private:
    enum class Mode { Off, Drive, Stop };
    void begin(DrivenCar& car, bool out);
    void end(DrivenCar& car);

    Mode mode_ = Mode::Off;
    // How long it has hardly moved, and been far off the road (s)
    double still_ = 0.0;
    double off_ = 0.0;
    /// The autopilot's, to be given back
    double pace_ = 1.0;
};

} // namespace lcd
