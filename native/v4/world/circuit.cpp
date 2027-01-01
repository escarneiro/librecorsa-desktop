#include "v4/world/circuit.hpp"

#include "core/jsmath.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <limits>
#include <stdexcept>

namespace lcd::v4 {

namespace {

using Json = nlohmann::json;

[[noreturn]] void refuse(const std::string& why) {
    throw std::runtime_error("circuit: " + why);
}

double num(const Json& o, const std::string& key) {
    if (!o.contains(key) || !o.at(key).is_number() || !std::isfinite(o.at(key).get<double>()))
        refuse(key + " is not a number");
    return o.at(key).get<double>();
}

double fraction(const Json& o, const std::string& key) {
    const double x = num(o, key);
    if (!(x >= 0.0 && x <= 1.0))
        refuse(key + " is not a lap fraction (0..1)");
    return x;
}

/// An optional array (absent or null: empty)
const Json& list(const Json& o, const std::string& key) {
    static const Json empty = Json::array();
    if (!o.contains(key) || o.at(key).is_null())
        return empty;
    if (!o.at(key).is_array())
        refuse(key + " is not an array");
    return o.at(key);
}

std::optional<double> optionalNum(const Json& o, const std::string& key) {
    if (!o.contains(key) || o.at(key).is_null())
        return std::nullopt;
    return num(o, key);
}

LapStretch stretch(const Json& o) {
    return {num(o, "fromM"), num(o, "toM")};
}

template <class F> auto stretches(const Json& c, const std::string& key, F f) {
    std::vector<decltype(f(Json{}))> out;
    for (const Json& w : list(c, key)) {
        if (!w.is_object())
            refuse("an ersCircuit." + key + " entry is not an object");
        out.push_back(f(w));
    }
    return out;
}

bool timeTrialOnly(const Json& o) {
    return o.contains("timeTrialOnly") && o.at("timeTrialOnly").is_boolean() &&
           o.at("timeTrialOnly").get<bool>();
}

F1EnergyCircuit energyCircuit(const Json& c) {
    F1EnergyCircuit e;
    const Json source = c.value("source", Json());
    if (source == "fia-2026")
        e.source = EnergyCircuitSource::Fia2026;
    else if (source == "derived")
        e.source = EnergyCircuitSource::Derived;
    else
        refuse("ersCircuit.source is not fia-2026 or derived");
    const Json curves = c.value("curves", Json());
    if (curves == "base")
        e.curves = ErsCurveSet::Base;
    else if (curves == "rev1")
        e.curves = ErsCurveSet::Rev1;
    else
        refuse("ersCircuit.curves is not base or rev1");
    if (!c.contains("recharge") || !c.at("recharge").is_object())
        refuse("ersCircuit.recharge is not an object");
    const Json& recharge = c.at("recharge");
    e.rechargeRaceJ = num(recharge, "race");
    e.rechargePracticeJ = num(recharge, "practice");
    e.rechargeTimeTrialJ = num(recharge, "timeTrial");
    e.overtakeExtraJ = num(c, "overtakeExtraJ");
    e.alt1 = stretches(c, "alt1", stretch);
    e.bigCut = stretches(c, "bigCut", [](const Json& o) {
        return BigCutStretch{stretch(o), num(o, "maxW"), timeTrialOnly(o)};
    });
    e.reset = stretches(c, "reset", [](const Json& o) { return ResetStretch{stretch(o), timeTrialOnly(o)}; });
    e.cutRateWps = num(c, "cutRateWps");
    e.detectionM = optionalNum(c, "detectionM");
    e.activationM = optionalNum(c, "activationM");
    e.overtakeZones = stretches(c, "overtakeZones", stretch);
    e.threshold = stretches(c, "threshold", [](const Json& o) {
        const double kmh = num(o, "kmh");
        if (!(kmh > 0.0))
            refuse("an ersCircuit.threshold kmh is not > 0");
        return ThresholdStretch{stretch(o), kmh};
    });
    e.rechargeOutLapJ = optionalNum(recharge, "outLap");
    e.detectionGapS = optionalNum(c, "detectionGapS");
    if (e.detectionGapS && *e.detectionGapS < 0.0)
        refuse("ersCircuit.detectionGapS is below 0");
    return e;
}

} // namespace

OvertakingRules overtakingRulesNamed(std::string_view name) {
    if (name == "none")
        return OvertakingRules::None;
    if (name == "drs-rear")
        return OvertakingRules::DrsRear;
    if (name == "straight-mode-2026")
        return OvertakingRules::StraightMode2026;
    throw std::runtime_error("overtaking rules: \"" + std::string(name) +
                             "\" is not none, drs-rear or straight-mode-2026");
}

CircuitRules CircuitRules::fromJson(const std::string& json) {
    Json o;
    try {
        o = Json::parse(json);
    } catch (const std::exception& e) {
        refuse(e.what());
    }
    if (!o.is_object())
        refuse("not an object");
    CircuitRules c;
    c.lapLengthM = num(o, "lapLengthM");
    if (c.lapLengthM <= 0.0)
        refuse("lapLengthM must be > 0");
    for (const Json& z : list(o, "drsZones")) {
        if (!z.is_object())
            refuse("a drsZones entry is not an object");
        c.drsZones.push_back(
            {.id = z.contains("id") && z.at("id").is_string() ? z.at("id").get<std::string>() : "",
             .detection = fraction(z, "detection"),
             .start = fraction(z, "start"),
             .end = fraction(z, "end")});
    }
    for (const Json& w : list(o, "straightZones")) {
        if (!w.is_object())
            refuse("a straightZones entry is not an object");
        c.straightZones.push_back({fraction(w, "start"), fraction(w, "end")});
    }
    for (const Json& d : list(o, "brakeAheadM")) {
        if (d.is_null()) {
            c.brakeAheadM.push_back(std::numeric_limits<double>::infinity());
            continue;
        }
        if (!d.is_number() || !(d.get<double>() >= 0.0))
            refuse("brakeAheadM holds a number >= 0 or null per sample");
        c.brakeAheadM.push_back(d.get<double>());
    }
    if (o.contains("ersCircuit") && !o.at("ersCircuit").is_null()) {
        if (!o.at("ersCircuit").is_object())
            refuse("ersCircuit is not an object");
        c.ersCircuit = energyCircuit(o.at("ersCircuit"));
    }
    if (o.contains("pitLimitKmh") && !o.at("pitLimitKmh").is_null()) {
        const Json& k = o.at("pitLimitKmh");
        if (!k.is_number() || !(k.get<double>() > 0.0 && k.get<double>() <= 400.0))
            refuse("pitLimitKmh is not a speed > 0 and <= 400 (km/h)");
        c.pitLimitKmh = k.get<double>();
    }
    if (o.contains("sectorStartsM") && !o.at("sectorStartsM").is_null()) {
        const Json& a = o.at("sectorStartsM");
        if (!a.is_array() || a.size() != 2)
            refuse("sectorStartsM is not [s2M, s3M]");
        for (std::size_t i = 0; i < 2; i++)
            if (!a[i].is_number() || !std::isfinite(a[i].get<double>()))
                refuse("sectorStartsM[" + std::to_string(i) + "] is not a finite number");
        const double s2 = a[0].get<double>();
        const double s3 = a[1].get<double>();
        if (!(s2 > 0.0 && s2 < s3 && s3 < c.lapLengthM))
            refuse("sectorStartsM must satisfy 0 < s2 < s3 < lapLengthM");
        c.sectorStartsM = std::array{s2, s3};
    }
    return c;
}

double CircuitRules::brakeAheadAt(double s) const {
    const std::size_t n = brakeAheadM.size();
    const double lap = lapLengthM;
    if (n == 0 || std::isnan(lap) || lap <= 0.0 || !std::isfinite(s))
        return std::numeric_limits<double>::infinity();
    const auto nf = static_cast<double>(n);
    const double x = std::fmod(std::fmod(s, lap) + lap, lap) / lap * nf;
    // Rust's `as usize` saturates: x is never negative here
    const std::size_t i = std::min(static_cast<std::size_t>(std::floor(x)), n - 1);
    const double into = x - static_cast<double>(i);
    return js::max(0.0, brakeAheadM[i] - into * (lap / nf));
}

void CircuitRules::applyTo(const CircuitRules* circuit, OvertakingRules rules, VehiclePhysics& v) {
    const bool flaps = circuit != nullptr && rules != OvertakingRules::None;
    v.drsFitted = flaps;
    v.drsFlaps = rules == OvertakingRules::DrsRear ? DrsFlaps::Rear : DrsFlaps::FrontRear;
    v.drsGatedByDetection = rules == OvertakingRules::DrsRear;
    v.drsZones = flaps ? circuit->drsZones : std::vector<DrsZone>{};
    v.straightZones = flaps ? circuit->straightZones : std::vector<LapWindow>{};
    v.drsArmedZones.assign(v.drsZones.size(), false);
    v.lastDrsZone.reset();
    v.drsQueue.reset();
    v.flapStretchCache.reset();
    v.lapLengthM = circuit != nullptr ? circuit->lapLengthM : 0.0;
    v.ersCircuit = v.ers2026 && circuit != nullptr ? circuit->ersCircuit : std::nullopt;
}

} // namespace lcd::v4
