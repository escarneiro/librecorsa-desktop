#include "core/jsmath.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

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

/// The rev limiter takes the engine's drive away over this share of its speed, just below it, and lets the
/// engine brake over as much above it
constexpr double kLimiterBand = 0.003;

/// The least that a wastegate may be set to
constexpr double kLeastWastegate = 0.4;

// The coolant: the share of the engine's power that heats it, how much more of the air each step of the
// radiator lets through, how long it takes to warm up (s), and from where on the engine gives less (°C)
constexpr double kCoolantHeat = 0.6;
constexpr double kRadiatorStep = 0.12;
constexpr double kCoolantTime = 85.0;
constexpr double kCoolantHot = 112.0;

/// How far ahead a power cap looks, in parts of a step: a whole one, but with the lighter physics too, as in
/// the web
constexpr double kPartsAhead = 4.0;

/// The most of a hybrid's torque that its motor is taken to give, when traction control cuts the engine first
constexpr double kMotorsPart = 0.25;

/// The engine and a hybrid's motor under the cap `most`: one gives way to the other, and that one to the cap
void giveWay(double& engine, double& motor, double most, bool motorFirst) {
    if (!(engine + motor > most))
        return;
    if (motorFirst && motor > 0.0)
        motor = js::max(0.0, js::min(motor, most - js::max(0.0, engine)));
    engine = js::max(js::min(engine, 0.0), most - motor);
    motor = js::min(motor, most - engine);
}

/// Of a differential's ramp
double cotangent(double degrees) {
    return 1.0 / js::tan(js::max(5.0, degrees) * kRadians);
}

/// With four-wheel drive: the throttle from which on the coupling holds with all it has, and the brake that opens it
constexpr double kCouplingThrottle = 0.05;
constexpr double kCouplingBrake = 0.1;

// The parts of a corner, for a differential with one dial for each: pedals, and the front wheels' angle
// (degrees); and how long it takes to change over at speed (km/h)
constexpr double kBrakingFrom = 0.02;
constexpr double kBrakingFull = 0.2;
constexpr double kPowerFrom = 0.1;
constexpr double kPowerFull = 0.4;
constexpr double kTurnedFrom = 1.0;
constexpr double kTurnedFull = 6.0;
constexpr double kFastBlend = 20.0;

double between(double a, double b, double t) {
    return a + (b - a) * t;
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

double Vehicle::boostBar() const {
    const std::optional<TurboData>& turbo = car_.engine.turbo;
    if (!turbo)
        return 1.0;
    // A converted car's may never make any: its engine's data has the boost in it
    double bar = 1.0;
    const auto add = [&](const TurboData& one, double boost) {
        if (one.most > 0.0)
            bar += (one.gaugeMost * boost) / one.most;
    };
    add(*turbo, state_.drive.boost);
    for (std::size_t i = 0; i < car_.engine.moreTurbos.size(); i++)
        add(car_.engine.moreTurbos[i], state_.drive.moreBoosts[i]);
    return bar;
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

std::array<std::size_t, 2> Vehicle::notDriven() const {
    return car_.frontWheelDrive ? std::array<std::size_t, 2>{2, 3} : std::array<std::size_t, 2>{0, 1};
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
    const double before = out.engineSpeed;
    const double rpm = engineRpm();
    const double speed = js::max(50.0, out.engineSpeed);
    const double idle = car_.engine.idle * kFromRpm;
    const double dies = stallRpm(car_.engine.idle) * kFromRpm;
    if (!ownClutch())
        out.engineSpeed = endStall(out.stall, out.engineSpeed, idle);
    runElectric(time);
    // Whatever has dragged it down, the starter gets it going again
    if (!ownClutch() && !out.electric && out.engineSpeed < dies)
        out.engineSpeed = idle;
    double clutch = closeClutch(input, rpm);
    if (ownClutch())
        out.engineSpeed = stepStall(out.stall,
                                    {.time = time,
                                     .inGear = out.gear != 0,
                                     .clutch = clutch,
                                     .pedal = input.clutch,
                                     .throttle = input.throttle,
                                     .byWheels = drivenSpin() * ratio(),
                                     .idle = idle,
                                     .dies = dies},
                                    out.engineSpeed);
    if (limiterShare(rpm) < 1.0)
        out.limiting = car_.engine.limiterCut;
    const Engine engine = runEngine(time, input, rpm, speed, clutch);
    out.clutch = clutch;
    out.clutchSlip =
        out.gear != 0 && clutch > 0.02 && clutch < 0.99
            ? std::clamp(std::abs(out.engineSpeed - drivenSpin() * ratio()) / js::max(50.0, idle), 0.0, 1.0)
            : 0.0;
    const double efficiency = car_.gearbox.efficiency;
    engineWork_ += js::max(0.0, engine.ownTorque * engine.speed);
    shaftWork_ += js::max(0.0, engine.torque * engine.speed * efficiency * clutch);
    parts_++;
    // Brakes by wire leave out what the engine does already
    const double byEngine =
        (input.brake > 0.05 || lifts_) && car_.brakes.byWire
            ? (js::max(0.0, -engine.torque) * clutch * std::abs(ratio()) * efficiency) / 2.0
            : 0.0;
    brake(time, input, byEngine);
    lockByBrakes(engine.torque > 0.0);
    turnWheels(time, engine, clutch, input, roadTorque);
    if (formulaMode())
        useFormulaBattery(time);
    else
        useBattery(time);
    gained_ = out.engineSpeed - before;
    if (powerCap_)
        out.gained = gained_;
}

double Vehicle::mostTorque(double rpm, double speed) const {
    // Where the engine will be at the end of the step, as it revs up with the wheels spinning
    const double gained = js::max(0.0, state_.drive.gained);
    const double ahead = (speed + gained * kPartsAhead) * kToRpm;
    const double share = powerCapForSpeed_ ? powerCapForSpeed_->at(length(state_.velocity) * 3.6) : 1.0;
    const double most = js::min(powerCap_->at(rpm), powerCap_->at(ahead)) * share * 1000.0;
    return most / ((speed + gained) * car_.gearbox.efficiency);
}

/// From a crawl out of the box the motor drives alone. The engine starts when the car has gone steadily for a
/// while (at the pits' speed limit), or too fast, or the battery runs low, and runs until it is out of the
/// pits.
void Vehicle::runElectric(double time) {
    if (!car_.hybrid || !car_.hybrid->pitLane)
        return;
    const HybridData::PitLane& data = *car_.hybrid->pitLane;
    Drivetrain& out = state_.drive;
    const bool inPits = std::ranges::count_if(state_.wheels, [](const VehicleWheel& wheel) {
                            return wheel.ground.surface == Surface::PitLane;
                        }) >= 2;
    const double speed = length(state_.velocity) * 3.6;
    const double charge = out.battery / js::max(1.0, car_.hybrid->capacity);
    if (!inPits)
        out.startedInPits = false;
    if (out.electric) {
        const double change = std::abs(speed - out.paceBefore) / 3.6 / js::max(1e-6, time);
        out.steady = speed >= data.speed && change < 0.6 ? out.steady + time : 0.0;
        if (out.steady >= data.seconds || speed > data.most || charge <= data.leastCharge)
            out.startedInPits = true;
    }
    out.paceBefore = speed;
    const bool before = out.electric;
    out.electric = (before || speed < data.speed) && inPits && out.gear >= 0 && !ownClutch() &&
                   !out.stall.stalled && !out.startedInPits && charge > data.leastCharge &&
                   speed <= data.most;
    if (out.electric)
        return;
    out.steady = 0.0;
    if (before)
        out.engineSpeed = js::max(out.engineSpeed, car_.engine.idle * kFromRpm);
}

/// A hybrid under a power cap cuts the engine's ignition first, by what the engine gives of the torque, and
/// then its motor, which is the smoother one. Others have both cut alike.
Vehicle::Shares Vehicle::shareCut(double time, const DriverInput& input, double cut, bool shifting) {
    Shares out{1.0 - cut, 1.0 - cut};
    if (!car_.hybrid)
        return out;
    Drivetrain& drive = state_.drive;
    if (powerCap_ && !shifting && cut > 0.0) {
        const double engine = js::max(0.0, drive.engineUncut);
        const double motor = js::max(0.0, drive.motorUncut);
        const double part = engine + motor > 1.0 ? js::min(kMotorsPart, motor / (engine + motor)) : 0.0;
        out.engine = js::max(0.0, 1.0 - cut / (1.0 - part));
        out.motor = cut <= 1.0 - part ? 1.0 : js::max(0.0, (1.0 - cut) / js::max(1e-6, part));
    }
    if (const std::optional<HybridData::Calm>& calm = car_.hybrid->calm) {
        const bool slow = input.throttle > 0.1 && input.brake < 0.02 && !shifting && drive.shifting <= 0.0 &&
                          length(state_.velocity) * 3.6 < calm->below &&
                          drive.engineUncut + drive.motorUncut > 0.0;
        drive.motorShare =
            slow ? drive.motorShare + (out.motor - drive.motorShare) *
                                          (1.0 - js::exp(-2.0 * std::numbers::pi * calm->rate * time))
                 : out.motor;
        out.motor = drive.motorShare;
    }
    return out;
}

double Vehicle::motorTorque(const DriverInput& input, double rpm, const Engine& engine, double clutch,
                            double share, double missing) const {
    const HybridData& data = *car_.hybrid;
    const Drivetrain& drive = state_.drive;
    if (!(clutch > 0.9 && drive.gear > 0 && !drive.stall.stalled))
        return 0.0;
    const double dial = setup.motorDrive.value_or(data.driveDial.start()) * 1000.0;
    if (input.brake > 0.05) {
        if (drive.battery / data.capacity >= 1.0)
            return 0.0;
        const double back = setup.motorCharge.value_or(data.chargeDial.start()) * 1000.0;
        double power = -js::min(data.mostCharge, back) * js::min(1.0, input.brake * 3.0);
        // So that wet rear wheels don't lock
        if (const double wet = surroundings.wetness; wet > 0.0)
            power *= js::max(0.35, (1.0 - 0.32 * wet) *
                                       (1.0 - 0.18 * js::min(1.5, std::abs(state_.lateralG)) * wet));
        // None from a car that has blown up, whose numbers aren't numbers
        if (!(power < 0.0))
            return 0.0;
        double most = motor_->charge.at(rpm);
        // Brakes by wire never let it brake its axle with more than the pedal asks for
        if (const double gear = ratio(); car_.brakes.byWire && gear != 0.0) {
            const double asked = 2.0 * input.brake * car_.brakes.most * (1.0 - frontShareOfBrakes(input));
            most = js::min(most, js::max(0.0, asked / (std::abs(gear) * car_.gearbox.efficiency) -
                                                  js::max(0.0, -engine.torque)));
        }
        return -js::min(-power / engine.speed, most);
    }
    const double speed = length(state_.velocity) * 3.6;
    double power = 0.0;
    if (drive.electric) {
        if (!(input.throttle > 0.02 && drive.battery > 0.0))
            return 0.0;
        power = data.mostDrive * input.throttle;
    } else {
        if (!(input.throttle > 0.05 && speed >= data.leastSpeed && drive.battery > 0.0 && dial > 0.0))
            return 0.0;
        power = js::min(data.mostDrive, dial) * motor_->forGear.at(drive.gear) * input.throttle;
    }
    const double most = motor_->drive.at(rpm);
    double torque = power > 0.0 ? js::min(power / engine.speed, most) * share : 0.0;
    // It makes up for what the turbos haven't got yet
    if (missing > 0.0) {
        const double fills = js::min(data.mostDrive, dial) * motor_->forGear.at(drive.gear);
        torque = js::max(torque, js::min(js::min(most, fills / engine.speed) * share, torque + missing));
    }
    return torque > 0.0 ? torque * (limiterShare(rpm) * damage.power) : torque;
}

/// By what the motor did in this part of the step
void Vehicle::useBattery(double time) {
    if (!car_.hybrid)
        return;
    const HybridData& data = *car_.hybrid;
    Drivetrain& out = state_.drive;
    const double power = out.motorTorque * out.engineSpeed;
    if (power > 0.0) {
        const double wanted = (power / data.driveEfficiency) * time;
        double share = 1.0;
        if (wanted > out.battery) {
            share = js::max(0.0, out.battery) / wanted;
            out.motorTorque *= share;
            out.motorUncut *= share;
        }
        out.battery = js::max(0.0, out.battery - ((power * share) / data.driveEfficiency) * time);
    } else if (power < 0.0) {
        out.battery = js::min(data.capacity, out.battery + -power * data.chargeEfficiency * time);
    }
}

/// Flat out at 80 m/s on a mild day the radiator as it is holds it 80 K above the air
void Vehicle::warmCoolant(double time) {
    if (!car_.aero.cooling)
        return;
    Drivetrain& out = state_.drive;
    const double along = js::max(0.0, dot(state_.velocity, axes_.forward));
    const double open = js::max(0.2, 1.0 + kRadiatorStep * setup.radiatorSteps);
    const double usual = (kCoolantHeat * peakPower_) / (80.0 * 1.45);
    const double sheds = usual * open * (0.25 + 0.75 * js::min(1.6, along / 50.0));
    const double heat = kCoolantHeat * out.enginePower +
                        0.04 * peakPower_ * (engineRpm() / js::max(1.0, car_.gearbox.limiter));
    const double capacity = kCoolantTime * usual;
    out.coolant += ((heat - sheds * (out.coolant - surroundings.air)) / capacity) * time;
}

double Vehicle::coolantShare() const {
    const double hot = state_.drive.coolant;
    if (!car_.aero.cooling || hot <= kCoolantHot)
        return 1.0;
    return js::max(0.82, 1.0 - 0.015 * (hot - kCoolantHot));
}

/// How far the clutch is closed, from 0 to 1
double Vehicle::closeClutch(const DriverInput& input, double rpm) const {
    const Drivetrain& drive = state_.drive;
    const std::optional<double>& neutral = car_.gearbox.upNeutral;
    if (drive.gear == 0 || (neutral && drive.sinceUp < *neutral))
        return 0.0;
    // The motor turns with the gearbox
    if (drive.electric)
        return 1.0;
    if (!ownClutch())
        return js::min(closeClutchByItself(input, rpm), std::clamp(1.0 - input.clutch, 0.0, 1.0));

    double closed = pedalClutch(input.clutch);
    const double idle = car_.engine.idle;
    const double byWheels = drivenSpin() * ratio() * kToRpm;
    if (car_.clutch.antiStall && byWheels < idle) {
        const double dies = stallRpm(idle);
        closed *= js::max(
            smoothStep(byWheels, 0.7 * idle, idle),
            js::min(std::clamp(input.throttle / 0.05, 0.0, 1.0), smoothStep(rpm, dies, 0.5 * (dies + idle))));
    }
    return closed;
}

double Vehicle::closeClutchByItself(const DriverInput& input, double rpm) const {
    const double idle = car_.engine.idle;
    const double byWheels = drivenSpin() * ratio() * kToRpm;
    const ClutchData& data = car_.clutch;
    double bites = data.bites;
    if (data.launch && std::abs(state_.drive.gear) == 1)
        bites +=
            std::clamp((input.throttle - 0.2) / 0.6, 0.0, 1.0) * js::max(0.0, *data.launch - data.closes);
    const double closes = bites + (data.closes - data.bites);
    const double t = std::clamp((rpm - bites) / (closes - bites), 0.0, 1.0);
    const double closed = byWheels >= closes ? 1.0 : t * t * (3.0 - 2.0 * t);
    // Open at a standstill until the driver wants to go. Asked this way round, wheels that turn at no number at all
    // (before a car that has blown up is put down again) leave the clutch, the engine and the fuel as they are
    if (byWheels < idle)
        return closed *
               js::max(std::clamp(input.throttle / 0.05, 0.0, 1.0), smoothStep(byWheels, 0.7 * idle, idle));
    return closed;
}

/// Still between the gears, on a gearbox that opens its clutch for it
bool Vehicle::shiftingDown() const {
    const Drivetrain& drive = state_.drive;
    return car_.gearbox.down && drive.sinceDown < car_.gearbox.down->clutchUntil &&
           drive.sinceDown < drive.sinceUp;
}

/// The throttle plate, from 0 to 1
double Vehicle::openThrottle(double time, const DriverInput& input, double rpm, double speed,
                             bool shiftingDown) {
    const EngineData& data = car_.engine;
    Drivetrain& out = state_.drive;
    const int map = std::clamp(setup.engineMap, 1, 5);
    const double wetMap =
        js::max(data.softInWet ? surroundings.wetness : 0.0, map >= 4 ? (map - 3) * 0.35 : 0.0);
    const double lowGear = out.gear >= 1 && out.gear <= 4 ? (5 - out.gear) * 0.065 * wetMap : 0.0;
    const double exponent = (map >= 3 ? 1.0 + (map - 2) * 0.12 : 1.0) + lowGear;
    double plate = throttle_.at(exponent > 1.0 ? js::pow(input.throttle, exponent) : input.throttle);

    /// One of the engine
    const double turn = 60.0 / js::max(rpm, data.idle);
    if (shiftingDown && car_.gearbox.down->blip && !out.stall.stalled &&
        out.sinceDown < js::max(car_.gearbox.down->neutralUntil, car_.gearbox.down->clutchFrom)) {
        // To the speed that the lower gear asks for, less what the plate open now still adds
        const double wanted = js::min(std::abs(drivenSpin() * ratio()) * kToRpm, car_.gearbox.limiter);
        const double empties = (data.response ? data.response->fall : 0.0) + turn;
        const double gains =
            ((out.plate * power_.at(rpm) * 1000.0) / speed / data.inertia) * empties * kToRpm;
        const GearboxData::DownShift::Blip& blip = *car_.gearbox.down->blip;
        if (rpm + gains < wanted)
            plate = js::max(plate, blip.throttle * js::min(1.0, out.sinceDown / js::max(1e-6, blip.rise)));
    }
    if (out.stall.stalled) {
        out.plate = 0.0;
        return 0.0;
    }
    if (data.response) {
        const double lag = (plate > out.plate ? data.response->rise : data.response->fall) + turn;
        out.plate += (plate - out.plate) * js::min(1.0, time / lag);
    } else {
        out.plate = plate;
    }
    const double running = ownClutch() ? smoothStep(rpm, stallRpm(data.idle), data.idle * 0.75) : 1.0;
    return js::max(out.plate, std::clamp((data.idle + 200.0 - rpm) / 800.0, 0.0, 0.15) * running);
}

double Vehicle::wastegate() const {
    return std::clamp(setup.wastegate, kLeastWastegate, 1.0);
}

Vehicle::Boosted Vehicle::torqueForBoost(double rpm, double plate) const {
    const std::optional<TurboData>& turbo = car_.engine.turbo;
    if (!turbo)
        return {};
    // The first one's law is that of them all
    const bool inLaw = turbo->throttleInLaw;
    double steady = 0.0;
    double made = 0.0;
    double asked = 0.0;
    const auto add = [&](const TurboData& one, double boost) {
        const double most = one.most * wastegate();
        const double full = one.steadyBoost(rpm);
        steady += full;
        // One that still turns faster than the throttle asks for gives no more
        const double wanted = js::min(most, inLaw ? one.askedBoost(rpm, plate) : full * plate);
        asked += wanted;
        made += js::min(boost, wanted);
    };
    add(*turbo, state_.drive.boost);
    for (std::size_t i = 0; i < car_.engine.moreTurbos.size(); i++)
        add(car_.engine.moreTurbos[i], state_.drive.moreBoosts[i]);
    const double lost = js::max(0.0, asked - made);
    if (inLaw)
        return {(1.0 + made) / (1.0 + steady), lost / (1.0 + steady)};
    return {js::min(1.0, (1.0 + made) / (1.0 + steady * plate)), lost / (1.0 + steady * plate)};
}

/// Moves the turbos' boost on towards what the engine's air asks for
void Vehicle::spool(double time) {
    if (!car_.engine.turbo)
        return;
    Drivetrain& out = state_.drive;
    const double rpm = engineRpm();
    const double plate = js::max(out.plate, out.chargingPlate);
    const auto move = [&](const TurboData& turbo, double& boost) {
        double wanted = out.electric ? 0.0 : js::min(turbo.most * wastegate(), turbo.askedBoost(rpm, plate));
        if (const std::optional<TurboData::AntiLag>& keep = turbo.antiLag;
            keep && !out.electric && out.gear > 0 && rpm > keep->leastRpm && out.plate < keep->belowPlate)
            wanted = js::max(wanted, keep->boost);
        // The more exhaust there is, the faster it spools up
        const double lag = wanted > boost ? (turbo.spoolUp * turbo.spoolRpm) / js::max(rpm, car_.engine.idle)
                                          : turbo.spoolDown;
        const double moved = boost + (wanted - boost) * js::min(1.0, time / js::max(1e-6, lag));
        boost = std::isfinite(moved) ? moved : 0.0;
    };
    if (const FormulaEnergy::Mode* mode = formulaMode();
        mode && car_.hybrid->formula->onTurbo && out.battery > 0.0 && mode->share > 0.0)
        spinTurbo(time);
    else
        move(*car_.engine.turbo, out.boost);
    for (std::size_t i = 0; i < car_.engine.moreTurbos.size(); i++)
        move(car_.engine.moreTurbos[i], out.moreBoosts[i]);
}

/// Of the engine's drive, that the rev limiter leaves
double Vehicle::limiterShare(double rpm) const {
    const double limiter = car_.gearbox.limiter;
    return std::clamp((limiter - rpm) / (kLimiterBand * limiter), 0.0, 1.0);
}

/// @param clutch opened further while shifting down
Vehicle::Engine Vehicle::runEngine(double time, const DriverInput& input, double rpm, double speed,
                                   double& clutch) {
    const EngineData& data = car_.engine;
    const GearboxData& gearbox = car_.gearbox;
    Drivetrain& out = state_.drive;
    const bool stalled = out.stall.stalled;
    const bool down = shiftingDown();
    const bool upCut = gearbox.upCut && out.sinceUp < *gearbox.upCut;
    double plate = openThrottle(time, input, rpm, speed, down);
    if (upCut && gearbox.upCutByPedal)
        plate = 0.0;
    const double cut = upCut ? 1.0 : std::clamp(1.0 - input.ignition, 0.0, 1.0);

    const double air = data.airShare != 0.0
                           ? 1.0 + data.airShare * (surroundings.airDensity / car_.aero.airDensity - 1.0)
                           : 1.0;
    double ram = 1.0;
    if (data.ramAir != 0.0) {
        const double ahead = js::max(0.0, dot(state_.velocity - surroundings.wind, axes_.forward));
        ram = 1.0 + data.ramAir * ((0.5 * surroundings.airDensity * ahead * ahead) / 1000.0);
    }
    const double forGear = torqueForGear_ && out.gear > 0 ? torqueForGear_->at(out.gear) : 1.0;
    const double map = kMapTorque[static_cast<std::size_t>(std::clamp(setup.engineMap, 1, 5)) - 1];
    const double dies = stallRpm(data.idle);
    const double labouring = stalled                     ? 0.0
                             : ownClutch() && rpm < dies ? std::clamp(rpm / dies, 0.0, 1.0)
                                                         : 1.0;
    const double most = (limiterShare(rpm) * labouring * forGear * power_.at(rpm) * map * air * ram *
                         coolantShare() * 1000.0) /
                        speed;
    const Shares left = shareCut(time, input, cut, upCut);
    const double full = plate * most;
    const double burning = full * left.engine;
    const double stopping = stalled ? std::clamp(out.engineSpeed / 30.0, 0.0, 1.0) : 1.0;
    // Past the limiter nothing burns, whatever the throttle
    const double past = std::clamp((rpm - gearbox.limiter) / (kLimiterBand * gearbox.limiter), 0.0, 1.0);
    const Boosted boosted = torqueForBoost(rpm, plate);
    const FormulaEnergy::Mode* mode = formulaMode();
    const double drag = js::max(1.0 - plate, past) * overrun_.at(rpm) * (mode ? mode->overrun : 1.0) *
                        setup.engineBraking * stopping;
    double missing = burning * boosted.missing;
    const auto made = [&](double burns) {
        double torque = burns * boosted.share - drag;
        if (out.shifting > 0.0 && torque > 0.0 && !down)
            torque *= gearbox.shiftTorque;
        if (torque > 0.0)
            torque *= damage.power;
        return torque;
    };
    double torque = made(burning);
    if (out.shifting > 0.0 && burning * boosted.share - drag > 0.0 && !down)
        missing *= gearbox.shiftTorque;

    if (out.gear != 0 && down) {
        const double byWheels = std::abs(drivenSpin() * ratio()) * kToRpm;
        const double from = js::max(gearbox.down->neutralUntil, gearbox.down->clutchFrom);
        const double until = gearbox.down->clutchUntil;
        if (out.sinceDown >= from && std::abs(rpm - byWheels) < 0.02 * js::max(rpm, byWheels))
            out.sinceDown = until;
        else
            clutch = js::min(
                clutch, out.sinceDown < from ? 0.0 : (out.sinceDown - from) / js::max(1e-6, until - from));
    }
    double motor = 0.0;
    double uncut = 0.0;
    double motorUncut = 0.0;
    if (car_.hybrid) {
        uncut = made(full);
        if (out.electric)
            torque = uncut = missing = 0.0;
        const Engine now{.torque = torque, .speed = speed};
        if (mode) {
            burnExhaust(rpm, plate, clutch, upCut);
            Burning burns{.time = time,
                          .rpm = rpm,
                          .speed = speed,
                          .clutch = clutch,
                          .plate = plate,
                          .most = most,
                          .engineShare = left.engine,
                          .motorShare = left.motor,
                          .missing = missing,
                          .upCut = upCut,
                          .torque = torque,
                          .uncut = uncut};
            motor = formulaTorque(input, burns);
            torque = burns.torque;
            uncut = burns.uncut;
        } else {
            motor = motorTorque(input, rpm, now, clutch, left.motor, missing);
        }
        motorUncut = left.motor > 0.05 ? js::max(0.0, motor) / left.motor : out.motorUncut;
    }
    if (powerCap_) {
        const double cap = mostTorque(rpm, speed);
        const bool saves = car_.hybrid && out.battery / car_.hybrid->capacity < car_.hybrid->wantedCharge;
        giveWay(torque, motor, cap, saves);
        // As if nothing were cut, the engine gives way: the motor fills in again what the cut takes from it
        giveWay(uncut, motorUncut, cap, false);
    }
    if (car_.hybrid) {
        out.motorTorque = motor;
        out.engineUncut = uncut;
        out.motorUncut = motorUncut;
    }
    return {.torque = car_.hybrid ? torque + motor : torque, .ownTorque = torque, .speed = speed};
}

double Vehicle::frontShareOfBrakes(const DriverInput& input) const {
    const BrakeData& data = car_.brakes;
    const FormulaEnergy::Mode* mode = formulaMode();
    const double set =
        clamp(data.frontShare + data.shareStep * ((mode ? mode->brakeSteps : 0.0) + setup.brakeShareSteps),
              js::min(0.3, data.frontShare), js::max(0.88, data.frontShare));
    BrakeMigration migration = data.migration;
    migration.most = setup.brakeMigration.value_or(data.migration.most);
    // Electronics that share out the brakes take the driver's steps on top
    return controlled_.brakeShare
               ? std::clamp(*controlled_.brakeShare + data.shareStep * setup.brakeShareSteps, 0.0, 1.0)
           : data.byWire || migration.most > 0.0 ? frontBrakeShare(set, input.brake, migration)
                                                 : set;
}

void Vehicle::brake(double time, const DriverInput& input, double engineBraking) {
    const BrakeData& data = car_.brakes;
    const double front = frontShareOfBrakes(input);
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
    if (controlled_.turningBrake != 0.0)
        state_.wheels[controlled_.turningBrake > 0.0 ? 3 : 2].brakeTorque += std::abs(controlled_.turningBrake);
}

void Vehicle::lockByBrakes(bool power) {
    const std::optional<DifferentialData::ByBrakes>& data = car_.differential.byBrakes;
    if (!data)
        return;
    const DifferentialData::ByBrakes::Map& map = power ? data->power : data->coast;
    const auto hold = [&](const std::array<std::size_t, 2>& pair) {
        VehicleWheel& left = state_.wheels[pair[0]];
        VehicleWheel& right = state_.wheels[pair[1]];
        const double a = std::abs(left.spin);
        const double b = std::abs(right.spin);
        const double faster = js::max(a, b) / js::max(1.0, js::min(a, b)) - 1.0;
        const double share = std::clamp((faster - map.from) / js::max(1e-6, map.full - map.from), 0.0, 1.0);
        (a > b ? left : right).brakeTorque += share * map.most;
    };
    hold(driven());
    if (car_.fourWheelDrive)
        hold(notDriven());
}

std::array<double, 2> Vehicle::platesOf(const DriverInput& input) const {
    const DifferentialData& data = car_.differential;
    const double in = setup.coastLock.value_or(data.in);
    const double out = setup.powerLock.value_or(data.out);
    if (!data.dialsUntil && !data.coastBraking)
        return {dialled(data.power, out, data.out), dialled(data.coast, in, data.in)};
    // A light pedal with the wheels turned stays with the middle until the pedal commits
    const double turned = smoothStep(std::abs(input.steer) * lock() * kDegrees, kTurnedFrom, kTurnedFull);
    const double braking = smoothStep(input.brake, kBrakingFrom, kBrakingFull);
    const double power = smoothStep(input.throttle, kPowerFrom, kPowerFull);
    double entry = braking * (1.0 - turned * (1.0 - braking));
    double exit = power * (1.0 - turned * (1.0 - power)) * (1.0 - braking);
    if (!data.dialsUntil)
        return {dialled(data.power, out, data.out),
                dialled(between(data.coast, *data.coastBraking, entry), in, data.in)};
    // And at a standstill, for the start
    const double speed = length(state_.velocity) * 3.6;
    const double fast =
        speed < 1.0 ? 1.0 : smoothStep(speed, *data.dialsUntil - kFastBlend, *data.dialsUntil + kFastBlend);
    entry *= 1.0 - fast;
    exit = js::max(exit, fast);
    const auto friction = [](double dial) { return (std::clamp(dial, 1.0, 12.0) - 1.0) / 11.0; };
    const double middle = friction(setup.midLock.value_or(data.middle));
    return {between(middle, friction(out), exit), between(middle, friction(in), entry)};
}

/// Finds the torques of the clutch, the differentials, the coupling and the brakes that hold everything
/// together as far as they can, and what the engine and the wheels turn at then. Torques add up over the part
/// of a step, as impulses (Nms).
void Vehicle::turnWheels(double time, const Engine& engine, double clutch, const DriverInput& input,
                         const PerWheel& roadTorque) {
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
    const auto [withPower, without] = platesOf(input);
    const double powerLock = withPower * data.faces * cotangent(data.powerRamp);
    const double coastLock = without * data.faces * cotangent(data.coastRamp);

    // The coupling of a four-wheel drive is a damper that helps the engine, and on some cars its braking
    // without throttle, and the other axle's differential
    const std::optional<FourWheelDrive>& four = car_.fourWheelDrive;
    const auto [otherLeft, otherRight] = notDriven();
    double coupling = 0.0;
    double couplingMass = 0.0;
    double couplingSoftness = 0.0;
    double mostBackwards = 0.0;
    double mostForwards = 0.0;
    double otherSides = 0.0;
    double otherMass = 0.0;
    double otherPower = 0.0;
    double otherCoast = 0.0;
    if (four) {
        couplingSoftness = 1.0 / (time * js::max(1e-6, four->slope));
        couplingMass = 1.0 / (0.25 * (1.0 / inertia[otherLeft] + 1.0 / inertia[otherRight] + 1.0 / inertia[left] +
                                      1.0 / inertia[right]) +
                              couplingSoftness);
        const double held = std::clamp(input.throttle / kCouplingThrottle, 0.0, 1.0) *
                            std::clamp(1.0 - input.brake / kCouplingBrake, 0.0, 1.0);
        const double most = (couplingByGear_ && out.gear > 0 ? couplingByGear_->at(out.gear) : four->most) * held * time;
        const double mostOverrun =
            four->mostOverrun * (1.0 - std::clamp(input.throttle / kCouplingThrottle, 0.0, 1.0)) * time;
        mostBackwards = -(gear < 0.0 ? most : mostOverrun);
        mostForwards = gear < 0.0 ? mostOverrun : most;
        const DifferentialData& other = four->differential;
        otherMass = 1.0 / (1.0 / inertia[otherLeft] + 1.0 / inertia[otherRight]);
        otherPower = other.power * other.faces * cotangent(other.powerRamp);
        otherCoast = other.coast * other.faces * cotangent(other.coastRamp);
    }

    PerWheel byBrakes{};
    double byClutch = 0.0;
    double bySides = 0.0;
    const double mostClutch = car_.clutch.most * clutch;
    const bool connected = mostClutch > 0.0 && gear != 0.0;
    // The garage's change to the preload stays on top of what electronics set
    const double preload = data.preload + controlled_.locking.value_or(0.0);
    out.locking = preload;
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
        if (four) {
            const double slip = 0.5 * (spin[otherLeft] + spin[otherRight]) - 0.5 * (spin[left] + spin[right]);
            const double before = coupling;
            coupling = std::clamp(before - (slip + couplingSoftness * before) * couplingMass, mostBackwards,
                                  mostForwards);
            const double more = 0.5 * (coupling - before);
            spin[otherLeft] += more / inertia[otherLeft];
            spin[otherRight] += more / inertia[otherRight];
            spin[left] -= more / inertia[left];
            spin[right] -= more / inertia[right];
        }
        double torque = (-byClutch / time) * gear;
        if (four)
            torque -= coupling / time;
        out.locking = preload + std::abs(torque) * (torque >= 0.0 ? powerLock : coastLock);
        const double slip = spin[left] - spin[right];
        const double most = out.locking * time;
        const double before = bySides;
        bySides = std::clamp(before - (slip + sidePull + sideSoftness * before) * sideMass, -most, most);
        const double more = bySides - before;
        spin[left] += more / inertia[left];
        spin[right] -= more / inertia[right];
        if (four) {
            const double given = (gear < 0.0 ? -coupling : coupling) / time;
            out.coupledLocking =
                four->differential.preload + std::abs(given) * (given >= 0.0 ? otherPower : otherCoast);
            const double mostHere = out.coupledLocking * time;
            const double was = otherSides;
            otherSides = std::clamp(was - (spin[otherLeft] - spin[otherRight]) * otherMass, -mostHere, mostHere);
            const double added = otherSides - was;
            spin[otherLeft] += added / inertia[otherLeft];
            spin[otherRight] -= added / inertia[otherRight];
        }
    }
    if (four)
        out.coupled = coupling / time;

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
    if (four) {
        const double each = (0.5 * coupling) / time;
        wheels[left].driveTorque -= each;
        wheels[right].driveTorque -= each;
        wheels[otherLeft].driveTorque = each;
        wheels[otherRight].driveTorque = each;
    }
}

} // namespace lcd
