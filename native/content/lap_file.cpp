#include "content/lap_file.hpp"

#include "content/json_numbers.hpp"
#include "content/setup_share.hpp"
#include "content/whole_file.hpp"
#include "core/js_text.hpp"
#include "core/jsmath.hpp"

#include <nlohmann/json.hpp>
#include <unicode/locid.h>
#include <unicode/unistr.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <stdexcept>
#include <system_error>

namespace lcd {

namespace {

using Json = nlohmann::json;

constexpr std::array<std::string_view, 6> kCompounds{"supersoft", "soft",         "medium",
                                                     "hard",      "intermediate", "wet"};
constexpr std::array<std::string_view, 4> kDevices{"keyboard", "controller", "wheel", "touch"};
/// The most samples of a lap, as the web's boards take
constexpr std::size_t kMostSamples = 20000;
// ms
constexpr double kShortest = 20000.0;
constexpr double kLongest = 900000.0;

std::optional<Json> parsed(std::string_view text) {
    try {
        return Json::parse(jsonWithoutInfinities(std::string(text)));
    } catch (const Json::exception&) {
        return std::nullopt;
    }
}

const Json* member(const Json& object, const char* name) {
    const auto found = object.find(name);
    return found != object.end() ? &*found : nullptr;
}

std::optional<double> numberAt(const Json& object, const char* name) {
    const Json* value = member(object, name);
    if (value == nullptr || !value->is_number() || !std::isfinite(value->get<double>()))
        return std::nullopt;
    return value->get<double>();
}

std::optional<std::string> textAt(const Json& object, const char* name) {
    const Json* value = member(object, name);
    return value != nullptr && value->is_string() ? std::optional(value->get<std::string>()) : std::nullopt;
}

bool trueAt(const Json& object, const char* name) {
    const Json* value = member(object, name);
    return value != nullptr && value->is_boolean() && value->get<bool>();
}

/// One of `known`, else none
template <std::size_t N>
std::optional<std::string> wordAt(const Json& object, const char* name,
                                  const std::array<std::string_view, N>& known) {
    std::optional<std::string> value = textAt(object, name);
    return value && std::ranges::find(known, *value) != known.end() ? value : std::nullopt;
}

/// `parseLapConditions`
std::optional<LapConditions> conditionsOf(const Json& from) {
    if (!from.is_object())
        return std::nullopt;
    const auto assists = wordAt(from, "assists", kAssistOrder);
    const auto compound = wordAt(from, "compound", kCompounds);
    const auto surface = wordAt(from, "surface", std::array<std::string_view, 2>{"dry", "wet"});
    const auto realism = wordAt(from, "realism", kRealismOrder);
    const auto revision = numberAt(from, "physicsVersion");
    if (!assists || !compound || !surface || !realism || !revision || *revision != std::trunc(*revision) ||
        *revision < 1.0 || *revision > kMostLapRevision)
        return std::nullopt;
    LapConditions out;
    out.assists = *assists;
    out.compound = *compound;
    out.wet = *surface == "wet";
    out.realism = *realism;
    out.revision = static_cast<int>(*revision);
    out.input = wordAt(from, "input", kDevices).value_or("");
    out.fixedSetup = trueAt(from, "fixedSetup");
    if (const Json* damage = member(from, "damage"); damage != nullptr && damage->is_boolean())
        out.damage = damage->get<bool>();
    return out;
}

/// `cleanDriverName`: no control characters nor angle brackets, 16 characters at most
std::string cleanName(std::string_view raw) {
    std::u16string name = fromUtf8(raw);
    std::erase_if(name, [](char16_t c) { return c < 0x20 || c == 0x7f || c == u'<' || c == u'>'; });
    return toUtf8(trimmed(name).substr(0, 16));
}

/// Three capitals, or none
std::optional<std::string> codeOf(std::string_view raw) {
    icu::UnicodeString code =
        icu::UnicodeString::fromUTF8(icu::StringPiece(raw.data(), static_cast<int32_t>(raw.size())));
    code.toUpper(icu::Locale::getRoot());
    std::string out;
    code.toUTF8String(out);
    const bool fits =
        out.size() == 3 && std::ranges::all_of(out, [](char c) { return c >= 'A' && c <= 'Z'; });
    return fits ? std::optional(out) : std::nullopt;
}

/// How many samples at the start are of an out-lap: very old laps have it, and then jump back to the start of
/// the circuit (`outLapPrefixRows`)
std::size_t outLapSamples(const std::vector<double>& data) {
    constexpr double kFastest = 420.0;
    const std::size_t n = data.size() / kLapStride;
    for (std::size_t i = 1; i * 2 <= n; i++) {
        const double* now = &data[i * kLapStride];
        const double* before = now - kLapStride;
        const double dt = now[kLapTime] - before[kLapTime];
        if (dt < 0.02)
            continue;
        const double moved =
            js::hypot(now[kLapX] - before[kLapX], now[kLapY] - before[kLapY], now[kLapZ] - before[kLapZ]);
        if (moved / dt * 3.6 > kFastest && before[kLapPlace] - now[kLapPlace] > 1000.0)
            return i;
    }
    return 0;
}

std::string quoted(const std::string& text) {
    return Json(text).dump(-1, ' ', false, Json::error_handler_t::replace);
}

/// FNV-1a, as eight hexadecimal digits
std::string hashOf(std::string_view text) {
    std::uint32_t h = 0x811c9dc5u;
    for (const char c : text)
        h = (h ^ static_cast<unsigned char>(c)) * 0x01000193u;
    std::array<char, 9> out{};
    std::snprintf(out.data(), out.size(), "%08x", static_cast<unsigned>(h));
    return out.data();
}

/// A file's name for a key: what any system takes, and the key's hash, as two keys may read the same then
std::string fileName(const std::string& key) {
    std::string name;
    for (const char c : key) {
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                           c == '_' || c == '-';
        name += plain ? c : '.';
    }
    constexpr std::size_t kMost = 150;
    return name.substr(0, kMost) + "." + hashOf(key) + ".json";
}

std::string keyOf(const LapOwnerKey& car) {
    return car.trackId + "|" + car.vehicle + (car.modCar.empty() ? "" : "|" + car.modCar);
}

std::optional<LapRecording> lapIn(const std::filesystem::path& file) {
    const std::optional<std::string> text = contentsOf(file, kLapFileMost);
    return text ? readLap(*text) : std::nullopt;
}

/// What the web leaves of a name in a file's: anything else becomes a dash
std::string inFileName(std::string_view name) {
    std::string out;
    bool dashed = false;
    for (const char c : name) {
        const bool kept = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                          c == '_' || c == '-';
        if (kept)
            out += c;
        else if (!dashed)
            out += '-';
        dashed = !kept;
    }
    return out;
}

LapOwnerKey ownerOf(const LapRecording& lap) {
    return {lap.trackId, lap.vehicle, lapModCar(lap)};
}

} // namespace

std::optional<LapRecording> readLap(std::string_view json) {
    const std::optional<Json> given = parsed(json);
    if (!given || !given->is_object())
        return std::nullopt;
    const Json& from = *given;
    LapRecording out;
    if (numberAt(from, "version") != 1.0)
        return std::nullopt;
    const auto trackId = textAt(from, "trackId");
    auto vehicle = textAt(from, "vehicle");
    // The 2026 Prototype's name before it was given another
    if (vehicle == "vf26")
        vehicle = "lc26";
    const auto name = textAt(from, "driverName");
    const auto code = textAt(from, "driverCode");
    if (!trackId || fromUtf8(*trackId).size() > 64 || !vehicle || shareCar(*vehicle) == nullptr || !name ||
        !code)
        return std::nullopt;
    const auto driverCode = codeOf(*code);
    const auto time = numberAt(from, "lapTimeMs");
    const auto recordedAt = numberAt(from, "recordedAt");
    const auto sampleHz = numberAt(from, "sampleHz");
    if (!driverCode || !time || *time < kShortest || *time > kLongest || !recordedAt || !sampleHz ||
        *sampleHz < 1.0 || *sampleHz > 120.0)
        return std::nullopt;

    const auto numbers = [&from](const char* key) -> std::optional<std::vector<double>> {
        const Json* list = member(from, key);
        if (list == nullptr || !list->is_array() || list->size() > kMostSamples * kLapStride)
            return std::nullopt;
        std::vector<double> values;
        values.reserve(list->size());
        for (const Json& value : *list) {
            if (!value.is_number() || !std::isfinite(value.get<double>()))
                return std::nullopt;
            values.push_back(value.get<double>());
        }
        return values;
    };
    const auto sectors = numbers("sectorTimesMs");
    if (!sectors || sectors->size() != 3 || std::ranges::any_of(*sectors, [](double v) { return v <= 0.0; }))
        return std::nullopt;
    auto data = numbers("data");
    if (!data || data->size() % kLapStride != 0 || data->size() < 2 * kLapStride)
        return std::nullopt;
    for (std::size_t i = kLapStride; i < data->size(); i += kLapStride)
        if ((*data)[i] < (*data)[i - kLapStride])
            return std::nullopt;
    data->erase(data->begin(),
                data->begin() + static_cast<std::ptrdiff_t>(outLapSamples(*data) * kLapStride));
    if (data->size() < 2 * kLapStride || std::abs((*data)[data->size() - kLapStride] - *time / 1000.0) > 1.5)
        return std::nullopt;

    if (const Json* conditions = member(from, "conditions")) {
        out.conditions = conditionsOf(*conditions);
        if (!out.conditions)
            return std::nullopt;
    }
    out.trackId = *trackId;
    out.vehicle = *vehicle;
    out.driverName = cleanName(*name);
    out.driverCode = *driverCode;
    out.time = *time;
    std::ranges::copy(*sectors, out.sectors.begin());
    out.recordedAt = *recordedAt;
    out.sampleHz = *sampleHz;
    out.data = std::move(*data);
    if (const auto modCar = textAt(from, "modCar"); modCar && isLapModCar(*modCar))
        out.modCar = *modCar;
    out.mod = trueAt(from, "mod") || !out.modCar.empty();
    out.wallHit = trueAt(from, "wallHit");
    if (const auto shape = textAt(from, "trackGeometry");
        shape && shape->size() == 8 && shape->find_first_not_of("0123456789abcdef") == std::string::npos)
        out.geometry = *shape;
    if (const auto length = numberAt(from, "trackLengthM"); length && *length > 100.0 && *length < 100000.0)
        out.trackLength = length;
    if (const Json* sheet = member(from, "setup"))
        if (const auto setup = parseSharedSetup(fromUtf8(sheet->dump()));
            setup && setup->vehicle == out.vehicle)
            out.setup = sharedSetupJson(*setup);
    return out;
}

std::string lapText(const LapRecording& lap) {
    std::string out = "{\"version\":1,\"trackId\":" + quoted(lap.trackId) +
                      ",\"vehicle\":" + quoted(lap.vehicle) + ",\"driverName\":" + quoted(lap.driverName) +
                      ",\"driverCode\":" + quoted(lap.driverCode) + ",\"lapTimeMs\":" + js::text(lap.time) +
                      ",\"sectorTimesMs\":[" + js::text(lap.sectors[0]) + "," + js::text(lap.sectors[1]) +
                      "," + js::text(lap.sectors[2]) + "],\"recordedAt\":" + js::text(lap.recordedAt) +
                      ",\"sampleHz\":" + js::text(lap.sampleHz) + ",\"data\":[";
    for (std::size_t i = 0; i < lap.data.size(); i++) {
        if (i > 0)
            out += ',';
        out += js::text(lap.data[i]);
    }
    out += "]";
    if (lap.conditions) {
        const LapConditions& c = *lap.conditions;
        out += ",\"conditions\":{\"assists\":" + quoted(c.assists) + ",\"compound\":" + quoted(c.compound) +
               ",\"surface\":" + (c.wet ? "\"wet\"" : "\"dry\"") + ",\"realism\":" + quoted(c.realism) +
               ",\"physicsVersion\":" + std::to_string(c.revision);
        if (!c.input.empty())
            out += ",\"input\":" + quoted(c.input);
        if (c.fixedSetup)
            out += ",\"fixedSetup\":true";
        if (c.damage)
            out += *c.damage ? ",\"damage\":true" : ",\"damage\":false";
        out += "}";
    }
    if (lap.mod)
        out += ",\"mod\":true";
    if (!lap.modCar.empty())
        out += ",\"modCar\":" + quoted(lap.modCar);
    if (lap.wallHit)
        out += ",\"wallHit\":true";
    if (!lap.geometry.empty())
        out += ",\"trackGeometry\":" + quoted(lap.geometry);
    if (lap.trackLength)
        out += ",\"trackLengthM\":" + js::text(*lap.trackLength);
    if (!lap.setup.empty())
        out += ",\"setup\":" + lap.setup;
    return out + "}";
}

std::string lapModCar(const LapRecording& lap) {
    if (!lap.modCar.empty())
        return lap.modCar;
    // On a mod's circuit every lap is a mod's, so there it tells nothing of the car
    return lap.mod && !lap.trackId.starts_with("mod:") ? "mod:?" : "";
}

std::optional<CircuitBest> bestLapFor(const std::vector<BestLap>& laps, std::string_view trackId,
                                      std::string_view vehicle, std::string_view modCar, bool mods) {
    // Today's physics and the chosen car, today's and any, older and the chosen, older and any
    std::array<const BestLap*, 4> found{};
    for (const BestLap& lap : laps) {
        if (lap.car.trackId != trackId)
            continue;
        const std::size_t older = lap.revision == lapRevision(lap.car.vehicle) ? 0 : 2;
        const auto take = [&](const BestLap*& best) {
            if (best == nullptr || lap.time < best->time)
                best = &lap;
        };
        if (!vehicle.empty() && lap.car.vehicle == vehicle && lap.car.modCar == modCar)
            take(found[older]);
        if (mods || lap.car.modCar.empty())
            take(found[older + 1]);
    }
    for (std::size_t i = 0; i < found.size(); i++)
        if (found[i] != nullptr)
            return CircuitBest{.time = found[i]->time,
                               .vehicle = found[i]->car.vehicle,
                               .modCar = found[i]->car.modCar,
                               .chosenCar = i % 2 == 0,
                               .olderPhysics = i >= 2};
    return std::nullopt;
}

std::vector<CircuitBest> bestLapsByCar(const std::vector<BestLap>& laps, std::string_view trackId,
                                       bool mods) {
    std::vector<CircuitBest> out;
    for (const BestLap& lap : laps) {
        if (lap.car.trackId != trackId || (!mods && !lap.car.modCar.empty()))
            continue;
        const CircuitBest best{.time = lap.time,
                               .vehicle = lap.car.vehicle,
                               .modCar = lap.car.modCar,
                               .chosenCar = false,
                               .olderPhysics = lap.revision != lapRevision(lap.car.vehicle)};
        const auto known = std::ranges::find_if(
            out, [&](const CircuitBest& b) { return b.vehicle == best.vehicle && b.modCar == best.modCar; });
        if (known == out.end())
            out.push_back(best);
        else if ((known->olderPhysics && !best.olderPhysics) ||
                 (known->olderPhysics == best.olderPhysics && best.time < known->time))
            *known = best;
    }
    std::ranges::stable_sort(out, [](const CircuitBest& a, const CircuitBest& b) {
        return a.olderPhysics != b.olderPhysics ? b.olderPhysics : a.time < b.time;
    });
    return out;
}

std::vector<CircuitBest> bestLapsShown(const std::vector<BestLap>& laps, std::string_view trackId,
                                       std::string_view vehicle, std::string_view modCar) {
    constexpr std::size_t kMost = 4;
    std::vector<CircuitBest> all = bestLapsByCar(laps, trackId, true);
    const auto own = std::ranges::find_if(
        all, [&](const CircuitBest& b) { return b.vehicle == vehicle && b.modCar == modCar; });
    if (own != all.end()) {
        own->chosenCar = true;
        if (own - all.begin() >= static_cast<std::ptrdiff_t>(kMost))
            all[kMost - 1] = *own;
    }
    if (all.size() > kMost)
        all.resize(kMost);
    return all;
}

std::filesystem::path LapFiles::bestFile(const LapOwnerKey& car, const LapConditions& conditions) const {
    return folder_ / "best" / fileName(keyOf(car) + "|" + lapClass(conditions));
}

std::filesystem::path LapFiles::latestFile(const LapOwnerKey& car) const {
    return folder_ / "latest" / fileName(keyOf(car));
}

std::optional<LapRecording> readLapFile(const std::filesystem::path& file) {
    return lapIn(file);
}

std::string ghostFileName(const LapRecording& lap) {
    const auto total = static_cast<long long>(js::max(0.0, js::round(lap.time)));
    std::array<char, 40> time{};
    std::snprintf(time.data(), time.size(), "%lld.%02lld.%03lld", total / 60000, total % 60000 / 1000,
                  total % 1000);
    return "ghost-" + inFileName(lap.trackId) + "-" + inFileName(lap.vehicle) + "-" + time.data() + ".json";
}

std::filesystem::path writeGhostFile(const std::filesystem::path& folder, const LapRecording& lap) {
    std::filesystem::path file = folder / ghostFileName(lap);
    writeWhole(file, lapText(lap));
    return file;
}

std::vector<GhostFile> ghostFiles(const std::vector<std::filesystem::path>& folders,
                                  std::string_view trackId) {
    // A folder may be full of other things
    constexpr std::size_t kMost = 40;
    const std::string start = "ghost-" + inFileName(trackId) + "-";
    std::vector<std::pair<std::filesystem::file_time_type, GhostFile>> found;
    for (const std::filesystem::path& folder : folders) {
        std::error_code error;
        for (std::filesystem::directory_iterator at(folder, error), end; !error && at != end;
             at.increment(error)) {
            const std::string name = at->path().stem().string();
            std::error_code wrong;
            if (!name.starts_with(start) || at->path().extension() != ".json" || !at->is_regular_file(wrong))
                continue;
            found.emplace_back(at->last_write_time(wrong), GhostFile{at->path(), name.substr(start.size())});
        }
    }
    std::ranges::stable_sort(found, std::greater<>{}, [](const auto& f) { return f.first; });
    std::vector<GhostFile> out;
    for (auto& [when, file] : found)
        if (out.size() < kMost)
            out.push_back(std::move(file));
    return out;
}

std::optional<LapRecording> LapFiles::best(const LapOwnerKey& car, const LapConditions& conditions) const {
    std::optional<LapRecording> lap = lapIn(bestFile(car, conditions));
    const bool its = lap && (ownerOf(*lap) == car) && lap->conditions &&
                     lapClass(*lap->conditions) == lapClass(conditions);
    return its ? std::move(lap) : std::nullopt;
}

std::optional<LapRecording> LapFiles::latest(const LapOwnerKey& car) const {
    std::optional<LapRecording> lap = lapIn(latestFile(car));
    return lap && ownerOf(*lap) == car ? std::move(lap) : std::nullopt;
}

std::optional<LapRecording> LapFiles::carBest(const LapOwnerKey& car, const std::vector<BestLap>& all) const {
    const BestLap* fastest = nullptr;
    const auto today = [&](const BestLap& lap) { return lap.revision == lapRevision(car.vehicle); };
    for (const BestLap& lap : all)
        if (lap.car == car && (fastest == nullptr || (today(lap) && !today(*fastest)) ||
                               (today(lap) == today(*fastest) && lap.time < fastest->time)))
            fastest = &lap;
    if (fastest == nullptr)
        return std::nullopt;
    // The list doesn't say of which class it was
    LapConditions conditions;
    conditions.revision = static_cast<int>(fastest->revision);
    for (const std::string_view assists : kAssistOrder)
        for (const std::string_view realism : kRealismOrder)
            for (const bool wet : {false, true}) {
                conditions.assists = assists;
                conditions.realism = realism;
                conditions.wet = wet;
                if (auto lap = best(car, conditions); lap && lap->time == fastest->time)
                    return lap;
            }
    return std::nullopt;
}

bool LapFiles::keepBest(const LapRecording& lap) {
    const std::string text = lapText(lap);
    // What couldn't be read again isn't kept
    if (!lap.conditions || !readLap(text))
        return false;
    const LapOwnerKey car = ownerOf(lap);
    if (const auto before = best(car, *lap.conditions); before && before->time <= lap.time)
        return false;
    writeWhole(bestFile(car, *lap.conditions), text);
    return true;
}

void LapFiles::keepLatest(const LapRecording& lap) {
    const std::string text = lapText(lap);
    if (readLap(text))
        writeWhole(latestFile(ownerOf(lap)), text);
}

std::vector<BestLap> LapFiles::bests() const {
    const std::filesystem::path summaries = folder_ / "summaries.json";
    Json known = Json::object();
    if (const auto text = contentsOf(summaries, kLapFileMost))
        if (auto read = parsed(*text); read && read->is_object())
            known = std::move(*read);

    std::vector<BestLap> out;
    Json next = Json::object();
    std::error_code error;
    std::filesystem::directory_iterator files(folder_ / "best", error);
    for (; !error && files != std::filesystem::directory_iterator(); files.increment(error)) {
        const std::filesystem::path& file = files->path();
        if (file.extension() != ".json")
            continue;
        std::error_code gone;
        const auto size = std::filesystem::file_size(file, gone);
        const auto changed = std::filesystem::last_write_time(file, gone);
        if (gone)
            continue;
        const std::string name = file.filename().string();
        const std::string stamp =
            std::to_string(size) + "-" + std::to_string(changed.time_since_epoch().count());
        const Json* entry = member(known, name.c_str());
        BestLap lap;
        bool fits = false;
        if (entry != nullptr && entry->is_object() && textAt(*entry, "file") == stamp) {
            const auto trackId = textAt(*entry, "trackId");
            const auto vehicle = textAt(*entry, "vehicle");
            const auto time = numberAt(*entry, "lapTimeMs");
            fits = trackId && vehicle && time;
            if (fits)
                lap = {.car = {*trackId, *vehicle, textAt(*entry, "modCar").value_or("")},
                       .time = *time,
                       .revision = numberAt(*entry, "physicsVersion").value_or(0.0),
                       .recordedAt = numberAt(*entry, "recordedAt").value_or(0.0)};
        }
        if (!fits) {
            const std::optional<LapRecording> whole = lapIn(file);
            if (!whole)
                continue;
            lap = {.car = ownerOf(*whole),
                   .time = whole->time,
                   .revision = whole->conditions ? whole->conditions->revision : 0.0,
                   .recordedAt = whole->recordedAt};
        }
        next[name] = {{"file", stamp},
                      {"trackId", lap.car.trackId},
                      {"vehicle", lap.car.vehicle},
                      {"modCar", lap.car.modCar},
                      {"lapTimeMs", lap.time},
                      {"physicsVersion", lap.revision},
                      {"recordedAt", lap.recordedAt}};
        out.push_back(std::move(lap));
    }
    if (next != known) {
        try {
            writeWhole(summaries, next.dump(1) + "\n");
        } catch (const std::runtime_error&) {
            // Only slower the next time
        }
    }
    std::ranges::stable_sort(out, {}, &BestLap::time);
    return out;
}

} // namespace lcd
