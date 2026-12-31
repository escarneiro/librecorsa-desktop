#pragma once

#include "sim/car_contact.hpp"
#include "sim/car_wake.hpp"
#include "sim/driven_car.hpp"

#include <array>
#include <functional>
#include <map>
#include <span>
#include <utility>
#include <vector>

namespace lcd {

/// Where two cars were on the road when they first touched, before that pushed them: whose fault it was goes
/// by this
struct FirstTouch {
    /// From the first car to the second along the lap (m), the short way round
    double ahead = 0.0;
    // Of each: metres right of the centreline, and m/s to the right across the road
    std::array<double, 2> lateral{};
    std::array<double, 2> across{};
};

/// Two cars that touch in this step
struct CarTouch {
    /// By their places among the cars, the lower one first
    std::array<std::size_t, 2> cars{};
    /// How fast they closed on each other (m/s)
    double speed = 0.0;
    FirstTouch first;

    /// What it did to one of them
    struct Side {
        // On the car, from its centre of mass: + to its left, + forward (m), as `CarDamage::Hit` has it
        double left = 0.0;
        double forward = 0.0;
        /// Knocked sideways, either way (m/s), and turned (rad/s, + to the left): what startles its driver
        double sideways = 0.0;
        double turned = 0.0;
    };
    std::array<Side, 2> sides;
};

/// What cars on the same circuit do to each other: the air behind them, and their bodies when they touch
class CarsTogether {
public:
    explicit CarsTogether(const Track& track) : track_(track) {}

    /// Gives each the air it drives in. Before they all make a step
    /// @param cars nullptr for one that isn't there
    /// @param more driven elsewhere, whose air these feel too
    void stirAir(std::span<DrivenCar* const> cars, std::span<const WakeCar> more = {});
    /// Parts those that touch. After they all made a step
    /// @param cars nullptr for one that nobody can touch, such as one in the pits. Each always at its own
    /// place
    /// @param now seconds of a clock that only goes forwards
    /// @param may whether two of them, by their places, can touch each other now. It is asked about each two
    /// @returns until the next call
    std::span<const CarTouch> part(std::span<DrivenCar* const> cars, double now,
                                   const std::function<bool(std::size_t, std::size_t)>& may = {});

private:
    struct Episode {
        FirstTouch first;
        double lastAt = 0.0;
    };
    double across(double s, GroundPoint velocity) const;

    const Track& track_;
    std::vector<WakeCar> stirring_;
    std::vector<std::size_t> places_;
    /// Of each pair's last contact
    std::map<std::pair<std::size_t, std::size_t>, Episode> episodes_;
    std::vector<CarTouch> touches_;
};

} // namespace lcd
