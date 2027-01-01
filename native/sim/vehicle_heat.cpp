#include "core/jsmath.hpp"
#include "sim/tyre_heat.hpp"
#include "sim/tyre_pressure.hpp"
#include "sim/tyre_wear.hpp"
#include "sim/vehicle_parts.hpp"
#include "sim/wet_tyre.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

// Heat and wear of tyres and brakes, worked out once a step

namespace lcd {

namespace {

/// To the road, when the tyre's data doesn't say (W/K)
constexpr double kToRoad = 30.0;
// Between strips of the tread's surface, and of the layers below (W/K)
constexpr double kAcrossSurface = 2.0;
constexpr double kAcrossCarcass = 10.0;
/// W/(m² K⁴)
constexpr double kStefanBoltzmann = 5.670374419e-8;
/// Times what spray cools a still rim by
constexpr double kSprayOnRim = 10.0;

// How fast a tread grains and blisters, and how fast the grains wear off
constexpr double kRoughening = 1e-6;
constexpr double kSmoothing = 5e-7;

const WetTraits& traitsOf(const Tyre& tyre) {
    static const WetTraits slick;
    return tyre.data.wet ? *tyre.data.wet : slick;
}

/// Evens out the strips of one layer. `share` is of the difference between two.
void even(Strips& layer, double share) {
    const double inner = share * (layer[0] - layer[1]);
    const double outer = share * (layer[1] - layer[2]);
    layer[0] -= inner;
    layer[1] += inner - outer;
    layer[2] += outer;
}

double fourth(double x) {
    return x * x * x * x;
}

} // namespace

/// What one tyre did in the step
struct Vehicle::TyreWork {
    double time = 0.0;
    double wetness = 0.0;
    /// Along the wheel (m/s, without sign)
    double speed = 0.0;
    /// Of the sliding tread (W), as far as it heats
    double sliding = 0.0;
    /// How much the wear has grown, as a mean of the strips
    double worn = 0.0;
};

// ---- New tyres

void Vehicle::resetTyres() {
    const BrakeData& brakes = car_.brakes;
    state_.drive.coolant = Drivetrain{}.coolant;
    state_.skidWear = {};
    const double discs =
        setup.coldStart && brakes.garageTemperature ? *brakes.garageTemperature : brakes.startTemperature;
    for (VehicleWheel& wheel : state_.wheels) {
        const Tyre& t = tyre(wheel);
        const TyrePressureData& pressure = t.data.pressure;
        const bool usual = usesBlankets(pressure);
        double start = pressure.coldTemperature;
        if (setup.blankets.value_or(usual))
            start = blanketTemperature(t.data);
        else if (pressure.blanketTemperature || usual)
            start = setup.coldStart ? surroundings.air : pressure.blanketTemperature.value_or(start);
        const Strips all{start, start, start};
        wheel.heat = {.surface = all,
                      .bulk = all,
                      .carcass = all,
                      .meanSurface = start,
                      .core = start,
                      .rim = start,
                      .gas = start};
        wheel.wear = TyreWear{};
        wheel.radiusLoss = 0.0;
        wheel.peakBraking = t.peakBraking;
        wheel.peakDriving = t.peakDriving;
        wheel.grip = 1.0;
        wheel.conditionGrip = 1.0;
        wheel.brakeLine = 0.0;
        wheel.discTorque = 0.0;
        wheel.disc = newBrakeDisc(brakes.kind, discs, wheel.disc.newThickness);
        wheel.coldPressure = usualColdPressure(t.data);
        wheel.pressure = hotPressure(wheel.coldPressure, pressure.coldTemperature, wheel.heat.gas,
                                     t.data.heat.rim.stretch);
    }
}

void Vehicle::setColdPressure(std::size_t index, double pressure) {
    if (outside_) {
        outside_->setColdPressure(*this, index, pressure);
        return;
    }
    VehicleWheel& wheel = state_.wheels.at(index);
    const TyreData& data = tyre(wheel).data;
    wheel.coldPressure = pressure;
    wheel.pressure =
        hotPressure(pressure, data.pressure.coldTemperature, wheel.heat.gas, data.heat.rim.stretch);
}

/// Good enough to keep when the car is placed anew
bool Vehicle::tyresAreSane() const {
    const auto finite = [](double x) { return std::isfinite(x); };
    const auto warm = [](double celsius) { return celsius > -100.0 && celsius < 1500.0; };
    const auto disc = [](double celsius) { return celsius > -100.0 && celsius < 2500.0; };
    return std::ranges::all_of(state_.wheels, [&](const VehicleWheel& w) {
        const TyreHeat& heat = w.heat;
        const TyreWear& wear = w.wear;
        return warm(heat.meanSurface) && warm(heat.meanFlash) && warm(heat.core) && warm(heat.rim) &&
               warm(heat.gas) && std::ranges::all_of(heat.surface, warm) &&
               std::ranges::all_of(heat.flash, warm) && std::ranges::all_of(heat.bulk, warm) &&
               std::ranges::all_of(heat.carcass, warm) && finite(wear.mean) &&
               std::ranges::all_of(wear.strips, finite) && std::ranges::all_of(wear.around, finite) &&
               std::ranges::all_of(wear.overheated, finite) && finite(wear.flatSpot) &&
               finite(wear.graining) && finite(wear.blistering) && finite(wear.dirt) && w.pressure > 0.0 &&
               w.pressure < 200.0 && finite(w.disc.thickness) && disc(w.disc.surface) && disc(w.disc.core) &&
               finite(w.disc.grip);
    });
}

// ---- Driving

void Vehicle::heat(double time) {
    const double speed = length(state_.velocity);
    for (std::size_t i = 0; i < state_.wheels.size(); i++) {
        VehicleWheel& wheel = state_.wheels[i];
        TyreWork work{.time = time, .wetness = wetnessUnder(i), .speed = std::abs(wheel.speedAlong)};
        work.sliding = (std::abs(wheel.forceAlong * wheel.sliding) +
                        std::abs(wheel.forceSideways * wheel.speedSideways)) *
                       wetHeat(traitsOf(tyre(wheel)), work.wetness);
        heatTyre(wheel, work);
        work.worn = wearTyre(wheel, work);
        grindFlat(wheel, work);
        roughenTyre(wheel, work, surroundings.marbles[i]);
        heatBrake(wheel, work, speed);
    }
}

/// From the sliding tread and the bending carcass, inwards to the air in the tyre and out to the road and
/// the air around
void Vehicle::heatTyre(VehicleWheel& wheel, const TyreWork& work) const {
    const Tyre& t = tyre(wheel);
    const TyreHeatData& data = t.data.heat;
    const TyrePressureData& pressures = t.data.pressure;
    TyreHeat& heat = wheel.heat;
    const double v = work.speed;
    const double size = t.size;
    const double load = wheel.load;
    const double wet = wetHeat(traitsOf(t), work.wetness);

    const double toRoad = data.toRoad.value_or(kToRoad) + wetRoadCooling(work.wetness, v);
    const double spray = wetAirCooling(work.wetness, v);
    double sliding = work.sliding;
    if (data.slidingHeatAtPeak)
        sliding =
            (load > 0.0 ? wheel.frictionY * load * js::hypot(wheel.sliding, wheel.speedSideways) : 0.0) * wet;
    sliding *= js::max(0.0, 1.0 - data.pressureHeat * (wheel.pressure / pressures.best - 1.0));
    // A soft tyre bends more
    const double bending =
        js::max(0.0, 1.0 + pressures.rollingGain * (pressures.best / js::max(1.0, wheel.pressure) - 1.0));
    const double rolling = data.rollingHeat * load * v * wet * bending;
    const double rollingSurface = data.rollingHeatSurface * load * v * wet * bending;

    const double surfaceCapacity = data.surfaceCapacity * size;
    const double bulkCapacity = t.bulkCapacity * size;
    const double carcassCapacity = data.carcassCapacity * size;
    const double toBulk = t.surfaceToBulk * size;
    const double toCarcass = t.bulkToCarcass * size;
    const double toGas = data.rim.carcassToGas * size;
    const double into = data.slidingHeat * sliding;
    const double inBulk = data.rollingHeatToBulk;
    const double best = 0.5 * (t.peakTemperatures[0] + t.peakTemperatures[1]);
    for (std::size_t i = 0; i < heat.surface.size(); i++) {
        const double share = wheel.stripLoads[i] * 3.0;
        const double surface = heat.surface[i];
        const double bulk = heat.bulk[i];
        const double carcass = heat.carcass[i];
        const double rolled = rolling * rollingHeatShare(inBulk * bulk + (1.0 - inBulk) * carcass, best);
        const double down = toBulk * (surface - bulk);
        const double further = toCarcass * (bulk - carcass);
        const double byAir =
            (data.surfaceCooling[0] + data.surfaceCooling[1] * v + data.surfaceCooling[2] * v * v) * size *
            (surface - surroundings.air);
        const double byRoad = load > 0.0 ? toRoad * size * share * (surface - surroundings.road) : 0.0;
        const double carcassByAir = (data.carcassCooling[0] + data.carcassCooling[1] * v + spray) * size *
                                    (carcass - surroundings.air);
        const double gas = toGas * (carcass - heat.gas);
        heat.surface[i] = surface + (((1.0 - data.slidingHeatToBulk) * into * share + rollingSurface * share -
                                      down - byAir - byRoad) /
                                     surfaceCapacity) *
                                        work.time;
        heat.bulk[i] =
            bulk + ((data.slidingHeatToBulk * into * share + inBulk * rolled * share + down - further) /
                    bulkCapacity) *
                       work.time;
        heat.carcass[i] =
            carcass +
            (((1.0 - inBulk) * rolled * share + further - carcassByAir - gas) / carcassCapacity) * work.time;
    }
    even(heat.surface, ((3.0 * kAcrossSurface) / surfaceCapacity) * work.time);
    even(heat.bulk, ((3.0 * kAcrossCarcass) / bulkCapacity) * work.time);
    even(heat.carcass, ((3.0 * kAcrossCarcass) / carcassCapacity) * work.time);

    const Strips& loads = wheel.stripLoads;
    heat.meanSurface = loads[0] * heat.surface[0] + loads[1] * heat.surface[1] + loads[2] * heat.surface[2];
    heat.meanFlash = stepFlash(heat.flash, {.loads = loads,
                                            .heat = into,
                                            .slip = wheel.slip,
                                            .speed = v,
                                            .wetness = work.wetness,
                                            .size = size,
                                            .step = work.time});
    const double carcass = (heat.carcass[0] + heat.carcass[1] + heat.carcass[2]) / 3.0;
    heat.core =
        ((bulkCapacity * (heat.bulk[0] + heat.bulk[1] + heat.bulk[2])) / 3.0 + carcassCapacity * carcass) /
        (bulkCapacity + carcassCapacity);
}

/// Returns how much, as a mean of the strips
double Vehicle::wearTyre(VehicleWheel& wheel, const TyreWork& work) const {
    const Tyre& t = tyre(wheel);
    const TyreHeat& heat = wheel.heat;
    TyreWear& wear = wheel.wear;
    double rate = work.sliding * 1.4e-8 + wheel.load * work.speed * 2.5e-10;
    if (t.wearGrip) {
        const TyreWearData& data = *t.data.wear;
        const double byLoad =
            data.byLoad ? wheel.load / data.referenceLoad.value_or(t.data.force.referenceLoad) : 1.0;
        rate = wheel.load > 0.0
                   ? (js::hypot(wheel.sliding, wheel.speedSideways) * byLoad) / (1000.0 * t.wornOutAt)
                   : 0.0;
    }
    const double all = rate * work.time * realism.tyreWear * wetWear(traitsOf(t), work.wetness);
    const double best = 0.5 * (t.peakTemperatures[0] + t.peakTemperatures[1]);
    const double ofSurface = t.brush ? kSurfaceShareOfGrip : 1.0;
    double mean = 0.0;
    for (std::size_t i = 0; i < wear.strips.size(); i++) {
        const double warmth = heat.bulk[i] + ofSurface * (heat.surface[i] + heat.flash[i] - heat.bulk[i]);
        const double more = all * 3.0 * wheel.stripLoads[i] * wearAtTemperature(warmth, best);
        wear.strips[i] = js::min(1.0, wear.strips[i] + more);
        wear.wornGrip[i] =
            t.wearGrip ? t.wearGrip->at(wear.strips[i] * t.wornOutAt) : wornGrip(wear.strips[i]);
        mean += more / 3.0;
    }
    wear.mean = (wear.strips[0] + wear.strips[1] + wear.strips[2]) / 3.0;

    if (racing && realism.tyreWear > 0.0) {
        const double hottest = t.peakTemperatures[1];
        for (std::size_t i = 0; i < wear.strips.size(); i++) {
            const double warmth = heat.bulk[i] + ofSurface * (heat.surface[i] - heat.bulk[i]);
            if (!(warmth > hottest))
                continue;
            wear.overheated[i] += (warmth - hottest) * work.time;
            wear.overheatedGrip[i] = heatHistoryGrip(wear.overheated[i], t.data.heat.heatHistory);
        }
    }
    return mean;
}

/// A wheel that hardly turns wears where it stands
void Vehicle::grindFlat(VehicleWheel& wheel, const TyreWork& work) const {
    std::array<float, 16>& around = wheel.wear.around;
    constexpr auto kCount = static_cast<int>(std::tuple_size_v<std::array<float, 16>>);
    const auto wearAt = [&](int at, double more) {
        float& worn = around[static_cast<std::size_t>((at + kCount) % kCount)];
        worn = static_cast<float>(js::min(1.0, worn + more));
    };
    const double rolling = std::abs(wheel.spin * wheel.rollingRadius);
    const double turning = 0.35 * work.speed;
    if (work.speed > 4.0 && rolling < turning) {
        const double more =
            work.worn * (1.0 + 11.0 * ((turning - rolling) / turning)) * tyre(wheel).data.flatSpotSoftness;
        const int here =
            static_cast<int>(std::floor((wheel.rotation / (2.0 * std::numbers::pi)) * kCount)) % kCount;
        wearAt(here, more * 0.6);
        wearAt(here - 1, more * 0.2);
        wearAt(here + 1, more * 0.2);
    } else {
        for (int i = 0; i < kCount; i++)
            wearAt(i, work.worn);
    }
    const auto [least, most] = std::ranges::minmax(around);
    wheel.wear.flatSpot =
        js::min(1.0, js::max(0.0, (static_cast<double>(most) - static_cast<double>(least)) * 18.0));
}

/// Grains, blisters and dirt
void Vehicle::roughenTyre(VehicleWheel& wheel, const TyreWork& work, double marbles) const {
    const Tyre& t = tyre(wheel);
    TyreWear& wear = wheel.wear;
    const double core = wheel.heat.core;
    if (t.brush) {
        const std::optional<TyreHeatData::Tread>& tread = t.data.heat.tread;
        if (tread && work.speed > 2.0 && wheel.load > 0.0) {
            const double done = wheel.ground.grip * work.speed * realism.tyreWear * work.time;
            const double slip = js::min(2.0, wheel.slip);
            const auto [low, high] = t.peakTemperatures;
            if (core < low)
                wear.graining += js::pow(slip, tread->grainExponent) * done * tread->grainGain *
                                 (low - core) * kRoughening;
            const double wornOff = tread->wearsOffSliding ? js::pow(slip, tread->grainExponent) * done : done;
            wear.graining = std::clamp(wear.graining - wornOff * tread->grainGain * kSmoothing, 0.0, 1.0);
            if (core > high)
                wear.blistering =
                    js::min(1.0, wear.blistering + js::pow(slip, tread->blisterExponent) * done *
                                                       tread->blisterGain * (core - high) * kRoughening);
        }
    } else {
        if (core < t.grainsBelow && wheel.heat.meanSurface - core > 10.0 && work.sliding > 6000.0)
            wear.graining =
                js::min(1.0, wear.graining + (work.sliding / 100000.0) * ((t.grainsBelow - core) / 30.0) *
                                                 0.25 * work.time);
        else if (core >= t.grainsBelow && core <= t.healsTo && wheel.load > 500.0 && work.sliding < 25000.0)
            wear.graining = js::max(0.0, wear.graining - 0.035 * work.time);
        if (core > t.blistersAbove)
            wear.blistering = js::min(1.0, wear.blistering + (core - t.blistersAbove) * 0.0035 * work.time);
    }
    wear.dirt = treadDirt(wear.dirt, wheel.ground.surface, work.speed, work.time, marbles);
}

/// The disc, and the rim and air in the tyre, which it warms
void Vehicle::heatBrake(VehicleWheel& wheel, const TyreWork& work, double speed) const {
    const BrakeData& brakes = car_.brakes;
    BrakeDisc& disc = wheel.disc;
    stepBrakeDisc(
        disc, brakes.kind,
        {.torque = wheel.discTorque,
         .spin = std::abs(wheel.spin),
         .speed = speed,
         .air = surroundings.air,
         .cooling = brakes.ducts * (wheel.front ? setup.frontDucts : setup.rearDucts * brakes.rearDucts),
         .wetness = js::min(1.0, work.wetness + 0.5 * surroundings.spray),
         .step = work.time});

    const Tyre& t = tyre(wheel);
    const RimData& rim = t.data.heat.rim;
    TyreHeat& heat = wheel.heat;
    const double fromDisc = kStefanBoltzmann * rim.discEmissivity * rim.discArea *
                                (fourth(disc.surface + kKelvin) - fourth(heat.rim + kKelvin)) +
                            (rim.discToRim[0] + rim.discToRim[1] * speed) * (disc.core - heat.rim);
    const double toAir =
        rim.rimToAir[0] + rim.rimToAir[1] * speed + kSprayOnRim * wetRimCooling(work.wetness, work.speed);
    heat.rim += ((fromDisc - toAir * (heat.rim - surroundings.air) - rim.rimToGas * (heat.rim - heat.gas)) /
                 rim.rimHeatCapacity) *
                work.time;
    const double carcass = (heat.carcass[0] + heat.carcass[1] + heat.carcass[2]) / 3.0;
    const double toGas = rim.carcassToGas * t.size;
    const double share = work.time / rim.gasHeatCapacity;
    heat.gas = (heat.gas + share * (toGas * carcass + rim.rimToGas * heat.rim)) /
               (1.0 + share * (toGas + rim.rimToGas));
    wheel.pressure = hotPressure(wheel.coldPressure, t.data.pressure.coldTemperature, heat.gas, rim.stretch);
}

} // namespace lcd
