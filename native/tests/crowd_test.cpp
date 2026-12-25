// The people in a circuit's stands and at its marshal posts, against the web's on the same made-up circuits
// (tools/crowd-reference.ts)
#include "content/crowd.hpp"
#include "content/track_file.hpp"

#include "fingerprint.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace lcd;
using Json = nlohmann::json;
using Kind = Spectator::Kind;

const std::filesystem::path kRepository = LCD_REPOSITORY;

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(kRepository / "native/tests/crowd_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

std::vector<std::byte> decoded(const std::string& base64) {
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
class MadeGround : public Ground {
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

using Numbers = std::array<std::vector<double>, 4>;

/// As the web keeps them, in 32-bit numbers: places and yaws, looks, colours, shares
Numbers numbersOf(const Crowd& crowd) {
    Numbers out;
    for (const Spectator& one : crowd.people) {
        for (const double v : {one.place.x, one.place.y, one.place.z, one.yaw})
            out[0].push_back(static_cast<float>(v));
        for (const double v : {one.seed, static_cast<double>(one.kind), one.size, one.flashes})
            out[1].push_back(static_cast<float>(v));
        for (const double v : {one.shirt[0], one.shirt[1], one.shirt[2], one.trousers})
            out[2].push_back(static_cast<float>(v));
        out[3].push_back(static_cast<float>(one.keep));
    }
    return out;
}

void checkCrowd(const Crowd& crowd, const Json& expected) {
    const Json& survey = expected.at("survey");
    CHECK(crowd.count(Kind::Seated) == survey.at("seats"));
    CHECK(crowd.count(Kind::Marshal) == survey.at("marshals"));
    CHECK(crowd.count(Kind::Flash) == survey.at("flashes"));
    CHECK(crowd.ownCrowd == survey.at("ownCrowd"));
    CHECK(crowd.ownMarshals == survey.at("ownMarshals"));
    CHECK(crowd.posts == survey.at("posts"));
    REQUIRE(crowd.people.size() == expected.at("count"));
    const Numbers numbers = numbersOf(crowd);
    for (const Json& one : expected.at("some")) {
        const auto i = one.at(0).get<std::size_t>();
        for (std::size_t k = 0; k < 4; k++) {
            CHECK(numbers[0][i * 4 + k] == one.at(1 + k).get<double>());
            CHECK(numbers[1][i * 4 + k] == one.at(5 + k).get<double>());
            CHECK(numbers[2][i * 4 + k] == one.at(9 + k).get<double>());
        }
        CHECK(numbers[3][i] == one.at(13).get<double>());
    }
    for (std::size_t k = 0; k < numbers.size(); k++) {
        Fingerprint print;
        for (const double v : numbers[k])
            print.add(v);
        const Json& hash = expected.at("hashes").at(k);
        CHECK(print.matches({"", hash.at(0).get<std::uint32_t>(), hash.at(1).get<std::uint32_t>()}));
    }
}

TEST_CASE("people sit and stand where the web puts them") {
    const Track pad(loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json"));
    const Track hills(loadTrack(kRepository / "native/tests/hilly_track.json"));
    MadeGround ground;
    for (std::size_t i = 0; const Json& c : reference().at("circuits")) {
        CAPTURE(i++);
        const Model model = parseModel(decoded(c.at("glb").get<std::string>()));
        const Crowd crowd =
            placeCrowd(model, c.contains("hills") ? hills : pad,
                       c.at("ground").get<bool>() ? &ground : nullptr, c.at("seed").get<std::uint32_t>());
        checkCrowd(crowd, c);
        // The nodes that stand for people, by their names here; one part of a node's several stays as it is
        std::vector<std::string> names;
        for (const std::size_t node : crowd.standIns)
            names.push_back(model.nodes[node].name);
        std::vector<std::string> expected;
        for (const Json& name : c.at("standIns"))
            if (name.get<std::string>().starts_with("n"))
                expected.push_back(name.get<std::string>());
        CHECK(names == expected);
    }
}

TEST_CASE("a circuit's own model has the web's people") {
    // A local one, made with the tool's MODEL
    const char* file = std::getenv("LCD_CROWD_REFERENCE");
    if (file == nullptr)
        return;
    std::ifstream in(file);
    REQUIRE(in);
    const Json own = Json::parse(in).at("own");
    const Track track(loadTrack(own.at("circuit").get<std::string>()));
    const Model model = loadModel(std::filesystem::path(own.at("model").get<std::string>()));
    checkCrowd(placeCrowd(model, track, nullptr, own.at("seed").get<std::uint32_t>()), own);
}

TEST_CASE("a circuit's people are always the same") {
    CHECK(crowdSeed("test_pad") == 8U * 7919U + 't');
    CHECK(crowdSeed("") == 0U);
}

} // namespace
