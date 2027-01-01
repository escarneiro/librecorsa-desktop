#include "career/career_file.hpp"
#include "career/show_context.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <fstream>

using namespace lcd::career;

namespace {

using Json = nlohmann::json;

Json read(const char* name) {
    std::ifstream in(std::string(LCD_REPOSITORY "/native/tests/") + name);
    return Json::parse(in);
}

Json told(const ShowDriver& it) {
    return {{"code", it.code},    {"first", it.first},
            {"last", it.last},    {"number", it.number ? Json(*it.number) : Json()},
            {"color", it.colour}, {"isPlayer", it.player}};
}

} // namespace

TEST_CASE("the show takes a player's name apart as the web does") {
    const Json players = read("show_context_reference.json")["players"];
    CHECK(players.size() == 13);
    for (const Json& it : players) {
        CAPTURE(it.dump());
        CHECK(told(showPlayer(it["name"].get<std::string>(), "ME", "#123456")) == it["is"]);
    }
}

TEST_CASE("the show has a round's drivers and championship as the web's") {
    const Json states = read("career_states.json")["states"];
    const Json rounds = read("show_context_reference.json")["rounds"];
    int withStandings = 0;
    for (const Json& it : rounds) {
        CAPTURE(it["state"].dump());
        const auto save = readCareers(states[it["state"].get<std::string>()]["save"].dump());
        REQUIRE(save);
        const auto career = std::ranges::find(save->careers, it["id"].get<std::string>(), &Career::id);
        REQUIRE(career != save->careers.end());
        const std::string me = it["me"];
        const auto plan = racePlan(*career, [](const std::string&) { return 4000.0; }, me);
        REQUIRE(plan);
        const Conditions conditions{.weather = lcd::WeatherKind::Overcast, .time = "night"};
        const ShowContext ours = showOf(*career, *plan, conditions, showPlayer("Ana Souza", me, "#123456"));
        CHECK(Json(ours.series) == it["seriesId"]);
        CHECK(Json(ours.round) == it["roundIndex"]);
        CHECK(Json(ours.rounds) == it["rounds"]);
        CHECK(Json(ours.laps) == it["laps"]);
        CHECK(Json(ours.stops) == it["pitStops"]);
        CHECK(Json(ours.qualifying) == it["qualifyingMin"]);
        CHECK(ours.conditions.weather == conditions.weather);
        CHECK(ours.conditions.time == conditions.time);
        CHECK(!ours.test);
        Json drivers = Json::array();
        for (const ShowDriver& driver : ours.drivers)
            drivers.push_back(told(driver));
        CHECK(drivers == it["drivers"]);
        Json standings = Json::array();
        for (const ShowContext::Standing& row : ours.standings)
            standings.push_back({{"position", row.place},
                                 {"code", row.code},
                                 {"points", row.points},
                                 {"isPlayer", row.player}});
        CHECK(standings == it["standings"]);
        CHECK(ours.hasStandings() == it["shown"]);
        withStandings += ours.hasStandings() ? 1 : 0;
        Json field = Json::array();
        for (const ShowDriver& driver : ours.field())
            field.push_back(driver.code);
        CHECK(field == it["field"]);
        REQUIRE(ours.driver(me));
        CHECK(ours.driver(me)->player);
        CHECK(!ours.driver("nobody"));

        // A test day there: the player alone, and no championship
        const ShowContext test =
            showOfTestDay(*career->season, 1, conditions, showPlayer("Ana Souza", me, "#123456"));
        CHECK(test.test);
        CHECK(Json(test.series) == it["seriesId"]);
        CHECK(test.round == 1);
        CHECK(test.rounds == static_cast<int>(career->season->settings.circuits.size()));
        CHECK(test.drivers.size() == 1);
        CHECK(test.conditions.time == "night");
        CHECK(!test.hasStandings());
    }
    CHECK(withStandings > 10);
    CHECK(withStandings < static_cast<int>(rounds.size()));
}

TEST_CASE("a last name that is a number belongs to the first") {
    const auto name = [](const char* first, const char* last) {
        return ShownName::of({.code = "X", .first = first, .last = last, .colour = ""});
    };
    CHECK(name("Driver", "7") == ShownName{"", "Driver 7"});
    CHECK(name("Ana", "Souza") == ShownName{"Ana", "Souza"});
    CHECK(name("Ana", "7a") == ShownName{"Ana", "7a"});
    CHECK(name("", "7") == ShownName{"", "7"});
}
