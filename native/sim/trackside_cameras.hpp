#pragma once

#include "sim/car_pose.hpp"
#include "sim/sight_lines.hpp"
#include "sim/track.hpp"

#include <array>
#include <vector>

namespace lcd {

/// Where television films a circuit from: cameras outside its corners, each on rails beside the road, along
/// which it goes with the car, more slowly (the web's TracksideBroadcastDirector, render/camera-rig.ts)
class TracksideStations {
public:
    /// The rails: a smooth way through these places (Three.js's centripetal CatmullRomCurve3)
    struct Rails {
        std::array<Vector3, 6> points;
        /// @param share of the way, 0 to 1
        Vector3 at(double share) const;
    };
    struct Station {
        /// The middle of the stretch that it films
        double s = 0.0;
        /// To the right of the road (1) or left (-1)
        double side = 1.0;
        /// Over the road
        double height = 0.0;
        Rails rails;
        /// It sees enough of its stretch; otherwise its neighbours film that
        bool films = true;
    };

    explicit TracksideStations(const Track& track);
    /// Moves those whose view of the road is blocked, and leaves out the ones that see too little from
    /// anywhere
    /// @returns how many that were
    int clearViews(const Track& track, const SightLines& sight);

    const std::vector<Station>& all() const { return stations_; }
    double lap() const { return lap_; }
    /// Half the stretch that each films (m)
    double halfStretch() const { return lap_ / static_cast<double>(stations_.size()) / 2.0; }

private:
    const TrackSample& sampleAt(const Track& track, double s) const;
    Rails railsAt(const Track& track, double s, double side, double offset, double height) const;
    /// How much of its stretch is seen from there, 0 to 1: less than `needed`, and it isn't worked out to the
    /// end
    double clearShare(const Track& track, const SightLines& sight, const Rails& rails, double s,
                      double needed) const;

    double lap_;
    std::vector<Station> stations_;
};

/// The one of them on air, which follows the car
class TracksideCameras {
public:
    struct View {
        Vector3 position;
        Vector3 lookAt;
        double fieldOfViewDeg = 24.0;
        /// In TracksideStations::all()
        std::size_t station = 0;
        /// It has just come on air
        bool cut = false;
    };

    explicit TracksideCameras(TracksideStations stations) : stations_(std::move(stations)) {}

    /// @param s the car's place on the lap, where it is drawn
    View update(double seconds, const CarPose& car, double s, bool onKerb);
    /// As when it comes on air at the next update. It notices large jumps itself.
    void reset() { onAir_ = false; }

private:
    double from(std::size_t station, double s) const;

    TracksideStations stations_;
    bool onAir_ = false;
    View now_;
    Vector3 lookVelocity_;
    /// What it looked for at the last update, and where the car was
    Vector3 wanted_;
    Vector3 car_;
    double fieldOfView_ = 24.0;
    /// How far it has closed in for a kerb, 0 to 1
    double kerb_ = 0.0;
};

} // namespace lcd
