#include "sim/car_setup.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"

#include <cmath>

namespace lcd {

const std::array<SetupLimit, kChassisFields> kChassisLimits{{
    {-25, 25, 1},     // frontWingClicks
    {-25, 25, 1},     // rearWingClicks
    {-15, 15, 1},     // rideHeightFrontMm
    {-15, 15, 1},     // rideHeightRearMm
    {-30, 30, 1.5},   // springFrontPct
    {-30, 30, 1.5},   // springRearPct
    {-50, 50, 5},     // arbFrontPct: below −50 % only −100 %, the bar taken off
    {-50, 50, 5},     // arbRearPct
    {-40, 40, 5},     // bumpFrontPct
    {-40, 40, 5},     // bumpRearPct
    {-40, 40, 5},     // fastBumpFrontPct
    {-40, 40, 5},     // fastBumpRearPct
    {-40, 40, 5},     // reboundFrontPct
    {-40, 40, 5},     // reboundRearPct
    {-40, 40, 5},     // fastReboundFrontPct
    {-40, 40, 5},     // fastReboundRearPct
    {-0.6, 0.6, 0.01}, // toeFrontDeg
    {-0.6, 0.6, 0.01}, // toeRearDeg
    {-20, 0, 1},      // brakePowerPct
    {-50, 100, 5},    // engineBrakingPct
    {-2.6, 3.4, 0.1}, // steerRatioDelta
    {-60, 100, 10},   // bumpStopRateFrontPct
    {-60, 100, 10},   // bumpStopRateRearPct
    {-15, 20, 1},     // bumpStopRangeFrontMm
    {-15, 20, 1},     // bumpStopRangeRearMm
    {-80, 200, 10},   // diffPreloadNm
    {-3, 3, 1},       // brakeDuctFront
    {-3, 3, 1},       // brakeDuctRear
    {-50, 80, 1},     // fuelDeltaKg
    {-40, 60, 2},     // heaveSpringFrontPct
    {-40, 60, 2},     // heaveSpringRearPct
    {-15, 25, 1},     // heavePackerFrontMm
    {-15, 25, 1},     // heavePackerRearMm
    {0, 25, 1},       // cornerPackerFrontMm
    {0, 25, 1},       // cornerPackerRearMm
    {-40, 40, 5},     // heaveBumpFrontPct
    {-40, 40, 5},     // heaveBumpRearPct
    {-40, 40, 5},     // heaveFastBumpFrontPct
    {-40, 40, 5},     // heaveFastBumpRearPct
    {-40, 40, 5},     // heaveReboundFrontPct
    {-40, 40, 5},     // heaveReboundRearPct
    {-40, 40, 5},     // heaveFastReboundFrontPct
    {-40, 40, 5},     // heaveFastReboundRearPct
    {-2, 4, 1},       // radiatorTapeSteps
    {0, 1, 1},        // gearRatioSet
    {-1, 1, 1},       // tyreBlankets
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

void setUpAxle(AxleData& axle, const AxleData& base, const ChassisSetup& s, bool front) {
    const auto at = [&](F frontField, F rearField) { return s[front ? frontField : rearField]; };
    axle.springRate = base.springRate * pctScale(at(F::SpringFrontPct, F::SpringRearPct));
    // A bar comes off altogether (−100 %) only on a car whose data allows it
    axle.rollBar = base.rollBar *
                   pctScale(js::max(axle.allowNoArb ? kBarDetached : -50.0, at(F::ArbFrontPct, F::ArbRearPct)));
    axle.bumpStop.rate = base.bumpStop.rate * pctScale(at(F::BumpStopRateFrontPct, F::BumpStopRateRearPct));
    axle.bumpStop.gap =
        js::max(0.002, base.bumpStop.gap + at(F::BumpStopRangeFrontMm, F::BumpStopRangeRearMm) / 1000.0);
    axle.bumpStop.packers = base.bumpStop.packers + at(F::CornerPackerFrontMm, F::CornerPackerRearMm) / 1000.0;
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

CarData withChassis(const CarData& base, const ChassisSetup& s) {
    CarData car = base;
    setUpAxle(car.front, base.front, s, true);
    setUpAxle(car.rear, base.rear, s, false);
    car.brakes.most = base.brakes.most * pctScale(s[F::BrakePowerPct]);
    car.differential.preload = js::max(0.0, base.differential.preload + s[F::DiffPreloadNm]);
    car.aero.frontHeight = base.aero.frontHeight + s[F::RideHeightFrontMm] / 1000.0;
    car.aero.rearHeight = base.aero.rearHeight + s[F::RideHeightRearMm] / 1000.0;
    return car;
}

} // namespace lcd
