#pragma once

#include <chrono>

namespace lcd {

/// Spaces frames out to a rate. Presenting should already hold us to the screen's, but compositors don't all
/// do so (PLAN.md, risks).
class FrameLimiter {
public:
    using Clock = std::chrono::steady_clock;

    /// Call once a frame
    /// @returns how long to wait before the next
    std::chrono::milliseconds afterFrame(double framesPerSecond, Clock::time_point now = Clock::now()) {
        const auto period =
            std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / framesPerSecond));
        next_ += period;
        // Late: go on from here, rather than hurry to make up for it
        if (next_ <= now) {
            next_ = now;
            return {};
        }
        // The same the other way round, when the rate has just gone up
        if (next_ > now + period)
            next_ = now + period;
        // Rounded up, as timers take whole milliseconds. next_ isn't, so the rate is right on average.
        return std::chrono::ceil<std::chrono::milliseconds>(next_ - now);
    }

private:
    Clock::time_point next_{};
};

} // namespace lcd
