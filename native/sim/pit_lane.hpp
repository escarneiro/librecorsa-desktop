#pragma once

#include "sim/track.hpp"
#include "sim/track_data.hpp"
#include "sim/walls.hpp"

#include <cstddef>
#include <optional>
#include <vector>

namespace lcd {

/// A pit box: where a car parks, and where that is along the lane
struct PitBox {
    std::size_t index = 0;
    double x = 0.0, y = 0.0, z = 0.0;
    /// Of a car parked in it: atan2(dx, dz) of its nose
    double yaw = 0.0;
    /// Along the lane (m), and right of its centreline
    double laneM = 0.0;
    double offset = 0.0;
};

/// A place on the lane's centreline, and the lane's way there (x, z, one metre long)
struct PitLanePoint {
    double x = 0.0, y = 0.0, z = 0.0;
    double tx = 0.0, tz = 1.0;
};

/// A circuit's pit lane placed against the lap (the web's `PitLaneModel`): the stored lane starts and ends on the
/// road, and where it is really a lane is worked out here, as are its boxes where the file has none.
///
/// The web's own tables for its hosted circuits (their pit lines and box strips, by circuit id) are left out: they
/// name no circuit the port can load.
class PitLane {
public:
    /// None where there is no lane: none in the file, too short, running back on itself, or a hill climb.
    /// `track` is the lap it lies beside.
    static std::optional<PitLane> build(const PitLaneData& data, const Track& track,
                                        std::optional<double> pitBoxes = std::nullopt);

    /// Points every 2 m or less, and how far along the lane each is (m)
    std::vector<double> px, py, pz;
    std::vector<double> cum;
    double length = 0.0;
    /// Along the lane (m): where it leaves the road and rejoins it, and the speed limit's zone
    double leaveM = 0.0, rejoinM = 0.0;
    double limitStartM = 0.0, limitEndM = 0.0;
    double limitKmh = 0.0;
    std::vector<PitBox> boxes;
    /// The half-width a car is in the lane within (m), and stays in it within once in
    double corridor = 0.0, stayCorridor = 0.0;
    /// Lap positions (wrapped) where the lane leaves the road and rejoins it
    double leaveTrackS = 0.0, rejoinTrackS = 0.0;
    /// +1: the lane lies right of the track; and the side a car turns off to
    int side = 1;
    int entrySide = 1;
    /// The boxes are the file's
    bool realBoxes = false;

    /// Lap position (wrapped) at `laneM` along the lane
    double trackSAt(double laneM) const;
    PitLanePoint pointAt(double laneM) const;

private:
    PitLane() = default;
    /// Lap position at each point, unwrapped from the leave point
    std::vector<double> lapS_;
    double trackLength_ = 0.0;
};

/// The wall colliders' faces (a to b, seen from above) a lane leaves out (the web's `pitLaneWallExcluder`): those
/// across its entry and exit, its fast lane and its boxes, where the converted outer barrier steps round the pits.
/// Its walls along the lane and the garages' outer walls stay. None for a lane of fewer than 2 points
std::optional<WallFilter> pitLaneWallFilter(const PitLane& lane);

} // namespace lcd
