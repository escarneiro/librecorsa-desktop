#include "content/garage_file.hpp"

#include "content/json_numbers.hpp"
#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "sim/car_setup.hpp"
#include "sim/setup_sheet.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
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

/// Its whole numbers as integers, as JSON.stringify writes them (0 for 0.0 and -0)
void wholeNumbers(Json& value) {
    if (value.is_number_float()) {
        const double x = value.get<double>();
        if (std::isfinite(x) && x == std::trunc(x) && std::abs(x) < 9007199254740992.0)
            value = static_cast<std::int64_t>(x);
    } else if (value.is_structured()) {
        for (Json& part : value)
            wholeNumbers(part);
    }
}

double into(double value, const std::array<double, 2>& range) {
    return js::min(range[1], js::max(range[0], value));
}

} // namespace

namespace {

/// A saved chassis setup as the web's `clampChassisSetup` takes one: anything but an object is none
ChassisSetup chassisOf(Json saved) {
    ChassisSetup out;
    if (!saved.is_object())
        return out;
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

Json chassisJson(const ChassisSetup& setup) {
    Json out = Json::object();
    for (std::size_t i = 0; i < kChassisFields; i++)
        out[std::string(kChassisFieldNames[i])] = setup.values[i];
    return out;
}

/// A number as JSON writes it: one that isn't finite is null
Json numberJson(double value) {
    return std::isfinite(value) ? Json(value) : Json();
}

/// Anything but a number as NaN
double numberOr(const Json& value) {
    return value.is_number() ? value.get<double>() : NAN;
}

} // namespace

ChassisSetup readChassisSetup(std::string_view text) {
    const std::optional<Json> given = parsed(text);
    return given ? chassisOf(*given) : ChassisSetup{};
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

std::vector<GaragePreset> readGaragePresets(std::string_view text, const GarageData& garage) {
    const std::optional<Json> list = parsed(text);
    std::vector<GaragePreset> out;
    if (!list || !list->is_array())
        return out;
    for (const Json& saved : *list) {
        if (!saved.is_object() || !saved.contains("name") || !saved["name"].is_string())
            continue;
        GaragePreset preset;
        preset.name = saved["name"].get<std::string>();
        preset.id = saved.value("id", Json()).is_string() ? saved["id"].get<std::string>() : "";
        preset.chassis = chassisOf(saved.value("chassis", Json()));
        // As saved, for sharing it: "" for none, "?" for one that isn't a word (which a share refuses)
        const auto word = [&saved](const char* key) {
            const auto found = saved.find(key);
            return found == saved.end() ? std::string() : found->is_string() ? found->get<std::string>() : "?";
        };
        preset.compound = word("compound");
        preset.aero = word("aero");
        // Per wheel, or per axle as saved before; a value that isn't a number goes back to the car's own when loaded
        // A list in its place has none of its values, as the web reads it
        if (const Json tyre = saved.value("tyre", Json()); tyre.is_object() || tyre.is_array()) {
            TyreSetup tyres;
            const Json psi = tyre.is_object() ? tyre.value("coldPressurePsi", Json()) : Json();
            const auto front = finiteAt(psi, "front");
            const auto rear = finiteAt(psi, "rear");
            const bool each = finiteAt(psi, "fl") && finiteAt(psi, "fr") && finiteAt(psi, "rl") && finiteAt(psi, "rr");
            for (std::size_t i = 0; i < 4; i++) {
                static constexpr std::array<const char*, 4> wheels{"fl", "fr", "rl", "rr"};
                tyres.pressures[i] = !each && front && rear ? (i < 2 ? *front : *rear)
                                     : psi.is_object()      ? numberOr(psi.value(wheels[i], Json()))
                                                            : NAN;
            }
            const Json camber = tyre.is_object() ? tyre.value("camberDeg", Json()) : Json();
            tyres.frontCamber = camber.is_object() ? numberOr(camber.value("front", Json())) : NAN;
            tyres.rearCamber = camber.is_object() ? numberOr(camber.value("rear", Json())) : NAN;
            preset.tyres = tyres;
        }
        // Each dial it has, on today's TC and ABS scales: a level saved before them goes to the nearest one
        if (const Json tuner = saved.value("tuner", Json()); tuner.is_object()) {
            for (std::size_t i = 0; i < kNumberDials; i++)
                if (const auto found = tuner.find(std::string(kTunerDialNames[i])); found != tuner.end())
                    preset.tuner[i] = numberOr(*found);
            const auto onScale = [&saved](std::optional<double>& level, const char* scale,
                                          const std::optional<std::array<int, 13>>& old) {
                if (!level || !std::isfinite(*level))
                    return;
                const auto found = saved.find(scale);
                if (found != saved.end() && found->is_number() && found->get<double>() == kSetupScale)
                    return;
                const auto at = static_cast<std::size_t>(js::max(0.0, js::min(12.0, js::round(*level))));
                level = old ? (*old)[at] : static_cast<double>(at);
            };
            onScale(preset.tuner[static_cast<std::size_t>(TunerDial::TractionLevel)], "tcScale",
                    garage.oldTractionLevels);
            onScale(preset.tuner[static_cast<std::size_t>(TunerDial::AbsLevel)], "absScale", garage.oldAbsLevels);
        }
        preset.kept = saved.dump();
        out.push_back(std::move(preset));
    }
    return out;
}

std::string garagePresetsText(const std::vector<GaragePreset>& presets, std::string_view model) {
    Json list = Json::array();
    for (std::size_t k = 0; k < presets.size() && k < kGaragePresetsMost; k++) {
        const GaragePreset& preset = presets[k];
        const std::optional<Json> kept = preset.kept.empty() ? std::nullopt : parsed(preset.kept);
        Json one;
        if (kept && kept->is_object()) {
            // As the web writes back what it read: the same object, the chassis in its limits, the pressures per
            // wheel where they could be read, the TC and ABS levels on today's scales
            one = *kept;
            if (one.contains("tyre") && one["tyre"].is_object() && one["tyre"].contains("coldPressurePsi")) {
                const Json psi = one["tyre"]["coldPressurePsi"];
                const bool each =
                    finiteAt(psi, "fl") && finiteAt(psi, "fr") && finiteAt(psi, "rl") && finiteAt(psi, "rr");
                const auto front = finiteAt(psi, "front");
                const auto rear = finiteAt(psi, "rear");
                if (each)
                    one["tyre"]["coldPressurePsi"] = {
                        {"fl", psi["fl"]}, {"fr", psi["fr"]}, {"rl", psi["rl"]}, {"rr", psi["rr"]}};
                else if (front && rear)
                    one["tyre"]["coldPressurePsi"] = {{"fl", *front}, {"fr", *front}, {"rl", *rear}, {"rr", *rear}};
            }
            Json tuner = one.contains("tuner") && one["tuner"].is_object() ? one["tuner"] : Json::object();
            for (const TunerDial dial : {TunerDial::TractionLevel, TunerDial::AbsLevel}) {
                const std::optional<double>& level = preset.tuner[static_cast<std::size_t>(dial)];
                if (level && std::isfinite(*level))
                    tuner[std::string(kTunerDialNames[static_cast<std::size_t>(dial)])] = *level;
            }
            one["tuner"] = tuner;
        } else {
            one = Json::object();
            one["id"] = preset.id;
            one["name"] = preset.name;
            one["savedAt"] = preset.savedAt;
            if (preset.tyres) {
                const TyreSetup& t = *preset.tyres;
                one["tyre"] = {{"coldPressurePsi",
                                {{"fl", numberJson(t.pressures[0])},
                                 {"fr", numberJson(t.pressures[1])},
                                 {"rl", numberJson(t.pressures[2])},
                                 {"rr", numberJson(t.pressures[3])}}},
                               {"camberDeg",
                                {{"front", numberJson(t.frontCamber)}, {"rear", numberJson(t.rearCamber)}}}};
            }
            one["compound"] = preset.compound;
            one["aero"] = preset.aero;
            Json tuner = Json::object();
            for (std::size_t i = 0; i < kNumberDials; i++)
                if (preset.tuner[i])
                    tuner[std::string(kTunerDialNames[i])] = numberJson(*preset.tuner[i]);
            one["tuner"] = tuner;
        }
        one["vehicle"] = std::string(model);
        one["chassis"] = chassisJson(preset.chassis);
        one["tcScale"] = kSetupScale;
        one["absScale"] = kSetupScale;
        list.push_back(std::move(one));
    }
    wholeNumbers(list);
    return list.dump();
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

std::string GarageFile::presetsKey(std::string_view model) {
    return "lc.garage.presets." + std::string(model);
}

std::vector<GaragePreset> GarageFile::presets(std::string_view model, const GarageData& garage) const {
    const std::optional<std::string> text = entry(presetsKey(model));
    return text ? readGaragePresets(*text, garage) : std::vector<GaragePreset>{};
}

void GarageFile::keep(std::string_view model, const std::vector<GaragePreset>& presets) {
    keep(presetsKey(model), garagePresetsText(presets, model));
}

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
    if (text.empty())
        doc.erase(key);
    else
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

namespace {

constexpr std::array<std::string_view, 3> kAssistPresets{"pro", "semi_pro", "assisted"};

/// A dial's level in its range (TC2's lowest is 1), or none for anything but a finite number (the web's `dialLevel`)
std::optional<double> dialLevel(TunerDial dial, const Json& value) {
    if (!isFiniteNumber(value))
        return std::nullopt;
    return js::max(dial == TunerDial::TractionCutLevel ? 1.0 : 0.0, js::min(12.0, js::round(value.get<double>())));
}
std::optional<double> dialLevel(TunerDial dial, const std::optional<double>& value) {
    return value ? dialLevel(dial, Json(*value)) : std::nullopt;
}

/// A level saved on another scale than today's, by the car's old table (`tcLevelOnScale`, `absLevelOnScale`)
double onScale(double level, const Json& scale, const std::optional<std::array<int, 13>>& old) {
    if (scale.is_number() && scale.get<double>() == kSetupScale)
        return level;
    const auto at = static_cast<std::size_t>(js::max(0.0, js::min(12.0, js::round(level))));
    return old ? (*old)[at] : static_cast<double>(at);
}

} // namespace

std::optional<SavedAids> readSavedAids(std::string_view text, const GarageData& garage) {
    const std::optional<Json> raw = parsed(text);
    if (!raw || !raw->is_object())
        return std::nullopt;
    const Json presets = raw->value("presets", Json());
    const Json tcScale = raw->value("tcScale", Json());
    // A file without one is on today's ABS scale: it came after it
    const Json absScale = raw->contains("absScale") && !(*raw)["absScale"].is_null() ? (*raw)["absScale"] : Json(kSetupScale);
    SavedAids out;
    for (const std::string_view preset : kAssistPresets) {
        if (!presets.is_object())
            break;
        const auto found = presets.find(std::string(preset));
        if (found == presets.end() || !found->is_object())
            continue;
        GarageTuner levels{};
        bool any = false;
        for (const TunerDial dial : kAidDials) {
            const auto at = found->find(std::string(kTunerDialNames[static_cast<std::size_t>(dial)]));
            if (at == found->end())
                continue;
            std::optional<double> level = dialLevel(dial, *at);
            if (!level)
                continue;
            if (dial == TunerDial::TractionLevel)
                level = onScale(*level, tcScale, garage.oldTractionLevels);
            else if (dial == TunerDial::AbsLevel)
                level = onScale(*level, absScale, garage.oldAbsLevels);
            levels[static_cast<std::size_t>(dial)] = level;
            any = true;
        }
        if (any)
            out.presets.emplace_back(preset, aidsOnPreset(levels, garage, preset));
    }
    return out;
}

std::string savedAidsText(const SavedAids& aids) {
    nlohmann::ordered_json presets = nlohmann::ordered_json::object();
    for (const auto& [preset, levels] : aids.presets) {
        nlohmann::ordered_json one = nlohmann::ordered_json::object();
        for (const TunerDial dial : kAidDials)
            if (const std::optional<double>& level = levels[static_cast<std::size_t>(dial)])
                one[std::string(kTunerDialNames[static_cast<std::size_t>(dial)])] = static_cast<std::int64_t>(*level);
        presets[preset] = one;
    }
    nlohmann::ordered_json out = nlohmann::ordered_json::object();
    // Whole numbers, as JSON.stringify writes them
    out["tcScale"] = static_cast<std::int64_t>(kSetupScale);
    out["absScale"] = static_cast<std::int64_t>(kSetupScale);
    out["presets"] = presets;
    return out.dump();
}

GarageTuner aidLevelsOf(const SavedAids& aids, std::string_view preset) {
    for (const auto& [name, levels] : aids.presets)
        if (name == preset)
            return levels;
    return {};
}

SavedAids withAidLevels(SavedAids aids, std::string_view preset, const GarageTuner& levels,
                        const GarageData& garage) {
    GarageTuner next = aidLevelsOf(aids, preset);
    for (const TunerDial dial : kAidDials) {
        const auto i = static_cast<std::size_t>(dial);
        if (const std::optional<double> level = dialLevel(dial, levels[i]))
            next[i] = level;
    }
    next = aidsOnPreset(next, garage, preset);
    for (auto& [name, kept] : aids.presets)
        if (name == preset) {
            kept = next;
            return aids;
        }
    aids.presets.emplace_back(preset, next);
    return aids;
}

SavedAids withoutAidLevels(SavedAids aids, std::string_view preset) {
    std::erase_if(aids.presets, [preset](const auto& one) { return one.first == preset; });
    return aids;
}

std::string GarageFile::aidsKey(std::string_view model) {
    return "lc.garage.aids." + std::string(model);
}

GarageTuner GarageFile::aidLevels(std::string_view model, std::string_view preset, const GarageData& garage) const {
    const std::optional<std::string> text = entry(aidsKey(model));
    const std::optional<SavedAids> saved = text ? readSavedAids(*text, garage) : std::nullopt;
    return saved ? aidLevelsOf(*saved, preset) : GarageTuner{};
}

void GarageFile::keepAidLevels(std::string_view model, std::string_view preset, const GarageTuner& levels,
                               const GarageData& garage) {
    const std::optional<std::string> text = entry(aidsKey(model));
    const SavedAids saved = (text ? readSavedAids(*text, garage) : std::nullopt).value_or(SavedAids{});
    keep(model, withAidLevels(saved, preset, levels, garage));
}

void GarageFile::forgetAidLevels(std::string_view model, std::string_view preset, const GarageData& garage) {
    const std::optional<std::string> text = entry(aidsKey(model));
    const std::optional<SavedAids> saved = text ? readSavedAids(*text, garage) : std::nullopt;
    if (!saved || aidLevelsOf(*saved, preset) == GarageTuner{})
        return;
    keep(model, withoutAidLevels(*saved, preset));
}

void GarageFile::keep(std::string_view model, const SavedAids& aids) {
    keep(aidsKey(model), aids.presets.empty() ? std::string() : savedAidsText(aids));
}

} // namespace lcd
