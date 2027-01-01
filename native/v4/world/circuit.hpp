#pragma once

#include "v4/car_laws.hpp"
#include "v4/car_state.hpp"
#include "v4/ers2026.hpp"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// What a car is told of the circuit it laps (lc-ai's `circuit.rs`): the lap's length, the flaps' zones and
// straights, the distance on to the next braking zone, the 2026 energy figures, the pit lane's limit and the
// sectors. Built from the circuit's data by the web's TypeScript, and handed over as JSON
namespace lcd::v4 {

/// `OvertakingRules`: the overtaking aids a car races with
enum class OvertakingRules {
    /// Before 2011, or a car without flaps (`none`)
    None,
    /// 2011 to 2025 (`drs-rear`): the rear flap, in a zone, once eligible at its detection point
    DrsRear,
    /// 2026 on (`straight-mode-2026`): both flaps on every zone and straight
    StraightMode2026,
};
/// Throws `std::runtime_error` for another name
OvertakingRules overtakingRulesNamed(std::string_view name);

inline constexpr double kDefaultPitLimitKmh = 80.0;

struct CircuitRules {
    double lapLengthM = 0.0;
    std::vector<DrsZone> drsZones;
    std::vector<LapWindow> straightZones;
    /// Per sample, the distance on to the next braking zone (m; infinite on a lap without one)
    std::vector<double> brakeAheadM;
    std::optional<F1EnergyCircuit> ersCircuit;
    double pitLimitKmh = kDefaultPitLimitKmh;
    /// Where sectors 2 and 3 begin (m), `0 < s2 < s3 < lapLengthM`
    std::optional<std::array<double, 2>> sectorStartsM;

    /// The JSON the web's session builds; throws `std::runtime_error` as the Rust refuses
    static CircuitRules fromJson(const std::string& json);
    /// From lap distance `s` on to the next braking zone (m; infinite without the table)
    double brakeAheadAt(double s) const;
    /// The circuit onto a car racing to `rules`: its zones, straights and lap, its flaps' kind, and for a car
    /// on the 2026 energy rules the circuit's figures
    static void applyTo(const CircuitRules* circuit, OvertakingRules rules, VehiclePhysics& v);
};

} // namespace lcd::v4
