#pragma once

#include <atomic>
#include <chrono>

namespace lcd {

/// Notices when the sound thread was kept waiting: it has to be asked for more before what it gave has been
/// played. An estimate from this side. The sound system may have had something in reserve, or lose sound
/// later on.
class GapCounter {
public:
    using Clock = std::chrono::steady_clock;

    /// On the sound thread, each time it is asked
    /// @param seconds of sound it gives this time
    void asked(double seconds, Clock::time_point now = Clock::now()) {
        // It is asked one portion ahead, and a little unevenly even when all is well
        constexpr double kPortionsInHand = 2.0;
        if (given_ > 0.0 && std::chrono::duration<double>(now - last_).count() > kPortionsInHand * given_)
            gaps_.fetch_add(1, std::memory_order_relaxed);
        last_ = now;
        given_ = seconds;
    }

    /// From any thread
    int gaps() const { return gaps_.load(std::memory_order_relaxed); }

private:
    Clock::time_point last_{};
    double given_ = 0.0;
    std::atomic<int> gaps_ = 0;
};

} // namespace lcd
