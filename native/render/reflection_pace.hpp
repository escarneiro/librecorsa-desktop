#pragma once

#include <array>
#include <optional>

namespace lcd {

/// When which part of the car's surroundings is drawn for its reflections: a side of them or the blurring at
/// a time, so that no frame has much to do (`CarReflectionProbe.update` in the web version's
/// src/lib/render/car-reflection-probe.ts)
class ReflectionPace {
public:
    /// As the presets have it
    enum class Rate { Off, Medium, High };

    /// What a frame does
    struct Step {
        /// Which sides it draws, as cube maps have them: from `side`, `sides` of them
        int side = 0;
        int sides = 0;
        /// And makes from all six what surfaces reflect
        bool blurs = false;
    };

    void setRate(Rate rate);
    /// What was drawn is of another place: all of it comes anew
    void startOver() { begun_ = false; }
    /// Whether there has been anything to reflect yet; false again while it is off
    bool ready() const { return rate_ != Rate::Off && begun_; }

    /// To be called in every frame that moves
    /// @param nowMs the frame's time
    /// @param car where it is (m)
    Step next(double nowMs, const std::array<double, 3>& car);

private:
    /// Whether a step is due that comes every `everyMs` at most, on average exactly then
    bool due(double nowMs, double everyMs);

    Rate rate_ = Rate::High;
    bool begun_ = false;
    int side_ = 0;
    int framesSinceStep_ = 0;
    std::optional<double> lastMs_;
    /// Where the car was when the first side of this round was drawn
    std::optional<std::array<double, 3>> roundFrom_;
    bool still_ = false;
};

} // namespace lcd
