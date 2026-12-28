// What the HUD says about a race against the web's (tests/race_feed_reference.json, from
// tools/race-feed-reference.ts)
#include "hud/race_control.hpp"
#include "hud/race_feed.hpp"
#include "hud/race_tables.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>

namespace {

using namespace lcd;
using namespace lcd::hud;
using Json = nlohmann::json;

const Json& feedReference() {
    static const Json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/race_feed_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

constexpr double kLap = 420.0;
const std::vector<std::string> kCodes{"ABA", "BEB", "CIC", "DOD", "EFE", "FUF",
                                      "GAG", "HEH", "IKI", "JOJ", "KUK", "LAL"};

template <class T> std::optional<T> maybe(const Json& value) {
    return value.is_null() ? std::nullopt : std::optional(value.get<T>());
}

RaceState raceIn(const Json& made) {
    RaceState out;
    const auto phase = made["phase"].get<std::string>();
    out.phase = phase == "lights"   ? RaceState::Phase::Lights
                : phase == "racing" ? RaceState::Phase::Racing
                                    : RaceState::Phase::Finished;
    out.lap = made["lap"].get<int>();
    out.laps = maybe<int>(made["laps"]);
    out.timeLeft = maybe<double>(made["left"]);
    if (made["forming"].get<bool>())
        out.formation = Formation{};
    const Json& flags = made["flags"];
    out.yellow = static_cast<Yellow>(flags["yellow"].get<int>());
    if (const Json& it = flags["vsc"]; !it.is_null())
        out.safetyCar = SafetyCar::Shown{
            .ending = it[1].get<int>() != 0, .spare = it[0].get<double>(), .grace = it[2].get<double>()};
    if (const Json& it = flags["blue"]; !it.is_null())
        out.blue = BlueFlags::Shown{it[0].get<std::size_t>(), it[1].get<int>() != 0};
    for (const Json& c : made["cars"]) {
        RaceState::Standing it;
        const int marks = c[6].get<int>();
        it.car = c[0].get<std::size_t>();
        it.player = c[1].get<int>() != 0;
        it.grid = c[2].get<std::size_t>();
        it.lap = c[3].get<int>();
        it.gap = c[4].get<double>();
        it.interval = maybe<double>(c[5]);
        it.finished = (marks & 1) != 0;
        it.out = (marks & 2) != 0;
        it.disqualified = (marks & 4) != 0;
        it.inPits = (marks & 8) != 0;
        it.best = maybe<double>(c[7]);
        it.last = maybe<double>(c[8]);
        it.penalty = c[9].get<double>();
        it.s = c[10].get<double>();
        it.distance = c[11].get<double>();
        it.stops = c[12].get<int>();
        if (!c[13].is_null())
            it.box = {.done = c[13][0].get<double>(), .total = c[13][1].get<double>()};
        it.tyres = static_cast<CompoundSlot>(c[14].get<int>());
        out.order.push_back(it);
        if (it.player)
            out.position = out.order.size();
    }
    const auto split = [](const Json& s) {
        return s.is_null()
                   ? std::nullopt
                   : std::optional(Split{s[0].get<std::size_t>(), s[1].get<double>(), maybe<double>(s[2])});
    };
    out.splits = {split(made["splits"][0]), split(made["splits"][1])};
    return out;
}

Json shown(const RaceEvent& event) {
    constexpr std::array kKinds{"pitStop", "fastestLap", "newLeader", "retired", "winner"};
    Json out{{"kind", kKinds[static_cast<std::size_t>(event.kind)]},
             {"car", event.car},
             {"isPlayer", event.player}};
    if (event.kind == RaceEvent::Kind::NewLeader)
        out["lap"] = event.lap;
    if (event.kind == RaceEvent::Kind::FastestLap)
        out["lapMs"] = event.lapMs;
    if (event.kind == RaceEvent::Kind::PitStop) {
        if (event.stationary)
            out["stationaryS"] = *event.stationary;
        out["compound"] = kCompoundSlotNames[static_cast<std::size_t>(event.tyres)];
    }
    return out;
}

Json shown(const std::optional<BattleForecast>& forecast) {
    using Kind = BattleForecast::Kind;
    if (!forecast)
        return nullptr;
    switch (forecast->kind) {
    case Kind::Attacking:
        return {{"kind", "attacking"}};
    case Kind::Closing:
        return {{"kind", "closing"},
                {"rateS", forecast->rate},
                {"catchLaps", forecast->laps ? Json(*forecast->laps) : Json(nullptr)}};
    case Kind::PullingAway:
        return {{"kind", "pullingAway"}, {"rateS", forecast->rate}};
    case Kind::Stable:
        return {{"kind", "stable"}};
    }
    return nullptr;
}

/// The player's best lap as the reference made it
LapDeltaTracker lapOf(double every) {
    LapDeltaTracker out(kLap);
    const auto at = [every](double s) { return std::floor(s * every + std::fmod(s, 70.0) * 5.0 + 0.5); };
    for (int lap = 1; lap <= 3; lap++)
        for (double s = 0.0; s < kLap; s += 5.0) {
            LapSample sample;
            sample.lapCount = lap;
            if (lap > 1)
                sample.lastLapTimeMs = sample.bestLapTimeMs = at(kLap);
            sample.trackDistanceM = s;
            sample.currentLapTimeMs = at(s);
            out.update(sample);
        }
    return out;
}

/// The texts of a row, without the empty ones
Json texts(std::initializer_list<std::string> parts) {
    Json out = Json::array();
    for (const std::string& part : parts)
        if (!part.empty())
            out.push_back(part);
    return out;
}

std::string counter(std::string text) {
    // The web says "1 laps"
    return text == "1 lap" ? "1 laps" : text;
}

} // namespace

TEST_CASE("a race's cards, battles and last lap are the web's") {
    std::size_t cards = 0;
    std::size_t battlesSeen = 0;
    std::size_t cues = 0;
    int k = 0;
    for (const Json& made : feedReference()["races"]) {
        CAPTURE(k);
        k++;
        RaceEventDetector detector;
        RaceCards queue;
        BattleTracker battles;
        FinalLapCue cue;
        int f = 0;
        for (const Json& frame : made["frames"]) {
            CAPTURE(f);
            f++;
            const RaceState race = raceIn(frame["race"]);
            const double now = frame["nowMs"].get<double>();
            queue.push(detector.update(race, now), now);
            const auto& card = queue.current(now, frame["hold"].get<bool>());
            Json cardShown;
            if (card) {
                cardShown = {{"id", card->id}, {"startMs", card->since}, {"event", shown(card->event)}};
                cards++;
            }
            REQUIRE(cardShown == frame["card"]);
            const auto battle = battles.update(race, now, made["own"].get<bool>());
            Json battleShown;
            if (battle) {
                battleShown = {{"id", battle->id},       {"position", battle->position},
                               {"ahead", battle->ahead}, {"behind", battle->behind},
                               {"gapS", battle->gap},    {"forecast", shown(battle->forecast)}};
                battlesSeen++;
            }
            REQUIRE(battleShown == frame["battle"]);
            const FinalLap last = finalLap(race);
            CHECK(last.race == frame["final"]["race"].get<bool>());
            CHECK(last.player == frame["final"]["player"].get<bool>());
            const bool called = cue.update(&race, now);
            CHECK(called == frame["cue"].get<bool>());
            cues += called ? 1 : 0;
            CHECK(raceLapsToGo(&race, 0.375) == maybe<double>(frame["toGo"]));
        }
        CHECK_FALSE(cue.update(nullptr, 0.0));
    }
    CHECK(cards > 500);
    CHECK(battlesSeen > 300);
    CHECK(cues > 50);
    for (const Json& it : feedReference()["forecasts"]) {
        CAPTURE(it.dump());
        CHECK(shown(battleForecast(it["gaps"].get<std::vector<double>>(), it["now"].get<double>(),
                                   it["left"].get<int>())) == it["forecast"]);
    }
}

TEST_CASE("the order window and the menu's race sheets say what the web's do") {
    std::size_t windows = 0;
    std::size_t relatives = 0;
    std::size_t plates = 0;
    std::size_t chips = 0;
    std::size_t standings = 0;
    int k = 0;
    for (const Json& made : feedReference()["races"]) {
        CAPTURE(k);
        k++;
        const double every = made["every"].get<double>();
        const std::optional<LapDeltaTracker> best = every > 0.0 ? std::optional(lapOf(every)) : std::nullopt;
        GapTrends trends;
        int f = 0;
        for (const Json& frame : made["frames"]) {
            CAPTURE(f);
            f++;
            const RaceState race = raceIn(frame["race"]);
            std::vector<RelativeCar> cars;
            if (frame.contains("run")) {
                cars = relativeCars(race, frame["s"].get<double>(), frame["speed"].get<double>(), kLap,
                                    best ? &*best : nullptr);
                trends.update(cars, race.lap, frame["run"].get<std::uint64_t>());
            }
            if (const auto want = frame.find("relative"); want != frame.end()) {
                relatives++;
                const RelativeSheet sheet = relativeSheet(cars, trends, kCodes);
                REQUIRE(sheet.rows.size() == (*want)["rows"].size());
                for (std::size_t i = 0; i < sheet.rows.size(); i++) {
                    const RelativeSheet::Row& row = sheet.rows[i];
                    const Json& theirs = (*want)["rows"][i];
                    CHECK(texts({std::to_string(row.position), kCodes[row.car], row.laps,
                                 row.inPits ? "Pit" : "", row.gap, row.trend}) == theirs["texts"]);
                    CHECK(row.close == theirs["close"].get<int>());
                    CHECK(row.good == theirs["good"].get<bool>());
                }
                CHECK(texts({sheet.ahead, sheet.behind}) == (*want)["foot"]);
                CHECK(sheet.catching == (*want)["catching"].get<bool>());
                CHECK(sheet.caught == (*want)["caught"].get<bool>());
                const std::array<std::string, 2> next = relativeSummary(cars, kCodes);
                for (std::size_t i = 0; i < 2; i++) {
                    const Json& near = (*want)["nearest"][i];
                    CHECK(next[i] == (near.is_null() ? std::string()
                                                     : kCodes[near[0].get<std::size_t>()] + " " +
                                                           formatGap(near[1].get<double>())));
                }
            }
            const Json& notice = frame["notice"];
            const auto chip = flagChip(race.yellow, race.blue,
                                       notice["all"].get<bool>() ? RaceMessages::All : RaceMessages::Penalties,
                                       [](std::size_t car) { return kCodes[car]; });
            if (race.safetyCar) {
                plates++;
                const SafetyCarPlate plate = safetyCarPlate(*race.safetyCar);
                CHECK(texts({plate.word, plate.spare, plate.cue}) == notice["texts"]);
                CHECK(plate.danger == notice["urgent"].get<bool>());
                CHECK(plate.tooFast == notice["loss"].get<bool>());
            } else if (chip) {
                chips++;
                constexpr std::array kBadges{"Yellow flag", "Double yellow", "Blue flag"};
                CHECK(texts({kBadges[static_cast<std::size_t>(chip->flag)], chip->text}) == notice["texts"]);
                CHECK(chip->urgent == notice["urgent"].get<bool>());
            } else {
                CHECK(notice["texts"].empty());
            }
            if (const auto want = frame.find("order"); want != frame.end()) {
                windows++;
                const RaceHeader header = raceHeader(race);
                CHECK(texts({"Race", counter(header.counter), header.of, header.word, header.note}) == (*want)["header"]);
                using Flag = RaceHeader::Flag;
                const std::string tone = header.flag == Flag::None    ? ""
                                         : header.flag == Flag::Green ? "bg-lc-green"
                                         : header.flag == Flag::Finish || header.flag == Flag::FinalLap
                                             ? "bg-lc-chalk"
                                         : header.flag == Flag::Blue ? "bg-lc-cyan"
                                         : header.flag == Flag::Yellow || header.flag == Flag::DoubleYellow ||
                                                 header.flag == Flag::SafetyCar
                                             ? "bg-lc-amber"
                                             : "bg-lc-loss";
                CHECK(tone == (*want)["tone"].get<std::string>());
                CHECK(header.lastLap == (*want)["lit"].get<bool>());
                const OrderWindow window =
                    orderWindow(race, (*want)["gaps"] == "leader" ? GapsTo::Leader : GapsTo::Player);
                CHECK(window.broken == (*want)["broken"].get<bool>());
                REQUIRE(window.rows.size() == (*want)["rows"].size());
                for (std::size_t i = 0; i < window.rows.size(); i++) {
                    const OrderRow& row = window.rows[i];
                    const Json& theirs = (*want)["rows"][i];
                    CHECK(
                        texts({std::to_string(row.position), kCodes[row.car],
                               row.penalty > 0.0 ? "+" + std::to_string(static_cast<int>(row.penalty)) + " s"
                                                 : "",
                               row.gap, row.last}) == theirs["texts"]);
                    CHECK(row.trend == theirs["trend"].get<int>());
                    CHECK(row.out == theirs["out"].get<bool>());
                }
            }
            if (const auto want = frame.find("standings"); want != frame.end()) {
                standings++;
                const StandingsSheet sheet = standingsSheet(race, (*want)["scroll"].get<int>(), kCodes);
                CHECK(sheet.broken == (*want)["broken"].get<bool>());
                REQUIRE(sheet.rows.size() == (*want)["rows"].size());
                for (std::size_t i = 0; i < sheet.rows.size(); i++) {
                    const StandingsSheet::Row& row = sheet.rows[i];
                    const Json& theirs = (*want)["rows"][i];
                    CHECK(texts({std::to_string(row.position),
                                 row.gained == 0 ? "–" : std::to_string(std::abs(row.gained)),
                                 kCodes[row.car], row.stops, row.best, row.gap}) == theirs["texts"]);
                    // On the player's own row it has no colour in the web
                    CHECK((row.fastest && !row.player) == theirs["fastest"].get<bool>());
                }
                CHECK(texts({sheet.fastest.empty() ? "" : "Fastest", sheet.fastest, sheet.range}) ==
                      (*want)["foot"]);
            }
        }
    }
    CHECK(windows > 700);
    CHECK(relatives > 700);
    CHECK(plates > 200);
    CHECK(chips > 300);
    CHECK(standings > 900);
}

TEST_CASE("a race's result page says what the web's does") {
    constexpr std::array kReasons{OutReason::Collision, OutReason::Wall, OutReason::Suspension,
                                  OutReason::Damage, OutReason::TrackLimits};
    for (const Json& made : feedReference()["results"]) {
        CAPTURE(made.dump());
        std::vector<RaceResult> results;
        for (const Json& r : made["rows"]) {
            RaceResult it;
            it.car = r[0].get<std::size_t>();
            it.player = r[1].get<int>() != 0;
            it.grid = r[2].get<std::size_t>();
            it.time = maybe<double>(r[3]);
            it.gap = maybe<double>(r[4]);
            it.lapsDown = r[5].get<int>();
            it.laps = r[6].get<int>();
            it.best = maybe<double>(r[7]);
            it.penalty = r[8].get<double>();
            it.out = r[9].get<int>() != 0;
            it.disqualified = r[10].get<int>() != 0;
            if (!r[11].is_null())
                it.why = kReasons[r[11].get<std::size_t>()];
            results.push_back(it);
        }
        const ResultSheet sheet = resultSheet(results, made["laps"].get<int>(), made["final"].get<bool>());
        CHECK(texts({sheet.out, sheet.out.empty() ? "" : " · ", "TRACK", sheet.badge, sheet.laps,
                     sheet.state}) == made["header"]);
        const ResultSheet::Row* const mine = sheet.mine();
        REQUIRE(mine != nullptr);
        const auto places = [](std::optional<int> gained) {
            if (!gained || *gained == 0)
                return std::array{std::string(gained ? "=" : "-"), std::string()};
            const int n = std::abs(*gained);
            return std::array{std::to_string(n), std::to_string(n) + (n == 1 ? " place " : " places ") +
                                                     (*gained > 0 ? "gained" : "lost")};
        };
        const bool lost = !sheet.out.empty();
        const auto moved = places(mine->gained);
        CHECK(texts({sheet.place, lost ? "" : sheet.place, sheet.detail, moved[0], moved[1], sheet.started,
                     mine->best, mine->fastest ? "Fastest lap" : "Best lap"}) == made["summary"]);
        REQUIRE(sheet.rows.size() == made["table"].size());
        for (std::size_t i = 0; i < sheet.rows.size(); i++) {
            const ResultSheet::Row& row = sheet.rows[i];
            const Json& theirs = made["table"][i];
            const Json& words = theirs["texts"];
            const auto says = [&](const std::string& text) {
                return std::ranges::find(words, Json(text)) != words.end();
            };
            CHECK(says("P" + std::to_string(row.position)));
            CHECK(says(kCodes[row.car]));
            CHECK(says(std::to_string(row.laps)));
            CHECK(says(row.time));
            CHECK(says(row.best));
            CHECK((row.why.empty() || says(row.why)));
            CHECK((!row.gained || *row.gained == 0 || says(std::to_string(std::abs(*row.gained)))));
            CHECK(row.fastest == theirs["fastest"].get<bool>());
            CHECK((row.tone == ResultSheet::Row::Tone::Lost) == theirs["loss"].get<bool>());
        }
    }
}

namespace {

/// Two cars after each other on the third of ten laps, the first of them two seconds ahead
RaceState two() {
    RaceState race;
    race.phase = RaceState::Phase::Racing;
    race.laps = 10;
    race.lap = 3;
    for (const std::size_t car : {std::size_t{0}, std::size_t{1}}) {
        RaceState::Standing it;
        it.car = car;
        it.player = car == 1;
        it.lap = 3;
        it.distance = 5000.0 - 50.0 * static_cast<double>(car);
        it.s = 400.0 - 50.0 * static_cast<double>(car);
        it.gap = 2.0 * static_cast<double>(car);
        it.interval = it.gap;
        race.order.push_back(it);
    }
    race.position = 2;
    return race;
}

} // namespace

TEST_CASE("a race's news keep to their limits") {
    RaceState race = two();
    RaceEventDetector news;
    race.order[0].best = 90000.0;
    CHECK(news.update(race, 0.0).empty());
    // Faster by half a millisecond is no other time
    race.order[1].best = 89999.6;
    CHECK(news.update(race, 100.0).empty());
    race.order[1].best = 89999.4;
    const auto faster = news.update(race, 200.0);
    REQUIRE(faster.size() == 1);
    CHECK(faster[0].kind == RaceEvent::Kind::FastestLap);
    CHECK(faster[0].lapMs == 89999.4);

    // Back by up to 30 m is the same race, by more another, whose retired cars are no news
    race.order[0].distance -= 30.0;
    race.order[1].out = true;
    CHECK(news.update(race, 300.0).size() == 1);
    race.order[0].distance -= 1.0;
    race.order[0].out = true;
    CHECK(news.update(race, 400.0).empty());
}

TEST_CASE("a battle breaks at 1.6 s") {
    for (const auto& [gap, lasts] : {std::pair{1.6, true}, {1.61, false}}) {
        CAPTURE(gap);
        RaceState race = two();
        BattleTracker battles;
        race.order[1].interval = race.order[1].gap = 0.8;
        for (const double now : {0.0, 1500.0, 3000.0, 3100.0})
            static_cast<void>(battles.update(race, now, true));
        REQUIRE(battles.update(race, 3200.0, true).has_value());
        race.order[1].interval = race.order[1].gap = gap;
        CHECK(battles.update(race, 3300.0, true).has_value() == lasts);
    }
}

TEST_CASE("the laps to go stay within the race") {
    RaceState race = two();
    CHECK(raceLapsToGo(&race, 0.25) == 7.75);
    CHECK(raceLapsToGo(&race, -0.2) == 8.0);
    CHECK(raceLapsToGo(&race, 1.2) == 7.0);
    race.lap = 12;
    CHECK(raceLapsToGo(&race, 0.5) == 0.0);
    race.laps.reset();
    CHECK(!raceLapsToGo(&race, 0.5));
    CHECK(!raceLapsToGo(nullptr, 0.5));
}

TEST_CASE("the map has the race's other cars, the leader last") {
    RaceState race = two();
    race.order.insert(race.order.begin() + 1, race.order[0]);
    race.order[1].car = 2;
    race.order[1].out = true;
    race.order[1].s = 100.0;
    // To the nearest whole lap of the player's
    const auto me = std::ranges::find(race.order, true, &RaceState::Standing::player);
    REQUIRE(me != race.order.end());
    me->distance = 1000.0;
    race.order[0].distance = 2700.0;
    race.order[1].distance = 300.0;
    race.order[1].inPits = true;
    const std::vector<MapCar> cars = mapCars(race, 800.0);
    REQUIRE(cars.size() == 2);
    CHECK(cars[0].car == 2);
    CHECK(cars[0].position == 2);
    CHECK(cars[0].progress == 0.125);
    CHECK(cars[0].out);
    CHECK(cars[1].car == 0);
    CHECK(cars[1].position == 1);
    CHECK(cars[1].progress == 0.5);
    CHECK(!cars[1].out);
    CHECK(cars[0].inPits);
    CHECK(!cars[1].inPits);
    CHECK(!cars[0].leads);
    CHECK(cars[1].leads);
    CHECK(cars[0].laps == -1);
    CHECK(cars[1].laps == 2);
}
