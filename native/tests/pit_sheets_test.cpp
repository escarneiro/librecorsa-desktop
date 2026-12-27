// A stop's words against the web's (tests/pit_sheets_reference.json, from tools/pit-sheets-reference.ts)
#include "hud/pit_sheets.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace {

using namespace lcd;
using namespace lcd::hud;
using Json = nlohmann::json;

const Json& pitReference() {
    static const Json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/pit_sheets_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

CompoundSlot slotOf(const Json& name) {
    const auto at = std::ranges::find(kCompoundSlotNames, name.get<std::string>());
    REQUIRE(at != kCompoundSlotNames.end());
    return static_cast<CompoundSlot>(at - kCompoundSlotNames.begin());
}

PitReading readingIn(const Json& p) {
    static const std::map<std::string, PitPhase> kPhases{
        {"track", PitPhase::Track}, {"approach", PitPhase::Approach},   {"lane", PitPhase::Lane},
        {"box", PitPhase::Box},     {"servicing", PitPhase::Servicing}, {"released", PitPhase::Released}};
    PitReading out;
    out.phase = kPhases.at(p["phase"].get<std::string>());
    out.limiter = p["limiterOn"].get<bool>();
    out.limitKmh = p["limitKmh"].get<double>();
    out.overLimit = p["overLimit"].get<bool>();
    if (!p["toBoxM"].is_null())
        out.toBox = p["toBoxM"].get<double>();
    if (!p["entryM"].is_null()) {
        out.toEntry = p["entryM"].get<double>();
        out.entryOnRight = p["entrySide"] == "right";
    }
    out.box = p["boxIndex"].get<std::size_t>();
    out.left = p["serviceLeftS"].get<double>();
    out.total = p["serviceTotalS"].get<double>();
    out.repair = p["repairS"].get<double>();
    out.damage = p["damage"].get<double>();
    const Json& orders = p["strategy"];
    out.orders = {slotOf(orders["nextCompound"]), orders["repairDamage"].get<bool>(),
                  orders["boxRequested"].get<bool>()};
    out.stops = p["stopsMade"].get<int>();
    out.required = p["stopsRequired"].get<int>();
    if (p["twoDryCompoundsRequired"].get<bool>())
        out.twoCompounds = p["twoDryCompoundsSatisfied"].get<bool>();
    return out;
}

using Texts = std::vector<std::string>;

} // namespace

TEST_CASE("the Pit tab says of a stop what the web's does") {
    for (const Json& s : pitReference()["sheets"]) {
        CAPTURE(s.dump());
        const PitReading pit = readingIn(s["pit"]);
        PitPlans plans;
        for (std::size_t i = 0; i < kPitPlans; i++)
            plans[i] = {slotOf(s["plans"][i]["compound"]), s["plans"][i]["repair"].get<bool>()};
        const PitSheet sheet = pitSheet(pit, plans);
        Texts page{"Plan", sheet.plan,    "Box this lap", pit.orders.boxing ? "Boxing" : "Stay out",
                   "Next tyres", "Repair", sheet.repair,   "Plans"};
        if (sheet.twoCompounds)
            page.emplace_back("2 DRY");
        page.push_back(sheet.stops);
        for (std::size_t i = 0; i < kPitPlans; i++) {
            page.push_back(std::string("Plan ") + "ABC"[i]);
            page.emplace_back(compoundName(plans[i].compound));
            page.emplace_back(plans[i].repair ? "+ repair" : "no repair");
        }
        page.push_back(sheet.damage);
        page.push_back(sheet.foot);
        CHECK(page == s["page"].get<Texts>());
        CHECK(sheet.owes == (pit.required > pit.stops));
        CHECK(sheet.repairs == (sheet.foot.find("+ repair") != std::string::npos));
        CHECK(Texts{"MFD", "Pit", pitSummary(pit)} == s["closed"].get<Texts>());
    }
}

TEST_CASE("the pill at the top centre says how a stop goes as the web's") {
    static const std::map<PitPill::Tone, std::string> kTones{{PitPill::Tone::Neutral, "neutral"},
                                                             {PitPill::Tone::Info, "info"},
                                                             {PitPill::Tone::Good, "good"},
                                                             {PitPill::Tone::Warn, "warn"},
                                                             {PitPill::Tone::Bad, "bad"}};
    std::size_t none = 0;
    for (const Json& p : pitReference()["pills"]) {
        CAPTURE(p.dump());
        const Json& race = p["race"];
        const bool lastLaps = !race.is_null() && race.contains("totalLaps") &&
                              race["totalLaps"].get<int>() - race["lap"].get<int>() <= 1;
        const auto pill = pitPill(readingIn(p["pit"]), p["kmh"].get<double>(), SpeedUnit::Kmh,
                                  p["limiterKey"].get<std::string>(), lastLaps);
        const Texts expected = p["texts"].get<Texts>();
        REQUIRE(pill.has_value() == !expected.empty());
        if (!pill) {
            none++;
            continue;
        }
        Texts words;
        for (const std::string& word : {pill->badge, pill->line, pill->side, pill->key})
            if (!word.empty())
                words.push_back(word);
        CHECK(words == expected);
        CHECK(kTones.at(pill->ring) == p["ring"].get<std::string>());
        CHECK((pill->fault || pill->urgent) == p["alert"].get<bool>());
        CHECK(pill->work.has_value() == !p["work"].is_null());
        if (pill->work)
            CHECK(*pill->work == doctest::Approx(p["work"].get<double>()));
    }
    CHECK(none > 10);
    PitReading miles;
    miles.phase = PitPhase::Approach;
    miles.limitKmh = 80.0;
    miles.toEntry = 100.0;
    miles.entryOnRight = true;
    const auto pill = pitPill(miles, 100.0, SpeedUnit::Mph, "");
    REQUIRE(pill);
    CHECK(pill->line == "Pit entry on the right \u00b7 330 ft");
    CHECK(pill->side == "Limit 50 mph");
}

TEST_CASE("a car that can't go on is told so in the web's words") {
    CHECK(!recoveryWords({}));
    for (const Json& r : pitReference()["recoveries"]) {
        CAPTURE(r.dump());
        RecoveryReading reading;
        const std::string cause = r["cause"].get<std::string>();
        const bool offered = !r["tow"].is_null();
        reading.found = {cause == "stalled" ? Immobile::Stalled
                         : cause == "stuck" ? Immobile::Stuck
                         : cause == "fuel"  ? Immobile::NoFuel
                                            : Immobile::OffRoad,
                         offered};
        if (offered)
            reading.takes = r["tow"]["timeS"].get<double>();
        if (!r["towing"].is_null()) {
            reading.left = r["towing"]["leftS"].get<double>();
            reading.toPits = r["towing"]["pit"].get<bool>();
        }
        const auto words = recoveryWords(reading);
        REQUIRE(words);
        Texts said{words->title};
        if (!words->detail.empty())
            said.push_back(words->detail);
        if (words->stalled)
            for (const char* word : {"Stalled \u00b7 hold ", "clutch", " or N"})
                said.emplace_back(word);
        if (!words->tow.empty())
            said.push_back(words->tow);
        CHECK(said == r["texts"].get<Texts>());
        CHECK(words->alarm == r["alarm"].get<bool>());
        CHECK(words->towed == !r["towing"].is_null());
    }
}
