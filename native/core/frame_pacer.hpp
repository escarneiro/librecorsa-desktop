#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

namespace lcd {

/// The frame rate's cap: which frames draw the scene (the web's lib/render/frame-pacer.ts). By time, so any
/// screen gets the rate chosen on average; a frame a little early draws, and one that comes late by more than
/// a missed refresh starts the schedule over, so that none are hurried to catch up. Only the drawing is
/// skipped.
class FramePacer {
public:
    /// @param cap frames drawn a second at most, 0 for every one
    explicit FramePacer(double cap = 0.0) : cap_(cap) {}

    double cap() const { return cap_; }

    /// From the next frame, which always draws
    void setCap(double cap) {
        if (cap == cap_)
            return;
        cap_ = cap;
        dueMs_ = kNever;
    }

    bool shouldDraw(double nowMs) {
        if (!(cap_ > 0.0))
            return true;
        const double intervalMs = 1000.0 / cap_;
        const double early = std::min(4.0, intervalMs * 0.18);
        if (nowMs - dueMs_ < intervalMs - early)
            return false;
        const double nextDueMs = dueMs_ + intervalMs;
        const double deltaMs = nowMs - nextDueMs;
        const double late = std::min(7.5, intervalMs * 0.82);
        dueMs_ = deltaMs >= -early && deltaMs <= late ? nextDueMs : nowMs;
        return true;
    }

private:
    static constexpr double kNever = -std::numeric_limits<double>::infinity();

    double cap_;
    /// When the last frame drawn was due
    double dueMs_ = kNever;
};

/// How often to come round, drawing or not: the screen's rate, or with a cap below it the least multiple of
/// the cap that is no slower, up to 200 a second (closer together, a timer's rounding would take an early one
/// for the frame that is due). The web can only pick among the screen's frames; a timer of one's own meets
/// the cap evenly.
inline double frameTicks(double screenRate, double cap) {
    if (!(cap > 0.0) || cap >= screenRate)
        return screenRate;
    return cap * std::min(std::ceil(screenRate / cap), std::max(1.0, std::floor(200.0 / cap)));
}

} // namespace lcd
