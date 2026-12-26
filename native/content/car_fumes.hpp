#pragma once

#include "content/car_signals.hpp"
#include "core/quaternion.hpp"
#include "sim/puff_drift.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <vector>

namespace lcd {

/// A flame's cone or a spark, as it is drawn: made this large along each of its axes, turned and put
/// there, in the model's space
struct SeenFume {
    std::array<float, 3> at{};
    std::array<float, 3> size{};
    /// A quaternion
    std::array<float, 4> turn{};
    /// Linear; a flame's is well over 1
    std::array<float, 3> colour{};
    float alpha = 1.0F;
};

/// The flames and the smoke out of a converted car's exhausts, the dust and the sparks off its brakes, and
/// the smoke of an engine that a hit broke, where its mod has them (`extFx.exhaustFlames` and `extFx.particles`): the web's `car-ext-particles.ts`. A
/// flame spits when the throttle is let go or a gear changes at high revs, at the limiter and on the overrun.
class CarFumes {
public:
    static constexpr std::size_t kMostPuffs = 40;
    static constexpr std::size_t kMostSparks = 24;

    /// None at all
    CarFumes() = default;
    /// @param effects a car's `extFx`
    explicit CarFumes(const nlohmann::json& effects);

    bool any() const { return !flames_.empty() || !emitters_.empty(); }
    /// The flames always spit, to look at them
    void force(bool on) { forced_ = on; }
    /// @param seconds since the last frame
    void advance(double seconds, const CarReadings& car);
    /// Nothing in the air: a new drive begins
    void clear();

    /// Cones around +y, from their open end at 0 to their tip at 1 and 1 across at most, one inside the other
    const std::vector<SeenFume>& flames() const { return seenFlames_; }
    const std::vector<SeenFume>& cores() const { return seenCores_; }
    /// In the model's space too
    const std::vector<SeenPuff>& puffs() const { return seenPuffs_; }
    /// Boxes along z, 1 along each of their sides
    const std::vector<SeenFume>& sparks() const { return seenSparks_; }

private:
    using Colour = std::array<double, 3>;
    struct Flame {
        Vector3 at;
        /// From +y to where it points
        Quaternion turn;
        Colour colour{};
        double size = 0.0;
        double leastRpm = 0.0;
        /// So that two don't flicker alike
        double phase = 0.0;
        // The burst that burns, and those that follow it
        double burns = 0.0;
        double lasts = 0.0;
        double strength = 0.0;
        double nextIn = 0.0;
        double nextStrength = 0.0;
        int left = 0;
    };
    struct Emitter {
        enum class Kind { ExhaustSmoke, EngineSmoke, BrakeDust, BrakeSparks };
        Kind kind = Kind::ExhaustSmoke;
        Vector3 at;
        Vector3 direction;
        Colour colour{};
        double intensity = 1.0;
        double size = 0.0;
        /// The wheel whose brake it is
        std::optional<std::size_t> corner;
        double puffsOwed = 0.0;
        double sparksOwed = 0.0;
    };
    /// In the air; one whose life is 0 is gone. In single precision, as the web keeps them
    struct Flying {
        std::array<float, 3> at{};
        std::array<float, 3> speed{};
        std::array<float, 3> colour{};
        float age = 0.0F;
        float life = 0.0F;
        float size = 0.0F;
        float grows = 0.0F;
        float rises = 0.0F;
        float drag = 0.0F;
    };
    struct Pool {
        std::vector<Flying> all;
        std::size_t next = 0;
        void add(const Flying& one);
    };

    double chance();
    void burst(double strength, double shortest, double longest, int more);
    void spit(double seconds, const CarReadings& car, bool runs);
    void burn(double seconds);
    void smoke(Emitter& from, double seconds, const CarReadings& car);
    void engine(Emitter& from, double seconds, const CarReadings& car);
    void brake(Emitter& from, double seconds, const CarReadings& car);
    static bool fly(Flying& one, double seconds);
    void showPuffs(double seconds);
    void showSparks(double seconds);

    std::vector<Flame> flames_;
    std::vector<Emitter> emitters_;
    /// The mod has places of their own for the brakes' sparks: they don't come from the dust's
    bool ownSparks_ = false;
    bool forced_ = false;
    Pool puffs_;
    Pool sparks_;

    // As it was a frame ago
    struct Before {
        double throttle = 0.0;
        double rpm = 0.0;
        int gear = 0;
    };
    std::optional<Before> before_;
    /// Until the overrun may spit again
    double quiet_ = 0.0;
    double seconds_ = 0.0;
    std::uint32_t chance_ = 0x51a7f3c9U;

    std::vector<SeenFume> seenFlames_;
    std::vector<SeenFume> seenCores_;
    std::vector<SeenPuff> seenPuffs_;
    std::vector<SeenFume> seenSparks_;
};

} // namespace lcd
