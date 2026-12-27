#include "hud/qualifying_words.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

/// Against the texts of the web's own parts (tools/qualifying-reference.ts)
namespace {

using Json = nlohmann::json;

Json reference() {
    std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/qualifying_reference.json");
    REQUIRE(in.is_open());
    return Json::parse(in);
}

std::optional<double> some(const Json& of) {
    return of.is_null() ? std::nullopt : std::optional(of.get<double>());
}

} // namespace

TEST_CASE("qualifying: the pill's words are the web's") {
    const Json made = reference();
    REQUIRE(made["pills"].size() == 40);
    for (const Json& of : made["pills"]) {
        const auto [line, best] = lcd::hud::qualifyingLine({.left = of["remainingS"],
                                                            .lastLap = of["lastLap"],
                                                            .counts = of["lapCounts"],
                                                            .best = some(of["bestMs"])});
        const std::string badge = of["lastLap"] ? "Last lap" : "Qualifying";
        CHECK(std::vector<std::string>{badge, line, "Best", best} == of["texts"].get<std::vector<std::string>>());
    }
}

TEST_CASE("qualifying: the grid's laps are the web's") {
    const Json made = reference();
    REQUIRE(made["grids"].size() == 20);
    for (const Json& of : made["grids"]) {
        std::vector<std::optional<double>> laps;
        for (const Json& lap : of["laps"])
            laps.push_back(some(lap));
        std::vector<std::string> texts;
        for (const std::string& lap : lcd::hud::qualifierLaps(laps)) {
            texts.push_back(std::to_string(texts.size() / 3 + 1));
            texts.push_back("C" + std::to_string(texts.size() / 3));
            texts.push_back(lap);
        }
        CHECK(texts == of["texts"].get<std::vector<std::string>>());
    }
}
