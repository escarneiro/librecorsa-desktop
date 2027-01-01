// The in-car menu's Info tab against the web's (tests/mfd_sheets_reference.json, from
// tools/mfd-sheets-reference.ts)
#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "hud/mfd_sheets.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>

namespace {

using namespace lcd;
using namespace lcd::hud;
using Json = nlohmann::json;

const Json& mfdReference() {
    static const Json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/mfd_sheets_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

/// Null: nobody knows
double number(const Json& from, const char* name) {
    return from[name].is_null() ? std::numeric_limits<double>::quiet_NaN() : from[name].get<double>();
}

std::vector<LapRecord> lapsIn(const Json& list) {
    std::vector<LapRecord> out;
    for (const Json& l : list)
        out.push_back({l["lap"].get<int>(), l["timeMs"].get<double>(),
                       l["sectorsMs"].get<std::array<double, 3>>(), l["valid"].get<bool>(),
                       number(l, "wearPct"), number(l, "fuelKg"), number(l, "ersPct")});
    return out;
}

bool alike(double a, double b) {
    return a == b || (std::isnan(a) && std::isnan(b));
}

bool same(const std::vector<LapRecord>& a, const std::vector<LapRecord>& b) {
    return std::ranges::equal(a, b, [](const LapRecord& x, const LapRecord& y) {
        return x.lap == y.lap && x.timeMs == y.timeMs && x.sectorsMs == y.sectorsMs && x.valid == y.valid &&
               alike(x.wearPct, y.wearPct) && alike(x.fuel, y.fuel) && alike(x.charge, y.charge);
    });
}

std::string nameOf(const std::optional<TyreCondition>& condition) {
    return !condition                              ? ""
           : *condition == TyreCondition::Grain    ? "Grain"
           : *condition == TyreCondition::Blister  ? "Blister"
           : *condition == TyreCondition::FlatSpot ? "Flat"
                                                   : "Dirt";
}

} // namespace

TEST_CASE("the menu keeps a run's laps as the web's does") {
    std::size_t changes = 0;
    for (const Json& drive : mfdReference()["drives"]) {
        LapHistory history;
        std::vector<LapRecord> expected;
        bool first = true;
        for (const Json& frame : drive) {
            const Json& t = frame["times"];
            LapTimes times;
            times.lap = t["lap"].get<int>();
            times.now = t["now"].get<double>();
            if (!t["last"].is_null())
                times.last = t["last"].get<double>();
            times.lastCounts = t["counts"].get<bool>();
            times.sectors = t["sectors"].get<std::array<double, 3>>();
            const Json& w = frame["wear"];
            const double wear =
                (w[0].get<double>() + w[1].get<double>() + w[2].get<double>() + w[3].get<double>()) / 4.0;
            const bool changed =
                history.update(times, {wear, frame["fuel"].get<double>(), frame["charge"].get<double>()},
                               frame["runId"].get<std::uint64_t>());
            if (!frame["laps"].is_null())
                expected = lapsIn(frame["laps"]);
            CHECK(changed == (!first && !frame["laps"].is_null()));
            first = false;
            CHECK(same(history.laps(), expected));
            changes += changed ? 1 : 0;
        }
    }
    CHECK(changes > 500);
}

TEST_CASE("the menu lists the laps as the web's does") {
    for (const Json& c : mfdReference()["lists"]) {
        CAPTURE(c.dump());
        const LapsSheet sheet = lapsSheet(lapsIn(c["laps"]));
        REQUIRE(sheet.rows.size() == c["rows"].size());
        for (std::size_t i = 0; i < sheet.rows.size(); i++) {
            const LapsSheet::Row& row = sheet.rows[i];
            const Json& expected = c["rows"][i];
            CHECK(std::vector<std::string>{std::to_string(row.lap), row.time, row.sectors[0], row.sectors[1],
                                           row.sectors[2]} ==
                  expected["texts"].get<std::vector<std::string>>());
            CHECK(row.valid == !expected["off"].get<bool>());
            CHECK(std::vector<bool>{false, row.best, row.bestSectors[0], row.bestSectors[1],
                                    row.bestSectors[2]} == expected["best"].get<std::vector<bool>>());
        }
        if (sheet.rows.empty())
            continue;
        std::vector<std::string> foot{sheet.count};
        if (!sheet.best.empty())
            foot.insert(foot.begin(), sheet.best);
        CHECK(foot == c["foot"].get<std::vector<std::string>>());
    }
    CHECK(formatSectorTime(0.0) == "--.---");
}

TEST_CASE("the menu tells of the tyres as the web's does") {
    std::size_t hot = 0;
    for (const Json& c : mfdReference()["tyres"]) {
        std::array<TyreReading, kWheels> tyres{};
        const Json& at = c["corners"];
        for (std::size_t i = 0; i < kWheels; i++) {
            tyres[i].temp = at["temp"][i].get<double>();
            tyres[i].wearPct = at["wearPct"][i].get<double>();
            tyres[i].graining = at["graining"][i].get<double>();
            tyres[i].blistering = at["blistering"][i].get<double>();
            tyres[i].flatSpot = at["flatSpot"][i].get<double>();
            tyres[i].dirt = at["dirt"][i].get<double>();
            tyres[i].brake = at["brake"][i].get<double>();
        }
        CAPTURE(c.dump());
        const TyresSheet sheet = tyresSheet(tyres, c["window"].get<std::array<double, 2>>(),
                                            lapsIn(c["laps"]), TemperatureUnit::Celsius);
        CHECK(sheet.window == c["title"].get<std::string>());
        for (std::size_t i = 0; i < kWheels; i++) {
            CHECK(sheet.corners[i].tread == c["cards"][i]["tread"].get<std::string>());
            CHECK(sheet.corners[i].brakes == c["cards"][i]["brakes"].get<std::string>());
            CHECK(nameOf(sheet.corners[i].worst) == c["cards"][i]["worst"].get<std::string>());
        }
        CHECK(sheet.heat == c["foot"][0].get<std::string>());
        CHECK(sheet.treadLeft == c["foot"][1].get<std::string>());
        CHECK(sheet.tooHot == c["tooHot"].get<bool>());
        hot += sheet.tooHot ? 1 : 0;
    }
    CHECK(hot > 50);
    CHECK(hot < 180);
    // A difference in °F has no 32 in it
    std::array<TyreReading, kWheels> warm{};
    warm[2].temp = 110.0;
    CHECK(tyresSheet(warm, {80.0, 100.0}, {}, TemperatureUnit::Fahrenheit).heat == "Rear left +18\u00b0 hot");
}

TEST_CASE("the closed menu's line on the tyres and laps is the web's") {
    for (const Json& c : mfdReference()["closed"]) {
        std::array<TyreReading, kWheels> tyres{};
        for (std::size_t i = 0; i < kWheels; i++) {
            tyres[i].temp = c["temps"][i].get<double>();
            tyres[i].wearPct = c["wear"][i].get<double>();
        }
        CHECK(tyresSummary(tyres, TemperatureUnit::Celsius) == c["tyre"].back().get<std::string>());
        CHECK(lapsText(0) == c["stnd"].back().get<std::string>());
    }
}

TEST_CASE("the menu tells of the battery and the fuel as the web's does") {
    std::size_t cautions = 0;
    for (const Json& c : mfdReference()["energy"]) {
        CAPTURE(c.dump());
        const Json& t = c["t"];
        const std::map<std::string, std::string> modes{
            {"CHR", "CHARGE"}, {"LIC", "LOW SPEED"}, {"BAL", "BALANCED"}, {"RAC", "RACE"},
            {"PSH", "ATTACK"}, {"deploy", "120 kW"}, {"none", ""}};
        const auto maybe = [&t](const char* name) {
            return t.contains(name) ? std::optional(t[name].get<double>()) : std::nullopt;
        };
        EnergyNow now;
        if (c["battery"].get<bool>())
            now.charge = t["ersBatteryPercent"].get<double>();
        now.toGive = maybe("ersDeployLeftJ");
        now.toCharge = maybe("ersRechargeLeftJ");
        now.lapCharge = maybe("ersRechargeLimitJ");
        now.mode = modes.at(c["mode"].get<std::string>());
        now.fuel = t["fuelKg"].get<double>();
        now.burns = c["fuelInUse"].get<bool>();
        if (t.contains("race"))
            now.lap = t["race"]["lap"].get<int>();
        if (!c["lapsToGo"].is_null())
            now.lapsToGo = c["lapsToGo"].get<double>();
        const EnergySheet sheet = energySheet(now, lapsIn(c["laps"]));
        std::vector<std::string> said;
        const auto say = [&said](const std::string& text) {
            if (!text.empty())
                said.push_back(text);
        };
        std::size_t warns = 0;
        if (sheet.battery) {
            say("Battery");
            say(js::text(js::round(sheet.charge)) + "%");
            if (!sheet.toGive.empty())
                say("Deploy left");
            say(sheet.toGive);
            if (!sheet.toCharge.empty())
                say("Recharge left");
            say(sheet.toCharge);
            say(sheet.chargeLimit);
            say("Mode");
            say(sheet.mode);
            say("set on Car tab");
            say("Per lap");
            say(sheet.perLap);
            say(sheet.outlook);
            warns += (sheet.noneToGive ? 1 : 0) + (sheet.runsFlat ? 1 : 0);
        }
        if (sheet.burns) {
            say("Fuel");
            say(sheet.fuel);
            say(sheet.fuelLaps);
            say("Fuel / lap");
            say(sheet.fuelPerLap);
            say(sheet.target);
        }
        say(sheet.foot);
        say(sheet.advice);
        CHECK(said == c["texts"].get<std::vector<std::string>>());
        CHECK(std::array{"", "good", "caution"}[static_cast<std::size_t>(sheet.footTone)] ==
              c["tones"][0].get<std::string>());
        CHECK(warns == c["tones"][1].get<std::size_t>());
        cautions += sheet.footTone == EnergySheet::Tone::Caution ? 1 : 0;
    }
    CHECK(cautions > 20);
}
