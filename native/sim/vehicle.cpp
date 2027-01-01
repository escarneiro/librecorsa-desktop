#include "sim/vehicle.hpp"

#include "core/jsmath.hpp"
#include "core/matrix.hpp"
#include "sim/contact_patch.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace lcd {

namespace {

/// Each step is worked out in this many parts
constexpr int kParts = 4;
/// And of a car with the lighter physics
constexpr int kLightParts = 2;
/// The rear links are worked out again after a move of more than this (m)
constexpr double kSameStance = 0.0005;
/// Of the ground's slope, for a plane through it
constexpr double kLeastUp = 0.2;
// To let the suspension settle: held in place, then, when at rest, on its brakes
constexpr int kHeldSteps = 300;
constexpr int kFreeSteps = 600;

/// Where to look for ground from, over a wheel's mount or the car
constexpr double kLookFrom = 0.6;
constexpr double kLookFromForSlope = 1.5;
constexpr double kFarUp = 1e4;
/// Over the floor
constexpr double kLookFromFloor = 0.05;
/// The steepest road (rad)
constexpr double kSteepest = 0.6;

constexpr double kShortestPatch = 0.075;
/// A tyre climbs at least this much in each part of a step (m)
constexpr double kLeastClimb = 0.0005;

// Where the suspension hangs at its end (N/m and Ns/m)
constexpr double kDroopRate = 1'000'000.0;
constexpr double kDroopDamping = 3000.0;
/// From rest to the bump stop, whatever its packers (m)
constexpr double kLeastStopGap = 0.002;

// Of the floor on the road (N/m, Ns/m, and its friction)
constexpr double kFloorRate = 2'000'000.0;
constexpr double kFloorDamping = 20'000.0;
constexpr double kFloorFriction = 0.35;

// Faster than any car: the physics has blown up (m/s, rad/s)
constexpr double kAbsurdSpeed = 200.0;
constexpr double kAbsurdTurning = 40.0;

/// Of a spring with a softer helper in line
struct Helped {
    explicit Helped(const AxleData& axle)
        : both((axle.springRate * axle.helperRate) / (axle.springRate + axle.helperRate)),
          until((axle.helperTravel * axle.helperRate) / both) {}
    double both;
    /// Where the helper is at its end
    double until;
};
bool hasHelper(const AxleData& axle) {
    return !(axle.helperRate <= 0.0 || axle.helperTravel <= 0.0);
}

double springForce(const AxleData& axle, double pressed) {
    if (pressed <= 0.0)
        return 0.0;
    if (!hasHelper(axle))
        return axle.springRate * pressed;
    const Helped spring(axle);
    return pressed <= spring.until ? spring.both * pressed
                                   : spring.both * spring.until + axle.springRate * (pressed - spring.until);
}

double springTravel(const AxleData& axle, double force) {
    if (force <= 0.0)
        return 0.0;
    if (!hasHelper(axle))
        return force / axle.springRate;
    const Helped spring(axle);
    return force <= spring.both * spring.until
               ? force / spring.both
               : spring.until + (force - spring.both * spring.until) / axle.springRate;
}

double damperForce(const Damper& damper, double speed) {
    if (speed >= 0.0)
        return damper.slowBump * js::min(speed, damper.bumpKnee) +
               damper.fastBump * js::max(0.0, speed - damper.bumpKnee);
    return -(damper.slowRebound * js::min(-speed, damper.reboundKnee) +
             damper.fastRebound * js::max(0.0, -speed - damper.reboundKnee));
}

/// Of the rubber, pressed by `into`. It gives back less than it took.
double bumpStopForce(const BumpStop& stop, double into, double speed, double mostDamping) {
    const double elastic = stop.rate * into + stop.rateGrowth * into * into;
    const double damping = js::min(mostDamping, stop.damping + stop.dampingGrowth * into);
    const double pressing = elastic + damping * speed;
    if (speed >= 0.0)
        return pressing;
    const double returning = js::max(0.0, stop.forceBack * elastic + stop.dampingBack * damping * speed);
    // From one to the other over a small speed, or it would chatter
    const double band =
        js::max(0.005, (1.5 * ((1.0 - stop.forceBack) * elastic + (1.0 - stop.dampingBack) * damping * 0.5)) /
                           js::max(1.0, mostDamping - damping));
    const double share = js::min(1.0, -speed / band);
    return js::max(0.0, pressing + (returning - pressing) * share * share * (3.0 - 2.0 * share));
}

VehicleWheel makeWheel(const CarData& car, std::size_t index) {
    VehicleWheel wheel;
    wheel.front = index < 2;
    wheel.left = index % 2 == 0;
    const ChassisData& body = car.chassis;
    const double half = (wheel.front ? car.front : car.rear).track * 0.5;
    wheel.mount = {(wheel.left ? 1.0 : -1.0) * half, 0.0,
                   wheel.front ? body.wheelbase * (1.0 - body.frontWeight)
                               : -(body.wheelbase * body.frontWeight)};
    wheel.disc = newBrakeDisc(car.brakes.kind, car.brakes.startTemperature,
                              wheel.front ? car.brakes.frontThickness : car.brakes.rearThickness);
    return wheel;
}

SideAir sideAirOf(const CarData& car) {
    const auto has = [&](WingData::Place place) {
        return std::ranges::any_of(car.aero.wings, [&](const WingData& wing) { return wing.place == place; });
    };
    return sideAir({.wheelbase = car.chassis.wheelbase,
                    .rearWing = has(WingData::Place::Rear),
                    .floor = car.aero.map || has(WingData::Place::Floor),
                    .mapDrag = car.aero.map ? std::optional(car.aero.map->drag) : std::nullopt,
                    .bodyDrag = car.aero.drag,
                    .area = car.aero.sideArea,
                    .forwards = car.aero.sideForwards,
                    .dragHeight = car.aero.dragHeight});
}

std::array<Tyre, 2> tyresOf(const Compound& compound) {
    const TyreSize& front = compound.front.size;
    const TyreSize& rear = compound.rear.size;
    return {Tyre(compound.front),
            Tyre(compound.rear, (rear.width * rear.radius) / (front.width * front.radius))};
}

} // namespace

Vehicle::Vehicle(CarData car, Ground& ground, std::size_t compound)
    : car_(std::move(car)), ground_(&ground), tyres_(tyresOf(car_.compounds.at(compound))),
      suspensions_{Suspension(car_.front.links), Suspension(car_.rear.links)},
      brakeLags_(brakeLags(car_.brakes.byWire, car_.brakes.most)), sideAir_(sideAirOf(car_)),
      power_(car_.engine.power), overrun_(car_.engine.overrun), throttle_(car_.engine.throttle),
      toFront_(car_.chassis.wheelbase * (1.0 - car_.chassis.frontWeight)),
      toRear_(car_.chassis.wheelbase * car_.chassis.frontWeight), lock_(car_.chassis.steeringLock * kRadians),
      staticRake_(js::asin((car_.aero.rearHeight - car_.aero.frontHeight) / car_.chassis.wheelbase) *
                  kDegrees),
      mass_(car_.chassis.mass),
      inertia_{car_.chassis.pitchInertia, car_.chassis.yawInertia, car_.chassis.rollInertia} {
    if (car_.engine.torqueForGear)
        torqueForGear_.emplace(*car_.engine.torqueForGear);
    if (car_.engine.powerCap)
        powerCap_.emplace(*car_.engine.powerCap);
    if (car_.engine.powerCapForSpeed)
        powerCapForSpeed_.emplace(*car_.engine.powerCapForSpeed);
    if (const std::optional<HybridData>& hybrid = car_.hybrid)
        motor_.emplace(Curve(hybrid->drive), Curve(hybrid->charge), Curve(hybrid->forGear));
    if (motor_ && car_.hybrid->formula) {
        for (const FormulaEnergy::Mode& mode : car_.hybrid->formula->modes) {
            motor_->forSpeed.emplace_back(mode.forSpeed);
            auto& managed = motor_->managed.emplace_back();
            if (mode.managed)
                managed.emplace(Curve(mode.managed->driveAbove), Curve(mode.managed->chargeBelow));
        }
        if (car_.hybrid->formula->onTurbo)
            motor_->exhaust.emplace(car_.hybrid->formula->onTurbo->forSpeed);
    }
    chargeBattery();
    for (const CurvePoint& point : car_.engine.power)
        peakPower_ = js::max(peakPower_, point.y);
    peakPower_ *= 1000.0;
    if (car_.fourWheelDrive && car_.fourWheelDrive->mostByGear)
        couplingByGear_.emplace(*car_.fourWheelDrive->mostByGear);
    const auto maybeCurve = [](const std::optional<CurvePoints>& points) {
        return points ? std::optional<Curve>(*points) : std::nullopt;
    };
    for (const WingData& wing : car_.aero.wings)
        wings_.push_back({Curve(wing.lift), Curve(wing.drag), Curve(wing.liftForHeight),
                          Curve(wing.dragForHeight), maybeCurve(wing.liftForYaw),
                          maybeCurve(wing.dragForYaw)});
    if (const std::optional<AeroMap>& map = car_.aero.map)
        mapLeans_ = {MapLean(map->roll), MapLean(map->yaw)};
    controls_ = {RunningControl(car_.controls.locking), RunningControl(car_.controls.brakeShare),
                 RunningControl(car_.controls.rearSteer), RunningControl(car_.controls.turningBrake)};
    setTwist();
    for (std::size_t i = 0; i < state_.wheels.size(); i++)
        state_.wheels[i] = makeWheel(car_, i);
    state_.air.wings.resize(wings_.size());
    state_.drive.engineSpeed = car_.engine.idle * kFromRpm;
    state_.drive.moreBoosts.resize(car_.engine.moreTurbos.size());
    surroundings.airDensity = car_.aero.airDensity;
    makeOutline(car_.compounds.at(compound));
    resetTyres();
    computeStatics();
}

double Vehicle::sprungMass() const {
    return mass_ - 2.0 * car_.front.hubMass - 2.0 * car_.rear.hubMass;
}

void Vehicle::setFuel(double mass) {
    const double fuel = std::isfinite(mass) ? js::max(0.0, mass) : 0.0;
    const ChassisData& body = car_.chassis;
    fuel_ = fuel;
    mass_ = body.mass + fuel;
    inertia_ = Vector3{body.pitchInertia, body.yawInertia, body.rollInertia} * (mass_ / body.mass);
}

void Vehicle::chargeBattery() {
    state_.drive.battery = car_.hybrid ? car_.hybrid->capacity : 0.0;
}

void Vehicle::fitTyres(std::size_t compound) {
    tyres_ = tyresOf(car_.compounds.at(compound));
    resetTyres();
    if (other_)
        other_->fitTyres(*this, compound);
}

void Vehicle::setTwist() {
    const std::optional<BodyTwist>& twist = car_.chassis.twist;
    if (!twist)
        return;
    const double scale = clamp(twist->scale, 0.25, 2.5);
    twistStiffness_ = twist->stiffness * kDegrees * scale;
    // Damped as much for its stiffness as before
    twistDamping_ = twist->damping * kDegrees * std::sqrt(scale);
    twistFrontShare_ = std::clamp(twist->frontShare, 0.2, 0.8);
    twistMost_ = twist->most * kRadians;
}

void Vehicle::changeCar(const CarData& car) {
    const bool newLinks = car.front.links != car_.front.links;
    car_ = car;
    if (newLinks)
        suspensions_[0] = Suspension(car_.front.links);
    setTwist();
    for (VehicleWheel& wheel : state_.wheels)
        wheel.mount.x = (wheel.left ? 0.5 : -0.5) * (wheel.front ? car_.front : car_.rear).track;
}

void Vehicle::refit() {
    computeStatics();
    if (other_)
        other_->refit(*this);
}

void Vehicle::setGarage(const ChassisSetup& chassis, AeroPackage package) {
    if (other_)
        other_->setGarage(*this, chassis, package);
}

// ---- At rest

double Vehicle::restingLoad(bool front) const {
    const ChassisData& body = car_.chassis;
    const double tank = (fuel_ * kGravity * body.fuelTank.forwards) / body.wheelbase;
    const double sprung = sprungMass() * kGravity * (front ? body.frontWeight : 1.0 - body.frontWeight);
    return 0.5 * (sprung + (front ? tank : -tank)) + (front ? car_.front : car_.rear).hubMass * kGravity;
}

double Vehicle::staticPitchSine() const {
    const AeroData& aero = car_.aero;
    // The heights are its pickups', which are not at one height on the body
    const double built = aero.map ? aero.map->rearPickup - aero.map->frontPickup : 0.0;
    return (aero.rearHeight - aero.frontHeight - built) / car_.chassis.wheelbase;
}

void Vehicle::computeStatics() {
    const double sine = staticPitchSine();
    const double cosine = std::sqrt(1.0 - sine * sine);
    const double gravityHeight = car_.chassis.gravityHeight + setup.rideHeight;
    for (VehicleWheel& wheel : state_.wheels) {
        const AxleData& data = axle(wheel);
        const double load = restingLoad(wheel.front);
        const double mountHeight = gravityHeight + wheel.mount.y * cosine - wheel.mount.z * sine;
        const double hubHeight = tyre(wheel).data.size.radius - load / tyreRate(wheel);
        wheel.restLength = (mountHeight - hubHeight) / cosine;

        const double onSprings = load - data.hubMass * kGravity;
        // A heave spring without a gap holds its part of the car
        const bool sharing = data.heave && data.heave->rate > 0.0 && data.heave->gap <= 0.0;
        double low = 0.0;
        double high = springTravel(data, onSprings);
        for (int i = 0; sharing && i < 50; i++) {
            const double middle = 0.5 * (low + high);
            if (springForce(data, middle) + 0.5 * data.heave->rate * middle > onSprings)
                high = middle;
            else
                low = middle;
        }
        wheel.preload = high;
        heaveGap_[wheel.front ? 0 : 1] = sharing ? -high : data.heave ? data.heave->gap : 0.0;
    }
}

Vehicle::Slope Vehicle::slopeAt(GroundPoint where, double heading, double height) {
    const double ahead = js::sin(heading);
    const double across = js::cos(heading);
    const double frontHalf = 0.5 * car_.front.track;
    const double rearHalf = 0.5 * car_.rear.track;
    GroundHit hit;
    const auto at = [&](double forwards, double left) {
        const GroundPoint place{where.x + ahead * forwards + across * left,
                                where.z + across * forwards - ahead * left};
        return ground_->at(place, height + kLookFromForSlope, hit) ? hit.height : height;
    };
    const double frontLeft = at(toFront_, frontHalf);
    const double frontRight = at(toFront_, -frontHalf);
    const double rearLeft = at(-toRear_, rearHalf);
    const double rearRight = at(-toRear_, -rearHalf);
    const double grade =
        js::atan2(0.5 * (frontLeft + frontRight) - 0.5 * (rearLeft + rearRight), toFront_ + toRear_);
    const double bank =
        js::atan2(0.5 * (frontLeft + rearLeft) - 0.5 * (frontRight + rearRight), frontHalf + rearHalf);
    return {std::clamp(grade, -kSteepest, kSteepest), std::clamp(bank, -kSteepest, kSteepest)};
}

void Vehicle::clearMovement() {
    for (VehicleWheel& wheel : state_.wheels) {
        VehicleWheel fresh;
        fresh.front = wheel.front;
        fresh.left = wheel.left;
        fresh.mount = wheel.mount;
        fresh.restLength = wheel.restLength;
        fresh.preload = wheel.preload;
        fresh.ground = wheel.ground;
        fresh.kerb = wheel.kerb;
        fresh.rotation = std::isfinite(wheel.rotation) ? wheel.rotation : 0.0;
        fresh.peakSlipAngle = wheel.peakSlipAngle;
        fresh.peakBraking = wheel.peakBraking;
        fresh.peakDriving = wheel.peakDriving;
        fresh.grip = wheel.grip;
        fresh.heatGrip = wheel.heatGrip;
        fresh.conditionGrip = wheel.conditionGrip;
        if (std::ranges::all_of(wheel.stripLoads, [](double share) { return std::isfinite(share); }))
            fresh.stripLoads = wheel.stripLoads;
        fresh.heat = wheel.heat;
        fresh.wear = wheel.wear;
        fresh.coldPressure = wheel.coldPressure;
        fresh.pressure = wheel.pressure;
        fresh.disc = wheel.disc;
        wheel = fresh;
    }
    state_.velocity = {};
    state_.turning = {};
    state_.bodyTwist = 0.0;
    state_.bodyTwistSpeed = 0.0;
    state_.push = {};
    const Drivetrain before = std::exchange(state_.drive, Drivetrain{});
    if (std::isfinite(before.coolant))
        state_.drive.coolant = before.coolant;
    if (std::isfinite(before.battery))
        state_.drive.battery = before.battery;
    else
        chargeBattery();
    if (std::isfinite(before.motorShare))
        state_.drive.motorShare = before.motorShare;
    if (std::isfinite(before.lapDriven + before.lapCharged)) {
        state_.drive.lapDriven = before.lapDriven;
        state_.drive.lapCharged = before.lapCharged;
    }
    // What it last heard of them stands until the next step, as in the web version
    state_.flaps = Flaps{.available = state_.flaps.available};
    state_.lapPlace = std::numeric_limits<double>::quiet_NaN();
    state_.drive.engineSpeed = car_.engine.idle * kFromRpm;
    state_.drive.moreBoosts.resize(car_.engine.moreTurbos.size());
    state_.air = AirForces{};
    state_.air.wings.resize(wings_.size());
    state_.steering = SteeringPull{};
    state_.walls.now = false;
    frontRoll_ = 0.0;
    rearRoll_ = 0.0;
    engineWork_ = 0.0;
    shaftWork_ = 0.0;
    parts_ = 0;
}

void Vehicle::place(GroundPoint where, double heading, double speed, bool keepTyres) {
    if (other_) {
        other_->place(*this, where, heading, speed, keepTyres);
        findAxes();
        placed_ = true;
        return;
    }
    GroundHit hit;
    const double height = ground_->at(where, kFarUp, hit) ? hit.height : 0.0;
    const double pitch = js::asin(staticPitchSine());
    const Slope road = slopeAt(where, heading, height);
    state_.orientation = fromAngles(pitch - road.grade, heading, road.bank);
    state_.position = {where.x, height + car_.chassis.gravityHeight + setup.rideHeight, where.z};
    clearMovement();
    state_.drive.paceBefore = speed * 3.6;
    state_.drive.startsOff =
        speed <= 0.1 && car_.hybrid && car_.hybrid->formula && car_.hybrid->formula->startsAt > 0.0;
    fromLine_ = false;
    resetControls();
    if (!keepTyres || !tyresAreSane())
        resetTyres();
    findAxes();

    const auto mountOf = [&](const VehicleWheel& wheel) {
        return rotated(wheel.mount, state_.orientation) + state_.position;
    };
    for (VehicleWheel& wheel : state_.wheels) {
        const Vector3 mount = mountOf(wheel);
        const double under =
            ground_->at({mount.x, mount.z}, mount.y + kLookFrom, wheel.ground) ? wheel.ground.height : height;
        wheel.hubHeight =
            under + (tyre(wheel).data.size.radius - restingLoad(wheel.front) / tyreRate(wheel)) /
                        js::max(0.3, wheel.ground.normal.y);
        wheel.contactHeight = under;
    }
    // So high that the springs are at rest
    double up = 0.0;
    for (const VehicleWheel& wheel : state_.wheels) {
        const Vector3 mount = mountOf(wheel);
        const WheelGround under{
            .grounded = true, .normal = wheel.ground.normal, .mount = mount, .height = wheel.ground.height};
        up += wheel.hubHeight + wheel.restLength / strutScale(under, axes_.up) - mount.y;
    }
    state_.position.y += up / 4.0;

    const double time = kVehicleStep / kParts;
    const bool rolling = speed > 0.0;
    steeringSum_ = 0.0;
    const DriverInput hold{.brake = rolling ? 0.0 : 1.0};
    if (rolling)
        state_.drive.gear = gearForSpeed(speed);
    const bool lighter = std::exchange(light, false);
    sinceLook_ = 0.0;
    held_ = true;
    for (int i = 0; i < kHeldSteps * kParts; i++) {
        findAxes();
        state_.velocity.x = speed * axes_.forward.x;
        state_.velocity.z = speed * axes_.forward.z;
        for (VehicleWheel& wheel : state_.wheels)
            wheel.spin = (i == 0 ? speed : js::max(0.0, wheel.speedAlong)) /
                         js::max(kLeastRadius, orElse(wheel.rollingRadius, 0.35));
        if (rolling)
            state_.drive.engineSpeed = drivenSpin() * ratio();
        part(time, hold, {.since = time});
        state_.position.x = where.x;
        state_.position.z = where.z;
        state_.turning.y = 0.0;
    }
    held_ = false;
    if (!rolling)
        for (int i = 0; i < kFreeSteps * kParts; i++)
            part(time, hold, {.since = time});
    light = lighter;
    rearStancesFor_.fill(std::numeric_limits<double>::quiet_NaN());

    state_.velocity = {};
    state_.turning = {};
    if (rolling) {
        findAxes();
        const std::array<VehicleWheel, 4>& wheels = state_.wheels;
        const double level = orElse(js::hypot(axes_.forward.x, axes_.forward.z), 1.0);
        const double slope = (0.5 * (wheels[0].contactHeight + wheels[1].contactHeight) -
                              0.5 * (wheels[2].contactHeight + wheels[3].contactHeight)) /
                             car_.chassis.wheelbase;
        const double size = js::hypot(1.0, slope);
        state_.velocity = {(speed * axes_.forward.x) / level / size, (speed * slope) / size,
                           (speed * axes_.forward.z) / level / size};
        for (VehicleWheel& wheel : state_.wheels) {
            wheel.spin = speed / js::max(kLeastRadius, orElse(wheel.rollingRadius, 0.35));
            wheel.hubSpeed = state_.velocity.y;
            wheel.slipRatio = 0.0;
            wheel.sideSlip = 0.0;
        }
        // It has been driving already
        const double rpm = engineRpm();
        const auto spun = [&](const TurboData& turbo) {
            return js::min(turbo.most * wastegate(), turbo.steadyBoost(rpm));
        };
        if (car_.engine.turbo)
            state_.drive.boost = spun(*car_.engine.turbo);
        for (std::size_t i = 0; i < car_.engine.moreTurbos.size(); i++)
            state_.drive.moreBoosts[i] = spun(car_.engine.moreTurbos[i]);
    }
    // Over all the parts that settled it, as the web version's force feedback takes it
    state_.steering.settled = steeringSum_ / ((kHeldSteps + (rolling ? 0 : kFreeSteps)) * kParts);
    steeringSum_ = 0.0;
    // The web reads its mean as it places a car: a frame's force is of the steps after it
    frameSteeringSum_ = 0.0;
    frameSteeringParts_ = 0;
    placed_ = true;
    lastAsked_ = std::numeric_limits<double>::quiet_NaN();
    askedRate_ = 0.0;
}

void Vehicle::carry(GroundPoint where, double heading, double speed) {
    constexpr double kLookFromAbove = 3.0;
    Vector3& at = state_.position;
    GroundHit hit;
    if (!carriedAt_) {
        const double under = ground_->at({at.x, at.z}, at.y + kLookFromAbove, hit) ? hit.height
                                                                                  : at.y - car_.chassis.gravityHeight;
        carriedAt_ = at.y - under;
    }
    const double height = ground_->at(where, at.y + kLookFromAbove, hit) ? hit.height : at.y - *carriedAt_;
    const Slope road = slopeAt(where, heading, height);
    state_.orientation = fromAngles(js::asin(staticPitchSine()) - road.grade, heading, road.bank);
    const double up = height + *carriedAt_ - at.y;
    at = {where.x, height + *carriedAt_, where.z};
    const double v = js::max(0.0, speed);
    state_.velocity = {js::sin(heading) * v, 0.0, js::cos(heading) * v};
    state_.turning = {};
    for (VehicleWheel& wheel : state_.wheels) {
        wheel.spin = v / js::max(kLeastRadius, orElse(wheel.rollingRadius, 0.35));
        wheel.hubHeight += up;
        wheel.contactHeight += up;
        wheel.hubSpeed = 0.0;
        wheel.mountPlace = rotated(wheel.mount, state_.orientation) + at;
    }
    state_.drive.gear = gearForSpeed(js::max(1.0, v));
    state_.drive.engineSpeed = js::max(car_.engine.idle * kFromRpm, drivenSpin() * ratio());
    findAxes();
}

double Vehicle::tyreWear() const {
    double most = 0.0;
    for (const VehicleWheel& wheel : state_.wheels)
        for (const double strip : wheel.wear.strips)
            most = js::max(most, strip / tyre(wheel).wearCliff);
    return most;
}

bool Vehicle::isSane() const {
    const VehicleState& s = state_;
    if (!std::isfinite(s.position.x + s.position.y + s.position.z + s.velocity.x + s.velocity.y +
                       s.velocity.z + s.turning.x + s.turning.y + s.turning.z + s.orientation.x +
                       s.orientation.y + s.orientation.z + s.orientation.w + s.drive.engineSpeed +
                       s.bodyTwist))
        return false;
    if (lengthSquared(s.velocity) > kAbsurdSpeed * kAbsurdSpeed ||
        lengthSquared(s.turning) > kAbsurdTurning * kAbsurdTurning)
        return false;
    return std::ranges::all_of(s.wheels, [](const VehicleWheel& w) {
        return std::isfinite(w.spin + w.hubHeight + w.hubSpeed + w.slipRatio + w.sideSlip + w.steeringFlex +
                             w.flex.camber + w.flex.steer + w.twist);
    });
}

// ---- Driving

void Vehicle::step(const DriverInput& given) {
    const DriverInput input = checked(given);
    lastInput_ = input;
    if (other_) {
        // The program's own bookkeeping: the place in the lap, the flaps by the circuit's zones, a 2026 car's
        // battery filled at the line. The gears are the other physics' own
        if (input.flaps && !shiftsBefore_.flaps)
            state_.flaps.press();
        shiftsBefore_.flaps = input.flaps;
        followLap(input);
        other_->step(*this, input);
        findAxes();
        placed_ = false;
        return;
    }
    readShifts(input);
    const double asked = -input.steer * lock();
    askedRate_ = std::isfinite(lastAsked_) ? (asked - lastAsked_) / kVehicleStep : 0.0;
    lastAsked_ = asked;
    followLap(input);
    shift(input);
    runControls(input);
    state_.walls.inStep = false;
    state_.walls.hardestInStep = 0.0;

    const Vector3 before = state_.velocity;
    const int parts = light ? kLightParts : kParts;
    const double time = kVehicleStep / parts;
    const unsigned count = lightSteps_++;
    const bool look = !light || count % 2 == 0 ||
                      std::ranges::any_of(state_.wheels, [](const VehicleWheel& w) { return !w.grounded; });
    for (int i = 0; i < parts; i++) {
        sinceLook_ += time;
        const bool now = !light || (look && i == 0);
        part(time, input, {.now = now, .since = sinceLook_, .first = i == 0});
        if (now)
            sinceLook_ = 0.0;
    }

    Drivetrain& drive = state_.drive;
    drive.enginePower = engineWork_ / parts_;
    drive.shaftPower = shaftWork_ / parts_;
    engineWork_ = 0.0;
    shaftWork_ = 0.0;
    parts_ = 0;
    warmCoolant(kVehicleStep);
    drive.shifting = js::max(0.0, drive.shifting - kVehicleStep);
    drive.own.left = js::max(0.0, drive.own.left - kVehicleStep);
    drive.sinceUp += kVehicleStep;
    drive.sinceDown += kVehicleStep;
    drive.limiting = js::max(0.0, drive.limiting - kVehicleStep);
    state_.steering.mean = steeringSum_ / parts;
    steeringSum_ = 0.0;
    placed_ = false;
    spool(kVehicleStep);
    if (!light)
        heat(kVehicleStep);
    else if (count % 4 == 0)
        heat(4.0 * kVehicleStep);
    finishStep(before);
}

void Vehicle::startLapEnergy(bool atLine) {
    // Only a whole lap shows what braking gives
    if (atLine && fromLine_) {
        lastBraking_ = lapBraking_;
        knowsBraking_ = true;
    }
    fromLine_ = atLine;
    lapBraking_.fill(0.0);
    state_.drive.lapDriven = 0.0;
    state_.drive.lapCharged = 0.0;
}

void Vehicle::followLap(const DriverInput& input) {
    const double before = state_.lapPlace;
    const Vector3& at = state_.position;
    if (findsLap && std::isfinite(at.x) && std::isfinite(at.z)) {
        state_.lapPlace = findsLap({at.x, at.z});
        const bool line = before > 0.9 && state_.lapPlace < 0.1;
        if (isOf2026() && std::isfinite(before) && std::isfinite(state_.lapPlace)) {
            bool& fills = state_.drive.fillsAtLine;
            fills = fills || (energy.runUpFrom && state_.lapPlace * flapRules.lapLength >= *energy.runUpFrom);
            if (line && fills) {
                chargeBattery();
                fills = false;
            }
        }
        if (line)
            startLapEnergy(true);
    }
    if (const std::optional<FlapData>& data = car_.aero.flaps)
        state_.flaps.move(*data, flapRules, before, state_.lapPlace, static_cast<bool>(findsLap),
                          input.throttle, input.brake, surroundings.wetness, kVehicleStep);
}

void Vehicle::finishStep(const Vector3& before) {
    findAxes();
    const Vector3 gained = (state_.velocity - before) / kVehicleStep;
    state_.longitudinalG = dot(gained, axes_.forward) / kGravity;
    state_.lateralG = dot(gained, axes_.left) / kGravity;
}

void Vehicle::findAxes() {
    const Matrix turn = placement({}, state_.orientation);
    axes_ = {column(turn, 0), column(turn, 1), column(turn, 2)};
}

void Vehicle::addForce(const Vector3& force, const Vector3& point) {
    state_.force += force;
    state_.torque += cross(point - state_.position, force);
}

double Vehicle::rollMoment(const Vector3& force, const Vector3& point) const {
    return dot(axes_.forward, cross(point - state_.position, force));
}

void Vehicle::addRoll(const VehicleWheel& wheel, double moment) {
    (wheel.front ? frontRoll_ : rearRoll_) += moment;
}

double Vehicle::axleTwist(bool front) const {
    return (front ? 1.0 - twistFrontShare_ : -twistFrontShare_) * state_.bodyTwist;
}

/// One part of a step
void Vehicle::part(double time, const DriverInput& input, const Looking& looking) {
    findAxes();
    state_.force = {};
    state_.torque = {};
    placeMounts(looking);

    std::array<VehicleWheel, 4>& wheels = state_.wheels;
    std::array<Footing, 4> footings;
    std::array<WheelStance, 4> stances;
    const std::array<WheelStance, 2>& rear = rearStances();
    for (std::size_t i = 0; i < wheels.size(); i++) {
        const VehicleWheel& wheel = wheels[i];
        footings[i].asked = wheel.front ? -input.steer * lock() : 0.0;
        stances[i] = wheel.front ? suspensions_[0].at(wheel.travel, footings[i].asked, wheel.left,
                                                      orElse(wheel.loadedRadius, tyre(wheel).data.size.radius))
                                 : rear[i - 2];
        footings[i].stance = stances[i];
    }
    pressSprings(time, stances);

    PerWheel roadTorque{};
    double onSteering = 0.0;
    for (std::size_t i = 0; i < wheels.size(); i++) {
        VehicleWheel& wheel = wheels[i];
        Footing& on = footings[i];
        on.water = waterUnder(i);
        on.wetness = wetnessUnder(i);
        wheel.toe = (wheel.left ? -1.0 : 1.0) * (on.stance.steer - on.asked) + damage.toe[i];
        wheel.trail = on.stance.trail;
        wheel.scrub = on.stance.scrub;
        pressTyre(wheel, on, time);
        wheel.steer = on.stance.steer + (wheel.left ? -1.0 : 1.0) *
                                            (axle(wheel).toe + (wheel.front ? setup.frontToe : setup.rearToe) +
                                             damage.toe[i]);
        if (!wheel.front && controls_.rearSteer.exists())
            wheel.steer -= controlled_.rearSteer;
        pointWheel(wheel, on, time);
        slipTyre(wheel, on, time);
        gripTyre(wheel, on, i, time);
        wheel.ownSteer = wheel.steer - on.asked;
        // Water that the tyre pushes aside holds the car back, but not the wheel
        roadTorque[i] = -on.along * wheel.rollingRadius;
        on.along -= on.waterDrag;
        wheel.forceAlong = on.along;
        wheel.forceSideways = on.sideways;
        if (wheel.front)
            onSteering += steeringTorque(wheel, on);

        double dragAlong = 0.0;
        double dragSideways = 0.0;
        const double moving = js::hypot(wheel.speedAlong, wheel.speedSideways);
        const double plough = ploughDrag(wheel.ground.traits, wheel.load, moving);
        if (plough > 0.0) {
            dragAlong = (-plough * wheel.speedAlong) / moving;
            dragSideways = (-plough * wheel.speedSideways) / moving;
        }
        const Vector3 force = on.forward * (on.along + dragAlong) + on.left * (on.sideways + dragSideways);
        addForce(force, on.patch);
        const double turning = wheel.aligning + wheel.twisting;
        state_.torque += on.normal * turning;
        state_.torque += on.forward * wheel.tipping;
        addRoll(wheel, rollMoment(force, on.patch) + turning * dot(on.normal, axes_.forward) +
                           wheel.tipping * dot(on.forward, axes_.forward));
        pushHub(wheel, on, force, time);
    }
    if (twistStiffness_ > 0.0)
        twistBody(time);
    frontRoll_ = 0.0;
    rearRoll_ = 0.0;

    const std::optional<PowerSteering>& help = car_.chassis.powerSteering;
    const double hands =
        help ? driversTorque(onSteering, dot(state_.velocity, axes_.forward), *help) : onSteering;
    state_.steering.now = std::clamp(hands / car_.chassis.fullTorque, -1.0, 1.0);
    steeringSum_ += state_.steering.now;
    frameSteeringSum_ += state_.steering.now;
    frameSteeringParts_++;

    drive(time, input, roadTorque);
    pushAir(time);
    touchFloor(time, looking.first);
    move(time);
}

/// Worked out again only once they have moved, on a car with the lighter physics
const std::array<WheelStance, 2>& Vehicle::rearStances() {
    const VehicleWheel& left = state_.wheels[2];
    const VehicleWheel& right = state_.wheels[3];
    const double usual = tyre(left).data.size.radius;
    const std::array<double, 4> now{left.travel, right.travel, orElse(left.loadedRadius, usual),
                                    orElse(right.loadedRadius, usual)};
    bool same = light;
    for (std::size_t i = 0; same && i < now.size(); i++)
        same = std::abs(now[i] - rearStancesFor_[i]) <= kSameStance;
    if (!same) {
        rearStancesFor_ = now;
        rearStances_ = {suspensions_[1].at(now[0], 0.0, true, now[2]),
                        suspensions_[1].at(now[1], 0.0, false, now[3])};
    }
    return rearStances_;
}

double Vehicle::Plane::at(const Vector3& point) const {
    return height - (normal.x * (point.x - place.x) + normal.z * (point.z - place.z)) / js::max(kLeastUp, normal.y);
}

void Vehicle::placeMounts(const Looking& looking) {
    const bool twisting = twistStiffness_ > 0.0;
    for (std::size_t i = 0; i < state_.wheels.size(); i++) {
        VehicleWheel& wheel = state_.wheels[i];
        const Vector3& mount = wheel.mount;
        Vector3 place = mount;
        if (twisting) {
            const double angle = axleTwist(wheel.front);
            place.x -= angle * mount.y;
            place.y += angle * mount.x;
        }
        wheel.mountPlace = rotated(place, state_.orientation) + state_.position;
        wheel.mountSpeed = cross(state_.turning, wheel.mountPlace - state_.position) + state_.velocity;
        if (twisting) {
            const double rate =
                (wheel.front ? 1.0 - twistFrontShare_ : -twistFrontShare_) * state_.bodyTwistSpeed;
            wheel.mountSpeed += rotated({-rate * mount.y, rate * mount.x, 0.0}, state_.orientation);
        }
        if (looking.now) {
            wheel.grounded = findGround(wheel);
            if (wheel.grounded) {
                climb(wheel, looking.since);
                planes_[i] = {.found = true,
                              .place = {wheel.mountPlace.x, wheel.mountPlace.z},
                              .height = wheel.ground.height,
                              .normal = wheel.ground.normal};
            } else {
                wheel.contactHeight = std::numeric_limits<double>::quiet_NaN();
            }
        } else if (wheel.grounded) {
            wheel.ground.height = wheel.contactHeight = planes_[i].at(wheel.mountPlace);
        }
        const double scale = strutScale(groundUnderWheel(wheel), axes_.up);
        wheel.travel = wheel.restLength - (wheel.mountPlace.y - wheel.hubHeight) * scale;
        wheel.travelSpeed = (wheel.hubSpeed - wheel.mountSpeed.y) * scale;
    }
}

bool Vehicle::findGround(VehicleWheel& wheel) {
    const TyreSize& size = tyre(wheel).data.size;
    const double pressed = js::min(js::max(0.0, wheel.deflection), size.radius);
    const double half = js::max(kShortestPatch, std::sqrt(pressed * (2.0 * size.radius - pressed)));
    const double cosine = js::cos(wheel.steer);
    const double sine = js::sin(wheel.steer);
    const double x = axes_.forward.x * cosine + axes_.left.x * sine;
    const double z = axes_.forward.z * cosine + axes_.left.z * sine;
    const double level = std::sqrt(x * x + z * z);
    const GroundPoint middle{wheel.mountPlace.x, wheel.mountPlace.z};
    const double from = wheel.mountPlace.y + kLookFrom;
    if (light || level < 1e-3)
        return ground_->at(middle, from, wheel.ground);
    static const double steepest = js::tan(kSteepest);
    return groundUnder({.middle = middle,
                        .from = from,
                        .heading = {x / level, z / level},
                        .halfLength = half,
                        .halfWidth = kHalfTreadShare * size.width,
                        .radius = size.radius,
                        .steepest = steepest},
                       *ground_, wheel.ground);
}

/// Up a step no faster than a round tyre rolls over its edge
void Vehicle::climb(VehicleWheel& wheel, double time) const {
    const double radius = tyre(wheel).data.size.radius;
    const double rise = wheel.ground.height - wheel.contactHeight;
    if (!(rise > 0.0) || wheel.hubHeight - radius >= wheel.ground.height) {
        wheel.contactHeight = wheel.ground.height;
        return;
    }
    const double travelled = js::hypot(wheel.mountSpeed.x, wheel.mountSpeed.z) * time;
    const double step = js::min(rise, radius);
    const double most =
        js::max(js::max(travelled * 0.25, travelled * std::sqrt(step / (2.0 * radius))), kLeastClimb);
    wheel.contactHeight = rise > most ? wheel.contactHeight + most : wheel.ground.height;
    wheel.ground.height = wheel.contactHeight;
}

WheelGround Vehicle::groundUnderWheel(const VehicleWheel& wheel) const {
    const double height = wheel.grounded
                              ? wheel.ground.height
                              : js::min(wheel.ground.height, wheel.hubHeight - tyre(wheel).data.size.radius);
    return {.grounded = wheel.grounded,
            .normal = wheel.ground.normal,
            .mount = wheel.mountPlace,
            .height = height};
}

void Vehicle::pressSprings(double time, const std::array<WheelStance, 4>& stances) {
    std::array<VehicleWheel, 4>& w = state_.wheels;
    const double pitching =
        0.5 * (0.5 * (w[0].travelSpeed + w[1].travelSpeed) - 0.5 * (w[2].travelSpeed + w[3].travelSpeed));
    pressSprings(car_.front, w[0], w[1], stances[0].springLeverage, stances[1].springLeverage, pitching, time,
                 heaveGap_[0]);
    pressSprings(car_.rear, w[2], w[3], stances[2].springLeverage, stances[3].springLeverage, -pitching, time,
                 heaveGap_[1]);
}

void Vehicle::pressSprings(const AxleData& data, VehicleWheel& left, VehicleWheel& right, double leftLeverage,
                           double rightLeverage, double pitching, double time, double heaveGap) const {
    const BumpStop& stop = data.bumpStop;
    const double gap = js::max(kLeastStopGap, stop.gap - stop.packers);
    // More would shake the light wheel
    const double mostDamping = (0.35 * data.hubMass) / time;
    const auto press = [&](VehicleWheel& wheel, double leverage) {
        double force = leverage * leverage * springForce(data, wheel.preload + wheel.travel);
        const double into = wheel.travel - gap;
        if (into > 0.0)
            force += bumpStopForce(stop, into, wheel.travelSpeed, mostDamping);
        if (stop.hard && wheel.travel > stop.hard->gap)
            force += stop.hard->rate * (wheel.travel - stop.hard->gap);
        const double hanging = -data.droopTravel - wheel.travel;
        if (hanging > 0.0)
            force -= kDroopRate * hanging + kDroopDamping * js::max(0.0, -wheel.travelSpeed);
        force += leverage * damperForce(data.damper, leverage * wheel.travelSpeed);
        wheel.springForce = force;
        wheel.stopGap = gap - wheel.travel;
    };
    press(left, leftLeverage);
    press(right, rightLeverage);

    const double bar = data.rollBar * (left.travel - right.travel);
    const double roll = damperForce(data.rollDamper, 0.5 * (left.travelSpeed - right.travelSpeed));
    left.springForce += bar + roll;
    right.springForce -= bar + roll;
    if (data.heave) {
        const HeaveSpring& spring = *data.heave;
        const double heave = 0.5 * (left.travel + right.travel);
        const double speed = 0.5 * (left.travelSpeed + right.travelSpeed);
        const double pressed = js::max(0.0, heave - heaveGap);
        const double force = (spring.rate + spring.rateGrowth * pressed) * pressed +
                             spring.packerRate * js::max(0.0, heave - spring.packerGap) +
                             damperForce(spring.damper, speed);
        left.springForce += 0.5 * force;
        right.springForce += 0.5 * force;
    }
    const double pitch = damperForce(data.pitchDamper, pitching);
    left.springForce += 0.5 * pitch;
    right.springForce += 0.5 * pitch;
}

/// Between the tyre and the spring. The links carry part of the tyre's force past the spring, which is what
/// keeps a car from rolling, diving and squatting as much as it would.
void Vehicle::pushHub(VehicleWheel& wheel, const Footing& on, const Vector3& force, double time) {
    const WheelStance& stance = on.stance;
    const double mass = axle(wheel).hubMass;
    const double inwards = wheel.left ? -1.0 : 1.0;
    const double forceInwards = inwards * (dot(force, axes_.left) + wheel.load * dot(on.normal, axes_.left));
    const double forceForwards = dot(force, axes_.forward) + wheel.load * dot(on.normal, axes_.forward);
    // The engine's torque is held by the body, so its force acts at the wheel's centre. The brake's is held
    // by the hub.
    const double driving = std::abs(wheel.driveTorque);
    const double driven = driving > 0.0 ? (driving / (driving + wheel.brakeTorque)) *
                                              (on.along + on.waterDrag) * dot(on.forward, axes_.forward)
                                        : 0.0;
    const double pushInwards = inwards * dot(state_.push, axes_.left);
    const double pushForwards = dot(state_.push, axes_.forward);
    const double byLinks = forceInwards * stance.patchInwards +
                           (forceForwards - driven) * stance.patchForwards + driven * stance.hubForwards -
                           mass * (pushInwards * stance.hubInwards + pushForwards * stance.hubForwards);
    const double bySpring = wheel.springForce - byLinks;
    const double gained = (wheel.load * wheel.ground.normal.y - bySpring * axes_.up.y) / mass - kGravity;
    wheel.hubSpeed += gained * time;
    wheel.hubHeight += wheel.hubSpeed * time;
    const Vector3 onBody{wheel.load * wheel.ground.normal.x, bySpring * axes_.up.y,
                         wheel.load * wheel.ground.normal.z};
    addForce(onBody, wheel.mountPlace);
    addRoll(wheel, rollMoment(onBody, wheel.mountPlace));
}

void Vehicle::twistBody(double time) {
    const double front = twistFrontShare_;
    const double rear = 1.0 - front;
    const double moment = rear * frontRoll_ - front * rearRoll_;
    const double perInertia = 1.0 / js::max(1e-6, front * rear * inertia_.z);
    // Towards the end of the step, or so stiff a spring would blow up
    state_.bodyTwistSpeed =
        (state_.bodyTwistSpeed + time * perInertia * (moment - twistStiffness_ * state_.bodyTwist)) /
        (1.0 + time * twistDamping_ * perInertia + time * time * twistStiffness_ * perInertia);
    const double next = state_.bodyTwist + time * state_.bodyTwistSpeed;
    if (std::abs(next) > twistMost_) {
        state_.bodyTwist = js::sign(next) * twistMost_;
        state_.bodyTwistSpeed = 0.0;
    } else {
        state_.bodyTwist = next;
    }
}

/// The car's floor scraping over the road
void Vehicle::touchFloor(double time, bool first) {
    const AeroData::Plank plank = car_.aero.plank.value_or(
        AeroData::Plank{.height = car_.aero.floorHeight, .front = toFront_, .rear = -toRear_});
    if (car_.aero.skidBlocks) {
        touchSkidBlocks(time, first, plank);
        return;
    }
    for (std::size_t end = 0; end < 2; end++) {
        const Vector3 point =
            rotated({0.0, plank.height, end == 0 ? plank.front : plank.rear}, state_.orientation) + state_.position;
        Plane& plane = floorPlanes_[end];
        GroundHit hit;
        if (light && !first) {
            if (!plane.found)
                continue;
            hit.height = plane.at(point);
            hit.normal = plane.normal;
        } else {
            const bool found = ground_->at({point.x, point.z}, point.y + kLookFromFloor, hit);
            plane = {.found = found, .place = {point.x, point.z}, .height = hit.height, .normal = hit.normal};
            if (!found)
                continue;
        }
        const double into = hit.height - point.y;
        if (into <= 0.0)
            continue;
        const Vector3 speed = cross(state_.turning, point - state_.position) + state_.velocity;
        const double leaving = dot(speed, hit.normal);
        const double load = js::max(0.0, kFloorRate * into * hit.normal.y - kFloorDamping * leaving);
        Vector3 force = hit.normal * load;
        const Vector3 sliding = speed + hit.normal * -leaving;
        const double size = length(sliding);
        if (size > 1e-3)
            force += sliding * ((-kFloorFriction * load * js::min(1.0, size / 0.5)) / size);
        addForce(force, point);
    }
}

void Vehicle::touchSkidBlocks(double time, bool first, const AeroData::Plank& plank) {
    // Of the plank's width (m), and how far in the blocks go on hardening
    constexpr double kHalfWidth = 0.15;
    constexpr double kHardens = 0.025;
    const AeroData::SkidBlocks& data = *car_.aero.skidBlocks;
    std::array<Vector3, 4> points;
    std::array<GroundPoint, 4> places;
    double highest = -std::numeric_limits<double>::infinity();
    for (std::size_t k = 0; k < points.size(); k++) {
        points[k] = rotated({k % 2 == 0 ? kHalfWidth : -kHalfWidth, plank.height + 0.001 * state_.skidWear[k],
                             k < 2 ? plank.front : plank.rear},
                            state_.orientation) +
                    state_.position;
        places[k] = {points[k].x, points[k].z};
        highest = js::max(highest, points[k].y);
    }
    std::array<GroundHit, 4> hits;
    if (light && !first) {
        for (std::size_t k = 0; k < hits.size(); k++) {
            hits[k].height = floorPlanes_[k].at(points[k]);
            hits[k].normal = floorPlanes_[k].normal;
        }
    } else {
        unsigned found = 0;
        if (ground_->atOnce())
            found = ground_->atEach(places, highest + kLookFromFloor, hits, hits.size());
        else
            for (std::size_t k = 0; k < hits.size(); k++)
                if (ground_->at(places[k], points[k].y + kLookFromFloor, hits[k]))
                    found |= 1u << k;
        for (std::size_t k = 0; k < hits.size(); k++)
            floorPlanes_[k] = {.found = ((found >> k) & 1u) != 0,
                               .place = places[k],
                               .height = hits[k].height,
                               .normal = hits[k].normal};
    }
    for (std::size_t k = 0; k < points.size(); k++) {
        const Vector3& point = points[k];
        const Vector3& normal = hits[k].normal;
        const double into = hits[k].height - point.y;
        if (!floorPlanes_[k].found || hits[k].height > point.y + kLookFromFloor || into <= 0.0)
            continue;
        const Vector3 speed = cross(state_.turning, point - state_.position) + state_.velocity;
        const double leaving = dot(speed, normal);
        const double elastic =
            0.25 * (data.rate * into +
                    (data.hardening / data.growth) * (js::exp(data.growth * js::min(into, kHardens)) - 1.0));
        const double load = js::max(0.0, elastic * normal.y - 0.25 * data.damping * leaving);
        Vector3 force = normal * load;
        const Vector3 sliding = speed + normal * -leaving;
        const double size = length(sliding);
        if (size > 1e-3) {
            const double full = js::min(1.0, size / 0.5);
            force += sliding * ((-data.friction * load * full) / size);
            state_.skidWear[k] = js::min(data.thickness, state_.skidWear[k] + data.wear * data.friction *
                                                                                  load * size * time * 1e-6);
        }
        addForce(force, point);
    }
}

void Vehicle::move(double time) {
    const double sprung = sprungMass();
    Vector3& force = state_.force;
    state_.push = {force.x / mass_, force.y / sprung, force.z / mass_};
    // The wheels hold themselves up
    force.y -= sprung * kGravity;
    if (fuel_ > 0.0) {
        const FuelTank& tank = car_.chassis.fuelTank;
        state_.torque +=
            cross(rotated({0.0, tank.up, tank.forwards}, state_.orientation), {0.0, -fuel_ * kGravity, 0.0});
    }
    state_.velocity.x += (force.x / mass_) * time;
    state_.velocity.z += (force.z / mass_) * time;
    state_.velocity.y += (force.y / sprung) * time;
    const Vector3 before = state_.position;
    const Quaternion turnedBefore = state_.orientation;
    state_.position += state_.velocity * time;

    // Turning is worked out about the car's own axes, with the wheels as gyroscopes
    const Quaternion back = inverted(state_.orientation);
    Vector3 turning = rotated(state_.turning, back);
    const Vector3 torque = rotated(state_.torque, back);
    double wheelsX = 0.0;
    double wheelsZ = 0.0;
    for (const VehicleWheel& wheel : state_.wheels) {
        const double momentum = axle(wheel).wheelInertia * wheel.spin;
        wheelsX += momentum * js::cos(wheel.steer);
        wheelsZ -= momentum * js::sin(wheel.steer);
    }
    const Vector3 momentum{inertia_.x * turning.x + wheelsX, inertia_.y * turning.y,
                           inertia_.z * turning.z + wheelsZ};
    const Vector3 gyro = cross(turning, momentum);
    turning.x += ((torque.x - gyro.x) / inertia_.x) * time;
    turning.y += ((torque.y - gyro.y) / inertia_.y) * time;
    turning.z += ((torque.z - gyro.z) / inertia_.z) * time;
    state_.turning = rotated(turning, state_.orientation);

    Quaternion& q = state_.orientation;
    const Quaternion change = Quaternion{state_.turning.x * 0.5 * time, state_.turning.y * 0.5 * time,
                                         state_.turning.z * 0.5 * time, 0.0} *
                              q;
    q = normalized(Quaternion{q.x + change.x, q.y + change.y, q.z + change.z, q.w + change.w});
    for (VehicleWheel& wheel : state_.wheels)
        wheel.rotation = std::fmod(wheel.rotation + wheel.spin * time, 2.0 * std::numbers::pi);
    if (!held_)
        touchWalls(time, before, turnedBefore);
}

} // namespace lcd
