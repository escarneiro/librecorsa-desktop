#include "content/track_file.hpp"
#include "sim/energy_circuit.hpp"
#include "sim/overtake.hpp"
#include "sim/racecraft.hpp"
#include "sim/track.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

// Checked against what tools/energy-reference.ts wrote: the web version's own rules on made-up circuits

namespace {

using Json = nlohmann::json;

const Json& reference() {
    static const Json read = Json::parse(std::ifstream(LCD_REPOSITORY "/native/tests/energy_reference.json"));
    return read;
}

/// As `fileOf` in the tool
lcd::Track trackOf(const Json& circuit) {
    Json samples = Json::array();
    for (const Json& at : circuit.at("points"))
        samples.push_back({{"s", at[0]},
                           {"p", {at[1], 0, at[2]}},
                           {"yProf", std::vector<double>(9)},
                           {"ro", 0},
                           {"w", 12},
                           {"b", 0},
                           {"sec", 1},
                           {"turn", 0},
                           {"zone", "road"},
                           {"kL", 0},
                           {"kR", 0},
                           {"rL", 5},
                           {"rR", 5},
                           {"gL", 5},
                           {"gR", 5},
                           {"wL", 20},
                           {"wR", 20}});
    const Json file{
        {"metadata", {{"name", circuit["id"]}, {"lengthMeters", circuit["length"]}, {"baseAltitudeM", 0}}},
        {"drsZones", circuit["zones"]},
        {"cameras", Json::array()},
        {"turns", Json::array()},
        {"spawnGrid", Json::array()},
        {"samples", samples}};
    return lcd::Track(lcd::parseTrack(file.dump(), circuit["id"].get<std::string>()));
}

void checkStretches(const std::vector<lcd::LapStretch>& ours, const Json& web) {
    REQUIRE(ours.size() == web.size());
    for (std::size_t i = 0; i < ours.size(); i++) {
        CHECK(ours[i].from == web[i]["fromM"].get<double>());
        CHECK(ours[i].to == web[i]["toM"].get<double>());
    }
}

void checkLine(const std::optional<double>& ours, const Json& web) {
    REQUIRE(ours.has_value() == !web.is_null());
    if (ours)
        CHECK(*ours == web.get<double>());
}

} // namespace

TEST_CASE("energy of 2026: the circuits' rules are the web version's") {
    std::size_t events = 0;
    std::size_t straights = 0;
    std::size_t weaker = 0;
    std::size_t slower = 0;
    for (const Json& one : reference().at("circuits")) {
        CAPTURE(one["id"].get<std::string>());
        CAPTURE(one["length"].get<double>());
        const lcd::Track track = trackOf(one);
        const std::vector<lcd::LapWindow> open = lcd::straightsOf(track);
        REQUIRE(open.size() == one["straights"].size());
        for (std::size_t i = 0; i < open.size(); i++) {
            CHECK(open[i].start == one["straights"][i][0].get<double>());
            CHECK(open[i].end == one["straights"][i][1].get<double>());
        }
        straights += open.size();

        const Json& web = one["rules"];
        const lcd::EnergyCircuit ours = lcd::energyCircuit(track, open);
        using Session = lcd::EnergySession;
        CHECK(ours.chargeIn(Session::Race) == web["recharge"]["race"].get<double>());
        CHECK(ours.chargeIn(Session::Practice) == web["recharge"]["practice"].get<double>());
        CHECK(ours.chargeIn(Session::TimeTrial) == web["recharge"]["timeTrial"].get<double>());
        CHECK(ours.slow == (web["curves"] == "rev1"));
        CHECK(ours.dropRate == web["cutRateWps"].get<double>());
        checkStretches(ours.weaker, web["alt1"]);
        checkStretches(ours.overtaking, web["overtakeZones"]);
        checkLine(ours.detection, web["detectionM"]);
        checkLine(ours.activation, web["activationM"]);
        REQUIRE(ours.drops.size() == web["bigCut"].size());
        for (std::size_t i = 0; i < ours.drops.size(); i++) {
            const Json& drop = web["bigCut"][i];
            checkStretches({ours.drops[i].where}, Json::array({drop}));
            CHECK(ours.drops[i].most == drop["maxW"].get<double>());
            CHECK(ours.drops[i].timeTrialOnly == drop["timeTrialOnly"].get<bool>());
        }
        REQUIRE(ours.returns.size() == web["reset"].size());
        for (std::size_t i = 0; i < ours.returns.size(); i++) {
            checkStretches({ours.returns[i].where}, Json::array({web["reset"][i]}));
            CHECK(ours.returns[i].timeTrialOnly == web["reset"][i]["timeTrialOnly"].get<bool>());
        }
        const lcd::BrakingAhead ahead(track);
        for (const Json& at : one["ahead"]) {
            const double far = ahead.from(at[0].get<double>());
            CHECK((at[1].is_null() ? std::isinf(far) : far == at[1].get<double>()));
        }
        events += web["source"] == "fia-2026" ? 1 : 0;
        weaker += ours.weaker.size();
        slower += ours.dropRate < 100'000.0 ? 1 : 0;
    }
    // Something of each
    CHECK(events == 6);
    CHECK(straights > 40);
    CHECK(weaker > 20);
    CHECK(slower > 3);
}

TEST_CASE("energy of 2026: the overtake mode is the web version's") {
    std::size_t used = 0;
    for (const Json& one : reference().at("overtakes")) {
        lcd::OvertakeMode mode;
        const double earnedAt = one["lines"][0];
        const double usedFrom = one["lines"][1];
        for (const Json& step : one["steps"]) {
            const bool near = step[3];
            const lcd::RaceAids aids{.racing = step[2], .earns = [near] { return near; }, .shut = step[4]};
            if (step[10].get<bool>())
                mode.reset();
            mode.pass(step[0], step[1], earnedAt, usedFrom, aids);
            CHECK(mode.isEarned() == step[5].get<bool>());
            CHECK(mode.mayBeUsed(aids) == step[7].get<bool>());
            CHECK(mode.chargesMore(aids) == (step[8].get<double>() > 0.0));
            CHECK(mode.laps() == step[9].get<int>());
            used += mode.chargesMore(aids) ? 1 : 0;
        }
    }
    CHECK(used > 80);
}

TEST_CASE("energy of 2026: what a computer driver does with its battery is the web version's") {
    for (const Json& one : reference().at("battery")) {
        CAPTURE(one.dump());
        const lcd::BatteryUse use =
            lcd::batteryUse({.charge = one[0],
                             .fights = one[1],
                             .alone = one[2],
                             .flagged = one[3],
                             .before = static_cast<lcd::BatteryUse>(one[4].get<int>()),
                             .since = one[5]});
        CHECK(static_cast<int>(use) == one[6].get<int>());
    }
}
