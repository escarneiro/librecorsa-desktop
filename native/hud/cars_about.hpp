#pragma once

#include "core/quaternion.hpp"
#include "core/vector3.hpp"
#include "sim/race.hpp"

#include <cstddef>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

/// The cars round the player's, as the HUD shows them: the gaps to the two next to it in the order (the web's
/// `SplitGaps.tsx`), the proximity radar (`ProximityRadar.tsx`, `evaluateRadar`), and the names over the cars
/// (`overhead-nameplates.ts`). UTF-8.
namespace lcd::hud {

/// One side of the split gaps
struct SplitLine {
    std::size_t car = 0;
    std::string gap;
    /// How much the gap changed in the last seconds; empty until that is known
    std::string change;
    /// 1 when it goes the player's way, -1 when it goes against, 0 while it is steady
    int trend = 0;

    bool operator==(const SplitLine&) const = default;
};
/// @param ahead whether that car is ahead of the player's
SplitLine splitLine(const Split& split, bool ahead);

/// Another car as the player's sees it, in metres and radians
struct RadarBlip {
    std::size_t car = 0;
    /// + to the right
    double x = 0.0;
    /// + ahead
    double z = 0.0;
    /// + turned to the right
    double yaw = 0.0;
};
/// None farther than the radar looks
std::optional<RadarBlip> radarBlip(std::size_t car, const Vector3& place, const Quaternion& turn,
                                   const Vector3& playersPlace, const Quaternion& playersTurn);

struct Radar {
    /// Of a car on it, and from its middle to its edge (m)
    static constexpr double kCarWidth = 2.0;
    static constexpr double kCarLength = 5.2;
    static constexpr double kRange = 25.0;

    struct Car {
        RadarBlip blip;
        double distance = 0.0;
        double opacity = 0.0;
        /// Beside the player's: 1 in part, 2 fully
        int overlap = 0;
        /// -1 left, 1 right, 0 for a car that isn't beside it
        int side = 0;
    };
    std::vector<Car> cars;
    /// The nearest beside the player's on each side, as a place in `cars`
    std::optional<std::size_t> left{};
    std::optional<std::size_t> right{};
    /// Of the whole
    double opacity = 0.0;
};
/// Those ahead in the driver's own sight are left out, and far ones fade
Radar radarOf(std::span<const RadarBlip> blips);

/// Of a radar that shows the cars beside only, from its middle to its edge (m) (`RacingLineHud.tsx`)
inline constexpr double kBesideRange = 9.5;
/// It is on that one
bool besideRange(const RadarBlip& blip);

/// The arc that warns of a car beside: round the player's, from one angle to the other (rad, + upwards from
/// the right, as in mathematics)
struct RadarArc {
    double radius = 0.0;
    double from = 0.0;
    double to = 0.0;
};
RadarArc radarArc(const Radar::Car& beside);
/// The Trackside layout's, outside the car (`TracksideRadar.tsx`)
RadarArc farRadarArc(const Radar::Car& beside);

/// A name as it is drawn: its bottom's middle, in the picture's pixels
struct CarName {
    std::size_t car = 0;
    double x = 0.0;
    double y = 0.0;
    /// From the camera (m)
    double distance = 0.0;
    double opacity = 1.0;
    std::string label;
    /// 0 without one
    int rank = 0;
    /// It has the race's fastest lap
    bool fastest = false;
};

/// The names over the other cars, frame after frame: they keep off each other
class CarNames {
public:
    struct Car {
        std::size_t car = 0;
        /// On the ground under it
        Vector3 place;
        std::string label;
        int rank = 0;
        bool fastest = false;
    };
    struct View {
        Vector3 eye;
        // Each a metre long
        Vector3 right;
        Vector3 up;
        Vector3 ahead;
        /// Of half the angle from the picture's bottom to its top
        double tangent = 1.0;
        /// The picture's (px)
        double width = 0.0;
        double height = 0.0;
        /// As Camera::shiftX and shiftY
        double shiftX = 0.0;
        double shiftY = 0.0;
    };
    /// The nearest first. Those that no room is left for are left out
    std::vector<CarName> look(std::span<const Car> cars, const View& view);
    void clear() { kept_.clear(); }

    /// How far over its place a name is drawn (px)
    static constexpr double kLift = 6.0;

private:
    /// Those that had their own place in the last frame, so that two names don't take turns
    std::set<std::size_t> kept_;
};

/// Each car's place in the race and whether it has the fastest lap, by its number in the field
struct NameRank {
    int rank = 0;
    bool fastest = false;
};
std::vector<NameRank> nameRanks(const RaceState& race);

} // namespace lcd::hud
