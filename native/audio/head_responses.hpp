#pragma once

// How a head hears from each side (Chromium's HRTF database): for a direction, what each ear's sound is
// folded with and how late it comes. Worked out once from the measured responses in `head_responses.pcm`, for
// 48 kHz.

#include <array>
#include <cstddef>
#include <memory>
#include <span>
#include <vector>

namespace lcd {

/// The frames of a fold's transform
constexpr std::size_t kFold = 512;
constexpr double kHeadSampleRate = 48'000.0;

/// A real transform's first half as Chromium packs it: `imaginary[0]` is the highest frequency's
struct Spectrum {
    std::array<float, kFold / 2> real{};
    std::array<float, kFold / 2> imaginary{};
};

/// The transform of `kFold` real numbers, not scaled (FFTFrame::DoFFT)
void toSpectrum(std::span<const float, kFold> frames, Spectrum& out);
/// Back again, the same numbers as before
void fromSpectrum(const Spectrum& in, std::span<float, kFold> frames);

class HeadResponses {
public:
    static constexpr unsigned kAzimuths = 192;
    /// From -45° up to 90°, each 15°
    static constexpr unsigned kElevations = 10;

    struct Ears {
        const Spectrum* left = nullptr;
        const Spectrum* right = nullptr;
        double leftDelay = 0.0;
        double rightDelay = 0.0;
    };

    /// GetKernelsFromAzimuthElevation
    /// @param blend how far on to the next azimuth the delays are (0 to 1)
    /// @param elevation degrees up
    Ears at(double blend, unsigned azimuth, double elevation) const;

    HeadResponses();

private:
    struct Response {
        Spectrum spectrum;
        float delay = 0.0f;
    };
    static Response between(const Response& a, const Response& b, float x);
    const Response& response(unsigned ear, unsigned elevation, unsigned azimuth) const {
        return all_[(static_cast<std::size_t>(ear) * kElevations + elevation) * kAzimuths + azimuth];
    }

    std::vector<Response> all_;
};

/// The one database, made at the first call (some tens of ms: not on the sound thread)
std::shared_ptr<const HeadResponses> headResponses();

} // namespace lcd
