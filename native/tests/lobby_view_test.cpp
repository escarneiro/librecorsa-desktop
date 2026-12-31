#include "net/lobby_view.hpp"

#include "content/driver_name.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <fstream>
#include <limits>
#include <optional>
#include <string>

// Against the web version's code where it has a function for it (tools/lobby-view-reference.ts)

namespace lobby_view_test {

using Json = nlohmann::json;
using namespace lcd;
using namespace lcd::net;

const Json& web() {
    static const Json json = [] {
        std::ifstream file(LCD_REPOSITORY "/native/tests/lobby_view_reference.json");
        REQUIRE(file);
        return Json::parse(file);
    }();
    return json;
}

double numberOf(const std::string& text) {
    return text == "NaN"        ? std::numeric_limits<double>::quiet_NaN()
           : text == "Infinity" ? std::numeric_limits<double>::infinity()
                                : std::stod(text);
}

std::string chosen(const RoomSettings& settings, std::string_view what) {
    for (const auto& [name, value] : choicesOf(settings))
        if (name == what)
            return value;
    return "?";
}

TEST_CASE("a driver's name is what can be shown of it") {
    REQUIRE(web()["names"].size() > 10);
    for (const Json& is : web()["names"]) {
        INFO(is[0].get<std::string>());
        CHECK(driverNameOf(is[0].get<std::string>()) == is[1].get<std::string>());
    }
}

TEST_CASE("a made-up name comes with its code, until the player gives one") {
    REQUIRE(web()["made"].size() == 40);
    for (const Json& is : web()["made"]) {
        PlayerSettings settings;
        std::size_t at = 0;
        makeUpDriver(settings, [&] { return is["drawn"][at++].get<double>(); });
        CHECK(at == is["drawn"].size());
        CHECK(settings.driverName == is["name"].get<std::string>());
        CHECK(settings.driverCode == is["code"].get<std::string>());
        CHECK(settings.driverNameMadeUp);
        CHECK(asksForName(settings));
    }
    PlayerSettings settings;
    settings.driverCode = "EDE";
    makeUpDriver(settings, [] { return 0.0; });
    CHECK(settings.driverName == "Apex Falcon 100");
    CHECK(settings.driverCode == "EDE");

    settings = {};
    makeUpDriver(settings, [] { return 0.0; });
    PlayerSettings kept = settings;
    nameDriver(kept, "  ");
    CHECK(kept.driverName == "Apex Falcon 100");
    CHECK(kept.driverCode == "FAL");
    CHECK_FALSE(kept.driverNameMadeUp);
    CHECK_FALSE(asksForName(kept));
    nameDriver(settings, " Maria ");
    CHECK(settings.driverName == "Maria");
    CHECK(settings.driverCode == "MAR");
    // A name of their own leaves the code
    nameDriver(settings, "Zoe");
    CHECK(settings.driverName == "Zoe");
    CHECK(settings.driverCode == "MAR");
    settings.driverNameMadeUp = true;
    settings.driverNameAsked = true;
    CHECK_FALSE(asksForName(settings));
}

TEST_CASE("a connection has five steps") {
    REQUIRE(web()["steps"].size() > 50);
    for (const Json& is : web()["steps"]) {
        const std::string trip = is[0];
        INFO(trip << " ms, " << is[1].get<std::string>() << " %");
        CHECK(connectionSteps(trip == "null" ? std::nullopt : std::optional(numberOf(trip)),
                              numberOf(is[1].get<std::string>())) == is[2].get<int>());
    }
}

TEST_CASE("a hidden room's code is in no line") {
    const std::array<std::string, 3> codes{"", "K7Q2XD", "ABC"};
    REQUIRE(web()["masked"].size() == 300);
    for (const Json& is : web()["masked"]) {
        INFO(is[0].get<std::string>());
        CHECK(withoutCodes(is[0].get<std::string>(), codes) == is[1].get<std::string>());
    }
}

TEST_CASE("what an older host leaves out is as it always was") {
    const RoomSettings all = withDefaults({});
    const Json& is = web()["defaults"];
    CHECK(chosen(all, "start") == is["startType"].get<std::string>());
    CHECK((chosen(all, "launch") == "manual") == is["manualStart"].get<bool>());
    CHECK(chosen(all, "gridOrder") == is["gridOrder"].get<std::string>());
    CHECK(chosen(all, "qualifying") == std::to_string(is["qualifyingMinutes"].get<int>()));
    CHECK(chosen(all, "rules.preset") == is["rules"]["preset"].get<std::string>());
    CHECK((chosen(all, "rules.trackLimits") == "on") ==
          (is["rules"]["trackLimits"].get<std::string>() != "off"));
    CHECK((chosen(all, "rules.penalties") == "on") == is["rules"]["penalties"].get<bool>());
    CHECK(chosen(all, "rules.damage") == is["rules"]["damage"].get<std::string>());
    CHECK(chosen(all, "rules.racingLine") == is["rules"]["racingLine"].get<std::string>());
    // Said to the others too, not only shown
    CHECK(all.start == StartKind::Standing);
    CHECK(all.manualStart == false);
    CHECK(all.qualifyingMinutes == 0);
    CHECK(all.rules.value().racingLine == LineRule::Player);
    // Not these: left out, they mean the host's own
    CHECK(chosen(all, "weather") == "?");
    CHECK(chosen(all, "timeOfDay") == "?");
    CHECK(chosen(all, "timePace") == "?");
    RoomSettings some;
    some.rules.emplace().damage = "full";
    some.grid = GridOrder::Reverse;
    some.start = StartKind::Rolling;
    some = withDefaults(some);
    CHECK(chosen(some, "rules.damage") == "full");
    CHECK(chosen(some, "gridOrder") == "reverse");
    CHECK(chosen(some, "start") == "rolling");
}

TEST_CASE("the host's choices are kept as they are made, and only those there are") {
    const std::array<std::pair<const char*, const char*>, 45> good{{{"carClass", "gt3"},
                                                                    {"carClass", "any"},
                                                                    {"weather", "heavy_rain"},
                                                                    {"weather", "dynamic"},
                                                                    {"timeOfDay", "night"},
                                                                    {"timeOfDay", "dawn"},
                                                                    {"timePace", "0"},
                                                                    {"timePace", "1"},
                                                                    {"timePace", "5"},
                                                                    {"timePace", "15"},
                                                                    {"timePace", "60"},
                                                                    {"length", "time"},
                                                                    {"length", "laps"},
                                                                    {"raceMinutes", "10"},
                                                                    {"raceMinutes", "15"},
                                                                    {"raceMinutes", "20"},
                                                                    {"raceMinutes", "45"},
                                                                    {"raceMinutes", "60"},
                                                                    {"laps", "1"},
                                                                    {"laps", "50"},
                                                                    {"laps", "17"},
                                                                    {"qualifying", "3"},
                                                                    {"qualifying", "5"},
                                                                    {"qualifying", "10"},
                                                                    {"qualifying", "0"},
                                                                    {"gridOrder", "reverse"},
                                                                    {"gridOrder", "random"},
                                                                    {"gridOrder", "qualifying"},
                                                                    {"start", "rolling"},
                                                                    {"start", "standing"},
                                                                    {"launch", "manual"},
                                                                    {"launch", "assisted"},
                                                                    {"rules.preset", "endurance_sprint"},
                                                                    {"rules.preset", "auto"},
                                                                    {"rules.trackLimits", "off"},
                                                                    {"rules.trackLimits", "on"},
                                                                    {"rules.penalties", "off"},
                                                                    {"rules.damage", "reduced"},
                                                                    {"rules.racingLine", "off"},
                                                                    {"rules.racingLine", "zones"},
                                                                    {"ghostMode", "on"},
                                                                    {"ghostMode", "off"},
                                                                    {"collisions", "on"},
                                                                    {"collisions", "off"},
                                                                    {"collisions", "ghost_lap1"}}};
    RoomSettings settings;
    for (const auto& [what, choice] : good) {
        INFO(what << " " << choice);
        const RoomSettings before = settings;
        const std::optional<RoomSettings> next = withChoice(settings, what, choice);
        REQUIRE(next);
        settings = *next;
        CHECK(chosen(settings, what) == choice);
        // The others are left alone, but where one means the other
        for (const auto& [name, value] : choicesOf(before)) {
            const std::string_view w = what;
            const bool tied =
                name == w || (w == "length" && name == "raceMinutes") ||
                (w == "raceMinutes" && name == "length") || (w == "start" && name == "launch") ||
                (w == "ghostMode" && name == "collisions") || (w == "collisions" && name == "ghostMode");
            if (!tied) {
                INFO(name);
                CHECK(chosen(settings, name) == value);
            }
        }
    }
    for (const auto& [what, choice] :
         std::array<std::pair<const char*, const char*>, 17>{{{"carClass", "gt4"},
                                                              {"weather", "snow"},
                                                              {"timeOfDay", ""},
                                                              {"timePace", "2"},
                                                              {"length", "km"},
                                                              {"raceMinutes", "25"},
                                                              {"raceMinutes", "x"},
                                                              {"laps", "3x"},
                                                              {"laps", ""},
                                                              {"qualifying", "4"},
                                                              {"gridOrder", "best"},
                                                              {"start", "flying"},
                                                              {"launch", "on"},
                                                              {"rules.trackLimits", "yes"},
                                                              {"collisions", "protected"},
                                                              {"ghostMode", ""},
                                                              {"weatherr", "clear"}}}) {
        INFO(what << " " << choice);
        CHECK_FALSE(withChoice(settings, what, choice));
    }
    CHECK(chosen(*withChoice(settings, "laps", "0"), "laps") == "1");
    CHECK(chosen(*withChoice(settings, "laps", "99"), "laps") == "50");
    // A race by time starts at half an hour, and keeps the time that it has
    CHECK(withChoice({}, "length", "time")->raceMinutes == 30);
    CHECK(withChoice(*withChoice({}, "raceMinutes", "10"), "length", "time")->raceMinutes == 10);
    // No clutch to hold in a rolling start
    CHECK(chosen(*withChoice(*withChoice({}, "launch", "manual"), "start", "rolling"), "launch") ==
          "assisted");
    CHECK(chosen(*withChoice(*withChoice({}, "launch", "manual"), "start", "standing"), "launch") ==
          "manual");
    CHECK(chosen(*withChoice({}, "ghostMode", "off"), "collisions") == "ghost_lap1");
}

TEST_CASE("the web's cars have their names") {
    REQUIRE(web()["titles"].size() > 20);
    for (const auto& [vehicle, title] : web()["titles"].items()) {
        INFO(vehicle);
        CHECK(titleOfVehicle(vehicle) == title.get<std::string>());
    }
    CHECK(titleOfVehicle("something-else") == "something-else");
    CHECK(titleOfClass("any") == "Any car");
    CHECK(titleOfClass("classic") == "Classic GT & Touring");
    CHECK(titleOfClass("boats") == "boats");
}

TEST_CASE("a circuit of a mod has to be the host's own copy") {
    RoomSettings settings;
    CHECK(trackCopy(settings, false, "") == TrackCopy::Missing);
    CHECK(trackCopy(settings, true, "") == TrackCopy::Same);
    CHECK(trackCopy(settings, true, "aa") == TrackCopy::Same);
    settings.trackMod.emplace();
    settings.trackMod->hash = "ab";
    CHECK(trackCopy(settings, true, "aa") == TrackCopy::Other);
    CHECK(trackCopy(settings, true, "ab") == TrackCopy::Same);
    // Not known yet
    CHECK(trackCopy(settings, true, "") == TrackCopy::Same);
    CHECK(trackCopy(settings, false, "ab") == TrackCopy::Missing);
}

} // namespace lobby_view_test
