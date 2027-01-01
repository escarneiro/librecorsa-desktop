#pragma once

// A line within a car's steering (lc-ai's `lock_line.rs`): where the line it is given turns tighter than its
// full lock can take it, the quickest one near it that it can steer; where the road has no room even for
// that, the car is lent the lock its widest way round needs. Only a computer car's. And the speeds a car can
// carry beside its line (`beside.rs`), on paths 1.5, 3, 4.5 and 6 m to either side, as a share of the line's.
#include "v4/world/planner.hpp"

#include <functional>
#include <optional>
#include <vector>

namespace lcd::v4 {

struct LockLine {
    /// The line (m across, + right, one a grid point)
    std::vector<double> line;
    /// The full lock it is planned on: the car's own, or what its widest way round needs
    double lockKappa = 0.0;
};

/// `line` for a car of these `limits`; none where the car can turn on it all the way round
std::optional<LockLine> lineWithin(const AiTrack& t, const std::vector<double>& line,
                                   const CarLimits& limits);

class BesideSpeeds {
public:
    /// The paths beside `plan`'s line, kept within `road(s)` (the lowest and highest offset the road has
    /// there)
    BesideSpeeds(const AiTrack& t, const DrivePlan& plan,
                 const std::function<std::pair<double, double>(double)>& road);
    /// The share of the line's open speed a car `offM` off it (+ right) can carry at `s`
    double at(double s, double offM) const;
    bool operator==(const BesideSpeeds&) const = default;

private:
    double ds_;
    /// Left, then right: each path's shares per grid point
    std::array<std::vector<std::vector<double>>, 2> share_;
};

} // namespace lcd::v4
