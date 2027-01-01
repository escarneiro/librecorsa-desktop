#include "v4/world/fuel.hpp"

#include "core/jsmath.hpp"
#include "v4/calibration.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <stdexcept>
#include <string>

namespace lcd::v4 {

namespace {

double rate(const nlohmann::json& x, const std::string& key) {
    if (!x.is_number() || !std::isfinite(x.get<double>()) || x.get<double>() < 0.0)
        throw std::runtime_error("fuel: " + key + " is not a number >= 0");
    return x.get<double>();
}

double field(const nlohmann::json& o, const std::string& key) {
    if (!o.contains(key))
        throw std::runtime_error("fuel: fuelFromEngineWork." + key + " missing");
    return rate(o.at(key), key);
}

/// `mapFlowMult`: the engine map's share of the flow
double mapFlowMult(double map) {
    if (map == 1.0)
        return 1.04;
    if (map == 2.0)
        return 1.0;
    if (map == 3.0)
        return 0.96;
    if (map == 4.0)
        return 0.90;
    return 0.85;
}

} // namespace

FuelFlow FuelFlow::fromJson(const nlohmann::json& v) {
    if (!v.is_object())
        throw std::runtime_error("fuel: not an object");
    for (const auto& [k, _] : v.items())
        if (k != "fuelLPerS1000Rpm" && k != "fuelFlowCurveKgS" && k != "fuelFlowKgS" &&
            k != "fuelFromEngineWork")
            throw std::runtime_error("fuel: no field \"" + k + "\"");
    if (v.contains("fuelLPerS1000Rpm"))
        return {PerRpm{rate(v.at("fuelLPerS1000Rpm"), "fuelLPerS1000Rpm")}};
    if (v.contains("fuelFlowCurveKgS")) {
        const nlohmann::json& c = v.at("fuelFlowCurveKgS");
        if (!c.is_array())
            throw std::runtime_error("fuel: fuelFlowCurveKgS is not an array");
        LutPoints points;
        for (const nlohmann::json& p : c) {
            if (!p.is_array() || p.size() != 2)
                throw std::runtime_error("fuel: fuelFlowCurveKgS holds [rpm, kg/s] pairs");
            if (!p[0].is_number() || !p[1].is_number() || !std::isfinite(p[0].get<double>()) ||
                !std::isfinite(p[1].get<double>()) || p[1].get<double>() < 0.0)
                throw std::runtime_error("fuel: fuelFlowCurveKgS holds [rpm, kg/s >= 0] pairs");
            points.push_back({p[0].get<double>(), p[1].get<double>()});
        }
        return {Lut(points)};
    }
    if (v.contains("fuelFlowKgS"))
        return {Constant{rate(v.at("fuelFlowKgS"), "fuelFlowKgS")}};
    if (v.contains("fuelFromEngineWork")) {
        const nlohmann::json& w = v.at("fuelFromEngineWork");
        if (!w.is_object())
            throw std::runtime_error("fuel: fuelFromEngineWork is not an object");
        const double bte = field(w, "brakeThermalEfficiency");
        const double lhv = field(w, "lowerHeatingValueMJPerKg");
        return {EngineWork{bte * lhv * 1e6, field(w, "idleKgS")}};
    }
    return {};
}

double FuelFlow::burnKg(const VehiclePhysics& v, double dt) const {
    const double throttle = v.telemetry.throttle;
    double rateKgS = 0.0;
    if (const auto* work = std::get_if<EngineWork>(&flow)) {
        const bool running =
            !v.telemetry.engineStalled && !v.electricOnly && v.rpm() > 0.5 * v.config.engine.idleRpm;
        rateKgS = running && work->fuelJPerKg > 0.0
                      ? js::max(work->idleKgS, v.iceMechanicalPowerW / work->fuelJPerKg)
                      : 0.0;
    } else if (throttle <= 0.01) {
        rateKgS = 0.0;
    } else if (const auto* l = std::get_if<PerRpm>(&flow)) {
        rateKgS = v.rpm() / 1000.0 * l->litres * kFuelKgPerL * mapFlowMult(v.engineMap) * throttle;
    } else if (const auto* lut = std::get_if<Lut>(&flow)) {
        rateKgS = lut->evaluate(v.rpm()) * mapFlowMult(v.engineMap) * throttle;
    } else if (const auto* kgs = std::get_if<Constant>(&flow)) {
        rateKgS = kgs->kgS * mapFlowMult(v.engineMap) * throttle;
    }
    return rateKgS * dt;
}

std::optional<FuelFlow> v4FuelFlow(std::string_view carId) {
    constexpr double kIdleFuelKgS = 0.0007;
    constexpr double kF12026FuelKw = 3.0e6 / 3600.0;
    const auto byWork = [](double efficiency, double mjPerKg) {
        return FuelFlow{FuelFlow::EngineWork{efficiency * mjPerKg * 1e6, kIdleFuelKgS}};
    };
    const std::string_view m = calibration::physicsModel(carId);
    if (m == "amg-gt3")
        return FuelFlow{FuelFlow::Constant{0.028}};
    if (m == "oreca-07")
        return FuelFlow{FuelFlow::PerRpm{0.005}};
    if (m == "lc26")
        return byWork(421.3 / kF12026FuelKw, 39.5);
    if (m == "f12026-car")
        return byWork(426.7 / kF12026FuelKw, 39.5);
    if (m == "lc-lmdh" || m == "audi-r8-hit")
        return byWork(0.37, 43.5);
    if (m == "nissan-r32-jtcc" || m == "nissan-r33-jgtc" || m == "porsche-934-rsr")
        return byWork(0.27, 43.0);
    for (const std::string_view id :
         {"aston-vantage-gte", "bmw-m1-procar",   "bmw-m6-gt3",     "cat04",
          "chaparral-2d",      "chaparral-2d-67", "copa-montana",   "f1-2007",
          "ferrari-488-gte",   "lc-gt3",          "liana",          "ligier-jsp4",
          "mtr-496r",          "mx5-gt4",         "nissan-gtr-gt1", "porsche-911-rsr",
          "vanwall-680",       "vw-scirocco-gtx", "zonda-c12r",     "euronascar",
          "fr35-2014",         "legends-car",     "mclaren-mp4-13", "mx5-cup"})
        if (m == id)
            return byWork(0.30, 43.0);
    return std::nullopt;
}

VehicleInputs speedLimited(const VehicleInputs& vin, double speedMs, double limitMs) {
    constexpr double kTaperMs = 1.5;
    constexpr double kBrakePerMs = 0.35;
    constexpr double kBrakeMax = 0.5;
    if (!std::isfinite(limitMs) || limitMs <= 0.0)
        return vin;
    const double v = std::isfinite(speedMs) ? speedMs : 0.0;
    const double cap = js::max(0.0, js::min(1.0, (limitMs - v) / kTaperMs));
    const double over = v - limitMs;
    const double cut = over >= 0.0 ? 0.0 : 1.0;
    const double brake = over > 0.0 ? js::min(kBrakeMax, over * kBrakePerMs) : 0.0;
    VehicleInputs out = vin;
    out.throttle = js::min(vin.throttle, cap);
    out.brake = js::max(vin.brake, brake);
    // Any cut already asked for (a dry tank, the traction control's) stands where it is deeper
    out.ignitionCut = vin.ignitionCut ? js::min(*vin.ignitionCut, cut) : cut;
    return out;
}

} // namespace lcd::v4
