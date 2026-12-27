#pragma once

#include "sim/car_data.hpp"
#include "sim/setup_data.hpp"

#include <array>
#include <cstddef>

namespace lcd {

/// The widest an offset can go on any car; a car's setup sheet narrows it (the web's `CHASSIS_LIMITS`)
struct SetupLimit {
    double min = 0.0;
    double max = 0.0;
    double step = 1.0;
};
extern const std::array<SetupLimit, kChassisFields> kChassisLimits;

inline const SetupLimit& limitOf(ChassisField field) {
    return kChassisLimits[static_cast<std::size_t>(field)];
}

/// The anti-roll bar's setting that takes it off
inline constexpr double kBarDetached = -100.0;

/// 1 + pct / 100
inline double pctScale(double pct) {
    return 1.0 + pct / 100.0;
}

/// A value for an offset, on its steps and inside its limits as the web's `clampChassisSetup` puts it; a bar at
/// or below −100 % is detached
double clampedChassisValue(ChassisField field, double value);
/// Each of its values so
ChassisSetup clampedChassis(const ChassisSetup& setup);

/// kg in the tank at the start (the web's `startingFuelKg`)
double startingFuel(const GarageData& garage, const ChassisSetup& setup);

/// Brake cooling of one duct step, a share of the car's own
inline constexpr double kBrakeDuctStep = 0.18;

/// The car's data with the setup's changes to its springs, bars, bump stops, packers, third elements, dampers, brakes,
/// differential, ride heights and wings (the data's part of the web's `applyChassisSetup`)
/// @param base the car's own data
CarData withChassis(const CarData& base, const ChassisSetup& setup,
                    AeroPackage package = AeroPackage::Balanced);
/// The wings' angles alone: the package's and the setup's clicks on top of the car's own
/// @param car made from `base`
void turnWings(CarData& car, const CarData& base, const ChassisSetup& setup, AeroPackage package);

/// Every package is the same wings (the web's `hasOneAeroPackage`)
bool hasOneAeroPackage(const CarData& car);
/// The speed the garage tells a package's effect at (km/h)
inline constexpr double kPackageSpeed = 200.0;
/// What a package changes against the balanced one at `kPackageSpeed`, on the car's own ride heights with the setup's
/// wing clicks (N, + is more; the web's `aeroPackageEffect`)
struct PackageEffect {
    double downforce = 0.0;
    double drag = 0.0;
};
PackageEffect packageEffect(const CarData& car, const ChassisSetup& setup, AeroPackage package);

} // namespace lcd
