#pragma once

#include "sim/wheel_debris.hpp"

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace lcd {

/// A piece of the track that a tyre leaves on what isn't the road
struct GroundMark {
    /// Where it starts, on either side, and where it ends
    std::array<std::array<float, 3>, 4> corners{};
    /// Linear
    std::array<float, 3> colour{};
    float alpha = 0.0F;
};

/// What a driven car's tyres leave in the air and on the ground beside the road: smoke, dust, stones and
/// grass, rubber on kerbs and run-off, furrows in grass and gravel (the web's SimVisualFxManager,
/// visual-fx.ts). Rain and other cars are for later.
class CarParticles {
public:
    struct Wheel {
        /// In the world: its middle, and the height of the ground under it
        Vector3 at;
        double ground = 0.0;
        TyreSlide slide;
        Surface surface = Surface::Road;
        /// rad/s
        double spin = 0.0;
    };
    struct Car {
        /// The front ones first
        std::array<Wheel, 4> wheels;
        /// Its axes in the world
        Vector3 left{1.0, 0.0, 0.0};
        Vector3 ahead{0.0, 0.0, 1.0};
        /// Forwards (m/s)
        double speed = 0.0;
    };
    /// How much of it there is, by the graphics' quality
    struct Amount {
        std::size_t puffs = 360;
        std::size_t chunks = 256;
        WheelDebris::Rates rates;
        double chunkSize = 1.0;
        /// Chunks for each one thrown
        int pieces = 2;
        /// Whether rubber on the road itself is kept here, as nothing else keeps it (RoadMarks)
        bool marksRoad = false;

        static Amount low() { return {120, 64, {0.4, 0.85}, 1.5, 1, true}; }
        static Amount medium() { return {220, 128, {0.65, 0.65}, 1.0, 1, false}; }
        static Amount high() { return {}; }
    };
    /// To look at it without having to drive so (the web's `fxtest`, fx-test.ts)
    struct Forced {
        /// The rear tyres smoke
        bool smoke = false;
        /// They spin and slide
        bool slide = false;
        /// All wheels are on this
        std::optional<Surface> ground;
    };

    /// @param random from 0 up to 1
    explicit CarParticles(std::function<double()> random) : random_(std::move(random)) {}

    void set(const Amount& amount);
    void force(const Forced& forced) { forced_ = forced; }
    /// @param car none while nobody drives: what is in the air goes on, and nothing new comes
    /// @param wet how wet the road is, 0 to 1
    void advance(double seconds, const Car* car, double wet = 0.0);
    /// Nothing is left of it
    void clear();

    std::span<const SeenPuff> puffs() const { return puffs_.seen(); }
    std::span<const SeenChunk> chunks() const { return chunks_.seen(); }
    /// The oldest go once there are `kMostMarks`
    std::span<const GroundMark> marks() const { return marks_; }
    static constexpr std::size_t kMostMarks = 900;

private:
    /// Of a wheel, between frames
    struct Trail {
        double mark = 0.0;
        /// Where the last mark ends
        std::optional<Vector3> marked;
        double smoke = 0.0;
        double owed = 0.0;
        Vector3 at;
        /// Smoothed (m/s)
        Vector3 speed;
        WheelDebris debris;
    };

    Surface surfaceOf(const Wheel& wheel) const { return forced_.ground.value_or(wheel.surface); }
    void markGround(std::size_t wheel, double seconds, const Car& car);
    void smoke(std::size_t wheel, double seconds, const Car& car, double wet);
    void throwUp(std::size_t wheel, double seconds, const Car& car, double wet);

    std::function<double()> random_;
    Amount amount_;
    Forced forced_;
    PuffDrift puffs_;
    ChunkFlight chunks_;
    std::vector<GroundMark> marks_;
    std::size_t nextMark_ = 0;
    std::array<Trail, 4> trails_;
    /// Whether the trails' places are of the last frame
    bool followed_ = false;
};

} // namespace lcd
