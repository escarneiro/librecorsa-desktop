#include "core/clip_plan.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <fstream>
#include <string>
#include <vector>

using namespace lcd;
using Json = nlohmann::json;

namespace {

const Json& reference() {
    static const Json out = Json::parse(std::ifstream(LCD_CLIP_REFERENCE));
    return out;
}

/// One picture of a single colour, as a video has it: brightness, blue and red
std::array<int, 3> inVideo(int r, int g, int b) {
    constexpr clip::Size kSize{4, 2};
    std::vector<std::byte> pixels;
    for (int i = 0; i < 8; i++)
        for (const int c : {r, g, b, 255})
            pixels.push_back(static_cast<std::byte>(c));
    std::array<std::uint8_t, 8> y{};
    std::array<std::uint8_t, 2> cb{};
    std::array<std::uint8_t, 2> cr{};
    clip::toVideo(pixels, kSize, {y.data(), 4}, {cb.data(), 2}, {cr.data(), 2});
    for (const std::uint8_t one : y)
        CHECK(one == y[0]);
    CHECK(cb[0] == cb[1]);
    CHECK(cr[0] == cr[1]);
    return {y[0], cb[0], cr[0]};
}

} // namespace

TEST_CASE("a clip's size, bits and lengths are the web's") {
    for (const Json& of : reference()["sizes"]) {
        CAPTURE(of.dump());
        const clip::Size size = clip::sizeOf(of["shown"]);
        CHECK(size == clip::Size{of["width"], of["height"]});
        CHECK(clip::pictureBits(size, clip::kFps) == of["bits"]);
    }
    for (const Json& of : reference()["rooms"]) {
        CAPTURE(of.dump());
        CHECK(clip::longest(of["bits"], of["sound"], of["room"]) == of["longest"]);
        CHECK(clip::bytes(of["bits"], of["sound"], 37.5) == of["bytes"]);
    }
    CHECK(reference()["lengths"].size() == 90);
    for (const Json& of : reference()["lengths"]) {
        CAPTURE(of.dump());
        std::vector<clip::Length> expected;
        for (const Json& length : of["offered"])
            expected.push_back({length[0], length[1]});
        CHECK(clip::lengths(of["available"], of["most"]) == expected);
    }
    for (const Json& of : reference()["pictures"])
        CHECK(clip::pictures(of["start"], of["end"], clip::kFps) == of["count"]);
}

TEST_CASE("a clip shows the middle of a picture of another shape") {
    CHECK(clip::partOf({1920, 1080}, {1920, 1080}) == clip::Part{0, 0, 1920, 1080});
    CHECK(clip::partOf({3440, 1440}, {1920, 1080}) == clip::Part{440, 0, 2560, 1440});
    CHECK(clip::partOf({1280, 1024}, {1280, 720}) == clip::Part{0, 152, 1280, 720});
    CHECK(clip::partOf({640, 200}, {640, 360}) == clip::Part{142, 0, 356, 200});
}

TEST_CASE("a clip's file is called by its circuit and time") {
    CHECK(clip::fileName("spa", "2026-12-31-1805", "mp4") == "librecorsa-spa-2026-12-31-1805.mp4");
    CHECK(clip::fileName("mod:ks.spa/gp_2", "x", "webm") == "librecorsa-modksspagp_2-x.webm");
    CHECK(clip::fileName("", "x", "mp4") == "librecorsa-replay-x.mp4");
    CHECK(clip::fileName(std::string(60, 'a'), "x", "mp4") ==
          "librecorsa-" + std::string(40, 'a') + "-x.mp4");
}

TEST_CASE("a clip's colours are BT.709's") {
    CHECK(inVideo(0, 0, 0) == std::array{16, 128, 128});
    CHECK(inVideo(255, 255, 255) == std::array{235, 128, 128});
    // From the standard's shares: 0.2126, 0.7152 and 0.0722
    for (const auto& [r, g, b] : {std::array{255, 0, 0}, std::array{0, 255, 0}, std::array{0, 0, 255},
                                  std::array{40, 130, 220}, std::array{200, 90, 10}}) {
        CAPTURE(r);
        CAPTURE(g);
        CAPTURE(b);
        const double y = 0.2126 * r + 0.7152 * g + 0.0722 * b;
        const auto [bright, blue, red] = inVideo(r, g, b);
        CHECK(std::abs(bright - (16.0 + y * 219.0 / 255.0)) <= 0.51);
        CHECK(std::abs(blue - (128.0 + (b - y) / 1.8556 * 224.0 / 255.0)) <= 0.51);
        CHECK(std::abs(red - (128.0 + (r - y) / 1.5748 * 224.0 / 255.0)) <= 0.51);
    }
}

TEST_CASE("four pixels share a clip's colour, and each keeps its brightness") {
    constexpr clip::Size kSize{2, 2};
    const std::array<int, 4> greys{0, 80, 160, 240};
    std::vector<std::byte> pixels;
    for (const int grey : greys)
        for (const int c : {grey, grey, grey, 255})
            pixels.push_back(static_cast<std::byte>(c));
    // A row of the picture may be longer than what it shows
    std::array<std::uint8_t, 8> y{};
    std::uint8_t cb = 0;
    std::uint8_t cr = 0;
    clip::toVideo(pixels, kSize, {y.data(), 4}, {&cb, 1}, {&cr, 1});
    CHECK(y == std::array<std::uint8_t, 8>{16, 85, 0, 0, 153, 222, 0, 0});
    CHECK(cb == 128);
    CHECK(cr == 128);
    CHECK_THROWS(clip::toVideo(pixels, {4, 2}, {y.data(), 4}, {&cb, 1}, {&cr, 1}));
}

TEST_CASE("a trial recording tells an encoder that is misled about the time") {
    using Trial = clip::RateTrial;
    // As measured with Qt 6.12, and with FFmpeg by itself
    CHECK(Trial::share(840'669.0, 60) == 1.0 / 256.0);
    CHECK(Trial::share(3'665.0, 60) == 1.0);
    // Seven times too much is an encoder that can't do less
    CHECK(Trial::share(22'000.0, 60) == 1.0);
    CHECK(Trial::share(1e9, 12'000) == 1.0);
    const std::vector<std::byte> pixels = clip::noise({64, 36}, 3);
    CHECK(pixels.size() == 64 * 36 * 4);
    double sum = 0.0;
    for (const std::byte one : pixels)
        sum += static_cast<double>(one);
    CHECK(sum / static_cast<double>(pixels.size()) == doctest::Approx(127.5).epsilon(0.03));
    CHECK(clip::noise({64, 36}, 4) != pixels);
}
