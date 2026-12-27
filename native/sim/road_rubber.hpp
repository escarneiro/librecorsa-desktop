#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

/// The rubber on the road (the web's `TrackEvolutionState` in `sim/track-evolution.ts`): what tyres lay where
/// they go, which grips better in the dry and worse in the wet, the loose bits that sliding tyres throw beside
/// it, and how sliding warms the road. Rain washes it off. Levels go from 0 to 1.

namespace lcd {

/// How much there is at the start, by the web's names
struct RubberStart {
    std::string_view id;
    double level;
};
inline constexpr std::array<RubberStart, 6> kRubberStarts{{{"green", 0.08},
                                                           {"light", 0.30},
                                                           {"medium", 0.50},
                                                           {"natural", 0.65},
                                                           {"heavy", 0.80},
                                                           {"saturated", 0.95}}};
/// The one that changes no car's grip
inline constexpr double kUsualRubber = 0.65;
/// None for no such name
std::optional<double> rubberOf(std::string_view id);

class RoadRubber {
public:
    /// @param length the lap's, in metres
    /// @param pace how much faster than usual it changes; 0 for a road that stays as it is
    explicit RoadRubber(double length, double level = kUsualRubber, double pace = 1.0);

    /// One wheel goes over the road
    /// @param aside metres right of the racing line
    /// @param sliding the power of its slide (W)
    void lay(double s, double aside, double sliding, double seconds);
    /// @param rain from 0 to 1
    void wash(double rain, double seconds);

    struct Here {
        /// Times a tyre's grip
        double grip = 1.0;
        double marbles = 0.0;
        double rubber = kUsualRubber;
        /// °C over the road's own, in the two parts of the lap about this place, as shares of them
        std::array<double, 2> warmer{};
        double warmth(double road) const { return road + warmer[0] + warmer[1]; }
    };
    /// @param wetness of the road there
    /// @param severity `Realism::wet`
    Here at(double s, double aside, double wetness, double severity) const;
    /// On the racing line, over the whole lap
    double onLine() const;

private:
    static constexpr std::size_t kParts = 256;
    /// Across the road, `kLaneWidth` apart with the racing line in the middle
    static constexpr std::size_t kLanes = 5;
    using Lanes = std::array<float, kLanes>;

    double length_;
    double pace_;
    std::array<Lanes, kParts> rubber_{};
    std::array<Lanes, kParts> marbles_{};
    /// On the racing line. As it was given until the first tyre or rain there, as in the web
    std::array<double, kParts> onLine_{};
    /// °C over the road's own
    std::array<double, kParts> warmer_{};
};

} // namespace lcd
