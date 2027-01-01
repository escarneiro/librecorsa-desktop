#pragma once

#include "v4/aero_frame.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>

// A car's damage from contact and barrier hits on V4 (lc-ai's `damage.rs`, `car-damage.ts`): what an impact
// breaks and what the broken parts cost on the road. Wheels in the damage's order: FR, FL, RR, RL
namespace lcd::v4 {

/// `seededRng` / `mulberry32`, the TS's bits
class Mulberry32 {
public:
    explicit constexpr Mulberry32(std::uint32_t seed = 0) : a_(seed) {}
    double next();
    bool operator==(const Mulberry32&) const = default;

private:
    std::uint32_t a_;
};

/// `hashString`: FNV-1a over the UTF-16 code units (car codes are ASCII)
std::uint32_t hashString(std::string_view s);
/// The seed of a field car's damage dice
std::uint32_t damageSeed(std::string_view code);
/// The seed a race gives a car's damage dice at its start
std::uint32_t raceDamageSeed(std::uint32_t fieldSeed, std::uint32_t raceCount, std::string_view code);

enum class DamageLevel { Off, Reduced, Full };
/// `off`, `reduced` or `full`; none for another name
std::optional<DamageLevel> damageLevelNamed(std::string_view name);
enum class DamageZone { Front, Rear, Left, Right };
enum class TerminalDamageReason { Collision, WallImpact, Suspension };
enum class ImpactSource { Car, Wall };

/// The contact point in the car's frame (+ left, + forward) and the closing speed along the normal
struct DamageImpact {
    double localX = 0.0;
    double localZ = 0.0;
    double speedMs = 0.0;
    ImpactSource source = ImpactSource::Car;
};

struct DamageReport {
    double severity = 0.0;
    DamageZone zone = DamageZone::Front;
    bool puncture = false;
    bool terminal = false;
};

/// What the damage costs the car
struct CarDamageEffects {
    double frontDownforceMult = 1.0;
    double rearDownforceMult = 1.0;
    double dragMult = 1.0;
    std::array<double, 4> wheelGripMult{1.0, 1.0, 1.0, 1.0};
    std::array<double, 4> wheelToeRad{};
    double powerMult = 1.0;
    double radiatorBlock = 0.0;
};

/// The effects per vehicle wheel (LF, RF, LR, RR): grip and toe
std::pair<std::array<double, 4>, std::array<double, 4>> vehicleWheelEffects(const CarDamageEffects& e);

enum class SteeringPull { Left, Right };
inline constexpr double kSteeringPullThresholdRad = 0.004;

class CarDamage {
public:
    CarDamage(DamageLevel at, double halfLengthM, double halfWidthM, Mulberry32 dice, double centreAheadM)
        : level(at), rng(dice), halfLengthM_(halfLengthM), halfWidthM_(halfWidthM),
          centreAheadM_(centreAheadM) {}

    void reset();
    bool pristine() const;
    /// 0 as new, 1 out
    double overall() const;
    const std::array<double, 4>& toeSign() const { return toeSign_; }
    /// `registerImpact`: none when it broke nothing
    std::optional<DamageReport> registerImpact(const DamageImpact& hit);
    std::optional<SteeringPull> steeringPull(double thresholdRad) const;
    /// What the damage costs on the road now (recomputed only after a change)
    CarDamageEffects effects();

    double front = 0.0;
    double rear = 0.0;
    double left = 0.0;
    double right = 0.0;
    /// Per corner (FR, FL, RR, RL); 1: the wheel is gone
    std::array<double, 4> suspension{};
    std::array<bool, 4> punctured{};
    bool terminal = false;
    std::optional<TerminalDamageReason> terminalReason;
    std::uint64_t version = 0;
    DamageLevel level;
    Mulberry32 rng;

private:
    double& zone(DamageZone z);

    std::array<double, 4> toeSign_{};
    bool dirty_ = true;
    CarDamageEffects cached_;
    double halfLengthM_;
    double halfWidthM_;
    double centreAheadM_;
};

/// `withDamage`: the wake a damaged car's aero runs on; the wake as given where the damage leaves the aero
/// alone
std::optional<AeroWakeState> withDamageWake(std::optional<AeroWakeState> wake,
                                            const CarDamageEffects* damage);

} // namespace lcd::v4
