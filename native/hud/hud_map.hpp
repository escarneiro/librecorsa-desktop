#pragma once

#include "sim/track.hpp"

#include <array>
#include <span>
#include <string>
#include <vector>

/// The circuit map of the web version's HUD: its outline (`buildHudMap` in `hud-style-parts.tsx`), a place on it by
/// lap fraction and the way the road goes there (`mapPoint`, `mapHeading`), and the Blade layout's map
/// (`BladeMap` in `BladeOrder.tsx`): the whole lap, or a zoomed map round the car that turns with the road.
namespace lcd::hud {

/// The outline in a box whose longer side is 1000 map units, y down as on the screen (the world's z)
struct HudMap {
    double w = 0.0;
    double h = 0.0;
    /// Each of the track's samples, by lap fraction: what cars are placed on
    std::vector<std::array<double, 2>> points;
    /// The samples in driving order as SVG path data ("M12.3 45.6L…", "Z" closing a circuit), to 1 place as the web
    /// writes it; a point-to-point course starts before its start line and leaves out the stretch with no road
    std::string path;
    /// The same for each sector, reaching into the next one so that they join
    std::array<std::string, 3> sectorPaths;
    double lengthM = 0.0;
    double unitsPerM = 0.0;
    /// Where the box's corner is in the world (x, z)
    std::array<double, 2> origin{};
};

/// From the track as the game drives it (the web's `getActiveTrackData(1200)`)
HudMap buildHudMap(const Track& track);

/// Another line on it as SVG path data, an open one, through no more than about 160 of its points (the pit
/// lane of `GtSide.tsx`). Empty for fewer than two
/// @param x, z in the world
std::string mapLine(const HudMap& map, std::span<const double> x, std::span<const double> z);

/// On the outline at a lap fraction, between two samples
std::array<double, 2> mapPoint(const HudMap& map, double progress);
/// The way the road goes there (radians, screen axes), over 40 m either side
double mapHeading(const HudMap& map, double progress);

/// The Blade's map at the car's lap fraction, as its SVG has it: the box and its size on the screen, and the
/// drawing in map units (stroke widths too)
struct BladeMapView {
    bool local = false;
    /// The SVG's viewBox: x, y, width, height
    std::array<double, 4> viewBox{};
    /// px
    double width = 0.0;
    double height = 0.0;
    /// Map units per pixel
    double unitsPerPx = 0.0;
    /// Heading-up, the road turned about the car by this many degrees, as the web writes it (to 2 places)
    std::string rotation;
    /// The car
    std::array<double, 2> car{};
    /// The zoomed map's radius (map units), round the car
    double radius = 0.0;
    /// The start line across the road: x1, y1, x2, y2
    std::array<double, 4> startLine{};
    // Stroke widths and the car's dot
    double outlineWidth = 0.0;
    double roadWidth = 0.0;
    double startOutlineWidth = 0.0;
    double startWidth = 0.0;
    double ringWidth = 0.0;
    double carRadius = 0.0;
    double carEdge = 0.0;
};

/// The whole lap at most 300 × 236 px; the zoomed map 204 px across, 360 m round the car
BladeMapView bladeMap(const HudMap& map, double progress, bool local);

/// Another car on it
struct BladeDot {
    /// Map units, turned with the road on the zoomed map
    std::array<double, 2> at{};
    /// Within the zoomed map's circle
    bool shown = true;
};
/// @param progress the player's, as `bladeMap` was given
/// @param others of a lap
std::vector<BladeDot> bladeDots(const HudMap& map, double progress, bool local,
                                std::span<const double> others);
/// px, beside the player's own (`BladeMapView::carRadius`)
inline constexpr double kDotRadius = 9.5;
inline constexpr double kDotEdge = 2.0;
/// The size of a place's number on it (px)
double dotNumberSize(int position, bool player);

} // namespace lcd::hud
