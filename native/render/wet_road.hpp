#pragma once

#include "content/headlamps.hpp"
#include "core/vector3.hpp"

#include <cstddef>
#include <span>
#include <vector>

/// The water on the road as the picture shows it (the web's `asphalt-sheen.ts` and `wet-road-lamps.ts`): how
/// much there is, and which lamps it mirrors.

namespace lcd {

/// The weather's
struct RoadWater {
    /// mm, beside the racing line and on it
    double beside = 0.0;
    double onLine = 0.0;
    /// 0 to 1
    double rain = 0.0;
};

/// How finely water is drawn
enum class WaterDetail {
    /// Only dark and shiny
    Plain,
    /// With puddles, and rings on them where drops fall
    Puddles,
    /// With more rings, on the film of water as well, and the pools of light before headlamps
    Full
};

struct WetRoad {
    // How wet it is, 0 to 1, and how high its puddles stand, both beside the line and on it
    double wetness = 0.0;
    double lineWetness = 0.0;
    double puddles = 0.0;
    double linePuddles = 0.0;
    double rain = 0.0;

    WetRoad() = default;
    explicit WetRoad(const RoadWater& water);

    /// Whether there is any
    bool any() const { return wetness > 0.0 || lineWetness > 0.0; }
    /// Enough to mirror lamps
    bool mirrorsLamps() const { return wetness > 0.05; }
};

/// The clock of the drops' rings
class RingClock {
public:
    /// @param seconds since the last frame
    void advance(double seconds, double rain);
    /// In seconds; starts again when the rain does
    double now() const { return now_; }

private:
    double now_ = 0.0;
};

inline constexpr std::size_t kMostRoadLamps = 8;
inline constexpr std::size_t kMostRoadBeams = 4;

/// The lamps whose streaks the wet road shows: those that look brightest from `eye`, the brightest first
std::vector<RoadLamp> pickRoadLamps(std::span<const RoadLamp> lamps, const Vector3& eye, WaterDetail detail);
/// The beams whose pools it shows: the nearest ones, but for those that shine at the eye, whose lamps make a
/// streak
/// @param night 0 by day, when the sky's shine on the water drowns them, to 1
std::vector<RoadBeam> pickRoadBeams(std::span<const RoadBeam> beams, const Vector3& eye, WaterDetail detail,
                                    double night);

} // namespace lcd
