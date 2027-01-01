#pragma once

// A car put on the road as upstream's world puts it (`lc-ai/src/world.rs`'s `register_car_config_json` and
// `spawn_car`, `world/settled.rs`, `session.rs`'s `TyreChoice`): its registration read, V4's own values for
// it (`calibration`), the garage's tables and setup, its tyres, and the car let down onto its springs. What
// the world keeps beside the car (fuel flows, damage, the driver layer, laps) is the world's, not here
#include "v4/calibration.hpp"
#include "v4/car_state.hpp"
#include "v4/setup_wire.hpp"
#include "v4/world/circuit.hpp"
#include "v4/world/session.hpp"

#include <nlohmann/json_fwd.hpp>

#include <array>
#include <memory>
#include <optional>
#include <string>

namespace lcd {
class Ground;
}

namespace lcd::v4 {

/// A car's fuel, steering-ratio, toe and differential tables (lc-sim's `GarageTables`)
struct GarageTables {
    std::array<double, 2> wingClickDeg{0.0, 0.0};
    double fuelDefaultKg = 30.0;
    double fuelMinKg = 5.0;
    double fuelMaxKg = 74.0;
    double steerRatioBase = 12.6;
    std::array<double, 2> staticToeDeg{0.0, 0.0};
    bool cockpitDiff = false;

    /// `startingFuelKg`: the fuel a run starts with under a setup's fuel change (kg)
    double startingFuelKg(double fuelDeltaKg) const;
    friend bool operator==(const GarageTables&, const GarageTables&) = default;
};

/// A registration's `garage`: every field optional, over the defaults. Throws `std::runtime_error` for one
/// that isn't
GarageTables readGarageTables(const nlohmann::json& garage);

/// A registered car: a bare config, or the envelope `{config, garage, fuel, carId, tyreConstruction}`
struct RegisteredCar {
    CarPhysicsConfig config;
    GarageTables garage;
    std::optional<std::string> carId;
    std::optional<TyreConstruction> construction;
};

/// Throws `std::runtime_error` for what isn't one. The envelope's `fuel` is the world's and isn't read here

RegisteredCar readRegisteredCar(const nlohmann::json& registration);

/// The setup's changes are taken from these, read off the car's data before any setup (`chassisBase`)
struct SetupBase {
    std::array<double, 2> spring{};
    std::array<double, 2> arb{};
    std::array<double, 2> bumpStopRate{};
    std::array<double, 2> bumpStopRange{};
    double maxSteerRad = 0.0;
    double brakeTorqueNm = 0.0;
    double diffPreloadNm = 0.0;
    double diffPower = 0.0;
    double diffCoast = 0.0;
    double finalDrive = 0.0;
    double awdCentreMaxTorqueNm = 0.0;
    double awdCentreRampNmPerRadS = 0.0;
    std::array<DamperSettingsUnits, 2> damper{};
    std::array<double, 2> targetHeight{};
    std::array<double, 2> heaveRate{};
    std::array<double, 2> heavePackerGap{};
    std::array<DamperSettingsUnits, 2> heaveDamper{};
    std::array<double, 2> cornerPacker{};

    static SetupBase of(const CarPhysicsConfig& c);
};

/// The garage's view of one car
struct SlotGarage {
    SetupBase base;
    std::optional<GarageTables> tables;
    ChassisSetup chassis;
    /// A race's fuel load is on board: a garage change leaves it
    bool raceFuel = false;
};

/// `applyChassisSetup`: the setup, clamped, onto the car's springs, bars, dampers, gearing, brakes,
/// differential, steering, ride heights and fuel
void applyChassisSetup(VehiclePhysics& v, SlotGarage& g, const ChassisSetup& setup);

/// One car's tyres (`TyreChoice`): the compound's slot, a cold start, the cold pressures (fl, fr, rl, rr) and
/// camber (front, rear)
struct TyreChoice {
    std::optional<CompoundSlot> compound;
    bool coldGarageStart = false;
    std::optional<std::array<double, 4>> coldPsi;
    std::optional<std::array<double, 2>> camberDeg;

    /// `{"compound", "coldGarageStart", "coldPressurePsi": {fl, fr, rl, rr}, "camberDeg": {front, rear}}`;
    /// throws `std::runtime_error` for what isn't one
    static TyreChoice fromJson(const nlohmann::json& tyres);
    void applyCamber(VehiclePhysics& v) const;
    void applyColdPressures(VehiclePhysics& v) const;
};

/// All that a spawned car's state at rest comes from, besides what it stands on (the world's `SpawnInputs`)
struct SpawnInputs {
    double x = 0.0;
    double z = 0.0;
    double yawRad = 0.0;
    double speedMs = 0.0;
    std::optional<double> airDensity;
    std::optional<WeatherSample> weather;
    TyreChoice tyres;
    double waterMm = 0.0;
    std::array<double, 2> windXz{0.0, 0.0};
    OvertakingRules overtaking = OvertakingRules::None;
    std::array<double, 2> packageDeg{0.0, 0.0};
    SimRealismFlags realism = kFullRealism;
    ChassisSetup setup;
    RegisteredCar car;
    /// The circuit as the cars are told of it; none: no zone, no lap
    std::shared_ptr<const CircuitRules> circuit;
    /// It races (the world's `RaceSession`): else practice, or a time trial
    bool inRace = false;
    bool timeTrial = false;
    bool engineWear = false;
};

/// A spawned car, and the garage's view of it
struct SpawnedCar {
    VehiclePhysics vehicle;
    SlotGarage garage;
};

/// The car of `inputs` let down onto its springs on `ground` beside `walls` (`SettledCar::new`)
SpawnedCar settleCar(const SpawnInputs& inputs, Ground& ground, const WallQuery* walls);
/// What the spawn puts on a settled car (`spawn_car`): the tyres' cold pressures, the cold start spent, the
/// session; not yet the energy rules at the start
void spawnOnto(const SpawnInputs& inputs, VehiclePhysics& v);
/// `settleCar`, `spawnOnto`, then the energy rules at the start as a car with no run-up of its own has them
SpawnedCar spawnCar(const SpawnInputs& inputs, Ground& ground);

} // namespace lcd::v4
