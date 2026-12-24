#include "sim/car_particles.hpp"

#include "render/particles.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <numeric>
#include <string>
#include <vector>

namespace {

using namespace lcd;
using Json = nlohmann::json;

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/car_particles_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

std::function<double()> mulberry32(std::uint32_t seed) {
    return [a = seed]() mutable {
        a += 0x6d2b79f5U;
        std::uint32_t t = a;
        t = (t ^ (t >> 15)) * (t | 1U);
        t ^= t + (t ^ (t >> 7)) * (t | 61U);
        return static_cast<double>(t ^ (t >> 14)) / 4294967296.0;
    };
}

bool near(double ours, double web, double within = 2e-5) {
    return std::abs(ours - web) <= within * std::max(1.0, std::abs(web));
}

Vector3 vectorOf(const Json& from, std::size_t at = 0) {
    return {from[at].get<double>(), from[at + 1].get<double>(), from[at + 2].get<double>()};
}

CarParticles::Car carOf(const Json& from) {
    CarParticles::Car out;
    out.speed = from["speed"].get<double>();
    out.left = vectorOf(from["left"]);
    out.ahead = vectorOf(from["ahead"]);
    for (std::size_t i = 0; i < 4; i++) {
        const Json& w = from["wheels"][i];
        const std::string name = reference()["surfaces"][w[8].get<std::size_t>()].get<std::string>();
        out.wheels[i] = {vectorOf(w),
                         w[3].get<double>(),
                         {w[4].get<double>(), w[5].get<double>(), w[6].get<double>(), w[7].get<double>()},
                         surfaceNamed(name).value(),
                         w[9].get<double>()};
    }
    return out;
}

CarParticles::Amount amountOf(const std::string& quality) {
    return quality == "low"      ? CarParticles::Amount::low()
           : quality == "medium" ? CarParticles::Amount::medium()
                                 : CarParticles::Amount::high();
}

template <typename Array> void append(std::vector<double>& to, const Array& from) {
    for (const float v : from)
        to.push_back(double{v});
}

/// What the web's frame has: every number, or their count, sum and sum of squares
void check(const std::vector<double>& ours, const Json& web) {
    const bool whole = web.empty() || web[0].is_array();
    if (!whole) {
        REQUIRE(ours.size() == web[0].get<std::size_t>());
        const double sum = std::accumulate(ours.begin(), ours.end(), 0.0);
        const double squares = std::inner_product(ours.begin(), ours.end(), ours.begin(), 0.0);
        const double apart = 1e-5 * std::max(1.0, std::sqrt(squares * static_cast<double>(ours.size())));
        CHECK(std::abs(sum - web[1].get<double>()) <= apart);
        CHECK(near(squares, web[2].get<double>()));
        return;
    }
    const std::size_t each = web.empty() ? 1 : web[0].size();
    REQUIRE(ours.size() == each * web.size());
    for (std::size_t i = 0; i < web.size(); i++)
        for (std::size_t j = 0; j < each; j++) {
            CAPTURE(i);
            CAPTURE(j);
            REQUIRE(near(ours[i * each + j], web[i][j].get<double>()));
        }
}

void checkMarks(const CarParticles& particles, const Json& web) {
    REQUIRE(particles.marks().size() == web.size());
    for (std::size_t i = 0; i < web.size(); i++) {
        CAPTURE(i);
        std::vector<double> ours;
        for (const auto& corner : particles.marks()[i].corners)
            append(ours, corner);
        append(ours, particles.marks()[i].colour);
        ours.push_back(double{particles.marks()[i].alpha});
        for (std::size_t j = 0; j < ours.size(); j++)
            REQUIRE(near(ours[j], web[i][j].get<double>()));
    }
}

TEST_CASE("What a driven car's tyres throw up and leave beside the road is the web's") {
    int seenPuffs = 0;
    int seenChunks = 0;
    for (const Json& drive : reference()["drives"]) {
        const std::string quality = drive["quality"].get<std::string>();
        CAPTURE(quality);
        CarParticles particles(mulberry32(drive["seed"].get<std::uint32_t>()));
        particles.set(amountOf(quality));
        int frame = 0;
        for (const Json& step : drive["frames"]) {
            frame++;
            CAPTURE(frame);
            std::optional<CarParticles::Car> car;
            if (!step["car"].is_null())
                car = carOf(step["car"]);
            particles.advance(step["dt"].get<double>(), car ? &*car : nullptr, step["wet"].get<double>());
            const bool whole = step["puffs"].empty() || step["puffs"][0].is_array();
            std::vector<double> puffs;
            for (const SeenPuff& p : particles.puffs()) {
                append(puffs, p.at);
                for (const float v : {p.size, p.alpha, p.turn})
                    puffs.push_back(double{v});
                if (whole && !step["puffs"].empty()) {
                    // The web rounds the colour to a screen's 256 steps on the way
                    const Json& web = step["puffs"][puffs.size() / 9];
                    for (std::size_t i = 0; i < 3; i++) {
                        REQUIRE(near(double{p.colour[i]}, web[6 + i].get<double>(), 0.005));
                        puffs.push_back(web[6 + i].get<double>());
                    }
                }
            }

            check(puffs, step["puffs"]);
            CAPTURE("chunks");
            std::vector<double> chunks;
            for (const SeenChunk& c : particles.chunks()) {
                append(chunks, c.at);
                append(chunks, c.size);
                append(chunks, c.turn);
                append(chunks, c.colour);
            }
            check(chunks, step["chunks"]);
            CHECK(particles.marks().size() ==
                  std::min(CarParticles::kMostMarks, step["marks"].get<std::size_t>()));
            seenPuffs += static_cast<int>(particles.puffs().size());
            seenChunks += static_cast<int>(particles.chunks().size());
        }
        checkMarks(particles, drive["marks"]);
    }
    CHECK(seenPuffs > 10000);
    CHECK(seenChunks > 10000);
}

TEST_CASE("The oldest marks beside the road make room for new ones") {
    const Json& ring = reference()["ring"];
    CarParticles particles(mulberry32(ring["seed"].get<std::uint32_t>()));
    for (const Json& step : ring["frames"]) {
        std::optional<CarParticles::Car> car;
        if (!step["car"].is_null())
            car = carOf(step["car"]);
        particles.advance(step["dt"].get<double>(), car ? &*car : nullptr, step["wet"].get<double>());
    }
    CHECK(ring["frames"].back()["marks"].get<int>() > 900);
    checkMarks(particles, ring["marks"]);
    particles.clear();
    CHECK(particles.marks().empty());
    CHECK(particles.puffs().empty());
    CHECK(particles.chunks().empty());
}

TEST_CASE("Each quality has as many particles as in the web") {
    for (const Json& web : reference()["amounts"]) {
        const CarParticles::Amount ours = amountOf(web["quality"].get<std::string>());
        CHECK(ours.puffs == web["puffs"].get<std::size_t>());
        CHECK(ours.chunks == web["chunks"].get<std::size_t>());
        CHECK(ours.rates.small == web["rate"].get<double>());
        CHECK(ours.rates.chunks == web["chunkRate"].get<double>());
        CHECK(ours.chunkSize == web["chunkSize"].get<double>());
        CHECK(ours.pieces == web["pieces"].get<int>());
    }
}

TEST_CASE("A tyre smokes as in the web") {
    for (const Json& s : reference()["slides"])
        CHECK(smokeLevel({s[0].get<double>(), s[1].get<double>(), s[2].get<double>(), s[3].get<double>()}) ==
              s[4].get<double>());
}

TEST_CASE("The thrown stones have the web's shape") {
    const std::vector<RockCorner> rock = rockCorners();
    const Json& web = reference()["rock"];
    REQUIRE(rock.size() * 3 == web["at"].size());
    for (std::size_t i = 0; i < rock.size(); i++)
        for (std::size_t j = 0; j < 3; j++) {
            CHECK(near(double{rock[i].at[j]}, web["at"][i * 3 + j].get<double>(), 1e-6));
            CHECK(near(double{rock[i].normal[j]}, web["normal"][i * 3 + j].get<double>(), 1e-6));
        }
}

/// A car that stands on the road, or goes along it
CarParticles::Car made(double along, double speed, Surface surface) {
    CarParticles::Car car;
    car.speed = speed;
    for (std::size_t i = 0; i < 4; i++)
        car.wheels[i] = {{i % 2 == 0 ? 0.8 : -0.8, 0.33, along + (i < 2 ? 1.3 : -1.3)},
                         0.0,
                         {3000.0, 0.3, 0.1, 0.0},
                         surface,
                         speed / 0.33};
    return car;
}

TEST_CASE("Effects can be forced on a car that drives quietly") {
    const auto after = [](const CarParticles::Forced& forced) {
        CarParticles particles(mulberry32(1));
        particles.force(forced);
        for (int i = 0; i < 60; i++) {
            const CarParticles::Car car = made(i * 0.2, 12.0, Surface::Road);
            particles.advance(1.0 / 60.0, &car);
        }
        return std::array{particles.puffs().size(), particles.chunks().size(), particles.marks().size()};
    };
    CHECK(after({}) == std::array<std::size_t, 3>{});
    const auto smoking = after({.smoke = true, .slide = false, .ground = {}});
    CHECK(smoking[0] > 60);
    CHECK(smoking[1] == 0);
    const auto gravel = after({.smoke = false, .slide = true, .ground = Surface::Gravel});
    CHECK(gravel[0] > 10);
    CHECK(gravel[1] > 40);
}

TEST_CASE("Fewer particles at once when the graphics are turned down") {
    CarParticles particles(mulberry32(1));
    particles.force({.smoke = true, .slide = true, .ground = Surface::Gravel});
    CarParticles::Amount amount = CarParticles::Amount::high();
    particles.set(amount);
    for (int i = 0; i < 90; i++) {
        const CarParticles::Car car = made(i * 0.2, 12.0, Surface::Road);
        particles.advance(1.0 / 60.0, &car);
    }
    REQUIRE(particles.puffs().size() > 30);
    REQUIRE(particles.chunks().size() > 30);
    amount.puffs = 20;
    amount.chunks = 10;
    particles.set(amount);
    particles.advance(0.0, nullptr);
    CHECK(particles.puffs().size() == 20);
    CHECK(particles.chunks().size() == 10);
    amount.puffs = amount.chunks = 0;
    particles.set(amount);
    const CarParticles::Car car = made(20.0, 12.0, Surface::Road);
    particles.advance(0.1, &car);
    CHECK(particles.puffs().empty());
    CHECK(particles.chunks().empty());
}

TEST_CASE("Dust off paved run-off, spray off wet earth, and no marks from a crawling car") {
    struct Seen final : WheelDebris::Sink {
        std::vector<Puff> puffs;
        void add(const Chunk&) override {}
        void add(const Puff& puff) override { puffs.push_back(puff); }
    };
    const auto after = [](WheelDebris::Wheel wheel, double wet) {
        WheelDebris debris;
        Seen seen;
        wheel.speedZ = 20.0;
        for (int i = 0; i < 60; i++)
            debris.advance(wheel, 1.0 / 60.0, wet, {}, mulberry32(3), seen);
        return seen.puffs;
    };
    CHECK(after({.on = Under::Paved, .slide = 0.7}, 0.0).empty());
    CHECK(after({.on = Under::Paved, .slide = 0.75}, 0.0).empty());
    CHECK(after({.on = Under::Paved, .slide = 1.0}, 0.0).size() >= 5);
    CHECK(after({.on = Under::Paved, .slide = 1.0}, 1.0).empty());
    const std::vector<Puff> spray = after({.on = Under::Grass, .slide = 1.0}, 1.0);
    REQUIRE(!spray.empty());
    for (const Puff& puff : spray) {
        CHECK(puff.colour[0] == doctest::Approx(0.072));
        CHECK(puff.colour[1] == doctest::Approx(0.0512));
        CHECK(puff.colour[2] == doctest::Approx(0.0352));
    }
    const auto marks = [](double speed) {
        CarParticles particles(mulberry32(1));
        for (int i = 0; i < 60; i++) {
            const CarParticles::Car car = made(i * 0.4, speed, Surface::Grass);
            particles.advance(1.0 / 60.0, &car);
        }
        return particles.marks().size();
    };
    CHECK(marks(2.4) == 0);
    CHECK(marks(2.6) > 100);
}

} // namespace

TEST_CASE("smoke and marks darken with the day") {
    // The web's: 0.3 + 0.7 of a level that runs from 3 degrees under the horizon to 14 over it
    CHECK(smokeLight({.elevation = 50.0}) == doctest::Approx(1.0));
    CHECK(smokeLight({.elevation = 14.0}) == doctest::Approx(1.0));
    CHECK(smokeLight({.elevation = 5.5}) == doctest::Approx(0.65));
    CHECK(smokeLight({.elevation = -3.0}) == doctest::Approx(0.3));
    CHECK(smokeLight({.elevation = -40.0}) == doctest::Approx(0.3));
    CHECK(smokeLight({.elevation = 50.0, .cloud = 1.0}) == doctest::Approx(0.72));
    CHECK(markLight({.elevation = 50.0}) == doctest::Approx(1.0));
    CHECK(markLight({.elevation = 5.5}) == doctest::Approx(0.515));
    CHECK(markLight({.elevation = -40.0}) == doctest::Approx(0.03));
}
