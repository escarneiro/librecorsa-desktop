#include "content/car_fumes.hpp"

#include "core/matrix.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <vector>

namespace car_fumes_test {

namespace {

using namespace lcd;
using Json = nlohmann::json;

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/car_fumes_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

/// The web's shapes, in ours
struct Shape {
    double wide;
    double tall;
    double deep;
};

/// How far the worst number is from the web's, in shares of it or of a hundredth
double worst(const SeenFume& fume, const Json& web, const Shape& shape) {
    const Matrix place = placement(
        {fume.at[0], fume.at[1], fume.at[2]}, {fume.turn[0], fume.turn[1], fume.turn[2], fume.turn[3]},
        {fume.size[0] / shape.wide, fume.size[1] / shape.tall, fume.size[2] / shape.deep});
    std::vector<double> ours(place.begin(), place.end());
    ours.insert(ours.end(), {fume.colour[0], fume.colour[1], fume.colour[2], fume.alpha});
    double out = 0.0;
    for (std::size_t i = 0; i < ours.size(); i++) {
        const double theirs = web[i].get<double>();
        out = std::max(out, std::abs(ours[i] - theirs) / std::max(0.01, std::abs(theirs)));
    }
    return out;
}

CarReadings readings(const Json& of) {
    CarReadings car{.throttle = of[0], .brake = of[1], .gear = of[2], .rpm = of[3], .speedKmh = of[4]};
    car.stalled = of[5] != 0;
    for (std::size_t i = 0; i < 4; i++)
        car.brakeTemps[i] = of[6 + i];
    if (of.size() > 11) {
        car.brokenFront = of[11];
        car.brokenRear = of[12];
        car.broken = of[13];
    }
    return car;
}

} // namespace

TEST_CASE("A car's flames, exhaust smoke, brake dust and sparks are the web's") {
    const Json& drives = reference()["drives"];
    REQUIRE(drives.size() > 20);
    std::array<std::size_t, 4> compared{};
    for (std::size_t n = 0; n < drives.size(); n++) {
        CAPTURE(n);
        CarFumes fumes(drives[n]["effects"]);
        const Json& frames = drives[n]["frames"];
        for (std::size_t i = 0; i < frames.size(); i++) {
            CAPTURE(i);
            const Json& frame = frames[i];
            fumes.advance(frame["car"][10], readings(frame["car"]));
            std::vector<SeenFume> puffs;
            for (const SeenPuff& p : fumes.puffs())
                puffs.push_back(
                    {p.at, {p.size, p.size, p.size}, {0.0F, 0.0F, 0.0F, 1.0F}, p.colour, p.alpha});
            const std::array<const std::vector<SeenFume>*, 4> ours{&fumes.flames(), &fumes.cores(), &puffs,
                                                                   &fumes.sparks()};
            constexpr std::array<Shape, 4> kShapes{
                {{0.84, 1.0, 0.84}, {0.46, 0.56, 0.46}, {1.0, 1.0, 1.0}, {0.016, 0.016, 0.15}}};
            for (std::size_t k = 0; k < 4; k++) {
                CAPTURE(k);
                REQUIRE(ours[k]->size() == frame["counts"][k].get<std::size_t>());
                if (!frame.contains("all"))
                    continue;
                for (std::size_t j = 0; j < ours[k]->size(); j++)
                    CHECK(worst((*ours[k])[j], frame["all"][k][j], kShapes[k]) < 1e-5);
                compared[k] += ours[k]->size();
            }
        }
    }
    // Enough of each to mean something
    for (const std::size_t some : compared)
        CHECK(some > 100);
}

TEST_CASE("Flames can be made to spit, and a new drive begins with none") {
    const Json effects =
        Json::parse(R"({"exhaustFlames": [{"position": [0, 0.3, -2], "direction": [0, 0, -1]}],
        "particles": [{"kind": "exhaust_smoke", "position": [0, 0.3, -2], "direction": [0, 0, -1]}]})");
    CarFumes fumes(effects);
    REQUIRE(fumes.any());
    const CarReadings idling{.gear = 0, .rpm = 900.0};
    const auto spits = [&] {
        std::size_t seen = 0;
        for (int i = 0; i < 120; i++) {
            fumes.advance(1.0 / 60.0, idling);
            seen += fumes.flames().size();
        }
        return seen;
    };
    CHECK(spits() == 0);
    CHECK(!fumes.puffs().empty());
    fumes.force(true);
    CHECK(spits() > 40);
    // In a pause all stays as it is
    const std::vector<SeenPuff> before = fumes.puffs();
    fumes.advance(0.0, idling);
    REQUIRE(fumes.puffs().size() == before.size());
    CHECK(fumes.puffs().front().at == before.front().at);
    fumes.clear();
    CHECK(fumes.puffs().empty());
    CHECK(fumes.flames().empty());
    fumes.force(false);
    fumes.advance(1.0 / 60.0, idling);
    CHECK(fumes.puffs().empty());
    CHECK(fumes.flames().empty());
    CHECK(!CarFumes().any());
    CHECK(!CarFumes(Json::object()).any());
}

TEST_CASE("An engine smokes from a bad hit in front, and until it is repaired") {
    CarFumes fumes(Json::parse(R"({"particles": [{"kind": "engine_smoke", "position": [0, 0.8, 1.5]}]})"));
    const auto puffsAt = [&](double front, double all) {
        fumes.clear();
        for (int i = 0; i < 60; i++)
            fumes.advance(1.0 / 60.0, {.brokenFront = front, .brokenRear = 1.0, .broken = all});
        return fumes.puffs().size();
    };
    CHECK(puffsAt(0.35, 0.43) == 0);
    CHECK(puffsAt(1.0, 0.0) > 3);
    CHECK(puffsAt(0.0, 1.0) > 2);
    CHECK(puffsAt(0.0, 0.0) == 0);
}

TEST_CASE("Flames wait for 1200 rpm, and smoke never thins out altogether, whatever a mod asks for") {
    const Json effects = Json::parse(R"({"exhaustFlames": [{"position": [0, 0.3, -2], "minRpm": 100}],
        "particles": [{"kind": "exhaust_smoke", "position": [0, 0.3, -2], "intensity": 0}]})");
    const auto flamesAfterLifting = [&](double rpm) {
        CarFumes fumes(effects);
        fumes.advance(0.01, {.throttle = 1.0, .gear = 2, .rpm = rpm});
        fumes.advance(0.01, {.throttle = 0.0, .gear = 2, .rpm = rpm});
        fumes.advance(0.01, {.throttle = 0.0, .gear = 2, .rpm = rpm});
        return fumes.flames().size();
    };
    CHECK(flamesAfterLifting(1150.0) == 0);
    CHECK(flamesAfterLifting(1250.0) == 1);
    CarFumes fumes(effects);
    std::size_t seen = 0;
    for (int i = 0; i < 600; i++) {
        fumes.advance(0.1, {.rpm = 900.0});
        seen += fumes.puffs().size();
    }
    // 5.5 a second at a standstill, of which it leaves a twentieth
    CHECK(seen > 30);
}

} // namespace car_fumes_test
