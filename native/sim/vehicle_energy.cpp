#include "core/jsmath.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>

// A Formula 1 car's hybrid drive (the web's `VehiclePhysics.ts`, for the rules of 2014 to 2025): the motor on
// the crankshaft, what its battery may give and take in a lap, and the motor on the turbo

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

Vehicle::Asked Vehicle::askOfMotor(const DriverInput& input, bool coupled) const {
    Asked out;
    if (!coupled)
        return out;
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
    } else if (out.lifting > 0.0) {
        out.power = -out.lifting;
    } else if (!rules.liftTorque && inTop && input.throttle < rules.liftedBelow) {
        out.power = -rules.liftPower * mode.lifting;
    } else if (inTop && input.throttle > 0.95 && mode.flatOut > 0.0) {
        out.power = -mode.flatOut;
    } else if (input.throttle > 0.05 && input.throttle < 0.9 && mode.partThrottle > 0.0) {
        out.power = -mode.partThrottle;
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
        // So that wet rear wheels don't lock
        if (const double wet = surroundings.wetness; wet > 0.0) {
            const double left = js::max(
                0.35, (1.0 - 0.32 * wet) * (1.0 - 0.18 * js::min(1.5, std::abs(state_.lateralG)) * wet));
            out.power *= left;
            out.lifting *= left;
        }
        if (charge >= 1.0 || drive.lapCharged >= rules.lapCharge)
            out.power = out.lifting = 0.0;
    }
    return out;
}

/// As `motorTorque`
double Vehicle::formulaTorque(const DriverInput& input, double rpm, const Engine& engine, double clutch,
                              double share, double missing) {
    const HybridData& data = *car_.hybrid;
    const FormulaEnergy& rules = *data.formula;
    Drivetrain& drive = state_.drive;
    if (rules.startsAt > 0.0) {
        const double speed = length(state_.velocity) * 3.6;
        if (speed >= rules.startsAt)
            drive.startsOff = false;
        else if (speed < 1.5 && input.brake > 0.2)
            drive.startsOff = true;
    }
    const Asked asked = askOfMotor(input, clutch > 0.9 && drive.gear > 0 && !drive.stall.stalled);
    lifts_ = asked.lifting > 0.0;
    const double gear = ratio();
    double torque = 0.0;
    if (asked.power > 0.0) {
        torque = js::min(asked.power / engine.speed, motor_->drive.at(rpm)) * share;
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
    // It makes up for what the turbo hasn't got yet
    if (asked.helps && missing > 0.0) {
        const double most =
            js::min(motor_->drive.at(rpm), data.mostDrive * motor_->forGear.at(drive.gear) / engine.speed);
        torque = js::max(torque, js::min(most * share, torque + missing));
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
    const auto fill = [&](double energy) { out.battery = js::min(data.capacity, out.battery + energy); };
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
    } else if (power < 0.0) {
        double gained = -power * data.chargeEfficiency * time;
        const double room = js::max(0.0, rules.lapCharge - out.lapCharged);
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
}

} // namespace lcd
