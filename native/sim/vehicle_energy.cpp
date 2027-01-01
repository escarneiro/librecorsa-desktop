#include "core/jsmath.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>

// A Formula 1 car's hybrid drive (the web's `VehiclePhysics.ts`): the motor on the crankshaft, what its
// battery may give and take in a lap, up to 2025 the motor on the turbo, and the rules of 2026

namespace lcd {

const FormulaEnergy::Mode* Vehicle::formulaMode() const {
    return car_.hybrid && car_.hybrid->formula ? &car_.hybrid->formula->mode(setup.energyMode) : nullptr;
}

/// What the motor on the turbo makes of the exhaust: with the throttle open, in gear, and while the engine
/// burns
void Vehicle::burnExhaust(double rpm, double plate, double clutch, bool upCut) {
    Drivetrain& drive = state_.drive;
    const std::optional<FormulaEnergy::OnTurbo>& data = car_.hybrid->formula->onTurbo;
    const bool coupled = clutch > 0.9 && drive.gear > 0 && !drive.stall.stalled;
    drive.turboMotor =
        data && coupled && !upCut && drive.limiting <= 0.0 && plate > 0.15
            ? data->most * motor_->exhaust->at(rpm) * std::clamp((plate - 0.15) / 0.85, 0.0, 1.0)
            : 0.0;
}

/// What a wet road leaves of the charging, so that the rear wheels don't lock
double Vehicle::wetShare() const {
    const double wet = surroundings.wetness;
    return wet > 0.0 ? js::max(0.35, (1.0 - 0.32 * wet) *
                                         (1.0 - 0.18 * js::min(1.5, std::abs(state_.lateralG)) * wet))
                     : 1.0;
}

double Vehicle::lapCharge() const {
    const FormulaEnergy& rules = *car_.hybrid->formula;
    return (rules.of2026 && energy.circuit ? energy.circuit->chargeIn(energy.session) : rules.lapCharge) +
           energy.moreCharge;
}

bool Vehicle::canBoost() const {
    const Drivetrain& drive = state_.drive;
    if (!isOf2026())
        return drive.battery > 0.0;
    if (drive.control.starts || drive.battery <= EnergyLimits::kSpare)
        return false;
    return !energy.lowGrip || formulaMode()->share > 0.0;
}

void Vehicle::startFromRest() {
    state_.drive.control.starts = isOf2026();
}

/// What a lap's limit leaves for charging without the brakes (J), after what the lap's last ones will give
double Vehicle::chargeRoom() const {
    /// Of the limit, where nobody knows yet what they give
    constexpr double kUsual = 0.78;
    const double limit = lapCharge();
    const double place = std::isfinite(state_.lapPlace) ? clamp(state_.lapPlace, 0.0, 1.0) : 0.5;
    double brakes = kUsual * limit * (1.0 - place);
    if (knowsBraking_) {
        const double at = place * static_cast<double>(kLapParts);
        const std::size_t part = std::min(kLapParts - 1, static_cast<std::size_t>(at));
        brakes = lastBraking_[part] * (1.0 - (at - static_cast<double>(part)));
        for (std::size_t i = part + 1; i < kLapParts; i++)
            brakes += lastBraking_[i];
    }
    return js::max(0.0, limit - state_.drive.lapCharged - brakes);
}

double Vehicle::askOfControl(const DriverInput& input, const Burning& engine) {
    const HybridData& data = *car_.hybrid;
    const FormulaEnergy::Mode& mode = *formulaMode();
    const auto which = static_cast<std::size_t>(setup.energyMode);
    Drivetrain& drive = state_.drive;
    const double charge = drive.battery / data.capacity;
    const double metresPerSecond = length(state_.velocity);
    const double speed = metresPerSecond * 3.6;
    const double lap = flapRules.lapLength;
    const bool located = std::isfinite(state_.lapPlace) && lap > 0.0;
    const double s = located ? state_.lapPlace * lap : -1.0;
    const bool against = energy.session == EnergySession::TimeTrial;
    const bool race = energy.session == EnergySession::Race;
    const double share = energy.boosts && !energy.lowGrip ? 1.0 : mode.share;
    const double forGear = motor_->forGear.at(drive.gear);

    EnergyControl::Now now{
        .time = engine.time,
        .speed = speed,
        .throttle = input.throttle,
        .shifting = engine.upCut || drive.shifting > 0.0,
        .charge = charge,
        .overtakes = energy.overtakes,
        .overtakeShare = energy.overtakeShare,
        .boosts = energy.boosts,
        .boostCapped = race,
        .boostHolds = energy.lowGrip,
        .share = share * motor_->forSpeed[which].at(speed) * forGear,
        .fillShare = share * forGear,
        .worth = worthOfEnergy(speed / 3.6,
                               energy.braking && located ? energy.braking->from(s)
                                                         : std::numeric_limits<double>::infinity(),
                               mass_),
        .driveAbove = std::numeric_limits<double>::quiet_NaN(),
        .room = chargeRoom(),
    };
    if (const auto& managed = motor_->managed[which]) {
        const double full = clamp(charge, 0.0, 1.0);
        now.driveAbove = managed->driveAbove.at(full);
        now.chargeBelow = managed->chargeBelow.at(full);
    }
    if (const EnergyCircuit* circuit = energy.circuit.get()) {
        now.slow = circuit->slow;
        now.dropRate = circuit->dropRate;
        if (located) {
            now.weaker = race && std::ranges::any_of(circuit->weaker,
                                                     [&](const LapStretch& where) { return isIn(where, s); });
            for (const EnergyCircuit::Drop& drop : circuit->drops)
                if ((!drop.timeTrialOnly || against) && isIn(drop.where, s))
                    now.mostDrop = js::max(now.mostDrop, drop.most);
            // On a slippery road only the last one of the lap counts, and in a race none
            const EnergyCircuit::Return* last = nullptr;
            for (const EnergyCircuit::Return& back : circuit->returns) {
                if (back.timeTrialOnly && !against)
                    continue;
                now.returns = now.returns || (!energy.lowGrip && isIn(back.where, s));
                if (last == nullptr || back.where.from > last->where.from)
                    last = &back;
            }
            if (energy.lowGrip && !race)
                now.returns = last != nullptr && isIn(last->where, s);
        }
    }
    const double power = drive.control.step(now);
    return power > 0.0 ? power * data.driveEfficiency : power < 0.0 ? power / data.chargeEfficiency : 0.0;
}

Vehicle::Asked Vehicle::askOfMotor(const DriverInput& input, const Burning& engine) {
    Asked out;
    brakingPower_ = 0.0;
    bool controlled = false;
    const auto releases = [&] {
        if (isOf2026() && !controlled)
            state_.drive.control.release();
    };
    if (!(engine.clutch > 0.9 && state_.drive.gear > 0 && !state_.drive.stall.stalled)) {
        releases();
        return out;
    }
    const HybridData& data = *car_.hybrid;
    const FormulaEnergy& rules = *data.formula;
    const FormulaEnergy::Mode& mode = *formulaMode();
    const Drivetrain& drive = state_.drive;
    const double charge = drive.battery / data.capacity;
    const bool inTop = drive.gear == static_cast<int>(car_.gearbox.ratios.size());
    if (rules.liftTorque && input.throttle < rules.liftedBelow)
        out.lifting = rules.liftPower * mode.lifting * (1.0 - input.throttle / rules.liftedBelow);
    if (input.brake > 0.05) {
        out.power = -(data.mostCharge * mode.braking) * js::min(1.0, input.brake * 3.0);
        brakingPower_ = -out.power;
    } else if (out.lifting > 0.0) {
        out.power = -out.lifting;
    } else if (!rules.liftTorque && inTop && input.throttle < rules.liftedBelow) {
        out.power = -rules.liftPower * mode.lifting;
    } else if (inTop && input.throttle > 0.95 && mode.flatOut > 0.0) {
        out.power = -mode.flatOut;
    } else if (input.throttle > 0.05 && input.throttle < 0.9 && mode.partThrottle > 0.0 &&
               !(rules.of2026 && energy.boosts && !energy.lowGrip)) {
        out.power = -mode.partThrottle;
    } else if (rules.of2026) {
        if (input.throttle > 0.05) {
            out.power = askOfControl(input, engine);
            out.helps = drive.control.fill > 0.0;
            controlled = true;
        }
    } else if (input.throttle > 0.05 && !drive.startsOff && mode.share > 0.0) {
        const double speed = length(state_.velocity) * 3.6;
        const double wanted = data.mostDrive * mode.share *
                              motor_->forSpeed[static_cast<std::size_t>(setup.energyMode)].at(speed) *
                              motor_->forGear.at(drive.gear) * input.throttle;
        if (charge > mode.leastCharge && drive.lapDriven < rules.lapDrive) {
            out.helps = true;
            out.power = wanted;
        } else if (drive.turboMotor > 0.0) {
            // Straight from the exhaust, past the battery and its limits
            out.helps = true;
            out.power = js::min(wanted, drive.turboMotor * data.driveEfficiency);
        }
    }
    if (out.power < 0.0) {
        const double left = wetShare();
        out.power *= left;
        out.lifting *= left;
        if (charge >= 1.0 || drive.lapCharged >= lapCharge())
            out.power = out.lifting = 0.0;
    }
    releases();
    return out;
}

double Vehicle::chargeByEngine(const DriverInput& input, Burning& engine, double torque, double asked) {
    const HybridData& data = *car_.hybrid;
    const FormulaEnergy& rules = *data.formula;
    Drivetrain& drive = state_.drive;
    const double charge = drive.battery / data.capacity;
    const double least = car_.engine.idle + 800.0;
    drive.chargingPlate = drive.plate;
    const bool coupled = engine.clutch > 0.9 && drive.gear > 0 && !drive.stall.stalled;
    if (!coupled || engine.upCut || drive.shifting > 0.0 || shiftingDown() || drive.limiting > 0.0 ||
        engine.engineShare < 0.99 || (energy.boosts && !energy.lowGrip) || charge >= 0.99 ||
        drive.lapCharged >= lapCharge() || engine.rpm <= least)
        return torque;
    // How much of it: the more, the emptier the battery
    const double throttle = input.throttle;
    const double needed = 1.0 - smoothStep(charge, 0.7, 0.92);
    const bool inTop = drive.gear == static_cast<int>(car_.gearbox.ratios.size());
    const auto between = [&](double from, double to) {
        return smoothStep(throttle, 0.05, 0.15) * (1.0 - smoothStep(throttle, from, to));
    };
    double part = 0.0;
    if (input.brake > 0.05)
        part = 0.85 * needed * smoothStep(engine.rpm, least, 7500.0);
    else if (throttle > 0.05 && throttle < EnergyLimits::kHelpsFrom && asked >= 0.0 &&
             !(inTop && throttle < rules.liftedBelow))
        part = 0.9 * needed * smoothStep(throttle, 0.05, 0.15) *
               (1.0 - smoothStep(throttle, 0.45, EnergyLimits::kHelpsFrom));
    else if (throttle > 0.05 && throttle < 0.9 && formulaMode()->partThrottle > 0.0 && asked < 0.0)
        part = between(0.75, 0.9);
    if (!(part > 0.0))
        return torque;

    const double already = js::max(0.0, -torque);
    const double byMotor = js::max(0.0, motor_->charge.at(engine.rpm) * wetShare() - already);
    const double budget = std::isfinite(state_.lapPlace) && flapRules.lapLength > 0.0
                              ? chargeRoom()
                              : js::max(0.0, lapCharge() - drive.lapCharged);
    const double room = js::min(data.capacity - drive.battery, budget);
    const double byRoom =
        js::max(0.0, room / js::max(1e-6, data.chargeEfficiency * engine.time * engine.speed) - already);
    double boosted = 1.0;
    if (car_.engine.turbo) {
        double boost = drive.boost;
        double steady = car_.engine.turbo->steadyBoost(engine.rpm);
        for (std::size_t i = 0; i < car_.engine.moreTurbos.size(); i++) {
            boost += drive.moreBoosts[i];
            steady += car_.engine.moreTurbos[i].steadyBoost(engine.rpm);
        }
        boosted = js::min(1.0, (1.0 + boost) / (1.0 + steady));
    }
    const double byEngine =
        js::max(0.0, engine.most * engine.engineShare * boosted * damage.power - engine.torque);
    const double more = js::min(js::min(byMotor, byRoom), byEngine) * part;
    if (!(more > 0.0))
        return torque;
    engine.torque += more;
    engine.uncut += more;
    if (engine.most > 1.0)
        drive.chargingPlate = clamp(engine.plate + more / engine.most, drive.plate, 1.0);
    return torque - more;
}

/// As `motorTorque`
double Vehicle::formulaTorque(const DriverInput& input, Burning& engine) {
    const HybridData& data = *car_.hybrid;
    const double rpm = engine.rpm;
    const double share = engine.motorShare;
    const FormulaEnergy& rules = *data.formula;
    Drivetrain& drive = state_.drive;
    if (rules.startsAt > 0.0) {
        const double speed = length(state_.velocity) * 3.6;
        if (speed >= rules.startsAt)
            drive.startsOff = false;
        else if (speed < 1.5 && input.brake > 0.2)
            drive.startsOff = true;
    }
    const Asked asked = askOfMotor(input, engine);
    // A limit on its power holds to the end of the step, where the engine may be faster
    const double speed = rules.of2026 ? engine.speed + js::max(0.0, gained_) : engine.speed;
    lifts_ = asked.lifting > 0.0;
    const double gear = ratio();
    double torque = 0.0;
    if (asked.power > 0.0) {
        torque = js::min(asked.power / speed, motor_->drive.at(rpm)) * share;
    } else if (asked.power < 0.0) {
        const double can = motor_->charge.at(rpm);
        double most = can;
        // Brakes by wire never let it brake its axle with more than the pedal asks for
        if (input.brake > 0.05 && car_.brakes.byWire && gear != 0.0) {
            const double wanted = 2.0 * input.brake * car_.brakes.most * (1.0 - frontShareOfBrakes(input));
            most = js::min(most, js::max(0.0, wanted / (std::abs(gear) * car_.gearbox.efficiency) -
                                                  js::max(0.0, -engine.torque)));
        }
        torque = -js::min(-asked.power / engine.speed, most);
        if (rules.liftTorque && lifts_ && gear != 0.0) {
            const double lift =
                js::min(js::min(asked.lifting / engine.speed, can), *rules.liftTorque / std::abs(gear));
            torque = input.brake > 0.05 ? js::min(torque, -lift) : -lift;
        }
    }
    if (rules.of2026)
        torque = chargeByEngine(input, engine, torque, asked.power);
    // It makes up for what the turbo hasn't got yet
    if (asked.helps && engine.missing > 0.0) {
        const double power = rules.of2026 ? drive.control.fill * data.driveEfficiency
                                          : data.mostDrive * motor_->forGear.at(drive.gear);
        const double most = js::min(motor_->drive.at(rpm), power / speed);
        torque = js::max(torque, js::min(most * share, torque + engine.missing));
    }
    return torque > 0.0 ? torque * (limiterShare(rpm) * damage.power) : torque;
}

/// The motor on the turbo spins it up, and keeps it spinning without throttle
void Vehicle::spinTurbo(double time) {
    constexpr double kAboveIdle = 500.0;
    constexpr double kReady = 7500.0;
    /// Of boost, that is none
    constexpr double kNone = 1e-4;
    const TurboData& turbo = *car_.engine.turbo;
    const FormulaEnergy::OnTurbo& motor = *car_.hybrid->formula->onTurbo;
    Drivetrain& drive = state_.drive;
    const double rpm = engineRpm();
    const double asked = js::min(turbo.most * wastegate(), turbo.askedBoost(rpm, drive.plate));
    const double floor =
        turbo.steadyBoost(rpm) * motor.floor * smoothStep(rpm, car_.engine.idle + kAboveIdle, kReady);
    const double wanted = js::max(asked, floor);
    const double lag = wanted > drive.boost ? motor.spinTime : turbo.spoolDown;
    const double missing = js::max(0.0, wanted - drive.boost);
    drive.boost += (wanted - drive.boost) * js::min(1.0, time / js::max(1e-6, lag));
    if (missing > kNone && turbo.most > 0.0) {
        const double power = std::clamp(missing / turbo.most, 0.0, 1.0) * motor.spinPower;
        drive.battery -= js::min(drive.battery, power * time);
        if (drive.turboMotor <= 0.0)
            drive.turboMotor = -power;
    }
    if (!std::isfinite(drive.boost))
        drive.boost = 0.0;
}

/// As `useBattery`, within a lap's limits
void Vehicle::useFormulaBattery(double time) {
    const HybridData& data = *car_.hybrid;
    const FormulaEnergy& rules = *data.formula;
    Drivetrain& out = state_.drive;
    const double exhaust = js::max(0.0, out.turboMotor);
    double driven = 0.0;
    const auto fill = [&](double more) { out.battery = js::min(data.capacity, out.battery + more); };
    const double power = out.motorTorque * out.engineSpeed;
    if (power > 0.0 && exhaust > 0.0) {
        // First what comes straight from the turbo, and only the rest out of the battery
        const double direct = js::min(power, exhaust * data.driveEfficiency);
        double stored = js::max(0.0, power - direct);
        const double room = js::max(0.0, js::min(rules.lapDrive - out.lapDriven, out.battery));
        if ((stored / data.driveEfficiency) * time > room) {
            stored = (room * data.driveEfficiency) / time;
            const double share = (direct + stored) / power;
            out.motorTorque *= share;
            out.motorUncut *= share;
        }
        const double taken = (stored / data.driveEfficiency) * time;
        out.battery = js::max(0.0, out.battery - taken);
        out.lapDriven += taken;
        if (const double left = js::max(0.0, exhaust - direct / data.driveEfficiency); left > 0.0)
            fill(left * time);
    } else if (power > 0.0) {
        const double room = js::min(rules.lapDrive - out.lapDriven, out.battery);
        const double wanted = (power / data.driveEfficiency) * time;
        double given = power;
        if (wanted > room) {
            const double share = js::max(0.0, room) / wanted;
            given *= share;
            out.motorTorque *= share;
            out.motorUncut *= share;
        }
        const double taken = (given / data.driveEfficiency) * time;
        out.battery = js::max(0.0, out.battery - taken);
        out.lapDriven += taken;
        driven = given / data.driveEfficiency;
    } else if (power < 0.0) {
        double gained = -power * data.chargeEfficiency * time;
        const double room = js::max(0.0, lapCharge() - out.lapCharged);
        if (gained > room) {
            out.motorTorque *= room / gained;
            gained = room;
        }
        fill(gained);
        out.lapCharged += gained;
        if (exhaust > 0.0)
            fill(exhaust * time);
    } else if (exhaust > 0.0) {
        fill(exhaust * time);
    }
    if (!rules.of2026)
        return;
    // A shift's short cut is forgotten, or the power would drop from nothing after it
    if (!(car_.gearbox.upCut && out.sinceUp < *car_.gearbox.upCut))
        out.control.last = driven;
    if (brakingPower_ > 0.0 && std::isfinite(state_.lapPlace)) {
        const double could =
            js::min(brakingPower_, motor_->charge.at(engineRpm()) * js::max(0.0, out.engineSpeed));
        const double part = std::floor(state_.lapPlace * static_cast<double>(kLapParts));
        lapBraking_[static_cast<std::size_t>(clamp(part, 0.0, kLapParts - 1.0))] +=
            could * data.chargeEfficiency * time;
    }
}

} // namespace lcd
