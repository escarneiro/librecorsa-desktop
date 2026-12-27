#include "content/track_file.hpp"
#include "render/flag_panels_look.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <numbers>
#include <vector>

/// How the marshals' panels are drawn, worked out by hand from the web's flag-panels.ts

namespace {

using namespace lcd;
using Pieces = std::vector<LinePiece>;

const Track& pad() {
    static const Track track(loadTrack(std::filesystem::path(LCD_REPOSITORY) /
                                       "test-content/tracks/test_pad/track_data.json"));
    return track;
}

PostFlags showing(std::size_t posts, std::optional<PostFlag> flag) {
    PostFlags out(std::vector<double>(posts, 0.0));
    out.showAlways(flag);
    out.update(1.0, 0.0, {}, pad());
    return out;
}

Vector3 cornerOf(const LinePiece& piece, std::size_t i) {
    return {piece.corners[i][0], piece.corners[i][1], piece.corners[i][2]};
}

/// The panel at (10, 1, 20), looking along +x
FlagPanels one() {
    return FlagPanels({FlagPost{
        .s = 0.0, .right = true, .light = {}, .foot = {10.0, 1.0, 20.0}, .yaw = std::numbers::pi / 2.0}});
}

Pieces drawn(const FlagPanels& panels, const PostFlags& flags, double now, const Vector3& eye) {
    Pieces out(1);
    panels.add(out, flags, now, eye);
    // What was there stays
    REQUIRE(!out.empty());
    CHECK(out[0].colour == LinePiece{}.colour);
    out.erase(out.begin());
    return out;
}

} // namespace

TEST_CASE("a panel's face looks at the cars that come, over its pole and before its box") {
    const Pieces front = drawn(one(), showing(1, PostFlag::Green), 0.0, {60.0, 2.0, 22.0});
    REQUIRE(front.size() > 5);
    const LinePiece& face = front.back();
    CHECK(face.colour == std::array{0.15F, 2.4F, 0.35F, 1.0F});
    Vector3 least{1e9, 1e9, 1e9};
    Vector3 most{-1e9, -1e9, -1e9};
    for (std::size_t i = 0; i < 4; i++) {
        const Vector3 c = cornerOf(face, i);
        least = {std::min(least.x, c.x), std::min(least.y, c.y), std::min(least.z, c.z)};
        most = {std::max(most.x, c.x), std::max(most.y, c.y), std::max(most.z, c.z)};
    }
    CHECK(least.x == doctest::Approx(10.0));
    CHECK(most.x == doctest::Approx(10.0));
    CHECK(least.y == doctest::Approx(3.25));
    CHECK(most.y == doctest::Approx(3.95));
    CHECK(least.z == doctest::Approx(19.5));
    CHECK(most.z == doctest::Approx(20.5));
    // The rest is dark, behind it, no wider than the box and stands on the ground
    double foot = 1e9;
    for (std::size_t p = 0; p + 1 < front.size(); p++) {
        CHECK(front[p].colour[1] < 0.02F);
        for (std::size_t i = 0; i < 4; i++) {
            const Vector3 c = cornerOf(front[p], i);
            CHECK(c.x <= 9.9951);
            CHECK(c.x >= 9.8749);
            CHECK(std::abs(c.z - 20.0) <= 0.5501);
            CHECK(c.y <= 4.0001);
            foot = std::min(foot, c.y);
        }
    }
    CHECK(foot == doctest::Approx(1.0));
    // From behind: no light, and the pole over the box
    const Pieces back = drawn(one(), showing(1, PostFlag::Green), 0.0, {-60.0, 2.0, 22.0});
    REQUIRE(!back.empty());
    CHECK(std::ranges::none_of(back, [](const LinePiece& piece) { return piece.colour[1] > 0.1F; }));
    CHECK(cornerOf(back.back(), 0).y == doctest::Approx(1.0));
}

TEST_CASE("a panel's box is as deep as the web's, with only the sides that are seen") {
    // Those of the box have an upright height of 0.8 m or none, the pole's reach the ground
    const auto parts = [](const Vector3& eye) {
        const Pieces all = drawn(one(), showing(1, std::nullopt), 0.0, eye);
        std::array<Pieces, 2> out;
        for (const LinePiece& piece : all) {
            double low = 1e9;
            for (std::size_t i = 0; i < 4; i++)
                low = std::min(low, cornerOf(piece, i).y);
            out[low < 1.01 ? 1 : 0].push_back(piece);
        }
        return out;
    };
    const auto reach = [](const Pieces& pieces, double Vector3::* axis) {
        double least = 1e9;
        double most = -1e9;
        for (const LinePiece& piece : pieces)
            for (std::size_t i = 0; i < 4; i++) {
                least = std::min(least, cornerOf(piece, i).*axis);
                most = std::max(most, cornerOf(piece, i).*axis);
            }
        return std::pair(least, most);
    };
    // From before, below and to one side: the front, that side and the underside, and the face
    const auto before = parts({60.0, 2.0, 30.0});
    CHECK(before[0].size() == 4);
    CHECK(reach(before[0], &Vector3::x).first == doctest::Approx(9.915).epsilon(1e-5));
    CHECK(std::ranges::any_of(before[0], [](const LinePiece& piece) {
        return std::abs(cornerOf(piece, 0).x - 9.995) < 1e-4 && std::abs(cornerOf(piece, 3).x - 9.995) < 1e-4;
    }));
    // From behind and above, straight on: the back and the top
    const auto behind = parts({-60.0, 9.0, 20.0});
    REQUIRE(behind[0].size() == 2);
    for (const LinePiece& piece : behind[0]) {
        const bool top = cornerOf(piece, 0).y == doctest::Approx(cornerOf(piece, 3).y);
        CHECK(cornerOf(piece, 0).y == doctest::Approx(top ? 4.0 : 3.2));
        CHECK(cornerOf(piece, 0).x == doctest::Approx(9.915).epsilon(1e-5));
    }
    // The near half of the pole, about 9 cm behind the face and 7 cm thick
    const auto [far, near] = reach(before[1], &Vector3::x);
    const auto [far2, near2] = reach(behind[1], &Vector3::x);
    CHECK(near == doctest::Approx(9.945).epsilon(2e-4));
    CHECK(far2 == doctest::Approx(9.875).epsilon(2e-4));
    CHECK(far > 9.89);
    CHECK(near2 < 9.93);
}

TEST_CASE("double yellow and blue flash, the others stay, and a dark panel is there too") {
    const Vector3 eye{60.0, 2.0, 22.0};
    const auto lit = [&](std::optional<PostFlag> flag, double now) {
        const std::array<float, 4> colour = drawn(one(), showing(1, flag), now, eye).back().colour;
        return colour[0] > 1.0F || colour[1] > 1.0F || colour[2] > 1.0F;
    };
    // Dark for each second half of 1 / 1.6 s
    for (const auto& [now, dark] : {std::pair(0.1, false), std::pair(0.3, false), std::pair(0.32, true),
                                    std::pair(0.6, true), std::pair(0.63, false), std::pair(1000.4, true)}) {
        CAPTURE(now);
        CHECK(lit(PostFlag::DoubleYellow, now) != dark);
        CHECK(lit(PostFlag::Blue, now) != dark);
        CHECK(lit(PostFlag::Yellow, now));
        CHECK(lit(PostFlag::Green, now));
        CHECK(!lit(std::nullopt, now));
    }
    const auto colour = [&](PostFlag flag) {
        return drawn(one(), showing(1, flag), 0.0, eye).back().colour;
    };
    CHECK(colour(PostFlag::Yellow) == std::array{2.4F, 1.45F, 0.02F, 1.0F});
    CHECK(colour(PostFlag::DoubleYellow) == std::array{2.4F, 1.45F, 0.02F, 1.0F});
    CHECK(colour(PostFlag::Blue) == std::array{0.1F, 0.55F, 3.2F, 1.0F});
    // Flags of another circuit
    CHECK(drawn(one(), showing(2, PostFlag::Green), 0.0, eye).back().colour[1] < 0.02F);
}

TEST_CASE("the circuit's own lights are drawn only when lit, and the farthest post first") {
    const auto light = [](double x) {
        return FlagPost{.s = 0.0,
                        .right = true,
                        .light = {{{{x, 1.0, 0.0}, {x, 2.0, 0.0}, {x, 1.0, 1.0}}}},
                        .foot = {x, 0.0, 0.0},
                        .yaw = 0.0};
    };
    const FlagPanels panels({light(5.0), light(50.0), light(20.0)});
    CHECK(drawn(panels, showing(3, std::nullopt), 0.0, {}).empty());
    const Pieces lit = drawn(panels, showing(3, PostFlag::Yellow), 0.0, {});
    REQUIRE(lit.size() == 3);
    CHECK(cornerOf(lit[0], 0).x == 50.0);
    CHECK(cornerOf(lit[1], 0).x == 20.0);
    CHECK(cornerOf(lit[2], 0).x == 5.0);
    CHECK(cornerOf(lit[0], 1).y == 2.0);
    CHECK(cornerOf(lit[0], 2).z == 1.0);
    CHECK(lit[0].corners[3] == lit[0].corners[2]);
    CHECK(drawn(panels, showing(3, PostFlag::Blue), 0.32, {}).empty());
}
