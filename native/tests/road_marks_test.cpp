#include "render/road_marks.hpp"
#include "sim/surface.hpp"
#include "sim/tyre_marks.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <bit>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace lcd;
using Json = nlohmann::json;

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/road_marks_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

/// As the tool's `hash`
class Hash {
public:
    void add(double value) {
        const auto bits = std::bit_cast<std::uint64_t>(value);
        for (const std::uint32_t word :
             {static_cast<std::uint32_t>(bits >> 32), static_cast<std::uint32_t>(bits)}) {
            a_ = (a_ ^ word) * 0x01000193U;
            a_ ^= a_ >> 15;
            b_ = (b_ ^ word) * 0x5bd1e995U;
            b_ ^= b_ >> 13;
        }
    }
    std::string text() const {
        std::array<char, 17> out{};
        std::snprintf(out.data(), out.size(), "%08x%08x", a_, b_);
        return out.data();
    }

private:
    std::uint32_t a_ = 0x811c9dc5U;
    std::uint32_t b_ = 0x1234567U;
};

template <typename Range> std::string hashOf(const Range& values) {
    Hash hash;
    for (const auto v : values)
        hash.add(static_cast<double>(v));
    return hash.text();
}

std::vector<TrackSample> roadOf(const Json& from) {
    std::vector<TrackSample> out;
    for (const Json& p : from) {
        TrackSample& s = out.emplace_back();
        s.position = {p[0].get<double>(), 0.0, p[1].get<double>()};
        s.binormal = {p[2].get<double>(), 0.0, p[3].get<double>()};
        s.width = p[4].get<double>();
    }
    return out;
}

/// The tool's
class Mulberry {
public:
    explicit Mulberry(std::uint32_t seed) : a_(seed) {}
    double operator()() {
        a_ += 0x6d2b79f5U;
        std::uint32_t t = a_;
        t = (t ^ (t >> 15)) * (t | 1U);
        t ^= t + (t ^ (t >> 7)) * (t | 61U);
        return (t ^ (t >> 14)) / 4294967296.0;
    }

private:
    std::uint32_t a_;
};

} // namespace

TEST_CASE("the road's squares are packed as the web packs them") {
    for (const Json& c : reference().at("layouts")) {
        const std::vector<TrackSample> road = roadOf(c.at("road"));
        CAPTURE(road.size());
        const auto tiles = roadTiles(road, c.at("texels").get<int>(), c.at("most").get<int>());
        const Json& expected = c.at("layout");
        REQUIRE(tiles.has_value() == !expected.is_null());
        if (!tiles)
            continue;
        CHECK(tiles->side == expected.at("tileM").get<double>());
        CHECK(tiles->x == expected.at("minX").get<double>());
        CHECK(tiles->z == expected.at("minZ").get<double>());
        CHECK(tiles->across == expected.at("gridW").get<int>());
        CHECK(tiles->down == expected.at("gridH").get<int>());
        CHECK(tiles->placesInRow == expected.at("slotsPerRow").get<int>());
        CHECK(tiles->used == expected.at("slots").get<int>());
        CHECK(tiles->width == expected.at("atlasW").get<int>());
        CHECK(tiles->height == expected.at("atlasH").get<int>());
        CHECK(hashOf(tiles->places) == expected.at("slotOf").get<std::string>());
        CHECK(hashOf(tiles->index().pixels) == expected.at("index").get<std::string>());
    }
    CHECK_FALSE(roadTiles({}));
}

TEST_CASE("a sliding tyre's mark is as dark as the web's") {
    int dark = 0;
    for (const Json& c : reference().at("slides")) {
        const auto v = c.get<std::array<double, 8>>();
        CAPTURE(c.dump());
        CHECK(lockedShare(v[3], v[4]) == v[5]);
        const TyreSlide slide{v[0], v[1], v[2], v[5]};
        CHECK(slideHeat(slide) == v[6]);
        CHECK(markLevel(slide) == v[7]);
        dark += v[7] > 0.0 && v[7] < 1.0 ? 1 : 0;
    }
    CHECK(dark > 30);
}

TEST_CASE("a drive leaves on the road what the web's does") {
    const Json& names = reference().at("surfaces");
    std::size_t stamped = 0;
    std::size_t faded = 0;
    std::size_t changes = 0;
    for (std::size_t d = 0; d < reference().at("drives").size(); d++) {
        CAPTURE(d);
        const Json& drive = reference().at("drives")[d];
        const auto tiles = roadTiles(roadOf(drive.at("road")));
        REQUIRE(tiles);
        bool drying = false;
        RoadMarks marks(*tiles, Mulberry(drive.at("seed").get<std::uint32_t>()));
        for (std::size_t f = 0; f < drive.at("frames").size(); f++) {
            CAPTURE(f);
            const Json& frame = drive.at("frames")[f];
            const double seconds = frame.at("dt").get<double>();
            const double wetness = frame.value("wetness", 0.0);
            if (const Json& from = frame.at("car"); from.is_null()) {
                marks.lay(seconds, nullptr, wetness);
            } else {
                RoadMarks::Car car;
                car.speed = from.at("speed").get<double>();
                car.turning = from.at("turning").get<double>();
                car.brake = from.at("brake").get<double>();
                car.leftX = from.at("left")[0].get<double>();
                car.leftZ = from.at("left")[1].get<double>();
                for (std::size_t i = 0; i < 4; i++) {
                    const auto w = from.at("wheels")[i].get<std::array<double, 7>>();
                    const auto on = surfaceNamed(names[static_cast<std::size_t>(w[6])].get<std::string>());
                    REQUIRE(on);
                    car.wheels[i] = {w[0], w[1], markLevel({w[2], w[3], w[4], w[5]}), underWheel(*on, w[2])};
                }
                marks.lay(seconds, &car, wetness);
            }
            const bool dried = std::exchange(drying, marks.drying());
            CHECK(drying == (wetness > (dried ? 0.03 : 0.08)));
            changes += dried != drying ? 1 : 0;
            const auto drawn = marks.draw(seconds, frame.value("rain", 0.0));
            const Json& expected = frame.at("drawn");
            REQUIRE(drawn.has_value() == !expected.is_null());
            if (!drawn)
                continue;
            CHECK(drawn->clear == expected.at("clear").get<bool>());
            for (std::size_t i = 0; i < 4; i++)
                CHECK(drawn->fades[i] == static_cast<float>(expected.at("fade")[i].get<double>()));
            REQUIRE(drawn->triangles.size() == expected.at("vertices").get<std::size_t>());
            std::vector<double> values;
            for (const RoadMarks::Vertex& v : drawn->triangles) {
                values.insert(values.end(), v.at.begin(), v.at.end());
                values.insert(values.end(), v.adds.begin(), v.adds.end());
            }
            for (std::size_t i = 0; i < expected.at("first").size(); i++)
                CHECK(values[i] == expected.at("first")[i].get<double>());
            CHECK(hashOf(values) == expected.at("hash").get<std::string>());
            stamped += values.empty() ? 0 : 1;
            faded += drawn->fades[2] > 0.0F ? 1 : 0;
        }
    }
    CHECK(stamped > 500);
    CHECK(faded > 30);
    CHECK(changes > 20);
}
