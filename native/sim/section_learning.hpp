#pragma once

#include "sim/driver_tuning.hpp"

#include <cstddef>
#include <optional>
#include <vector>

namespace lcd {

/// What a computer driver learns of each corner from lap to lap (the web's `ai-learning.ts`), over what the
/// car's own `CornerLearning` finds: after leaving the road, going well wide or locking a wheel it brakes
/// earlier and goes slower there; after a tidy corner a little later and faster. Corners spent among other
/// cars teach nothing.
class SectionLearning {
public:
    SectionLearning(const std::vector<LapSection>& sections, double length)
        : sections_(sections), length_(length), corners_(sections.size()) {}

    /// More than the driver's own. Nothing outside of all sections
    SpeedChange at(double s) const;

    struct Moment {
        double s = 0.0;
        bool offRoad = false;
        /// From where it wanted to be (m)
        double away = 0.0;
        /// The most of the four tyres', 1 at their best
        double slip = 0.0;
        bool locked = false;
        /// Beside its line for other cars (m)
        double aside = 0.0;
        bool touched = false;
    };
    /// Once a frame
    /// @returns whether it has just judged a corner, so that what it learnt may have changed
    bool watch(const Moment& now);
    /// The car was moved, or spun: neither this corner nor the one it goes on from teaches anything
    void interrupt();

private:
    struct Corner {
        double brakeReserve = 0.0;
        /// Added to 1, times the speed
        double speed = 0.0;
        // Of the present way through
        bool offRoad = false;
        bool locked = false;
        bool disturbed = false;
        double away = 0.0;
        double slip = 0.0;
        int frames = 0;
    };
    std::optional<std::size_t> sectionAt(double s) const;
    static bool judge(Corner& corner);

    std::vector<LapSection> sections_;
    double length_;
    std::vector<Corner> corners_;
    std::optional<std::size_t> now_;
    /// Just put where it is
    bool placed_ = true;
};

} // namespace lcd
