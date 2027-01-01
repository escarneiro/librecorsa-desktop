#include "audio/sound_bank.hpp"

#include "core/jsmath.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <set>
#include <stdexcept>

// Ported from the web version's src/lib/sim/lc26-audio.ts: LoopVoice, LoopGrid, lerpTable and Lc26SoundBank (its
// constructor, load and update), in the same order of operations, so that each parameter gets the same events

namespace lcd {

namespace {

using Json = nlohmann::json;

constexpr double kPi = std::numbers::pi;
/// Length of the upshift's ignition-cut envelope (s)
constexpr double kUpshiftSeconds = 0.06;

/// One-shots that may sound at once (the web version makes a new source for each: here they are made beforehand)
constexpr std::size_t kShotVoices = 24;

double clamp01(double x) { return js::min(1.0, js::max(0.0, x)); }

/// The web's `loadFilterHz`
double loadFilterHz(const SoundBankManifest::LoadFilter& spec, double load) {
    return spec.coastHz * js::pow(spec.loadHz / spec.coastHz, clamp01(load));
}

/// The spec's level where the views have crossed over to `viewMix`
double levelOfView(const std::array<double, 2>& view, double viewMix) {
    return view[kOutside] * (1 - viewMix) + view[kInside] * viewMix;
}

double sampleRange(const std::array<double, 2>& range, SoundRandom& random) {
    return range[0] + random.next() * std::max(0.0, range[1] - range[0]);
}

/// A file name the bank's folder holds: nothing that leads out of it
bool plainName(const std::string& name) {
    // With a colon it would be on another drive on Windows
    return !name.empty() && name.find_first_of("/\\:") == std::string::npos && name != "." && name != ".." &&
           name.find('\0') == std::string::npos;
}

/// Collects a manifest's problems, by where they are
class Reader {
public:
    std::vector<std::string> problems;

    void problem(const std::string& where, const std::string& what) { problems.push_back(where + ": " + what); }

    std::optional<double> number(const Json& from, const std::string& key, const std::string& where) {
        if (!from.contains(key))
            return std::nullopt;
        const Json& value = from.at(key);
        if (!value.is_number() || !std::isfinite(value.get<double>())) {
            problem(where.empty() ? key : where + "." + key, "not a number");
            return std::nullopt;
        }
        return value.get<double>();
    }

    /// @param filled an empty table is a problem: where the web version tells a table given from none
    SoundTable table(const Json& from, const std::string& key, const std::string& where, bool filled = false) {
        SoundTable out;
        if (!from.contains(key))
            return out;
        if (filled && from.at(key).is_array() && from.at(key).empty()) {
            problem(where + "." + key, "an empty table");
            return out;
        }
        const Json& value = from.at(key);
        const std::string at = where + "." + key;
        if (!value.is_array()) {
            problem(at, "not a table of [x, y] points");
            return out;
        }
        for (const Json& point : value) {
            if (!point.is_array() || point.size() != 2 || !point[0].is_number() || !point[1].is_number() ||
                !std::isfinite(point[0].get<double>()) || !std::isfinite(point[1].get<double>())) {
                problem(at, "not a table of [x, y] points");
                return {};
            }
            out.push_back({point[0].get<double>(), point[1].get<double>()});
        }
        return out;
    }

    /// A number it must have
    double needed(const Json& from, const std::string& key, const std::string& where) {
        if (!from.contains(key)) {
            problem(where + "." + key, "missing");
            return 0.0;
        }
        return number(from, key, where).value_or(0.0);
    }

    /// The name of a file in the bank's folder
    std::string file(const Json& from, const std::string& where, const std::string& key = "file") {
        if (!from.contains(key) || !from.at(key).is_string() || !plainName(from.at(key).get<std::string>())) {
            problem(where + "." + key, "not a file name in the bank's folder");
            return {};
        }
        return from.at(key).get<std::string>();
    }

    /// An object, or a problem
    bool object(const Json& from, const std::string& where) {
        if (from.is_object())
            return true;
        problem(where, "not an object");
        return false;
    }

    /// A level per view, {"ext": x, "int": y}: a view not given is `none`, as the web version reads it
    std::array<double, 2> perView(const Json& from, const std::string& where, double none = 0.0) {
        std::array<double, 2> out{};
        if (!object(from, where))
            return out;
        onlyKnown(from, {"ext", "int"}, where, "not a view");
        out[0] = number(from, "ext", where).value_or(none);
        out[1] = number(from, "int", where).value_or(none);
        return out;
    }

    /// Keys it has that aren't among `known`
    void onlyKnown(const Json& from, const std::set<std::string>& known, const std::string& where,
                   const std::string& why) {
        for (const auto& [key, value] : from.items())
            if (!known.contains(key))
                problem(where.empty() ? key : where + "." + key, why);
    }
};

} // namespace

DrivelineMix drivelineMix(const SoundBankManifest::Driveline& spec, double shaftSpeed, double shaftTorque) {
    const double torque = std::isfinite(shaftTorque) ? shaftTorque : 0.0;
    const double full =
        js::max(1.0, torque >= 0.0 ? spec.fullTorque : spec.fullCoastTorque.value_or(spec.fullTorque));
    const double floor = clamp01(spec.floor);
    return {.axisKmh = std::abs(std::isfinite(shaftSpeed) ? shaftSpeed : 0.0) * spec.kmhPerRadS,
            .onness = clamp01(0.5 + torque / (0.2 * js::max(1.0, spec.fullTorque))),
            .level = floor + (1.0 - floor) * std::sqrt(clamp01(std::abs(torque) / full))};
}

WhineMix gearWhineMix(const SoundBankManifest::GearWhine& spec, double rpm, int gear, double load,
                      double viewMix) {
    const double teeth = gear >= 1 && static_cast<std::size_t>(gear) <= spec.teeth.size()
                             ? spec.teeth[static_cast<std::size_t>(gear) - 1]
                             : 0.0;
    if (teeth == 0.0 || !std::isfinite(rpm) || rpm <= 0.0)
        return {};
    const double meshHz = (rpm / 60.0) * teeth;
    return {.rate = js::min(4.0, js::max(0.25, meshHz / js::max(1.0, spec.baseHz))),
            .gain = levelOfView(spec.view, viewMix) * clamp01(std::isfinite(load) ? load : 0.0)};
}

WhineMix motorMix(const SoundBankManifest::Motor& spec, double rpm, double power, double viewMix) {
    const double kw = std::isfinite(power) ? std::abs(power) : 0.0;
    return {
        .rate = js::min(4.0, js::max(0.25, (std::isfinite(rpm) ? rpm : 0.0) / js::max(1.0, spec.baseRpm))),
        .gain = levelOfView(spec.view, viewMix) * js::pow(clamp01(kw / js::max(1e-3, spec.fullPower)), 0.6)};
}

MeshMix gearMeshMix(const SoundBankManifest::GearMesh& spec, const std::array<double, 2>& view, double rpm,
                    int gear, double load, double onness, double viewMix, double shaftSpeed) {
    if (gear < 1 || static_cast<std::size_t>(gear) > spec.pairs.size() || !std::isfinite(rpm) || rpm <= 0.0)
        return {};
    const SoundBankManifest::GearMesh::Pair& pair = spec.pairs[static_cast<std::size_t>(gear) - 1];
    double level = levelOfView(view, viewMix) * clamp01(std::isfinite(load) ? load : 0.0);
    const double on = clamp01(std::isfinite(onness) ? onness : 0.0);
    const double recorded = js::max(1.0, pair.shaftHz);
    // The input shaft turns with the engine with the clutch home, and with the driveshafts (and 15 % for
    // other sets of gears) while it slips
    double shaftHz = rpm / 60.0;
    if (pair.ratio && *pair.ratio > 0.0 && std::isfinite(shaftSpeed))
        shaftHz = js::min(shaftHz, (std::abs(shaftSpeed) * *pair.ratio * 1.15) / (2.0 * kPi));
    if (spec.dbPerDoubling) {
        const double ref = js::max(1.0, spec.refHz.value_or(recorded));
        level *= js::min(
            1.0, js::pow(js::max(1e-6, shaftHz) / ref, *spec.dbPerDoubling / (20.0 * js::log10(2.0))));
    }
    return {.pair = gear - 1,
            .rate = js::min(4.0, js::max(0.25, shaftHz / recorded)),
            .drive = level * js::sin(on * kPi * 0.5),
            .coast = level * js::cos(on * kPi * 0.5)};
}

double lerpTable(const SoundTable& table, double x) {
    if (table.empty())
        return x;
    if (x <= table[0][0])
        return table[0][1];
    for (std::size_t i = 1; i < table.size(); i++) {
        if (x <= table[i][0]) {
            const auto [x0, y0] = table[i - 1];
            const auto [x1, y1] = table[i];
            return y0 + ((y1 - y0) * (x - x0)) / js::max(1e-6, x1 - x0);
        }
    }
    return table.back()[1];
}

double shiftBlipLevel(const std::optional<SoundBankManifest::Blip>& blip, double t) {
    if (!blip || t < 0.0 || t >= blip->end)
        return 0.0;
    if (t < blip->rise)
        return (blip->level * t) / js::max(1e-6, blip->rise);
    if (t < blip->hold)
        return blip->level;
    return blip->level * (1.0 - (t - blip->hold) / js::max(1e-6, blip->end - blip->hold));
}

SoundBankManifest readBankManifest(std::string_view text) {
    const Json json = Json::parse(text, nullptr, false);
    if (json.is_discarded() || !json.is_object())
        throw std::runtime_error("Sound bank: manifest.json is not a JSON object");
    Reader read;
    SoundBankManifest out;
    // Some of it the web version doesn't read for the player's car either (see sound_bank.hpp)
    read.onlyKnown(json, {"source",       "normalisation",
                          "sampleRate",   "loopSeconds",
                          "engine",       "granular",
                          "turbo",        "turboMix",
                          "transmission", "transmissionMix",
                          "oneshots",     "backfire",
                          "silentEvents", "rpmShots",
                          "engineFront",  "throttleGainFront",
                          "cone",         "throttleCurve",
                          "throttleGain", "flatEngine",
                          "rpmFloor",     "limiterParamEffect",
                          "lift",         "popTuning",
                          "skid",         "tractionControl",
                          "wind",         "tyreRolling",
                          "bodywork",     "limiterRetriggerS",
                          "shift",        "driveline",
                          "mgu",          "gearWhine",
                          "gearMesh",     "gearMeshInt",
                          "loadFilter",   "viewTone"},
                   "", "not a part of a sound bank");
    if (const auto rate = read.number(json, "sampleRate", ""))
        out.sampleRate = *rate;
    if (json.contains("granular") && read.object(json.at("granular"), "granular")) {
        const Json& from = json.at("granular");
        read.onlyKnown(from, {"tracks", "mix", "trigger", "window", "lockstep"}, "granular", "not a part of it");
        SoundBankManifest::Granular granular;
        granular.options.trigger = read.number(from, "trigger", "granular").value_or(granular.options.trigger);
        granular.options.window = read.number(from, "window", "granular").value_or(granular.options.window);
        const Json lockstep = from.value("lockstep", Json(false));
        if (!lockstep.is_boolean())
            read.problem("granular.lockstep", "neither true nor false");
        granular.options.lockstep = lockstep == true;
        // A microphone without a level isn't heard
        const auto level = [&](const char* view, const std::string& microphone) {
            const Json mix = from.value("mix", Json::object());
            const Json levels = mix.is_object() ? mix.value(view, Json::object()) : Json();
            if (!levels.is_object() || !levels.value(microphone, Json(0.0)).is_number()) {
                read.problem(std::string("granular.mix.") + view, "not a level for each microphone");
                return 0.0;
            }
            return levels.value(microphone, 0.0);
        };
        const Json tracks = from.value("tracks", Json());
        if (!tracks.is_array())
            read.problem("granular.tracks", "not a list");
        for (std::size_t i = 0; tracks.is_array() && i < tracks.size(); i++) {
            const Json& entry = tracks[i];
            const std::string at = "granular.tracks[" + std::to_string(i) + "]";
            if (!read.object(entry, at))
                continue;
            read.onlyKnown(entry, {"file", "layer", "source", "samples", "grains", "channels", "rms", "seconds"}, at,
                           "not a part of a sweep");
            SoundBankManifest::Granular::Track track;
            track.file = read.file(entry, at);
            const Json layer = entry.value("layer", Json());
            if (layer != "on" && layer != "off")
                read.problem(at + ".layer", "neither \"on\" nor \"off\"");
            track.on = layer == "on";
            const Json source = entry.value("source", Json());
            if (!source.is_string())
                read.problem(at + ".source", "missing");
            else
                track.levels = {level("ext", source.get<std::string>()), level("int", source.get<std::string>())};
            track.samples = read.needed(entry, "samples", at);
            const Json grains = entry.value("grains", Json());
            if (!grains.is_array() || grains.size() < 2 ||
                !std::ranges::all_of(grains, [](const Json& n) { return n.is_number() && std::isfinite(n.get<double>()); }))
                read.problem(at + ".grains", "not two places in it at least");
            else
                track.grains = grains.get<std::vector<double>>();
            granular.tracks.push_back(std::move(track));
        }
        // Without any, its loops play
        if (!granular.tracks.empty())
            out.granular = std::move(granular);
    }

    const std::array<const char*, 2> views{"ext", "int"};
    // A loop of a grid. `axis` is its key's name; `own`, the tables it may have of its own
    const auto loopOf = [&](const Json& entry, const std::string& at, const char* axis,
                            const std::set<std::string>& own) -> std::optional<SoundBankManifest::Loop> {
        if (!read.object(entry, at))
            return std::nullopt;
        std::set<std::string> known{"file", "fsbName", "layer", "channels", "rms", axis};
        known.insert(own.begin(), own.end());
        read.onlyKnown(entry, known, at, "not a part of a loop");
        SoundBankManifest::Loop loop;
        loop.file = read.file(entry, at);
        const Json layer = entry.value("layer", Json());
        if (layer != "on" && layer != "off")
            read.problem(at + ".layer", "neither \"on\" nor \"off\"");
        loop.on = layer == "on";
        loop.key = read.needed(entry, axis, at);
        // (A table it can't have was refused above)
        loop.gain = read.table(entry, "gain", at, true);
        loop.throttle = read.table(entry, "throttle", at);
        loop.rate = read.table(entry, "rate", at);
        if (own.contains("rpm"))
            loop.byRpm = read.table(entry, "rpm", at);
        if (entry.contains("eq")) {
            const Json& stages = entry.at("eq");
            if (!stages.is_array()) {
                read.problem(at + ".eq", "not a list of EQ stages");
            } else {
                for (std::size_t i = 0; i < stages.size(); i++) {
                    const Json& stage = stages[i];
                    const std::string where = at + ".eq[" + std::to_string(i) + "]";
                    if (!read.object(stage, where))
                        continue;
                    read.onlyKnown(stage, {"db", "hz", "slope"}, where, "not a part of an EQ stage");
                    Eq3Stage eq;
                    const auto numbers = [&](const char* key, auto& into) {
                        const Json value = stage.value(key, Json());
                        if (!value.is_array() || value.size() != into.size()) {
                            read.problem(where + "." + key, "not " + std::to_string(into.size()) + " numbers");
                            return;
                        }
                        for (std::size_t k = 0; k < into.size(); k++) {
                            if (!value[k].is_number() || !std::isfinite(value[k].get<double>())) {
                                read.problem(where + "." + key, "not numbers");
                                return;
                            }
                            into[k] = value[k].get<double>();
                        }
                    };
                    numbers("db", eq.db);
                    numbers("hz", eq.hz);
                    if (!(eq.hz[0] > 0.0 && eq.hz[1] > 0.0))
                        read.problem(where + ".hz", "not above 0");
                    eq.slope = read.needed(stage, "slope", where);
                    loop.eq.push_back(eq);
                }
            }
        }
        return loop;
    };
    const auto loops = [&](const char* key, const char* axis, const std::set<std::string>& own) {
        std::vector<SoundBankManifest::Loop> list;
        if (!json.contains(key))
            return list;
        const Json& entries = json.at(key);
        if (!entries.is_array()) {
            read.problem(key, "not a list of loops");
            return list;
        }
        for (std::size_t i = 0; i < entries.size(); i++)
            if (auto loop = loopOf(entries[i], std::string(key) + "[" + std::to_string(i) + "]", axis, own))
                list.push_back(std::move(*loop));
        return list;
    };

    if (!json.contains("engine") || !json.at("engine").is_object()) {
        read.problem("engine", "missing");
    } else {
        const Json& engine = json.at("engine");
        read.onlyKnown(engine, {"ext", "int"}, "engine", "not a view");
        for (std::size_t v = 0; v < 2; v++) {
            const std::string where = std::string("engine.") + views[v];
            if (!engine.contains(views[v]) || !engine.at(views[v]).is_array() || engine.at(views[v]).empty()) {
                read.problem(where, "no loops");
                continue;
            }
            const Json& entries = engine.at(views[v]);
            for (std::size_t i = 0; i < entries.size(); i++) {
                auto loop = loopOf(entries[i], where + "[" + std::to_string(i) + "]", "rpm", {"gain", "throttle", "rate"});
                if (!loop)
                    continue;
                // (0 is a loop that doesn't follow the revs: a table of its own tells its speed)
                if (entries[i].contains("rpm") && !(loop->key > 0.0 || (loop->key == 0.0 && !loop->rate.empty())))
                    read.problem(where + "[" + std::to_string(i) + "].rpm", "not above 0");
                out.engine[v].push_back(std::move(*loop));
            }
        }
    }
    out.turbo = loops("turbo", "boost", {"gain", "throttle", "rate"});
    if (json.contains("turboMix")) {
        const Json& mix = json.at("turboMix");
        if (read.object(mix, "turboMix")) {
            read.onlyKnown(mix, {"view", "maxBoost", "bovBelow", "bovThrottle"}, "turboMix",
                           "not a part of it");
            SoundBankManifest::TurboMix m;
            if (!mix.contains("view"))
                read.problem("turboMix.view", "missing");
            else
                m.view = read.perView(mix.at("view"), "turboMix.view");
            m.maxBoost = read.needed(mix, "maxBoost", "turboMix");
            m.blowOffBelow = read.number(mix, "bovBelow", "turboMix");
            m.blowOffThrottle = read.table(mix, "bovThrottle", "turboMix", true);
            out.turboMix = std::move(m);
        }
    }
    out.transmission = loops("transmission", "drivetrainSpeed", {"gain", "throttle", "rate", "rpm", "eq"});
    if (json.contains("transmissionMix")) {
        const Json& mix = json.at("transmissionMix");
        if (read.object(mix, "transmissionMix")) {
            read.onlyKnown(mix, {"throttleGain", "view", "maxSpeed"}, "transmissionMix", "not a part of it");
            SoundBankManifest::TransmissionMix m;
            m.throttleGain = read.table(mix, "throttleGain", "transmissionMix");
            if (!mix.contains("view"))
                read.problem("transmissionMix.view", "missing");
            else
                m.view = read.perView(mix.at("view"), "transmissionMix.view");
            m.maxSpeed = read.number(mix, "maxSpeed", "transmissionMix");
            out.transmissionMix = std::move(m);
        }
    }
    if (json.contains("driveline")) {
        const Json& from = json.at("driveline");
        if (read.object(from, "driveline")) {
            read.onlyKnown(from, {"kmhPerRadS", "torqueRefNm", "coastTorqueRefNm", "floor", "gain"},
                           "driveline", "not a part of it");
            SoundBankManifest::Driveline d;
            d.kmhPerRadS = read.needed(from, "kmhPerRadS", "driveline");
            d.fullTorque = read.needed(from, "torqueRefNm", "driveline");
            d.fullCoastTorque = read.number(from, "coastTorqueRefNm", "driveline");
            d.floor = read.number(from, "floor", "driveline").value_or(d.floor);
            if (from.contains("gain"))
                d.view = read.perView(from.at("gain"), "driveline.gain", 1.0);
            out.driveline = d;
        }
    }
    if (json.contains("mgu")) {
        const Json& from = json.at("mgu");
        if (read.object(from, "mgu")) {
            read.onlyKnown(from, {"file", "channels", "rms", "baseRpm", "fullKw", "gain"}, "mgu",
                           "not a part of it");
            SoundBankManifest::Motor m;
            m.file = read.file(from, "mgu");
            m.baseRpm = read.needed(from, "baseRpm", "mgu");
            m.fullPower = read.needed(from, "fullKw", "mgu");
            if (!(m.baseRpm > 0.0 && m.fullPower > 0.0))
                read.problem("mgu", "baseRpm and fullKw have to be above 0");
            if (from.contains("gain"))
                m.view = read.perView(from.at("gain"), "mgu.gain", 1.0);
            out.motor = std::move(m);
        }
    }
    if (json.contains("gearWhine")) {
        const Json& from = json.at("gearWhine");
        if (read.object(from, "gearWhine")) {
            read.onlyKnown(from, {"file", "channels", "rms", "baseHz", "teeth", "floor", "gain"}, "gearWhine",
                           "not a part of it");
            SoundBankManifest::GearWhine w;
            w.file = read.file(from, "gearWhine");
            w.baseHz = read.needed(from, "baseHz", "gearWhine");
            if (!(w.baseHz > 0.0))
                read.problem("gearWhine.baseHz", "not above 0");
            const Json teeth = from.value("teeth", Json());
            if (!teeth.is_array() || teeth.empty() ||
                !std::all_of(teeth.begin(), teeth.end(), [](const Json& n) { return n.is_number(); }))
                read.problem("gearWhine.teeth", "not a list of numbers");
            else
                w.teeth = teeth.get<std::vector<double>>();
            w.floor = read.number(from, "floor", "gearWhine").value_or(w.floor);
            if (from.contains("gain"))
                w.view = read.perView(from.at("gain"), "gearWhine.gain", 1.0);
            out.gearWhine = std::move(w);
        }
    }
    for (const auto& [key, into] :
         {std::pair{"gearMesh", &out.gearMesh}, std::pair{"gearMeshInt", &out.gearMeshInside}}) {
        if (!json.contains(key) || !read.object(json.at(key), key))
            continue;
        const Json& from = json.at(key);
        const std::string at = key;
        read.onlyKnown(from, {"gears", "speedLevel", "floor", "gain", "resonances", "lowpassHz"}, at,
                       "not a part of it");
        SoundBankManifest::GearMesh mesh;
        const Json gears = from.value("gears", Json());
        if (!gears.is_array() || gears.empty()) {
            read.problem(at + ".gears", "no gears");
        } else {
            for (std::size_t i = 0; i < gears.size(); i++) {
                const std::string where = at + ".gears[" + std::to_string(i) + "]";
                if (!read.object(gears[i], where))
                    continue;
                read.onlyKnown(gears[i], {"drive", "coast", "shaftHz", "ratio"}, where,
                               "not a part of a pair of gears");
                mesh.pairs.push_back(
                    {read.file(gears[i], where, "drive"), read.file(gears[i], where, "coast"),
                     read.needed(gears[i], "shaftHz", where), read.number(gears[i], "ratio", where)});
            }
        }
        if (from.contains("speedLevel") && read.object(from.at("speedLevel"), at + ".speedLevel")) {
            const Json& speed = from.at("speedLevel");
            read.onlyKnown(speed, {"dbPerDoubling", "refHz"}, at + ".speedLevel", "not a part of it");
            mesh.dbPerDoubling = read.needed(speed, "dbPerDoubling", at + ".speedLevel");
            mesh.refHz = read.number(speed, "refHz", at + ".speedLevel");
        }
        mesh.floor = read.number(from, "floor", at).value_or(mesh.floor);
        if (from.contains("gain"))
            mesh.view = read.perView(from.at("gain"), at + ".gain", 1.0);
        if (from.contains("resonances")) {
            const Json& list = from.at("resonances");
            if (!list.is_array())
                read.problem(at + ".resonances", "not a list");
            for (std::size_t i = 0; list.is_array() && i < list.size(); i++) {
                const std::string where = at + ".resonances[" + std::to_string(i) + "]";
                if (!read.object(list[i], where))
                    continue;
                read.onlyKnown(list[i], {"hz", "db", "q"}, where, "not a part of a resonance");
                mesh.resonances.push_back({read.needed(list[i], "hz", where),
                                           read.needed(list[i], "db", where),
                                           read.number(list[i], "q", where).value_or(1.0)});
            }
        }
        mesh.lowpassHz = read.number(from, "lowpassHz", at);
        *into = std::move(mesh);
    }
    if (json.contains("silentEvents")) {
        const Json& events = json.at("silentEvents");
        if (!events.is_array())
            read.problem("silentEvents", "not a list");
        else
            out.noWind = std::find(events.begin(), events.end(), Json("wind")) != events.end();
    }

    if (json.contains("oneshots")) {
        const Json& shots = json.at("oneshots");
        if (!shots.is_array()) {
            read.problem("oneshots", "not a list");
        } else {
            for (std::size_t i = 0; i < shots.size(); i++) {
                const std::string at = "oneshots[" + std::to_string(i) + "]";
                const Json& entry = shots[i];
                if (!read.object(entry, at))
                    continue;
                read.onlyKnown(entry, {"file", "fsbName", "role", "channels", "seconds", "peak", "gain", "rate"}, at,
                               "not a part of a one-shot");
                SoundBankManifest::Oneshot shot;
                shot.file = read.file(entry, at);
                if (!entry.contains("role") || !entry.at("role").is_string())
                    read.problem(at + ".role", "missing");
                else
                    shot.role = entry.at("role").get<std::string>();
                shot.gain = read.number(entry, "gain", at);
                shot.rate = read.number(entry, "rate", at);
                out.oneshots.push_back(std::move(shot));
            }
        }
    }
    if (json.contains("backfire")) {
        const Json& bf = json.at("backfire");
        if (read.object(bf, "backfire")) {
            read.onlyKnown(bf, {"triggerGas", "maxGas", "minRpm", "maxRpm", "throttleGain", "chance", "pitchJitterSt"},
                           "backfire", "not a part of it");
            SoundBankManifest::Backfire b;
            b.triggerGas = read.needed(bf, "triggerGas", "backfire");
            b.maxGas = read.needed(bf, "maxGas", "backfire");
            b.minRpm = read.needed(bf, "minRpm", "backfire");
            b.maxRpm = read.needed(bf, "maxRpm", "backfire");
            const Json gains = bf.value("throttleGain", Json());
            if (!gains.is_object() || !gains.contains("ext") || !gains.contains("int")) {
                read.problem("backfire.throttleGain", "wants an \"ext\" and an \"int\" table");
            } else {
                read.onlyKnown(gains, {"ext", "int"}, "backfire.throttleGain", "not a view");
                for (std::size_t v = 0; v < 2; v++)
                    b.throttleGain[v] = read.table(gains, views[v], "backfire.throttleGain");
            }
            for (const auto& [key, into] : {std::pair{"chance", &b.chance}, std::pair{"pitchJitterSt", &b.pitchJitter}}) {
                if (!bf.contains(key))
                    continue;
                const std::string where = std::string("backfire.") + key;
                if (!read.object(bf.at(key), where))
                    continue;
                read.onlyKnown(bf.at(key), {"ext", "int"}, where, "not a view");
                for (std::size_t v = 0; v < 2; v++)
                    (*into)[v] = read.number(bf.at(key), views[v], where);
            }
            out.backfire = std::move(b);
        }
    }
    if (json.contains("rpmShots")) {
        const Json& shots = json.at("rpmShots");
        if (read.object(shots, "rpmShots")) {
            read.onlyKnown(shots, {"ext", "int"}, "rpmShots", "not a view");
            for (std::size_t v = 0; v < 2; v++) {
                if (!shots.contains(views[v]))
                    continue;
                const std::string where = std::string("rpmShots.") + views[v];
                const Json& list = shots.at(views[v]);
                if (!list.is_array()) {
                    read.problem(where, "not a list");
                    continue;
                }
                for (std::size_t i = 0; i < list.size(); i++) {
                    const std::string at = where + "[" + std::to_string(i) + "]";
                    const Json& entry = list[i];
                    if (!read.object(entry, at))
                        continue;
                    read.onlyKnown(entry, {"file", "fsbName", "channels", "seconds", "rpm", "range", "gain", "throttle",
                                           "delayS"},
                                   at, "not a part of an rpm one-shot");
                    SoundBankManifest::RpmShot shot;
                    shot.file = read.file(entry, at);
                    shot.rpm = read.needed(entry, "rpm", at);
                    const Json range = entry.value("range", Json());
                    if (!range.is_array() || range.size() != 2 || !range[0].is_number() ||
                        !(range[1].is_number() || range[1].is_null())) {
                        read.problem(at + ".range", "not [low, high or null]");
                    } else {
                        shot.low = range[0].get<double>();
                        if (range[1].is_number())
                            shot.high = range[1].get<double>();
                    }
                    shot.gain = read.table(entry, "gain", at);
                    shot.throttle = read.table(entry, "throttle", at);
                    shot.delay = read.number(entry, "delayS", at).value_or(0.0);
                    out.rpmShots[v].push_back(std::move(shot));
                }
            }
        }
    }
    if (json.contains("skid")) {
        const Json& skid = json.at("skid");
        if (read.object(skid, "skid")) {
            read.onlyKnown(skid, {"ext", "int"}, "skid", "not a view");
            for (std::size_t v = 0; v < 2; v++) {
                if (!skid.contains(views[v]))
                    continue;
                const std::string at = std::string("skid.") + views[v];
                const Json& entry = skid.at(views[v]);
                if (!read.object(entry, at))
                    continue;
                read.onlyKnown(entry, {"file", "channels", "seconds", "rms", "gain", "rate"}, at,
                               "not a part of a skid loop");
                out.skid[v] = SoundBankManifest::Skid{read.file(entry, at), read.number(entry, "gain", at),
                                                     read.number(entry, "rate", at)};
            }
        }
    }
    if (json.contains("tractionControl")) {
        const Json& tc = json.at("tractionControl");
        if (read.object(tc, "tractionControl")) {
            read.onlyKnown(tc, {"file", "channels", "seconds", "rms", "gain", "rate", "release", "views"},
                           "tractionControl", "not a part of it");
            SoundBankManifest::Traction t;
            t.file = read.file(tc, "tractionControl");
            if (tc.contains("gain"))
                t.gain = read.perView(tc.at("gain"), "tractionControl.gain");
            if (tc.contains("rate"))
                t.rate = read.perView(tc.at("rate"), "tractionControl.rate");
            t.release = read.table(tc, "release", "tractionControl", true);
            if (tc.contains("views") && read.object(tc.at("views"), "tractionControl.views")) {
                const Json& own = tc.at("views");
                read.onlyKnown(own, {"ext", "int"}, "tractionControl.views", "not a view");
                std::array<std::string, 2> files;
                for (std::size_t v = 0; v < 2; v++) {
                    const std::string at = std::string("tractionControl.views.") + views[v];
                    if (!own.contains(views[v]) || !read.object(own.at(views[v]), at))
                        continue;
                    read.onlyKnown(own.at(views[v]), {"file", "channels", "rms"}, at, "not a part of a loop");
                    files[v] = read.file(own.at(views[v]), at);
                }
                // (One alone is not played, in the web version neither)
                if (!files[0].empty() && !files[1].empty()) {
                    t.viewFiles = files;
                    // (Its own pitch where a view gives none, which one loop for both hears as 0)
                    if (tc.contains("rate") && tc.at("rate").is_object())
                        t.rate = read.perView(tc.at("rate"), "tractionControl.rate", 1.0);
                }
            }
            out.tractionControl = std::move(t);
        }
    }
    for (const auto& [key, into] : {std::pair{"wind", &out.wind}, std::pair{"tyreRolling", &out.tyreRolling},
                                    std::pair{"bodywork", &out.bodywork}}) {
        if (!json.contains(key))
            continue;
        const Json& entry = json.at(key);
        if (!read.object(entry, key))
            continue;
        read.onlyKnown(entry, {"file", "channels", "rms", "param", "gain", "rate", "view"}, key,
                       "not a part of an ambient loop");
        SoundBankManifest::Ambient a;
        a.file = read.file(entry, key);
        const Json param = entry.value("param", Json("speedKmh"));
        if (param != "speedKmh" && param != "bodywork")
            read.problem(std::string(key) + ".param", "neither \"speedKmh\" nor \"bodywork\"");
        a.byBodywork = param == "bodywork";
        a.gain = read.table(entry, "gain", key, true);
        a.rate = read.table(entry, "rate", key, true);
        if (entry.contains("view"))
            a.view = read.perView(entry.at("view"), std::string(key) + ".view");
        *into = std::move(a);
    }

    if (json.contains("throttleCurve")) {
        const Json& curve = json.at("throttleCurve");
        if (!curve.is_object()) {
            read.problem("throttleCurve", "not an object");
        } else {
            read.onlyKnown(curve, {"ext", "int"}, "throttleCurve", "not a view");
            for (std::size_t v = 0; v < 2; v++)
                out.throttleCurve[v] = read.table(curve, views[v], "throttleCurve");
        }
    }
    if (json.contains("throttleGain")) {
        const Json& gains = json.at("throttleGain");
        if (!gains.is_object()) {
            read.problem("throttleGain", "not an object");
        } else {
            read.onlyKnown(gains, {"ext", "int"}, "throttleGain", "not a view");
            for (std::size_t v = 0; v < 2; v++) {
                if (!gains.contains(views[v]))
                    continue;
                const Json& layers = gains.at(views[v]);
                const std::string where = std::string("throttleGain.") + views[v];
                if (!layers.is_object() || !layers.contains("on") || !layers.contains("off")) {
                    read.problem(where, "wants an \"on\" and an \"off\" table");
                    continue;
                }
                read.onlyKnown(layers, {"on", "off"}, where, "not a layer");
                out.throttleGain[v] = {read.table(layers, "on", where), read.table(layers, "off", where)};
            }
        }
    }
    // Only with all of its parts, as in the web version
    if (std::vector<SoundBankManifest::Loop> ahead =
            loops("engineFront", "rpm", {"gain", "throttle", "rate"});
        !ahead.empty() && json.contains("cone") && json.contains("throttleGainFront")) {
        SoundBankManifest::Front front;
        front.engine = std::move(ahead);
        // (The web version plays them without their own)
        for (SoundBankManifest::Loop& loop : front.engine) {
            loop.throttle.clear();
            loop.rate.clear();
        }
        if (const Json& gains = json.at("throttleGainFront"); read.object(gains, "throttleGainFront")) {
            read.onlyKnown(gains, {"on", "off"}, "throttleGainFront", "not a layer");
            front.throttle = {read.table(gains, "on", "throttleGainFront"),
                              read.table(gains, "off", "throttleGainFront")};
        }
        if (const Json& cone = json.at("cone"); read.object(cone, "cone")) {
            read.onlyKnown(cone, {"rear", "front", "lowpassHz"}, "cone", "not a part of it");
            front.rearGain = read.table(cone, "rear", "cone");
            front.frontGain = read.table(cone, "front", "cone");
            front.lowpass = read.table(cone, "lowpassHz", "cone");
        }
        out.front = std::move(front);
    }
    if (json.contains("flatEngine")) {
        if (!json.at("flatEngine").is_boolean())
            read.problem("flatEngine", "not true or false");
        else
            out.flatEngine = json.at("flatEngine").get<bool>();
    }
    out.rpmFloor = read.number(json, "rpmFloor", "");
    out.limiterRetrigger = read.number(json, "limiterRetriggerS", "");
    if (json.contains("shift")) {
        const Json& shift = json.at("shift");
        if (read.object(shift, "shift")) {
            read.onlyKnown(shift, {"style", "clutchS", "cutS", "throttleCut", "blip"}, "shift", "not a part of it");
            const Json style = shift.value("style", Json("sequential"));
            if (style != "sequential" && style != "manual")
                read.problem("shift.style", "neither \"sequential\" nor \"manual\"");
            out.manualShift = style == "manual";
            out.clutchSeconds = read.number(shift, "clutchS", "shift");
            out.cutSeconds = read.number(shift, "cutS", "shift");
            if (shift.contains("throttleCut")) {
                if (!shift.at("throttleCut").is_boolean())
                    read.problem("shift.throttleCut", "not true or false");
                else
                    out.throttleCut = shift.at("throttleCut").get<bool>();
            }
            if (shift.contains("blip") && read.object(shift.at("blip"), "shift.blip")) {
                const Json& blip = shift.at("blip");
                read.onlyKnown(blip, {"level", "riseS", "holdS", "endS"}, "shift.blip", "not a part of it");
                out.blip = SoundBankManifest::Blip{read.needed(blip, "level", "shift.blip"),
                                                   read.needed(blip, "riseS", "shift.blip"),
                                                   read.needed(blip, "holdS", "shift.blip"),
                                                   read.needed(blip, "endS", "shift.blip")};
            }
        }
    }
    if (json.contains("loadFilter")) {
        const Json& lf = json.at("loadFilter");
        if (read.object(lf, "loadFilter")) {
            read.onlyKnown(lf, {"coastHz", "loadHz", "tauS"}, "loadFilter", "not a part of it");
            SoundBankManifest::LoadFilter f{read.needed(lf, "coastHz", "loadFilter"),
                                            read.needed(lf, "loadHz", "loadFilter"),
                                            read.number(lf, "tauS", "loadFilter")};
            if (!(f.coastHz > 0.0 && f.loadHz > 0.0))
                read.problem("loadFilter", "its frequencies aren't above 0");
            out.loadFilter = f;
        }
    }
    if (json.contains("viewTone")) {
        const Json& tone = json.at("viewTone");
        if (read.object(tone, "viewTone")) {
            read.onlyKnown(tone, {"ext", "int"}, "viewTone", "not a view");
            for (std::size_t v = 0; v < 2; v++) {
                if (!tone.contains(views[v]))
                    continue;
                const std::string at = std::string("viewTone.") + views[v];
                const Json& t = tone.at(views[v]);
                if (!read.object(t, at))
                    continue;
                read.onlyKnown(t, {"peakHz", "peakDb", "peakQ", "shelfHz", "shelfDb"}, at, "not a part of it");
                out.viewTone[v] = SoundBankManifest::ViewTone{read.needed(t, "peakHz", at), read.needed(t, "peakDb", at),
                                                              read.number(t, "peakQ", at), read.needed(t, "shelfHz", at),
                                                              read.needed(t, "shelfDb", at)};
            }
        }
    }
    if (json.contains("lift")) {
        const Json& lift = json.at("lift");
        if (read.object(lift, "lift")) {
            read.onlyKnown(lift, {"popMinRpm", "crackleMinRpm", "downshiftPopChance"}, "lift", "not a part of it");
            out.popMinRpm = read.number(lift, "popMinRpm", "lift");
            out.crackleMinRpm = read.number(lift, "crackleMinRpm", "lift");
            out.downshiftPopChance = read.number(lift, "downshiftPopChance", "lift");
        }
    }
    if (json.contains("popTuning") && read.object(json.at("popTuning"), "popTuning")) {
        const Json& pops = json.at("popTuning");
        const auto one = [&](const char* key, double& value) {
            if (const auto found = read.number(pops, key, "popTuning"))
                value = *found;
        };
        const auto two = [&](const char* key, std::array<double, 2>& range) {
            const auto found = pops.find(key);
            if (found == pops.end())
                return;
            if (found->is_array() && found->size() == 2 && (*found)[0].is_number() && (*found)[1].is_number())
                range = {(*found)[0].get<double>(), (*found)[1].get<double>()};
            else
                read.problem("popTuning." + std::string(key), "not two numbers");
        };
        read.onlyKnown(pops,
                       {"downshiftGain", "liftGain", "crackleGain", "gainJitter", "pitchRange",
                        "downshiftChance", "downshiftDelayRangeS", "cooldownRangeS", "liftCooldownS",
                        "maxLiftBurstCount", "liftBurstGapRangeS", "crackleRatePerS",
                        "liftTimerOnDownshiftS"},
                       "popTuning", "not a part of it");
        one("downshiftGain", out.pops.downshiftGain);
        one("liftGain", out.pops.liftGain);
        one("crackleGain", out.pops.crackleGain);
        two("gainJitter", out.pops.gainJitter);
        two("pitchRange", out.pops.pitchRange);
        out.pops.downshiftChance = read.number(pops, "downshiftChance", "popTuning");
        two("downshiftDelayRangeS", out.pops.downshiftDelay);
        two("cooldownRangeS", out.pops.cooldown);
        one("liftCooldownS", out.pops.liftCooldown);
        one("maxLiftBurstCount", out.pops.maxLiftBurst);
        two("liftBurstGapRangeS", out.pops.liftBurstGap);
        one("crackleRatePerS", out.pops.cracklePerSecond);
        one("liftTimerOnDownshiftS", out.pops.liftTimerOnDownshift);
    }
    if (!read.problems.empty()) {
        std::string message = "Sound bank: manifest.json can't be played:";
        for (const std::string& problem : read.problems)
            message += "\n  " + problem;
        throw std::runtime_error(message);
    }
    return out;
}

std::vector<std::string> SoundBankManifest::engineFiles() const {
    std::vector<std::string> out;
    for (const auto& view : engine)
        for (const auto& loop : view)
            out.push_back(loop.file);
    return out;
}

bool SoundBankManifest::sweepsIn(const std::map<std::string, std::shared_ptr<const SoundBuffer>>& files) const {
    return granular && std::ranges::all_of(granular->tracks, [&](const Granular::Track& track) {
               const auto file = files.find(track.file);
               return file != files.end() && file->second && file->second->frames() > 0;
           });
}

std::vector<std::string> SoundBankManifest::files() const {
    std::vector<std::string> out = engineFiles();
    if (granular)
        for (const auto& track : granular->tracks)
            out.push_back(track.file);
    for (const auto* list : {&turbo, &transmission})
        for (const auto& loop : *list)
            out.push_back(loop.file);
    if (front)
        for (const auto& loop : front->engine)
            out.push_back(loop.file);
    for (const auto& shot : oneshots)
        out.push_back(shot.file);
    for (const auto& view : rpmShots)
        for (const auto& shot : view)
            out.push_back(shot.file);
    for (const auto& s : skid)
        if (s)
            out.push_back(s->file);
    if (tractionControl && tractionControl->viewFiles[0].empty())
        out.push_back(tractionControl->file);
    else if (tractionControl)
        out.insert(out.end(), tractionControl->viewFiles.begin(), tractionControl->viewFiles.end());
    if (gearWhine)
        out.push_back(gearWhine->file);
    if (motor)
        out.push_back(motor->file);
    for (const auto* mesh : {&gearMesh, &gearMeshInside})
        if (*mesh)
            for (const auto& pair : (*mesh)->pairs) {
                out.push_back(pair.drive);
                out.push_back(pair.coast);
            }
    for (const auto* a : {&wind, &tyreRolling, &bodywork})
        if (*a)
            out.push_back((*a)->file);
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

LoopVoice::LoopVoice(SoundGraph& graph, SoundNode& destination, double keyIn, SoundRandom& random)
    : key(keyIn),
      source_(graph.add<BufferSourceNode>(nullptr)),
      gain_(graph.add<GainNode>()),
      random_(random) {
    gain_.gain.set(0.0f);
    source_.connect(gain_);
    gain_.connect(destination);
}

void LoopVoice::set(double target, double rate, double now, double dt, double tau, double pitchTau,
                    double wakeRate) {
    if (!buffer)
        return;
    if (wakeRate < 0.0)
        wakeRate = rate;
    const bool active = target > 1e-4;
    if (active) {
        silentFor_ = 0.0;
        if (!playing_) {
            source_.renew(buffer);
            source_.loop = true;
            source_.playbackRate.set(static_cast<float>(wakeRate));
            // A random start decorrelates neighbouring loops
            source_.startAt(now, random_.next() * buffer->seconds());
            playing_ = true;
        } else if (!wasActive_) {
            // Waking from silence: the pitch at once, never a glide from stale revs
            source_.playbackRate.cancelFrom(now);
            source_.playbackRate.setAt(static_cast<float>(wakeRate), now);
        }
    } else if (playing_) {
        silentFor_ += dt;
        if (silentFor_ > 0.4) {
            stop();
            return;
        }
    }
    wasActive_ = active;
    if (playing_) {
        source_.playbackRate.setTarget(static_cast<float>(rate), now, pitchTau);
        gain_.gain.setTarget(static_cast<float>(target), now, tau);
    }
}

void LoopVoice::stop() {
    if (playing_) {
        source_.stop(0.0);
        playing_ = false;
    }
    gain_.gain.set(0.0f);
    wasActive_ = false;
}

void LoopVoice::renew() {
    stop();
    gain_.gain.reset(0.0f);
    silentFor_ = 0.0;
}

LoopGrid::LoopGrid(SoundGraph& graph, SoundNode& destination,
                   const std::vector<const SoundBankManifest::Loop*>& loops, SoundRandom& random,
                   const std::vector<SoundNode*>& destinations, bool own) {
    static const SoundTable none;
    std::vector<std::size_t> order(loops.size());
    for (std::size_t i = 0; i < order.size(); i++)
        order[i] = i;
    std::stable_sort(order.begin(), order.end(),
                     [&](std::size_t a, std::size_t b) { return loops[a]->key < loops[b]->key; });
    hasGains_ = !order.empty();
    for (const std::size_t i : order) {
        const auto* loop = loops[i];
        SoundNode* into = i < destinations.size() && destinations[i] ? destinations[i] : &destination;
        voices_.push_back(std::make_unique<LoopVoice>(graph, *into, loop->key, random));
        gains_.push_back(own ? &loop->gain : &none);
        throttles_.push_back(own ? &loop->throttle : &none);
        rates_.push_back(own ? &loop->rate : &none);
        byRpm_.push_back(own ? &loop->byRpm : &none);
        hasGains_ = hasGains_ && !gains_.back()->empty();
        hasThrottles_ = hasThrottles_ || !throttles_.back()->empty();
        hasRates_ = hasRates_ || !rates_.back()->empty();
        hasByRpm_ = hasByRpm_ || !byRpm_.back()->empty();
    }
    hasThrottles_ = hasThrottles_ && hasGains_;
    hasByRpm_ = hasByRpm_ && hasGains_;
}

std::optional<double> LoopGrid::firstKey() const {
    if (voices_.empty())
        return std::nullopt;
    return voices_.front()->key;
}

void LoopGrid::renew() {
    for (auto& voice : voices_)
        voice->renew();
    glideX_ = glideTarget_ = 0.0;
    glideTau_ = 0.02;
    glideT_ = -1.0;
}

LoopVoice* LoopGrid::voiceFor(double key) {
    for (auto& voice : voices_)
        if (voice->key == key)
            return voice.get();
    return nullptr;
}

void LoopGrid::update(double x, double level, bool pitched, double now, double dt, double tau, double pitchTau,
                      double rateScale, double throttle, double rpm) {
    if (voices_.empty())
        return;
    const bool silent = level <= 1e-4;
    if (glideT_ < 0.0 || silent)
        glideX_ = x;
    else
        glideX_ = glideTarget_ + (glideX_ - glideTarget_) * js::exp(-js::max(0.0, now - glideT_) / glideTau_);
    glideT_ = silent ? -1.0 : now;
    glideTarget_ = x;
    glideTau_ = pitchTau;
    const std::size_t count = voices_.size();
    std::size_t i = 0;
    while (count >= 2 && i < count - 2 && x >= voices_[i + 1]->key)
        i++;
    LoopVoice* lo = voices_[i].get();
    LoopVoice* hi = voices_[std::min(i + 1, count - 1)].get();
    const double rawF = hi == lo ? 0.0 : js::min(1.0, js::max(0.0, (x - lo->key) / (hi->key - lo->key)));
    // Wide-anchor pitched grids blend over the middle 80 % of an interval
    const double f = pitched && count > 1 && count <= 6 ? js::min(1.0, js::max(0.0, (rawF - 0.1) / 0.8)) : rawF;
    for (std::size_t vi = 0; vi < count; vi++) {
        LoopVoice& v = *voices_[vi];
        double w = 0.0;
        if (hasGains_)
            w = lerpTable(*gains_[vi], x);
        else if (&v == lo)
            w = js::cos(f * kPi * 0.5);
        else if (&v == hi)
            w = js::sin(f * kPi * 0.5);
        if (hasThrottles_ && !throttles_[vi]->empty() && throttle >= 0.0)
            w *= lerpTable(*throttles_[vi], throttle);
        if (hasByRpm_ && !byRpm_[vi]->empty() && rpm >= 0.0)
            w *= lerpTable(*byRpm_[vi], rpm);
        const SoundTable* own = hasRates_ && !rates_[vi]->empty() ? rates_[vi] : nullptr;
        const double rate =
            (own ? lerpTable(*own, x) : pitched ? js::min(4.0, js::max(0.25, x / v.key)) : 1.0) * rateScale;
        const double wake =
            (own ? lerpTable(*own, glideX_) : pitched ? js::min(4.0, js::max(0.25, glideX_ / v.key)) : 1.0) *
            rateScale;
        v.set(w * level, rate, now, dt, tau, pitchTau, wake);
    }
}

namespace {

/// One crossover half of an FMOD three-band EQ as biquads (the web's `lrCrossover`): returns its first and last node
std::pair<SoundNode*, SoundNode*> lrCrossover(SoundGraph& graph, BiquadNode::Type type, double hz, double slope) {
    const std::vector<double> qs = slope <= 0.0   ? std::vector<double>{0.5}
                                   : slope == 1.0 ? std::vector<double>{std::numbers::sqrt2 / 2.0, std::numbers::sqrt2 / 2.0}
                                                  : std::vector<double>{0.5412, 1.3066, 0.5412, 1.3066};
    std::vector<SoundNode*> chain;
    for (const double q : qs) {
        auto& f = graph.add<BiquadNode>(type);
        f.frequency.set(static_cast<float>(js::min(hz, graph.sampleRate() * 0.49)));
        f.q.set(static_cast<float>(20.0 * js::log10(q)));
        chain.push_back(&f);
    }
    // A 12 dB high-pass is inverted: an odd half-order crossover sums flat only so
    if (type == BiquadNode::Type::Highpass && slope <= 0.0) {
        auto& invert = graph.add<GainNode>();
        invert.gain.set(-1.0f);
        chain.push_back(&invert);
    }
    for (std::size_t i = 1; i < chain.size(); i++)
        chain[i - 1]->connect(*chain[i]);
    return {chain.front(), chain.back()};
}

/// FMOD three-band EQs in series in front of `output` (the web's `connectEq3`): returns their input
SoundNode& connectEq3(SoundGraph& graph, const std::vector<Eq3Stage>& stages, SoundNode& output) {
    auto& input = graph.add<GainNode>();
    SoundNode* head = &input;
    for (const Eq3Stage& st : stages) {
        auto& sum = graph.add<GainNode>();
        const auto band = [&](SoundNode& from, double db) {
            if (db <= -60.0)
                return;
            auto& g = graph.add<GainNode>();
            g.gain.set(static_cast<float>(js::pow(10.0, db / 20.0)));
            from.connect(g);
            g.connect(sum);
        };
        const auto split = [&](SoundNode& from, double lowDb, double highDb) {
            const auto [lpIn, lpOut] = lrCrossover(graph, BiquadNode::Type::Lowpass, st.hz[1], st.slope);
            const auto [hpIn, hpOut] = lrCrossover(graph, BiquadNode::Type::Highpass, st.hz[1], st.slope);
            from.connect(*lpIn);
            from.connect(*hpIn);
            band(*lpOut, lowDb);
            band(*hpOut, highDb);
        };
        const auto [loIn, loOut] = lrCrossover(graph, BiquadNode::Type::Lowpass, st.hz[0], st.slope);
        const auto [hiIn, hiOut] = lrCrossover(graph, BiquadNode::Type::Highpass, st.hz[0], st.slope);
        head->connect(*loIn);
        head->connect(*hiIn);
        split(*loOut, st.db[0], st.db[0]);
        split(*hiOut, st.db[1], st.db[2]);
        head = &sum;
    }
    head->connect(output);
    return input;
}

} // namespace

SoundBank::SoundBank(SoundGraph& graph, SoundNode& destination, const SoundBankManifest& manifest,
                     const std::map<std::string, std::shared_ptr<const SoundBuffer>>& files, SoundRandom& random)
    : graph_(graph),
      manifest_(manifest),
      random_(random),
      bus_(graph.add<GainNode>()),
      engineFilter_(graph.add<BiquadNode>(BiquadNode::Type::Lowpass)),
      engineShelf_(graph.add<BiquadNode>(BiquadNode::Type::Highshelf)) {
    const SoundBankManifest& m = manifest_;
    bus_.gain.set(1.0f);
    bus_.connect(destination);
    // The exhaust's low-pass and a high shelf for presence, opening up with the revs and the load
    engineFilter_.frequency.set(9000.0f);
    engineFilter_.q.set(0.65f);
    engineShelf_.frequency.set(1650.0f);
    engineShelf_.gain.set(0.0f);
    engineFilter_.connect(engineShelf_);
    engineShelf_.connect(bus_);
    for (std::size_t v = 0; v < 2; v++) {
        viewBus_[v] = &graph.add<GainNode>();
        // A view's tone stage, between its bus and the engine's filter
        if (const auto& tone = m.viewTone[v]) {
            auto& peak = graph.add<BiquadNode>(BiquadNode::Type::Peaking);
            peak.frequency.set(static_cast<float>(tone->peakHz));
            peak.q.set(static_cast<float>(tone->peakQ.value_or(1.0)));
            peak.gain.set(static_cast<float>(tone->peakDb));
            auto& shelf = graph.add<BiquadNode>(BiquadNode::Type::Highshelf);
            shelf.frequency.set(static_cast<float>(tone->shelfHz));
            shelf.gain.set(static_cast<float>(tone->shelfDb));
            viewBus_[v]->connect(peak);
            peak.connect(shelf);
            shelf.connect(engineFilter_);
        } else {
            viewBus_[v]->connect(engineFilter_);
        }
    }
    viewBus_[kInside]->gain.set(0.0f);

    const auto buffer = [&](const std::string& name) -> std::shared_ptr<const SoundBuffer> {
        const auto file = files.find(name);
        return file == files.end() ? nullptr : file->second;
    };

    // The loops play from 0.75 of the lowest anchor's revs to 1.35 of the highest's
    double lowest = HUGE_VAL;
    double highest = -HUGE_VAL;
    for (const auto& view : m.engine)
        for (const auto& loop : view) {
            lowest = js::min(lowest, loop.key);
            highest = js::max(highest, loop.key);
        }
    rpmLow_ = m.rpmFloor ? *m.rpmFloor : lowest * 0.75;
    rpmHigh_ = highest * 1.35;
    for (std::size_t v = 0; v < 2; v++) {
        std::vector<const SoundBankManifest::Loop*> on;
        std::vector<const SoundBankManifest::Loop*> off;
        for (const auto& loop : m.engine[v])
            (loop.on ? on : off).push_back(&loop);
        on_[v] = std::make_unique<LoopGrid>(graph, *viewBus_[v], on, random);
        off_[v] = std::make_unique<LoopGrid>(graph, *viewBus_[v], off, random);
    }
    const auto layer = [](const std::vector<SoundBankManifest::Loop>& loops, bool on) {
        std::vector<const SoundBankManifest::Loop*> out;
        for (const auto& loop : loops)
            if (loop.on == on)
                out.push_back(&loop);
        return out;
    };
    turboOn_ = std::make_unique<LoopGrid>(graph, bus_, layer(m.turbo, true), random);
    turboOff_ = std::make_unique<LoopGrid>(graph, bus_, layer(m.turbo, false), random, std::vector<SoundNode*>{}, false);
    {
        // A recording's live EQ: its own chain in front of the bank's bus
        const auto on = layer(m.transmission, true);
        std::vector<SoundNode*> into;
        for (const auto* loop : on)
            into.push_back(loop->eq.empty() ? nullptr : &connectEq3(graph, loop->eq, bus_));
        transOn_ = std::make_unique<LoopGrid>(graph, bus_, on, random, into);
        transOff_ = std::make_unique<LoopGrid>(graph, bus_, layer(m.transmission, false), random,
                                               std::vector<SoundNode*>{}, false);
    }
    for (std::size_t v = 0; v < 2; v++)
        if (m.skid[v])
            skidVoices_[v] = std::make_unique<LoopVoice>(graph, *viewBus_[v], 0.0, random);
    if (m.tractionControl && m.tractionControl->viewFiles[0].empty())
        tcVoice_ = std::make_unique<LoopVoice>(graph, bus_, 0.0, random);
    else if (m.tractionControl)
        for (auto& voice : tcViewVoices_)
            voice = std::make_unique<LoopVoice>(graph, bus_, 0.0, random);
    // Ambient loops on the bank's bus, past the engine's filter
    if (m.wind)
        windVoice_ = std::make_unique<LoopVoice>(graph, bus_, 0.0, random);
    if (m.tyreRolling)
        rollingVoice_ = std::make_unique<LoopVoice>(graph, bus_, 0.0, random);
    if (m.bodywork)
        bodyworkVoice_ = std::make_unique<LoopVoice>(graph, bus_, 0.0, random);
    if (m.gearWhine)
        whineVoice_ = std::make_unique<LoopVoice>(graph, bus_, 0.0, random);
    if (m.motor)
        motorVoice_ = std::make_unique<LoopVoice>(graph, bus_, 0.0, random);
    if (m.gearMesh)
        meshVoices_ = makeMesh(*m.gearMesh);
    if (m.gearMeshInside)
        meshVoicesInside_ = makeMesh(*m.gearMeshInside);
    // The one-shots' voices (the web version makes each as it plays it)
    if (!m.oneshots.empty()) {
        for (std::size_t i = 0; i < kShotVoices; i++) {
            ShotVoice voice{&graph.add<BufferSourceNode>(nullptr), &graph.add<GainNode>()};
            voice.source->connect(*voice.gain);
            voice.gain->connect(bus_);
            shotPool_.push_back(voice);
        }
    }
    for (std::size_t v = 0; v < 2; v++) {
        // Two of each: one starting while the last one stops
        for (std::size_t i = 0; i < 2 * m.rpmShots[v].size(); i++) {
            ShotVoice voice{&graph.add<BufferSourceNode>(nullptr), &graph.add<GainNode>()};
            voice.source->connect(*voice.gain);
            voice.gain->connect(*viewBus_[v]);
            rpmShotPool_[v].push_back(voice);
        }
    }
    rpmShotsPlaying_.reserve(2 * (m.rpmShots[0].size() + m.rpmShots[1].size()));
    backfiresPlaying_.reserve(kShotVoices);

    // The files: the engine's are needed, the rest stay silent without theirs (as the web version's do)
    if (m.sweepsIn(files)) {
        std::vector<GranularNode::Track> tracks;
        for (const auto& track : m.granular->tracks) {
            auto sweep = buffer(track.file);
            // Of another length once decoded (at another rate): the places in it move along
            const double scale = static_cast<double>(sweep->frames()) / js::max(1.0, track.samples);
            std::vector<double> grains = track.grains;
            for (double& place : grains)
                place *= scale;
            tracks.push_back({std::move(sweep), std::move(grains), track.on, track.levels});
        }
        granular_ = &graph.add<GranularNode>(std::move(tracks), m.granular->options, *viewBus_[kOutside],
                                             *viewBus_[kInside]);
    }
    for (std::size_t v = 0; v < 2 && granular_ == nullptr; v++) {
        for (const auto& loop : m.engine[v]) {
            auto b = buffer(loop.file);
            if (!b)
                throw std::runtime_error("Sound bank: " + loop.file + " is missing");
            if (LoopVoice* voice = (loop.on ? on_[v] : off_[v])->voiceFor(loop.key))
                voice->buffer = std::move(b);
        }
    }
    for (const auto& loop : m.transmission)
        if (LoopVoice* voice = (loop.on ? transOn_ : transOff_)->voiceFor(loop.key))
            if (auto b = buffer(loop.file))
                voice->buffer = std::move(b);
    for (const auto& loop : m.turbo)
        if (LoopVoice* voice = (loop.on ? turboOn_ : turboOff_)->voiceFor(loop.key))
            if (auto b = buffer(loop.file))
                voice->buffer = std::move(b);
    for (std::size_t v = 0; v < 2; v++)
        if (m.skid[v])
            skidVoices_[v]->buffer = buffer(m.skid[v]->file);
    if (tcVoice_)
        tcVoice_->buffer = buffer(m.tractionControl->file);
    for (std::size_t v = 0; v < 2; v++)
        if (tcViewVoices_[v])
            tcViewVoices_[v]->buffer = buffer(m.tractionControl->viewFiles[v]);
    if (m.gearWhine)
        whineVoice_->buffer = buffer(m.gearWhine->file);
    if (m.motor)
        motorVoice_->buffer = buffer(m.motor->file);
    for (const auto& [spec, voices] :
         {std::pair{&m.gearMesh, &meshVoices_}, std::pair{&m.gearMeshInside, &meshVoicesInside_}}) {
        for (std::size_t i = 0; i < voices->size(); i++) {
            (*voices)[i][0]->buffer = buffer((*spec)->pairs[i].drive);
            (*voices)[i][1]->buffer = buffer((*spec)->pairs[i].coast);
        }
    }
    if (m.wind)
        windVoice_->buffer = buffer(m.wind->file);
    if (m.tyreRolling)
        rollingVoice_->buffer = buffer(m.tyreRolling->file);
    if (m.bodywork)
        bodyworkVoice_->buffer = buffer(m.bodywork->file);
    for (std::size_t v = 0; v < 2; v++) {
        bool any = false;
        for (const auto& shot : m.rpmShots[v]) {
            rpmShotBuffers_[v].push_back(buffer(shot.file));
            any = any || rpmShotBuffers_[v].back() != nullptr;
        }
        // (The web version has no list for a view none of whose files came)
        if (!any)
            rpmShotBuffers_[v].clear();
    }
    for (const auto& shot : m.oneshots) {
        auto b = buffer(shot.file);
        if (!b)
            continue;
        // An event one-shot's own level and pitch, given with its level
        Shot own{std::move(b), 1.0, 1.0};
        if (shot.gain) {
            own.gain = *shot.gain;
            own.rate = shot.rate.value_or(1.0);
        }
        oneshots_[shot.role].push_back(std::move(own));
    }
    // (So that playing allocates nothing)
    for (const auto& [role, shots] : oneshots_)
        lastOneshot_.emplace(role, kNone);
    lastOneshot_.emplace("pop_ext", kNone);
}

SoundBank::MeshVoices SoundBank::makeMesh(const SoundBankManifest::GearMesh& spec) {
    // Through the case's and the cabin's fixed resonances, then the low-pass, into the bank's bus
    SoundNode* into = &bus_;
    if (spec.lowpassHz && *spec.lowpassHz > 0.0) {
        auto& low = graph_.add<BiquadNode>(BiquadNode::Type::Lowpass);
        low.frequency.set(static_cast<float>(*spec.lowpassHz));
        // (In dB: a Butterworth's 0.707)
        low.q.set(-3.0103f);
        low.connect(*into);
        into = &low;
    }
    for (std::size_t i = spec.resonances.size(); i-- > 0;) {
        const auto& r = spec.resonances[i];
        auto& peak = graph_.add<BiquadNode>(BiquadNode::Type::Peaking);
        peak.frequency.set(static_cast<float>(r.hz));
        peak.q.set(static_cast<float>(r.q));
        peak.gain.set(static_cast<float>(r.db));
        peak.connect(*into);
        into = &peak;
    }
    MeshVoices voices(spec.pairs.size());
    for (auto& pair : voices)
        for (auto& voice : pair)
            voice = std::make_unique<LoopVoice>(graph_, *into, 0.0, random_);
    return voices;
}

void SoundBank::updateMesh(const SoundBankManifest::GearMesh& spec, MeshVoices& voices,
                           const std::array<double, 2>& view, const BankInputs& in, const DrivelineMix* drive,
                           double effThrottle, double onness, double fade, double now, double dt) {
    const double floor = clamp01(spec.floor);
    const double load = drive ? drive->level : floor + (1.0 - floor) * effThrottle;
    const MeshMix mix = gearMeshMix(spec, view, in.rpm, in.gear, load * fade, drive ? drive->onness : onness,
                                    viewMix_, in.shaftSpeed);
    for (std::size_t i = 0; i < voices.size(); i++) {
        const bool on = static_cast<int>(i) == mix.pair;
        voices[i][0]->set(on ? mix.drive : 0.0, mix.rate, now, dt, 0.03, 0.015);
        voices[i][1]->set(on ? mix.coast : 0.0, mix.rate, now, dt, 0.03, 0.015);
    }
}

bool SoundBank::hasSkid() const {
    for (const auto& voice : skidVoices_)
        if (voice && voice->buffer)
            return true;
    return false;
}

bool SoundBank::hasWind() const { return windVoice_ && windVoice_->buffer; }

bool SoundBank::hasTyreRolling() const {
    return rollingVoice_ && rollingVoice_->buffer;
}

double SoundBank::perView(const std::array<double, 2>& levels) const {
    return levels[kOutside] * js::cos(viewMix_ * kPi * 0.5) + levels[kInside] * js::sin(viewMix_ * kPi * 0.5);
}

SoundBank::ShotVoice* SoundBank::freeVoice(std::vector<ShotVoice>& pool) {
    for (ShotVoice& voice : pool)
        if (!voice.source->playing())
            return &voice;
    return nullptr;
}

SoundBank::ShotVoice* SoundBank::playOneshot(std::string_view role, double gain, double when, double rate) {
    // A bank without separate pops outside uses its backfires
    auto list = oneshots_.find(role);
    if (list == oneshots_.end() && role == "pop_ext")
        list = oneshots_.find(std::string_view("backfire_ext"));
    if (list == oneshots_.end() || list->second.empty())
        return nullptr;
    const auto& shots = list->second;
    auto index = static_cast<std::size_t>(std::floor(random_.next() * static_cast<double>(shots.size())));
    // (Every role it can be asked for is there: those it has, and pop_ext)
    const auto last = lastOneshot_.find(role);
    if (shots.size() > 1 && index == last->second)
        index = (index + 1 + static_cast<std::size_t>(std::floor(random_.next() * static_cast<double>(shots.size() - 1)))) %
                shots.size();
    last->second = index;
    const Shot& shot = shots[index];
    ShotVoice* voice = freeVoice(shotPool_);
    if (!voice) {
        dropped_++;
        return nullptr;
    }
    voice->plays++;
    voice->source->renew(shot.buffer);
    voice->source->playbackRate.reset(static_cast<float>(rate * shot.rate));
    voice->gain->gain.reset(static_cast<float>(gain * shot.gain));
    voice->source->startAt(graph_.now() + when);
    return voice;
}

void SoundBank::exhaustPop(std::string_view role, double baseGain, double when) {
    // A pop with a little of its gain and pitch by chance
    const double gain = baseGain * sampleRange(manifest_.pops.gainJitter, random_);
    const double rate = sampleRange(manifest_.pops.pitchRange, random_);
    playOneshot(role, gain, when, rate);
}

void SoundBank::updateRpmShots(double rpm, double throttle, double now) {
    const double prev = rpmShotPrev_;
    rpmShotPrev_ = rpm;
    const auto rateOf = [rpm](const SoundBankManifest::RpmShot& e) { return js::min(4.0, js::max(0.25, rpm / e.rpm)); };
    const auto levelOf = [rpm, throttle](const SoundBankManifest::RpmShot& e) {
        return lerpTable(e.gain, rpm) * lerpTable(e.throttle, throttle);
    };
    if (prev >= 0.0 && rpm >= 0.0) {
        for (std::size_t view = 0; view < 2; view++) {
            const auto& list = manifest_.rpmShots[view];
            const auto& buffers = rpmShotBuffers_[view];
            // (A view out of earshot starts nothing; its bus carries the crossfade for the ones sounding)
            if (list.empty() || buffers.empty() || (view == kInside ? viewMix_ : 1.0 - viewMix_) <= 0.002)
                continue;
            for (std::size_t i = 0; i < list.size(); i++) {
                const auto& e = list[i];
                const auto inside = [&e](double x) { return x >= e.low && (!e.high || x < *e.high); };
                const auto& buffer = buffers[i];
                if (!buffer || inside(prev) || !inside(rpm))
                    continue;
                for (std::size_t k = rpmShotsPlaying_.size(); k-- > 0;) {
                    const RpmShotPlaying& p = rpmShotsPlaying_[k];
                    if (p.view != view || p.index != i)
                        continue;
                    if (p.voice->plays == p.play) {
                        p.voice->gain->gain.setTarget(0.0f, now, 0.004);
                        p.voice->source->stop(now + 0.02);
                    }
                    rpmShotsPlaying_.erase(rpmShotsPlaying_.begin() + static_cast<std::ptrdiff_t>(k));
                }
                ShotVoice* voice = freeVoice(rpmShotPool_[view]);
                if (!voice) {
                    dropped_++;
                    continue;
                }
                voice->plays++;
                voice->source->renew(buffer);
                voice->source->playbackRate.reset(static_cast<float>(rateOf(e)));
                voice->gain->gain.reset(static_cast<float>(levelOf(e)));
                const double at = now + js::max(0.0, e.delay);
                voice->source->startAt(at);
                rpmShotsPlaying_.push_back({voice, voice->plays, &e, view, i, at + buffer->seconds() / 0.25 + 0.05});
            }
        }
    }
    for (std::size_t k = rpmShotsPlaying_.size(); k-- > 0;) {
        const RpmShotPlaying& p = rpmShotsPlaying_[k];
        if (now > p.endsAt) {
            rpmShotsPlaying_.erase(rpmShotsPlaying_.begin() + static_cast<std::ptrdiff_t>(k));
            continue;
        }
        if (rpm < 0.0 || p.voice->plays != p.play)
            continue;
        p.voice->gain->gain.setTarget(static_cast<float>(levelOf(*p.entry)), now, 0.01);
        p.voice->source->playbackRate.setTarget(static_cast<float>(rateOf(*p.entry)), now, 0.01);
    }
}

bool SoundBank::ambient(const SoundBankManifest::Ambient& entry, LoopVoice* voice, const BankInputs& in, double now,
                        double dt, double tau, double scale) {
    // A loop with its event's own curves: its gain and pitch over its parameter, its level per view
    if (entry.gain.empty() || !voice)
        return false;
    const double x = entry.byBodywork ? clamp01(in.bodywork) : js::max(0.0, in.speedKmh);
    voice->set(scale * lerpTable(entry.gain, x) * perView(entry.view), entry.rate.empty() ? 1.0 : lerpTable(entry.rate, x),
               now, dt, tau);
    return true;
}

void SoundBank::update(const BankInputs& in, double dt) {
    const double now = graph_.now();
    const double tau = 0.03;
    const SoundBankManifest& m = manifest_;
    const std::size_t inView = in.inside ? kInside : kOutside;

    // Crossing over between the outside and the cockpit
    const double targetView = in.inside ? 1.0 : 0.0;
    viewMix_ += (targetView - viewMix_) * js::min(1.0, dt / 0.12);
    viewBus_[kOutside]->gain.setTarget(static_cast<float>(js::cos(viewMix_ * kPi * 0.5)), now, 0.02);
    viewBus_[kInside]->gain.setTarget(static_cast<float>(js::sin(viewMix_ * kPi * 0.5)), now, 0.02);

    // The pedal smoothed: a fast attack, a slower release (one time constant with a load filter). A bank that hears
    // the throttle as its source's event does takes it as it is
    const double thr = js::min(1.0, js::max(0.0, in.throttle));
    const bool direct = m.throttleCut && !m.manualShift;
    const double k = m.loadFilter ? 1.0 / js::max(0.005, m.loadFilter->tau.value_or(0.025))
                     : thr > smoothThrottle_ ? 18.0
                                             : 10.0;
    if (direct)
        smoothThrottle_ = thr;
    else
        smoothThrottle_ += (thr - smoothThrottle_) * js::min(1.0, dt * k);

    // The first frame, or the first after a gap: the gear and pedal as they are
    const double foot = js::min(1.0, js::max(0.0, in.pedal));
    if (!primed_) {
        primed_ = true;
        prevGear_ = in.gear;
        prevThrottle_ = foot;
    }

    // A change between forward gears: an up-shift's cut (a manual's clutch), a down-shift's blip
    const bool manual = m.manualShift;
    if (in.gear != prevGear_ && direct) {
        // As the source's events hear it: the view's gear sound, the throttle shut through the cut or lifted by
        // the blip
        if (prevGear_ > 0 && in.gear > 0) {
            const bool up = in.gear > prevGear_;
            playOneshot(up ? (in.inside ? "gear_up_int" : "gear_up_ext") : (in.inside ? "gear_down_int" : "gear_down_ext"),
                        1.0);
            if (up) {
                upshiftLength_ = m.cutSeconds.value_or(kUpshiftSeconds);
                upshiftTimer_ = upshiftLength_;
                cutT_ = 0.0;
                downshiftTimer_ = 0.0;
                blipT_ = -1.0;
            } else {
                upshiftTimer_ = 0.0;
                cutT_ = HUGE_VAL;
                blipT_ = 0.0;
                downshiftTimer_ = m.blip ? m.blip->end : 0.0;
            }
        }
        prevGear_ = in.gear;
    } else if (in.gear != prevGear_) {
        if (prevGear_ > 0 && in.gear > 0) {
            if (in.gear > prevGear_) {
                upshiftLength_ = manual ? m.clutchSeconds.value_or(0.25) : m.cutSeconds.value_or(kUpshiftSeconds);
                upshiftTimer_ = upshiftLength_;
                downshiftTimer_ = 0.0;
                if (!manual) {
                    playOneshot("gear_up", 0.58);
                    playOneshot("shift_cut", in.inside ? 0.42 : 0.28);
                }
            } else {
                downshiftTimer_ = 0.085;
                upshiftTimer_ = 0.0;
                if (!manual)
                    playOneshot("gear_down", 0.55);
                // A blip on the overrun: unburnt fuel bangs in the exhaust, and crackle carries on
                const double blipPop = m.pops.downshiftChance.value_or(m.downshiftPopChance.value_or(0.5));
                if (blipPop > 0.0 && in.throttle < 0.2 && in.rpm > m.popMinRpm.value_or(8200.0)) {
                    liftTimer_ = js::max(liftTimer_, m.pops.liftTimerOnDownshift);
                    if (popCooldown_ == 0.0 && random_.next() < blipPop) {
                        const double delay = sampleRange(m.pops.downshiftDelay, random_);
                        exhaustPop(in.inside ? "backfire_int" : "pop_ext", m.pops.downshiftGain, delay);
                        popCooldown_ = sampleRange(m.pops.cooldown, random_);
                    }
                }
            }
        }
        prevGear_ = in.gear;
    }
    upshiftTimer_ = js::max(0.0, upshiftTimer_ - dt);
    downshiftTimer_ = js::max(0.0, downshiftTimer_ - dt);

    // The revs heard: as they are for a bank that hears them as its source does, snapping down through a sequential
    // up-shift, else smoothed over ~25 ms
    const double rpmTop = js::max(rpmHigh_, in.limiterRpm * 1.05);
    const double targetRpm = js::min(rpmTop, js::max(rpmLow_, in.rpm));
    const bool shifting = upshiftTimer_ > 0.0 || downshiftTimer_ > 0.0;
    if (audioRpm_ == 0.0 || direct) {
        audioRpm_ = targetRpm;
    } else if (shifting && !manual) {
        const double span = js::max(4000.0, rpmTop - rpmLow_);
        const double maxSlew = span * 12.0 * dt;
        const double diff = targetRpm - audioRpm_;
        audioRpm_ += js::sign(diff) * js::min(std::abs(diff), maxSlew);
    } else {
        audioRpm_ += (targetRpm - audioRpm_) * js::min(1.0, dt / 0.025);
    }
    const double rpm = audioRpm_;
    const double pitchTau = shifting || direct ? 0.006 : 0.02;

    double shiftOnScale = 1.0;
    double shiftOffScale = 1.0;
    double clutchLoad = 1.0;
    if (direct) {
        // Nothing of the player's own: the throttle carries the shift
    } else if (upshiftTimer_ > 0.0 && manual) {
        // Foot off and clutch in, then the throttle back over the last third as the clutch bites
        const double p = 1.0 - upshiftTimer_ / upshiftLength_;
        clutchLoad = p < 0.65 ? 0.0 : (p - 0.65) / 0.35;
    } else if (upshiftTimer_ > 0.0) {
        // The ignition cut: a short dip, then onto the next gear with a slight punch
        const double p = 1.0 - upshiftTimer_ / upshiftLength_;
        if (p < 0.4) {
            shiftOnScale = 0.55;
            shiftOffScale = 0.75;
        } else {
            const double reg = (p - 0.4) / 0.6;
            shiftOnScale = 0.55 + 0.5 * js::sin(reg * kPi * 0.5);
            shiftOffScale = 0.75 + 0.25 * reg;
        }
    }
    const double blipThrottle = direct                   ? shiftBlipLevel(m.blip, blipT_ < 0.0 ? -1.0 : blipT_ + dt / 2.0)
                                : downshiftTimer_ > 0.0 ? js::sin((1.0 - downshiftTimer_ / 0.085) * kPi) * 0.78
                                                        : 0.0;
    if (blipT_ >= 0.0)
        blipT_ = blipT_ + dt > (m.blip ? m.blip->end : 0.0) ? -1.0 : blipT_ + dt;
    // Through a `throttleCut` up-shift the throttle is shut, pedal or not, on each frame within the cut
    const bool cutOn = direct && cutT_ < m.cutSeconds.value_or(kUpshiftSeconds);
    if (direct)
        cutT_ += dt;
    const double effThrottle = cutOn ? 0.0 : js::max(smoothThrottle_, blipThrottle) * clutchLoad;

    // The exhaust's filter opens with the revs and the load
    const double rpmNorm = js::min(1.0, js::max(0.0, (rpm - rpmLow_) / js::max(1000.0, rpmTop - rpmLow_)));
    const double cutoffHz = m.flatEngine   ? graph_.sampleRate() / 2.0
                            : m.loadFilter ? loadFilterHz(*m.loadFilter, effThrottle)
                                           : 3200.0 + rpmNorm * 6800.0 + effThrottle * 3800.0;
    const double shelfDb = m.flatEngine ? 0.0 : -1.5 + rpmNorm * 5.0 * (0.4 + 0.6 * effThrottle);
    engineFilter_.frequency.setTarget(static_cast<float>(cutoffHz), now, 0.018);
    engineShelf_.gain.setTarget(static_cast<float>(shelfDb), now, 0.018);

    const double engineAlive = in.stalled ? 0.0 : 1.0;
    // A `throttleCut` bank's loops follow their gains within a mix block, as the source's event does
    const double engineTau = direct ? 0.006 : shifting ? 0.012 : tau;
    GranularNode::Weights weights;
    for (std::size_t view = 0; view < 2; view++) {
        const double onness = lerpTable(m.throttleCurve[view], effThrottle);
        const auto& gains = m.throttleGain[view];
        const double wOn = (gains ? lerpTable(gains->on, effThrottle) : js::sin(onness * kPi * 0.5)) * shiftOnScale *
                           engineAlive;
        const double wOff = (gains ? lerpTable(gains->off, effThrottle) : js::cos(onness * kPi * 0.5)) *
                            shiftOffScale * engineAlive;
        const double viewLevel = view == kInside ? viewMix_ : 1.0 - viewMix_;
        const bool active = viewLevel > 0.002 && engineAlive > 0.0;
        if (granular_ != nullptr) {
            weights.on[view] = active ? wOn : 0.0;
            weights.off[view] = active ? wOff : 0.0;
            continue;
        }
        on_[view]->update(rpm, active ? wOn : 0.0, true, now, dt, engineTau, pitchTau, 1.0, effThrottle);
        off_[view]->update(rpm, active ? wOff : 0.0, true, now, dt, engineTau, pitchTau, 1.0, effThrottle);
    }
    if (granular_ != nullptr)
        granular_->set(rpm, weights, now, pitchTau, engineTau);
    if (!m.rpmShots[0].empty() || !m.rpmShots[1].empty())
        updateRpmShots(engineAlive > 0.0 ? rpm : -1.0, effThrottle, now);

    // The turbo, pitched a little with the boost so that it spools up
    const double onnessExt = lerpTable(m.throttleCurve[kOutside], effThrottle);
    const double boost = js::max(0.0, in.boostBarGauge);
    if (m.turboMix &&
        std::any_of(m.turbo.begin(), m.turbo.end(), [](const auto& loop) { return !loop.gain.empty(); })) {
        // The source's recordings: each one's gain and pitch over the boost its event hears, at the view's
        // level
        const auto& mix = *m.turboMix;
        const double heard = js::min(mix.maxBoost, boost);
        turboOn_->update(heard, engineAlive * perView(mix.view), false, now, dt, tau, 0.02, 1.0, effThrottle);
        // Its blow-off, as the boost falls into the low end
        if (mix.blowOffBelow && prevBoost_ >= *mix.blowOffBelow && heard < *mix.blowOffBelow &&
            engineAlive > 0.0) {
            const double level =
                mix.blowOffThrottle.empty() ? 1.0 : lerpTable(mix.blowOffThrottle, effThrottle);
            if (level > 1e-3)
                playOneshot(in.inside ? "blowoff_int" : "blowoff_ext", level);
        }
        prevBoost_ = heard;
    } else {
        const double boostFade =
            engineAlive * js::min(1.0, boost / 0.25) * (0.35 + 0.65 * js::min(1.0, boost / 2.2));
        turboOn_->update(boost, boostFade * js::sin(onnessExt * kPi * 0.5), false, now, dt, tau);
        turboOff_->update(boost, boostFade * js::cos(onnessExt * kPi * 0.5), false, now, dt, tau);
    }

    // The transmission's whine by the road speed, or by the driveshafts for a bank that tells how
    std::optional<DrivelineMix> drive;
    if (m.driveline && !std::isnan(in.shaftSpeed))
        drive = drivelineMix(*m.driveline, in.shaftSpeed, in.shaftTorque);
    const double ds = js::min(drive ? 400.0 : 300.0, js::max(0.0, drive ? drive->axisKmh : in.speedKmh));
    const double minDs = transOn_->firstKey().value_or(20.0);
    const double dsFade = js::min(1.0, ds / js::max(20.0, minDs * 0.45));
    const double dsAxis = js::max(25.0, ds);
    bool transGains = false;
    for (const auto& loop : m.transmission)
        transGains = transGains || !loop.gain.empty();
    if (m.transmissionMix && transGains) {
        // The source's recordings: each one's gain over road speed, its event's throttle curve and its level against
        // the view's engine
        const auto& mix = *m.transmissionMix;
        const double speed = js::min(mix.maxSpeed.value_or(350.0), js::max(0.0, in.speedKmh));
        transOn_->update(speed, lerpTable(mix.throttleGain, effThrottle) * perView(mix.view), true, now, dt, tau, 0.02,
                         1.0, effThrottle, rpm);
    } else {
        const double onness = drive ? drive->onness : onnessExt;
        const double level =
            drive ? dsFade * drive->level * levelOfView(m.driveline->view, viewMix_) : dsFade;
        transOn_->update(dsAxis, level * js::sin(onness * kPi * 0.5), true, now, dt, tau);
        transOff_->update(dsAxis, level * js::cos(onness * kPi * 0.5), true, now, dt, tau);
    }

    // The pair of gears in use, turning with the engine: as loud as the driveshafts' torque, or the pedal
    const DrivelineMix* shafts = drive ? &*drive : nullptr;
    if (whineVoice_) {
        const double floor = clamp01(m.gearWhine->floor);
        const double load = shafts ? shafts->level : floor + (1.0 - floor) * effThrottle;
        const WhineMix whine = gearWhineMix(*m.gearWhine, in.rpm, in.gear, load * dsFade, viewMix_);
        whineVoice_->set(whine.gain, whine.rate, now, dt, 0.03, 0.015);
    }
    if (m.gearMesh)
        updateMesh(*m.gearMesh, meshVoices_,
                   m.gearMeshInside ? std::array<double, 2>{m.gearMesh->view[kOutside], 0.0}
                                    : m.gearMesh->view,
                   in, shafts, effThrottle, onnessExt, dsFade, now, dt);
    if (m.gearMeshInside)
        updateMesh(*m.gearMeshInside, meshVoicesInside_, {0.0, m.gearMeshInside->view[kInside]}, in, shafts,
                   effThrottle, onnessExt, dsFade, now, dt);

    if (motorVoice_) {
        const WhineMix motor = motorMix(*m.motor, in.motorRpm, in.motorPower, viewMix_);
        motorVoice_->set(motor.gain, motor.rate, now, dt, 0.04, 0.03);
    }

    // The source's own backfire: one per lift, from the pedal at its trigger down to its maximum
    if (const auto& bf = m.backfire) {
        if (foot >= bf->triggerGas) {
            backfireArmed_ = true;
        } else if (backfireArmed_ && foot <= bf->maxGas) {
            backfireArmed_ = false;
            if (rpm >= bf->minRpm && rpm <= bf->maxRpm && random_.next() < bf->chance[inView].value_or(1.0)) {
                const double jitter = bf->pitchJitter[inView].value_or(0.0);
                const double rate = jitter > 0.0 ? js::pow(2.0, ((2.0 * random_.next() - 1.0) * jitter) / 12.0) : 1.0;
                const double level = lerpTable(bf->throttleGain[inView], foot);
                // (Followed while there is room: one at most each frame, kept for 2 s, so a pedal flicked on every
                // frame leaves the latest unfollowed rather than allocate here)
                ShotVoice* v = playOneshot(in.inside ? "backfire_int" : "backfire_ext", level, 0.0, rate);
                if (v && backfiresPlaying_.size() < backfiresPlaying_.capacity())
                    backfiresPlaying_.push_back({v, v->plays,
                                                 static_cast<double>(v->gain->gain.value()) / js::max(1e-6, level),
                                                 inView, now + 2.0});
            }
        }
        // Its event's throttle curve stays on its level while it plays
        for (std::size_t i = backfiresPlaying_.size(); i-- > 0;) {
            const BackfirePlaying& p = backfiresPlaying_[i];
            if (now > p.endsAt)
                backfiresPlaying_.erase(backfiresPlaying_.begin() + static_cast<std::ptrdiff_t>(i));
            else if (p.voice->plays == p.play)
                p.voice->gain->gain.setTarget(static_cast<float>(p.level * lerpTable(bf->throttleGain[p.view], foot)), now,
                                       0.01);
        }
    }

    // A lift: the blow-off valve, pops in a burst above the bank's revs for them, then crackle on the overrun
    popCooldown_ = js::max(0.0, popCooldown_ - dt);
    const bool lifted = prevThrottle_ > 0.55 && foot < 0.15;
    if (lifted && m.backfire) {
        if (boost > 0.8)
            playOneshot("blowoff", 0.35 * js::min(1.0, boost / 2.0));
    } else if (lifted) {
        liftTimer_ = 0.9;
        if (boost > 0.8)
            playOneshot("blowoff", 0.35 * js::min(1.0, boost / 2.0));
        if (rpm > m.popMinRpm.value_or(8500.0) && popCooldown_ == 0.0) {
            const std::string_view role = in.inside                ? "backfire_int"
                                          : random_.next() < 0.5 ? "backfire_ext"
                                                                 : "pop_ext";
            const double most = js::max(1.0, std::floor(m.pops.maxLiftBurst + 0.5));
            const int count = most == 1.0   ? 1
                              : most == 2.0 ? (random_.next() < 0.7 ? 1 : 2)
                                            : 1 + static_cast<int>(std::floor(random_.next() * most));
            double delay = 0.0;
            for (int i = 0; i < count; i++) {
                exhaustPop(role, m.pops.liftGain, delay);
                delay += sampleRange(m.pops.liftBurstGap, random_);
            }
            popCooldown_ = m.pops.liftCooldown;
        }
    }
    liftTimer_ = js::max(0.0, liftTimer_ - dt);
    if (!m.backfire && liftTimer_ > 0.0 && foot < 0.1 && rpm > m.crackleMinRpm.value_or(9000.0) &&
        popCooldown_ == 0.0 && random_.next() < dt * m.pops.cracklePerSecond) {
        exhaustPop(in.inside ? "backfire_int" : "pop_ext", m.pops.crackleGain, 0.0);
        popCooldown_ = sampleRange(m.pops.cooldown, random_);
    }
    prevThrottle_ = foot;

    // The tyres' skid (the bank's own recordings, per view) and the traction control's cut
    for (std::size_t view = 0; view < 2; view++) {
        const double viewLevel = view == kInside ? viewMix_ : 1.0 - viewMix_;
        const auto& own = m.skid[view];
        // A skid loop with its event's own level and pitch is played by how far into the skid the tyres are
        const double level = own && own->gain ? in.skidAmount * *own->gain : in.skid;
        if (skidVoices_[view])
            skidVoices_[view]->set(viewLevel > 0.002 ? level : 0.0, in.skidRate * (own ? own->rate.value_or(1.0) : 1.0),
                                   now, dt, 0.05);
    }
    const auto& tc = m.tractionControl;
    if (tc && tc->gain && !tc->release.empty()) {
        // The events' level and pitch per view, and their release after the cut
        tcOff_ = in.tcActive ? 0.0 : tcOff_ + dt;
        tcLevel_ = in.tcActive ? tcLevel_ + (1.0 - tcLevel_) * js::min(1.0, dt / 0.03)
                               : js::min(tcLevel_, lerpTable(tc->release, tcOff_));
        if (tcVoice_)
            tcVoice_->set(tcLevel_ * perView(*tc->gain),
                          perView(tc->rate.value_or(std::array<double, 2>{1.0, 1.0})), now, dt, 0.01);
        for (std::size_t view = 0; view < 2; view++) {
            // Each view's own loop, crossed over as the views are
            std::array<double, 2> level{};
            level[view] = (*tc->gain)[view];
            if (tcViewVoices_[view])
                tcViewVoices_[view]->set(tcLevel_ * perView(level), tc->rate ? (*tc->rate)[view] : 1.0, now,
                                         dt, 0.01);
        }
    } else {
        tcLevel_ += ((in.tcActive ? 1.0 : 0.0) - tcLevel_) * js::min(1.0, dt / (in.tcActive ? 0.03 : 0.12));
        if (tcVoice_)
            tcVoice_->set(tcLevel_ * 0.35, 1.0, now, dt, 0.03);
    }

    // Ambient loops: the wind grows with the square of the speed, louder in the cockpit; the tyres' rolling noise
    // comes in with speed and pitches with the wheels; the bodywork rattles in the cockpit as the suspension works
    const double speedShare = clamp01(in.speedKmh / 300.0);
    const double rollShare = clamp01(in.speedKmh / 200.0);
    const double windGain = 1.0;
    if (!(m.wind && ambient(*m.wind, windVoice_.get(), in, now, dt, 0.08, windGain)) && windVoice_)
        windVoice_->set(windGain * 0.45 * speedShare * speedShare * (0.6 + 0.4 * viewMix_), 0.8 + 0.35 * speedShare, now,
                        dt, 0.08);
    if (!(m.tyreRolling && ambient(*m.tyreRolling, rollingVoice_.get(), in, now, dt, 0.08, 1.0)) && rollingVoice_)
        rollingVoice_->set(0.3 * js::pow(rollShare, 0.8) * (1.0 - 0.3 * viewMix_),
                           js::min(1.5, js::max(0.5, 0.55 + 0.75 * (in.speedKmh / 250.0))), now, dt, 0.08);
    if (!(m.bodywork && ambient(*m.bodywork, bodyworkVoice_.get(), in, now, dt, 0.05, 1.0)) && bodyworkVoice_)
        bodyworkVoice_->set(0.5 * clamp01(in.bodywork) * viewMix_, 1.0, now, dt, 0.05);

    // The rev limiter's bounce, again while held on it
    limiterCooldown_ = js::max(0.0, limiterCooldown_ - dt);
    if (rpm >= in.limiterRpm - 60.0 && thr > 0.9 && limiterCooldown_ == 0.0) {
        // A bank's own limiter for the view at its level, or else the cockpit's recording
        if (!playOneshot(in.inside ? "limiter_int" : "limiter_ext", 1.0))
            playOneshot("limiter", in.inside ? 0.3 : 0.18);
        limiterCooldown_ = m.limiterRetrigger.value_or(0.9);
    }
}

void SoundBank::resync() {
    primed_ = false;
    rpmShotPrev_ = -1.0;
    const double now = graph_.now();
    for (const RpmShotPlaying& p : rpmShotsPlaying_) {
        if (p.voice->plays != p.play)
            continue;
        p.voice->gain->gain.setTarget(0.0f, now, 0.004);
        p.voice->source->stop(now + 0.02);
    }
    rpmShotsPlaying_.clear();
    upshiftTimer_ = 0.0;
    downshiftTimer_ = 0.0;
    liftTimer_ = 0.0;
    blipT_ = -1.0;
    cutT_ = HUGE_VAL;
    backfireArmed_ = false;
}

} // namespace lcd
