#pragma once

#include "sim/flaps.hpp"
#include "sim/track.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

/// What the rules of 2026 let a Formula 1 car's motor do on each circuit (the web's `f1-energy-circuits.ts`)
namespace lcd {

enum class EnergySession { Race, Practice, TimeTrial };
inline constexpr std::size_t kEnergySessions = 3;

/// Of the lap, in metres from its line. Over the line when it begins after its end
struct LapStretch {
    double from = 0.0;
    double to = 0.0;
};
bool isIn(const LapStretch& stretch, double s);

struct EnergyCircuit {
    /// What a lap may put into the battery (J), by `EnergySession`
    std::array<double, kEnergySessions> charge{};
    double chargeIn(EnergySession session) const { return charge[static_cast<std::size_t>(session)]; }
    /// The motor fades away at lower speeds than elsewhere
    bool slow = false;
    /// In a race: where it gives less once the car is flat out
    std::vector<LapStretch> weaker;
    /// Where its power may drop further at once than elsewhere (W)
    struct Drop {
        LapStretch where;
        double most = 0.0;
        bool timeTrialOnly = false;
    };
    std::vector<Drop> drops;
    /// Where it may come back after a drop
    struct Return {
        LapStretch where;
        bool timeTrialOnly = false;
    };
    std::vector<Return> returns;
    /// How fast it may drop (W/s)
    double dropRate = 100'000.0;
    /// Overtake mode is earned at the one and begins at the other. Missing: nowhere
    std::optional<double> detection;
    std::optional<double> activation;
    /// Where it is worth using
    std::vector<LapStretch> overtaking;
};

/// The rules of the circuits that Formula 1 races on, if this is the lap they were measured on, or those that
/// its samples' speeds suggest
/// @param straights from `straightsOf`
EnergyCircuit energyCircuit(const Track& track, std::span<const LapWindow> straights);

/// How far it is to the next braking zone
class BrakingAhead {
public:
    explicit BrakingAhead(const Track& track);
    /// @param ahead from places evenly spread over the lap, in metres
    BrakingAhead(std::vector<float> ahead, double length) : ahead_(std::move(ahead)), length_(length) {}
    /// In metres, 0 inside of one and infinite without any
    double from(double s) const;

private:
    std::vector<float> ahead_;
    double length_ = 0.0;
};

/// Long stretches without a real bend, where a car of 2026 may open its flaps
std::vector<LapWindow> straightsOf(const Track& track);

} // namespace lcd
