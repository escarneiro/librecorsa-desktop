#pragma once

#include "sim/car_damage.hpp"
#include "sim/driver_tuning.hpp"
#include "sim/track_limits.hpp"

#include <array>
#include <cstddef>
#include <optional>

namespace lcd {

/// A race against the computer's drivers, as the player asks for it (the web's `RaceSetup`)
struct RaceSetup {
    enum class Length { Laps, Time };
    /// Where the player starts from
    enum class Place { Back, Middle, Front, Random };
    /// How the others line up: by their pace, by that with a lap's luck in it, or the fastest last
    enum class Order { Pace, Qualifying, Reversed };
    /// How hard they race
    enum class Manners { Clean, Normal, Hard };

    /// From a stand by the lights, or rolling up to a green flag
    enum class Start { Standing, Rolling };

    Length length = Length::Laps;
    int laps = 5;
    int minutes = 15;
    int opponents = 5;
    Place place = Place::Back;
    Order order = Order::Qualifying;
    Manners manners = Manners::Normal;
    DamageLevel damage = DamageLevel::Reduced;
    double skill = kUsualSkill;
    Start start = Start::Standing;
    /// From a stand the player holds the clutch and the revs; rolling, the speed
    bool byHand = false;
    LimitsRules limits{};
    /// Every car has to make so many, where the circuit has a pit lane and the race is long enough. Then those by
    /// open-wheel rules also run on two different compounds, unless it rains
    int stops = 0;
    bool twoCompounds = false;
    /// The cars burn fuel, and start with what the race takes
    bool fuel = false;
    /// The grid that qualifying made is shown otherwise: it doesn't stand to be read before the lights
    bool gridShown = false;

    static constexpr int kMostLaps = 50;
    static constexpr int kMostOpponents = 11;
    static constexpr int kMostStops = 3;
    static constexpr std::array kMinutes{10, 15, 20, 30, 45, 60};

    /// When its time is up, if it has one (s)
    std::optional<double> timeLimit() const {
        return length == Length::Time ? std::optional(minutes * 60.0) : std::nullopt;
    }
    bool operator==(const RaceSetup&) const = default;
};

} // namespace lcd
