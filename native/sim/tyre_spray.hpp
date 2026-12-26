#pragma once

#include "core/vector3.hpp"

#include <array>
#include <cstddef>
#include <functional>
#include <span>
#include <vector>

namespace lcd {

/// How much water a car throws up, 0 to 1
/// @param speed m/s
/// @param wetness of the road under it, 0 to 1
/// @param water that stands on the road (mm)
double sprayAmount(double speed, double wetness, double water);

/// A puff of water in the air, as it is drawn, facing the camera
struct SeenSpray {
    std::array<float, 3> at{};
    float size = 0.0F;
    float alpha = 0.0F;
    /// Turned by this in the picture (rad)
    float turn = 0.0F;
    /// How high the road under it is
    float ground = 0.0F;
    /// Of the car's rear lamps
    float glow = 0.0F;
};

/// The water that a driven car throws up from a wet road: jets behind the rear tyres, a low wash beside the
/// front ones, and a plume that hangs in the air (the web's TyreSpray, tyre-spray.ts)
class TyreSpray {
public:
    /// By the graphics' quality
    struct Amount {
        /// At once in the air
        std::size_t puffs = 900;
        /// Of what comes at the most
        double rate = 1.0;
        double plume = 1.0;

        static Amount low() { return {160, 0.4, 0.8}; }
        static Amount medium() { return {480, 0.7, 1.0}; }
        static Amount high() { return {}; }
    };
    struct Car {
        /// Where its tyres meet the road: right and left at the front, then at the back
        std::array<Vector3, 4> tyres;
        Vector3 ahead{0.0, 0.0, 1.0};
        /// Forwards (m/s)
        double speed = 0.0;
        /// Of the road under it, 0 to 1
        double wetness = 0.0;
        /// Its rear lamps: 0 off, 1 lit, and more when braking
        double lamps = 0.0;
        /// Of its tyres, how many are on the road, 0 to 1
        double onRoad = 1.0;
    };
    struct Air {
        /// On the road (mm)
        double water = 0.0;
        /// m/s
        double windX = 0.0;
        double windZ = 0.0;
    };

    /// @param random from 0 up to 1
    explicit TyreSpray(std::function<double()> random) : random_(std::move(random)) {}

    void set(const Amount& amount);
    /// @param car none while nobody drives, or none of its tyres is on the road: what is in the air goes on
    void advance(double seconds, const Car* car, const Air& air);
    /// The water that another car has yet to throw up; a new one for each
    struct Due {
        double rear = 0.0;
        double front = 0.0;
        double plume = 0.0;
    };
    /// And its water, before advance() for the same frame: it all shares the most that is in the air at once
    /// @param water Air::water
    void throwUp(double seconds, const Car& car, double water, Due& due);
    /// Nothing is left of it
    void clear();

    /// As it was after the last `advance`
    std::span<const SeenSpray> seen() const { return seen_; }

private:
    struct Puff {
        Vector3 at;
        /// m/s
        Vector3 speed;
        double ground = 0.0;
        /// Seconds
        double life = 1.0;
        /// Across at first and at the end (m)
        double starts = 0.0;
        double ends = 0.0;
        double alpha = 0.0;
        double glow = 0.0;
        /// How quickly the car leaves it behind (1/s)
        double glowFades = 0.0;
        /// The speed upwards that it comes to
        double rises = 0.0;
        double age = 0.0;
        double turn = 0.0;
        double turning = 0.0;
    };
    void add(Puff puff);
    void drift(double seconds, const Air& air);

    std::function<double()> random_;
    Amount amount_;
    std::vector<Puff> puffs_;
    std::size_t next_ = 0;
    // Puffs that are due, in parts of one
    Due due_;
    std::vector<SeenSpray> seen_;
};

} // namespace lcd
