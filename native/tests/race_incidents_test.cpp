// Race control's judging of contacts against the web's (tests/track_limits_reference.json, from
// tools/track-limits-reference.ts), and its words
#include "hud/race_control.hpp"
#include "sim/race_incidents.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>

namespace {

using namespace lcd;
using Json = nlohmann::json;

const Json& races() {
    static const Json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/track_limits_reference.json");
        REQUIRE(in);
        return Json::parse(in)["races"];
    }();
    return all;
}

const char* nameOf(RaceCall::Kind kind) {
    switch (kind) {
    case RaceCall::Kind::Investigation:
        return "investigation";
    case RaceCall::Kind::Penalty:
        return "penalty";
    case RaceCall::Kind::Warning:
        return "warning";
    case RaceCall::Kind::NoAction:
        return "nfa";
    case RaceCall::Kind::Out:
        return "retired";
    case RaceCall::Kind::Flag:
        return "yellow";
    case RaceCall::Kind::Green:
        return "green";
    case RaceCall::Kind::Note:
        return "note";
    default:
        // Only a room's race control says the others
        return "";
    }
}

std::string carName(std::size_t car) {
    constexpr std::array kCars{"AAA", "BBB", "CCC", "DDD", "EEE", "YOU"};
    return kCars[car];
}

/// The one behind runs into the other
Incident hit(std::size_t car, std::size_t other, double speed) {
    return {.kind = Incident::Kind::Contact, .car = car, .other = other, .speed = speed, .ahead = 4.0};
}

} // namespace

TEST_CASE("contacts get the web's calls, penalties and words") {
    constexpr std::size_t kPlayer = 5;
    int calls = 0;
    int number = 0;
    for (const Json& race : races()) {
        CAPTURE(number);
        number++;
        RaceIncidents control;
        control.start(6, kPlayer);
        for (const Json& step : race) {
            const double now = step["now"].get<double>();
            CAPTURE(step.dump());
            std::vector<Incident> happened;
            for (const Json& it : step["happened"]) {
                const auto kind = it[0].get<std::string>();
                const auto car = it[1].get<std::size_t>();
                if (kind == "contact")
                    happened.push_back({.kind = Incident::Kind::Contact,
                                        .car = car,
                                        .other = it[2].get<std::size_t>(),
                                        .speed = it[3].get<double>(),
                                        .ahead = it[4].get<double>(),
                                        .lateral = {it[5].get<double>(), it[6].get<double>()},
                                        .across = {it[7].get<double>(), it[8].get<double>()}});
                else if (kind == "damage")
                    happened.push_back(
                        {.kind = Incident::Kind::Damage, .car = car, .severity = it[2].get<double>()});
                else if (kind == "spin" || kind == "out")
                    happened.push_back(
                        {.kind = kind == "spin" ? Incident::Kind::Spin : Incident::Kind::Out, .car = car});
            }
            control.judge(now, happened);
            for (const Json& it : step["happened"]) {
                const auto kind = it[0].get<std::string>();
                if (kind == "jump")
                    control.penalise(now, kPlayer, it[2].get<double>(),
                                     it[2].get<double>() == 5.0 ? RaceFault::JumpStart
                                                                : RaceFault::BigJumpStart);
                else if (kind == "pits")
                    control.penalise(now, kPlayer, it[2].get<double>(), RaceFault::PitSpeeding, 60.0);
            }
            if (const auto wanted = step.find("calls"); wanted != step.end()) {
                const std::vector<RaceCall> shown = control.calls(now);
                REQUIRE(shown.size() == wanted->size());
                for (std::size_t i = 0; i < shown.size(); i++) {
                    const hud::RaceCallText text =
                        hud::raceCallText(shown[i], shown[i].car == kPlayer, carName);
                    CHECK(std::string(nameOf(shown[i].kind)) == (*wanted)[i][0].get<std::string>());
                    CHECK(text.text == (*wanted)[i][1].get<std::string>());
                    // The web says it otherwise on the screen (its `hud.json`), and so does the port
                    const auto detail = (*wanted)[i][2].get<std::string>();
                    CHECK(text.detail == (detail == "Jump start · well off the grid spot"
                                              ? "Jump start · well out of grid box"
                                              : detail));
                    calls++;
                }
            }
            for (std::size_t car = 0; car < 6; car++) {
                if (const auto wanted = step.find("penalties"); wanted != step.end())
                    CHECK(control.penalty(car) == (*wanted)[car].get<double>());
                if (const auto wanted = step.find("cautions"); wanted != step.end())
                    CHECK(control.caution(car, now) == (*wanted)[car].get<double>());
            }
        }
    }
    CHECK(number == 90);
    CHECK(calls > 3000);
}

TEST_CASE("a contact is told from the one behind") {
    CarTouch touch;
    touch.cars = {2, 4};
    touch.speed = 3.0;
    touch.first = {.ahead = -4.0, .lateral = {1.0, -1.0}, .across = {0.5, -0.25}};
    Incident it = contactIncident(touch);
    CHECK(it.car == 4);
    CHECK(it.other == 2);
    CHECK(it.ahead == 4.0);
    CHECK(it.lateral == std::array{-1.0, 1.0});
    CHECK(it.across == std::array{-0.25, 0.5});
    touch.first.ahead = 0.0;
    it = contactIncident(touch);
    CHECK(it.car == 2);
    CHECK(it.lateral == std::array{1.0, -1.0});
}

TEST_CASE("each call has a number of its own, in the next race too, and nothing else is left of the last") {
    RaceIncidents control;
    control.start(3, 2);
    control.judge(1.0, std::vector{hit(2, 0, 5.0)});
    REQUIRE(control.calls(1.0).size() == 1);
    const std::uint64_t first = control.calls(1.0).front().id;
    control.judge(2.0, std::vector{Incident{.kind = Incident::Kind::Spin, .car = 0}});
    control.judge(4.5, {});
    CHECK(control.penalty(2) == 5.0);

    control.start(3, 2);
    CHECK(control.penalty(2) == 0.0);
    CHECK(control.calls(1.0).empty());
    // The same two at once again: a new incident in a new race
    control.judge(1.5, std::vector{hit(2, 0, 5.0)});
    REQUIRE(control.calls(1.5).size() == 1);
    CHECK(control.calls(1.5).front().id > first + 1);
}

TEST_CASE("what the player was called for is kept, by lap") {
    using Call = RaceIncidents::PlayerCall;
    RaceIncidents control;
    control.start(4, 3);
    // The lap of the contact, not of the call
    control.playerLap = 2;
    control.judge(1.0, std::vector{hit(3, 0, 5.0)});
    control.judge(2.0, std::vector{Incident{.kind = Incident::Kind::Spin, .car = 0}});
    control.playerLap = 3;
    control.judge(6.0, {});
    REQUIRE(control.penalty(3) == 5.0);
    CHECK(control.playerCalls() == std::vector{Call{2, RaceFault::Collision}});
    // Another's isn't the player's
    control.judge(6.1, std::vector{hit(1, 2, 5.0)});
    control.judge(6.2, std::vector{Incident{.kind = Incident::Kind::Spin, .car = 2}});
    control.judge(6.9, {});
    control.judge(12.0, {});
    REQUIRE(control.penalty(1) == 5.0);
    CHECK(control.playerCalls().size() == 1);
    control.penalise(13.0, 3, 5.0, RaceFault::PitSpeeding, 60.0);
    control.penalise(13.0, 0, 5.0, RaceFault::BlueFlag);
    control.call(14.0, {.kind = RaceCall::Kind::Warning, .car = 3, .why = RaceFault::Passed});
    CHECK(control.playerCalls() ==
          std::vector{Call{2, RaceFault::Collision}, Call{3, RaceFault::PitSpeeding}});
    // One without a consequence
    control.judge(20.0, std::vector{hit(3, 1, 5.0)});
    control.judge(26.0, {});
    // The other's fault isn't the player's
    control.playerLap = 4;
    control.judge(40.0, std::vector{hit(1, 3, 5.0)});
    control.judge(46.0, {});
    REQUIRE(control.playerCalls().size() == 3);
    CHECK(control.playerCalls().back() == Call{3, RaceFault::HitAhead, true});
    control.start(4, 3);
    CHECK(control.playerCalls().empty());
}

TEST_CASE("a disqualification is told by name") {
    RaceIncidents control;
    control.start(3, 2);
    control.disqualify(9.0);
    REQUIRE(control.calls(9.0).size() == 1);
    CHECK(control.penalty(2) == 0.0);
    CHECK(hud::raceCallText(control.calls(9.0).front(), true, [](std::size_t) { return "YOU"; }) ==
          hud::RaceCallText{"YOU disqualified", "Track limits"});
}
