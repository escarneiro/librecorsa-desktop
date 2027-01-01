#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lcd {

/// How large a clip of a replay is, how long it can be and what its file is called (the web's clip-codec.ts)
namespace clip {

/// Pictures a second
inline constexpr int kFps = 60;
/// No taller, however large the window is
inline constexpr int kHeight = 1080;
/// The sound's bits a second
inline constexpr int kSoundBits = 160'000;
/// This much of the replay plays before the clip begins, unseen: the engines and the view settle (s)
inline constexpr double kBefore = 1.0;

struct Size {
    int width = 0;
    int height = 0;
    bool operator==(const Size&) const = default;
};

/// 16 by 9, both even: a video's colours are of 2 by 2 pixels
/// @param shown the height of the picture it is taken from
Size sizeOf(int shown);

/// The part of a picture that is in it: from its middle, as large as fits
struct Part {
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;
    bool operator==(const Part&) const = default;
};
Part partOf(Size picture, Size clip);

/// A picture's bits a second
int pictureBits(Size size, int fps);
/// About how large its file will be
double bytes(int pictureBits, bool sound, double seconds);
/// The longest there is room for (s)
/// @param room on the disk (bytes)
int longest(int pictureBits, bool sound, double room);

struct Length {
    /// (s)
    int seconds = 0;
    /// All of the replay up to there
    bool whole = false;
    bool operator==(const Length&) const = default;
};
/// Those to choose from, at least one
/// @param available how much of the replay there is before the clip's end (s)
/// @param most `longest`
std::vector<Length> lengths(double available, int most);

/// How many pictures it has, at least one
int pictures(double start, double end, int fps);

/// Qt 6.12 opens an encoder with a picture's time as its unit, and then gives it times in the finer unit that
/// the MP4 writer made of that. The encoder takes the video for hundreds of times longer than it is, and
/// spends as much more on it. Other versions of Qt don't, so a short recording of noise tells
struct RateTrial {
    static constexpr Size kSize{640, 360};
    static constexpr int kPictures = 15;
    /// A second. An encoder that keeps to it makes a poor picture; one that is misled a large file
    static constexpr int kBits = 100'000;
    /// Of an MP4 file
    /// @returns what the bits wanted have to be multiplied by to get them
    static double share(double fileBytes, int fps);
};
/// The trial's pictures: four bytes a pixel
std::vector<std::byte> noise(Size size, std::uint32_t seed);

/// @param circuit its ID
/// @param when as in 2026-12-31-1805
/// @param extension without the dot
std::string fileName(std::string_view circuit, std::string_view when, std::string_view extension);

/// One of the planes of a picture in a video: brightness, or one of two colour differences at half the size
struct Plane {
    std::uint8_t* first = nullptr;
    /// From one row to the next (bytes)
    std::ptrdiff_t row = 0;
};
/// sRGB pixels as an ordinary video has them: BT.709 in the range 16 to 235, one colour for 2 by 2 pixels
/// @param rgba four bytes a pixel, without gaps
/// @param size both even
void toVideo(std::span<const std::byte> rgba, Size size, Plane y, Plane cb, Plane cr);

} // namespace clip

} // namespace lcd
