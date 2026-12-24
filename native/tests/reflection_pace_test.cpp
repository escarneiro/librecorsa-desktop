#include "render/reflection_pace.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <fstream>

namespace {

using lcd::ReflectionPace;

TEST_CASE("the car's surroundings are drawn side by side as often as in the web") {
    std::ifstream file(LCD_REPOSITORY "/native/tests/reflection_pace_reference.json");
    const nlohmann::json drives = nlohmann::json::parse(file);
    CHECK(drives.size() == 30);
    int sides = 0;
    int blurs = 0;
    for (const nlohmann::json& drive : drives) {
        ReflectionPace pace;
        for (std::size_t i = 0; i < drive.size(); i++) {
            CAPTURE(i);
            const auto frame = drive[i].get<std::array<double, 8>>();
            pace.setRate(static_cast<ReflectionPace::Rate>(static_cast<int>(frame[4])));
            const ReflectionPace::Step step = pace.next(frame[0], {frame[1], frame[2], frame[3]});
            REQUIRE(step.sides == static_cast<int>(frame[6]));
            if (step.sides > 0)
                REQUIRE(step.side == static_cast<int>(frame[5]));
            REQUIRE(step.blurs == (frame[7] != 0.0));
            sides += step.sides == 1 ? 1 : 0;
            blurs += step.blurs ? 1 : 0;
        }
    }
    CHECK(sides > 1000);
    CHECK(blurs > 150);
}

TEST_CASE("another circuit's surroundings are drawn at once") {
    ReflectionPace pace;
    CHECK(!pace.ready());
    CHECK(pace.next(0.0, {}).sides == 6);
    CHECK(pace.ready());
    pace.startOver();
    CHECK(!pace.ready());
    CHECK(pace.next(1.0, {}).sides == 6);
    pace.setRate(ReflectionPace::Rate::Off);
    CHECK(!pace.ready());
    CHECK(pace.next(2.0, {}).sides == 0);
}

} // namespace
