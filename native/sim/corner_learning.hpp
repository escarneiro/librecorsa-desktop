#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace lcd {

/// What the autopilot learns of each corner's grip as it laps (the web's `OwnCornerLearning`). Through a
/// corner it watches how much of their grip the busier axle's tyres use, and then plans that corner on a
/// little more of it if they had some to spare, or on less if they ran out of it, slid or left the road.
class CornerLearning {
public:
    /// The car on its way through a step
    struct Look {
        /// Metres along the lap
        double s = 0.0;
        /// m/s, and the limit here at the autopilot's pace and as planned
        double speed = 0.0;
        double limit = 0.0;
        double planned = 0.0;
        /// m from its line
        double away = 0.0;
        /// Between where the car points and where it goes (rad, either sign)
        double slide = 0.0;
        /// It has left the road
        bool off = false;
        /// Nothing can be learnt here: the road is wet
        bool disturbed = false;
        /// The share of their grip that the busier axle's tyres use
        double use = 0.0;
        /// m/s² sideways, without sign
        double turning = 0.0;
        /// s
        double step = 0.0;
    };

    /// The corners are where the grip sideways sets the speed
    /// @param cornering, planned at even places along the lap: how fast it can be cornered at, and how fast
    /// it is planned to be driven, with the braking for what comes (m/s)
    /// @param length of the lap (m)
    /// @param more whether a corner may be planned on more grip than at first
    CornerLearning(std::span<const float> cornering, std::span<const float> planned, double length,
                   bool more);

    /// The car was put elsewhere: it saw only a part of the corner it is in
    void placed() { placed_ = true; }
    /// @return whether a corner's grip has changed
    bool observe(const Look& look);
    /// For each place, the share of the usual grip to plan with
    std::vector<float> shares() const;

    /// For each corner, its share and how often it was judged
    const std::vector<float>& gains() const { return gains_; }
    const std::vector<int>& passes() const { return passes_; }

private:
    /// What a corner was seen to use, a few times a second
    struct Frame {
        float turning = 0.0F;
        float use = 0.0F;
        float weight = 0.0F;
    };

    bool judge();
    /// How much of their grip the tyres used where the corner was at its hardest
    std::optional<double> usedAtHardest() const;

    double length_;
    /// For each place: the corner it is watched for and the corner whose grip it is planned on; -1 for none
    std::vector<std::int16_t> watched_;
    std::vector<std::int16_t> planned_;

    // For each corner
    std::vector<float> gains_;
    /// The most it may learn: below the grip that once was too much
    std::vector<float> ceilings_;
    std::vector<int> passes_;
    /// The slide on the usual grip (rad), when seen
    std::vector<std::optional<float>> usualSlides_;

    // Of the corner that the car is in
    int corner_ = -1;
    std::vector<Frame> frames_;
    double hardest_ = 0.0;
    double away_ = 0.0;
    double slide_ = 0.0;
    bool disturbed_ = true;
    bool wentWrong_ = false;

    /// It went wrong between corners, which counts for the next one
    bool wentWrongBefore_ = false;
    /// It went wrong in the last corner, so the car isn't on its line or at its speed yet
    bool recovering_ = false;
    bool placed_ = true;
    // Over a tenth of a second
    double use_ = 0.0;
    double turning_ = 0.0;
    unsigned steps_ = 0;
};

} // namespace lcd
