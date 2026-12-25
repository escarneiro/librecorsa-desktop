// Whom of a circuit's people a frame draws, and the figure they are, against the web's
// (tools/crowd-reference.ts)
#include "content/track_file.hpp"
#include "render/crowd_look.hpp"

#include "fingerprint.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace lcd;
using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

const Json& crowdReference() {
    static const Json all = [] {
        std::ifstream in(kRepository / "native/tests/crowd_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

std::vector<std::byte> bytesOf(const std::string& base64) {
    static constexpr std::string_view kDigits =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::vector<std::byte> out;
    unsigned buffer = 0;
    int bits = 0;
    for (const char c : base64) {
        if (c == '=')
            break;
        buffer = buffer << 6 | static_cast<unsigned>(kDigits.find(c));
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<std::byte>((buffer >> bits) & 0xFF));
        }
    }
    return out;
}

/// As the tool's `madeGround`
class UnevenGround : public Ground {
public:
    bool at(GroundPoint place, double from, GroundHit& hit) override {
        const double height = place.x * 0.01 - place.z * 0.005;
        if (height > from || std::fmod(std::floor(place.x / 40.0), 5.0) == 0.0)
            return false;
        hit.height = height;
        hit.surface = std::fmod(std::floor(place.z / 30.0), 4.0) == 0.0 ? Surface::Road : Surface::Grass;
        return true;
    }
};

Vector3 vectorOf(const Json& v) {
    return {v.at(0).get<double>(), v.at(1).get<double>(), v.at(2).get<double>()};
}

TEST_CASE("a frame draws the people whom the web draws") {
    const Track pad(loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json"));
    UnevenGround ground;
    for (std::size_t c = 0; const Json& circuit : crowdReference().at("picked")) {
        CAPTURE(c++);
        const Crowd crowd = placeCrowd(parseModel(bytesOf(circuit.at("glb").get<std::string>())), pad,
                                       &ground, circuit.at("seed").get<std::uint32_t>());
        for (std::size_t f = 0; const Json& flight : circuit.at("flights")) {
            CAPTURE(f++);
            const CrowdDetail detail = flight.at("tier") == "high" ? CrowdDetail::High : CrowdDetail::Medium;
            CrowdPick pick(crowd);
            for (std::size_t i = 0; const Json& frame : flight.at("frames")) {
                CAPTURE(i++);
                pick.update(frame.at("now").get<double>(), vectorOf(frame.at("eye")),
                            vectorOf(frame.at("forward")), detail, frame.at("flashes").get<bool>());
                CHECK(pick.seen().size() == frame.at("count"));
                Fingerprint print;
                for (const auto part : {&SeenSpectator::stands, &SeenSpectator::look, &SeenSpectator::dress})
                    for (const SeenSpectator& one : pick.seen())
                        for (const float v : one.*part)
                            print.add(double{v});
                const Json& hash = frame.at("hash");
                CHECK(print.matches({"", hash.at(0).get<std::uint32_t>(), hash.at(1).get<std::uint32_t>()}));
            }
        }
    }
}

TEST_CASE("low graphics draw no people, and more or fewer appear at once") {
    Crowd crowd;
    crowd.people = {{.place = {0.0, 0.0, -20.0}, .keep = 0.5}, {.place = {0.0, 0.0, -160.0}, .keep = 0.01}};
    CrowdPick pick(crowd);
    const auto seen = [&](CrowdDetail detail) {
        pick.update(0.0, {}, {0.0, 0.0, -1.0}, detail, false);
        return pick.seen().size();
    };
    CHECK(seen(CrowdDetail::High) == 2);
    CHECK(seen(CrowdDetail::Medium) == 0);
    CHECK(seen(CrowdDetail::None) == 0);
    CHECK(seen(CrowdDetail::High) == 2);
}

TEST_CASE("the figure is the web's") {
    const Json& expected = crowdReference().at("figure");
    const Figure figure = crowdFigure();
    std::vector<float> at;
    std::vector<float> normals;
    std::vector<float> rig;
    for (const FigureCorner& corner : figure.corners) {
        at.insert(at.end(), corner.at.begin(), corner.at.end());
        normals.insert(normals.end(), corner.normal.begin(), corner.normal.end());
        rig.insert(rig.end(), corner.rig.begin(), corner.rig.end());
    }
    CHECK(at == expected.at("position").get<std::vector<float>>());
    CHECK(normals == expected.at("normal").get<std::vector<float>>());
    CHECK(rig == expected.at("aRig").get<std::vector<float>>());
    CHECK(figure.indices == expected.at("indices").get<std::vector<std::uint16_t>>());
}

} // namespace
