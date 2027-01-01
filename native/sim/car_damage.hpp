#pragma once

#include "sim/car_pose.hpp"
#include "sim/vehicle.hpp"

#include <array>
#include <functional>
#include <optional>
#include <string_view>

/// What hits break on a car, and what the broken parts cost it on the road (the web's `car-damage.ts`)
namespace lcd {

/// Why a car is out of its race
enum class OutReason {
    Damage,
    Collision,
    Wall,
    Suspension,
    TrackLimits,
    TimeLimit,
    Disconnected,
    RaceControl
};

enum class DamageLevel { Off, Reduced, Full };
/// By its name in the settings: "off", "reduced" or "full"
DamageLevel damageLevelNamed(std::string_view name);

/// Which of the body's sides a hit lands on: its wing and nose, its wing and diffuser, its floor and sidepods
enum class DamageZone { Front, Rear, Left, Right };

/// Which way bent front suspension pulls the car
enum class DamagePull { None, Left, Right };

/// The order in which the web goes through a car's wheels here, by their places in `VehicleState::wheels`
inline constexpr std::array<std::size_t, kWheels> kDamageOrder{1, 0, 3, 2};

/// How broken a car is, from 0 for as new to 1 for gone
struct DamageReading {
    double front = 0.0;
    double rear = 0.0;
    double left = 0.0;
    double right = 0.0;
    std::array<double, kWheels> suspension{};
    std::array<bool, kWheels> punctured{};
    double overall = 0.0;
    /// It can't drive on
    bool out = false;
    DamagePull pull = DamagePull::None;

    bool anyPunctured() const;
    bool operator==(const DamageReading&) const = default;
};

class CarDamage {
public:
    /// How large the car is taken to be, from its centre of mass to its ends and sides (m)
    static constexpr double kHalfLength = 2.75;
    static constexpr double kHalfWidth = 1.0;

    struct Hit {
        /// On the car, from its centre of mass: + to its left, + forward (m)
        double left = 0.0;
        double forward = 0.0;
        /// How fast the two close on each other, straight into the hit (m/s)
        double speed = 0.0;
        /// A barrier gives less than another car
        bool wall = true;
    };
    /// What one hit did
    struct Report {
        /// The most that it added to any part
        double severity = 0.0;
        DamageZone zone = DamageZone::Front;
        bool puncture = false;
        /// It put the car out
        bool out = false;
    };

    /// @param chance from 0 to below 1, new each time: for punctures, and which way a bent wheel points
    /// @param ahead from the centre of mass to the middle of that size (m)
    explicit CarDamage(std::function<double()> chance, double halfLength = kHalfLength,
                       double halfWidth = kHalfWidth, double ahead = 0.0);

    /// Nothing if it broke nothing
    std::optional<Report> hit(const Hit& hit);
    /// As new
    void repair();

    /// Nothing at all is broken
    bool pristine() const;
    /// 0 as new, 1 out
    double overall() const;
    /// It can't drive on
    bool out() const { return parts_.out; }
    /// What put it out, once something has
    std::optional<OutReason> why() const { return parts_.why; }
    DamagePull pull() const;
    /// What it costs the car now
    VehicleDamage effects() const;
    /// For the instruments: nothing while the car is as new, or only scratched
    std::optional<DamageReading> reading() const;

    /// What is broken stays broken when it changes
    DamageLevel level = DamageLevel::Off;

    /// All that is broken
    struct Parts {
        /// By `DamageZone`
        std::array<double, 4> zones{};
        /// 1 is a wheel torn off
        std::array<double, kWheels> suspension{};
        /// Which way each bent wheel points, since its first hit: 1 in, -1 out
        std::array<double, kWheels> toe{};
        std::array<bool, kWheels> punctured{};
        bool out = false;
        std::optional<OutReason> why{};

        bool operator==(const Parts&) const = default;
    };
    /// To put back later on
    const Parts& parts() const { return parts_; }
    void putBack(const Parts& parts) { parts_ = parts; }

private:
    std::function<double()> chance_;
    double halfLength_;
    double halfWidth_;
    double ahead_;
    Parts parts_;
};

/// The newest damage that changes how the car drives
struct DamageAlert {
    enum class Kind { Out, Puncture, Steering, Suspension, Front, Rear, Side };
    Kind kind = Kind::Front;
    /// The car is badly hurt
    bool critical = false;
    /// The wheel, for a puncture or bent suspension
    std::optional<std::size_t> wheel;
    DamagePull pull = DamagePull::None;
    /// The whole car's (%)
    double overall = 0.0;
};

/// Notices it: the car out, a puncture, steering that pulls, bent suspension, or a part past a quarter or a
/// half of the way. For 2.5 s after one, only something more urgent.
class DamageAlerts {
public:
    /// @param now nothing for a car that isn't damaged, which starts it over
    /// @param ms of any clock that only goes forwards
    /// @returns something just once
    std::optional<DamageAlert> update(const std::optional<DamageReading>& now, double ms);

private:
    std::optional<DamageReading> before_;
    /// Damage already there at the first look isn't news
    bool begun_ = false;
    std::optional<double> lastAt_;
    int lastUrgency_ = 0;
};

} // namespace lcd
