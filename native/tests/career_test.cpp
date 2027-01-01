#include "career/career.hpp"
#include "career/career_file.hpp"
#include "career/career_score.hpp"
#include "career/catalogue.hpp"
#include "career/live_round.hpp"
#include "career/objectives.hpp"
#include "career/round_record.hpp"
#include "career_reference.hpp"
#include "content/game_content.hpp"
#include "sim/lap_recording.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

using namespace lcd;
using namespace lcd::career;

namespace {

using Json = nlohmann::json;
using Ids = std::vector<std::string>;

template <typename T, std::size_t N> T among(const std::array<std::string_view, N>& names, const Json& name) {
    const auto found = std::ranges::find(names, name.get<std::string>());
    REQUIRE(found != names.end());
    return static_cast<T>(found - names.begin());
}
constexpr std::array<std::string_view, 3> kDamage{"off", "reduced", "full"};

template <typename T> std::optional<T> maybe(const Json& from, const char* name) {
    return from.contains(name) && !from[name].is_null() ? std::optional(from[name].get<T>()) : std::nullopt;
}

Content without(const Json& missing) {
    Content out;
    for (const Series& series : allSeries()) {
        out.tracks.insert(series.calendar.begin(), series.calendar.end());
        out.cars.insert(series.cars.begin(), series.cars.end());
    }
    for (const std::string id : missing) {
        out.tracks.erase(id);
        out.cars.erase(id);
    }
    return out;
}

double lapOf(const std::string& id) {
    const auto n = static_cast<int>(id.size());
    return n % 7 == 3 ? 0.0 : 1500.0 + (n * 977 + id.front() * 131) % 12000;
}

/// As a save has it
Json jsonOf(const Career& career) {
    CareerSave save;
    save.careers.push_back(career);
    return Json::parse(careersText(save))["runs"][0];
}

Json jsonOf(const RacePlan& plan) {
    Json out{{"roundIndex", plan.round}, {"trackId", plan.track},
             {"laps", plan.laps},        {"pitStops", plan.stops},
             {"aiSkill", plan.skill},    {"damage", kDamage.at(static_cast<std::size_t>(plan.damage))},
             {"car", plan.car},          {"qualifying", plan.qualifying},
             {"drivers", Json::array()}};
    if (plan.following)
        out["adaptive"] = true;
    for (const RacePlan::Driver& driver : plan.drivers)
        out["drivers"].push_back({{"id", driver.id}, {"code", driver.code}});
    return out;
}

Json jsonOf(const std::vector<Standing>& standings) {
    Json out = Json::array();
    for (const Standing& s : standings)
        out.push_back({{"who", s.who},
                       {"points", s.points},
                       {"wins", s.wins},
                       {"podiums", s.podiums},
                       {"starts", s.starts},
                       {"best", s.best}});
    return out;
}

/// The web's summaries of a round, which hold what the save holds
Json jsonOf(const Recorded& recorded, const Career& after, const Career* base) {
    const RoundSummary& r = recorded.round;
    const Career& from = base != nullptr ? *base : after;
    Json race{{"kind", "race"},           {"runId", r.career},      {"seriesId", r.series},
              {"roundIndex", r.round},    {"rounds", r.rounds},     {"before", jsonOf(r.before)},
              {"after", jsonOf(r.after)}, {"promotion", r.promoted}};
    if (from.season && from.season->started)
        race["result"] = jsonOf(from)["season"]["rounds"][static_cast<std::size_t>(r.round)];
    else
        race["result"] =
            jsonOf(after)["history"].back()["archive"]["rounds"][static_cast<std::size_t>(r.round)];
    if (r.skill)
        race["adaptive"] = {{"from", r.skill->first}, {"to", r.skill->second}};
    Json out = Json::array({race});
    if (recorded.season) {
        constexpr std::array<const char*, 4> kOutcomes{"promoted", "complete", "retry", "over"};
        const Json record = jsonOf(after)["history"].back();
        out.push_back({{"kind", "season"},
                       {"runId", r.career},
                       {"end",
                        {{"record", record},
                         {"outcome", kOutcomes.at(static_cast<std::size_t>(recorded.season->outcome))},
                         {"alongside", record["archive"]["alongside"]},
                         {"parts", record["archive"]["parts"]}}}});
    }
    return out;
}

RaceOutcome outcomeOf(const Json& from) {
    RaceOutcome out;
    for (const Json& line : from["results"])
        out.lines.push_back({line["code"], line["isPlayer"], line["position"], line["dnf"] || line["dq"],
                             maybe<int>(line, "gridPosition"), maybe<int>(line, "lapsCompleted"),
                             maybe<double>(line, "bestLapMs"), line.value("penaltyS", 0.0)});
    out.laps = from["laps"];
    out.lapsLed = from["lapsLed"];
    out.cleanLaps = maybe<int>(from, "cleanLaps");
    out.meanPlace = maybe<double>(from, "avgPos");
    out.incidents = maybe<int>(from, "incidents");
    if (from.contains("realism"))
        out.realism = among<int>(kRealismOrder, from["realism"]);
    return out;
}

RacePace paceOf(const Json& from) {
    return {maybe<double>(from, "playerMedianMs"), maybe<double>(from, "fieldMedianMs"),
            maybe<double>(from, "playerQualifyingMs"), maybe<double>(from, "fieldQualifyingMedianMs"),
            from.value("qualifyingRefBase", 1.0)};
}

Json jsonOf(const ObjectiveProgress& p) {
    return {{"done", p.done},
            {"failed", p.failed},
            {"onPace", p.onPace},
            {"value", p.value ? Json(*p.value) : Json()}};
}

void checkPanel(const Career& career, const RacePlan& plan, const Json& step) {
    const Json& from = step["live"];
    LiveRound live;
    for (const Json& car : from["order"])
        live.order.push_back({car["code"], car["isPlayer"], car["out"]});
    live.grid = maybe<int>(from, "grid");
    live.place = from["position"];
    live.laps = from["laps"];
    live.lapsDone = from["lapsDone"];
    live.lapsLed = from["lapsLed"];
    live.fastestLap = from["fastestLap"];
    live.penalty = from["penaltyS"];
    live.stops = from["stopsRequired"];
    live.stopsMade = from["stopsMade"];
    const std::optional<LivePanel> panel = livePanel(career, plan, live);
    REQUIRE(panel);
    const Json& expected = step["panel"];
    REQUIRE(panel->objectives.size() == expected["objectives"].size());
    for (std::size_t i = 0; i < panel->objectives.size(); i++) {
        const LivePanel::Aim& aim = panel->objectives[i];
        const Json got{{"kind", kObjectiveNames.at(static_cast<std::size_t>(aim.objective.kind))},
                       {"target", aim.objective.target},
                       {"race", aim.race ? Json(*aim.race) : Json()},
                       {"season", jsonOf(aim.season)}};
        CHECK(sorted(got) == sorted(expected["objectives"][i]));
    }
    CHECK(panel->promoted == expected["promotion"]["places"]);
    CHECK(panel->standing == expected["promotion"]["standing"]);
    CHECK(panel->points == expected["promotion"]["points"]);
    REQUIRE(panel->stops.has_value() == !expected["stops"].is_null());
    if (panel->stops) {
        CHECK(panel->stops->first == expected["stops"]["required"]);
        CHECK(panel->stops->second == expected["stops"]["made"]);
    }
    CHECK(panel->counts == !expected["driving"].is_null());
}

/// One of the web's careers, step by step. Ends at the first that differs
void play(const Json& played) {
    const Content content = without(played["missing"]);
    if (played["steps"].empty()) {
        CHECK(startingSeries(among<Discipline>(kDisciplineNames, played["discipline"]), content).empty());
        return;
    }
    std::optional<Career> made = newCareer(among<Discipline>(kDisciplineNames, played["discipline"]),
                                           played["series"].get<std::string>(), content,
                                           played["seed"].get<std::int64_t>(), played["now"].get<double>());
    REQUIRE(made);
    Career& career = *made;
    std::optional<RacePlan> plan;
    std::optional<Recorded> recorded;
    std::size_t number = 0;
    for (const Json& step : played["steps"]) {
        const std::string op = step["op"];
        const double now = step["now"];
        CAPTURE(op);
        CAPTURE(number);
        number++;
        std::optional<bool> changed;
        if (op == "choose") {
            changed = chooseSeries(career, step["series"].get<std::string>(), content, now);
        } else if (op == "season") {
            const Json& patch = step["patch"];
            SeasonChange change{.mulligans = maybe<int>(patch, "mulligans"),
                                .car = maybe<std::string>(patch, "car")};
            if (patch.contains("length"))
                change.length = among<Length>(kLengthNames, patch["length"]);
            if (patch.contains("circuits"))
                change.circuits = patch["circuits"].get<Ids>();
            changed = changeSeason(career, change, content, now);
        } else if (op == "race") {
            const Json& patch = step["patch"];
            RaceChange change{.grid = maybe<int>(patch, "gridSize"),
                              .qualifying = maybe<int>(patch, "qualifying"),
                              .following = maybe<bool>(patch, "adaptive")};
            if (patch.contains("raceLength"))
                change.length = among<Length>(kLengthNames, patch["raceLength"]);
            if (patch.contains("aiLevel"))
                change.level = among<Level>(kLevelNames, patch["aiLevel"]);
            if (patch.contains("damage"))
                change.damage = among<DamageLevel>(kDamage, patch["damage"]);
            changed = changeRace(career, change, now);
        } else if (op == "older") {
            career.season->race.level = among<Level>(kLevelNames, step["level"]);
            if (!step["following"])
                career.season->followingSkill.reset();
            Career settled = career;
            settle(settled);
            CHECK(hashOf(jsonOf(settled)) == step["settled"]);
            if (step["hash"] == step["settled"])
                career = settled;
        } else if (op == "test") {
            const std::optional<TestPlace> at = testPlace(*career.season);
            REQUIRE(at);
            if (step["day"]["trackId"] != "chang")
                CHECK(Json(at->track) == step["at"]["trackId"]);
            const std::optional<TestAim> aim = testAim(career, step["usual"], step["base"]);
            REQUIRE(aim);
            CHECK(aim->lap == step["aim"]["ms"]);
            CHECK(aim->skill == step["aim"]["skill"]);
            const Json& day = step["day"];
            changed = addTestDay(career,
                                 {.track = day["trackId"],
                                  .car = day["car"],
                                  .laps = day["laps"],
                                  .best = maybe<double>(day, "bestMs"),
                                  .aim = maybe<double>(day, "targetMs"),
                                  .cleanLaps = maybe<int>(day, "cleanLaps")},
                                 now);
        } else if (op == "follow") {
            followTest(career, step["track"].get<std::string>(), step["car"].get<std::string>(),
                       {step["aim"]["ms"], step["aim"]["skill"]}, step["base"], now);
            const std::optional<Calibration> c = calibrationOf(*career.season);
            REQUIRE(c);
            constexpr std::array<const char*, 3> kKnown{"start", "almost", "ready"};
            CHECK(Json{{"adaptive", c->following},
                       {"skill", c->skill},
                       {"level", kLevelNames.at(static_cast<std::size_t>(c->level))},
                       {"state", kKnown.at(static_cast<std::size_t>(c->known))}} == step["calibration"]);
        } else if (op == "start") {
            changed = startSeason(career, step["known"] ? LapLength(lapOf) : LapLength(), now);
        } else if (op == "first scoring") {
            career.season->secondScoring = false;
        } else if (op == "mark") {
            plan = racePlan(career, lapOf, step["code"]);
            REQUIRE(plan);
            CHECK(sorted(jsonOf(*plan)) == sorted(step["plan"]));
            changed = markStarted(career, step["round"], now);
            if (step.contains("conditions")) {
                const auto got = [&](bool night) {
                    const Conditions c = roundConditions(career, career.season->series, step["round"], night);
                    return Json{{"weather", kWeatherNames.at(static_cast<std::size_t>(c.weather))},
                                {"timeOfDay", c.time}};
                };
                CHECK(got(step["conditions"]["timeOfDay"] == "night") == step["conditions"]);
            }
        } else if (op == "mulligan") {
            changed = spendMulligan(career, now);
        } else if (op == "record" || op == "retire") {
            CHECK(hashOf(jsonOf(standingsOf(*career.season))) == step["standings"]);
            if (step.contains("panel"))
                checkPanel(career, *plan, step);
            recorded =
                op == "retire"
                    ? fileRetirement(career, *plan, content, now)
                    : fileRound(career, *plan, outcomeOf(step["outcome"]),
                                step["pace"].is_null() ? std::nullopt : std::optional(paceOf(step["pace"])),
                                content, now);
            REQUIRE(recorded);
            changed = true;
            const Career* base = recorded->base ? &recorded->base->career : nullptr;
            CHECK(hashOf(jsonOf(*recorded, career, base)) == step["summaries"]);
            REQUIRE((base != nullptr) == !step["base"].is_null());
            if (base != nullptr)
                CHECK(hashOf(jsonOf(*base)) == step["base"]);
            const std::optional<RetryOffer> offer =
                retryOffer(recorded->round, career, recorded->base ? &*recorded->base : nullptr);
            REQUIRE(offer.has_value() == !step["offer"].is_null());
            if (offer) {
                CHECK(offer->left == step["offer"]["left"]);
                CHECK(offer->retries == step["offer"]["retries"]);
                CHECK(offer->share == step["offer"]["factorAfter"]);
            }
        } else if (op == "retry") {
            changed = takeRetry(career, recorded->round, recorded->base ? &*recorded->base : nullptr, now);
        } else {
            CHECK(op == "new");
        }
        if (changed)
            CHECK(*changed == step["changed"]);
        REQUIRE(hashOf(jsonOf(career)) == step["hash"]);
    }
    CHECK(sorted(jsonOf(career)) == sorted(Json::parse(played["save"].get<std::string>())["runs"][0]));
}

} // namespace

TEST_CASE("the career's ladders are the web's") {
    const Json& expected = careerReference()["series"];
    REQUIRE(allSeries().size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); i++) {
        const Series& s = allSeries()[i];
        const Json& e = expected[i];
        CAPTURE(s.id);
        CHECK(Json(s.id) == e["id"]);
        CHECK(Json(s.family) == e["family"]);
        CHECK(kDisciplineNames.at(static_cast<std::size_t>(s.discipline)) ==
              e["discipline"].get<std::string>());
        CHECK(s.tier == e["tier"]);
        CHECK(Json(s.region) == e.value("region", Json("")));
        CHECK(s.cars == e["cars"].get<Ids>());
        CHECK(s.calendar == e["calendar"].get<Ids>());
        CHECK(s.kilometres == e["raceKm"]);
        CHECK(s.grid == e["grid"]);
        CHECK(s.skill == e["skill"]);
        CHECK(s.promoteTop == e["promoteTop"]);
        CHECK(s.next == e["next"].get<Ids>());
        CHECK(s.last == e.value("final", false));
        CHECK(s.released == e["released"]);
        for (std::size_t l = 0; l < 4; l++) {
            const auto length = static_cast<Length>(l);
            CHECK(roundsFor(length, static_cast<int>(s.calendar.size())) == e["rounds"][l]);
            constexpr std::array kLaps{500.0, 2000.0, 4321.0, 13600.0};
            for (std::size_t k = 0; k < kLaps.size(); k++)
                CHECK(lapsFor(s, length, kLaps[k]) == e["laps"][l][k]);
            constexpr std::array kRaces{4, 5, 7, 8, 30};
            for (std::size_t k = 0; k < kRaces.size(); k++)
                CHECK(stopsFor(s, length, kRaces[k]) == e["stopsAt"][l][k]);
        }
        Career career;
        for (int k = 0; k < std::ssize(e["wet"]); k++) {
            career.seed = k * 999331;
            const Conditions c = roundConditions(career, s.id, k % 9, k % 5 == 4);
            CHECK(Json(std::string(kWeatherNames.at(static_cast<std::size_t>(c.weather))) + ' ' +
                       std::string(c.time)) == e["wet"][static_cast<std::size_t>(k)]);
        }
    }
    CHECK(seriesOf("none") == nullptr);
}

TEST_CASE("where a career starts and goes on, with some of the content missing") {
    const auto ids = [](const std::vector<const Series*>& series) {
        Ids out;
        for (const Series* s : series)
            out.push_back(s->id);
        return out;
    };
    for (const Json& e : careerReference()["contents"]) {
        const Content content = without(e["missing"]);
        for (std::size_t d = 0; d < 4; d++)
            CHECK(ids(startingSeries(static_cast<Discipline>(d), content)) == e["starts"][d].get<Ids>());
        for (std::size_t i = 0; i < allSeries().size(); i++)
            CHECK(ids(promotionChoices(allSeries()[i], content)) == e["next"][i].get<Ids>());
    }
}

TEST_CASE("a career's rivals are the web's for its seed") {
    for (const Json& e : careerReference()["rivals"]) {
        Career career;
        career.rivals = makeRivals(e["seed"].get<std::int64_t>());
        CHECK(sorted(jsonOf(career)["rivals"]) == sorted(e["rivals"]));
        const Rival& rival = career.rivals.front();
        CHECK(rival.codeAgainst("ZZZ") == rival.code);
        CHECK(rival.codeAgainst(rival.code) == rival.otherCode);
        CHECK(rival.codeAgainst("") == rival.code);
    }
}

TEST_CASE("whole careers, step by step as the web plays them") {
    for (const Json& played : careerReference()["careers"]) {
        const int seed = played["seed"].get<int>();
        CAPTURE(seed);
        play(played);
    }
}

TEST_CASE("a race's score, line by line") {
    const auto check = [](const RaceScore& got, const Json& e) {
        REQUIRE(got.lines.size() == e["lines"].size());
        for (std::size_t i = 0; i < got.lines.size(); i++) {
            const ScoreLine& line = got.lines[i];
            CHECK(Json{{"id", line.id},
                       {"kind", line.bonus ? "bonus" : "performance"},
                       {"points", line.points},
                       {"max", line.most ? Json(*line.most) : Json()}} == e["lines"][i]);
        }
        CHECK(got.performance == e["performance"]);
        CHECK(got.bonuses == e["bonuses"]);
        CHECK(got.total() == e["total"]);
        for (std::size_t i = 0; i < e["multParts"].size(); i++) {
            CHECK(kMultiplierNames.at(i) == e["multParts"][i]["id"].get<std::string>());
            CHECK(got.parts.at(i) == e["multParts"][i]["value"]);
        }
        CHECK(got.partsSum == e["multBase"]);
        CHECK(got.retries == e["retries"]);
        CHECK(got.retryShare == e["retryFactor"]);
        CHECK(got.multiplier == e["mult"]);
        CHECK(got.score == e["score"]);
        CHECK(got.following == e["adaptive"]);
        CHECK(got.second == (e["version"] == 2));
    };
    for (const Json& e : careerReference()["scores"]) {
        // Read as a save's round and race are
        Json run = Json::parse(careerReference()["open"].get<std::string>());
        run["runs"][0]["season"]["rounds"] = {e["round"]};
        run["runs"][0]["season"]["race"] = e["race"];
        const std::optional<CareerSave> save = readCareers(run.dump());
        REQUIRE(save);
        REQUIRE(save->careers.size() == 1);
        const RoundResult& round = *save->careers[0].season->rounds[0];
        RaceSettings race = save->careers[0].season->race;
        // What was settled as the save was read
        race.following = e["race"].contains("adaptive");
        race.level = among<Level>(kLevelNames, e["race"]["aiLevel"]);
        const int skill = e["skill"];
        check(secondScore(round, race, skill, round.skill), e["now"]);
        check(scoreOf(round, true, race, skill), e["filed"]);
        check(scoreOf(round, false, race, skill), e["first"]);
    }
}

TEST_CASE("the career's cars and circuits are known without their files") {
    CHECK(allCircuits().size() == 38);
    CHECK(allCars().size() == 28);
    const Content& whole = wholeContent();
    for (const Series& s : allSeries()) {
        CHECK(contentOf(s, whole).calendar == s.calendar);
        CHECK(contentOf(s, whole).cars == s.cars);
    }
    const CircuitFacts* chang = circuitFacts("chang");
    REQUIRE(chang != nullptr);
    CHECK(chang->name == "Chang International Circuit");
    CHECK(chang->length == lapLengthOf("chang"));
    CHECK(chang->turns == 10);
    CHECK(chang->outline);
    int night = 0;
    for (const CircuitFacts& c : allCircuits()) {
        CHECK(c.length > 1000.0);
        CHECK(c.outline.has_value() == !c.id.starts_with("rwanda"));
        night += c.night ? 1 : 0;
    }
    CHECK(night == 2);
    CHECK(carFacts("liana")->title == "Suzuki Liana 1.6");
    CHECK(carFacts("audi-r8-hit") == nullptr);
    CHECK(circuitFacts("nordschleife") == nullptr);
    CHECK(lapLengthOf("nordschleife") == 0.0);
}

TEST_CASE("what of the career can be driven here") {
    GameContent game;
    Career career = *newCareer(Discipline::Road, "clubCup_europe", wholeContent(), 3, 1000.0);
    const std::string car = career.season->settings.car;
    const std::string first = career.season->settings.circuits[0];
    // Nothing of it installed: it opens all the same, and says what is missing
    CHECK(missingFor(career, Installed(game)) == Missing{car, first});

    // As a download would list them
    ContentCar here;
    here.id = car;
    game.cars.push_back(here);
    CHECK(missingFor(career, Installed(game)) == Missing{"", first});
    ContentTrack there;
    there.id = first;
    game.tracks.push_back(there);
    CHECK_FALSE(missingFor(career, Installed(game)));
    game.cars[0].notDrivable = "a hybrid";
    CHECK(missingFor(career, Installed(game)) == Missing{car, ""});

    // As the package that ships or is downloaded names them; not while it is only offered
    const std::optional<std::string> asCar = contentIdOf(true, car);
    const std::optional<std::string> asTrack = contentIdOf(false, first);
    REQUIRE(asCar);
    REQUIRE(asTrack);
    CHECK(asCar->starts_with("mod:"));
    CHECK(asTrack->starts_with("mod:"));
    CHECK_FALSE(contentIdOf(true, first));
    CHECK_FALSE(contentIdOf(false, "no such circuit"));
    GameContent packaged;
    ContentCar packagedCar;
    packagedCar.id = *asCar;
    packagedCar.offer = ContentOffer{};
    packaged.cars.push_back(packagedCar);
    ContentTrack packagedTrack;
    packagedTrack.id = *asTrack;
    packaged.tracks.push_back(packagedTrack);
    CHECK(missingFor(career, Installed(packaged)) == Missing{car, ""});
    CHECK(Installed(packaged).circuit(first) == *asTrack);
    packaged.cars[0].offer.reset();
    CHECK_FALSE(missingFor(career, Installed(packaged)));
    CHECK(Installed(packaged).car(car) == *asCar);

    // Others in their places
    game.cars[0].id = "mod:a/b";
    game.cars[0].notDrivable.reset();
    game.tracks[0].id = "test_pad";
    Installed installed(game);
    CHECK_FALSE(installed.car(car));
    CHECK(installed.standIn("nothing", game) != "");
    const Json names{{"cars", {{car, "mod:a/b"}, {"tank", "mod:a/b"}}},
                     {"circuits", {{first, "test_pad"}, {"vir", "moon"}}}};
    CHECK(installed.standIn(names.dump(), game) == "tank: not of the career, vir: no moon here");
    CHECK(installed.car(car) == "mod:a/b");
    CHECK(installed.circuit(first) == "test_pad");
    CHECK_FALSE(installed.circuit("vir"));
    CHECK_FALSE(missingFor(career, installed));

    // The next round's circuit is another
    REQUIRE(startSeason(career, lapLengthOf, 1000.0));
    REQUIRE(fileRetirement(career, *racePlan(career, lapLengthOf, "ZZZ"), wholeContent(), 5000.0));
    CHECK(missingFor(career, installed) == Missing{"", career.season->settings.circuits[1]});
    career.season.reset();
    CHECK_FALSE(missingFor(career, installed));
}

TEST_CASE("another try is later than the copy it replaces") {
    const Content content = without(Json::array());
    Career career = *newCareer(Discipline::Road, "clubCup_europe", content, 3, 1000.0);
    REQUIRE(startSeason(career, lapOf, 1000.0));
    const std::optional<Recorded> filed =
        fileRetirement(career, *racePlan(career, lapOf, "ZZZ"), content, 5000.0);
    REQUIRE(filed);
    Career other = career;
    REQUIRE(takeRetry(career, filed->round, nullptr, 2000.0));
    CHECK(career.updatedAt == 5001.0);
    CHECK_FALSE(takeRetry(career, filed->round, nullptr, 2000.0));
    // Mulligans that an older version counted on another round
    Career old = career;
    old.season->retriesFor = 3;
    REQUIRE(markStarted(old, 0, 3000.0));
    CHECK_FALSE(old.season->retries);
    CHECK_FALSE(old.season->retriesFor);
    CHECK(career.season->retries == 1);
    // Another career, or none left
    other.season->mulligansUsed = other.season->settings.mulligans;
    CHECK(retryOffer(filed->round, other, nullptr)->left == 0);
    CHECK_FALSE(takeRetry(other, filed->round, nullptr, 2000.0));
    other.id = "other";
    CHECK_FALSE(retryOffer(filed->round, other, nullptr));
}

TEST_CASE("nothing happens to a career that isn't there yet") {
    Career career;
    const Content content = without(Json::array());
    CHECK_FALSE(changeSeason(career, {}, content, 1.0));
    CHECK_FALSE(changeRace(career, {}, 1.0));
    CHECK_FALSE(startSeason(career, lapOf, 1.0));
    CHECK_FALSE(spendMulligan(career, 1.0));
    CHECK_FALSE(retryRound(career, 0.0, 1.0));
    CHECK_FALSE(markStarted(career, 0, 1.0));
    CHECK_FALSE(addTestDay(career, {.track = "chang", .car = "liana", .laps = 1}, 1.0));
    CHECK_FALSE(racePlan(career, lapOf, "ZZZ"));
    CHECK_FALSE(endSeason(career, content, 1.0));
    CHECK(career == Career{});
    CHECK_FALSE(newCareer(Discipline::Road, "gte", content, 1, 1.0));
    CHECK_FALSE(newSeason(career, "none", content, 1, nullptr));
}

TEST_CASE("every car and circuit of the career is a package's, that ships or can be downloaded") {
    for (const CarFacts& c : allCars()) {
        INFO(c.id);
        CHECK(contentIdOf(true, c.id).value_or("").starts_with("mod:"));
    }
    for (const CircuitFacts& c : allCircuits()) {
        INFO(c.id);
        CHECK(contentIdOf(false, c.id).value_or("").starts_with("mod:"));
    }
}
