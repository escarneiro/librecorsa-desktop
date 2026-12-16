#include "core/jsmath.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>

// From the throttle to the wheels' spin

namespace lcd {

namespace {

/// Rounds in which the clutch, the differential and the brakes settle on their torques
constexpr int kRounds = 8;

/// The torque left on each of the engine's maps
constexpr std::array<double, 5> kMapTorque{1.0, 0.985, 0.96, 0.925, 0.87};

/// From this spin on, scrubbing tyres resist rolling fully (rad/s), and up to this slip, in peaks
constexpr double kScrubSpin = 20.0;
constexpr double kScrubSlip = 3.0;

/// Of a differential's ramp
double cotangent(double degrees) {
    return 1.0 / js::tan(js::max(5.0, degrees) * kRadians);
}

/// The friction of a differential's plates with its dial turned from where it usually is
double dialled(double friction, double level, double usual) {
    const auto factor = [](double at) { return 0.65 + ((std::clamp(at, 1.0, 12.0) - 1.0) / 11.0) * 0.7; };
    return std::clamp((friction * factor(level)) / factor(usual), 0.0, 1.0);
}

} // namespace

double Vehicle::engineRpm() const {
    return state_.drive.engineSpeed * kToRpm;
}

double Vehicle::ratio() const {
    const GearboxData& gearbox = car_.gearbox;
    const int gear = state_.drive.gear;
    if (gear > 0)
        return gearbox.ratios[static_cast<std::size_t>(gear) - 1] * gearbox.finalDrive;
    return gear < 0 ? -gearbox.reverse * gearbox.finalDrive : 0.0;
}

std::array<std::size_t, 2> Vehicle::driven() const {
    return car_.frontWheelDrive ? std::array<std::size_t, 2>{0, 1} : std::array<std::size_t, 2>{2, 3};
}

double Vehicle::drivenSpin() const {
    const auto [left, right] = driven();
    return 0.5 * (state_.wheels[left].spin + state_.wheels[right].spin);
}

/// The engine's in a gear, without slip of tyres or clutch
double Vehicle::roadRpm(int gear, double speed) const {
    if (gear < 1)
        return 0.0;
    const auto [left, right] = driven();
    const double radius =
        js::max(kLeastRadius,
                orElse(0.5 * (state_.wheels[left].rollingRadius + state_.wheels[right].rollingRadius), 0.35));
    return (speed / radius) * car_.gearbox.ratios[static_cast<std::size_t>(gear) - 1] *
           car_.gearbox.finalDrive * kToRpm;
}

/// The lowest that doesn't ask for the next
int Vehicle::gearForSpeed(double speed) const {
    const int most = static_cast<int>(car_.gearbox.ratios.size());
    for (int gear = 1; gear <= most; gear++)
        if (roadRpm(gear, speed) < car_.gearbox.shiftUp)
            return gear;
    return most;
}

void Vehicle::drive(double time, const DriverInput& input, const PerWheel& roadTorque) {
    Drivetrain& out = state_.drive;
    const double rpm = engineRpm();
    double clutch = closeClutch(input, rpm);
    if (rpm >= car_.gearbox.limiter)
        out.limiting = car_.engine.limiterCut;
    const Engine engine = runEngine(time, input, rpm, clutch);
    out.clutch = clutch;
    out.clutchSlip = out.gear != 0 && clutch > 0.02 && clutch < 0.99
                         ? std::clamp(std::abs(out.engineSpeed - drivenSpin() * ratio()) /
                                          js::max(50.0, car_.engine.idle * kFromRpm),
                                      0.0, 1.0)
                         : 0.0;
    const double efficiency = car_.gearbox.efficiency;
    engineWork_ += js::max(0.0, engine.torque * engine.speed);
    shaftWork_ += js::max(0.0, engine.torque * engine.speed * efficiency * clutch);
    parts_++;
    // Brakes by wire leave out what the engine does already
    const double byEngine =
        input.brake > 0.05 && car_.brakes.byWire
            ? (js::max(0.0, -engine.torque) * clutch * std::abs(ratio()) * efficiency) / 2.0
            : 0.0;
    brake(time, input, byEngine);
    turnWheels(time, engine, clutch, roadTorque);
}

/// How far the clutch is closed, from 0 to 1
double Vehicle::closeClutch(const DriverInput& input, double rpm) const {
    const int gear = state_.drive.gear;
    if (gear == 0)
        return 0.0;
    const double idle = car_.engine.idle;
    const double forwardRpm = drivenSpin() * ratio() * kToRpm;
    const double wheelRpm = std::abs(drivenSpin() * ratio()) * kToRpm;
    const ClutchData& data = car_.clutch;
    double bites = data.bites;
    if (data.launch && std::abs(gear) == 1)
        bites +=
            std::clamp((input.throttle - 0.2) / 0.6, 0.0, 1.0) * js::max(0.0, *data.launch - data.closes);
    const double closes = bites + (data.closes - data.bites);
    const double t = std::clamp((rpm - bites) / (closes - bites), 0.0, 1.0);
    double closed = wheelRpm >= closes ? 1.0 : t * t * (3.0 - 2.0 * t);
    // Open at a standstill until the driver wants to go
    if (forwardRpm < idle)
        closed *=
            js::max(std::clamp(input.throttle / 0.05, 0.0, 1.0), smoothStep(forwardRpm, 0.7 * idle, idle));
    return js::min(closed, std::clamp(1.0 - input.clutch, 0.0, 1.0));
}

Vehicle::Engine Vehicle::runEngine(double /*time*/, const DriverInput& input, double rpm,
                                   double& /*clutch*/) {
    const EngineData& data = car_.engine;
    Drivetrain& out = state_.drive;
    const double speed = js::max(50.0, out.engineSpeed);

    const int map = std::clamp(setup.engineMap, 1, 5);
    const double wetMap = map >= 4 ? (map - 3) * 0.35 : 0.0;
    const double lowGear = out.gear >= 1 && out.gear <= 4 ? (5 - out.gear) * 0.065 * wetMap : 0.0;
    const double exponent = (map >= 3 ? 1.0 + (map - 2) * 0.12 : 1.0) + lowGear;
    const double pedal = exponent > 1.0 ? js::pow(input.throttle, exponent) : input.throttle;
    double plate = throttle_.at(pedal);
    out.plate = plate;
    plate = js::max(out.plate, std::clamp((data.idle + 200.0 - rpm) / 800.0, 0.0, 0.15));
    if (out.limiting > 0.0)
        plate = 0.0;
    const double cut = std::clamp(1.0 - input.ignition, 0.0, 1.0);

    const double air = data.airShare != 0.0
                           ? 1.0 + data.airShare * (surroundings.airDensity / car_.aero.airDensity - 1.0)
                           : 1.0;
    const double forGear = torqueForGear_ && out.gear > 0 ? torqueForGear_->at(out.gear) : 1.0;
    const double most =
        (forGear * power_.at(rpm) * kMapTorque[static_cast<std::size_t>(map) - 1] * air * 1000.0) / speed;
    const double burning = plate * most * (1.0 - cut);
    const double overrun = (1.0 - plate) * overrun_.at(rpm) * setup.engineBraking;
    double torque = burning - overrun;
    if (torque > 0.0)
        torque *= damage.power;
    return {.torque = torque, .speed = speed};
}

void Vehicle::brake(double time, const DriverInput& input, double engineBraking) {
    const BrakeData& data = car_.brakes;
    const double set = clamp(data.frontShare + data.shareStep * setup.brakeShareSteps,
                             js::min(0.3, data.frontShare), js::max(0.8, data.frontShare));
    const double front =
        data.byWire || data.migration.most > 0.0 ? frontBrakeShare(set, input.brake, data.migration) : set;
    state_.drive.brakeShare = front;
    for (std::size_t i = 0; i < state_.wheels.size(); i++) {
        VehicleWheel& wheel = state_.wheels[i];
        const bool abs = input.brakes[i] < 0.999 && input.brake > 0.01;
        wheel.brakeLine =
            stepBrakePressure(wheel.brakeLine, input.brake * input.brakes[i], abs, brakeLags_, time);
        double wanted = wheel.brakeLine * data.most * (wheel.front ? front : 1.0 - front);
        if (wheel.front == car_.frontWheelDrive)
            wanted = js::max(0.0, wanted - engineBraking);
        wheel.discTorque = wanted * wheel.disc.grip;

        const TyreData& tyreData = tyre(wheel).data;
        const TyreForceData& force = tyreData.force;
        const double along = wheel.speedAlong;
        const double soft = 1.0 + tyreData.pressure.rollingGain *
                                      (tyreData.pressure.best / js::max(1.0, wheel.pressure) - 1.0);
        const double scrub = force.rollingSlipGain *
                             js::min(wheel.slip, force.rollingMaxSlip.value_or(kScrubSlip)) *
                             js::min(1.0, std::abs(wheel.spin) / kScrubSpin);
        const double rolling =
            (force.rollingResistance + force.rollingSpeedGain * along * along) * soft * (1.0 + scrub * soft);
        const double handbrake = wheel.front ? 0.0 : input.handbrake * data.handbrake;
        wheel.brakeTorque = wheel.discTorque + handbrake + wheel.load * rolling * wheel.rollingRadius;
    }
}

/// Finds the torques of the clutch, the differential and the brakes that hold everything together as far as
/// they can, and what the engine and the wheels turn at then. Torques add up over the part of a step, as
/// impulses (Nms).
void Vehicle::turnWheels(double time, const Engine& engine, double clutch, const PerWheel& roadTorque) {
    Drivetrain& out = state_.drive;
    std::array<VehicleWheel, 4>& wheels = state_.wheels;
    const auto [left, right] = driven();
    const double engineInertia = car_.engine.inertia;
    PerWheel inertia{};
    PerWheel spin{};
    for (std::size_t i = 0; i < wheels.size(); i++) {
        inertia[i] = axle(wheels[i]).wheelInertia;
        spin[i] = wheels[i].spin + (roadTorque[i] / inertia[i]) * time;
    }
    const double lost = 1.0 - (1.0 - car_.gearbox.efficiency) * clutch;
    double engineSpin = out.engineSpeed +
                        ((engine.torque > 0.0 ? engine.torque * lost : engine.torque) / engineInertia) * time;

    const double gear = ratio();
    const double half = 0.5 * gear;
    // What the clutch and the differential have to turn, and how far the shafts give way to them
    double clutchMass =
        gear != 0.0
            ? 1.0 / (1.0 / engineInertia + (half * half) / inertia[left] + (half * half) / inertia[right])
            : 0.0;
    double sideMass = 1.0 / (1.0 / inertia[left] + 1.0 / inertia[right]);
    double clutchSoftness = 0.0;
    double clutchPull = 0.0;
    double sideSoftness = 0.0;
    double sidePull = 0.0;
    const DifferentialData& data = car_.differential;
    if (data.shafts) {
        const double stiffness = data.shafts->stiffness;
        const double damping = data.shafts->damping;
        if (gear != 0.0) {
            const double rate = (2.0 * stiffness) / (gear * gear);
            const double both = (2.0 * damping) / (gear * gear) + time * rate;
            clutchSoftness = 1.0 / (time * both);
            clutchPull = (rate * gear * out.shaftTwist) / both;
            clutchMass = 1.0 / (1.0 / clutchMass + clutchSoftness);
        }
        const double both = 0.5 * damping + time * 0.5 * stiffness;
        sideSoftness = 1.0 / (time * both);
        sidePull = (0.5 * stiffness * -2.0 * out.shaftTwistDifference) / both;
        sideMass = 1.0 / (1.0 / sideMass + sideSoftness);
    }
    const double powerLock =
        dialled(data.power, setup.powerLock, 6.0) * data.faces * cotangent(data.powerRamp);
    const double coastLock =
        dialled(data.coast, setup.coastLock, 4.0) * data.faces * cotangent(data.coastRamp);

    PerWheel byBrakes{};
    double byClutch = 0.0;
    double bySides = 0.0;
    const double mostClutch = car_.clutch.most * clutch;
    const bool connected = mostClutch > 0.0 && gear != 0.0;
    out.locking = data.preload;
    for (int round = 0; round < kRounds; round++) {
        for (std::size_t i = 0; i < wheels.size(); i++) {
            const double most = wheels[i].brakeTorque * time;
            const double before = byBrakes[i];
            byBrakes[i] = std::clamp(before - spin[i] * inertia[i], -most, most);
            spin[i] += (byBrakes[i] - before) / inertia[i];
        }
        if (connected) {
            const double slip = engineSpin - half * (spin[left] + spin[right]);
            const double most = mostClutch * time;
            const double before = byClutch;
            byClutch =
                std::clamp(before - (slip + clutchPull + clutchSoftness * before) * clutchMass, -most, most);
            const double more = byClutch - before;
            engineSpin += more / engineInertia;
            spin[left] -= (half * more) / inertia[left];
            spin[right] -= (half * more) / inertia[right];
        }
        const double torque = (-byClutch / time) * gear;
        out.locking = data.preload + std::abs(torque) * (torque >= 0.0 ? powerLock : coastLock);
        const double slip = spin[left] - spin[right];
        const double most = out.locking * time;
        const double before = bySides;
        bySides = std::clamp(before - (slip + sidePull + sideSoftness * before) * sideMass, -most, most);
        const double more = bySides - before;
        spin[left] += more / inertia[left];
        spin[right] -= more / inertia[right];
    }

    if (data.shafts) {
        const double stiffness = data.shafts->stiffness;
        const double both = data.shafts->damping + time * stiffness;
        const double mean = connected ? -(byClutch / time) * half : 0.0;
        out.shaftTwist += (time * (mean - stiffness * out.shaftTwist)) / both;
        out.shaftTwistDifference += (time * (bySides / time - stiffness * out.shaftTwistDifference)) / both;
    }
    out.engineSpeed = js::max(0.0, engineSpin);
    for (std::size_t i = 0; i < wheels.size(); i++) {
        wheels[i].driveTorque = i == left || i == right ? -(byClutch / time) * half : 0.0;
        wheels[i].spin = spin[i];
    }
}

} // namespace lcd
