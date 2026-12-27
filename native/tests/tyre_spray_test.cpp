// The water that tyres throw up, against the web's own code (tools/tyre-spray-reference.ts)
#include "sim/tyre_spray.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>

namespace {

using namespace lcd;
using Json = nlohmann::json;

const Json& sprayReference() {
    static const Json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/tyre_spray_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

/// The tool's row of numbers
class Chances {
public:
    explicit Chances(std::uint32_t seed) : a_(seed) {}
    double operator()() {
        a_ += 0x6d2b79f5U;
        std::uint32_t t = a_;
        t = (t ^ (t >> 15U)) * (t | 1U);
        t ^= t + (t ^ (t >> 7U)) * (t | 61U);
        return (t ^ (t >> 14U)) / 4294967296.0;
    }

private:
    std::uint32_t a_;
};

Vector3 vectorAt(const Json& from, std::size_t i) {
    return {from[i].get<double>(), from[i + 1].get<double>(), from[i + 2].get<double>()};
}

const std::map<std::string, TyreSpray::Amount> kAmounts{{"low", TyreSpray::Amount::low()},
                                                        {"medium", TyreSpray::Amount::medium()},
                                                        {"high", TyreSpray::Amount::high()}};

} // namespace

TEST_CASE("a car throws up as much water as the web's") {
    for (const Json& c : sprayReference().at("amounts"))
        CHECK(sprayAmount(c[0].get<double>(), c[1].get<double>(), c[2].get<double>()) == c[3].get<double>());
}

TEST_CASE("the water flies as in the web") {
    for (const Json& drive : sprayReference().at("drives")) {
        const std::string quality = drive.at("quality").get<std::string>();
        CAPTURE(quality);
        TyreSpray spray{Chances(drive.at("seed").get<std::uint32_t>())};
        spray.set(kAmounts.at(quality));
        std::size_t most = 0;
        for (const Json& f : drive.at("frames")) {
            TyreSpray::Car car;
            for (std::size_t i = 0; i < 4; i++)
                car.tyres[i] = vectorAt(f.at("wheels"), i * 3);
            car.ahead = vectorAt(f.at("ahead"), 0);
            car.speed = f.at("speed").get<double>();
            car.wetness = f.at("wetness").get<double>();
            car.lamps = f.at("lamp").get<double>();
            car.onRoad = f.at("onRoad").get<double>();
            const TyreSpray::Air air{f.at("water").get<double>(), f.at("wind")[0].get<double>(),
                                     f.at("wind")[1].get<double>()};
            spray.advance(f.at("dt").get<double>(), car.onRoad > 0.0 ? &car : nullptr, air);
            REQUIRE(spray.seen().size() == f.at("n").get<std::size_t>());
            most = std::max(most, spray.seen().size());
            for (const Json& p : f.at("puffs")) {
                const SeenSpray& seen = spray.seen()[p[0].get<std::size_t>()];
                const std::array mine{seen.at[0], seen.at[1], seen.at[2],  seen.size,
                                      seen.alpha, seen.turn,  seen.ground, seen.glow};
                for (std::size_t i = 0; i < mine.size(); i++)
                    CHECK(mine[i] == p[i + 1].get<float>());
            }
        }
        CHECK(most > 35);
        spray.clear();
        CHECK(spray.seen().empty());
        spray.advance(0.01, nullptr, {});
        CHECK(spray.seen().empty());
    }
}

TEST_CASE("a lower quality leaves less water in the air at once") {
    TyreSpray spray{Chances(3)};
    TyreSpray::Car car;
    car.speed = 60.0;
    car.wetness = 1.0;
    for (int i = 0; i < 200; i++)
        spray.advance(0.01, &car, {.water = 2.0});
    CHECK(spray.seen().size() > 60);
    spray.set({.puffs = 20});
    spray.advance(0.01, &car, {.water = 2.0});
    CHECK(spray.seen().size() <= 20);
    // New ones take the places of all in turn, so none grows old
    for (int i = 0; i < 100; i++)
        spray.advance(0.01, &car, {.water = 2.0});
    for (const SeenSpray& puff : spray.seen())
        CHECK(puff.size < 2.5F);
}
