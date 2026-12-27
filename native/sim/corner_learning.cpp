#include "sim/corner_learning.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"
#include "sim/vehicle_parts.hpp"

#include <cmath>
#include <utility>

namespace lcd {

namespace {

/// Of their grip, what the tyres should use in a corner
constexpr double kWantedUse = 0.96;
// How far a pass goes towards it (a power of the ratio), and at most
constexpr double kRate = 0.6;
constexpr double kMostStep = 0.02;
// Of the usual grip
constexpr double kLeastGain = 0.9;
constexpr float kMostGain = 1.15F;
/// After something went wrong
constexpr double kAfterWrong = 0.96;

/// Farther from its line than this something went wrong (m)
constexpr double kAstray = 2.5;
/// And closer than this all the way the pass was tidy (m)
constexpr double kTidy = 1.5;
// A slide: at least the first, and the second beyond the car's usual one there (rad)
constexpr double kSlide = (5.0 * std::numbers::pi) / 180.0;
constexpr double kSlideBeyondUsual = (2.0 * std::numbers::pi) / 180.0;

// Places before and after a corner's middle part that count to it, for watching and for planning
constexpr int kAround = 4;
constexpr int kBefore = 8;
/// Corners closer than this are one
constexpr int kJoined = 6;

constexpr std::size_t kMostFrames = 2048;
constexpr std::size_t kLeastFrames = 10;
/// Steps for each frame
constexpr unsigned kEvery = 5;

} // namespace

CornerLearning::CornerLearning(std::span<const float> cornering, std::span<const float> planned,
                               double length, bool more)
    : length_(length), watched_(planned.size(), std::int16_t{-1}),
      planned_(planned.size(), std::int16_t{-1}) {
    const std::size_t n = planned.size();
    const auto cornered = [&](std::size_t i) {
        const double most = static_cast<double>(cornering[i]);
        return most < 100.0 && static_cast<double>(planned[i]) >= 0.98 * most;
    };
    // Starts in the middle of the longest straight, so that no corner is cut in two
    std::ptrdiff_t longest = -1;
    std::size_t start = 0;
    std::ptrdiff_t straight = 0;
    for (std::size_t i = 0; i < 2 * n; i++) {
        if (cornered(i % n)) {
            straight = 0;
        } else if (++straight > longest && straight <= static_cast<std::ptrdiff_t>(n)) {
            longest = straight;
            start = (i - static_cast<std::size_t>(straight / 2)) % n;
        }
    }
    std::vector<std::pair<int, int>> corners;
    if (longest < static_cast<std::ptrdiff_t>(n))
        for (int j = 0; j < static_cast<int>(n); j++) {
            if (!cornered(around(start, j, n)))
                continue;
            if (!corners.empty() && j - corners.back().second <= kJoined + 1)
                corners.back().second = j;
            else
                corners.emplace_back(j, j);
        }
    /// Where corners overlap, the later one has it, but none takes another's middle part
    const auto fill = [&](std::vector<std::int16_t>& places, int before, int after) {
        for (std::size_t c = 0; c < corners.size(); c++)
            for (int j = corners[c].first - before; j <= corners[c].second + after; j++)
                places[around(start, j, n)] = static_cast<std::int16_t>(c);
    };
    fill(planned_, kBefore, kAround);
    fill(watched_, kAround, kAround);
    fill(planned_, 0, 0);
    fill(watched_, 0, 0);

    gains_.assign(corners.size(), 1.0F);
    ceilings_.assign(corners.size(), more ? kMostGain : 1.0F);
    passes_.assign(corners.size(), 0);
    usualSlides_.assign(corners.size(), std::nullopt);
    frames_.reserve(kMostFrames);
}

bool CornerLearning::observe(const Look& look) {
    if (gains_.empty())
        return false;
    const auto n = static_cast<double>(watched_.size());
    const double place = js::min(n - 1.0, std::floor((wrap(look.s, length_) / length_) * n));
    const int corner = watched_[static_cast<std::size_t>(place)];
    bool learnt = false;
    if (corner != corner_) {
        if (corner_ >= 0)
            learnt = judge();
        corner_ = corner;
        frames_.clear();
        hardest_ = 0.0;
        away_ = 0.0;
        slide_ = 0.0;
        wentWrong_ = corner >= 0 && wentWrongBefore_;
        wentWrongBefore_ = false;
        if (corner >= 0) {
            disturbed_ = placed_ || recovering_;
            recovering_ = false;
        }
    }
    placed_ = false;
    if (look.off || look.away > kAstray)
        (corner >= 0 ? wentWrong_ : wentWrongBefore_) = true;
    if (corner < 0)
        return learnt;

    away_ = js::max(away_, look.away);
    slide_ = js::max(slide_, std::abs(look.slide));
    if (look.disturbed)
        disturbed_ = true;
    const double blend = js::min(1.0, look.step / 0.1);
    use_ += (look.use - use_) * blend;
    turning_ += (look.turning - turning_) * blend;
    if (steps_++ % kEvery != 0 || frames_.size() >= kMostFrames)
        return learnt;
    // Only where the car is as fast as it may be there
    if (look.speed < 0.97 * look.limit || look.speed > 1.05 * look.limit)
        return learnt;
    // At a slower or faster pace the use is read as at the plan's: the force goes with the square of the
    // speed
    const double pace = look.limit / js::max(1.0, look.planned);
    if (pace < 0.8 || pace > 1.12)
        return learnt;
    frames_.push_back({.turning = static_cast<float>(turning_),
                       .use = static_cast<float>(use_ / (pace * pace)),
                       .weight = static_cast<float>(look.step)});
    hardest_ = js::max(hardest_, turning_);
    return learnt;
}

std::optional<double> CornerLearning::usedAtHardest() const {
    // Below half a g the corner never pressed the tyres
    if (hardest_ < 0.5 * kGravity)
        return std::nullopt;
    const double from = 0.85 * hardest_;
    double weights = 0.0;
    double used = 0.0;
    for (const Frame& frame : frames_) {
        if (static_cast<double>(frame.turning) < from)
            continue;
        weights += static_cast<double>(frame.weight);
        used += static_cast<double>(frame.weight) * static_cast<double>(frame.use);
    }
    if (weights <= 0.0)
        return std::nullopt;
    return used / weights;
}

/// The car leaves the corner
bool CornerLearning::judge() {
    const auto c = static_cast<std::size_t>(corner_);
    const bool seen = !disturbed_ && frames_.size() >= kLeastFrames;
    const double gain = static_cast<double>(gains_[c]);
    if (seen) {
        if (!usualSlides_[c] && gain <= 1.0 && !wentWrong_)
            usualSlides_[c] = static_cast<float>(slide_);
        // Without a usual one it is no slide, however far (the web compares with NaN)
        else if (usualSlides_[c] &&
                 slide_ > js::max(kSlide, static_cast<double>(*usualSlides_[c]) + kSlideBeyondUsual))
            wentWrong_ = true;
    }
    recovering_ = wentWrong_;
    if (!seen)
        return false;

    double next = gain;
    if (wentWrong_) {
        ceilings_[c] = static_cast<float>(js::min(static_cast<double>(ceilings_[c]), 0.99 * gain));
        next *= kAfterWrong;
    } else {
        const std::optional<double> use = usedAtHardest();
        if (!use)
            return false;
        const double step =
            clamp(js::pow(kWantedUse / js::max(0.3, *use), kRate), 1.0 - kMostStep, 1.0 + kMostStep);
        // Only a tidy pass earns more, and only something wrong takes it below the usual
        if (step < 1.0)
            next = js::max(js::min(gain, 1.0), gain * step);
        else if (away_ < kTidy)
            next = gain * step;
    }
    next = clamp(next, kLeastGain, js::max(kLeastGain, static_cast<double>(ceilings_[c])));
    passes_[c]++;
    if (std::abs(next - gain) < 1e-3)
        return false;
    gains_[c] = static_cast<float>(next);
    return true;
}

std::vector<float> CornerLearning::shares() const {
    std::vector<float> out;
    out.reserve(planned_.size());
    for (const std::int16_t corner : planned_)
        out.push_back(corner >= 0 ? gains_[static_cast<std::size_t>(corner)] : 1.0F);
    return out;
}

} // namespace lcd
