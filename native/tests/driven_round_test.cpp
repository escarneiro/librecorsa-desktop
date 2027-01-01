#include "career/career_file.hpp"
#include "career/driven_round.hpp"
#include "content/player_settings.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <fstream>
#include <vector>

using namespace lcd;
using namespace lcd::career;

namespace {

using Json = nlohmann::json;

Json read(const char* name) {
    std::ifstream in(std::string(LCD_REPOSITORY "/native/tests/") + name);
    return Json::parse(in);
}

/// A season with a round to drive
Career underWay(const char* state = "raceweek-fixed-high") {
    const auto save = readCareers(read("career_states.json")["states"][state]["save"].dump());
    REQUIRE(save);
    for (const Career& it : save->careers)
        if (it.season && it.season->nextRound())
            return it;
    FAIL("no round to drive");
    return {};
}

career::RacePlan planOf(const Career& career, const std::string& code = "ME") {
    const auto plan = racePlan(career, [](const std::string&) { return 4000.0; }, code);
    REQUIRE(plan);
    return *plan;
}

std::vector<std::string> codesOf(const career::RacePlan& plan) {
    std::vector<std::string> out;
    for (const career::RacePlan::Driver& it : plan.drivers)
        out.push_back(it.code);
    out.emplace_back("ME");
    return out;
}

} // namespace

TEST_CASE("what a round does to the championship is what the web's podium says") {
    const Json save = read("career_states.json");
    int races = 0;
    for (const Json& it : read("driven_round_reference.json")) {
        auto state = readCareers(save["states"][it["state"].get<std::string>()]["save"].dump());
        REQUIRE(state);
        const Career* career = state->find(it["id"].get<std::string>());
        REQUIRE(career);
        const career::RacePlan plan = planOf(*career);
        const std::vector<std::string> codes = codesOf(plan);
        for (const Json& race : it["races"]) {
            CAPTURE(it["state"].dump());
            CAPTURE(race.dump());
            std::vector<RaceResult> results;
            for (const Json& car : race["cars"]) {
                const auto at = std::ranges::find(codes, car[0].get<std::string>()) - codes.begin();
                RaceResult result;
                result.car = static_cast<std::size_t>(at);
                result.player = result.car + 1 == codes.size();
                result.out = car[2];
                result.disqualified = car[3];
                if (!car[1].get<bool>() && !result.out)
                    result.time = 100.0;
                results.push_back(result);
            }
            const auto ours = championshipAfter(*career->season, plan, results, codes, race["final"]);
            REQUIRE(ours);
            const Json& board = race["board"];
            CHECK(ours->points == board["points"].get<int>());
            CHECK(ours->total == board["total"].get<int>());
            CHECK((ours->place ? Json(*ours->place) : Json()) == board["position"]);
            CHECK((ours->was ? Json(*ours->was) : Json()) == board["was"]);
            races++;
        }
    }
    CHECK(races > 200);
    const Career career = underWay();
    CHECK(!championshipAfter(*career.season, planOf(career), std::vector<RaceResult>(2), {}, true));
}

TEST_CASE("a round is raced on its own terms") {
    const Career career = underWay();
    career::RacePlan plan = planOf(career);
    plan.stops = 1;
    plan.qualifying = 10;
    PlayerSettings own;
    own.aiSkill = 33.0;
    own.autoGearbox = false;
    own.race.launch = "manual";
    own.race.length = "time";
    own.race.laps = 7;
    own.race.opponents = 2;
    own.race.grid = "front";
    own.race.aiGrid = "reversed";
    own.race.start = "rolling";
    own.race.aggression = "hard";
    own.race.damage = plan.damage == DamageLevel::Off ? "full" : "off";
    own.race.trackLimits = "off";
    own.race.rulePreset = "open_wheel";
    own.race.fuelUse = true;
    const RaceSetup setup = roundSetup(plan, own, "GT3");
    CHECK(setup.length == RaceSetup::Length::Laps);
    CHECK(setup.laps == plan.laps);
    CHECK(setup.opponents == static_cast<int>(plan.drivers.size()));
    CHECK(setup.place == RaceSetup::Place::Back);
    CHECK(setup.order == RaceSetup::Order::Qualifying);
    CHECK(setup.manners == RaceSetup::Manners::Normal);
    CHECK(setup.damage == plan.damage);
    CHECK(setup.skill == plan.skill);
    CHECK(setup.start == RaceSetup::Start::Standing);
    CHECK(setup.stops == 1);
    CHECK(!setup.fuel);
    CHECK(setup.limits == raceSetup(PlayerSettings{}, "GT3").limits);
    CHECK(!setup.twoCompounds);
    // How the car is held at the start stays the player's
    CHECK(setup.byHand);
}

TEST_CASE("a round's rivals drive in it") {
    const Career career = underWay();
    // Against a player with the first one's code
    const std::string taken = career.rival(planOf(career).drivers.front().id)->code;
    const career::RacePlan plan = planOf(career, taken);
    const std::vector<DriverProfile> drivers = driversOf(career, plan);
    REQUIRE(drivers.size() == plan.drivers.size());
    CHECK(drivers.front().code != taken);
    for (std::size_t i = 0; i < drivers.size(); i++) {
        const Rival& rival = *career.rival(plan.drivers[i].id);
        CHECK(drivers[i].code == rival.codeAgainst(taken));
        CHECK(drivers[i].colour == std::stoul(rival.color.substr(1), nullptr, 16));
        CHECK(drivers[i].pace == rival.pace());
        CHECK(drivers[i].aggression == rival.aggression);
        CHECK(drivers[i].steadiness == rival.consistency);
    }
}

TEST_CASE("a race is told to the round's account") {
    const Career career = underWay();
    career::RacePlan plan = planOf(career);
    plan.stops = 2;
    const std::vector<std::string> codes{"AAA", "BBB", "ME"};
    RaceState race;
    race.phase = RaceState::Phase::Finished;
    race.lap = 4;
    race.position = 2;
    race.laps = 6;
    race.safetyCar.emplace();
    race.order = {{.car = 1, .lap = 5, .best = 90000.0, .last = 91000.0},
                  {.car = 2,
                   .player = true,
                   .lap = 4,
                   .finished = true,
                   .best = 89000.0,
                   .penalty = 5.0,
                   .inPits = true},
                  {.car = 0, .lap = 2, .disqualified = true}};
    race.order[1].stops = 1;
    race.qualifiers = {{.car = 0, .lap = 80000.0}, {.car = 2, .player = true}};
    race.results = {{.car = 1, .grid = 2, .laps = 6, .best = 90000.0},
                    {.car = 2, .player = true, .grid = 1, .laps = 5, .best = 89000.0, .penalty = 5.0},
                    {.car = 0, .laps = 1, .out = true}};
    using Fault = RaceFault;
    race.playerCalls = {{1, Fault::JumpStart},    {1, Fault::BigJumpStart},   {2, Fault::PitSpeeding},
                        {2, Fault::MissedStops},  {2, Fault::MissedCompound}, {2, Fault::TrackLimits},
                        {2, Fault::Passed},       {2, Fault::BlueFlag},       {2, Fault::TooFast},
                        {2, Fault::TooFastAtEnd}, {3, Fault::HitAhead},       {3, Fault::Collision, true}};

    const RaceView view = viewOf(race, codes);
    CHECK(view.phase == RaceView::Phase::Finished);
    CHECK(view.lap == 4);
    CHECK(view.place == 2);
    CHECK(view.laps == 6);
    CHECK(view.virtualSafetyCar);
    REQUIRE(view.cars.size() == 3);
    CHECK(view.cars[0].code == "BBB");
    CHECK(view.cars[0].last == 91000.0);
    CHECK(view.cars[0].lap == 5);
    CHECK(!view.cars[0].out);
    CHECK(view.cars[1].player);
    CHECK(view.cars[1].finished);
    CHECK(view.cars[1].inPit);
    CHECK(view.cars[2].out);
    REQUIRE(view.results.size() == 3);
    CHECK(view.results[1].code == "ME");
    CHECK(view.results[1].laps == 5);
    CHECK(view.results[2].out);
    REQUIRE(view.qualifying.size() == 2);
    CHECK(view.qualifying[0].lap == 80000.0);
    CHECK(view.qualifying[1].player);
    // Their names are the web's, which its scores go by
    std::string reasons;
    for (const RaceView::Call& it : view.calls)
        reasons += std::to_string(it.lap) + ' ' + it.reason + ' ';
    CHECK(reasons ==
          "1 jump_start 1 jump_start 2 pit_speeding 2 pit_stop_missed 2 compound_rule_missed 2 track_limits "
          "2 yellow_overtake 2 blue_flag 2 vsc_delta 2 vsc_delta 3 collision 3 contact_warning ");
    race.phase = RaceState::Phase::Lights;
    CHECK(viewOf(race, codes).phase == RaceView::Phase::Lights);
    race.phase = RaceState::Phase::Racing;
    race.safetyCar.reset();
    CHECK(viewOf(race, codes).phase == RaceView::Phase::Racing);
    CHECK(!viewOf(race, codes).virtualSafetyCar);

    const RaceOutcome outcome = outcomeOf(
        plan, race, codes, {.lapsLed = 2, .meanPlace = 1.5, .cleanLaps = 3, .incidents = 4, .realism = 1});
    REQUIRE(outcome.lines.size() == 3);
    CHECK(outcome.lines[1].code == "ME");
    CHECK(outcome.lines[1].player);
    CHECK(outcome.lines[1].place == 2);
    CHECK(outcome.lines[1].grid == 2);
    CHECK(outcome.lines[1].laps == 5);
    CHECK(outcome.lines[1].best == 89000.0);
    CHECK(outcome.lines[1].penalty == 5.0);
    CHECK(!outcome.lines[1].out);
    CHECK(outcome.lines[2].out);
    CHECK(outcome.laps == plan.laps);
    CHECK(outcome.lapsLed == 2);
    CHECK(outcome.meanPlace == 1.5);
    CHECK(outcome.cleanLaps == 3);
    CHECK(outcome.incidents == 4);
    CHECK(outcome.realism == 1);

    LiveRound live =
        liveOf(career, plan, race, codes, {.lapsDone = 3, .cleanLaps = 2, .incidents = 1, .lapsLed = 1});
    REQUIRE(live.order.size() == 3);
    CHECK(live.order[0].code == "BBB");
    CHECK(live.order[1].player);
    CHECK(live.order[2].out);
    CHECK(live.grid == 2);
    CHECK(live.place == 2);
    CHECK(live.laps == 6);
    CHECK(live.lapsDone == 3);
    CHECK(live.cleanLaps == 2);
    CHECK(live.incidents == 1);
    CHECK(live.lapsLed == 1);
    CHECK(live.stops == 2);
    CHECK(live.stopsMade == 1);
    CHECK(live.penalty == 5.0);
    CHECK(live.fastestLap);
    race.order[1].best = 90001.0;
    race.qualifiers.clear();
    race.laps.reset();
    live = liveOf(career, plan, race, codes, {});
    CHECK(!live.fastestLap);
    CHECK(live.grid == career.season->race.grid);
    CHECK(live.laps == plan.laps);
}
