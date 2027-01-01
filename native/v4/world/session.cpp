#include "v4/world/session.hpp"

#include "core/jsmath.hpp"
#include "v4/world/ai_js.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <initializer_list>
#include <limits>
#include <stdexcept>

namespace lcd::v4 {

namespace {

using Json = nlohmann::json;

[[noreturn]] void refuse(const std::string& what, const std::string& why) {
    throw std::runtime_error(what + ": " + why);
}

Json parsed(const std::string& text, const std::string& what) {
    try {
        return Json::parse(text);
    } catch (const std::exception& e) {
        refuse(what, e.what());
    }
}

const Json& object(const Json& j, const std::string& what) {
    if (!j.is_object())
        refuse(what, "not an object");
    return j;
}

void known(const Json& o, const std::string& what, std::initializer_list<const char*> keys) {
    for (const auto& [k, _] : o.items()) {
        bool found = false;
        for (const char* key : keys)
            found = found || k == key;
        if (!found)
            refuse(what, "no field \"" + k + "\"");
    }
}

bool has(const Json& o, const char* key) {
    return o.contains(key) && !o.at(key).is_null();
}

double num(const Json& o, const std::string& what, const char* key) {
    if (!o.contains(key) || !o.at(key).is_number())
        refuse(what, std::string(key) + " is not a number");
    const double x = o.at(key).get<double>();
    if (!std::isfinite(x))
        refuse(what, std::string(key) + " is not a number");
    return x;
}

double atLeast(const Json& o, const std::string& what, const char* key, double lo) {
    const double x = num(o, what, key);
    if (!(x >= lo))
        refuse(what, std::string(key) + " is below the least");
    return x;
}

std::optional<double> optionalNum(const Json& o, const std::string& what, const char* key) {
    if (!has(o, key))
        return std::nullopt;
    return num(o, what, key);
}

std::optional<bool> optionalBool(const Json& o, const std::string& what, const char* key) {
    if (!has(o, key))
        return std::nullopt;
    if (!o.at(key).is_boolean())
        refuse(what, std::string(key) + " is not a boolean");
    return o.at(key).get<bool>();
}

/// A number >= 0 (serde's `as_f64` of a JSON number; anything else none)
std::optional<double> nonNegative(const Json& x) {
    if (!x.is_number())
        return std::nullopt;
    const double v = x.get<double>();
    if (!(std::isfinite(v) && v >= 0.0))
        return std::nullopt;
    return v;
}

} // namespace

WeatherSample WeatherSample::fromJson(const std::string& json) {
    const std::string what = "weather";
    const Json j = parsed(json, what);
    const Json& o = object(j, what);
    known(o, what,
          {"waterMm", "wetness", "ambientC", "wheelWaterMm", "windVxMs", "windVzMs", "lowGrip", "lineWaterMm",
           "trackTempC"});
    WeatherSample w;
    w.waterMm = atLeast(o, what, "waterMm", 0.0);
    w.wetness = num(o, what, "wetness");
    if (!(w.wetness >= 0.0 && w.wetness <= 1.0))
        refuse(what, "wetness is not 0..1");
    w.ambientC = num(o, what, "ambientC");
    if (w.ambientC <= -273.15)
        refuse(what, "ambientC is below absolute zero");
    if (has(o, "wheelWaterMm")) {
        const Json& a = o.at("wheelWaterMm");
        if (!a.is_array() || a.size() != 4)
            refuse(what, "wheelWaterMm holds four numbers >= 0 (FR, FL, RR, RL)");
        std::array<double, 4> mm{};
        for (std::size_t i = 0; i < 4; i++) {
            const std::optional<double> x = nonNegative(a.at(i));
            if (!x)
                refuse(what, "wheelWaterMm holds four numbers >= 0");
            mm[i] = *x;
        }
        w.wheelWaterMm = mm;
    }
    if (has(o, "lineWaterMm") && !nonNegative(o.at("lineWaterMm")))
        refuse(what, "lineWaterMm is not a number >= 0");
    w.windXz = {optionalNum(o, what, "windVxMs").value_or(0.0),
                optionalNum(o, what, "windVzMs").value_or(0.0)};
    w.lowGrip = optionalBool(o, what, "lowGrip").value_or(false);
    w.trackTempC = optionalNum(o, what, "trackTempC");
    return w;
}

double WeatherSample::airDensity(double rho27) const {
    return rho27 * ((kReferenceAmbientC + 273.15) / (ambientC + 273.15));
}

void WeatherSample::applyTo(VehiclePhysics& v, double rho27, OvertakingRules rules) const {
    v.waterMm = waterMm;
    // Sent FR, FL, RR, RL; the vehicle's LF, RF, LR, RR
    if (wheelWaterMm) {
        const std::array<double, 4>& w = *wheelWaterMm;
        v.wheelWaterMm = {w[1], w[0], w[3], w[2]};
    } else {
        v.wheelWaterMm = {waterMm, waterMm, waterMm, waterMm};
    }
    v.wetness = wetness;
    v.ambientC = ambientC;
    v.windWorld = Vec3{windXz[0], 0.0, windXz[1]};
    v.airDensity = airDensity(rho27);
    if (trackTempC) {
        v.baseTrackTempC = *trackTempC;
        v.trackTempC = *trackTempC;
    }
    applyLowGrip(v, lowGrip, rules);
}

void applyLowGrip(VehiclePhysics& v, bool lowGrip, OvertakingRules rules) {
    const bool straight = rules == OvertakingRules::StraightMode2026;
    v.flapsLowGrip = straight ? std::optional<bool>(lowGrip) : std::nullopt;
    v.ersLowGrip = straight && lowGrip;
}

AeroChoice AeroChoice::fromJson(const std::string& json) {
    const std::string what = "aero";
    const Json j = parsed(json, what);
    const Json& o = object(j, what);
    known(o, what, {"packageDeg"});
    if (!o.contains("packageDeg") || !o.at("packageDeg").is_array() || o.at("packageDeg").size() != 2)
        refuse(what, "packageDeg is not [front, rear]");
    const Json& a = o.at("packageDeg");
    if (!a.at(0).is_number() || !a.at(1).is_number())
        refuse(what, "packageDeg is not two numbers in -90..90");
    const double f = a.at(0).get<double>();
    const double r = a.at(1).get<double>();
    if (!(std::isfinite(f) && std::isfinite(r) && std::abs(f) <= 90.0 && std::abs(r) <= 90.0))
        refuse(what, "packageDeg is not two numbers in -90..90");
    return AeroChoice{{f, r}};
}

RaceSession RaceSession::fromJson(const std::string& json) {
    const std::string what = "race session";
    const Json j = parsed(json, what);
    const Json& o = object(j, what);
    known(o, what, {"inRace", "timeTrial", "session"});
    if (o.contains("session")) {
        if (o.contains("inRace") || o.contains("timeTrial"))
            refuse(what, "give session or inRace/timeTrial, not both");
        const Json& name = o.at("session");
        const std::string s = name.is_string() ? name.get<std::string>() : std::string();
        if (s == "practice")
            return {false, false};
        if (s == "qualifying" || s == "timeTrial")
            return {false, true};
        if (s == "race")
            return {true, false};
        refuse(what, "session is not practice, qualifying, timeTrial or race");
    }
    return {optionalBool(o, what, "inRace").value_or(false),
            optionalBool(o, what, "timeTrial").value_or(false)};
}

void RaceSession::applyTo(VehiclePhysics& v) const {
    v.inRace = inRace;
    v.ersSession = inRace      ? EnergySession::Race
                   : timeTrial ? EnergySession::TimeTrial
                               : EnergySession::Practice;
}

LiveControls::Read LiveControls::fromJson(const std::string& json, const LiveControls& kept) {
    const std::string what = "live controls";
    const Json j = parsed(json, what);
    const Json& o = object(j, what);
    known(o, what,
          {"brakeBiasPct", "brakeBiasRangePct", "brakeMigrationPct", "engineMap", "ersMode", "motorDeployKw",
           "regenKw", "driveMode", "tcLevel", "tc2Level", "tcSlipAngleLevel", "absLevel", "diffEntry",
           "diffMid", "diffExit"});
    std::optional<std::array<double, 2>> range;
    if (has(o, "brakeBiasRangePct")) {
        const Json& a = o.at("brakeBiasRangePct");
        if (!a.is_array() || a.size() != 2)
            refuse(what, "brakeBiasRangePct is not [min, max] in 0..100");
        const auto n = [](const Json& x) {
            return x.is_number() ? x.get<double>() : std::numeric_limits<double>::quiet_NaN();
        };
        const double lo = n(a.at(0));
        const double hi = n(a.at(1));
        if (!(lo >= 0.0 && lo <= 100.0) || !(hi >= 0.0 && hi <= 100.0) || lo > hi)
            refuse(what, "brakeBiasRangePct is not [min, max] in 0..100");
        range = std::array<double, 2>{lo / 100.0, hi / 100.0};
    }
    const std::optional<std::array<double, 2>> clampRange = range ? range : kept.brakeBiasRange;
    LiveControls now;
    if (const auto pct = optionalNum(o, what, "brakeBiasPct")) {
        const double b = aiClamp(*pct / 100.0, 0.45, 0.88);
        now.brakeBias = clampRange ? aiClamp(b, (*clampRange)[0], (*clampRange)[1]) : b;
    }
    if (has(o, "ersMode")) {
        const Json& m = o.at("ersMode");
        if (!m.is_string())
            refuse(what, "ersMode is not a string");
        const std::string s = m.get<std::string>();
        if (s == "PSH")
            now.ersMode = PerformanceModeName::Psh;
        else if (s == "RAC")
            now.ersMode = PerformanceModeName::Rac;
        else if (s == "BAL")
            now.ersMode = PerformanceModeName::Bal;
        else if (s == "LIC")
            now.ersMode = PerformanceModeName::Lic;
        else if (s == "CHR")
            now.ersMode = PerformanceModeName::Chr;
        else
            refuse(what, "ersMode \"" + s + "\" is not PSH, RAC, BAL, LIC or CHR");
    }
    const auto level = [&](const char* key, double lo) -> std::optional<double> {
        const auto x = optionalNum(o, what, key);
        if (!x)
            return std::nullopt;
        return aiClamp(js::round(*x), lo, 12.0);
    };
    now.brakeBiasRange = range;
    if (const auto x = optionalNum(o, what, "brakeMigrationPct"))
        now.brakeMigration = aiClamp(*x / 100.0, 0.0, 0.06);
    if (const auto x = optionalNum(o, what, "engineMap"))
        now.engineMap = aiClamp(js::round(*x), 1.0, 5.0);
    if (const auto x = optionalNum(o, what, "motorDeployKw"))
        now.motorDeployKw = js::max(0.0, *x);
    if (const auto x = optionalNum(o, what, "regenKw"))
        now.regenKw = js::max(0.0, *x);
    now.driveMode = optionalNum(o, what, "driveMode");
    now.tcLevel = level("tcLevel", 0.0);
    now.tc2Level = level("tc2Level", 1.0);
    now.tcSlipAngleLevel = level("tcSlipAngleLevel", 0.0);
    now.absLevel = level("absLevel", 0.0);
    now.diffEntry = level("diffEntry", 1.0);
    now.diffMid = level("diffMid", 1.0);
    now.diffExit = level("diffExit", 1.0);
    const auto orKept = [](const auto& a, const auto& b) { return a ? a : b; };
    LiveControls after;
    after.brakeBias = orKept(now.brakeBias, kept.brakeBias);
    after.brakeBiasRange = clampRange;
    after.brakeMigration = orKept(now.brakeMigration, kept.brakeMigration);
    after.engineMap = orKept(now.engineMap, kept.engineMap);
    after.ersMode = orKept(now.ersMode, kept.ersMode);
    after.motorDeployKw = orKept(now.motorDeployKw, kept.motorDeployKw);
    after.regenKw = orKept(now.regenKw, kept.regenKw);
    after.driveMode = orKept(now.driveMode, kept.driveMode);
    after.tcLevel = orKept(now.tcLevel, kept.tcLevel);
    after.tc2Level = orKept(now.tc2Level, kept.tc2Level);
    after.tcSlipAngleLevel = orKept(now.tcSlipAngleLevel, kept.tcSlipAngleLevel);
    after.absLevel = orKept(now.absLevel, kept.absLevel);
    after.diffEntry = orKept(now.diffEntry, kept.diffEntry);
    after.diffMid = orKept(now.diffMid, kept.diffMid);
    after.diffExit = orKept(now.diffExit, kept.diffExit);
    return {now, after};
}

void LiveControls::applyTo(VehiclePhysics& v, bool cockpitDiff) const {
    const CarPhysicsConfig& cfg = v.config;
    const bool hasModes = cfg.ers.ersMaxDeploy > 0.0 && !cfg.hybridDials && !cfg.electricDrive;
    if (ersMode && hasModes)
        v.setPerformanceMode(*ersMode);
    if (v.config.hybridDials && !v.config.electricDrive) {
        const auto& d = *v.config.hybridDials;
        // The nearest step (the first of two as near)
        const auto step = [](const std::vector<double>& steps, double kw) -> std::optional<double> {
            std::optional<double> best;
            for (const double s : steps)
                if (!best || std::abs(s - kw) < std::abs(*best - kw))
                    best = s;
            return best;
        };
        const std::optional<double> deploy =
            motorDeployKw ? step(d.deployStepsKw, *motorDeployKw) : std::nullopt;
        const std::optional<double> regen = regenKw ? step(d.regenStepsKw, *regenKw) : std::nullopt;
        if (deploy)
            v.motorDeployKw = deploy;
        if (regen)
            v.regenKw = regen;
    }
    if (driveMode)
        v.setElectricDriveMode(*driveMode);
    // A car braking on its rear axle alone (a kart) has no bias to dial
    if (brakeBias && v.config.brakes.frontBias >= 0.05)
        v.setBrakeBias(*brakeBias);
    if (brakeMigration && v.config.brakes.brakeByWire != std::optional<bool>(false)) {
        // A dial at the car's own setting is that setting to the last bit, whatever its percentage rounds to
        const double own = v.config.brakes.migration ? v.config.brakes.migration->amount : 0.015;
        v.liveBrakeMigrationAmount = std::abs(*brakeMigration - own) < 1e-9 ? own : *brakeMigration;
    }
    if (engineMap)
        v.engineMap = *engineMap;
    if (cockpitDiff) {
        if (diffEntry)
            v.diffEntryLevel = *diffEntry;
        if (diffMid)
            v.diffMidLevel = *diffMid;
        if (diffExit)
            v.diffExitLevel = *diffExit;
    }
}

TrackSurface TrackSurface::fromJson(const std::string& json) {
    const std::string what = "track surface";
    const Json j = parsed(json, what);
    const Json& o = object(j, what);
    known(o, what, {"preset", "timeScale", "even", "rain"});
    const std::string p =
        o.contains("preset") && o.at("preset").is_string() ? o.at("preset").get<std::string>() : "";
    TrackSurface t;
    if (p == "green")
        t.preset = RubberStart::Green;
    else if (p == "light")
        t.preset = RubberStart::Light;
    else if (p == "medium")
        t.preset = RubberStart::Medium;
    else if (p == "natural")
        t.preset = RubberStart::Natural;
    else if (p == "heavy")
        t.preset = RubberStart::Heavy;
    else if (p == "saturated")
        t.preset = RubberStart::Saturated;
    else
        refuse(what, "preset is not green, light, medium, natural, heavy or saturated");
    t.rain = optionalNum(o, what, "rain").value_or(0.0);
    if (!(t.rain >= 0.0 && t.rain <= 1.0))
        refuse(what, "rain is not in 0..1");
    t.timeScale = atLeast(o, what, "timeScale", 0.0);
    t.even = optionalBool(o, what, "even").value_or(false);
    return t;
}

SimRealismFlags simRealismFromJson(const std::string& json) {
    const std::string what = "realism";
    const Json j = parsed(json, what);
    if (j.is_string()) {
        const std::string level = j.get<std::string>();
        if (level == "casual")
            return kCasualRealism;
        if (level == "standard")
            return kStandardRealism;
        if (level == "full")
            return kFullRealism;
        refuse(what, "\"" + level + "\" is not casual, standard or full");
    }
    const Json& o = object(j, what);
    known(o, what, {"tyreWearScale", "thermalGripScale", "fuelUse", "coldGarageStart", "wetSeverity"});
    const auto share = [&](const char* key) {
        const double x = atLeast(o, what, key, 0.0);
        if (x > 1.0)
            refuse(what, std::string(key) + " is over 1");
        return x;
    };
    const auto flag = [&](const char* key) {
        const auto b = optionalBool(o, what, key);
        if (!b)
            refuse(what, std::string(key) + " is not a boolean");
        return *b;
    };
    SimRealismFlags f;
    f.tyreWearScale = atLeast(o, what, "tyreWearScale", 0.0);
    f.thermalGripScale = share("thermalGripScale");
    f.fuelUse = flag("fuelUse");
    f.coldGarageStart = flag("coldGarageStart");
    f.wetSeverity = share("wetSeverity");
    return f;
}

void LiveControls::applyToAids(DriverAidsConfig& c) const {
    if (tcLevel)
        c.tcLevel = *tcLevel;
    if (tc2Level)
        c.tc2Level = *tc2Level;
    if (tcSlipAngleLevel)
        c.tcSlipAngleLevel = *tcSlipAngleLevel;
    if (absLevel)
        c.absLevel = *absLevel;
}

} // namespace lcd::v4
