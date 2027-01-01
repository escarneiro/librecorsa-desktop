#include "sim/drive_state.hpp"

#include "core/jsmath.hpp"
#include "sim/vehicle_parts.hpp"

namespace lcd {

namespace {

constexpr Vector3 kUp{0.0, 1.0, 0.0};

/// As the web's F12026CarSim.syncPose has its tyres
/// @param pose where the car is
TyreStand standOf(const Vehicle& vehicle, const VehicleWheel& wheel, const CarPose& pose) {
    const TyreData& tyre = vehicle.tyre(wheel.front).data;
    const double radius = tyre.size.radius;
    const double up = js::max(0.5, rotated(kUp, pose.orientation).y);
    const double level = (rotated({wheel.mount.x, 0.0, wheel.mount.z}, pose.orientation) + pose.position).y;
    const bool stands =
        wheel.grounded && (wheel.hubHeight - wheel.ground.height) * wheel.ground.normal.y < radius;
    const double bottom = stands ? wheel.ground.height : wheel.hubHeight - radius;
    // A sliding tyre is pulled no farther
    const double held = 1.0 / js::max(1.0, wheel.slip);
    return {.hub = {wheel.mount.x, (wheel.hubHeight - level) / up, wheel.mount.z},
            .hubSpeed = (wheel.hubSpeed - pose.velocity.y) / up,
            .foot = {wheel.mount.x, (bottom - level) / up, wheel.mount.z},
            .radius =
                (wheel.loadedRadius > 0.0 ? wheel.loadedRadius : radius) + js::max(0.0, wheel.deflection),
            .pressed = wheel.deflection,
            .onRoad = wheel.deflection > 0.0,
            .pulledAlong = wheel.slipRatio * tyre.force.relaxationX * held,
            .pulledSideways = wheel.sideSlip * tyre.force.relaxationY * held,
            .spinSpeed = wheel.spin};
}

} // namespace

namespace {

std::optional<BoostReading> boostOf(const DrivenCar& car) {
    const Vehicle& vehicle = car.vehicle();
    const std::optional<HybridData>& hybrid = vehicle.car().hybrid;
    if (!hybrid || !hybrid->formula)
        return std::nullopt;
    const Drivetrain& drive = vehicle.state().drive;
    BoostReading out{.pushes = car.pushes(), .of2026 = hybrid->formula->of2026};
    if (!out.of2026) {
        if (const double most = hybrid->formula->lapDrive; most > 0.0 && std::isfinite(most))
            out.toGive = js::max(0.0, js::min(most - drive.lapDriven, drive.battery));
        return out;
    }
    out.boosts = car.boosts();
    out.lowGrip = car.lowGrip();
    out.toGive = drive.battery;
    out.lapCharge = vehicle.lapCharge();
    out.toCharge = js::max(0.0, *out.lapCharge - drive.lapCharged);
    using Overtake = BoostReading::Overtake;
    const std::optional<FlapData>& flaps = vehicle.car().aero.flaps;
    if (out.lowGrip)
        out.overtake = Overtake::LowGrip;
    else if (flaps && flaps->onStraights && car.raceAids.racing)
        out.overtake = car.overtakes()                              ? Overtake::On
                       : car.overtakesByItself()                    ? Overtake::ByItself
                       : car.overtakeMode().mayBeUsed(car.raceAids) ? Overtake::Available
                                                                    : Overtake::Locked;
    return out;
}

} // namespace

DriveState stateOf(const DrivenCar& car) {
    const Vehicle& vehicle = car.vehicle();
    const VehicleState& from = vehicle.state();
    DriveState out;
    out.place = car.place();
    out.times = car.times();
    out.compound = car.compound();
    out.pose.position = out.place.position;
    out.pose.orientation = from.orientation;
    out.pose.velocity = from.velocity;
    for (std::size_t i = 0; i < kWheels; i++) {
        const VehicleWheel& wheel = from.wheels[i];
        out.pose.wheels[i] = {.hubHeight = wheel.hubHeight,
                              .steer = wheel.steer,
                              .spin = wheel.rotation,
                              .road = wheel.ground.height,
                              .stand = standOf(vehicle, wheel, out.pose)};
        out.wheelSpeeds[i] = wheel.spin;
        out.slips[i] = {.load = js::round(wheel.load),
                        .angle = (wheel.slipAngle * kDegrees) / kDegrees,
                        .combined = wheel.slip,
                        .ratio = wheel.slipRatio,
                        .onRoad = true};
        out.travels[i] = js::round(wheel.travel * 100000.0) / 100.0;
        out.travelSpeeds[i] = wheel.travelSpeed;
        out.surfaces[i] = wheel.ground.surface;
        out.wheelPlaces[i] = wheel.mountPlace;
        out.slides[i] = {.load = wheel.load,
                         .slip = wheel.slip,
                         .speed = js::hypot(wheel.sliding, wheel.speedSideways),
                         .locked = lockedShare(wheel.sliding, wheel.speedAlong)};
        out.chassis.stopGaps[i] = wheel.stopGap;
        out.chassis.gripUsed[i] = wheel.gripUsed;
        // As the web's F12026CarSim telemetry
        TyreReading& tyre = out.tyres[i];
        const auto thousandths = [](double x) { return js::round(x * 1000.0) / 1000.0; };
        tyre.temp = js::round(0.6 * wheel.heat.meanSurface + 0.4 * wheel.heat.core);
        const Strips& bands = wheel.heat.surface;
        tyre.bands = wheel.left ? std::array{js::round(bands[2]), js::round(bands[1]), js::round(bands[0])}
                                : std::array{js::round(bands[0]), js::round(bands[1]), js::round(bands[2])};
        const Strips& worn = wheel.wear.strips;
        tyre.wearPct = js::round(js::max(js::max(worn[0], worn[1]), worn[2]) * 100.0);
        for (std::size_t strip = 0; strip < worn.size(); strip++)
            tyre.wears[strip] = js::round(worn[wheel.left ? worn.size() - 1 - strip : strip] * 100.0);
        tyre.flatSpot = thousandths(wheel.wear.flatSpot);
        tyre.graining = thousandths(wheel.wear.graining);
        tyre.blistering = thousandths(wheel.wear.blistering);
        tyre.dirt = thousandths(wheel.wear.dirt);
        tyre.psi = js::round(wheel.pressure * 10.0) / 10.0;
        tyre.bestPsi = vehicle.tyre(wheel.front).data.pressure.best;
        tyre.brake = js::round(wheel.disc.surface);
        tyre.brakeCore = js::round(wheel.disc.core);
        tyre.padGrip = thousandths(wheel.disc.grip);
    }
    out.tyreWindow = vehicle.tyre(true).data.heat.best;
    out.throttle = vehicle.lastInput().throttle;
    out.brake = vehicle.lastInput().brake;
    out.pedals = car.pedals();
    out.placed = vehicle.placedSinceStep();
    out.putBack = car.lostNow();
    out.wheelBrakes = vehicle.lastInput().brakes;
    out.stalled = from.drive.stall.stalled;
    out.steeringTorque = -(car.lostNow() ? from.steering.settled : vehicle.frameSteering());
    const AirForces& air = from.air;
    out.chassis.height = 0.5 * (air.frontHeight + air.rearHeight);
    out.chassis.frontHeight = air.frontHeight;
    out.chassis.rearHeight = air.rearHeight;
    out.chassis.balance = air.downforce > 1.0 ? 100.0 * air.frontDownforce / air.downforce : 0.0;
    out.chassis.downforce = air.downforce;
    out.chassis.locking = from.drive.locking;
    out.chassis.wall = from.walls.now;
    const auto [left, right] = vehicle.driven();
    out.shaftSpeed = 0.5 * (from.wheels[left].spin + from.wheels[right].spin);
    out.shaftTorque = from.wheels[left].driveTorque + from.wheels[right].driveTorque;
    out.boostBar = vehicle.boostBar();
    out.pose.steering = car.steering();
    out.dials = car.tuner();
    if (vehicle.car().aero.flaps)
        out.flaps = {.open = from.flaps.opening,
                     .available = from.flaps.available,
                     .queued = from.flaps.kept.has_value(),
                     .onStraights = vehicle.car().aero.flaps->onStraights,
                     .word = car.flapWord()};
    if (vehicle.car().hybrid && vehicle.car().hybrid->formula)
        out.energyMode = car.energyMode();
    out.boost = boostOf(car);
    out.pose.boosts = out.boost && out.boost->pushes;
    if (const std::optional<FlapData>& flaps = vehicle.car().aero.flaps)
        out.pose.flaps = {flaps->onStraights ? from.flaps.open : 0.0,
                          flaps->onStraights && vehicle.flapRules.lowGrip ? 0.0 : from.flaps.open};
    out.steeringLock = car.vehicle().lock() * kDegrees;
    out.brakeBias = car.tuner()[static_cast<std::size_t>(TunerDial::BrakeBiasPct)].value_or(56.0);
    out.engineMap =
        static_cast<int>(car.tuner()[static_cast<std::size_t>(TunerDial::EngineMap)].value_or(1.0));
    out.pose.longitudinalG = from.longitudinalG;
    // The vehicle's is + to the left
    out.pose.lateralG = -from.lateralG;
    out.pose.verticalG = 1.0 + from.air.downforce / (vehicle.mass() * kGravity);
    out.chassisG = car.chassisG();
    out.gear = from.drive.gear;
    out.clutchGrip = from.drive.clutch;
    out.engineRpm = vehicle.engineRpm();
    if (const std::optional<HybridData>& hybrid = vehicle.car().hybrid) {
        const Drivetrain& drive = from.drive;
        const GearboxData& box = vehicle.car().gearbox;
        MotorReading& motor = out.motor.emplace();
        motor.charge = drive.battery / js::max(1.0, hybrid->capacity) * 100.0;
        motor.power = drive.motorTorque * drive.engineSpeed / 1000.0;
        motor.alone = drive.electric;
        motor.rpm = out.engineRpm;
        if (hybrid->onGearbox && drive.gear != 0) {
            const double ratio =
                (drive.gear > 0 ? box.ratios[static_cast<std::size_t>(drive.gear - 1)] : box.reverse) *
                box.finalDrive;
            if (ratio > 0.0)
                motor.rpm = std::abs(out.shaftSpeed) * ratio * 30.0 / std::numbers::pi;
        }
        if (motor.alone)
            out.engineRpm = 0.0;
    }
    out.fuel = car.fuel();
    out.traction = car.electronics().traction();
    out.brakes = car.electronics().brakes();
    out.aids = car.aids;
    out.autopilot = car.autopilotDrives;
    out.hardHits = car.hardWallHits();
    if (car.weather())
        out.weather = weatherNow(*car.weather());
    out.wetness = vehicle.surroundings.wetness;
    out.spray = vehicle.surroundings.spray;
    out.air = vehicle.surroundings.air;
    out.road = vehicle.surroundings.road;
    out.guide = car.guideReading();
    return out;
}

CarShape shapeOf(const CarData& car) {
    const ChassisData& chassis = car.chassis;
    const double front = chassis.wheelbase * (1.0 - chassis.frontWeight);
    const double rear = chassis.wheelbase - front;
    return {.wheelbase = chassis.wheelbase,
            .gravityHeight = chassis.gravityHeight,
            .middle = (front - rear) / 2.0};
}

CarPose carriedOn(const DriveState& state, double seconds) {
    CarPose out = state.pose;
    out.position = out.position + out.velocity * seconds;
    // Positive to the right, which is the other way about the car's own up
    out.orientation = out.orientation * aroundAxis(kUp, -state.place.turning * seconds);
    for (std::size_t i = 0; i < kWheels; i++) {
        out.wheels[i].hubHeight += out.velocity.y * seconds;
        out.wheels[i].spin += state.wheelSpeeds[i] * seconds;
        if (out.wheels[i].road)
            *out.wheels[i].road += out.velocity.y * seconds;
        if (std::optional<TyreStand>& stand = out.wheels[i].stand)
            stand->hub.y += stand->hubSpeed * seconds;
    }
    return out;
}

} // namespace lcd
