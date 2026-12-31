#pragma once

#include "sim/car_contact.hpp"
#include "sim/car_wake.hpp"
#include "sim/driven_car.hpp"
#include "sim/replay.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace lcd {

/// Another player's car as the picture has it, for the drive
struct OnlineCar {
    /// Its id is its place among the others, from 1
    ReplayCar seen;
    ContactBody body;
    WakeCar wake;
    /// It may be touched now (`judgeTouch`)
    bool solid = false;
};

/// The other players' cars about the driven one: it feels the air behind them and its own half of their
/// touch. They aren't driven here, only carried on from the last picture
class OnlineCars {
public:
    /// A picture in which nobody gave them any more counts so long (s): then they touch nobody
    static constexpr double kGood = 0.25;
    /// Steps of the drive between two looks at them: as often as the web's picture
    static constexpr std::uint64_t kEvery = 8;

    explicit OnlineCars(double lapLength) : lapLength_(lapLength) {}

    /// @param at when they are there, by the clock of `drive` (s)
    void give(std::vector<OnlineCar> cars, double at);
    /// Before each step of the car
    void drive(DrivenCar& car, double now);
    /// Those that are on the circuit now
    std::vector<ReplayCar> seen(double now) const;

    struct Touch {
        /// As `ReplayCar::id`
        int car = 0;
        /// How fast they closed on each other (m/s)
        double speed = 0.0;
    };
    /// Of the last step
    const std::vector<Touch>& touches() const { return touches_; }

private:
    /// Since they were given (s), or none when that is too long ago
    std::optional<double> age(double now) const;

    double lapLength_;
    std::vector<OnlineCar> cars_;
    std::vector<WakeCar> wakes_;
    double at_ = 0.0;
    std::uint64_t steps_ = 0;
    bool stirred_ = false;
    std::vector<Touch> touches_;
};

} // namespace lcd
