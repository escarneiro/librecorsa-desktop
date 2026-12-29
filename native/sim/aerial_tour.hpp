#pragma once

#include "sim/show_cameras.hpp"
#include "sim/track.hpp"

#include <map>
#include <vector>

namespace lcd {

/// The circuit from the air, one slow shot after another: along the road from high behind and beside it, and
/// round one of its tightest corners, in turn (the web's `MenuAerial`). Framed from the centreline, so that
/// every circuit has it.
class AerialTour {
public:
    /// Each shot lasts so long (s)
    static constexpr double kShot = 15.0;

    /// @param track has to live as long
    explicit AerialTour(const Track& track);

    /// Starts over, the first shot from a place along the lap (m)
    void restart(double s);
    /// @param time into the tour (s)
    /// @param aspect the picture's width over its height
    /// @param haze how thick the air is (Daylight's `haze`): the thicker, the nearer it stays
    ShowView view(double time, double aspect, double haze);

    /// Of the road in the picture, the share that lies right of where the title's menu is on a wide screen,
    /// over the shot: what the sides and the corners' angles are chosen by
    double clearOfMenu(int shot);

private:
    struct Shot {
        /// Along the road, or round `focus`
        bool drone = false;
        /// The highest road near it
        double floor = 0.0;
        // Of the drone: where it begins, the side it flies on (1 right, -1 left), and its headings every
        // `kYawStep`
        double start = 0.0;
        double side = 1.0;
        std::vector<float> yaw{};
        // Of the orbit: from this angle, one way or the other
        Vector3 focus{};
        double from = 0.0;
        double way = 1.0;
    };

    // Along the road from its start: a hill climb's isn't a loop
    double distanceOf(double u) const;
    double along(double s) const;
    Vector3 pointAt(double u) const;
    const TrackSample& sampleAt(double u) const;
    bool offRoad(const TrackSample& sample) const;
    double highestBetween(double from, double to) const;
    double highestNear(const Vector3& place, double within) const;
    void findCorners();

    const Shot& shot(int index);
    Shot drone(int round) const;
    Shot orbit(int round) const;
    double heading(double u) const;
    std::vector<float> planYaw(double start) const;
    double clearOfMenu(const Shot& shot) const;
    ShowView viewOf(const Shot& shot, double time, double nearness) const;

    const Track& track_;
    bool closed_ = true;
    double start_ = 0.0;
    double road_ = 0.0;
    double spacing_ = 0.0;
    /// Of the road's bounds
    Vector3 middle_;
    std::vector<double> corners_;
    std::map<int, Shot> shots_;
    double first_ = 0.0;
};

} // namespace lcd
