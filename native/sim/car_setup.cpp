#include "sim/car_setup.hpp"

#include "core/curve.hpp"
#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

const std::array<SetupLimit, kChassisFields> kChassisLimits{{
    {-25, 25, 1},      // frontWingClicks
    {-25, 25, 1},      // rearWingClicks
    {-15, 15, 1},      // rideHeightFrontMm
    {-15, 15, 1},      // rideHeightRearMm
    {-30, 30, 1.5},    // springFrontPct
    {-30, 30, 1.5},    // springRearPct
    {-50, 50, 5},      // arbFrontPct: below −50 % only −100 %, the bar taken off
    {-50, 50, 5},      // arbRearPct
    {-40, 40, 5},      // bumpFrontPct
    {-40, 40, 5},      // bumpRearPct
    {-40, 40, 5},      // fastBumpFrontPct
    {-40, 40, 5},      // fastBumpRearPct
    {-40, 40, 5},      // reboundFrontPct
    {-40, 40, 5},      // reboundRearPct
    {-40, 40, 5},      // fastReboundFrontPct
    {-40, 40, 5},      // fastReboundRearPct
    {-0.6, 0.6, 0.01}, // toeFrontDeg
    {-0.6, 0.6, 0.01}, // toeRearDeg
    {-20, 0, 1},       // brakePowerPct
    {-50, 100, 5},     // engineBrakingPct
    {-2.6, 3.4, 0.1},  // steerRatioDelta
    {-60, 100, 10},    // bumpStopRateFrontPct
    {-60, 100, 10},    // bumpStopRateRearPct
    {-15, 20, 1},      // bumpStopRangeFrontMm
    {-15, 20, 1},      // bumpStopRangeRearMm
    {-80, 200, 10},    // diffPreloadNm
    {-3, 3, 1},        // brakeDuctFront
    {-3, 3, 1},        // brakeDuctRear
    {-50, 80, 1},      // fuelDeltaKg
    {-40, 60, 2},      // heaveSpringFrontPct
    {-40, 60, 2},      // heaveSpringRearPct
    {-15, 25, 1},      // heavePackerFrontMm
    {-15, 25, 1},      // heavePackerRearMm
    {-15, 25, 1},      // cornerPackerFrontMm
    {-15, 25, 1},      // cornerPackerRearMm
    {-40, 40, 5},      // heaveBumpFrontPct
    {-40, 40, 5},      // heaveBumpRearPct
    {-40, 40, 5},      // heaveFastBumpFrontPct
    {-40, 40, 5},      // heaveFastBumpRearPct
    {-40, 40, 5},      // heaveReboundFrontPct
    {-40, 40, 5},      // heaveReboundRearPct
    {-40, 40, 5},      // heaveFastReboundFrontPct
    {-40, 40, 5},      // heaveFastReboundRearPct
    {-2, 4, 1},        // radiatorTapeSteps
    {0, 15, 1},        // gearRatioSet
    {-1, 1, 1},        // tyreBlankets
    {-4, 6, 0.1},      // casterFrontDeg
    {-40, 40, 1},      // diffPowerPct
    {-40, 40, 1},      // diffCoastPct
    {-12, 12, 0.2},    // finalDrivePct
    {-35, 0, 5},       // turboBoostPct
    {-50, 50, 5},      // awdCentreLockPct
    {-35, 35, 5},      // chassisTorsionPct
    {-20, 20, 2},      // trackWidthFrontMm
    {-30, 30, 5},      // trackWidthRearMm
}};

double clampedChassisValue(ChassisField field, double value) {
    if (!std::isfinite(value))
        return 0.0;
    if ((field == ChassisField::ArbFrontPct || field == ChassisField::ArbRearPct) && value <= kBarDetached)
        return kBarDetached;
    const SetupLimit& limit = limitOf(field);
    return js::fixed(js::max(limit.min, js::min(limit.max, js::round(value / limit.step) * limit.step)), 3);
}

ChassisSetup clampedChassis(const ChassisSetup& setup) {
    ChassisSetup out;
    for (std::size_t i = 0; i < kChassisFields; i++)
        out.values[i] = clampedChassisValue(static_cast<ChassisField>(i), setup.values[i]);
    return out;
}

double startingFuel(const GarageData& garage, const ChassisSetup& setup) {
    const double change = setup[ChassisField::FuelDeltaKg];
    const double delta = std::isfinite(change) ? change : 0.0;
    return js::max(garage.leastFuel, js::min(garage.mostFuel, garage.usualFuel + delta));
}

namespace {

using F = ChassisField;

/// Between an axle's wheels (m)
constexpr double kLeastTrack = 0.4;

/// A front wheel's links with its kingpin leaned back by so many degrees more: its upper ball joint and what
/// holds it move along the car, which keeps the arm's length and the anti-dive
SuspensionPoints withCaster(SuspensionPoints links, double more) {
    if (std::abs(more) < 1e-6)
        return links;
    const double up = js::max(0.05, links.upperBall.y - links.lowerBall.y);
    const double ahead = links.upperBall.z - links.lowerBall.z;
    const double caster = clamp(js::atan2(-ahead, up) + more * kRadians, -10.0 * kRadians, 30.0 * kRadians);
    const double by = -up * js::tan(caster) - ahead;
    links.upperFront.z += by;
    links.upperRear.z += by;
    links.upperBall.z += by;
    return links;
}

/// The least lock of a differential that the garage can leave
constexpr double kLeastLock = 0.04;

void setUpAxle(AxleData& axle, const AxleData& base, const ChassisSetup& s, bool front) {
    const auto at = [&](F frontField, F rearField) { return s[front ? frontField : rearField]; };
    axle.springRate = base.springRate * pctScale(at(F::SpringFrontPct, F::SpringRearPct));
    // A bar comes off altogether (−100 %) only on a car whose data allows it
    axle.rollBar = base.rollBar *
                   pctScale(js::max(axle.allowNoArb ? kBarDetached : -50.0, at(F::ArbFrontPct, F::ArbRearPct)));
    axle.bumpStop.rate = base.bumpStop.rate * pctScale(at(F::BumpStopRateFrontPct, F::BumpStopRateRearPct));
    axle.bumpStop.gap =
        js::max(0.002, base.bumpStop.gap + at(F::BumpStopRangeFrontMm, F::BumpStopRangeRearMm) / 1000.0);
    axle.bumpStop.packers =
        js::max(0.0, base.bumpStop.packers + at(F::CornerPackerFrontMm, F::CornerPackerRearMm) / 1000.0);
    axle.track = js::max(kLeastTrack, base.track + at(F::TrackWidthFrontMm, F::TrackWidthRearMm) / 1000.0);
    // Third elements, on a car that has them
    if (axle.heave && base.heave && base.heave->rate > 0.0) {
        HeaveSpring& heave = *axle.heave;
        const HeaveSpring& was = *base.heave;
        heave.rate = was.rate * pctScale(at(F::HeaveSpringFrontPct, F::HeaveSpringRearPct));
        heave.packerGap = js::max(0.001, was.packerGap + at(F::HeavePackerFrontMm, F::HeavePackerRearMm) / 1000.0);
        heave.damper.slowBump = was.damper.slowBump * pctScale(at(F::HeaveBumpFrontPct, F::HeaveBumpRearPct));
        heave.damper.fastBump =
            was.damper.fastBump * pctScale(at(F::HeaveFastBumpFrontPct, F::HeaveFastBumpRearPct));
        heave.damper.slowRebound =
            was.damper.slowRebound * pctScale(at(F::HeaveReboundFrontPct, F::HeaveReboundRearPct));
        heave.damper.fastRebound =
            was.damper.fastRebound * pctScale(at(F::HeaveFastReboundFrontPct, F::HeaveFastReboundRearPct));
    }
    axle.damper.slowBump = base.damper.slowBump * pctScale(at(F::BumpFrontPct, F::BumpRearPct));
    axle.damper.fastBump = base.damper.fastBump * pctScale(at(F::FastBumpFrontPct, F::FastBumpRearPct));
    axle.damper.slowRebound = base.damper.slowRebound * pctScale(at(F::ReboundFrontPct, F::ReboundRearPct));
    axle.damper.fastRebound =
        base.damper.fastRebound * pctScale(at(F::FastReboundFrontPct, F::FastReboundRearPct));
}

} // namespace

void turnWings(CarData& car, const CarData& base, const ChassisSetup& s, AeroPackage package) {
    const auto& [front, rear] = base.aeroPackages[static_cast<std::size_t>(package)];
    const double frontMore = front + s[F::FrontWingClicks] * base.garage.frontWingClick;
    const double rearMore = rear + s[F::RearWingClicks] * base.garage.rearWingClick;
    for (std::size_t i = 0; i < car.aero.wings.size(); i++) {
        const WingData& was = base.aero.wings[i];
        car.aero.wings[i].angle = was.angle + (was.place == WingData::Place::Front  ? frontMore
                                               : was.place == WingData::Place::Rear ? rearMore
                                                                                    : 0.0);
    }
}

bool hasOneAeroPackage(const CarData& car) {
    return std::ranges::all_of(car.aeroPackages, [&](const auto& angles) {
        return angles == car.aeroPackages[static_cast<std::size_t>(AeroPackage::Balanced)];
    });
}

PackageEffect packageEffect(const CarData& car, const ChassisSetup& s, AeroPackage package) {
    constexpr double kSeaLevelAir = 1.225;
    const double speed = kPackageSpeed / 3.6;
    const double pressure = 0.5 * kSeaLevelAir * (speed * speed);
    const auto forces = [&](AeroPackage chosen) {
        const auto& [front, rear] = car.aeroPackages[static_cast<std::size_t>(chosen)];
        const double frontClicks = s[F::FrontWingClicks] * car.garage.frontWingClick;
        const double rearClicks = s[F::RearWingClicks] * car.garage.rearWingClick;
        PackageEffect out;
        for (const WingData& wing : car.aero.wings) {
            if (wing.place == WingData::Place::Floor)
                continue;
            const bool isFront = wing.place == WingData::Place::Front;
            const double angle = wing.angle + (isFront ? front + frontClicks : rear + rearClicks);
            const double height = wing.height == WingData::Height::Front  ? car.aero.frontHeight
                                  : wing.height == WingData::Height::Rear ? car.aero.rearHeight
                                                                          : 0.5 * (car.aero.frontHeight + car.aero.rearHeight);
            // A map of ride heights has their effect in it already
            const double lift = car.aero.map ? 1.0 : Curve(wing.liftForHeight).at(height);
            const double drag = car.aero.map ? 1.0 : Curve(wing.dragForHeight).at(height);
            out.downforce += pressure * Curve(wing.lift).at(angle) * lift * wing.area;
            out.drag += pressure * Curve(wing.drag).at(angle) * drag * wing.area;
        }
        return out;
    };
    const PackageEffect with = forces(package);
    const PackageEffect balanced = forces(AeroPackage::Balanced);
    return {with.downforce - balanced.downforce, with.drag - balanced.drag};
}

CarData withChassis(const CarData& base, const ChassisSetup& s, AeroPackage package) {
    CarData car = base;
    setUpAxle(car.front, base.front, s, true);
    setUpAxle(car.rear, base.rear, s, false);
    car.brakes.most = base.brakes.most * pctScale(s[F::BrakePowerPct]);
    car.front.links = withCaster(base.front.links, s[F::CasterFrontDeg]);
    if (base.gearSets.empty()) {
        car.gearbox.finalDrive = base.gearbox.finalDrive * pctScale(s[F::FinalDrivePct]);
    } else {
        const double last = static_cast<double>(base.gearSets.size() - 1);
        const GearSet& set =
            base.gearSets[static_cast<std::size_t>(clamp(js::round(s[F::GearRatioSet]), 0.0, last))];
        car.gearbox.ratios = set.ratios;
        car.gearbox.reverse = set.reverse;
        car.gearbox.finalDrive = set.finalDrive;
    }
    if (car.chassis.twist)
        car.chassis.twist->scale = pctScale(s[F::ChassisTorsionPct]);
    car.differential.preload = js::max(0.0, base.differential.preload + s[F::DiffPreloadNm]);
    // Otherwise its dials in the cockpit say it
    if (!base.differential.dialsUntil) {
        car.differential.power = clamp(base.differential.power + s[F::DiffPowerPct] / 100.0, kLeastLock, 1.0);
        car.differential.coast = clamp(base.differential.coast + s[F::DiffCoastPct] / 100.0, kLeastLock, 1.0);
    }
    if (base.fourWheelDrive && base.fourWheelDrive->most > 0.0) {
        const double scale = clamp(pctScale(s[F::AwdCentreLockPct]), 0.2, 2.0);
        car.fourWheelDrive->most = base.fourWheelDrive->most * scale;
        car.fourWheelDrive->slope = base.fourWheelDrive->slope * scale;
    }
    car.aero.frontHeight = base.aero.frontHeight + s[F::RideHeightFrontMm] / 1000.0;
    car.aero.rearHeight = base.aero.rearHeight + s[F::RideHeightRearMm] / 1000.0;
    turnWings(car, base, s, package);
    return car;
}

} // namespace lcd
