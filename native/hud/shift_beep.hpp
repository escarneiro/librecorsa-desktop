#pragma once

namespace lcd::hud {

/// When the shift beep sounds (`drive-session.ts`): once in each forward gear, just under the limiter, and
/// again only after another gear or well below it
class ShiftBeep {
public:
    static constexpr double kUnderLimiter = 150.0;
    static constexpr double kArmedUnder = 600.0;

    /// @param on the player wants it; it follows the revs all the same
    bool update(int gear, double rpm, double limiter, bool on) {
        if (gear != gear_ || rpm < limiter - kArmedUnder) {
            gear_ = gear;
            armed_ = true;
        }
        if (!on || !armed_ || gear <= 0 || rpm < limiter - kUnderLimiter)
            return false;
        armed_ = false;
        return true;
    }

private:
    int gear_ = 0;
    bool armed_ = true;
};

} // namespace lcd::hud
