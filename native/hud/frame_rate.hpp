#pragma once

#include "core/jsmath.hpp"

#include <optional>

namespace lcd::hud {

/// Frames a second, counted over half a second at a time (`FpsCounter.tsx`)
class FrameRate {
public:
    static constexpr double kWindow = 500.0;

    /// For each frame drawn, at `now` (ms)
    /// @returns whether the number is new
    bool add(double now) {
        if (!from_) {
            from_ = now;
            return false;
        }
        frames_++;
        const double passed = now - *from_;
        if (passed < kWindow)
            return false;
        rate_ = js::round(frames_ * 1000.0 / passed);
        frames_ = 0;
        from_ = now;
        return true;
    }
    /// Nothing before the first half second
    std::optional<double> rate() const { return rate_; }
    void reset() { *this = {}; }

private:
    std::optional<double> from_;
    int frames_ = 0;
    std::optional<double> rate_;
};

} // namespace lcd::hud
