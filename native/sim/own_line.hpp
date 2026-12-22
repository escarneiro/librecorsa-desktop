#pragma once

#include "sim/autopilot_edges.hpp"
#include "sim/car_data.hpp"
#include "sim/track.hpp"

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
    /// What the car can do (m/s), for the last of the even pieces of the lap that starts at or before `s`
    double speedAt(double s) const;
    /// m/s² on the brakes at a speed, as that is planned with. `wet` is the share of the grip that water
    /// leaves.
    double braking(double speed, double wet) const;
    /// Whether the car's limits have been measured. Without, the line's speeds say little of them.
    bool measured() const { return limits_.has_value(); }
    RacingLine line() const { return line_; }

private:
    struct Bends;
    Bends bends(const Track& track) const;
    void planMeasured(const Bends& bends);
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
    double step_ = 0.0;
    /// As the web version keeps them
    std::vector<float> speeds_;
};

/// Of the air (kg/m³), from metres over the sea
double airDensityAt(double altitude);

/// The line a car drives on a circuit. A road car's own is only for circuits on which it was checked, which
/// comes with the computer drivers (milestone 8); until then it drives that of the GT3 cars.
RacingLine drivenLine(const CarData& car);

} // namespace lcd
