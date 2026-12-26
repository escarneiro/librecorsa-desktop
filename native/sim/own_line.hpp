#pragma once

#include "sim/autopilot_edges.hpp"
#include "sim/car_data.hpp"
#include "sim/track.hpp"

#include <array>
#include <span>
#include <vector>

namespace lcd {

/// The line that the autopilot follows round a circuit, and how fast it may go there (the web's
/// `autopilotProfile` and `ownRangeAt`). It stays on the road, short of the lips where a circuit's model has them;
/// a line out onto the kerbs comes with the computer drivers (milestone 8).
class OwnLine {
public:
    /// @param edges where the road ends on a circuit's model; none on the ground its samples describe. Has to live
    /// as long.
    OwnLine(const CarData& car, const Track& track, const AutopilotEdges* edges = nullptr);

    /// Metres right of the centreline
    double at(const TrackSample& sample) const;
    /// How far left and right of it the middle of the car may go
    std::array<double, 2> range(const TrackSample& sample) const;
    /// What the car can do (m/s), straight between the even places of the lap that have a speed
    double speedAt(double s) const;
    /// Works the speeds out again from what was learnt of the corners (`CornerLearning::shares`), for a car
    /// with measured limits
    void plan(std::span<const float> shares);
    /// m/s² on the brakes at a speed, as that is planned with. `wet` is the share of the grip that water
    /// leaves.
    double braking(double speed, double wet) const;
    /// And all that the car has
    double fullBraking(double speed, double wet) const;
    /// Whether the car's limits have been measured. Without, the line's speeds say little of them.
    bool measured() const { return limits_.has_value(); }
    /// Over the grip that was measured, what corners are planned with
    double gain() const { return gain_; }
    /// For each place that has a speed, how fast the car can be there without a thought for what comes; only
    /// with measured limits
    const std::vector<float>& cornered() const { return cornered_; }
    const std::vector<float>& speeds() const { return speeds_; }
    /// `speeds` as they were before anything was learnt
    const std::vector<float>& firstSpeeds() const { return firstSpeeds_; }
    double length() const { return length_; }
    RacingLine line() const { return line_; }

private:
    /// The line's shape at each place
    struct Bends {
        /// 1/m, without sign
        std::vector<double> sharpness;
        std::vector<double> crest;
        // Gravity's parts: onto the road as a share of all, and into the corner (m/s²)
        std::vector<double> pressing;
        std::vector<double> helping;
    };
    Bends bends(const Track& track) const;
    void planMeasured(const Bends& bends, std::span<const float> shares);
    void planByBrakes(const Bends& bends);
    double cornering(double speed) const;

    double length_;
    const AutopilotEdges* edges_;
    RacingLine line_;
    /// From the road's edge to the middle of the car
    double margin_;
    /// Over that at sea level
    double air_;
    // As `AutopilotData`'s
    double braking_;
    double airBraking_;
    double airSpeed_;
    std::optional<MeasuredLimits> limits_;
    double gain_;
    /// Kept for planning again, with measured limits
    Bends bends_;
    double step_ = 0.0;
    /// As the web version keeps them
    std::vector<float> speeds_;
    std::vector<float> firstSpeeds_;
    std::vector<float> cornered_;
};

/// Of the air (kg/m³), from metres over the sea
double airDensityAt(double altitude);

/// The line a car drives on a circuit. A road car's own is only for circuits on which it was checked, which
/// comes with the computer drivers (milestone 8); until then it drives that of the GT3 cars.
RacingLine drivenLine(const CarData& car);

} // namespace lcd
