#include "render/mirror_clock.hpp"

#include <algorithm>

namespace lcd {

namespace {

// Apart, so that a frame rate between the two doesn't go back and forth, which would look uneven
constexpr double kEveryFrameOverMs = 23.5;
constexpr double kEveryOtherUnderMs = 20.5;
constexpr double kWeight = 0.05;
/// A single long frame counts for no more than this
constexpr double kLongestMs = 50.0;

} // namespace

bool MirrorClock::next(double ms) {
    if (ms > 0.0)
        averageMs_ += (std::min(ms, kLongestMs) - averageMs_) * kWeight;
    everyFrame_ = everyFrame_ ? averageMs_ >= kEveryOtherUnderMs : averageMs_ > kEveryFrameOverMs;
    drawnLast_ = everyFrame_ || !drawnLast_;
    return drawnLast_;
}

} // namespace lcd
