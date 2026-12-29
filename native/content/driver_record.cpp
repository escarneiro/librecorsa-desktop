#include "content/driver_record.hpp"

#include "content/json_numbers.hpp"
#include "content/whole_file.hpp"
#include "core/js_text.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

namespace lcd {

namespace {

/// Keeps the names in the order they were written
using Json = nlohmann::ordered_json;

constexpr std::array<std::string_view, 3> kKinds{"ai_race", "open_race", "room_race"};
constexpr std::size_t kMostRead = 1024 * 1024;
/// Shorter than this is a menu opened over the car (s)
constexpr double kLeastDriven = 1.0;

Json parsed(std::string_view text) {
    try {
        return Json::parse(jsonWithoutInfinities(std::string(text)));
    } catch (const Json::exception&) {
        return {};
    }
}

const Json* member(const Json& object, const char* name) {
    const auto found = object.find(name);
    return found != object.end() ? &*found : nullptr;
}

std::optional<double> number(const Json* value) {
    if (value == nullptr || !value->is_number())
        return std::nullopt;
    return value->get<double>();
}

/// `count`: anything else than a number from 0 on is 0
double amount(const Json* value) {
    const std::optional<double> read = number(value);
    return read && *read >= 0.0 ? *read : 0.0;
}

std::optional<std::string> word(const Json* value) {
    return value != nullptr && value->is_string() ? std::optional(value->get<std::string>()) : std::nullopt;
}

bool yes(const Json* value) {
    return value != nullptr && value->is_boolean() && value->get<bool>();
}

std::optional<RaceRecord> raceOf(const Json& from) {
    if (!from.is_object())
        return std::nullopt;
    const auto id = word(member(from, "id"));
    const auto trackId = word(member(from, "trackId"));
    const auto carId = word(member(from, "carId"));
    const auto kind = word(member(from, "kind"));
    const auto at = number(member(from, "atMs"));
    const auto field = number(member(from, "fieldSize"));
    if (!id || !trackId || !carId || !kind || std::ranges::find(kKinds, *kind) == kKinds.end() || !at ||
        !field)
        return std::nullopt;
    return RaceRecord{.id = *id,
                      .at = *at,
                      .trackId = *trackId,
                      .carId = *carId,
                      .kind = *kind,
                      .grid = number(member(from, "grid")),
                      .finish = number(member(from, "finish")),
                      .field = *field,
                      .best = number(member(from, "bestLapMs")),
                      .time = number(member(from, "raceTimeS")),
                      .penalty = number(member(from, "penaltyS")).value_or(0.0),
                      .closed = yes(member(from, "final"))};
}

DriverStats::Times timesOf(const Json* from) {
    DriverStats::Times out;
    if (from == nullptr || !from->is_object())
        return out;
    for (const auto& [id, value] : from->items())
        if (const double seconds = amount(&value); seconds > 0.0)
            out.emplace_back(id, seconds);
    return out;
}

std::string quoted(const std::string& text) {
    return Json(text).dump(-1, ' ', false, Json::error_handler_t::replace);
}

std::string orNull(const std::optional<double>& value) {
    return value ? js::text(*value) : "null";
}

std::string textOf(const DriverStats::Times& times) {
    std::string out = "{";
    for (const auto& [id, seconds] : times)
        out += (out.size() > 1 ? "," : "") + quoted(id) + ":" + js::text(seconds);
    return out + "}";
}

void add(DriverStats::Times& times, const std::string& id, double seconds) {
    const auto known = std::ranges::find(times, id, [](const auto& t) { return t.first; });
    if (known != times.end())
        known->second += seconds;
    else
        times.emplace_back(id, seconds);
}

/// @param sign 1, or -1 to take it back
void count(DriverStats& stats, const DriverStats::Counted& race, double sign) {
    stats.races += sign;
    if (race.finish) {
        stats.finishes += sign;
        stats.finishSum += sign * *race.finish;
        if (*race.finish == 1.0)
            stats.wins += sign;
        if (*race.finish <= 3.0)
            stats.podiums += sign;
    }
    if (race.fastest)
        stats.fastestLaps += sign;
}

const RaceResult* playerIn(std::span<const RaceResult> results) {
    const auto mine = std::ranges::find_if(results, [](const RaceResult& r) { return r.player; });
    return mine != results.end() ? &*mine : nullptr;
}

} // namespace

std::vector<RaceRecord> readRaces(std::string_view json) {
    std::vector<RaceRecord> out;
    const Json list = parsed(json);
    if (!list.is_array())
        return out;
    for (const Json& one : list)
        if (auto race = raceOf(one); race && out.size() < kRacesKept)
            out.push_back(*std::move(race));
    return out;
}

std::string racesText(const std::vector<RaceRecord>& races) {
    std::string out = "[";
    for (const RaceRecord& r : races) {
        out += (out.size() > 1 ? "," : "");
        out += "{\"id\":" + quoted(r.id) + ",\"atMs\":" + js::text(r.at) +
               ",\"trackId\":" + quoted(r.trackId) + ",\"carId\":" + quoted(r.carId) +
               ",\"kind\":" + quoted(r.kind) + ",\"grid\":" + orNull(r.grid) +
               ",\"finish\":" + orNull(r.finish) + ",\"fieldSize\":" + js::text(r.field) +
               ",\"bestLapMs\":" + orNull(r.best) + ",\"raceTimeS\":" + orNull(r.time) +
               ",\"penaltyS\":" + js::text(r.penalty) + ",\"final\":" + (r.closed ? "true" : "false") + "}";
    }
    return out + "]";
}

void keepRace(std::vector<RaceRecord>& races, RaceRecord race) {
    const auto known = std::ranges::find(races, race.id, &RaceRecord::id);
    if (known != races.end()) {
        *known = std::move(race);
        return;
    }
    races.insert(races.begin(), std::move(race));
    if (races.size() > kRacesKept)
        races.resize(kRacesKept);
}

std::optional<RaceRecord> raceRecordOf(std::span<const RaceResult> results, bool closed) {
    const RaceResult* mine = playerIn(results);
    if (mine == nullptr)
        return std::nullopt;
    const bool finished = !mine->out && mine->time;
    RaceRecord out;
    out.grid = static_cast<double>(mine->grid + 1);
    if (finished) {
        out.finish = static_cast<double>(mine - results.data() + 1);
        out.time = mine->time;
    }
    out.field = static_cast<double>(results.size());
    out.best = mine->best;
    out.penalty = mine->penalty;
    out.closed = closed;
    return out;
}

bool playerHasFastest(std::span<const RaceResult> results) {
    const RaceResult* mine = playerIn(results);
    return mine != nullptr && mine->best && std::ranges::all_of(results, [&](const RaceResult& r) {
               return !r.best || *r.best >= *mine->best;
           });
}

std::optional<double> placesGained(const RaceRecord& race) {
    return race.grid && race.finish ? std::optional(*race.grid - *race.finish) : std::nullopt;
}

void DriverStats::addTime(double seconds, const std::string& carId, const std::string& trackId) {
    driven += seconds;
    add(cars, carId, seconds);
    add(tracks, trackId, seconds);
}

void DriverStats::addRace(const RaceRecord& race, bool fastest) {
    const auto before = std::ranges::find(counted, race.id, &Counted::id);
    if (before != counted.end())
        count(*this, *before, -1.0);
    const Counted now{.id = race.id, .finish = race.finish, .fastest = fastest};
    count(*this, now, 1.0);
    // Totals that were damaged may know less than the race took back
    for (double* total : {&races, &finishes, &wins, &podiums, &fastestLaps, &finishSum})
        *total = std::max(0.0, *total);
    std::erase_if(counted, [&](const Counted& c) { return c.id == race.id; });
    counted.insert(counted.begin(), now);
    if (counted.size() > kRacesKept)
        counted.resize(kRacesKept);
}

std::optional<double> DriverStats::averageFinish() const {
    return finishes > 0.0 ? std::optional(finishSum / finishes) : std::nullopt;
}

std::optional<DriverStats> readStats(std::string_view json) {
    const Json from = parsed(json);
    if (!from.is_object() || number(member(from, "version")) != 1.0)
        return std::nullopt;
    DriverStats out;
    out.driven = amount(member(from, "drivingS"));
    out.distance = amount(member(from, "distanceM"));
    out.races = amount(member(from, "races"));
    out.finishes = amount(member(from, "finishes"));
    out.wins = amount(member(from, "wins"));
    out.podiums = amount(member(from, "podiums"));
    out.fastestLaps = amount(member(from, "fastestLaps"));
    out.finishSum = amount(member(from, "finishSum"));
    out.cars = timesOf(member(from, "carS"));
    out.tracks = timesOf(member(from, "trackS"));
    if (const Json* counted = member(from, "counted"); counted != nullptr && counted->is_array())
        for (const Json& one : *counted) {
            const auto id = one.is_object() ? word(member(one, "id")) : std::nullopt;
            if (!id || out.counted.size() == kRacesKept)
                continue;
            std::optional<double> finish = number(member(one, "finish"));
            if (finish && !(*finish >= 1.0))
                finish.reset();
            out.counted.push_back({.id = *id, .finish = finish, .fastest = yes(member(one, "fastestLap"))});
        }
    return out;
}

std::string statsText(const DriverStats& s) {
    std::string out = "{\"version\":1,\"drivingS\":" + js::text(s.driven) +
                      ",\"distanceM\":" + js::text(s.distance) + ",\"races\":" + js::text(s.races) +
                      ",\"finishes\":" + js::text(s.finishes) + ",\"wins\":" + js::text(s.wins) +
                      ",\"podiums\":" + js::text(s.podiums) + ",\"fastestLaps\":" + js::text(s.fastestLaps) +
                      ",\"finishSum\":" + js::text(s.finishSum) + ",\"carS\":" + textOf(s.cars) +
                      ",\"trackS\":" + textOf(s.tracks) + ",\"counted\":[";
    for (std::size_t i = 0; i < s.counted.size(); i++) {
        const DriverStats::Counted& c = s.counted[i];
        out += (i > 0 ? "," : "");
        out += "{\"id\":" + quoted(c.id) + ",\"finish\":" + orNull(c.finish) +
               ",\"fastestLap\":" + (c.fastest ? "true" : "false") + "}";
    }
    return out + "]}";
}

DriverStats statsOf(const std::vector<RaceRecord>& races) {
    DriverStats out;
    for (const RaceRecord& race : races) {
        // The kept races don't say who had the fastest lap
        const DriverStats::Counted one{.id = race.id, .finish = race.finish, .fastest = false};
        count(out, one, 1.0);
        out.counted.push_back(one);
        if (race.time && *race.time > 0.0)
            out.addTime(*race.time, race.carId, race.trackId);
    }
    return out;
}

std::string mostDriven(const DriverStats::Times& times) {
    std::string out;
    double most = 0.0;
    for (const auto& [id, seconds] : times)
        if (seconds > most) {
            most = seconds;
            out = id;
        }
    return out;
}

DriverRecord::DriverRecord(const std::filesystem::path& folder)
    : racesFile_(folder / "races.json"), statsFile_(folder / "driver.json"),
      races_(readRaces(contentsOf(racesFile_, kMostRead).value_or(""))) {
    const std::optional<DriverStats> kept = readStats(contentsOf(statsFile_, kMostRead).value_or(""));
    stats_ = kept ? *kept : statsOf(races_);
}

void DriverRecord::drove(double seconds, const std::string& carId, const std::string& trackId) {
    if (!(seconds >= kLeastDriven))
        return;
    stats_.addTime(seconds, carId, trackId);
    statsChanged_ = true;
}

void DriverRecord::drove(double metres) {
    if (!(metres > 0.0))
        return;
    stats_.distance += metres;
    statsChanged_ = true;
}

void DriverRecord::raced(const RaceRecord& race, bool fastest) {
    keepRace(races_, race);
    stats_.addRace(race, fastest);
    racesChanged_ = statsChanged_ = true;
}

void DriverRecord::save() {
    if (std::exchange(racesChanged_, false))
        writeWhole(racesFile_, racesText(races_));
    if (std::exchange(statsChanged_, false))
        writeWhole(statsFile_, statsText(stats_));
}

} // namespace lcd
