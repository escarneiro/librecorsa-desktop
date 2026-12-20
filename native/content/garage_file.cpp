#include "content/garage_file.hpp"

#include "content/json_numbers.hpp"
#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "sim/car_setup.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace lcd {

namespace {

using Json = nlohmann::json;

std::optional<Json> parsed(std::string_view text) {
    try {
        return Json::parse(jsonWithoutInfinities(std::string(text)));
    } catch (const Json::exception&) {
        return std::nullopt;
    }
}

bool isFiniteNumber(const Json& value) {
    return value.is_number() && std::isfinite(value.get<double>());
}

/// Its finite number, if it is an object that has one by that name
std::optional<double> finiteAt(const Json& object, const char* name) {
    if (!object.is_object())
        return std::nullopt;
    const auto found = object.find(name);
    return found != object.end() && isFiniteNumber(*found) ? std::optional(found->get<double>()) : std::nullopt;
}

double into(double value, const std::array<double, 2>& range) {
    return js::min(range[1], js::max(range[0], value));
}

} // namespace

ChassisSetup readChassisSetup(std::string_view text) {
    ChassisSetup out;
    std::optional<Json> given = parsed(text);
    if (!given || !given->is_object())
        return out;
    Json& saved = *given;
    // Saved before the dampers were set per axle and speed: one bump and one rebound for all of them
    const std::array<std::pair<const char*, std::array<const char*, 4>>, 2> spread{{
        {"bumpPct", {"bumpFrontPct", "bumpRearPct", "fastBumpFrontPct", "fastBumpRearPct"}},
        {"reboundPct", {"reboundFrontPct", "reboundRearPct", "fastReboundFrontPct", "fastReboundRearPct"}},
    }};
    for (const auto& [old, names] : spread)
        if (saved.contains(old) && saved[old].is_number())
            for (const char* name : names)
                if (!saved.contains(name))
                    saved[name] = saved[old];
    for (std::size_t i = 0; i < kChassisFields; i++) {
        const auto found = saved.find(std::string(kChassisFieldNames[i]));
        if (found != saved.end() && isFiniteNumber(*found))
            out.values[i] = clampedChassisValue(static_cast<ChassisField>(i), found->get<double>());
    }
    return out;
}

std::string chassisSetupText(const ChassisSetup& setup) {
    std::string out = "{";
    for (std::size_t i = 0; i < kChassisFields; i++) {
        if (i > 0)
            out += ",";
        out += "\"" + std::string(kChassisFieldNames[i]) + "\":" + js::text(setup.values[i]);
    }
    return out + "}";
}

std::optional<TyreSetup> readTyreSetup(std::string_view text, const TyreSetupLimits& ranges) {
    const std::optional<Json> saved = parsed(text);
    if (!saved || !saved->is_object())
        return std::nullopt;
    // Per wheel, or per axle as it was saved before
    const Json pressures = saved->value("coldPressurePsi", Json());
    std::optional<std::array<double, 4>> each;
    const auto fl = finiteAt(pressures, "fl");
    const auto fr = finiteAt(pressures, "fr");
    const auto rl = finiteAt(pressures, "rl");
    const auto rr = finiteAt(pressures, "rr");
    if (fl && fr && rl && rr) {
        each = std::array{*fl, *fr, *rl, *rr};
    } else {
        const auto front = finiteAt(pressures, "front");
        const auto rear = finiteAt(pressures, "rear");
        if (front && rear)
            each = std::array{*front, *front, *rear, *rear};
    }
    const Json camber = saved->value("camberDeg", Json());
    const auto frontCamber = finiteAt(camber, "front");
    const auto rearCamber = finiteAt(camber, "rear");
    if (!each || !frontCamber || !rearCamber)
        return std::nullopt;
    TyreSetup out;
    for (std::size_t i = 0; i < 4; i++)
        out.pressures[i] = into((*each)[i], ranges.pressure);
    out.frontCamber = into(*frontCamber, ranges.frontCamber);
    out.rearCamber = into(*rearCamber, ranges.rearCamber);
    return out;
}

std::string GarageFile::chassisKey(std::string_view model) {
    return "lc.garage.chassis." + std::string(model);
}

std::string GarageFile::tyresKey(std::string_view model) {
    // The LC26 keeps the first key there was
    return model == "lc26" ? std::string("bugesera.tyreSetup") : "bugesera.tyreSetup." + std::string(model);
}

namespace {

/// The file as an object of texts; anything else (none, not JSON) as empty
Json entries(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return Json::object();
    std::ostringstream text;
    text << in.rdbuf();
    Json doc = Json::parse(text.str(), nullptr, false);
    return doc.is_object() ? doc : Json::object();
}

} // namespace

std::optional<std::string> GarageFile::entry(const std::string& key) const {
    const Json doc = entries(path_);
    const auto found = doc.find(key);
    if (found == doc.end() || !found->is_string())
        return std::nullopt;
    return found->get<std::string>();
}

ChassisSetup GarageFile::chassis(std::string_view model) const {
    const std::optional<std::string> text = entry(chassisKey(model));
    return text ? readChassisSetup(*text) : ChassisSetup{};
}

std::optional<TyreSetup> GarageFile::tyres(std::string_view model, const TyreSetupLimits& ranges) const {
    const std::optional<std::string> text = entry(tyresKey(model));
    return text ? readTyreSetup(*text, ranges) : std::nullopt;
}

void GarageFile::keep(std::string_view model, const ChassisSetup& chassis) {
    keep(chassisKey(model), chassisSetupText(chassis));
}

void GarageFile::keep(std::string_view model, const TyreSetup& tyres) {
    keep(tyresKey(model), tyreSetupText(tyres));
}

void GarageFile::keep(const std::string& key, const std::string& text) {
    Json doc = entries(path_);
    doc[key] = text;
    std::error_code error;
    if (path_.has_parent_path()) {
        std::filesystem::create_directories(path_.parent_path(), error);
        if (error)
            throw std::runtime_error("Can't make " + path_.parent_path().string() + ": " + error.message());
    }
    const std::filesystem::path next = std::filesystem::path(path_) += ".new";
    {
        std::ofstream out(next, std::ios::binary | std::ios::trunc);
        out << doc.dump(2) << '\n';
        out.flush();
        if (!out)
            throw std::runtime_error("Can't write " + next.string());
    }
    std::filesystem::rename(next, path_, error);
    if (error)
        throw std::runtime_error("Can't replace " + path_.string() + ": " + error.message());
}

std::string tyreSetupText(const TyreSetup& setup) {
    const auto& p = setup.pressures;
    return "{\"coldPressurePsi\":{\"fl\":" + js::text(p[0]) + ",\"fr\":" + js::text(p[1]) + ",\"rl\":" +
           js::text(p[2]) + ",\"rr\":" + js::text(p[3]) + "},\"camberDeg\":{\"front\":" +
           js::text(setup.frontCamber) + ",\"rear\":" + js::text(setup.rearCamber) + "}}";
}

} // namespace lcd
