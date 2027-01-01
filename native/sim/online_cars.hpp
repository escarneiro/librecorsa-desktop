#pragma once

#include "sim/car_contact.hpp"
#include "sim/car_wake.hpp"
#include "sim/driven_car.hpp"
#include "sim/online_contact.hpp"
#include "sim/replay.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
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

    // For the computer's drivers on the host's computer (`RoomComputers`)
    /// It is one of theirs, by its place among them: it is driven here
    std::optional<std::size_t> computer{};
    TouchRules::Other safety{};
    /// None for a car that nobody knows here
    std::shared_ptr<const CarData> model{};
    struct InRace {
        /// m
        double distance = 0.0;
        bool finished = false;
        /// On the grid, 0 for the front
        std::size_t slot = 0;
    };
    /// Where it is in the race that is on, if it is in that
    std::optional<InRace> race{};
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
    /// @param air whether it feels theirs by this, not by somebody else
    void drive(DrivenCar& car, double now, bool air = true);
    /// As they were given, and how long ago (s). None once that is too long
    struct Given {
        std::span<const OnlineCar> cars;
        double since = 0.0;
    };
    std::optional<Given> given(double now) const;
    /// The id of a computer's car, by its place among them
    std::optional<int> computer(std::size_t place) const;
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
