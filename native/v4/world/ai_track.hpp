#pragma once

// The track as V4's computer drivers read it (lc-ai's `spline.rs`, the web's `ai-track.ts`): flat arrays on a
// fixed grid of about 2 m along the centreline, made once a circuit, and what the field looks up in them
// every step (a car's place on the lap, a point across the road, the road's heading), and the circuit's air.
//
// Offsets across the road are + right; the right vector is the level tangent turned a quarter clockwise,
// (-tz, tx). Curvature is + turning right; headings are three.js yaws, atan2(tx, tz).
#include "v4/car_state.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lcd::v4 {

/// `AI_TRACK_DS`: the grid's spacing aimed for (m)
inline constexpr double kAiTrackDs = 2.0;

/// One centreline sample of a circuit's track data: evenly spaced round the lap, the first at the line
struct CenterlineSample {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double width = 0.0;
    /// + raises the left edge
    double bankRad = 0.0;
    bool kerbL = false;
    bool kerbR = false;
};

/// Where a point is on the track: its lap distance and offset across the road (+ right), and the road there
struct TrackProjection {
    double s = 0.0;
    double lateralM = 0.0;
    double tx = 0.0;
    double tz = 0.0;
    double rx = 0.0;
    double rz = 0.0;
    double width = 0.0;
    double bank = 0.0;
    double kappa = 0.0;
    double slope = 0.0;
};

/// `gridIndex`: the periodic grid's index nearest lap distance `s`
std::size_t gridIndex(double s, double ds, std::size_t n);
/// `sampleGrid`: a periodic grid array read between its points at lap distance `s`
double sampleGrid(const std::vector<double>& arr, double s, double ds);

struct AiTrack {
    /// From a circuit's track data (`metadata.lengthMeters` and its `samples`: `p`, `w`, `b`, `kL`, `kR`);
    /// throws `std::runtime_error` for anything else
    static AiTrack fromTrackDataJson(const std::string& json);
    /// `aiTrackFor`: none for fewer than 4 samples or a length that is not a positive number
    static std::optional<AiTrack> fromCenterline(const std::vector<CenterlineSample>& samples,
                                                 double lengthM);

    /// Takes out of the road what barriers stand on, each side to 0.2 m short of the nearest one a car would
    /// hit, eased over 20 m either way; a barrier across the road's middle cuts nothing
    void keepOffBarriers(const WallQuery* walls);
    /// Lap distance in [0, length)
    double wrap(double s) const;
    /// From `from` to `to` along the lap, in (-L/2, L/2]
    double deltaS(double from, double to) const;
    double at(const std::vector<double>& arr, double s) const { return sampleGrid(arr, s, ds); }
    /// The point `lateralM` right of the centreline at `s`, at its height across a banked road
    Vec3 worldPos(double s, double lateralM) const;
    double headingRad(double s) const;
    /// Where (x, z) is on the lap; with `hintS` (the last place) it looks ±60 m round it first
    TrackProjection project(double x, double z, std::optional<double> hintS) const;

    double lengthM = 0.0;
    double ds = 0.0;
    std::size_t n = 0;
    std::vector<double> x, y, z;
    std::vector<double> tx, tz, rx, rz;
    std::vector<double> kappa;
    std::vector<double> width, bank;
    /// + uphill (rad), and d²y/ds² (+ in a dip)
    std::vector<double> slope, vcurv;
    std::vector<std::uint8_t> kerbL, kerbR;
    /// How much of the width a barrier takes from the left and right edges (m), eased along the lap
    std::vector<double> cutL, cutR;

private:
    std::optional<std::pair<double, double>> across(std::size_t i, double px, double pz, double qx,
                                                    double qz) const;
    double dist2(std::size_t i, double px, double pz) const;
};

/// `airDensityAt`: the standard atmosphere's density at an elevation (kg/m³)
double circuitAirDensity(double elevationM);
/// The circuit's air on the day, scaled for an ambient away from `kReferenceAmbientC` (session.hpp)
double circuitAirDensityAt(double elevationM, double ambientC);
/// A lap's line per grid point, from values on another even spacing round the lap
std::vector<double> resamplePeriodic(const std::vector<double>& values, const AiTrack& track);

} // namespace lcd::v4
