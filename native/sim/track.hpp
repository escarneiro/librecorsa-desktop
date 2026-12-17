#pragma once

#include "sim/track_data.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lcd {

/// The road at one place along the lap. y is up, and `lateral` distances are metres right of the centreline.
struct TrackSample {
    /// Of the sample at or before this place
    std::size_t index = 0;
    /// Metres from the start line, and the share of the lap that is
    double s = 0.0;
    double t = 0.0;
    /// On the centreline, and on the F1 cars' fastest line
    Vector3 position;
    Vector3 racingLinePosition;
    /// Along the road, out of its surface, and to its right
    Vector3 tangent;
    Vector3 normal;
    Vector3 binormal;
    /// Heights at `kProfileOffsets`
    HeightProfile heights{};
    /// rad, + when the right side is lower
    double banking = 0.0;
    double width = 0.0;
    /// 1/m, + to the right
    double curvature = 0.0;
    /// 1/m, + in a dip
    double verticalCurvature = 0.0;
    double slopeSin = 0.0;
    int sector = 1;
    /// 0 on a straight
    int turn = 0;
    Sides<bool> kerb;
    Sides<double> runoff;
    Sides<double> gravel;
    Sides<double> wall;
    bool drsZone = false;
    /// The fastest lines, in units of `kLineWidthShare` of the road's width
    double racingLine = 0.0;
    double racingLineGt3 = 0.0;
    std::optional<double> racingLineRoad;
    /// A Formula 1 car's on its line, and the fastest from which it can still brake for what comes (km/h)
    double plannedSpeed = 0.0;
    double brakingLimit = 0.0;
    /// 0, 0.5 or 1 for hard braking
    double brakingZone = 0.0;
    double grip = 1.0;
};

/// The share of the road's width that a racing line of 1 is away from the centreline
inline constexpr double kLineWidthShare = 0.3;

/// The height of the road, and of the ground up to 12 m from its centreline, `lateral` metres to the right.
/// Further out the last slope carries on.
double roadHeight(const TrackSample& sample, double lateral);

/// A circuit's shape: a smooth road through the samples of its file. It doesn't change once made, so threads
/// can share it, and no lookup allocates.
class Track {
public:
    /// The place on the centreline nearest to a point
    struct Location {
        /// Between this sample and the next, `t` of the way
        std::size_t segment = 0;
        double t = 0.0;
        double s = 0.0;
        /// Level distance
        double lateral = 0.0;
    };
    struct Projection {
        TrackSample sample;
        double s = 0.0;
        /// Along the banked road
        double lateral = 0.0;
        /// Level, squared
        double distanceSquared = 0.0;
    };

    /// At least `samples` long; circuits over 6 km get one every 5 m. `data` is what `loadTrack` returns: its
    /// samples go up in distance, and a lap is at least `kShortestLap` long.
    explicit Track(TrackData data, std::size_t samples = 1200);

    static constexpr double kShortestLap = 250.0;

    const TrackData& data() const { return data_; }
    double length() const { return data_.length; }
    const std::vector<TrackSample>& samples() const { return samples_; }

    /// The road `s` metres from the start line, over any number of laps either way
    TrackSample sampleAt(double s) const;
    // Only that, which is quicker
    double curvatureAt(double s) const;
    double brakingLimitAt(double s) const;

    /// `hint` is where the point was a moment ago. It is quicker, and keeps to that stretch of road where two
    /// pass close by each other.
    Location locate(double x, double z, std::optional<double> hint = std::nullopt) const;
    Projection project(double x, double z, std::optional<double> hint = std::nullopt) const;

    /// The corner's name, or the straight's or sector's
    std::string placeName(const TrackSample& sample) const;
    /// What the run-off looks like there
    const std::string& zone(const TrackSample& sample) const;

private:
    struct CurvePoint {
        double x, z;
        /// First and second derivatives along the segment
        double dx, dz;
        double ddx, ddz;
    };
    /// A sample's point on the level plane, for the curve through them
    struct Knot {
        double x, z;
        double slopeX, slopeZ;
        double tangentX, tangentZ;
    };
    /// The two samples around a place, and how far it is from the first to the second
    struct Between {
        std::size_t first, second;
        double alpha;
        double s;
    };

    void resample();
    void smoothHeights();
    void straightenStart();
    void shape();
    void planSpeeds();
    void fitCurve();
    Between between(double s) const;
    const TrackDataSample& dataNear(double s) const;
    CurvePoint curveAt(std::size_t segment, double t) const;
    Location solveSegment(double x, double z, std::size_t segment) const;

    TrackData data_;
    double spacing_ = 0.0;
    std::vector<TrackSample> samples_;
    std::vector<Knot> knots_;
};

} // namespace lcd
