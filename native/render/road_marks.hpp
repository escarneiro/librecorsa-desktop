#pragma once

#include "content/image.hpp"
#include "sim/track.hpp"
#include "sim/tyre_marks.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace lcd {

/// The squares of the ground (level, along x and z) that a circuit's road passes, packed into one picture: so
/// its pixels are some 25 cm wide, where a picture of the whole site would have them over a metre
struct RoadTiles {
    /// A square's side (m), and in pixels
    double side = 0.0;
    int pixels = 0;
    /// The corner of the first square, and how many there are along x and z
    double x = 0.0;
    double z = 0.0;
    int across = 0;
    int down = 0;
    /// The place in the picture of each of those squares, along x first, or -1 where there is no road
    std::vector<int> places;
    int placesInRow = 0;
    int used = 0;
    /// The picture's size
    int width = 0;
    int height = 0;

    /// `places` for the shader, a pixel for each square: the place's column and row, and whether there is one
    Image index() const;
};

/// @param most the largest side of the picture
/// @returns none for a circuit without a road
std::optional<RoadTiles> roadTiles(std::span<const TrackSample> road, int pixels = 64, int most = 2048);

/// What a car does to the road, as the web's TrackStateMap (track-state-map.ts) lays it: the rubber its tyres
/// leave where they run (red in the picture), the marks of sliding tyres (green), the dirt they bring back
/// from the grass or gravel (blue), and the marbles that hard cornering throws off the line (alpha). On a wet
/// road alpha is where the tyres have pushed the water away instead. This says what to draw into the picture;
/// RoadMarksImage draws it.
class RoadMarks {
public:
    struct Wheel {
        // In the world
        double x = 0.0;
        double z = 0.0;
        /// How dark a mark it leaves (tyre_marks.hpp)
        double mark = 0.0;
        Under on = Under::Nothing;
    };
    struct Car {
        /// The front ones first
        std::array<Wheel, 4> wheels;
        /// m/s, either way
        double speed = 0.0;
        /// rad/s, + to the right
        double turning = 0.0;
        /// The pedal, 0 to 1
        double brake = 0.0;
        /// Which way its left is, in the world
        double leftX = 0.0;
        double leftZ = 0.0;
    };
    /// Added to the picture's pixels where its triangles are
    struct Vertex {
        /// 0 to 1 across the picture and down
        std::array<float, 2> at;
        std::array<float, 4> adds;
    };
    struct Drawing {
        /// Start from nothing
        bool clear = false;
        /// First taken away everywhere, if any of them isn't 0
        std::array<float, 4> fades{};
        /// Every three a triangle; valid until the next call
        std::span<const Vertex> triangles;
    };

    /// @param random from 0 up to 1, to scatter the marbles
    RoadMarks(RoadTiles tiles, std::function<double()> random);

    /// What the car did since the last call
    /// @param seconds since then
    /// @param car none while nobody drives: the next marks start afresh
    /// @param wetness of the road, 0 to 1
    void lay(double seconds, const Car* car, double wetness = 0.0);
    /// What to draw into the picture before this frame, or none if nothing changes. All of it has to be
    /// drawn.
    /// @param rain 0 to 1: it fills the tyres' tracks, and washes the rubber away
    std::optional<Drawing> draw(double seconds, double rain = 0.0);
    /// Whether alpha is where tyres dried the road, not marbles
    bool drying() const { return drying_; }
    /// Forgets everything
    void clear();

    const RoadTiles& tiles() const { return tiles_; }
    /// The most that Drawing::triangles has
    static constexpr std::size_t kMostVertices = 24576;

private:
    struct Corner {
        double x;
        double z;
        std::array<double, 4> adds;
    };
    /// Of the car between frames; Trail{} to begin with (Clang takes no default values here)
    struct Trail {
        std::array<double, 4> x;
        std::array<double, 4> z;
        std::array<bool, 4> touching;
        std::array<float, 4> mark;
        std::array<float, 4> dirt;
        double marblesX;
        double marblesZ;
        bool marbles;
    };

    void layWheel(std::size_t wheel, double seconds, const Car& car);
    void layMarbles(double seconds, const Car& car);
    void strip(double x0, double z0, double x1, double z1, double halfWidth,
               const std::array<double, 4>& adds);
    void polygon(const std::array<Corner, 4>& corners);
    void write(std::span<const Corner> polygon, int place, double x, double z);

    RoadTiles tiles_;
    std::function<double()> random_;
    std::optional<Trail> trail_;
    std::vector<Vertex> waiting_;
    std::vector<Vertex> drawn_;
    bool clears_ = true;
    bool drying_ = false;
    /// What is in alpha now meant something else until now
    bool clearsAlpha_ = false;
    std::array<double, 4> clocks_{};
    double sinceDrawn_ = 0.0;
};

} // namespace lcd
