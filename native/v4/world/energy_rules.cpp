#include "v4/world/energy_rules.hpp"

#include "v4/helpers.hpp"
#include "v4/world/ai_js.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <limits>
#include <stdexcept>

namespace lcd::v4 {

namespace {

constexpr double kAtRestMs = 0.5;
constexpr double kLowStore = 0.18;
constexpr double kLowStoreBack = 0.28;
constexpr double kAttackStore = 0.2;

/// The car runs the 2026 power-unit rules: the only cars these rules set anything on (the port's car is V4's
/// alone)
bool governed(const VehiclePhysics& v) {
    return v.ers2026.has_value();
}

/// On one of the circuit's overtaking stretches, else in one of its flap zones
bool inOvertakingStretch(const VehiclePhysics& v) {
    const double p = v.trackProgress;
    if (!std::isfinite(p) || v.lapLengthM <= 0.0)
        return false;
    if (v.ersCircuit) {
        for (const LapStretch& w : v.ersCircuit->overtakeZones)
            if (inStretch(p * v.lapLengthM, w))
                return true;
        return false;
    }
    for (const DrsZone& z : v.drsZones)
        if (inLapWindow(p, z.start, z.end))
            return true;
    return false;
}

} // namespace

RaceControl RaceControl::patched(const std::string& json) const {
    nlohmann::json v;
    try {
        v = nlohmann::json::parse(json);
    } catch (const std::exception& e) {
        throw std::runtime_error(std::string("race control: ") + e.what());
    }
    if (!v.is_object())
        throw std::runtime_error("race control: not an object");
    RaceControl r = *this;
    for (const auto& [k, x] : v.items()) {
        if (k == "detectionOk" && x.is_null()) {
            r.detectionOk.reset();
            continue;
        }
        if (!x.is_boolean())
            throw std::runtime_error("race control: " + k + " is not a boolean");
        const bool b = x.get<bool>();
        if (k == "aidsLocked")
            r.aidsLocked = b;
        else if (k == "safetyCar")
            r.safetyCar = b;
        else if (k == "pitLane")
            r.pitLane = b;
        else if (k == "autoOvertake")
            r.autoOvertake = b;
        else if (k == "detectionOk")
            r.detectionOk = b;
        else
            throw std::runtime_error("race control: unknown field \"" + k + "\"");
    }
    return r;
}

std::optional<OvertakeLines> OvertakeLines::of(const CircuitRules& c) {
    const double lap = c.lapLengthM;
    if (c.ersCircuit && c.ersCircuit->detectionM) {
        OvertakeLines l{*c.ersCircuit->detectionM / lap, std::nullopt};
        if (c.ersCircuit->activationM)
            l.activation = *c.ersCircuit->activationM / lap;
        return l;
    }
    std::optional<double> best;
    for (const DrsZone& z : c.drsZones)
        if (!best || z.detection > *best)
            best = z.detection;
    if (!best)
        return std::nullopt;
    return OvertakeLines{*best, std::nullopt};
}

double OvertakeLines::gapS(const CircuitRules& c) {
    return c.ersCircuit && c.ersCircuit->detectionGapS ? *c.ersCircuit->detectionGapS : kDetectionGapS;
}

EnergyRules EnergyRules::atSpawn(OvertakingRules rules, RaceControl control, VehiclePhysics& v,
                                 double speedMs) {
    EnergyRules e(rules, control);
    if (!governed(v))
        return e;
    if (speedMs > kAtRestMs) {
        if (v.config.ers.runUp)
            e.runUp_ = RunUp::Pending;
    } else if (v.inRace) {
        v.armStandingStart();
    }
    v.ersOutLap = true;
    return e;
}

void EnergyRules::raceStarted(VehiclePhysics& v) {
    EnergyRules fresh(rules, control);
    fresh.buttons = buttons;
    fresh.overtakeHeld_ = overtakeHeld_;
    fresh.heldMode_ = heldMode_;
    fresh.ownMode_ = ownMode_;
    *this = fresh;
    if (governed(v) && v.inRace && v.speedMs() <= kAtRestMs)
        v.armStandingStart();
}

void EnergyRules::sessionChanged(VehiclePhysics& v, bool wasRacing) {
    if (!governed(v) || v.inRace == wasRacing)
        return;
    if (v.inRace && v.speedMs() <= kAtRestMs)
        v.armStandingStart();
    earned = false;
    active = false;
    inUse = false;
    lapExtra = false;
}

void EnergyRules::setControl(RaceControl next, VehiclePhysics& v) {
    const bool entering = next.pitLane && !control.pitLane;
    control = next;
    if (entering && governed(v)) {
        v.endLapAtPitEntry();
        lapExtra = false;
    }
}

bool EnergyRules::available(bool racing) const {
    if (!straight() || !racing)
        return true;
    return control.enabled() && active;
}

std::optional<double> EnergyRules::runUpFrom() const {
    return runUp_ == RunUp::From ? std::optional(runUpAt_) : std::nullopt;
}

void EnergyRules::observe(VehiclePhysics& v, double p, double lapM, std::uint64_t step,
                          std::optional<OvertakeLines> lines, const std::function<bool(double)>& earnedBy) {
    if (!governed(v) || !std::isfinite(p) || lapM <= 0.0)
        return;
    if (runUp_ == RunUp::Pending) {
        runUp_ = RunUp::From;
        runUpAt_ = p * lapM;
    }
    const double prev = prevProgress_;
    prevProgress_ = p;
    if (!std::isfinite(prev)) {
        // A grid behind the line starts its race distance below zero, so every car on it is on the same lap
        raceDistM = p > 0.5 ? (p - 1.0) * lapM : p * lapM;
        v.ersRunUpFromM = runUpFrom();
        return;
    }
    raceDistM += forwardStep(prev, p) * lapM;
    const bool racing = v.inRace;
    if (straight() && lines) {
        if (crossedForward(prev, p, lines->detection)) {
            earned = racing && (control.detectionOk ? *control.detectionOk : earnedBy(raceDistM));
            detectionAt = std::pair{step, raceDistM};
            if (!lines->activation) {
                active = earned;
                activations++;
            }
        }
        if (lines->activation && crossedForward(prev, p, *lines->activation)) {
            active = earned;
            activations++;
        }
    }
    if (crossedForward(prev, p, 0.0)) {
        // Enabled and activated as the car crosses the line: the lap's extra recharge
        lapExtra = racing && active && control.enabled() && !v.ersLowGrip;
        runUp_ = RunUp::None;
    }
    v.ersRunUpFromM = runUpFrom();
}

void EnergyRules::holdMode(VehiclePhysics& v, std::optional<PerformanceModeName> mode) {
    if (mode) {
        if (heldMode_ != v.performanceMode)
            ownMode_ = v.performanceMode;
        v.setPerformanceMode(*mode);
        heldMode_ = *mode;
    } else {
        const std::optional<PerformanceModeName> was = std::exchange(heldMode_, std::nullopt);
        if (was == v.performanceMode && ownMode_)
            v.setPerformanceMode(*ownMode_);
    }
}

void EnergyRules::push(VehiclePhysics& v, const std::optional<AiEnergyDriver>& ai,
                       std::optional<ErsIntent> intent, double soc) {
    const bool held = !ai && buttons.manualOverride;
    autoNow = false;
    motorPush = false;
    if (const auto& ed = v.config.electricDrive) {
        v.electricDriveButton = held && ed->accounting && ed->accounting->buttonOverride == true;
        motorPush = v.electricDriveButton;
        return;
    }
    if (v.config.ers.ersMaxDeploy <= 0.0)
        return;
    const bool attack = intent == ErsIntent::Attack && soc > kAttackStore;
    if (const auto& d = v.config.hybridDials) {
        const std::vector<double>& steps = d->deployStepsKw;
        if (!intent)
            return;
        const double* step = nullptr;
        if (attack)
            step = steps.empty() ? nullptr : &steps.back();
        else if (intent == ErsIntent::Conserve)
            step = steps.empty() ? nullptr : &steps.front();
        else {
            const std::size_t i = (steps.empty() ? 0 : steps.size() - 1) / 2;
            step = i < steps.size() ? &steps[i] : nullptr;
        }
        if (step != nullptr)
            v.motorDeployKw = *step;
        motorPush = attack;
        return;
    }
    std::optional<PerformanceModeName> mode;
    if (attack || (held && (v.ersEnergyJ > 0.0 || v.mguHPowerW > 0.0)))
        mode = PerformanceModeName::Psh;
    else if (intent == ErsIntent::Conserve)
        mode = PerformanceModeName::Chr;
    motorPush = mode == PerformanceModeName::Psh;
    holdMode(v, mode);
}

void EnergyRules::apply(VehiclePhysics& v, const VehicleInputs& inp, std::optional<AiEnergyDriver> ai) {
    const double soc = v.ersEnergyJ / js::max(1.0, v.config.ers.ersMaxCharge);
    std::optional<ErsIntent> intent = ai ? ai->intent : std::nullopt;
    saving_ = intent.has_value() && soc < (saving_ ? kLowStoreBack : kLowStore);
    if (saving_)
        intent = ErsIntent::Conserve;
    if (!governed(v)) {
        push(v, ai, intent, soc);
        return;
    }
    const bool straightMode = straight();
    const bool racing = v.inRace;
    const bool lowGrip = straightMode && v.ersLowGrip;
    const bool ok = available(racing);
    v.ersSafetyCar = control.safetyCar;
    const bool zoneNow = inOvertakingStretch(v);
    const bool aiOvertake =
        ai && straightMode && racing && ok && !lowGrip && zoneNow && intent != ErsIntent::Conserve;
    // The Boost with it runs the store flat: told what to do with it, only to attack and down to a floor
    const bool aiBoost = aiOvertake && (!intent || (intent == ErsIntent::Attack && soc > kAttackStore));
    // The computer's Boost on a straight's exit while its store has charge to spare
    bool latched = false;
    if (ai && straightMode && racing && !lowGrip && v.ersCanBoost() && intent != ErsIntent::Conserve) {
        const bool attack = intent == ErsIntent::Attack;
        const double alien = attack ? 1.0 : aiClamp((ai->skill - 0.95) / 0.1, 0.0, 1.0);
        const double speed = v.speedMs();
        const bool exit = inp.throttle > 0.92 && std::abs(inp.steer) < 0.14 && speed > 30.0 && speed < 95.0 &&
                          ai->capMs > speed + 5.0;
        if (alien <= 0.15)
            latched = false;
        else if (boostLatched)
            latched = exit && soc >= 0.22;
        else
            latched = exit && soc >= (attack ? 0.42 : 0.58 - 0.14 * alien);
    }
    boostLatched = latched;
    v.extraRechargeJ = straightMode && !lowGrip && lapExtra
                           ? (v.ersCircuit ? v.ersCircuit->overtakeExtraJ : kOvertakeExtraRechargeJ)
                           : 0.0;
    if (activations != seenActivations_) {
        seenActivations_ = activations;
        inUse = false;
    }
    const bool pressed = buttons.overtake && !overtakeHeld_;
    overtakeHeld_ = buttons.overtake;
    if (pressed && !ai && racing && ok && !lowGrip)
        inUse = !inUse;
    if (!ok || lowGrip)
        inUse = false;
    const bool autoOn = straightMode && racing && ok && !lowGrip && !inUse && !ai && control.autoOvertake &&
                        zoneNow && inp.throttle >= 0.98;
    const bool manual = !ai && buttons.manualOverride;
    v.ersBoost = (manual || aiBoost || boostLatched) && v.ersCanBoost();
    v.ersOvertake = straightMode && !lowGrip && (!racing || inUse || aiOvertake || autoOn);
    v.ersOvertakeShare = autoOn ? kAutoOvertakeShare : 1.0;
    autoNow = autoOn;
    motorPush = v.ersBoost || (racing && (inUse || aiOvertake || autoOn));
}

bool judgeDetection(
    double meDistM, double meSpeedMs, std::uint64_t step, double dt, double lapM, double gapS,
    const std::vector<std::pair<double, std::optional<std::pair<std::uint64_t, double>>>>& others) {
    double best = std::numeric_limits<double>::infinity();
    const std::pair<double, std::optional<std::pair<std::uint64_t, double>>>* ahead = nullptr;
    for (const auto& other : others) {
        const double d = remEuclid(other.first - meDistM, lapM);
        if (d > 0.0 && d < best) {
            best = d;
            ahead = &other;
        }
    }
    if (ahead == nullptr)
        return false;
    // Laps the car ahead is down on this one (negative: up)
    const double lapsDown = std::floor((meDistM + best - ahead->first) / lapM + 0.5);
    const double here = meDistM - lapsDown * lapM;
    double gap;
    if (ahead->second && std::abs(ahead->second->second - here) < 0.5 * lapM)
        gap = static_cast<double>(step > ahead->second->first ? step - ahead->second->first : 0) * dt;
    else
        gap = best / js::max(5.0, meSpeedMs);
    return gap < gapS;
}

double forwardStep(double prev, double p) {
    const double d = p - prev;
    if (d > 0.5)
        return d - 1.0;
    if (d < -0.5)
        return d + 1.0;
    return d;
}

bool crossedForward(double prev, double p, double at) {
    if (!std::isfinite(prev) || !std::isfinite(p))
        return false;
    const double d = forwardStep(prev, p);
    if (!(d > 0.0 && d < 0.05))
        return false;
    const double ahead = remEuclid(at - prev, 1.0);
    return ahead > 0.0 && ahead <= d;
}

} // namespace lcd::v4
