// The Garage's tyre and brake card against the web's own, rendered (tools/tyre-card-reference.ts)
#include "core/js_text.hpp"
#include "hud/tyre_card.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>

namespace {

using namespace lcd;
using namespace lcd::hud;
using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(kRepository / "native/tests/tyre_card_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

/// A number, or `{ number }` for what JSON can't write
double numberOf(const Json& value) {
    if (value.is_number())
        return value.get<double>();
    const std::string text = value.at("number").get<std::string>();
    if (text == "NaN")
        return std::numeric_limits<double>::quiet_NaN();
    if (text == "-0")
        return -0.0;
    return text == "Infinity" ? std::numeric_limits<double>::infinity() : -std::numeric_limits<double>::infinity();
}

TyreReading readingOf(const Json& c) {
    TyreReading t;
    t.temp = numberOf(c.at("temp"));
    for (std::size_t k = 0; k < 3; k++)
        t.bands[k] = numberOf(c.at("bands")[k]);
    t.wearPct = numberOf(c.at("wearPct"));
    t.flatSpot = numberOf(c.at("flatSpot"));
    t.graining = numberOf(c.at("graining"));
    t.blistering = numberOf(c.at("blistering"));
    t.dirt = numberOf(c.at("dirt"));
    t.psi = numberOf(c.at("psi"));
    t.bestPsi = numberOf(c.at("bestPsi"));
    t.brake = numberOf(c.at("brake"));
    t.brakeCore = numberOf(c.at("brakeCore"));
    t.padGrip = numberOf(c.at("padGrip"));
    return t;
}

const char* toneName(CardTone tone) {
    switch (tone) {
    case CardTone::Fog: return "fog";
    case CardTone::Slate: return "slate";
    case CardTone::Ideal: return "ideal";
    case CardTone::Caution: return "caution";
    case CardTone::Loss: return "loss";
    }
    return "?";
}

const char* conditionWord(TyreCondition condition) {
    switch (condition) {
    case TyreCondition::Grain: return "Grain";
    case TyreCondition::Blister: return "Blister";
    case TyreCondition::FlatSpot: return "Flat";
    case TyreCondition::Dirt: return "Dirt";
    }
    return "?";
}

/// A colour as the web writes it in a style; React leaves out a style it can't write
std::string colourText(const Rgb& c) {
    return cssText(c);
}

/// A corner as the reference tool reads it out of the HTML
Json shown(const TyreCornerReadings& c) {
    Json out;
    out["edge"] = colourText(c.edge);
    out["bands"] = Json::array({colourText(c.bands[0]), colourText(c.bands[1]), colourText(c.bands[2])});
    out["treadFill"] = js::text(c.treadFill);
    out["letters"] = c.innerLeft ? "IMO" : "OMI";
    out["flatSpot"] = c.flatSpot ? Json(js::text(*c.flatSpot)) : Json(nullptr);
    out["brakeFill"] = js::text(c.brakeFill);
    out["brakeColour"] = colourText(c.brakeColour);
    out["coreTick"] = c.coreTick ? Json(js::text((1.0 - *c.coreTick) * 100.0)) : Json(nullptr);
    out["life"] = c.life;
    out["lifeTone"] = toneName(c.lifeTone);
    out["temperature"] = c.temperature;
    out["temperatureColour"] = colourText(c.temperatureColour);
    out["pressure"] = c.pressure;
    out["pressureDelta"] = c.pressureDelta;
    out["deltaTone"] = toneName(c.deltaTone);
    out["brake"] = c.brake;
    out["brakeText"] = colourText(c.brakeColour);
    out["padGrip"] = c.padGrip;
    out["conditions"] = Json::array();
    for (const TyreCondition k : c.conditions)
        out["conditions"].push_back(conditionWord(k));
    return out;
}

} // namespace

TEST_CASE("the tyre card shows each corner as the web's") {
    int checked = 0;
    for (const Json& card : reference().at("cards")) {
        std::array<TyreReading, kWheels> tyres{};
        for (std::size_t i = 0; i < kWheels; i++)
            tyres[i] = readingOf(card.at("corners")[i]);
        const std::array<double, 2> window{numberOf(card.at("window")[0]), numberOf(card.at("window")[1])};
        const TyreCardReadings got = tyreCardReadings(tyres, window, TemperatureUnit::Celsius, PressureUnit::Bar);
        const Json& want = card.at("shown");
        CHECK(got.window == want.at("window").get<std::string>());
        for (std::size_t i = 0; i < kWheels; i++) {
            const Json mine = shown(got.corners[i]);
            const Json& theirs = want.at("corners")[i];
            for (const auto& [key, value] : theirs.items()) {
                INFO("card ", checked, ", corner ", i, ", ", key, ": ", card.at("corners")[i].dump());
                CHECK(mine.at(key).dump() == value.dump());
            }
        }
        checked++;
    }
    CHECK(checked == 1000);
}

TEST_CASE("temperatures and pressures in each unit are written as the web's") {
    const Json& all = reference();
    int checked = 0;
    for (const Json& one : all.at("formats")) {
        const double x = numberOf(one.at("x"));
        for (std::size_t u = 0; u < all.at("units").size(); u++) {
            const Json& units = all.at("units")[u];
            const TemperatureUnit temperature =
                units.at("temperature") == "f" ? TemperatureUnit::Fahrenheit : TemperatureUnit::Celsius;
            const PressureUnit pressure = units.at("pressure") == "psi" ? PressureUnit::Psi : PressureUnit::Bar;
            const Json& want = one.at("shown")[u];
            INFO("x ", one.at("x").dump(), " in ", units.dump());
            CHECK(formatTemperature(x, temperature) == want[0].get<std::string>());
            CHECK(formatTemperature(x, temperature, true) == want[1].get<std::string>());
            CHECK(formatPressure(x, pressure) == want[2].get<std::string>());
            CHECK(formatPressureDelta(x, pressure) == want[3].get<std::string>());
        }
        checked++;
    }
    CHECK(checked == 3000);
}

TEST_CASE("the heat colours follow the palette they are given") {
    HeatPalette palette;
    palette.ideal = {10, 20, 30};
    // Inside the window, and a disc at its working heat, are the ideal colour itself
    CHECK(tyreHeatColour(95.0, {85.0, 105.0}, palette) == Rgb{10, 20, 30});
    CHECK(brakeGlowColour(600.0, palette) == Rgb{10, 20, 30});
    // A NaN reading mixes to NaN, as the web's "rgb(NaN, NaN, NaN)"
    CHECK(cssText(tyreHeatColour(std::nan(""), {85.0, 105.0})) == "rgb(NaN, NaN, NaN)");
}
