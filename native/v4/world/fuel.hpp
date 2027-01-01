#pragma once

#include "v4/car_state.hpp"
#include "v4/lut.hpp"

#include <nlohmann/json_fwd.hpp>

#include <optional>
#include <string_view>
#include <variant>

// Fuel burnt each step (lc-ai's `fuel.rs`, `F12026CarSim`'s tick), and the pit limiter (`pit_limiter.rs`)
namespace lcd::v4 {

inline constexpr double kFuelKgPerL = 0.74;
/// The full-throttle flow of a car whose profile gives none (kg/s)
inline constexpr double kDefaultFuelFlowKgS = 0.0278;

/// A car's fuel consumption (`CarSimProfile`'s fuel fields)
struct FuelFlow {
    /// `fuelLPerS1000Rpm` (l/s per 1000 rpm at full throttle)
    struct PerRpm {
        double litres;
    };
    /// `fuelFlowKgS` (kg/s at full throttle)
    struct Constant {
        double kgS;
    };
    /// `fuelFromEngineWork`: the crank's work over the fuel's usable energy (J/kg), at least `idleKgS` while
    /// it runs
    struct EngineWork {
        double fuelJPerKg;
        double idleKgS;
    };
    /// `fuelFlowCurveKgS`: kg/s at full throttle by rpm
    std::variant<Constant, PerRpm, Lut, EngineWork> flow = Constant{kDefaultFuelFlowKgS};

    /// The `fuel` object of a registration's envelope; throws `std::runtime_error` for a field of the wrong
    /// shape or one it doesn't know
    static FuelFlow fromJson(const nlohmann::json& v);
    /// Fuel burnt over `dt` (kg) by `v` as it is after its step
    double burnKg(const VehiclePhysics& v, double dt) const;
};

/// V4's own flow for a car of the fleet (`v4_calibration::fuel_flow`), whatever its profile says
std::optional<FuelFlow> v4FuelFlow(std::string_view carId);

/// `speed_limited`: `vin` with the pit limiter on at `speedMs` against `limitMs`; unchanged for a limit that
/// is not finite and over 0
VehicleInputs speedLimited(const VehicleInputs& vin, double speedMs, double limitMs);

} // namespace lcd::v4
