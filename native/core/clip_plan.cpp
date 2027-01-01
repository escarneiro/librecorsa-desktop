#include "core/clip_plan.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace lcd::clip {

namespace {

bool belongsInName(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
}

} // namespace

Size sizeOf(int shown) {
    const int height = std::max(360, std::min(kHeight, shown / 2 * 2));
    return {static_cast<int>(js::round(height * 16.0 / 9.0 / 2.0)) * 2, height};
}

Part partOf(Size picture, Size clip) {
    const double scale = std::min(static_cast<double>(picture.width) / clip.width,
                                  static_cast<double>(picture.height) / clip.height);
    const int width = std::clamp(static_cast<int>(js::round(clip.width * scale)), 1, picture.width);
    const int height = std::clamp(static_cast<int>(js::round(clip.height * scale)), 1, picture.height);
    return {(picture.width - width) / 2, (picture.height - height) / 2, width, height};
}

int pictureBits(Size size, int fps) {
    constexpr double kPerPixel = 0.08;
    constexpr double kMost = 16'000'000.0;
    return static_cast<int>(
        std::min(kMost, js::round(static_cast<double>(size.width) * size.height * fps * kPerPixel)));
}

double bytes(int pictureBits, bool sound, double seconds) {
    return (pictureBits + (sound ? kSoundBits : 0)) * seconds / 8.0;
}

int longest(int pictureBits, bool sound, double room) {
    // All that a replay keeps (s)
    constexpr double kMost = 1200.0;
    constexpr double kShare = 0.8;
    return static_cast<int>(
        std::max(1.0, std::min(kMost, std::floor(room * kShare / bytes(pictureBits, sound, 1.0)))));
}

std::vector<Length> lengths(double available, int most) {
    constexpr std::array kOffered{15, 30, 60, 120, 300, 600};
    const double limit = std::min(available + 0.5, static_cast<double>(most));
    std::vector<Length> out;
    for (const int seconds : kOffered)
        if (seconds <= limit)
            out.push_back({seconds, false});
    const int whole = static_cast<int>(std::floor(available));
    const auto near = [available](const Length& length) {
        return std::abs(length.seconds - available) <= 0.5;
    };
    if (whole >= 1 && whole <= most && std::ranges::none_of(out, near))
        out.push_back({whole, true});
    if (out.empty())
        out.push_back({std::max(1, std::min(whole, most)), whole <= most});
    return out;
}

int pictures(double start, double end, int fps) {
    return std::max(1, static_cast<int>(js::round((end - start) * fps)));
}

double RateTrial::share(double fileBytes, int fps) {
    // Either about as large as asked for, or hundreds of times
    constexpr double kTooMuch = 50.0;
    if (fileBytes * 8.0 <= kTooMuch * kBits * kPictures / fps)
        return 1.0;
    // As FFmpeg's MP4 writer makes the unit finer
    constexpr int kFineEnough = 10'000;
    int unit = fps;
    while (unit < kFineEnough)
        unit *= 2;
    return static_cast<double>(fps) / unit;
}

std::vector<std::byte> noise(Size size, std::uint32_t seed) {
    std::vector<std::byte> out(static_cast<std::size_t>(size.width) * static_cast<std::size_t>(size.height) *
                               4);
    std::uint32_t s = seed + 1;
    for (std::byte& one : out) {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        one = static_cast<std::byte>(s >> 24);
    }
    return out;
}

std::string fileName(std::string_view circuit, std::string_view when, std::string_view extension) {
    constexpr std::size_t kLongest = 40;
    std::string name;
    std::ranges::copy_if(circuit, std::back_inserter(name), belongsInName);
    name.resize(std::min(name.size(), kLongest));
    return "librecorsa-" + (name.empty() ? "replay" : name) + "-" + std::string(when) + "." +
           std::string(extension);
}

void toVideo(std::span<const std::byte> rgba, Size size, Plane y, Plane cb, Plane cr) {
    const auto width = static_cast<std::size_t>(size.width);
    const auto height = static_cast<std::size_t>(size.height);
    if (width % 2 != 0 || height % 2 != 0 || rgba.size() < width * height * 4)
        throw std::logic_error("clip::toVideo: not a picture of that size");
    // BT.709's, in 1/65536: 219 steps for the brightness, 224 for the colours
    constexpr int kHalf = 1 << 15;
    const auto* from = reinterpret_cast<const std::uint8_t*>(rgba.data());
    for (std::size_t row = 0; row < height; row++) {
        const std::uint8_t* in = from + row * width * 4;
        std::uint8_t* out = y.first + static_cast<std::ptrdiff_t>(row) * y.row;
        for (std::size_t x = 0; x < width; x++) {
            const int r = in[4 * x];
            const int g = in[4 * x + 1];
            const int b = in[4 * x + 2];
            out[x] = static_cast<std::uint8_t>(16 + ((11966 * r + 40254 * g + 4064 * b + kHalf) >> 16));
        }
    }
    for (std::size_t row = 0; row < height / 2; row++) {
        const std::uint8_t* above = from + 2 * row * width * 4;
        const std::uint8_t* below = above + width * 4;
        std::uint8_t* blue = cb.first + static_cast<std::ptrdiff_t>(row) * cb.row;
        std::uint8_t* red = cr.first + static_cast<std::ptrdiff_t>(row) * cr.row;
        for (std::size_t x = 0; x < width / 2; x++) {
            const auto sum = [&](std::size_t c) {
                return above[8 * x + c] + above[8 * x + 4 + c] + below[8 * x + c] + below[8 * x + 4 + c];
            };
            const int r = sum(0);
            const int g = sum(1);
            const int b = sum(2);
            // Of four pixels: shifted by two more
            blue[x] =
                static_cast<std::uint8_t>(128 + ((-6596 * r - 22189 * g + 28785 * b + 4 * kHalf) >> 18));
            red[x] = static_cast<std::uint8_t>(128 + ((28785 * r - 26145 * g - 2640 * b + 4 * kHalf) >> 18));
        }
    }
}

} // namespace lcd::clip
