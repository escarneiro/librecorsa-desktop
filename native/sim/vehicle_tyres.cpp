#include "core/jsmath.hpp"
#include "sim/steering_torque.hpp"
#include "sim/tyre_heat.hpp"
#include "sim/tyre_pressure.hpp"
#include "sim/tyre_wear.hpp"
#include "sim/vehicle_parts.hpp"
#include "sim/wet_tyre.hpp"

#include <cmath>

// The tyres' forces, and what they do to the steering

namespace lcd {

namespace {

/// Faster, a tyre whose data says how it grows with spin grows no more (rad/s)
constexpr double kMostGrowingSpin = 350.0;
/// Of the slip of a tyre in the air (s)
constexpr double kAirLag = 0.019;
/// Of a front wheel giving way to its side force (s)
constexpr double kFlexLag = 0.015;

// Below this speed (m/s) tyres also damp their sliding, by this much for each m/s, or a car at rest would
// rock on them
constexpr double kSlow = 4.0;
constexpr double kSlowDamping = 0.3;
/// Where the push of a leaning tyre is all there (m/s)
constexpr double kFullLean = 3.0;
/// Of a leaning tyre at the most (rad): past a right angle its tangent would change sides
constexpr double kMostSlipAngle = 1.5;

/// A hit on a kerb pushes the wheel back by this share of it
constexpr double kKerbPush = 0.35;

double clamped(double x, double low, double high) {
    return x < low ? low : x > high ? high : x;
}

const WetTraits& traitsOf(const Tyre& tyre) {
    static const WetTraits slick;
    return tyre.data.wet ? *tyre.data.wet : slick;
}

} // namespace

double Vehicle::waterUnder(std::size_t wheel) const {
    for (const double water : surroundings.waterUnder)
        if (water > 0.0)
            return surroundings.waterUnder[wheel];
    return surroundings.water;
}

double Vehicle::wetnessUnder(std::size_t wheel) const {
    for (const double water : surroundings.waterUnder)
        if (water > 0.0)
            return surroundings.waterUnder[wheel] > 0.0 ? wetness(surroundings.waterUnder[wheel]) : 0.0;
    return surroundings.water > 0.0 ? wetness(surroundings.water) : surroundings.wetness;
}

double Vehicle::tyreRate(const VehicleWheel& wheel) const {
    const Tyre& t = tyre(wheel);
    return t.springRate.at(wheel.pressure) * t.data.size.springScale * t.warmStiffness(wheel.heat.core);
}

/// The load on the road, from how far it presses the tyre in
void Vehicle::pressTyre(VehicleWheel& wheel, Footing& on, double time) {
    const Tyre& t = tyre(wheel);
    const TyreSize& size = t.data.size;
    on.radius =
        size.radius + size.growthPerSpin.value_or(0.0) * js::min(std::abs(wheel.spin), kMostGrowingSpin);
    const double belt = size.growthPerSpin ? 0.0 : beltGrowth(wheel.spin);
    RadiusLoss flat;
    if (wheel.wear.flatSpot > kLeastFlatSpot)
        flat = radiusLoss({.severity = wheel.wear.flatSpot,
                           .wear = wheel.wear.around,
                           .rotation = wheel.rotation,
                           .spin = wheel.spin},
                          on.radius, wheel.patchHalfLength);
    wheel.radiusLoss = flat.size;
    const double radius = on.radius - flat.size;
    wheel.tyreRate = tyreRate(wheel);

    const GroundHit& ground = wheel.ground;
    double load = 0.0;
    double pressed = 0.0;
    if (wheel.grounded) {
        const RoadBump bump = roadBump({wheel.mountPlace.x, wheel.mountPlace.z}, wheel.patchHalfLength,
                                       ground.surface == Surface::PitLane ? nullptr : roughness_);
        const double rising = bump.slopeX * wheel.mountSpeed.x + bump.slopeZ * wheel.mountSpeed.z;
        pressed = radius - (wheel.hubHeight - ground.height - bump.height) * ground.normal.y;
        const double leaving = wheel.mountSpeed.x * ground.normal.x +
                               (wheel.hubSpeed - rising) * ground.normal.y +
                               wheel.mountSpeed.z * ground.normal.z + flat.rate;
        if (pressed > 0.0)
            load = js::max(0.0, wheel.tyreRate * pressed - t.data.force.verticalDamping * leaving);
    }
    wheel.load = load;
    stepKerbHits(wheel.kerb, load, wheel.grounded, restingLoad(wheel.front), time);
    wheel.deflection = js::max(0.0, pressed);
    wheel.loadedRadius = radius - wheel.deflection + belt * 0.25;
    wheel.rollingRadius = js::max(kLeastRadius, radius - wheel.deflection / 3.0);
}

/// Where the wheel points, leans and goes
void Vehicle::pointWheel(VehicleWheel& wheel, Footing& on, double time) {
    const AxleData& data = axle(wheel);
    const double perNewton = (car_.chassis.steeringFlex * kRadians) / 1000.0;
    if (wheel.front && perNewton > 0.0) {
        const double target = -perNewton * wheel.forceSideways;
        wheel.steeringFlex += (target - wheel.steeringFlex) * js::min(1.0, time / kFlexLag);
        wheel.steer += wheel.steeringFlex;
    }
    stepFlex(wheel.flex, data.flex, wheel.left, wheel.forceAlong, wheel.forceSideways, time);
    if (!wheel.front)
        wheel.steer += wheel.flex.steer;

    on.normal = wheel.ground.normal;
    const Vector3 forward = axes_.forward * js::cos(wheel.steer) + axes_.left * js::sin(wheel.steer);
    on.forward = normalized(forward + on.normal * -dot(forward, on.normal));
    on.left = cross(on.normal, on.forward);
    on.patch = {wheel.mountPlace.x, wheel.grounded ? wheel.ground.height : wheel.hubHeight - on.radius,
                wheel.mountPlace.z};
    const Vector3 speed = cross(state_.turning, on.patch - state_.position) + state_.velocity;
    wheel.speedAlong = dot(speed, on.forward);
    wheel.speedSideways = dot(speed, on.left);
    const double lean = js::asin(clamped(dot(axes_.up, on.left), -1.0, 1.0)) - axleTwist(wheel.front);
    wheel.camber =
        (wheel.left ? 1.0 : -1.0) * (data.camber * kRadians + on.stance.camber) + lean + wheel.flex.camber;
    wheel.sliding = wheel.spin * wheel.rollingRadius - wheel.speedAlong;
}

/// The tyre has to roll a little before its force follows
void Vehicle::slipTyre(VehicleWheel& wheel, const Footing& on, double time) const {
    if (wheel.load > 0.0) {
        const Tyre& t = tyre(wheel);
        const double reference = t.data.force.referenceLoad;
        double along;
        double sideways;
        if (t.brush) {
            along = sideways = brushRelaxation(*t.brush, wheel.load, wheel.slip) *
                               wetRelaxation(reference, reference, on.wetness);
        } else {
            along = t.data.force.relaxationX * wetRelaxation(wheel.load, reference, on.wetness);
            sideways = t.data.force.relaxationY * t.stiffness(wheel.load) *
                       wetRelaxation(reference, reference, on.wetness);
        }
        const double speed = std::abs(wheel.speedAlong);
        wheel.slipRatio = (wheel.slipRatio + (time * wheel.sliding) / along) / (1.0 + (time * speed) / along);
        wheel.sideSlip =
            (wheel.sideSlip + (time * wheel.speedSideways) / sideways) / (1.0 + (time * speed) / sideways);
        wheel.slipRatio = clamped(wheel.slipRatio, -5.0, 5.0);
        wheel.sideSlip = clamped(wheel.sideSlip, -5.0, 5.0);
    } else {
        const double left = js::exp(-time / kAirLag);
        wheel.slipRatio *= left;
        wheel.sideSlip *= left;
    }
    wheel.slipAngle = js::atan(wheel.sideSlip);
}

/// The most that the tyre can push, for each newton of load
Vehicle::Friction Vehicle::frictionOf(VehicleWheel& wheel, const Footing& on, std::size_t index) {
    const Tyre& t = tyre(wheel);
    const TyreData& data = t.data;
    const TyreHeat& heat = wheel.heat;
    const TyreWear& wear = wheel.wear;
    const double inward = wheel.left ? -1.0 : 1.0;
    StripLoadInput across{.camber = inward * wheel.camber,
                          .pressure = wheel.pressure,
                          .bestPressure = data.pressure.best,
                          .crown = data.heat.pressureCrown,
                          .growth = beltGrowth(wheel.spin),
                          .sideways = (inward * wheel.forceSideways) / js::max(500.0, wheel.load)};
    if (data.heat.camberShift)
        across.camberShift = *data.heat.camberShift;
    const Strips& loads = wheel.stripLoads = stripLoads(across);

    const double ofSurface = t.brush ? kSurfaceShareOfGrip : 1.0;
    Strips warm{};
    for (std::size_t i = 0; i < warm.size(); i++)
        warm[i] = t.grip.at(heat.bulk[i] + ofSurface * (heat.surface[i] - heat.bulk[i]));
    const double warmth = loads[0] * warm[0] + loads[1] * warm[1] + loads[2] * warm[2];
    const double cooked =
        overheatedGrip(heat.surface, heat.flash, heat.bulk, loads, t.peakTemperatures[1], t.overheating);
    const double heatGrip = 1.0 - (1.0 - warmth * cooked) * realism.tyreHeat;
    wheel.heatGrip = heatGrip;
    const double pressureGrip = t.pressureGrip(wheel.pressure);

    const double treadGrip = t.brush ? 1.0 / (1.0 + 0.2 * wear.blistering)
                                     : (1.0 - 0.08 * wear.graining) * (1.0 - 0.12 * wear.blistering);
    const double lifeGrip = loads[0] * wear.wornGrip[0] * wear.overheatedGrip[0] +
                            loads[1] * wear.wornGrip[1] * wear.overheatedGrip[1] +
                            loads[2] * wear.wornGrip[2] * wear.overheatedGrip[2];
    const double condition = lifeGrip * treadGrip * (1.0 - 0.18 * wear.dirt) * (1.0 - 0.05 * wear.flatSpot);
    wheel.conditionGrip = heatGrip * pressureGrip * condition;

    const WetTraits& traits = traitsOf(t);
    const double speed = std::abs(wheel.speedAlong);
    const double slidingSpeed = js::hypot(wheel.sliding, wheel.speedSideways);
    const double wet = on.water > 0.0
                           ? wetGrip(traits, on.water, speed, realism.wet, wear.mean) *
                                 wetSurfaceGrip(wheel.ground.traits.wetGrip, on.wetness, realism.wet)
                           : 1.0;
    const double wetRubber =
        on.wetness > 0.0 ? wetRubberGrip(traits, heat.meanSurface, slidingSpeed, wheel.load, on.wetness)
                         : 1.0;
    const double base = heatGrip * wetRubber * pressureGrip * condition * wheel.ground.grip *
                        surroundings.roadGrip[index] * wet * damage.grip[index];

    const TyreCamberData& camber = data.camber;
    const double into = wheel.camber * (wheel.sideSlip > 0.0 ? -1.0 : 1.0);
    const double leaning =
        t.camberGrip ? clamped(t.camberGrip->at(-into * kDegrees), 0.6, 1.1)
                     : clamped(1.0 + camber.gripYLinear * into + camber.gripYSquare * into * into, 0.7, 1.1);
    const double size = std::abs(wheel.camber);
    const double leaningAlong =
        clamped(1.0 + camber.gripXLinear * size + camber.gripXSquare * size * size, 0.7, 1.1);
    const double strips = stripLoadGrip(loads, warm, warmth);
    const double braking = wheel.slipRatio < 0.0 ? 1.0 + data.force.brakingGain : 1.0;
    return {.x = t.frictionAlong(wheel.load) * braking * base * leaningAlong * strips,
            .y = t.frictionSideways(wheel.load) * base * leaning * strips,
            .base = base};
}

void Vehicle::gripTyre(VehicleWheel& wheel, Footing& on, std::size_t index, double time) {
    if (!(wheel.load > 0.0)) {
        wheel.slip = 0.0;
        wheel.gripUsed = 0.0;
        wheel.patchHalfLength = 0.0;
        wheel.corneringStiffness = 0.0;
        wheel.aligning = 0.0;
        wheel.aligningAtRack = 0.0;
        wheel.twisting = 0.0;
        wheel.twistingAtRack = 0.0;
        wheel.twist = 0.0;
        wheel.tipping = 0.0;
        return;
    }
    const Tyre& t = tyre(wheel);
    const TyreData& data = t.data;
    const double load = wheel.load;
    const double speed = std::abs(wheel.speedAlong);
    auto [frictionX, frictionY, base] = frictionOf(wheel, on, index);

    double along;
    double sideways;
    double peak;
    Stiffness stiffness;
    if (t.brush) {
        const BrushTyre& brush = *t.brush;
        peak = brushPeakSlip(brush, load, base, wheel.pressure / data.pressure.best) *
               (1.0 + wheel.wear.graining);
        const double byCamber = js::sin(wheel.camber) * data.camber.thrust * js::min(1.0, speed / kFullLean);
        const double sideSlip =
            js::tan(clamped(js::atan(wheel.sideSlip) - byCamber, -kMostSlipAngle, kMostSlipAngle));
        const BrushForces shares = brushForces(brush, wheel.slipRatio, sideSlip, peak);
        wheel.slip = shares.slip;
        const double atSpeed =
            brushSpeedGrip(brush, js::hypot(wheel.sliding, wheel.speedSideways), shares.slip);
        frictionY *= atSpeed;
        frictionX *= atSpeed;
        along = frictionX * load * shares.x;
        sideways = -frictionY * load * shares.y;
        stiffness = {.y = frictionY * load * brushStiffness(brush, peak),
                     .x = frictionX * load * brushStiffness(brush, peak / brush.stiffnessRatio)};
        wheel.corneringStiffness = stiffness.y;
        wheel.peakBraking = brushPeakBraking(brush, peak);
        wheel.peakDriving = brushPeakDriving(brush, peak);
    } else {
        peak = t.peakSlipAt(load) / t.warmStiffness(wheel.heat.core);
        const double camber = clamped(wheel.camber, -t.largestCamber, t.largestCamber);
        const double byCamber = data.camber.thrust * (data.camber.thrustLinear * camber -
                                                      data.camber.thrustCubic * camber * camber * camber);
        const double slope = t.magicB * t.magicC;
        const double sideSlip = wheel.sideSlip - (byCamber * peak) / js::max(1e-3, frictionY * slope);
        const double peakRatio = data.force.peakSlipRatio;
        const Tyre::Forces shares = t.magicForces(wheel.slipRatio / peakRatio, sideSlip / peak);
        along = frictionX * load * shares.x;
        sideways = -frictionY * load * shares.y;
        wheel.slip = js::hypot(shares.slipX, shares.slipY);
        stiffness = {.y = (frictionY * load * slope) / t.peakSlip,
                     .x = (frictionX * load * slope) / peakRatio};
        wheel.corneringStiffness = (frictionY * load * slope) / peak;
        wheel.peakBraking = peakRatio;
        wheel.peakDriving = peakRatio;
    }
    wheel.frictionY = frictionY;
    wheel.frictionX = frictionX;
    wheel.grip = base;
    wheel.peakSlipAngle = js::atan(peak);

    const double mostX = frictionX * load;
    const double mostY = frictionY * load;
    const double perMostX = mostX > 0.0 ? 1.0 / mostX : 0.0;
    const double perMostY = mostY > 0.0 ? 1.0 / mostY : 0.0;
    const double bySlip = js::hypot(along * perMostX, sideways * perMostY);
    const double slow = js::max(0.0, 1.0 - speed / kSlow);
    double used = bySlip;
    if (slow > 0.0) {
        along += slow * kSlowDamping * frictionX * load * wheel.sliding;
        sideways -= slow * kSlowDamping * frictionY * load * wheel.speedSideways;
        const double limit = js::max(1.0, bySlip);
        used = js::hypot(along * perMostX, sideways * perMostY);
        if (used > limit) {
            along *= limit / used;
            sideways *= limit / used;
        }
    }
    wheel.gripUsed = js::min(used, 1.0);

    const double wet = on.water > 0.0 ? wetTrail(traitsOf(t), on.water, speed, wheel.wear.mean) : 1.0;
    wheel.patchHalfLength = patchHalfLength(on.radius, wheel.deflection);
    const double trail =
        data.force.trailShare ? wheel.patchHalfLength * *data.force.trailShare : wheel.patchHalfLength / 3.0;
    wheel.aligning = -sideways * trail * wet * js::max(0.0, 1.0 - wheel.slip);
    wheel.aligningAtRack = -sideways * trail * wet * steeringTrail(wheel.slip);
    wheel.tipping = tippingMoment({.load = load,
                                   .sideForce = sideways,
                                   .width = data.size.width,
                                   .inward = wheel.left ? -1.0 : 1.0,
                                   .strips = wheel.stripLoads,
                                   .corneringStiffness = stiffness.y,
                                   .relaxation = t.brush ? brushRelaxation(*t.brush, load, 0.0)
                                                         : data.force.relaxationY * t.stiffness(load)});
    twistTyre(wheel, on, stiffness, time);

    on.along = along;
    on.sideways = sideways;
    if (on.water > 0.0 && wheel.speedAlong > 0.5)
        on.waterDrag = waterDrag(on.water, speed, data.size.width, load);
}

/// The contact patch twists as the wheel turns on it, until the car rolls
void Vehicle::twistTyre(VehicleWheel& wheel, const Footing& on, Stiffness stiffness, double time) const {
    const TyreData& data = tyre(wheel).data;
    const double halfLength = wheel.patchHalfLength;
    const double halfWidth = kHalfTreadShare * data.size.width;
    const double rate = twistStiffness({.corneringStiffness = stiffness.y,
                                        .slipStiffness = stiffness.x,
                                        .relaxationY = data.force.relaxationY,
                                        .relaxationX = data.force.relaxationX,
                                        .halfLength = halfLength,
                                        .halfWidth = halfWidth});
    const double most = rate > 0.0 ? (0.5 * (wheel.frictionX + wheel.frictionY) * wheel.load *
                                      spinFrictionArm(halfLength, halfWidth)) /
                                         rate
                                   : 0.0;
    const double speed = std::abs(wheel.speedAlong);
    const double byItself = std::isfinite(wheel.ownSteer) ? wheel.steer - on.asked - wheel.ownSteer : 0.0;
    const double turning =
        (wheel.front ? askedRate_ : 0.0) + byItself / time + dot(state_.turning, on.normal);
    wheel.twist = stepTwist(wheel.twist, turning * time, speed * time, halfLength, most);
    const double twisting = turning - (speed / js::max(1e-3, halfLength)) * wheel.twist;
    const double mostTorque = rate * most;
    const auto torque = [&](double damping) {
        return -clamped(rate * (wheel.twist + damping * twisting), -mostTorque, mostTorque);
    };
    wheel.twisting = torque(kTwistDamping);
    // The damping keeps a parked car's steering wheel still, but would make it kick on a car that rolls
    const double slow = js::max(0.0, 1.0 - speed / kSlow);
    wheel.twistingAtRack =
        slow > 0.0 ? torque(slow * kTwistDamping) : -clamped(rate * wheel.twist, -mostTorque, mostTorque);
}

double Vehicle::steeringTorque(VehicleWheel& wheel, const Footing& on) const {
    const WheelStance& stance = on.stance;
    KingpinLoads loads{.left = axes_.left,
                       .up = axes_.up,
                       .forward = axes_.forward,
                       .normal = on.normal,
                       .wheelForward = on.forward,
                       .wheelLeft = on.left,
                       .leftWheel = wheel.left,
                       .steer = wheel.steer,
                       .radius = wheel.loadedRadius,
                       .inclination = stance.inclination,
                       .caster = stance.caster,
                       .trail = stance.trail,
                       .scrub = stance.scrub,
                       .along = on.along,
                       .sideways = on.sideways,
                       .load = wheel.load,
                       .aligning = wheel.aligningAtRack + wheel.twistingAtRack,
                       .tipping = wheel.tipping};
    const double byTyre = kingpinMoment(loads);

    const AxleData& data = axle(wheel);
    const double leaning = (wheel.left ? 1.0 : -1.0) * data.camberGain * kRadians * wheel.travelSpeed;
    const double rolling = dot(state_.turning, on.forward) - leaning;
    wheel.gyro = -data.wheelInertia * wheel.spin * rolling;

    double byKerb = 0.0;
    if (wheel.kerb.hit != 0.0) {
        loads.along = -kKerbPush * wheel.kerb.hit;
        loads.sideways = loads.load = loads.aligning = loads.tipping = 0.0;
        byKerb = kingpinMoment(loads);
    }
    double byFlatSpot = 0.0;
    if (wheel.wear.flatSpot > kLeastFlatSpot && wheel.grounded && wheel.load > 0.0)
        byFlatSpot = kFlatSpotShakeShare * flatSpotShake({.severity = wheel.wear.flatSpot,
                                                          .wear = wheel.wear.around,
                                                          .rotation = wheel.rotation,
                                                          .spin = wheel.spin},
                                                         restingLoad(wheel.front));
    return (byTyre + byFlatSpot + wheel.gyro + byKerb) * stance.steeringLeverage;
}

} // namespace lcd
