#pragma once

#include "sim/autopilot_edges.hpp"
#include "sim/car_data.hpp"
#include "sim/track.hpp"

#include <array>
#include <span>
#include <vector>

namespace lcd {

/// The line that the autopilot follows round a circuit, and how fast it may go there (the web's
/// `autopilotProfile` and `ownRangeAt`). It stays on the road, short of the lips where a circuit's model has them, and
/// goes out onto the flat kerbs there with a car that takes them (`AutopilotData::kerbShare`).
class OwnLine {
public:
    /// @param edges where the road ends on a circuit's model; none on the ground its samples describe. Has to live
    /// as long.
    OwnLine(const CarData& car, const Track& track, const AutopilotEdges* edges = nullptr);

    /// Metres right of the centreline
    double at(const TrackSample& sample) const;
    /// The same, moved by so much for other cars: within the road, and no further onto a kerb than the line itself
    /// @param offset metres to the right, as the barriers allow
    double at(const TrackSample& sample, double offset) const;
    /// How far left and right of the centreline the middle of the car may go
    std::array<double, 2> range(const TrackSample& sample) const;
    /// The same for a line that was planned, and not only for as far as its own driver goes onto them
    std::array<double, 2> widest(const TrackSample& sample) const;
    /// And without the kerbs
    std::array<double, 2> road(const TrackSample& sample) const;
    /// What the car can do (m/s), straight between the even places of the lap that have a speed
    double speedAt(double s) const;
    /// Works the speeds out again from what was learnt of the corners (`CornerLearning::shares`), for a car
    /// with measured limits
    void plan(std::span<const float> shares);
    /// m/s² on the brakes at a speed, as that is planned with. `wet` is the share of the grip that water
    /// leaves.
    /// @param used of the car's measured limits
    double braking(double speed, double wet, double used = 0.95) const;
    /// All that its brakes can do, from the figures that every car has
    double brakes(double speed) const;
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
    /// Goes up each time `speeds` are planned again
    unsigned version() const { return version_; }
    /// As `speeds`, for a line that keeps off the kerbs and by the car's brakes alone, for a start at speed
    std::vector<float> plainSpeeds(const Track& track) const;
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
    /// @param kerbs onto them, where the car takes them
    Bends bends(const Track& track, bool kerbs) const;
    std::array<double, 2> onKerbs(const TrackSample& sample, const std::array<double, 2>& road) const;
    /// The most that `onKerbs` may take of them
    std::array<double, 2> withKerbs(const TrackSample& sample, const std::array<double, 2>& road) const;
    void planMeasured(const Bends& bends, std::span<const float> shares);
    std::vector<float> plannedByBrakes(const Bends& bends) const;
    double cornering(double speed) const;

    double length_;
    const AutopilotEdges* edges_;
    RacingLine line_;
    /// Between the middles of the wheels to the left and to the right, half of it (m)
    double halfTrack_;
    /// From the road's edge to the middle of the car
    double margin_;
    double kerbShare_;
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
    unsigned version_ = 0;
    std::vector<float> cornered_;
};

/// Of the air (kg/m³), from metres over the sea
double airDensityAt(double altitude);

/// The line a car drives on a circuit. A road car drives the GT3 cars': in the web too, but for its own
/// circuits with a line for road cars that this one passed a check on.
RacingLine drivenLine(const CarData& car);

} // namespace lcd
