#pragma once

#include "v4/car_state.hpp"
#include "v4/world/circuit.hpp"

#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// The 2026 energy rules each V4 car is driven under (lc-ai's `energy_rules.rs`): Overtake judged at the
// Detection Line and activated at the Activation Line, the Automatic Overtake, the Boost, the extra recharge,
// the standing start, the run-up, set on the car before every step from the session, race control and the
// driver's buttons. Only a car on the 2026 power-unit rules (`ers2026`) has them; another's push button and
// the page's intent run its hybrid
namespace lcd::v4 {

inline constexpr double kDetectionGapS = 1.0;
inline constexpr double kOvertakeExtraRechargeJ = 500000.0;
inline constexpr double kAutoOvertakeShare = 0.75;

/// What race control tells one car beside whether it races
struct RaceControl {
    /// Overtake disabled by the race director: a yellow, the virtual safety car, a formation lap
    bool aidsLocked = false;
    bool safetyCar = false;
    /// In the pit lane: its lap ends at the entry
    bool pitLane = false;
    bool autoOvertake = true;
    /// The page's verdict for a detection point crossed now; none: the world judges among its own cars
    std::optional<bool> detectionOk;

    /// `self` with the fields `json` carries; throws `std::runtime_error` as the Rust refuses
    RaceControl patched(const std::string& json) const;
    bool enabled() const { return !aidsLocked && !safetyCar; }
    bool operator==(const RaceControl&) const = default;
};

/// The energy buttons held in the driver's last input frame
struct EnergyButtons {
    /// Overtake: a press uses it, the next stops it
    bool overtake = false;
    /// The Boost, while held
    bool manualOverride = false;
    bool operator==(const EnergyButtons&) const = default;
};

/// What the page's racecraft asks of a computer car's battery (`AiErsIntent`)
enum class ErsIntent { Conserve, Balanced, Attack };

/// A computer driver, for its energy: its speed cap (m/s), skill and what the page asks; none: the player
struct AiEnergyDriver {
    double capMs;
    double skill;
    std::optional<ErsIntent> intent;
};

/// A circuit's Overtake Detection and Activation Lines (lap fractions)
struct OvertakeLines {
    double detection = 0.0;
    std::optional<double> activation;
    static std::optional<OvertakeLines> of(const CircuitRules& c);
    /// The circuit's Detection Gap (s)
    static double gapS(const CircuitRules& c);
};

/// One car's Overtake and Boost state
class EnergyRules {
public:
    EnergyRules() = default;
    EnergyRules(OvertakingRules with, RaceControl calls) : rules(with), control(calls) {}

    /// A car just put down (after its session is on it): a hot lap's run-up when moving, a standing start
    /// when at rest in a race, and an out lap to the line
    static EnergyRules atSpawn(OvertakingRules rules, RaceControl control, VehiclePhysics& v, double speedMs);
    /// A race starts: the grant starts afresh, and a car at rest on the grid makes a standing start
    void raceStarted(VehiclePhysics& v);
    /// The session's race flag just changed from `wasRacing`
    void sessionChanged(VehiclePhysics& v, bool wasRacing);
    bool observed() const { return std::isfinite(prevProgress_); }
    /// Race control's new calls: the pit lane's entry ends the lap
    void setControl(RaceControl next, VehiclePhysics& v);
    /// `overtakeAvailable`
    bool available(bool racing) const;
    /// Phase 0, after the cars are placed: the lines crossed since the last observation at lap fraction `p`
    void observe(VehiclePhysics& v, double p, double lapM, std::uint64_t step,
                 std::optional<OvertakeLines> lines, const std::function<bool(double)>& earned);
    /// Before the car's step: what the driver and race control ask of its energy this step
    void apply(VehiclePhysics& v, const VehicleInputs& inp, std::optional<AiEnergyDriver> ai);

    OvertakingRules rules = OvertakingRules::None;
    RaceControl control;
    bool earned = false;
    bool active = false;
    std::uint32_t activations = 0;
    bool inUse = false;
    EnergyButtons buttons;
    bool boostLatched = false;
    /// For the HUD: the Automatic Overtake fired, the motor was asked for extra, at the last `apply`
    bool autoNow = false;
    bool motorPush = false;
    /// Distance along the road since the first observation (m, laps included)
    double raceDistM = 0.0;
    /// The last Detection Line crossing: the world's step and the road distance there
    std::optional<std::pair<std::uint64_t, double>> detectionAt;
    bool lapExtra = false;

private:
    bool straight() const { return rules == OvertakingRules::StraightMode2026; }
    std::optional<double> runUpFrom() const;
    void holdMode(VehiclePhysics& v, std::optional<PerformanceModeName> mode);
    void push(VehiclePhysics& v, const std::optional<AiEnergyDriver>& ai, std::optional<ErsIntent> intent,
              double soc);

    std::uint32_t seenActivations_ = 0;
    bool overtakeHeld_ = false;
    bool saving_ = false;
    std::optional<PerformanceModeName> heldMode_;
    std::optional<PerformanceModeName> ownMode_;
    double prevProgress_ = std::numeric_limits<double>::quiet_NaN();
    enum class RunUp { None, Pending, From } runUp_ = RunUp::None;
    double runUpAt_ = 0.0;
};

/// Race control's call at the Detection Line for the car at road distance `meDistM` (`judge`). `others`: the
/// other running cars' road distance and last detection crossing, before this observation
bool judgeDetection(
    double meDistM, double meSpeedMs, std::uint64_t step, double dt, double lapM, double gapS,
    const std::vector<std::pair<double, std::optional<std::pair<std::uint64_t, double>>>>& others);
/// The forward lap-fraction step from `prev` to `p`, wrapping at the line
double forwardStep(double prev, double p);
/// `crossedForward` (a jump over 5 % of a lap is a teleport)
bool crossedForward(double prev, double p, double at);

} // namespace lcd::v4
