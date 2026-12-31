#include "career/career_file.hpp"
#include "career_reference.hpp"
#include "content/whole_file.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <random>

using namespace lcd::career;
using Json = nlohmann::json;

TEST_CASE("the web's saves are read and written back as it does") {
    for (const Json& e : careerReference()["saves"]) {
        const std::string name = e["name"];
        CAPTURE(name);
        const std::optional<CareerSave> save = readCareers(e["text"].get<std::string>());
        REQUIRE(save);
        const std::string text = careersText(*save);
        CHECK(sorted(Json::parse(text)) == e["out"].get<std::string>());
        CHECK(readCareers(text) == save);
    }
}

TEST_CASE("what isn't a save, and careers that are damaged") {
    for (const char* text :
         {"", "{", "[]", "null", "{\"v\":2,\"runs\":[]}", "{\"v\":1}", "{\"v\":1,\"runs\":{}}"})
        CHECK_FALSE(readCareers(text));
    // Kept aside, whole
    const Json good = Json::parse(careerReference()["open"].get<std::string>());
    const auto damaged = [&](auto&& change) {
        Json bad = good;
        change(bad["runs"][0]);
        const std::optional<CareerSave> save = readCareers(bad.dump());
        REQUIRE(save);
        CHECK(save->careers.empty());
        REQUIRE(save->unread.size() == 1);
        CHECK(Json::parse(careersText(*save))["runs"] == bad["runs"]);
    };
    damaged([](Json& c) { c["season"]["race"]["aiLevel"] = "devilish"; });
    damaged([](Json& c) { c["season"]["race"]["gridSize"] = 7.5; });
    damaged([](Json& c) { c["season"]["grid"][0] = "r99"; });
    damaged([](Json& c) { c["season"]["rounds"] = {{{"trackId", "chang"}}}; });
    damaged([](Json& c) { c["season"].erase("settings"); });
    damaged([](Json& c) { c["rivals"][3] = "somebody"; });
    damaged([](Json& c) { c["seed"] = "x"; });
    damaged([](Json& c) { c["history"] = {1}; });
}

TEST_CASE("a career with everything in it comes back whole") {
    CareerSave save = *readCareers(careerReference()["open"].get<std::string>());
    Career& career = save.careers.at(0);
    const std::string more = R"({"new":[1,2.5,null]})";
    career.other = career.rivals[2].other = save.other = more;
    career.status = Career::Status::Over;
    career.met = {"r1", "r2"};
    Season& season = *career.season;
    season.attempt = 2;
    season.started = season.secondScoring = true;
    season.settings.mulligans = 5;
    season.settings.other = season.race.other = season.other = more;
    season.race.damage = lcd::DamageLevel::Full;
    season.race.qualifying = 15;
    season.mulligansUsed = 3;
    season.racing = 1;
    season.retries = 2;
    season.retriesFor = 1;
    season.carried = {"r3"};
    season.objectives = {{Objective::Kind::QualifyPro, 3.6}};
    season.tests = {{"chang", "liana", 4, 90000.5, std::nullopt, 2, more}, {"okayama", "liana", 1}};
    RoundResult round{
        .track = "chang", .laps = 9, .place = 2, .grid = 3, .points = 18, .lapsDone = 8, .lapsLed = 4};
    round.fastestLap = true;
    round.penalty = 2.5;
    round.score = 4711.0;
    round.multiplier = 20.25;
    round.lines = {{"r4", 1, 25, false}, {"me", 2, 0, true}};
    round.cleanLaps = 7;
    round.meanPlace = 2.25;
    round.incidents = 1;
    round.realism = 1;
    round.retries = 2;
    round.skill = 71.0;
    round.parts = MultiplierParts{20.5, 2.0, 1.0, 2.0, 1.0};
    round.other = more;
    season.rounds = {round, std::nullopt};
    career.lastSeason = season;
    SeasonRecord record{.series = "clubCup_europe", .attempt = 3, .car = "liana", .place = 4, .points = 50};
    record.promoted = record.secondScoring = true;
    record.objectivesDone = 1;
    record.objectivesTotal = 3;
    record.mulligansUsed = 2;
    record.rounds = 5;
    record.wins = 1;
    record.podiums = 2;
    record.score = 9876.5;
    record.endedAt = 1234.0;
    record.other = more;
    record.archive = SeasonRecord::Archive{.circuits = {"chang"},
                                           .rounds = {round},
                                           .standings = {{"me", 50, 1, 2, 5, 1}},
                                           .objectives = {{{Objective::Kind::FastestLap, 1.0}, true}},
                                           .parts = {1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0},
                                           .alongside = {"r5"},
                                           .race = season.race};
    career.history = {record};
    CHECK(readCareers(careersText(save)) == save);
}

TEST_CASE("careers are put into a save and deleted from it") {
    CareerSave save = *readCareers(careerReference()["open"].get<std::string>());
    const std::string first = save.careers.at(0).id;
    CHECK(save.active == first);
    Career second = save.careers[0];
    second.id = "b";
    save.put(second);
    CHECK(save.careers.size() == 2);
    CHECK(save.active == "b");
    second.score = 5.0;
    save.put(second);
    REQUIRE(save.careers.size() == 2);
    CHECK(save.find("b")->score == 5.0);
    CHECK(save.find("c") == nullptr);
    save.remove("b");
    save.remove("b");
    CHECK(save.active == first);
    save.unread = {{"b", "{}"}, {"later", R"({"id":"later"})"}};
    CareerSave other = save;
    other.remove("later");
    CHECK(other.unread.size() == 1);
    save.unread.clear();
    CHECK(sorted(Json::parse(careersText(save))) == careerReference()["deleted"].get<std::string>());
}

TEST_CASE("the careers' file") {
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() / ("lcd-career-" + std::to_string(std::random_device{}()));
    const std::filesystem::path file = folder / "career.json";
    {
        CareerFile none(folder);
        CHECK(none.save() == CareerSave{});
        none.save() = *readCareers(careerReference()["open"].get<std::string>());
        none.write();
    }
    CareerFile again(folder);
    CHECK(again.save() == *readCareers(careerReference()["open"].get<std::string>()));
    CHECK_FALSE(std::filesystem::exists(folder / "career.json.unreadable"));

    lcd::writeWhole(file, "not a save");
    CareerFile broken(folder);
    CHECK(broken.save() == CareerSave{});
    broken.write();
    CHECK(lcd::contentsOf(folder / "career.json.unreadable", 100) == "not a save");
    CHECK(CareerFile(folder).save() == CareerSave{});
    std::filesystem::remove_all(folder);
}
