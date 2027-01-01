#include "career/career_file.hpp"

#include "content/json_numbers.hpp"
#include "content/whole_file.hpp"
#include "core/jsmath.hpp"
#include "sim/lap_recording.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace lcd::career {

namespace {

/// Keeps the names in the order they were written
using Json = nlohmann::ordered_json;
using Ids = std::vector<std::string>;

constexpr std::size_t kMostRead = 32 * 1024 * 1024;
constexpr std::array<std::string_view, 3> kStatusNames{"active", "complete", "over"};
constexpr std::array<std::string_view, 3> kDamageNames{"off", "reduced", "full"};

/// A career that can't be read is kept as it is
struct Unreadable : std::runtime_error {
    using std::runtime_error::runtime_error;
};

/// An object's members, and which of them were understood
class Members {
public:
    explicit Members(const Json& from) : from_(from) {
        if (!from.is_object())
            throw Unreadable("not an object");
    }

    std::optional<double> number(const char* name) {
        const Json* value = at(name);
        return value != nullptr && value->is_number() ? used(name, value->get<double>()) : std::nullopt;
    }
    std::optional<int> whole(const char* name) {
        const Json* value = at(name);
        if (value == nullptr || !value->is_number())
            return std::nullopt;
        const double x = value->get<double>();
        return x == std::trunc(x) && std::abs(x) < 2e9 ? used(name, static_cast<int>(x)) : std::nullopt;
    }
    std::optional<std::string> text(const char* name) {
        const Json* value = at(name);
        return value != nullptr && value->is_string() ? used(name, value->get<std::string>()) : std::nullopt;
    }
    std::optional<bool> yes(const char* name) {
        const Json* value = at(name);
        return value != nullptr && value->is_boolean() ? used(name, value->get<bool>()) : std::nullopt;
    }
    /// One of the names, by its place among them
    template <std::size_t N>
    std::optional<std::size_t> among(const char* name, const std::array<std::string_view, N>& names) {
        const Json* value = at(name);
        if (value == nullptr || !value->is_string())
            return std::nullopt;
        const auto found = std::ranges::find(names, value->get_ref<const std::string&>());
        return found != names.end() ? used(name, static_cast<std::size_t>(found - names.begin()))
                                    : std::nullopt;
    }
    /// The list's own, each read by `read`; none for no list
    template <typename Read>
    auto list(const char* name, Read&& read)
        -> std::optional<std::vector<decltype(read(std::declval<const Json&>()))>> {
        const Json* value = at(name);
        if (value == nullptr || !value->is_array())
            return std::nullopt;
        std::vector<decltype(read(std::declval<const Json&>()))> out;
        for (const Json& item : *value)
            out.push_back(read(item));
        return used(name, std::move(out));
    }
    /// For what is read otherwise
    const Json* object(const char* name) {
        const Json* value = at(name);
        if (value == nullptr || !value->is_object())
            return nullptr;
        used_.emplace_back(name);
        return value;
    }
    void leaveOut(const char* name) { used_.emplace_back(name); }

    /// The members nobody asked for, or that weren't what was asked for
    std::string rest() const {
        Json out = Json::object();
        for (const auto& [name, value] : from_.items())
            if (std::ranges::find(used_, name) == used_.end())
                out[name] = value;
        return out.empty() ? std::string() : out.dump();
    }

private:
    const Json* at(const char* name) const {
        const auto found = from_.find(name);
        return found != from_.end() ? &*found : nullptr;
    }
    template <typename T> std::optional<T> used(const char* name, T value) {
        used_.emplace_back(name);
        return std::optional<T>(std::move(value));
    }

    const Json& from_;
    std::vector<std::string> used_;
};

template <typename T> T needed(std::optional<T> value, const char* what) {
    if (!value)
        throw Unreadable(what);
    return std::move(*value);
}

std::string textOf(const Json& item) {
    if (!item.is_string())
        throw Unreadable("a list of names");
    return item.get<std::string>();
}

/// As JavaScript writes it: without a point where it is whole
Json number(double x) {
    return x == std::trunc(x) && std::abs(x) < 9e15 ? Json(static_cast<std::int64_t>(x)) : Json(x);
}

/// What this version doesn't know goes back, unless it was replaced since
Json withRest(Json out, const std::string& rest) {
    if (rest.empty())
        return out;
    const Json members = Json::parse(rest);
    for (const auto& [name, value] : members.items())
        if (!out.contains(name))
            out[name] = value;
    return out;
}

template <typename T> void putIf(Json& to, const char* name, const std::optional<T>& value) {
    if (!value)
        return;
    if constexpr (std::is_same_v<T, double>)
        to[name] = number(*value);
    else
        to[name] = *value;
}

template <typename T, typename Write> Json listOf(const std::vector<T>& items, Write&& write) {
    Json out = Json::array();
    for (const T& item : items)
        out.push_back(write(item));
    return out;
}

// ---- Each part, read and written

Rival rivalOf(const Json& from) {
    Members in(from);
    Rival out;
    out.id = needed(in.text("id"), "a rival's id");
    out.first = in.text("first").value_or("");
    out.last = in.text("last").value_or("");
    out.code = needed(in.text("code"), "a rival's code");
    out.otherCode = needed(in.text("altCode"), "a rival's second code");
    out.number = in.whole("number").value_or(0);
    out.color = in.text("color").value_or("#828282");
    out.rating = needed(in.number("rating"), "a rival's rating");
    out.aggression = in.number("aggression").value_or(0.0);
    out.consistency = in.number("consistency").value_or(0.0);
    out.other = in.rest();
    return out;
}

Json jsonOf(const Rival& r) {
    return withRest({{"id", r.id},
                     {"first", r.first},
                     {"last", r.last},
                     {"code", r.code},
                     {"altCode", r.otherCode},
                     {"number", r.number},
                     {"color", r.color},
                     {"rating", number(r.rating)},
                     {"aggression", number(r.aggression)},
                     {"consistency", number(r.consistency)}},
                    r.other);
}

RaceSettings raceOf(const Json& from) {
    Members in(from);
    RaceSettings out;
    out.length = static_cast<Length>(needed(in.among("raceLength", kLengthNames), "a race's length"));
    out.level = static_cast<Level>(needed(in.among("aiLevel", kLevelNames), "the others' level"));
    out.damage = static_cast<DamageLevel>(needed(in.among("damage", kDamageNames), "the damage"));
    out.grid = needed(in.whole("gridSize"), "the grid's size");
    out.qualifying = needed(in.whole("qualifying"), "qualifying");
    out.following = in.yes("adaptive").value_or(false);
    out.other = in.rest();
    return out;
}

Json jsonOf(const RaceSettings& r) {
    Json out{{"raceLength", kLengthNames.at(static_cast<std::size_t>(r.length))},
             {"aiLevel", kLevelNames.at(static_cast<std::size_t>(r.level))},
             {"damage", kDamageNames.at(static_cast<std::size_t>(r.damage))},
             {"qualifying", r.qualifying},
             {"gridSize", r.grid}};
    if (r.following)
        out["adaptive"] = true;
    return withRest(std::move(out), r.other);
}

SeasonSettings settingsOf(const Json& from) {
    Members in(from);
    SeasonSettings out;
    out.length = static_cast<Length>(needed(in.among("length", kLengthNames), "a season's length"));
    out.circuits = needed(in.list("circuits", textOf), "a season's circuits");
    out.mulligans = needed(in.whole("mulligans"), "the mulligans");
    out.car = needed(in.text("car"), "the car");
    out.other = in.rest();
    return out;
}

Json jsonOf(const SeasonSettings& s) {
    return withRest({{"length", kLengthNames.at(static_cast<std::size_t>(s.length))},
                     {"circuits", s.circuits},
                     {"mulligans", s.mulligans},
                     {"car", s.car}},
                    s.other);
}

RoundLine lineOf(const Json& from) {
    Members in(from);
    return {needed(in.text("who"), "who finished"), needed(in.whole("position"), "a place"),
            needed(in.whole("points"), "points"), in.yes("dnf").value_or(false)};
}

Json jsonOf(const RoundLine& l) {
    Json out{{"who", l.who}, {"position", l.place}, {"points", l.points}};
    if (l.out)
        out["dnf"] = true;
    return out;
}

std::optional<RoundResult> roundOf(const Json& from) {
    if (from.is_null())
        return std::nullopt;
    Members in(from);
    RoundResult out;
    out.track = needed(in.text("trackId"), "a round's circuit");
    out.laps = needed(in.whole("laps"), "a round's laps");
    out.place = needed(in.whole("position"), "a round's place");
    out.grid = needed(in.whole("grid"), "a round's grid");
    out.points = needed(in.whole("points"), "a round's points");
    out.lapsDone = needed(in.whole("lapsCompleted"), "a round's laps");
    out.lapsLed = needed(in.whole("lapsLed"), "a round's laps led");
    out.fastestLap = in.yes("fastestLap").value_or(false);
    out.penalty = in.number("penaltyS").value_or(0.0);
    out.out = in.yes("dnf").value_or(false);
    out.score = needed(in.number("score"), "a round's score");
    out.multiplier = needed(in.number("mult"), "a round's multiplier");
    out.lines = needed(in.list("lines", lineOf), "a round's places");
    out.cleanLaps = in.whole("cleanLaps");
    out.meanPlace = in.number("avgPos");
    out.incidents = in.whole("incidents");
    if (const std::optional<std::size_t> realism = in.among("realism", kRealismOrder))
        out.realism = static_cast<int>(*realism);
    out.retries = in.whole("retries");
    out.skill = in.number("aiSkill");
    if (const Json* parts = in.object("multParts")) {
        Members each(*parts);
        MultiplierParts read{};
        for (std::size_t i = 0; i < read.size(); i++)
            read[i] = each.number(kMultiplierNames[i].data()).value_or(0.0);
        out.parts = read;
    }
    out.other = in.rest();
    return out;
}

Json jsonOf(const std::optional<RoundResult>& round) {
    if (!round)
        return nullptr;
    const RoundResult& r = *round;
    Json out{{"trackId", r.track},
             {"position", r.place},
             {"grid", r.grid},
             {"lapsLed", r.lapsLed},
             {"lapsCompleted", r.lapsDone},
             {"laps", r.laps},
             {"penaltyS", number(r.penalty)},
             {"dnf", r.out},
             {"points", r.points},
             {"fastestLap", r.fastestLap},
             {"score", number(r.score)},
             {"mult", number(r.multiplier)},
             {"lines", listOf(r.lines, [](const RoundLine& l) { return jsonOf(l); })}};
    putIf(out, "cleanLaps", r.cleanLaps);
    putIf(out, "avgPos", r.meanPlace);
    putIf(out, "incidents", r.incidents);
    if (r.realism)
        out["realism"] = kRealismOrder.at(static_cast<std::size_t>(*r.realism));
    putIf(out, "retries", r.retries);
    putIf(out, "aiSkill", r.skill);
    if (r.parts)
        for (std::size_t i = 0; i < r.parts->size(); i++)
            out["multParts"][std::string(kMultiplierNames[i])] = number((*r.parts)[i]);
    return withRest(std::move(out), r.other);
}

/// None for what isn't one
std::optional<TestDay> testOfJson(const Json& from) {
    if (!from.is_object())
        return std::nullopt;
    Members in(from);
    /// Unknown or a time: anything else spoils the whole
    bool good = true;
    const auto time = [&](const char* name) -> std::optional<double> {
        if (const auto found = from.find(name); found != from.end() && found->is_null()) {
            in.leaveOut(name);
            return std::nullopt;
        }
        const std::optional<double> ms = in.number(name);
        good = good && ms.value_or(0.0) > 0.0;
        return ms;
    };
    const std::optional<std::string> track = in.text("trackId");
    const std::optional<std::string> car = in.text("car");
    const std::optional<int> laps = in.whole("laps");
    TestDay out;
    out.best = time("bestMs");
    out.aim = time("targetMs");
    if (!good || !track || !car || laps.value_or(-1) < 0)
        return std::nullopt;
    out.track = *track;
    out.car = *car;
    out.laps = *laps;
    out.cleanLaps = in.whole("cleanLaps");
    out.other = in.rest();
    return out;
}

Json jsonOf(const TestDay& t) {
    const auto time = [](const std::optional<double>& ms) { return ms ? number(*ms) : Json(nullptr); };
    Json out{{"trackId", t.track},
             {"car", t.car},
             {"laps", t.laps},
             {"bestMs", time(t.best)},
             {"targetMs", time(t.aim)}};
    putIf(out, "cleanLaps", t.cleanLaps);
    return withRest(std::move(out), t.other);
}

Objective objectiveOf(const Json& from) {
    Members in(from);
    return {static_cast<Objective::Kind>(needed(in.among("kind", kObjectiveNames), "an objective")),
            needed(in.number("target"), "an objective's target")};
}

Json jsonOf(const Objective& o) {
    return {{"kind", kObjectiveNames.at(static_cast<std::size_t>(o.kind))}, {"target", number(o.target)}};
}

Season seasonOf(const Json& from) {
    Members in(from);
    Season out;
    out.series = needed(in.text("seriesId"), "a season's series");
    out.attempt = needed(in.whole("attempt"), "a season's attempt");
    out.started = in.yes("started").value_or(false);
    const Json* settings = in.object("settings");
    const Json* race = in.object("race");
    if (settings == nullptr || race == nullptr)
        throw Unreadable("a season's settings");
    out.settings = settingsOf(*settings);
    out.race = raceOf(*race);
    out.grid = needed(in.list("grid", textOf), "a season's grid");
    out.rounds = needed(in.list("rounds", roundOf), "a season's rounds");
    out.mulligansUsed = in.whole("mulligansUsed").value_or(0);
    out.objectives = in.list("objectives", objectiveOf).value_or(std::vector<Objective>{});
    out.carried = in.list("carried", textOf).value_or(Ids{});
    out.racing = in.whole("racing");
    if (const auto tests = in.list("tests", testOfJson))
        for (const std::optional<TestDay>& test : *tests)
            if (test)
                out.tests.push_back(*test);
    in.leaveOut("tests");
    if (const auto found = from.find("scoring"); found != from.end() && *found == 2)
        out.secondScoring = in.whole("scoring").has_value();
    out.followingSkill = in.number("adaptiveSkill");
    out.retries = in.whole("roundRetries");
    out.retriesFor = in.whole("roundRetriesFor");
    out.other = in.rest();
    return out;
}

Json jsonOf(const Season& s) {
    Json out{{"seriesId", s.series},
             {"attempt", s.attempt},
             {"started", s.started},
             {"settings", jsonOf(s.settings)},
             {"race", jsonOf(s.race)},
             {"grid", s.grid},
             {"rounds", listOf(s.rounds, [](const auto& r) { return jsonOf(r); })},
             {"mulligansUsed", s.mulligansUsed},
             {"objectives", listOf(s.objectives, [](const Objective& o) { return jsonOf(o); })},
             {"carried", s.carried}};
    putIf(out, "racing", s.racing);
    if (!s.tests.empty())
        out["tests"] = listOf(s.tests, [](const TestDay& t) { return jsonOf(t); });
    if (s.secondScoring)
        out["scoring"] = 2;
    putIf(out, "adaptiveSkill", s.followingSkill);
    putIf(out, "roundRetries", s.retries);
    putIf(out, "roundRetriesFor", s.retriesFor);
    return withRest(std::move(out), s.other);
}

Standing standingOf(const Json& from) {
    Members in(from);
    return {needed(in.text("who"), "a standing"), in.whole("points").value_or(0),
            in.whole("wins").value_or(0),         in.whole("podiums").value_or(0),
            in.whole("starts").value_or(0),       in.whole("best").value_or(99)};
}

Json jsonOf(const Standing& s) {
    return {{"who", s.who},         {"points", s.points}, {"wins", s.wins},
            {"podiums", s.podiums}, {"starts", s.starts}, {"best", s.best}};
}

constexpr std::array<std::pair<const char*, double SeasonScore::*>, 8> kScoreParts{{
    {"races", &SeasonScore::races},
    {"championship", &SeasonScore::championship},
    {"points", &SeasonScore::points},
    {"objectives", &SeasonScore::objectives},
    {"firstClear", &SeasonScore::firstClear},
    {"mulligans", &SeasonScore::mulligans},
    {"mult", &SeasonScore::multiplier},
    {"score", &SeasonScore::score},
}};

SeasonRecord::Archive archiveOf(const Json& from) {
    Members in(from);
    SeasonRecord::Archive out;
    out.circuits = needed(in.list("circuits", textOf), "a past season's circuits");
    out.rounds = needed(in.list("rounds", roundOf), "a past season's rounds");
    out.standings = needed(in.list("standings", standingOf), "a past season's standings");
    out.objectives = needed(in.list("objectives",
                                    [](const Json& item) {
                                        return SeasonRecord::Archive::Aim{
                                            objectiveOf(item), Members(item).yes("done").value_or(false)};
                                    }),
                            "a past season's objectives");
    out.alongside = in.list("alongside", textOf).value_or(Ids{});
    const Json* parts = in.object("parts");
    const Json* race = in.object("race");
    if (parts == nullptr || race == nullptr)
        throw Unreadable("a past season's score");
    Members each(*parts);
    for (const auto& [name, member] : kScoreParts)
        out.parts.*member = each.number(name).value_or(0.0);
    out.race = raceOf(*race);
    return out;
}

Json jsonOf(const SeasonRecord::Archive& a) {
    Json parts;
    for (const auto& [name, member] : kScoreParts)
        parts[name] = number(a.parts.*member);
    return {{"circuits", a.circuits},
            {"rounds", listOf(a.rounds, [](const auto& r) { return jsonOf(r); })},
            {"standings", listOf(a.standings, [](const Standing& s) { return jsonOf(s); })},
            {"objectives", listOf(a.objectives,
                                  [](const SeasonRecord::Archive::Aim& o) {
                                      Json out = jsonOf(o.objective);
                                      out["done"] = o.done;
                                      return out;
                                  })},
            {"parts", std::move(parts)},
            {"alongside", a.alongside},
            {"race", jsonOf(a.race)}};
}

SeasonRecord recordOf(const Json& from) {
    Members in(from);
    SeasonRecord out;
    out.series = needed(in.text("seriesId"), "a past season's series");
    out.attempt = in.whole("attempt").value_or(1);
    out.car = in.text("car").value_or("");
    out.place = needed(in.whole("position"), "a past season's place");
    out.points = in.whole("points").value_or(0);
    out.promoted = in.yes("promoted").value_or(false);
    if (const auto found = from.find("scoring"); found != from.end() && *found == 2)
        out.secondScoring = in.whole("scoring").has_value();
    out.objectivesDone = in.whole("objectivesDone").value_or(0);
    out.objectivesTotal = in.whole("objectivesTotal").value_or(0);
    out.mulligansUsed = in.whole("mulligansUsed").value_or(0);
    out.rounds = in.whole("rounds").value_or(0);
    out.wins = in.whole("wins").value_or(0);
    out.podiums = in.whole("podiums").value_or(0);
    out.score = in.number("score").value_or(0.0);
    out.endedAt = in.number("endedAt").value_or(0.0);
    if (const Json* archive = in.object("archive"))
        out.archive = archiveOf(*archive);
    out.other = in.rest();
    return out;
}

Json jsonOf(const SeasonRecord& r) {
    Json out{{"seriesId", r.series}, {"attempt", r.attempt}, {"car", r.car},
             {"position", r.place},  {"points", r.points},   {"promoted", r.promoted}};
    if (r.secondScoring)
        out["scoring"] = 2;
    out.update(Json{{"objectivesDone", r.objectivesDone},
                    {"objectivesTotal", r.objectivesTotal},
                    {"mulligansUsed", r.mulligansUsed},
                    {"rounds", r.rounds},
                    {"wins", r.wins},
                    {"podiums", r.podiums},
                    {"score", number(r.score)},
                    {"endedAt", number(r.endedAt)}});
    if (r.archive)
        out["archive"] = jsonOf(*r.archive);
    return withRest(std::move(out), r.other);
}

Career careerOf(const Json& from) {
    Members in(from);
    Career out;
    out.id = needed(in.text("id"), "a career's id");
    out.discipline =
        static_cast<Discipline>(needed(in.among("discipline", kDisciplineNames), "a career's discipline"));
    out.status = static_cast<Career::Status>(needed(in.among("status", kStatusNames), "a career's status"));
    const double seed = needed(in.number("seed"), "a career's seed");
    if (seed != std::trunc(seed) || std::abs(seed) > 9e15)
        throw Unreadable("a career's seed");
    out.seed = static_cast<std::int64_t>(seed);
    out.startedAt = in.number("startedAt").value_or(0.0);
    out.updatedAt = in.number("updatedAt").value_or(0.0);
    out.rivals = needed(in.list("rivals", rivalOf), "a career's rivals");
    out.history = needed(in.list("history", recordOf), "a career's history");
    in.leaveOut("season");
    if (const Json* season = in.object("season"))
        out.season = seasonOf(*season);
    out.choices = in.list("choices", textOf).value_or(Ids{});
    out.score = in.number("score").value_or(0.0);
    out.met = in.list("raced", textOf).value_or(Ids{});
    if (const Json* last = in.object("lastSeason"))
        out.lastSeason = seasonOf(*last);
    out.other = in.rest();
    // The screens and the rounds look the rivals up
    for (const std::optional<Season>* season : {&out.season, &out.lastSeason})
        if (*season &&
            std::ranges::any_of((*season)->grid, [&](const std::string& id) { return !out.rival(id); }))
            throw Unreadable("a rival that isn't there");
    return out;
}

Json jsonOf(const Career& c) {
    Json out{{"id", c.id},
             {"discipline", kDisciplineNames.at(static_cast<std::size_t>(c.discipline))},
             {"status", kStatusNames.at(static_cast<std::size_t>(c.status))},
             {"seed", c.seed},
             {"startedAt", number(c.startedAt)},
             {"updatedAt", number(c.updatedAt)},
             {"rivals", listOf(c.rivals, [](const Rival& r) { return jsonOf(r); })},
             {"history", listOf(c.history, [](const SeasonRecord& r) { return jsonOf(r); })},
             {"season", c.season ? jsonOf(*c.season) : Json(nullptr)},
             {"choices", c.choices},
             {"score", number(c.score)},
             {"raced", c.met}};
    if (c.lastSeason)
        out["lastSeason"] = jsonOf(*c.lastSeason);
    return withRest(std::move(out), c.other);
}

// ---- Careers of before the Scirocco had a series of its own

/// The Club Cup was raced in either car
std::string seriesNow(const std::string& series, const std::string& car) {
    constexpr std::string_view kClub = "clubCup_";
    return car == "vw-scirocco-gtx" && series.starts_with(kClub) && seriesOf(series) != nullptr
               ? "coupeCup_" + series.substr(kClub.size())
               : series;
}

void moveSeason(Season& season) {
    const std::string to = seriesNow(season.series, season.settings.car);
    if (to == season.series)
        return;
    season.series = to;
    if (season.started)
        return;
    const Ids& calendar = seriesOf(to)->calendar;
    const auto rounds =
        static_cast<std::size_t>(roundsFor(season.settings.length, static_cast<int>(calendar.size())));
    Ids circuits;
    for (const std::string& id : season.settings.circuits)
        if (std::ranges::find(calendar, id) != calendar.end())
            circuits.push_back(id);
    for (const std::string& id : calendar)
        if (std::ranges::find(circuits, id) == circuits.end())
            circuits.push_back(id);
    circuits.resize(std::min(rounds, circuits.size()));
    season.settings.circuits = std::move(circuits);
}

void moveToOwnSeries(Career& career) {
    for (std::optional<Season>* season : {&career.season, &career.lastSeason})
        if (*season)
            moveSeason(**season);
    for (SeasonRecord& record : career.history)
        record.series = seriesNow(record.series, record.car);
    const auto has = [&](const std::string& id) {
        return std::ranges::find(career.choices, id) != career.choices.end();
    };
    Ids choices;
    bool more = false;
    for (const Series& series : allSeries()) {
        const bool added = series.family == "coupeCup" && !has(series.id) && has("clubCup_" + series.region);
        more = more || added;
        if (added || has(series.id))
            choices.push_back(series.id);
    }
    if (more)
        career.choices = std::move(choices);
}

/// Ours to read, to keep aside, or nothing at all
enum class Kind { Read, Unread, None };
Kind kindOf(const Json& from) {
    if (!from.is_object() || !from.contains("id") || !from["id"].is_string() ||
        !from.contains("discipline") || !from["discipline"].is_string())
        return Kind::None;
    const auto list = [&](const char* name) { return from.contains(name) && from[name].is_array(); };
    if (std::ranges::find(kDisciplineNames, from["discipline"].get_ref<const std::string&>()) ==
        kDisciplineNames.end())
        return Kind::Unread;
    if (!list("rivals") || !list("history") || !from.contains("season"))
        return Kind::None;
    const Json& season = from["season"];
    if (season.is_null())
        return Kind::Read;
    if (!season.is_object() || !season.contains("seriesId") || !season["seriesId"].is_string())
        return Kind::None;
    return seriesOf(season["seriesId"].get_ref<const std::string&>()) != nullptr ? Kind::Read : Kind::Unread;
}

} // namespace

Career* CareerSave::find(std::string_view id) {
    const auto found = std::ranges::find(careers, id, &Career::id);
    return found != careers.end() ? &*found : nullptr;
}

void CareerSave::put(Career career) {
    active = career.id;
    Career* const had = find(career.id);
    if (had != nullptr)
        *had = std::move(career);
    else
        careers.push_back(std::move(career));
}

void CareerSave::remove(const std::string& id) {
    std::erase_if(careers, [&](const Career& c) { return c.id == id; });
    std::erase_if(unread, [&](const Unread& c) { return c.id == id; });
    if (std::ranges::find(removed, id) == removed.end())
        removed.push_back(id);
    if (active == id)
        active = careers.empty() ? std::nullopt : std::optional(careers.front().id);
}

std::optional<CareerSave> readCareers(std::string_view json) {
    Json from;
    try {
        from = Json::parse(jsonWithoutInfinities(std::string(json)));
    } catch (const Json::exception&) {
        return std::nullopt;
    }
    if (!from.is_object() || !from.contains("v") || from["v"] != 1 || !from.contains("runs") ||
        !from["runs"].is_array())
        return std::nullopt;
    Members in(from);
    CareerSave out;
    in.leaveOut("v");
    in.leaveOut("runs");
    in.leaveOut("removed");
    in.leaveOut("activeId");
    if (from.contains("removed") && from["removed"].is_array())
        for (const Json& id : from["removed"])
            if (id.is_string())
                out.removed.push_back(id.get<std::string>());
    for (const Json& career : from["runs"]) {
        const Kind kind = kindOf(career);
        if (kind == Kind::None ||
            std::ranges::find(out.removed, career["id"].get_ref<const std::string&>()) != out.removed.end())
            continue;
        if (kind == Kind::Read) {
            try {
                Career read = careerOf(career);
                moveToOwnSeries(read);
                settle(read);
                out.careers.push_back(std::move(read));
                continue;
            } catch (const Unreadable&) {
                // Damaged
            }
        }
        out.unread.push_back({career["id"].get<std::string>(), career.dump()});
    }
    if (from.contains("activeId") && from["activeId"].is_string())
        out.active = from["activeId"].get<std::string>();
    if (!out.active ||
        (out.find(*out.active) == nullptr &&
         std::ranges::find(out.unread, *out.active, &CareerSave::Unread::id) == out.unread.end()))
        out.active = out.careers.empty() ? std::nullopt : std::optional(out.careers.front().id);
    out.other = in.rest();
    return out;
}

std::string careersText(const CareerSave& save) {
    Json runs = listOf(save.careers, [](const Career& c) { return jsonOf(c); });
    for (const CareerSave::Unread& career : save.unread)
        runs.push_back(Json::parse(career.json));
    Json out{
        {"v", 1}, {"runs", std::move(runs)}, {"activeId", save.active ? Json(*save.active) : Json(nullptr)}};
    if (!save.removed.empty())
        out["removed"] = save.removed;
    return withRest(std::move(out), save.other).dump();
}

CareerFile::CareerFile(const std::filesystem::path& folder) : file_(folder / "career.json") {
    std::error_code error;
    if (!std::filesystem::exists(file_, error))
        return;
    const std::optional<std::string> text = contentsOf(file_, kMostRead);
    std::optional<CareerSave> read = text ? readCareers(*text) : std::nullopt;
    unreadable_ = !read;
    if (read)
        save_ = std::move(*read);
}

void CareerFile::write() {
    if (std::exchange(unreadable_, false)) {
        std::error_code error;
        std::filesystem::rename(file_, std::filesystem::path(file_) += ".unreadable", error);
        if (error)
            throw std::runtime_error("Can't move the unreadable " + file_.string() +
                                     " aside: " + error.message());
    }
    writeWhole(file_, careersText(save_));
}

} // namespace lcd::career
