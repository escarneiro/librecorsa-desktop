#include "net/messages.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "net/car_packet.hpp"
#include "net/checks.hpp"
#include "net/driver_code.hpp"
#include "sim/road_rubber.hpp"
#include "sim/weather.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

// Ported from the web version's src/lib/net/wire.ts (sanitizeControl and all it calls),
// src/lib/net/entry-list.ts (cleanNumber, cleanTeam) and src/lib/sim/weather.ts (sanitizeWeatherSync).
// Written in the order of its objects

namespace lcd::net {

namespace {

using js::Value;
using js::Writer;

constexpr std::size_t kMostListed = 32;
constexpr double kAnyClock = 1e15;
constexpr double kAnyRaceTime = 1e6;
constexpr double kAnyLap = 1e7;
constexpr int kUsualLimit = 80;
constexpr std::size_t kMostRejoinLaps = 500;
constexpr std::size_t kMostToServe = 20;
constexpr double kLongestStartCountdown = 60'000.0;

// ---- Words ----

template <class E, std::size_t N>
std::optional<E> worded(const std::array<std::string_view, N>& words, const Value& from,
                        std::string_view key) {
    if (const std::u16string* text = textAt(from, key))
        for (std::size_t i = 0; i < N; i++)
            if (js::sameText(*text, words[i]))
                return static_cast<E>(i);
    return std::nullopt;
}
template <class E, std::size_t N>
void word(Writer& w, std::string_view key, const std::array<std::string_view, N>& words, E value) {
    w.text(key, js::ascii(words.at(static_cast<std::size_t>(value))));
}

// ---- Values, those that aren't there left out ----

void put(Writer& w, std::string_view key, const std::string& text) {
    w.text(key, fromUtf8(text));
}
void put(Writer& w, std::string_view key, const std::optional<std::string>& text) {
    if (text)
        put(w, key, *text);
}
void put(Writer& w, std::string_view key, const std::optional<double>& number) {
    if (number)
        w.number(key, *number);
}
void put(Writer& w, std::string_view key, const std::optional<int>& number) {
    if (number)
        w.number(key, *number);
}
void put(Writer& w, std::string_view key, const std::optional<bool>& flag) {
    if (flag)
        w.flag(key, *flag);
}
/// Only when it is so
void putIf(Writer& w, std::string_view key, bool flag) {
    if (flag)
        w.flag(key, true);
}
void putOrNull(Writer& w, std::string_view key, const std::optional<double>& number) {
    if (number)
        w.number(key, *number);
    else
        w.null(key);
}

bool isWhole(double x) {
    return std::floor(x) == x;
}
std::optional<int> wholeAt(const Value& from, std::string_view key, double low, double high) {
    const std::optional<double> v = numberAt(from, key, low, high);
    return v && isWhole(*v) ? std::optional(static_cast<int>(*v)) : std::nullopt;
}
std::optional<int> roundedAt(const Value& from, std::string_view key, double low, double high) {
    const std::optional<double> v = numberAt(from, key, low, high);
    return v ? std::optional(static_cast<int>(js::round(*v))) : std::nullopt;
}
/// A number of any size, held within
std::optional<double> heldAt(const Value& from, std::string_view key, double low, double high) {
    const Value* v = from.at(key);
    return v != nullptr && v->isFinite() ? std::optional(js::max(low, js::min(high, v->number)))
                                         : std::nullopt;
}
std::optional<std::string> peerAt(const Value& from, std::string_view key) {
    const std::u16string* text = textAt(from, key);
    if (text == nullptr)
        return std::nullopt;
    std::string peer = toUtf8(*text);
    return isPeerId(peer) ? std::optional(std::move(peer)) : std::nullopt;
}
std::optional<bool> flagAt(const Value& from, std::string_view key) {
    const Value* v = from.at(key);
    return v != nullptr && v->type == Value::Type::Bool ? std::optional(v->flag) : std::nullopt;
}
bool isObject(const Value& v) {
    return v.isRecord() || v.type == Value::Type::Array;
}
std::optional<int> versionAt(const Value& from, std::string_view key) {
    return wholeAt(from, key, 0.0, 1e6);
}
/// Any text there is, without what can't be shown, else the usual one
std::string shownAt(const Value& from, std::string_view key, std::size_t most, std::string_view usual) {
    const std::u16string* text = textAt(from, key);
    return text != nullptr ? shown(*text, most) : std::string(usual);
}
std::optional<std::string> plainAt(const Value& from, std::string_view key) {
    const std::u16string* text = textAt(from, key);
    return text != nullptr ? std::optional(toUtf8(*text)) : std::nullopt;
}

/// The web's RISE circuit, where a message names none
constexpr std::string_view kUsualTrack = "rwanda_official_short";

/// "bot_" and 1 to 8 letters and digits
bool isGoodComputerId(std::string_view peer) {
    if (!isComputerId(peer) || peer.size() < 5 || peer.size() > 12)
        return false;
    return std::ranges::all_of(peer.substr(4), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    });
}

// ---- Settings ----

std::optional<double> paceAt(const Value& from) {
    const std::optional<double> v = numberAt(from, "timeScale", 0.0, 120.0);
    return v ? std::optional(js::round(*v)) : std::nullopt;
}
std::optional<int> qualifyingMinutesAt(const Value& from, std::string_view key) {
    const std::optional<int> v = wholeAt(from, key, 0.0, 10.0);
    return v && (*v == 0 || *v == 3 || *v == 5 || *v == 10) ? v : std::nullopt;
}
std::optional<int> raceMinutesAt(const Value& from) {
    return wholeAt(from, "raceMinutes", 5.0, 90.0);
}

std::optional<RoomRules> rulesOf(const Value* from) {
    if (from == nullptr)
        return std::nullopt;
    RoomRules out;
    out.preset = oneOf(kRuleWords, textAt(*from, "preset")).value_or("classic");
    const std::u16string* limits = textAt(*from, "trackLimits");
    out.trackLimits = limits == nullptr || *limits != u"off";
    out.penalties = flagAt(*from, "penalties").value_or(true);
    out.damage = oneOf(kDamageWords, textAt(*from, "damage")).value_or("off");
    out.stewards = trueAt(*from, "stewards");
    out.racingLine = worded<LineRule>(kLineWords, *from, "racingLine");
    out.pitStops = wholeAt(*from, "pitStops", 1.0, 2.0).value_or(0);
    return out;
}
void put(Writer& w, const std::optional<RoomRules>& rules) {
    if (!rules)
        return;
    w.inside("rules");
    put(w, "preset", rules->preset);
    w.text("trackLimits", rules->trackLimits ? u"auto" : u"off");
    w.flag("penalties", rules->penalties);
    put(w, "damage", rules->damage);
    w.flag("stewards", rules->stewards);
    if (rules->racingLine)
        word(w, "racingLine", kLineWords, *rules->racingLine);
    if (rules->pitStops != 0)
        w.number("pitStops", rules->pitStops);
    w.close();
}

/// Letters, digits, "_" and "-", the first no sign: "somebody.something"
bool isPackageId(std::string_view id) {
    const std::size_t dot = id.find('.');
    if (dot == std::string_view::npos)
        return false;
    const auto part = [](std::string_view text, std::size_t most) {
        const auto plain = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
        return !text.empty() && text.size() <= most && plain(text.front()) &&
               std::ranges::all_of(text, [&](char c) { return plain(c) || c == '_' || c == '-'; });
    };
    return part(id.substr(0, dot), 16) && part(id.substr(dot + 1), 24);
}

std::optional<ModReference> modOf(const Value* from) {
    if (from == nullptr)
        return std::nullopt;
    const std::optional<std::string> package = plainAt(*from, "packageId");
    const std::optional<std::string> hash = plainAt(*from, "hash");
    if (!package || !isPackageId(*package) || !hash || hash->size() != 64 ||
        !std::ranges::all_of(*hash, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }))
        return std::nullopt;
    return ModReference{*package, shownAt(*from, "name", 80, *package), shownAt(*from, "version", 32, ""),
                        *hash};
}

RoomSettings settingsOf(const Value& from, std::optional<RoomKind> kind) {
    const bool open = kind == RoomKind::Public;
    RoomSettings out;
    out.track = shownAt(from, "trackId", 64, kUsualTrack);
    out.laps = roundedAt(from, "laps", 1.0, kMostLaps).value_or(5);
    out.collisions = worded<Collisions>(kCollisionWords, from, "collisions").value_or(Collisions::On);
    out.carClass = oneOf(kClassWords, textAt(from, "carClass")).value_or("any");
    out.vehicle = vehicleAt(from, "vehicle");
    out.weather = oneOf(kWeatherNames, textAt(from, "weather"));
    out.timeOfDay = oneOf(kDayWords, textAt(from, "timeOfDay"));
    out.timePace = paceAt(from);
    out.start = worded<StartKind>(kStartWords, from, "startType");
    out.manualStart = flagAt(from, "manualStart");
    out.grid = worded<GridOrder>(kGridWords, from, "gridOrder");
    out.rules = rulesOf(objectAt(from, "rules"));
    if (open) {
        // An open race leaves the line to each player, has no pit crew, no qualifying and no computer drivers
        if (out.rules) {
            out.rules->racingLine.reset();
            out.rules->pitStops = 0;
        }
        out.qualifyingMinutes = 0;
    } else {
        out.qualifyingMinutes = qualifyingMinutesAt(from, "qualifyingMinutes");
        if (const std::optional<double> v = numberAt(from, "aiDrivers", -1e3, 1e3))
            out.computerDrivers = static_cast<int>(js::max(0.0, js::min(kMostRoomDrivers, std::floor(*v))));
        if (const std::optional<double> v = numberAt(from, "aiSkill", -1e3, 1e3))
            out.computerSkill = static_cast<int>(js::round(js::max(0.0, js::min(100.0, *v))));
        if (const std::optional<int> v = wholeAt(from, "watchDelayS", 15.0, 60.0);
            v && (*v == 15 || *v == 30 || *v == 60))
            out.watchDelay = v;
        out.raceMinutes = raceMinutesAt(from);
    }
    // Only the package this circuit comes from: settings are merged, and one may be left of the circuit
    // before
    out.trackMod = modOf(objectAt(from, "trackMod"));
    if (out.trackMod && !out.track.starts_with("mod:" + out.trackMod->package + "/"))
        out.trackMod.reset();
    return out;
}

void put(Writer& w, const RoomSettings& s) {
    put(w, "trackId", s.track);
    w.number("laps", s.laps);
    word(w, "collisions", kCollisionWords, s.collisions);
    put(w, "carClass", s.carClass);
    put(w, "vehicle", s.vehicle);
    put(w, "weather", s.weather);
    put(w, "timeOfDay", s.timeOfDay);
    put(w, "timeScale", s.timePace);
    if (s.start)
        word(w, "startType", kStartWords, *s.start);
    put(w, "manualStart", s.manualStart);
    if (s.grid)
        word(w, "gridOrder", kGridWords, *s.grid);
    put(w, s.rules);
    put(w, "qualifyingMinutes", s.qualifyingMinutes);
    put(w, "aiDrivers", s.computerDrivers);
    put(w, "aiSkill", s.computerSkill);
    put(w, "watchDelayS", s.watchDelay);
    put(w, "raceMinutes", s.raceMinutes);
    if (s.trackMod) {
        w.inside("trackMod");
        put(w, "packageId", s.trackMod->package);
        put(w, "name", s.trackMod->name);
        put(w, "version", s.trackMod->version);
        put(w, "hash", s.trackMod->hash);
        w.close();
    }
}

// ---- Qualifying, the start ----

std::optional<std::vector<QualifyingTime>> timesOf(const Value* from) {
    if (from == nullptr)
        return std::nullopt;
    std::vector<QualifyingTime> out;
    for (std::size_t i = 0; i < from->items.size() && i < kMostListed; i++) {
        const std::optional<std::string> peer = cutTextAt(from->items[i], "peer", 64);
        if (peer && !peer->empty())
            out.push_back({*peer, numberAt(from->items[i], "ms", kLeastQualifyingLap, kAnyLap)});
    }
    return out;
}
void put(Writer& w, std::string_view key, const std::optional<std::vector<QualifyingTime>>& times) {
    if (!times)
        return;
    w.list(key);
    for (const QualifyingTime& time : *times) {
        w.item();
        put(w, "peer", time.peer);
        putOrNull(w, "ms", time.lap);
        w.close();
    }
    w.endList();
}

std::optional<RoomSession> sessionOf(const Value* from) {
    if (from == nullptr)
        return std::nullopt;
    const std::optional<RoomPhase> phase = worded<RoomPhase>(kPhaseWords, *from, "phase");
    const std::optional<std::string> id = cutTextAt(*from, "id", 32);
    if (!phase || !id)
        return std::nullopt;
    return RoomSession{*phase, *id, qualifyingMinutesAt(*from, "minutes"),
                       numberAt(*from, "endsAtHostMs", -kAnyClock, kAnyClock),
                       timesOf(listAt(*from, "times"))};
}

std::vector<std::string> peersOf(const Value* from) {
    std::vector<std::string> out;
    if (from == nullptr)
        return out;
    for (std::size_t i = 0; i < from->items.size() && i < kMostListed; i++) {
        const Value& v = from->items[i];
        if (v.type != Value::Type::String)
            continue;
        std::string peer = toUtf8(v.text);
        if (isPeerId(peer) && !holds(out, peer))
            out.push_back(std::move(peer));
    }
    return out;
}
void put(Writer& w, std::string_view key, const std::vector<std::string>& texts) {
    w.list(key);
    for (const std::string& text : texts)
        w.item(fromUtf8(text));
    w.endList();
}

std::optional<RaceStart> startOf(const Value* from) {
    if (from == nullptr)
        return std::nullopt;
    const std::optional<double> lights = numberAt(*from, "lightsStartHostMs", -kAnyClock, kAnyClock);
    const std::optional<double> hold = numberAt(*from, "holdMs", 0.0, 5000.0);
    const std::optional<int> laps = roundedAt(*from, "laps", 1.0, kMostLaps);
    const std::optional<std::string> id = cutTextAt(*from, "id", 32);
    const Value* grid = listAt(*from, "grid");
    if (!id || !lights || !hold || !laps || grid == nullptr)
        return std::nullopt;
    RaceStart out;
    out.id = *id;
    out.lightsAt = *lights;
    out.hold = *hold;
    out.laps = *laps;
    out.collisions = worded<Collisions>(kCollisionWords, *from, "collisions").value_or(Collisions::On);
    out.carClass = oneOf(kClassWords, textAt(*from, "carClass")).value_or("any");
    out.track = shownAt(*from, "trackId", 64, kUsualTrack);
    std::size_t taken = 0;
    int computers = 0;
    for (const Value& v : grid->items) {
        if (v.type != Value::Type::String)
            continue;
        if (taken++ == kMostListed)
            break;
        std::string peer = toUtf8(std::u16string_view(v.text).substr(0, 64));
        if (!isComputerId(peer) || (isGoodComputerId(peer) && ++computers <= kMostRoomDrivers))
            out.grid.push_back(std::move(peer));
    }
    out.vehicle = vehicleAt(*from, "vehicle");
    out.weather = oneOf(kWeatherNames, textAt(*from, "weather"));
    out.timeOfDay = oneOf(kDayWords, textAt(*from, "timeOfDay"));
    out.timePace = paceAt(*from);
    out.start = worded<StartKind>(kStartWords, *from, "startType");
    out.manualStart = flagAt(*from, "manualStart");
    out.gridOrder = worded<GridOrder>(kGridWords, *from, "gridOrder");
    out.rules = rulesOf(objectAt(*from, "rules"));
    out.qualifying = timesOf(listAt(*from, "qualifying"));
    out.raceMinutes = raceMinutesAt(*from);
    out.ghosted = peersOf(listAt(*from, "ghostedPeers"));
    for (const std::string& peer : peersOf(listAt(*from, "probationPeers")))
        if (holds(out.ghosted, peer))
            out.onProbation.push_back(peer);
    return out;
}
void put(Writer& w, const RaceStart& s) {
    put(w, "id", s.id);
    w.number("lightsStartHostMs", s.lightsAt);
    w.number("holdMs", s.hold);
    w.number("laps", s.laps);
    word(w, "collisions", kCollisionWords, s.collisions);
    put(w, "carClass", s.carClass);
    put(w, "trackId", s.track);
    put(w, "grid", s.grid);
    put(w, "vehicle", s.vehicle);
    put(w, "weather", s.weather);
    put(w, "timeOfDay", s.timeOfDay);
    put(w, "timeScale", s.timePace);
    if (s.start)
        word(w, "startType", kStartWords, *s.start);
    put(w, "manualStart", s.manualStart);
    if (s.gridOrder)
        word(w, "gridOrder", kGridWords, *s.gridOrder);
    put(w, s.rules);
    put(w, "qualifying", s.qualifying);
    put(w, "raceMinutes", s.raceMinutes);
    if (!s.ghosted.empty())
        put(w, "ghostedPeers", s.ghosted);
    if (!s.onProbation.empty())
        put(w, "probationPeers", s.onProbation);
}

// ---- The weather ----

std::optional<ForecastNode> nodeOf(const Value& from) {
    if (!isObject(from))
        return std::nullopt;
    ForecastNode out;
    if (const auto sky = oneOf(
            [] {
                std::array<std::string_view, kSkyCovers.size()> ids{};
                for (std::size_t i = 0; i < ids.size(); i++)
                    ids[i] = kSkyCovers[i].id;
                return ids;
            }(),
            textAt(from, "sky")))
        out.sky = skyCoverOf(*sky).value_or(0);
    const SkyCover& usual = kSkyCovers[out.sky];
    const auto rounded = [&](std::string_view key, double otherwise) {
        const Value* v = from.at(key);
        return v != nullptr && v->isFinite() ? js::min(100.0, js::max(0.0, js::round(v->number))) : otherwise;
    };
    out.rainChance = rounded("rainChance", usual.rainChance);
    out.air = heldAt(from, "temperatureC", -5.0, 50.0).value_or(27.0);
    out.humidity = rounded("humidityPct", usual.humidity);
    out.wind = heldAt(from, "windSpeedKmh", 0.0, 100.0).value_or(10.0);
    if (const Value* v = from.at("windDirectionOctant"); v != nullptr && v->isFinite())
        out.windFrom = static_cast<int>(std::fmod(std::fmod(js::round(v->number), 8.0) + 8.0, 8.0));
    return out;
}

std::optional<RoomWeather> weatherOf(const Value* from) {
    if (from == nullptr)
        return std::nullopt;
    const std::optional<double> hour = heldAt(*from, "clockH", 0.0, 24.0);
    const std::optional<double> seconds = heldAt(*from, "weatherS", 0.0, 1e7);
    const std::optional<double> cloud = heldAt(*from, "cloud", 0.0, 1.0);
    const std::optional<double> rain = heldAt(*from, "rain", 0.0, 1.0);
    const std::optional<double> water = heldAt(*from, "waterMm", 0.0, 10.0);
    const std::optional<double> road = heldAt(*from, "trackTempC", -20.0, 80.0);
    if (!hour || !seconds || !cloud || !rain || !water || !road)
        return std::nullopt;
    RoomWeather out;
    out.hour = *hour;
    out.seconds = *seconds;
    out.cloud = *cloud;
    out.rain = *rain;
    out.water = *water;
    out.trackTemperature = *road;
    if (const Value* c = objectAt(*from, "conditions")) {
        out.weather = oneOf(kWeatherNames, textAt(*c, "weather")).value_or(out.weather);
        out.timeOfDay = oneOf(kDayWords, textAt(*c, "timeOfDay")).value_or(out.timeOfDay);
        out.timePace = heldAt(*c, "timeScale", 0.0, 120.0).value_or(out.timePace);
        if (const std::optional<double> seed = heldAt(*c, "seed", 0.0, 1e6))
            out.seed = js::round(*seed);
        if (const Value* nodes = listAt(*c, "weatherNodes");
            nodes != nullptr && nodes->items.size() >= 2 && nodes->items.size() <= kMostForecastNodes) {
            for (const Value& node : nodes->items)
                if (const std::optional<ForecastNode> good = nodeOf(node))
                    out.forecast.push_back(*good);
            if (out.forecast.size() < 2)
                out.forecast.clear();
        }
        out.forecastSeconds = heldAt(*c, "weatherDurationS", 300.0, 86'400.0);
        if (const std::u16string* rubber = textAt(*c, "surfacePreset"))
            for (const RubberStart& start : kRubberStarts)
                if (js::sameText(*rubber, start.id))
                    out.rubber = std::string(start.id);
        if (const std::optional<double> pace = numberAt(*c, "surfaceTimeScale", 0.0, 5.0);
            pace && holds(std::array{0.0, 0.5, 1.0, 2.0, 5.0}, *pace))
            out.rubberPace = pace;
    }
    if (const Value* line = listAt(*from, "lineWater"); line != nullptr &&
                                                        line->items.size() == Weather::kParts &&
                                                        std::ranges::all_of(line->items, &Value::isFinite))
        for (const Value& v : line->items)
            out.lineWater.push_back(js::min(1.0, js::max(0.0, v.number)));
    return out;
}
void put(Writer& w, const RoomWeather& weather) {
    w.inside("weather");
    w.inside("conditions");
    put(w, "weather", weather.weather);
    put(w, "timeOfDay", weather.timeOfDay);
    w.number("timeScale", weather.timePace);
    w.number("seed", weather.seed);
    if (!weather.forecast.empty()) {
        w.list("weatherNodes");
        for (const ForecastNode& node : weather.forecast) {
            w.item();
            w.text("sky", js::ascii(kSkyCovers[node.sky].id));
            w.number("rainChance", node.rainChance);
            w.number("temperatureC", node.air);
            w.number("humidityPct", node.humidity);
            w.number("windSpeedKmh", node.wind);
            w.number("windDirectionOctant", node.windFrom);
            w.close();
        }
        w.endList();
    }
    put(w, "weatherDurationS", weather.forecastSeconds);
    put(w, "surfacePreset", weather.rubber);
    put(w, "surfaceTimeScale", weather.rubberPace);
    w.close();
    w.number("clockH", weather.hour);
    w.number("weatherS", weather.seconds);
    w.number("cloud", weather.cloud);
    w.number("rain", weather.rain);
    w.number("waterMm", weather.water);
    w.number("trackTempC", weather.trackTemperature);
    if (!weather.lineWater.empty()) {
        w.list("lineWater");
        for (const double v : weather.lineWater)
            w.item(v);
        w.endList();
    }
    w.close();
}

// ---- The lobby ----

std::optional<RoomPlayer> playerOf(const Value& from) {
    const std::optional<std::string> peer = cutTextAt(from, "peerId", 64);
    if (!peer)
        return std::nullopt;
    RoomPlayer out;
    out.peer = *peer;
    out.name = shownAt(from, "name", 16, "Driver");
    out.code = driverCode(plainAt(from, "code"), out.name, *peer);
    out.colour = colour(textAt(from, "color"));
    out.vehicle = vehicleAt(from, "vehicle");
    out.track = cutTextAt(from, "trackId", 64);
    out.ready = trueAt(from, "ready");
    out.host = trueAt(from, "isHost");
    if (const std::optional<double> rating = numberAt(from, "sr", 0.0, 100.0))
        out.safetyRating = js::round(*rating * 10.0) / 10.0;
    out.spectator = trueAt(from, "spectator");
    out.director = trueAt(from, "director");
    if (const Value* number = from.at("number")) {
        if (number->type == Value::Type::String)
            out.number = carNumber(toUtf8(number->text));
        else if (number->type == Value::Type::Number)
            out.number = carNumber(js::text(number->number));
    }
    if (const std::optional<std::string> team = plainAt(from, "team"))
        out.team = teamName(*team);
    return out;
}

std::vector<RoomDriver> computerDriversOf(const Value* from) {
    std::vector<RoomDriver> out;
    if (from == nullptr)
        return out;
    for (std::size_t i = 0;
         i < from->items.size() && i < kMostRoomDrivers + 6U && out.size() < kMostRoomDrivers; i++) {
        const Value& v = from->items[i];
        const std::optional<std::string> id = plainAt(v, "id");
        if (!id || !isGoodComputerId(*id) || holds(out, *id, &RoomDriver::id))
            continue;
        RoomDriver one;
        one.id = *id;
        one.name = shownAt(v, "name", 16, "AI");
        one.code = driverCode(plainAt(v, "code"), one.name, *id);
        one.colour = colour(textAt(v, "color"));
        one.vehicle = vehicleAt(v, "vehicle");
        one.livery = liveryAt(v, "liveryId");
        one.out = trueAt(v, "out");
        out.push_back(std::move(one));
    }
    return out;
}

std::optional<RaceFlagShown> flagShownOf(const Value* from) {
    if (from == nullptr)
        return std::nullopt;
    const std::optional<std::string> race = cutTextAt(*from, "id", 32);
    const std::optional<RaceFlagKind> kind = worded<RaceFlagKind>(kRaceFlagWords, *from, "kind");
    const std::optional<int> number = roundedAt(*from, "n", 1.0, 1e4);
    const std::optional<double> at = numberAt(*from, "atS", -60.0, kAnyRaceTime);
    if (!race || !kind || !number || !at)
        return std::nullopt;
    RaceFlagShown out;
    out.race = *race;
    out.kind = *kind;
    out.number = *number;
    out.at = *at;
    if (*kind == RaceFlagKind::FullCourseYellow)
        out.limitKmh =
            static_cast<int>(js::round(heldAt(*from, "limitKmh", 30.0, 200.0).value_or(kUsualLimit)));
    if (*kind == RaceFlagKind::Chequered)
        out.laps = roundedAt(*from, "laps", 1.0, 999.0);
    if (*kind == RaceFlagKind::FullCourseYellow || *kind == RaceFlagKind::VirtualSafetyCar ||
        *kind == RaceFlagKind::Red)
        out.greenAt = numberAt(*from, "greenAtS", -60.0, kAnyRaceTime);
    return out;
}

/// The drivers' three letters, none twice: the players' first, then the computer's
void giveOwnCodes(Lobby& lobby) {
    std::vector<CodeEntry> all;
    for (const RoomPlayer& p : lobby.players)
        all.push_back({p.peer, p.code, p.name});
    const auto codeOf = [](const auto& codes, const std::string& id) {
        return std::ranges::find(codes, id, &std::pair<std::string, std::string>::first)->second;
    };
    const auto players = ownCodes(all);
    for (RoomPlayer& p : lobby.players)
        p.code = codeOf(players, p.peer);
    if (lobby.computerDrivers.empty())
        return;
    all.clear();
    for (const RoomPlayer& p : lobby.players)
        all.push_back({p.peer, p.code, p.name});
    for (const RoomDriver& d : lobby.computerDrivers)
        all.push_back({d.id, d.code, d.name});
    const auto everybody = ownCodes(all);
    for (RoomDriver& d : lobby.computerDrivers)
        d.code = codeOf(everybody, d.id);
}

std::optional<Lobby> lobbyOf(const Value* from) {
    if (from == nullptr)
        return std::nullopt;
    const std::optional<std::string> host = cutTextAt(*from, "hostId", 64);
    const Value* players = listAt(*from, "players");
    if (!host || players == nullptr)
        return std::nullopt;
    Lobby out;
    out.host = *host;
    out.kind = worded<RoomKind>(kRoomKindWords, *from, "roomKind");
    const bool open = out.kind == RoomKind::Public;
    out.weather = weatherOf(objectAt(*from, "weather"));
    out.protocol = versionAt(*from, "proto");
    out.physics = versionAt(*from, "sim");
    static const Value none = js::object();
    const Value* settings = objectAt(*from, "settings");
    out.settings = settingsOf(settings != nullptr ? *settings : none, out.kind);
    for (std::size_t i = 0; i < players->items.size() && i < kMostListed; i++)
        if (std::optional<RoomPlayer> player = playerOf(players->items[i]))
            out.players.push_back(std::move(*player));
    out.race = startOf(objectAt(*from, "race"));
    out.session = sessionOf(objectAt(*from, "session"));
    out.split = roundedAt(*from, "split", 1.0, 99.0);
    out.seats = roundedAt(*from, "seats", 1.0, 64.0);
    if (!open) {
        out.flag = flagShownOf(objectAt(*from, "raceFlag"));
        if (const std::optional<double> in = numberAt(*from, "startingInMs", 0.0, 1e12))
            out.startingIn = js::round(js::min(kLongestStartCountdown, *in));
        out.computerDrivers = computerDriversOf(listAt(*from, "ai"));
    }
    giveOwnCodes(out);
    return out;
}

void put(Writer& w, const Lobby& l) {
    put(w, "hostId", l.host);
    if (l.weather)
        put(w, *l.weather);
    put(w, "proto", l.protocol);
    put(w, "sim", l.physics);
    w.inside("settings");
    put(w, l.settings);
    w.close();
    w.list("players");
    for (const RoomPlayer& p : l.players) {
        w.item();
        put(w, "peerId", p.peer);
        put(w, "name", p.name);
        put(w, "code", p.code);
        put(w, "color", p.colour);
        put(w, "vehicle", p.vehicle);
        put(w, "trackId", p.track);
        w.flag("ready", p.ready);
        w.flag("isHost", p.host);
        put(w, "sr", p.safetyRating);
        putIf(w, "spectator", p.spectator);
        putIf(w, "director", p.director);
        put(w, "number", p.number);
        put(w, "team", p.team);
        w.close();
    }
    w.endList();
    if (l.race) {
        w.inside("race");
        put(w, *l.race);
        w.close();
    } else {
        w.null("race");
    }
    if (l.kind)
        word(w, "roomKind", kRoomKindWords, *l.kind);
    if (l.session) {
        w.inside("session");
        word(w, "phase", kPhaseWords, l.session->phase);
        put(w, "id", l.session->id);
        put(w, "minutes", l.session->minutes);
        put(w, "endsAtHostMs", l.session->endsAt);
        put(w, "times", l.session->times);
        w.close();
    }
    put(w, "split", l.split);
    put(w, "seats", l.seats);
    if (l.flag) {
        w.inside("raceFlag");
        put(w, "id", l.flag->race);
        word(w, "kind", kRaceFlagWords, l.flag->kind);
        w.number("n", l.flag->number);
        w.number("atS", l.flag->at);
        put(w, "limitKmh", l.flag->limitKmh);
        put(w, "laps", l.flag->laps);
        put(w, "greenAtS", l.flag->greenAt);
        w.close();
    }
    put(w, "startingInMs", l.startingIn);
    if (!l.computerDrivers.empty()) {
        w.list("ai");
        for (const RoomDriver& d : l.computerDrivers) {
            w.item();
            put(w, "id", d.id);
            put(w, "name", d.name);
            put(w, "code", d.code);
            put(w, "color", d.colour);
            put(w, "vehicle", d.vehicle);
            put(w, "liveryId", d.livery);
            putIf(w, "out", d.out);
            w.close();
        }
        w.endList();
    }
}

// ---- Results and race control ----

std::optional<ResultRow> rowOf(const Value& from) {
    const std::optional<std::string> peer = peerAt(from, "peer");
    const std::optional<int> position = wholeAt(from, "position", 1.0, 64.0);
    const std::optional<int> grid = wholeAt(from, "grid", 1.0, 64.0);
    const std::optional<int> laps = countAt(from, "laps");
    if (!peer || !position || !grid || !laps)
        return std::nullopt;
    const bool disqualified = trueAt(from, "dq");
    return ResultRow{*peer,
                     *position,
                     numberAt(from, "timeS", 0.001, kAnyRaceTime),
                     numberAt(from, "penaltyS", 0.0, 600.0).value_or(0.0),
                     *laps,
                     numberAt(from, "bestLapMs", 1.0, kAnyLap),
                     trueAt(from, "dnf") || disqualified,
                     disqualified,
                     *grid};
}

std::optional<Call> callOf(const Value* from) {
    if (from == nullptr)
        return std::nullopt;
    const std::optional<int> number = wholeAt(*from, "n", 1.0, 1e6);
    const std::optional<double> at = numberAt(*from, "atS", -60.0, kAnyRaceTime);
    const std::optional<std::string> peer = peerAt(*from, "peer");
    const std::optional<CallKind> kind = worded<CallKind>(kCallWords, *from, "kind");
    const std::optional<CallReason> reason = worded<CallReason>(kReasonWords, *from, "reason");
    if (!number || !at || !peer || !kind || !reason)
        return std::nullopt;
    Call out;
    out.number = *number;
    out.kind = *kind;
    out.reason = *reason;
    out.peer = *peer;
    out.at = *at;
    out.other = peerAt(*from, "other");
    out.seconds = numberAt(*from, "seconds", 0.0, 600.0);
    out.ghostFor = numberAt(*from, "ghostS", 0.0, kAnyRaceTime);
    out.ghostUntil = numberAt(*from, "ghostUntilS", -60.0, kAnyRaceTime);
    if (const std::u16string* next = textAt(*from, "next")) {
        if (*next == u"pits")
            out.next = CallKind::ToPits;
        else if (*next == u"removed")
            out.next = CallKind::Removed;
    }
    out.nextIn = numberAt(*from, "inS", 0.0, 600.0);
    out.withinLaps = roundedAt(*from, "withinLaps", 1.0, 20.0);
    out.settles = wholeAt(*from, "clears", 1.0, 1e6);
    if (const std::optional<std::string> text = plainAt(*from, "text"))
        if (std::string words = directorWords(*text); !words.empty())
            out.text = std::move(words);
    out.toAll = trueAt(*from, "all");
    // A message with nothing to say is none
    if (out.kind == CallKind::Message && !out.text)
        return std::nullopt;
    return out;
}
void put(Writer& w, const Call& c) {
    w.number("n", c.number);
    word(w, "kind", kCallWords, c.kind);
    word(w, "reason", kReasonWords, c.reason);
    put(w, "peer", c.peer);
    w.number("atS", c.at);
    put(w, "other", c.other);
    put(w, "seconds", c.seconds);
    put(w, "ghostS", c.ghostFor);
    put(w, "ghostUntilS", c.ghostUntil);
    if (c.next)
        word(w, "next", kCallWords, *c.next);
    put(w, "inS", c.nextIn);
    put(w, "withinLaps", c.withinLaps);
    put(w, "clears", c.settles);
    put(w, "text", c.text);
    putIf(w, "all", c.toAll);
}

std::optional<DirectorOrder> orderOf(const Value* from) {
    const std::optional<std::string> kind = from != nullptr ? plainAt(*from, "kind") : std::nullopt;
    if (!kind)
        return std::nullopt;
    DirectorOrder out;
    if (*kind == "warning" || *kind == "drive_through" || *kind == "pits" || *kind == "dq") {
        out.kind = *worded<CallKind>(kCallWords, *from, "kind");
        return out;
    }
    if (*kind == "time_penalty" || *kind == "stop_go") {
        out.kind = *worded<CallKind>(kCallWords, *from, "kind");
        const std::optional<double> seconds =
            heldAt(*from, "seconds", 1.0, out.kind == CallKind::StopGo ? 60.0 : 300.0);
        if (!seconds)
            return std::nullopt;
        out.seconds = static_cast<int>(js::round(*seconds));
        return out;
    }
    if (*kind == "clear") {
        out.kind = CallKind::Cleared;
        out.number = wholeAt(*from, "n", 1.0, 1e6);
        return out;
    }
    if (*kind == "message") {
        out.kind = CallKind::Message;
        out.text = directorWords(plainAt(*from, "text").value_or(""));
        out.toAll = trueAt(*from, "all");
        return out.text.empty() ? std::nullopt : std::optional(out);
    }
    return std::nullopt;
}
void put(Writer& w, const DirectorOrder& o) {
    w.inside("action");
    if (o.kind == CallKind::Cleared)
        w.text("kind", u"clear");
    else
        word(w, "kind", kCallWords, o.kind);
    if (o.kind == CallKind::TimePenalty || o.kind == CallKind::StopGo)
        w.number("seconds", o.seconds);
    if (o.kind == CallKind::Cleared)
        put(w, "n", o.number);
    if (o.kind == CallKind::Message) {
        put(w, "text", o.text);
        putIf(w, "all", o.toAll);
    }
    w.close();
}

std::optional<RejoinRecord> rejoinOf(const Value* from) {
    if (from == nullptr)
        return std::nullopt;
    const std::optional<double> distance = numberAt(*from, "dist", -1e4, 1e7);
    const std::optional<double> penalty = numberAt(*from, "pen", 0.0, 1e4);
    const Value* laps = listAt(*from, "laps");
    const Value* serve = listAt(*from, "serve");
    if (!distance || !penalty || laps == nullptr || laps->items.size() > kMostRejoinLaps ||
        serve == nullptr || serve->items.size() > kMostToServe)
        return std::nullopt;
    RejoinRecord out;
    out.distance = *distance;
    out.penalty = *penalty;
    const auto lapOf = [](const Value& v) {
        return v.isFinite() && v.number >= 0.0 && v.number <= kAnyLap ? std::optional(js::round(v.number))
                                                                      : std::nullopt;
    };
    for (const Value& lap : laps->items) {
        const std::optional<double> time = lapOf(lap);
        if (!time && lap.type != Value::Type::Null)
            return std::nullopt;
        out.laps.push_back(time);
    }
    const Value* best = from->at("best");
    if (best == nullptr)
        return std::nullopt;
    out.best = lapOf(*best);
    if (!out.best && best->type != Value::Type::Null)
        return std::nullopt;
    for (const Value& one : serve->items) {
        const std::optional<int> call = wholeAt(one, "n", 1.0, 1e7);
        const std::optional<int> left = wholeAt(one, "laps", 0.0, 100.0);
        if (!call || !left)
            return std::nullopt;
        out.toServe.push_back({*call, *left});
    }
    // (Half a stop is 1 there, and less none)
    if (const std::optional<double> stops = numberAt(*from, "stops", 0.0, 10.0))
        out.stops = static_cast<int>(js::round(*stops));
    return out;
}

// ---- Each kind of message ----

std::optional<Message> messageOf(const Value& m) {
    const std::optional<std::string> type = plainAt(m, "type");
    if (!type)
        return std::nullopt;
    // Those about a race
    const std::optional<std::string> race = cutTextAt(m, "id", 32);
    if (*type == "hello") {
        Hello out;
        out.name = shownAt(m, "name", 16, "Driver");
        out.code = driverCode(plainAt(m, "code"), out.name, "");
        out.colour = colour(textAt(m, "color"));
        out.vehicle = vehicleAt(m, "vehicle");
        out.track = cutTextAt(m, "trackId", 64);
        out.protocol = versionAt(m, "proto");
        out.physics = versionAt(m, "sim");
        out.knowsComputerDrivers = trueAt(m, "ai");
        if (const std::optional<double> most = heldAt(m, "aiMax", -1.0, 64.0))
            out.mostComputerDrivers = static_cast<int>(js::max(0.0, std::floor(*most)));
        out.knowsTimedRaces = trueAt(m, "timed");
        out.watches = trueAt(m, "watch");
        return out;
    }
    if (*type == "refuse") {
        const std::optional<std::string> reason = plainAt(m, "reason");
        if (reason == "version")
            return Refused{Refused::Why::Version, {}, {}};
        if (reason == "kicked")
            return Refused{Refused::Why::Kicked, {}, {}};
        if (reason == "car_class")
            return Refused{Refused::Why::CarClass, oneOf(kClassWords, textAt(m, "carClass")),
                           vehicleAt(m, "vehicle")};
        return std::nullopt;
    }
    if (*type == "ping" || *type == "pong") {
        const std::optional<double> sent = numberAt(m, "t0", -kAnyClock, kAnyClock);
        const std::optional<double> now = numberAt(m, "now", -kAnyClock, kAnyClock);
        if (!sent || (*type == "pong" && !now))
            return std::nullopt;
        return *type == "ping" ? Message(Ping{*sent}) : Message(Pong{*sent, *now});
    }
    if (*type == "lobby") {
        std::optional<Lobby> lobby = lobbyOf(objectAt(m, "lobby"));
        return lobby ? std::optional<Message>(std::move(*lobby)) : std::nullopt;
    }
    if (*type == "ready")
        return Ready{trueAt(m, "ready")};
    if (*type == "start") {
        std::optional<RaceStart> start = startOf(objectAt(m, "start"));
        return start ? std::optional<Message>(std::move(*start)) : std::nullopt;
    }
    if (*type == "identify") {
        const std::optional<std::string> key = plainAt(m, "driverKey");
        const bool good =
            key && key->size() >= 32 && key->size() <= 128 && std::ranges::all_of(*key, [](char c) {
                return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                       c == '_' || c == '-';
            });
        return good ? std::optional<Message>(Identify{*key}) : std::nullopt;
    }
    if (!race)
        return std::nullopt;
    if (*type == "abort")
        return Abort{*race};
    if (*type == "finish") {
        const std::optional<double> time = numberAt(m, "timeS", 0.001, kAnyRaceTime);
        const std::optional<double> penalty = numberAt(m, "penaltyS", 0.0, 600.0);
        const std::optional<int> laps = countAt(m, "laps");
        if (!time || !penalty || !laps)
            return std::nullopt;
        return Finished{*race,
                        *time,
                        *penalty,
                        *laps,
                        numberAt(m, "bestLapMs", 1.0, kAnyLap),
                        trueAt(m, "dq"),
                        countAt(m, "tl").value_or(0)};
    }
    if (*type == "result") {
        const Value* rows = listAt(m, "rows");
        if (rows == nullptr)
            return std::nullopt;
        Result out{*race, trueAt(m, "final"), {}};
        for (std::size_t i = 0; i < rows->items.size() && i < kMostListed; i++) {
            const std::optional<ResultRow> row = rowOf(rows->items[i]);
            if (!row)
                return std::nullopt;
            out.rows.push_back(*row);
        }
        return out;
    }
    if (*type == "quali_lap") {
        const std::optional<double> lap = numberAt(m, "bestLapMs", kLeastQualifyingLap, kAnyLap);
        return lap ? std::optional<Message>(QualifyingLap{*race, js::round(*lap)}) : std::nullopt;
    }
    if (*type == "contact") {
        const std::optional<std::string> other = peerAt(m, "other");
        const std::optional<double> at = numberAt(m, "t", -kAnyClock, kAnyClock);
        const std::optional<double> closing = numberAt(m, "closing", 0.0, 200.0);
        return other && at && closing ? std::optional<Message>(Touched{*race, *other, *at, *closing})
                                      : std::nullopt;
    }
    if (*type == "steward") {
        std::optional<Call> call = callOf(objectAt(m, "call"));
        return call ? std::optional<Message>(Called{*race, std::move(*call), trueAt(m, "replay")})
                    : std::nullopt;
    }
    if (*type == "director") {
        const std::optional<std::string> peer = peerAt(m, "peer");
        const std::optional<DirectorOrder> order = orderOf(objectAt(m, "action"));
        return peer && order ? std::optional<Message>(Directed{*race, *peer, *order}) : std::nullopt;
    }
    if (*type == "race_flag") {
        const Value* asked = objectAt(m, "flag");
        const std::optional<RaceFlagKind> kind =
            asked != nullptr ? worded<RaceFlagKind>(kRaceFlagWords, *asked, "kind") : std::nullopt;
        if (!kind)
            return std::nullopt;
        FlagOrder flag{*kind, kUsualLimit};
        if (*kind == RaceFlagKind::FullCourseYellow)
            flag.limitKmh =
                static_cast<int>(js::round(heldAt(*asked, "limitKmh", 30.0, 200.0).value_or(kUsualLimit)));
        return FlagAsked{*race, flag};
    }
    if (*type == "flag_penalty") {
        static constexpr std::array<std::string_view, 4> kWhys{"fcy", "vsc", "red", "pass"};
        const std::optional<int> flag = wholeAt(m, "n", 1.0, 1e4);
        const std::optional<std::string> why = oneOf(kWhys, textAt(m, "why"));
        return flag && why ? std::optional<Message>(FlagBroken{*race, *flag, *why}) : std::nullopt;
    }
    if (*type == "rejoin")
        return Rejoin{*race};
    if (*type == "resume") {
        if (m.at("car") == nullptr)
            return Resume{*race, {}};
        std::optional<RejoinRecord> car = rejoinOf(objectAt(m, "car"));
        return car ? std::optional<Message>(Resume{*race, std::move(car)}) : std::nullopt;
    }
    return std::nullopt;
}

struct Write {
    Writer& w;

    void operator()(const Hello& m) const {
        w.text("type", u"hello");
        put(w, "name", m.name);
        put(w, "code", m.code);
        put(w, "color", m.colour);
        put(w, "vehicle", m.vehicle);
        put(w, "trackId", m.track);
        put(w, "proto", m.protocol);
        put(w, "sim", m.physics);
        putIf(w, "ai", m.knowsComputerDrivers);
        put(w, "aiMax", m.mostComputerDrivers);
        putIf(w, "timed", m.knowsTimedRaces);
        putIf(w, "watch", m.watches);
    }
    void operator()(const Refused& m) const {
        w.text("type", u"refuse");
        w.text("reason", m.why == Refused::Why::Version  ? u"version"
                         : m.why == Refused::Why::Kicked ? u"kicked"
                                                         : u"car_class");
        put(w, "carClass", m.carClass);
        put(w, "vehicle", m.vehicle);
    }
    void operator()(const Ping& m) const {
        w.text("type", u"ping");
        w.number("t0", m.sent);
    }
    void operator()(const Pong& m) const {
        w.text("type", u"pong");
        w.number("t0", m.sent);
        w.number("now", m.now);
    }
    void operator()(const Lobby& m) const {
        w.text("type", u"lobby");
        w.inside("lobby");
        put(w, m);
        w.close();
    }
    void operator()(const Ready& m) const {
        w.text("type", u"ready");
        w.flag("ready", m.ready);
    }
    void operator()(const RaceStart& m) const {
        w.text("type", u"start");
        w.inside("start");
        put(w, m);
        w.close();
    }
    void operator()(const Abort& m) const {
        w.text("type", u"abort");
        put(w, "id", m.race);
    }
    void operator()(const Finished& m) const {
        w.text("type", u"finish");
        put(w, "id", m.race);
        w.number("timeS", m.time);
        w.number("penaltyS", m.penalty);
        w.number("laps", m.laps);
        putOrNull(w, "bestLapMs", m.bestLap);
        putIf(w, "dq", m.disqualified);
        if (m.trackLimits > 0)
            w.number("tl", m.trackLimits);
    }
    void operator()(const Result& m) const {
        w.text("type", u"result");
        put(w, "id", m.race);
        w.flag("final", m.final);
        w.list("rows");
        for (const ResultRow& row : m.rows) {
            w.item();
            put(w, "peer", row.peer);
            w.number("position", row.position);
            putOrNull(w, "timeS", row.time);
            w.number("penaltyS", row.penalty);
            w.number("laps", row.laps);
            putOrNull(w, "bestLapMs", row.bestLap);
            w.flag("dnf", row.notFinished);
            putIf(w, "dq", row.disqualified);
            w.number("grid", row.grid);
            w.close();
        }
        w.endList();
    }
    void operator()(const Identify& m) const {
        w.text("type", u"identify");
        put(w, "driverKey", m.driverKey);
    }
    void operator()(const QualifyingLap& m) const {
        w.text("type", u"quali_lap");
        put(w, "id", m.session);
        w.number("bestLapMs", m.lap);
    }
    void operator()(const Touched& m) const {
        w.text("type", u"contact");
        put(w, "id", m.race);
        put(w, "other", m.other);
        w.number("t", m.at);
        w.number("closing", m.closing);
    }
    void operator()(const Called& m) const {
        w.text("type", u"steward");
        put(w, "id", m.race);
        w.inside("call");
        put(w, m.call);
        w.close();
        putIf(w, "replay", m.replay);
    }
    void operator()(const Directed& m) const {
        w.text("type", u"director");
        put(w, "id", m.race);
        put(w, "peer", m.peer);
        put(w, m.order);
    }
    void operator()(const FlagAsked& m) const {
        w.text("type", u"race_flag");
        put(w, "id", m.race);
        w.inside("flag");
        word(w, "kind", kRaceFlagWords, m.flag.kind);
        if (m.flag.kind == RaceFlagKind::FullCourseYellow)
            w.number("limitKmh", m.flag.limitKmh);
        w.close();
    }
    void operator()(const FlagBroken& m) const {
        w.text("type", u"flag_penalty");
        put(w, "id", m.race);
        w.number("n", m.flag);
        put(w, "why", m.why);
    }
    void operator()(const Rejoin& m) const {
        w.text("type", u"rejoin");
        put(w, "id", m.race);
    }
    void operator()(const Resume& m) const {
        w.text("type", u"resume");
        put(w, "id", m.race);
        if (!m.car)
            return;
        w.inside("car");
        w.number("dist", m.car->distance);
        w.list("laps");
        for (const std::optional<double>& lap : m.car->laps)
            if (lap)
                w.item(*lap);
            else
                w.nullItem();
        w.endList();
        putOrNull(w, "best", m.car->best);
        w.number("pen", m.car->penalty);
        w.list("serve");
        for (const RejoinRecord::ToServe& one : m.car->toServe) {
            w.item();
            w.number("n", one.call);
            w.number("laps", one.laps);
            w.close();
        }
        w.endList();
        if (m.car->stops > 0)
            w.number("stops", m.car->stops);
        w.close();
    }
};

std::optional<Value> parsed(std::string_view json) {
    // (Never more units than bytes)
    if (json.size() > kLongestMessage * 3)
        return std::nullopt;
    const std::u16string text = fromUtf8(json);
    return text.size() <= kLongestMessage ? js::parseJson(text) : std::nullopt;
}

} // namespace

bool isComputerId(std::string_view peer) {
    return peer.starts_with("bot_");
}

std::optional<Message> readMessage(std::string_view json) {
    const std::optional<Value> m = parsed(json);
    return m && isObject(*m) ? messageOf(*m) : std::nullopt;
}

std::string writeMessage(const Message& message) {
    Writer w(0);
    w.open();
    std::visit(Write{w}, message);
    w.close();
    return toUtf8(w.done());
}

std::optional<Envelope> readEnvelope(std::string_view json) {
    const std::optional<Value> all = parsed(json);
    if (!all || !isObject(*all))
        return std::nullopt;
    const Value* control = objectAt(*all, "ctl");
    const std::optional<std::string> from = plainAt(*all, "from");
    if (control == nullptr || !from)
        return std::nullopt;
    std::optional<Message> message = messageOf(*control);
    if (!message)
        return std::nullopt;
    return Envelope{std::move(*message), *from, plainAt(*all, "to")};
}

std::string writeEnvelope(const Envelope& envelope) {
    Writer w(0);
    w.open();
    w.inside("ctl");
    std::visit(Write{w}, envelope.message);
    w.close();
    put(w, "from", envelope.from);
    put(w, "to", envelope.to);
    w.close();
    return toUtf8(w.done());
}

RoomSettings readSettings(std::string_view json, std::optional<RoomKind> kind) {
    const std::optional<Value> from = parsed(json);
    return settingsOf(from && isObject(*from) ? *from : js::object(), kind);
}

RoomSettings settingsFrom(const Value& from) {
    return settingsOf(from, std::nullopt);
}

std::string writeSettings(const RoomSettings& settings) {
    Writer w(0);
    w.open();
    put(w, settings);
    w.close();
    return toUtf8(w.done());
}

namespace {

/// Each run of spaces as one, none at the ends
std::u16string spaced(std::u16string_view text) {
    std::u16string out;
    for (const char16_t c : text) {
        if (!js::isSpace(c))
            out += c;
        else if (!out.empty() && out.back() != u' ')
            out += u' ';
    }
    if (!out.empty() && out.back() == u' ')
        out.pop_back();
    return out;
}

} // namespace

std::string directorWords(std::string_view text) {
    std::u16string words = fromUtf8(text);
    for (char16_t& c : words)
        // Controls, and marks that would turn the writing round
        if (c < 0x20 || (c >= 0x7f && c <= 0x9f) || (c >= 0x200b && c <= 0x200f) ||
            (c >= 0x2028 && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069))
            c = u' ';
    return toUtf8(std::u16string_view(spaced(words)).substr(0, 80));
}

std::optional<std::string> carNumber(std::string_view text) {
    std::string number = toUtf8(trimmed(fromUtf8(text)));
    if (number.starts_with('#'))
        number.erase(0, 1);
    const bool good = !number.empty() && number.size() <= 3 &&
                      std::ranges::all_of(number, [](char c) { return c >= '0' && c <= '9'; });
    return good ? std::optional(number) : std::nullopt;
}

std::optional<std::string> teamName(std::string_view text) {
    std::u16string name = fromUtf8(text);
    std::erase_if(name, [](char16_t c) { return c < 0x20 || c == 0x7f || c == u'<' || c == u'>'; });
    const std::string cut = toUtf8(trimmed(fromUtf8(shown(spaced(name), 32))));
    return cut.empty() ? std::nullopt : std::optional(cut);
}

} // namespace lcd::net
