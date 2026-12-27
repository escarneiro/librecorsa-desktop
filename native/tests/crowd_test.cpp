// The people in a circuit's stands and at its marshal posts, against the web's on the same made-up circuits
// (tools/crowd-reference.ts)
#include "content/crowd.hpp"
#include "content/flag_posts.hpp"
#include "content/track_file.hpp"
#include "core/jsmath.hpp"
#include "sim/post_flags.hpp"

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

/// As the web gives them to the card: each panel's middle and turn, or each corner of a light
std::vector<double> numbersOf(const std::vector<FlagPost>& posts) {
    // Of a panel over its foot (m)
    constexpr double kHigh = 2.6;
    std::vector<double> out;
    const auto add = [&out](double v) { out.push_back(static_cast<float>(v)); };
    for (const FlagPost& post : posts) {
        if (post.light.empty()) {
            const double y = js::sin(post.yaw / 2.0);
            const double w = js::cos(post.yaw / 2.0);
            for (const double v :
                 {post.foot.x, post.foot.y + kHigh, post.foot.z, 1.0 - y * (y + y), w * (y + y)})
                add(v);
        }
        for (const Triangle& triangle : post.light)
            for (const Vector3& corner : triangle)
                for (const double v : {corner.x, corner.y, corner.z})
                    add(v);
    }
    return out;
}

TEST_CASE("flags are shown where the web shows them") {
    const Track pad(loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json"));
    const Track hills(loadTrack(kRepository / "native/tests/hilly_track.json"));
    MadeGround ground;
    std::size_t lights = 0;
    for (std::size_t i = 0; const Json& c : reference().at("circuits")) {
        CAPTURE(i);
        i++;
        const Json& expected = c.at("flagPosts");
        const std::vector<FlagPost> posts = placeFlagPosts(
            parseModel(decoded(c.at("glb").get<std::string>())), c.contains("hills") ? hills : pad,
            c.at("ground").get<bool>() ? &ground : nullptr);
        REQUIRE(posts.size() == expected.at("count"));
        const bool own = !posts.empty() && !posts[0].light.empty();
        lights += own;
        CHECK(own == expected.at("own").get<bool>());
        const std::vector<double> numbers = numbersOf(posts);
        for (std::size_t k = 0; k < expected.at("some").size(); k++)
            CHECK(numbers.at(k) == expected.at("some")[k].get<double>());
        Fingerprint print;
        for (const double v : numbers)
            print.add(v);
        const Json& hash = expected.at("hash");
        CHECK(print.matches({"", hash.at(0).get<std::uint32_t>(), hash.at(1).get<std::uint32_t>()}));
    }
    CHECK(lights == 5);
}

TEST_CASE("the marshals show the web's flags as the cars come round") {
    const Track pad(loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json"));
    const Track hills(loadTrack(kRepository / "native/tests/hilly_track.json"));
    MadeGround ground;
    for (std::size_t i = 0; const Json& drive : reference().at("flagged")) {
        CAPTURE(i);
        i++;
        const Track& track = drive.at("hills").get<bool>() ? hills : pad;
        const std::vector<FlagPost> posts =
            placeFlagPosts(parseModel(decoded(drive.at("glb").get<std::string>())), track, &ground);
        std::vector<double> along;
        for (const FlagPost& post : posts)
            along.push_back(post.s);
        PostFlags flags(along);
        for (std::size_t f = 0; const Json& frame : drive.at("frames")) {
            CAPTURE(f);
            f++;
            std::vector<PostFlags::Car> cars;
            for (const Json& c : frame.at("cars"))
                cars.push_back({.id = c[0].get<std::size_t>(),
                                .place = {c[1].get<double>(), 0.0, c[2].get<double>()},
                                .velocity = {c[4].get<double>(), 0.0, c[5].get<double>()},
                                .s = c[3].get<double>(),
                                .racing = c[6].get<int>() != 0});
            const Json& on = frame.at("on");
            const PostFlags::Race race{.racing = on[0].get<int>() != 0,
                                       .safetyCar = on[1].get<int>() != 0,
                                       .blue = on[2].get<int>() != 0,
                                       .s = frame.at("s").get<double>(),
                                       .cars = cars};
            const double now = frame.at("now").get<double>();
            flags.update(frame.at("dt").get<double>(), now, race, track);
            std::string shown;
            for (std::size_t p = 0; p < posts.size(); p++) {
                const PostFlag flag = flags.at(p);
                const bool flashes = flag == PostFlag::DoubleYellow || flag == PostFlag::Blue;
                constexpr std::string_view kShown = "01223";
                shown.append(posts[p].light.empty() ? 1 : 3 * posts[p].light.size(),
                             flashes && PostFlags::between(now) ? '0'
                                                                : kShown[static_cast<std::size_t>(flag)]);
            }
            REQUIRE(shown == frame.at("shown").get<std::string>());
        }
    }
}

TEST_CASE("the marshals tell a car in the way from one that isn't") {
    const Track pad(loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json"));
    const double length = pad.length();
    // On the straight at the start; @returns what a post `before` metres before the car shows
    const auto shown = [&](double pastEdge, double along, double before) {
        constexpr double kAt = 60.0;
        const TrackSample at = pad.sampleAt(kAt);
        const double away = pastEdge + at.width / 2.0;
        PostFlags flags({std::fmod(kAt - before + length, length)});
        const PostFlags::Car car{.id = 1,
                                 .place = at.position + at.binormal * away,
                                 .velocity = at.tangent * along,
                                 .s = kAt};
        const PostFlags::Race race{
            .racing = true, .safetyCar = false, .blue = false, .s = 0.0, .cars = std::span(&car, 1)};
        for (int i = 0; i < 120; i++)
            flags.update(0.1, i * 0.1, race, pad);
        return flags.at(0);
    };
    CHECK(shown(0.95, 40.0, 50.0) == PostFlag::None);
    CHECK(shown(1.05, 40.0, 50.0) == PostFlag::Yellow);
    CHECK(shown(7.95, 40.0, 50.0) == PostFlag::Yellow);
    CHECK(shown(8.05, 40.0, 50.0) == PostFlag::None);
    CHECK(shown(0.0, -2.95, 50.0) == PostFlag::Yellow);
    CHECK(shown(0.0, -3.05, 50.0) == PostFlag::DoubleYellow);
    CHECK(shown(0.0, 0.0, 299.0) == PostFlag::DoubleYellow);
    CHECK(shown(0.0, 0.0, 301.0) == PostFlag::None);
    CHECK(shown(0.0, 0.0, -39.0) == PostFlag::DoubleYellow);
    CHECK(shown(0.0, 0.0, -41.0) == PostFlag::None);
    // Blue: the next one within 300 m
    for (const auto& [ahead, blue] : {std::pair(299.0, true), std::pair(301.0, false), std::pair(-1.0, false)}) {
        PostFlags flags({100.0 + ahead});
        for (int i = 0; i < 120; i++)
            flags.update(0.1, i * 0.1,
                         {.racing = true, .safetyCar = false, .blue = true, .s = 100.0, .cars = {}}, pad);
        CHECK((flags.at(0) == PostFlag::Blue) == blue);
    }
}

TEST_CASE("a panel stands behind the barrier, or past the road's edge") {
    TrackData data = loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json");
    const auto away = [&](double fromMiddle) {
        for (TrackDataSample& sample : data.samples)
            sample.wall = {fromMiddle, fromMiddle};
        const Track track(data);
        MadeGround ground;
        const std::vector<FlagPost> posts = placeFlagPosts(Model{}, track, &ground);
        REQUIRE(!posts.empty());
        const auto at = track.project(posts[0].foot.x, posts[0].foot.z, posts[0].s);
        return std::pair(std::abs(at.lateral), at.sample.width / 2.0);
    };
    const double half = away(100.0).second;
    CHECK(away(100.0).first == doctest::Approx(half + 10.0).epsilon(1e-3));
    CHECK(away(half + 4.0).first == doctest::Approx(half + 5.2).epsilon(1e-3));
    // No barrier known
    CHECK(away(0.0).first == doctest::Approx(half + 5.0).epsilon(1e-3));
}

TEST_CASE("a flag to look at shows near the player only") {
    const Track hills(loadTrack(kRepository / "native/tests/hilly_track.json"));
    PostFlags flags({0.0, 500.0, 700.0, hills.length() - 500.0});
    flags.showAlways(PostFlag::Blue);
    flags.update(0.3, 0.0, {}, hills);
    CHECK(flags.at(0) == PostFlag::Blue);
    CHECK(flags.at(1) == PostFlag::Blue);
    CHECK(flags.at(2) == PostFlag::None);
    CHECK(flags.at(3) == PostFlag::Blue);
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
