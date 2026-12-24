#include "content/car_patch.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <string_view>
#include <utility>

// Its messages are the web version's too: people who make cars for one may look them up for the other

namespace lcd {

namespace {

using Json = nlohmann::ordered_json;
using Check = std::function<bool(const Json&)>;
using Checks = std::map<std::string, Check, std::less<>>;

constexpr std::size_t kMostProblems = 50;
constexpr std::size_t kLongestList = 4096;
/// Besides the first
constexpr std::size_t kMostTurbos = 8;

template <typename List> bool oneOf(std::string_view name, const List& names) {
    return std::ranges::find(names, name) != std::end(names);
}

// ---- Values that a car may leave out

bool isNumber(const Json& v) {
    return v.is_number();
}
bool isBoolean(const Json& v) {
    return v.is_boolean();
}
bool isPositive(const Json& v) {
    return v.is_number() && v.get<double>() > 0.0;
}
bool isPositiveOr0(const Json& v) {
    return v.is_number() && v.get<double>() >= 0.0;
}
/// 0 or more, and at most 1
bool isShare(const Json& v) {
    return isPositiveOr0(v) && v.get<double>() <= 1.0;
}

/// Points [x, y], with x going up
bool isCurve(const Json& v) {
    if (!v.is_array() || v.size() < 2)
        return false;
    for (std::size_t i = 0; i < v.size(); i++) {
        if (!v[i].is_array() || v[i].size() != 2 || !v[i][0].is_number())
            return false;
        if (i > 0 && !(v[i][0].get<double>() > v[i - 1][0].get<double>()))
            return false;
    }
    return true;
}

/// A curve without negative numbers
Check curveUpTo(std::size_t most) {
    return [most](const Json& v) {
        return isCurve(v) && v.size() <= most && std::ranges::all_of(v, [](const Json& point) {
                   return isPositiveOr0(point[0]) && isPositiveOr0(point[1]);
               });
    };
}

struct Optional {
    Check good;
    /// What it has to be, for a person
    std::string what;
    /// Of an object, the values that it may leave out in turn
    Checks inside{};
};

Optional object(const Checks& needed, const Checks& inside, std::string what) {
    const auto good = [needed, inside](const Json& v) {
        if (!v.is_object())
            return false;
        for (const auto& [name, check] : needed)
            if (!v.contains(name))
                return false;
        for (const auto& [name, value] : v.items()) {
            const auto a = needed.find(name);
            const auto b = inside.find(name);
            if (a != needed.end() ? !a->second(value) : b == inside.end() || !b->second(value))
                return false;
        }
        return true;
    };
    return {good, std::move(what), inside};
}

/// By place, with `*` for an axle's or a compound's name
const std::map<std::string, Optional, std::less<>>& optionals() {
    const Check growth = isPositiveOr0;
    const Optional turbo = object(
        {{"maxBoost", isPositiveOr0},
         {"referenceRpm", isPositive},
         {"gamma", isNumber},
         {"spoolUpS", isPositive},
         {"spoolRefRpm", isPositive},
         {"spoolDownS", isPositive},
         {"displayMaxBoostBar", isPositiveOr0}},
        {{"throttleInBoostLaw", isBoolean}},
        "a turbo: maxBoost, referenceRpm, gamma, spoolUpS, spoolRefRpm, spoolDownS, displayMaxBoostBar "
        "(times and speeds above 0), and throttleInBoostLaw (true or false) if it has one");
    const auto moreTurbos = [good = turbo.good](const Json& v) {
        return v.is_array() && !v.empty() && v.size() <= kMostTurbos && std::ranges::all_of(v, good);
    };
    static const std::map<std::string, Optional, std::less<>> all{
        {"profile.config.clutch.launchRpm", {isPositive, "an engine speed above 0 (rpm)"}},
        {"profile.config.engine.turbo", turbo},
        {"profile.config.engine.extraTurbos",
         {moreTurbos,
          "1 to 8 extra turbos, each with maxBoost, referenceRpm, gamma, spoolUpS, spoolRefRpm, "
          "spoolDownS, displayMaxBoostBar (times and speeds above 0), and throttleInBoostLaw if it "
          "has one"}},
        {"profile.config.engine.torqueByGear",
         {curveUpTo(32), "[gear, torque share] points, gears rising, shares 0 or more"}},
        {"profile.config.awd.centre.maxTorqueByGear",
         {curveUpTo(32), "[gear, Nm] points, gears rising, torques 0 or more"}},
        {"profile.config.engine.airDensitySensitivity", {isPositiveOr0, "a share of 0 or more"}},
        {"profile.config.chassis.fuelTank",
         object({{"y", isNumber}, {"z", isNumber}}, {}, "{ y, z } (m from the CG)")},
        {"profile.config.chassis.ffbReferenceNm", {isPositive, "a torque above 0 (Nm)"}},
        {"profile.config.suspensions.*.bumpStop.hardStop",
         object({{"range", isPositiveOr0}, {"rate", isPositiveOr0}}, {}, "{ range, rate }, 0 or more")},
        {"profile.config.suspensions.*.rockerProgressivityPerM",
         {[](const Json& v) { return v.is_number() && v.get<double>() >= -20.0 && v.get<double>() <= 20.0; },
          "a number from -20 to 20 (per m)"}},
        {"profile.config.tyreCompounds.*.front.radiusGrowthPerRadS",
         {growth, "a growth of 0 or more (m per rad/s)"}},
        {"profile.config.tyreCompounds.*.rear.radiusGrowthPerRadS",
         {growth, "a growth of 0 or more (m per rad/s)"}},
        {"profile.config.tyreCompounds.*.modelData.rollingResistanceSlipGain",
         {isPositiveOr0, "a gain of 0 or more"}},
        {"profile.config.tyreCompounds.*.pressureData.pressureRollingGain",
         {isPositiveOr0, "a gain of 0 or more"}},
        {"profile.config.tyreCompounds.*.thermalData.surfaceHysteresis",
         {isPositiveOr0, "a surface rolling hysteresis of 0 or more (W per N per m/s)"}},
        {"profile.config.tyreCompounds.*.wetTraits",
         object(
             {{"dryGrip", isPositive},
              {"wetGrip", isPositive},
              {"clearMm", isPositiveOr0},
              {"tempShiftC", isNumber},
              {"dryWearScale", isPositive},
              {"dryHeatScale", isPositive},
              {"wetWearScale", isPositive}},
             {{"treadDepthMm", isPositiveOr0}},
             "{ dryGrip, wetGrip, clearMm, tempShiftC, dryWearScale, dryHeatScale, wetWearScale (rates and "
             "grips above 0, clearMm 0 or more), and treadDepthMm (0 or more, mm) if it has one }")},
        {"profile.config.tyreCompounds.*.wear",
         object({{"curve", curveUpTo(64)}}, {{"loadScaled", isBoolean}, {"loadRefN", isPositive}},
                "{ curve: [distance, grip] points, rising, 0 or more }, and loadScaled (true or false) and "
                "loadRefN (above 0, N) if it has them")},
        {"profile.config.brakes.handbrakeTorqueNm", {isPositive, "a torque above 0 (Nm)"}},
        {"profile.speedProfile",
         object(
             {{"massKg", isPositive},
              {"downforceCoef", isPositiveOr0},
              {"dragCoef", isPositive},
              {"rearDownforceShare", isShare},
              {"rearWeightFraction", [](const Json& v) { return isPositive(v) && v.get<double>() < 1.0; }},
              {"muLat", isPositive},
              {"muLong", isPositive},
              {"maxBrakeForceN", isPositive},
              {"maxDrivePowerW", isPositive},
              {"vMaxMs", isPositive}},
             {{"muLoadExp", isPositiveOr0}},
             "a car's plan: massKg, downforceCoef, dragCoef, rearDownforceShare, rearWeightFraction, muLat, "
             "muLong, maxBrakeForceN, maxDrivePowerW, vMaxMs (shares from 0 to 1, the rest above 0), and "
             "muLoadExp (0 or more) if it has one")},
    };
    return all;
}

/// Right at the top of the profile, above 0
constexpr std::array kOptionalNumbers{"understeerRadPerMs2", "fuelFlowKgS",       "fuelLPerS1000Rpm",
                                      "steerRatio",          "setupPressureRefC", "aiMaxKerbRiseM"};

/// The web version lets a file add these. Here they need physics that isn't ported.
constexpr std::array kNotYet{"profile.config.eAxle", "profile.config.electricDrive"};

// ---- Rules about places

constexpr std::array kLocked{"profile.id", "profile.model", "profile.bodyPlan",
                             "profile.config.chassis.bodyPlan"};

/// Lists of any length. Others of two or three numbers keep theirs: a range, or a place.
constexpr std::array kFreeLists{"ratios", "frontRh", "rearRh", "deployStepsKw", "regenStepsKw"};

/// What the simulation divides by
constexpr std::array kPositive{"totalMassKg",
                               "unsprungMassFront",
                               "unsprungMassRear",
                               "wheelInertiaFront",
                               "wheelInertiaRear",
                               "wheelbase",
                               "trackWidthFront",
                               "trackWidthRear",
                               "cgHeight",
                               "radius",
                               "rimRadius",
                               "width",
                               "ratios",
                               "finalDrive",
                               "redline_rpm",
                               "upshift_rpm",
                               "downshift_rpm",
                               "maxRoadWheelDeg",
                               "inertia",
                               "slip_ratio_limit",
                               "spoolUpS",
                               "spoolDownS",
                               "referenceRpm",
                               "brakeThermalEfficiency",
                               "lowerHeatingValueMJPerKg",
                               "ERS_MAX_CHARGE",
                               "ffbReferenceNm"};

constexpr std::array kRearParts{"modelData", "camberData", "pressureData", "thermalData"};

constexpr std::string_view kCompounds = "profile.config.tyreCompounds.";
constexpr std::string_view kSuspensions = "profile.config.suspensions.";

/// The last name in a path, without one place in a list
std::string_view lastName(std::string_view path) {
    path.remove_prefix(path.rfind('.') + 1); // 0 without a point
    if (path.ends_with(']'))
        path = path.substr(0, path.rfind('['));
    return path;
}

bool staysPositive(std::string_view path) {
    const std::string_view name = lastName(path);
    return oneOf(name, kPositive) || path.find(".inertia.") != path.npos || name.ends_with("mass") ||
           name.ends_with("Mass") || name.ends_with("massKg") || name.ends_with("MassKg");
}

/// With `*` in place of the name of an axle or a compound
std::string generalPath(const std::string& path) {
    for (const std::string_view start : {kCompounds, kSuspensions}) {
        if (!path.starts_with(start) || path.size() == start.size() || path[start.size()] == '.')
            continue;
        const std::size_t end = path.find('.', start.size());
        return std::string(start) + "*" + (end == path.npos ? "" : path.substr(end));
    }
    return path;
}

bool isCompound(std::string_view path) {
    return path.starts_with(kCompounds) && path.size() > kCompounds.size() &&
           path.find('.', kCompounds.size()) == path.npos;
}

const char* kindOf(const Json& v) {
    if (v.is_null())
        return "null";
    if (v.is_array())
        return "list";
    if (v.is_object())
        return "object";
    if (v.is_string())
        return "string";
    return v.is_boolean() ? "boolean" : "number";
}

// ---- The changes

class Changes {
public:
    explicit Changes(std::vector<std::string>& problems) : problems_(problems) {}

    Json value(const Json& base, const Json& change, const std::string& path);
    /// One that the car doesn't have
    void addTo(Json& out, const std::string& name, const Json& value, const std::string& path);
    bool isLocked(const std::string& path);

private:
    Json list(const Json& base, const Json& change, const std::string& path);
    Json inside(const Json& base, const Json& change, const std::string& path);
    Json rearTyre(const Json& compound, const Json& change, const std::string& path);

    void problem(const std::string& path, const std::string& what) {
        problems_.push_back(path + ": " + what);
    }

    std::vector<std::string>& problems_;
};

bool Changes::isLocked(const std::string& path) {
    if (!oneOf(path, kLocked))
        return false;
    problem(path, "set by the game (a car's outline is mod.json's bodyPlan)");
    return true;
}

Json Changes::value(const Json& base, const Json& change, const std::string& path) {
    if (problems_.size() >= kMostProblems || isLocked(path))
        return base;
    const auto notA = [&](const char* kind) {
        problem(path, std::string("is a ") + kindOf(base) + " in the base model, not " + kind);
        return base;
    };
    if (change.is_number()) {
        if (!base.is_number())
            return notA("a number");
        if (base.get<double>() > 0.0 && change.get<double>() <= 0.0 && staysPositive(path)) {
            problem(path, "must stay above 0, as the base model's is");
            return base;
        }
        return change;
    }
    if (change.is_boolean())
        return base.is_boolean() ? change : notA("a boolean");
    if (change.is_string())
        return base.is_string() ? change : notA("a string");
    if (change.is_array())
        return base.is_array() ? list(base, change, path) : notA("a list");
    if (change.is_object())
        return base.is_object() ? inside(base, change, path) : notA("an object");
    problem(path, "null is not a value a profile holds");
    return base;
}

Json Changes::list(const Json& base, const Json& change, const std::string& path) {
    if (change.empty() || change.size() > kLongestList) {
        problem(path, "must hold 1 to 4096 values");
        return base;
    }
    if (base.empty()) {
        problem(path, "is empty in the base model, so there is nothing to change");
        return base;
    }
    if ((base.size() == 2 || base.size() == 3) && std::ranges::all_of(base, isNumber) &&
        !oneOf(lastName(path), kFreeLists) && change.size() != base.size()) {
        problem(path, "must hold " + std::to_string(base.size()) + " numbers, as the base model's does");
        return base;
    }
    // Past the car's own list, its first item says what is allowed
    Json out = Json::array();
    for (std::size_t i = 0; i < change.size(); i++)
        out.push_back(
            value(i < base.size() ? base[i] : base[0], change[i], path + "[" + std::to_string(i) + "]"));
    if (isCurve(base) && !isCurve(out))
        problem(path, "must be [x, y] points with x rising, as the base model's are");
    return out;
}

void Changes::addTo(Json& out, const std::string& name, const Json& value, const std::string& path) {
    const std::string at = path + "." + name;
    if (oneOf(at, kNotYet)) {
        problem(at, "the desktop version can't do this yet");
        return;
    }
    if (const auto own = optionals().find(generalPath(at)); own != optionals().end()) {
        if (own->second.good(value))
            out[name] = value;
        else
            problem(at, "must be " + own->second.what);
        return;
    }
    if (const auto holder = optionals().find(generalPath(path)); holder != optionals().end()) {
        if (const auto field = holder->second.inside.find(name); field != holder->second.inside.end()) {
            if (field->second(value))
                out[name] = value;
            else
                problem(at, "must be its " + name + " as " + holder->second.what + " gives it");
            return;
        }
    }
    problem(at, "the base model has no such value");
}

Json Changes::inside(const Json& base, const Json& change, const std::string& path) {
    Json out = base;
    const bool compound = isCompound(path);
    for (const auto& [name, v] : change.items()) {
        if (compound && name == "rearOverride")
            continue;
        if (base.contains(name))
            out[name] = value(base[name], v, path + "." + name);
        else
            addTo(out, name, v, path);
    }
    // Last: it is checked against what the front has by now
    if (compound && change.contains("rearOverride"))
        out["rearOverride"] = rearTyre(out, change["rearOverride"], path + ".rearOverride");
    return out;
}

Json Changes::rearTyre(const Json& compound, const Json& change, const std::string& path) {
    Json out = compound.contains("rearOverride") ? compound["rearOverride"] : Json::object();
    if (!change.is_object()) {
        problem(path, "must be an object of the rear tyre's own values");
        return out;
    }
    for (const auto& [part, values] : change.items()) {
        const std::string at = path + "." + part;
        if (!oneOf(part, kRearParts) || !compound.contains(part)) {
            problem(at, "the base model has no such value");
            continue;
        }
        if (!values.is_object()) {
            problem(at, "must be an object of the rear tyre's own values");
            continue;
        }
        const Json& front = compound[part];
        Json merged = out.contains(part) ? out[part] : Json::object();
        for (const auto& [name, v] : values.items()) {
            if (front.contains(name))
                merged[name] = value(merged.contains(name) ? merged[name] : front[name], v, at + "." + name);
            else
                problem(at + "." + name, "the base model has no such value");
        }
        out[part] = merged;
    }
    return out;
}

/// Values that are fine alone but not together
void checkTogether(const Json& car, std::vector<std::string>& problems) {
    const Json& chassis = car.at("config").at("chassis");
    const auto number = [&](const char* name) { return chassis.at(name).get<double>(); };
    const double front = number("frontWeightFraction");
    if (!(front > 0.0 && front < 1.0))
        problems.emplace_back("profile.config.chassis.frontWeightFraction: must be between 0 and 1");
    if (!(number("totalMassKg") - 2.0 * number("unsprungMassFront") - 2.0 * number("unsprungMassRear") > 0.0))
        problems.emplace_back("profile.config.chassis: totalMassKg must be more than the four wheels' "
                              "unsprung mass (2 × front + 2 × rear)");

    // A map of the downforce: a row per rear height, a value per front height
    const Json& aero = car.at("config").at("aero");
    const auto map = aero.find("rhMap");
    if (map == aero.end())
        return;
    const auto rises = [](const Json& heights) {
        return std::ranges::adjacent_find(heights, [](const Json& a, const Json& b) {
                   return a.get<double>() >= b.get<double>();
               }) == heights.end();
    };
    const std::string at = "profile.config.aero.rhMap.";
    for (const char* axis : {"frontRh", "rearRh"})
        if (!rises(map->at(axis)))
            problems.push_back(at + axis + ": the heights must rise");
    const std::size_t rows = map->at("rearRh").size();
    const std::size_t values = map->at("frontRh").size();
    for (const char* name : {"cl", "cd", "balance"}) {
        const Json& table = map->at(name);
        if (table.size() != rows ||
            !std::ranges::all_of(table, [&](const Json& row) { return row.is_array() && row.size() == values; }))
            problems.push_back(at + name + ": must be " + std::to_string(rows) + " rows (rearRh) of " +
                               std::to_string(values) + " values (frontRh)");
    }
}

} // namespace

Json patchedProfile(const Json& car, const Json& file, std::vector<std::string>& problems) {
    const auto refuse = [&](const char* why) {
        problems.push_back(std::string("physics file: ") + why);
        return car;
    };
    if (!file.is_object())
        return refuse("must be a JSON object");
    if (const auto format = file.find("format");
        format == file.end() || !format->is_number() || format->get<double>() != 1.0)
        return refuse("format must be 1");
    const auto profile = file.find("profile");
    if (profile == file.end() || !profile->is_object())
        return refuse("\"profile\" must be an object of the values it changes");

    Changes changes(problems);
    Json out = car;
    for (const auto& [name, value] : profile->items()) {
        const std::string path = "profile." + name;
        if (changes.isLocked(path))
            continue;
        if (out.contains(name)) {
            out[name] = changes.value(out[name], value, path);
        } else if (oneOf(name, kOptionalNumbers)) {
            if (isPositive(value))
                out[name] = value;
            else
                problems.push_back(path + ": must be a number above 0");
        } else {
            changes.addTo(out, name, value, "profile");
        }
    }
    if (problems.empty())
        checkTogether(out, problems);
    if (problems.size() > kMostProblems)
        problems.resize(kMostProblems);
    return out;
}

} // namespace lcd
