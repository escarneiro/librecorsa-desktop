#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lcd {

/// The engineer's garage changes to a car, as offsets from its own data (the web's `ChassisSetup`), in the web's
/// order. 0 leaves each as it was.
enum class ChassisField : std::size_t {
    FrontWingClicks,
    RearWingClicks,
    RideHeightFrontMm,
    RideHeightRearMm,
    SpringFrontPct,
    SpringRearPct,
    ArbFrontPct,
    ArbRearPct,
    BumpFrontPct,
    BumpRearPct,
    FastBumpFrontPct,
    FastBumpRearPct,
    ReboundFrontPct,
    ReboundRearPct,
    FastReboundFrontPct,
    FastReboundRearPct,
    ToeFrontDeg,
    ToeRearDeg,
    BrakePowerPct,
    EngineBrakingPct,
    SteerRatioDelta,
    BumpStopRateFrontPct,
    BumpStopRateRearPct,
    BumpStopRangeFrontMm,
    BumpStopRangeRearMm,
    DiffPreloadNm,
    BrakeDuctFront,
    BrakeDuctRear,
    FuelDeltaKg,
    HeaveSpringFrontPct,
    HeaveSpringRearPct,
    HeavePackerFrontMm,
    HeavePackerRearMm,
    CornerPackerFrontMm,
    CornerPackerRearMm,
    HeaveBumpFrontPct,
    HeaveBumpRearPct,
    HeaveFastBumpFrontPct,
    HeaveFastBumpRearPct,
    HeaveReboundFrontPct,
    HeaveReboundRearPct,
    HeaveFastReboundFrontPct,
    HeaveFastReboundRearPct,
    /// Steps of the radiator's opening: − taped up
    RadiatorTapeSteps,
    /// Which of the car's gear sets
    GearRatioSet,
    /// 1 on, −1 off, 0 as the car's tyres have it
    TyreBlankets,
    CasterFrontDeg,
    // Percentage points on the differential's own shares, with throttle and without
    DiffPowerPct,
    DiffCoastPct,
    /// + is shorter gearing
    FinalDrivePct,
    /// Of the turbos' most boost
    TurboBoostPct,
    /// Of what the coupling between the axles passes
    AwdCentreLockPct,
    /// Of the body's stiffness against twisting
    ChassisTorsionPct,
    // Between an axle's two wheels, on the whole axle
    TrackWidthFrontMm,
    TrackWidthRearMm,
};
inline constexpr std::size_t kChassisFields = 55;

/// As the web's files name them
inline constexpr std::array<std::string_view, kChassisFields> kChassisFieldNames{"frontWingClicks",
                                                                                 "rearWingClicks",
                                                                                 "rideHeightFrontMm",
                                                                                 "rideHeightRearMm",
                                                                                 "springFrontPct",
                                                                                 "springRearPct",
                                                                                 "arbFrontPct",
                                                                                 "arbRearPct",
                                                                                 "bumpFrontPct",
                                                                                 "bumpRearPct",
                                                                                 "fastBumpFrontPct",
                                                                                 "fastBumpRearPct",
                                                                                 "reboundFrontPct",
                                                                                 "reboundRearPct",
                                                                                 "fastReboundFrontPct",
                                                                                 "fastReboundRearPct",
                                                                                 "toeFrontDeg",
                                                                                 "toeRearDeg",
                                                                                 "brakePowerPct",
                                                                                 "engineBrakingPct",
                                                                                 "steerRatioDelta",
                                                                                 "bumpStopRateFrontPct",
                                                                                 "bumpStopRateRearPct",
                                                                                 "bumpStopRangeFrontMm",
                                                                                 "bumpStopRangeRearMm",
                                                                                 "diffPreloadNm",
                                                                                 "brakeDuctFront",
                                                                                 "brakeDuctRear",
                                                                                 "fuelDeltaKg",
                                                                                 "heaveSpringFrontPct",
                                                                                 "heaveSpringRearPct",
                                                                                 "heavePackerFrontMm",
                                                                                 "heavePackerRearMm",
                                                                                 "cornerPackerFrontMm",
                                                                                 "cornerPackerRearMm",
                                                                                 "heaveBumpFrontPct",
                                                                                 "heaveBumpRearPct",
                                                                                 "heaveFastBumpFrontPct",
                                                                                 "heaveFastBumpRearPct",
                                                                                 "heaveReboundFrontPct",
                                                                                 "heaveReboundRearPct",
                                                                                 "heaveFastReboundFrontPct",
                                                                                 "heaveFastReboundRearPct",
                                                                                 "radiatorTapeSteps",
                                                                                 "gearRatioSet",
                                                                                 "tyreBlankets",
                                                                                 "casterFrontDeg",
                                                                                 "diffPowerPct",
                                                                                 "diffCoastPct",
                                                                                 "finalDrivePct",
                                                                                 "turboBoostPct",
                                                                                 "awdCentreLockPct",
                                                                                 "chassisTorsionPct",
                                                                                 "trackWidthFrontMm",
                                                                                 "trackWidthRearMm"};

/// The wings' angles to choose from, beside the setup sheet's clicks (the web's `AeroSetupPreset`)
enum class AeroPackage : std::size_t { LowDownforce, Balanced, HighDownforce };
inline constexpr std::size_t kAeroPackages = 3;
/// As the web's files name them
inline constexpr std::array<std::string_view, kAeroPackages> kAeroPackageNames{"low_downforce", "balanced",
                                                                               "high_downforce"};

struct ChassisSetup {
    std::array<double, kChassisFields> values{};

    double operator[](ChassisField field) const { return values[static_cast<std::size_t>(field)]; }
    double& operator[](ChassisField field) { return values[static_cast<std::size_t>(field)]; }
    bool operator==(const ChassisSetup&) const = default;
};

/// Cold pressures (psi, as the setup sheet states them) of the front left, front right, rear left and rear right
/// tyres, and the camber of each axle (degrees)
struct TyreSetup {
    std::array<double, 4> pressures{};
    double frontCamber = 0.0;
    double rearCamber = 0.0;
    bool operator==(const TyreSetup&) const = default;
};
/// A tyre setup's values as a setup sheet numbers them
inline constexpr std::size_t kTyreSetupFields = 6;

/// The electronics' dials a setup sheet may set as the car leaves the garage (the web's `GarageTuner`)
enum class TunerDial : std::size_t {
    TractionLevel,
    TractionCutLevel,
    TractionSlipAngleLevel,
    AbsLevel,
    BrakeBiasPct,
    BrakeMigrationPct,
    DiffEntry,
    DiffMid,
    DiffExit,
    EngineMap,
    MotorDeployKw,
    RegenKw,
    /// A single-seater's way with its battery, from charging to attacking (energyOnDial). The web's files
    /// have its name where the others have numbers
    EnergyMode,
};
inline constexpr std::size_t kTunerDials = 13;
/// Those with numbers in the files: all before it
inline constexpr std::size_t kNumberDials = 12;
inline constexpr std::array<std::string_view, kTunerDials> kTunerDialNames{
    "tcLevel",           "tc2Level",  "tcSlipAngleLevel", "absLevel", "brakeBiasPct",
    "brakeMigrationPct", "diffEntry", "diffMid",          "diffExit", "engineMap",
    "motorDeployKw",     "regenKw",   "ersMode"};
/// Missing: not set
using GarageTuner = std::array<std::optional<double>, kTunerDials>;

/// One row of a setup sheet, as the web's sheet for the car has it
struct SetupRow {
    /// What it reads and writes
    enum class Kind {
        /// A chassis offset, shown as `base` + offset × `perUnit`
        Chassis,
        /// A bar on a 1–21 scale, 11 the car's own; 0 detached where `min` is 0
        AntiRollBar,
        /// Off (0) or on (1); `base` is the car's own way
        Blankets,
        /// A tyre setup value: its base is the car's own tyre setup
        Tyre,
        Tuner,
    };
    std::string id;
    std::string label;
    Kind kind = Kind::Chassis;
    /// In `ChassisSetup`, `TyreSetup` (pressures, then front and rear camber) or `GarageTuner`
    std::size_t field = 0;
    double min = 0.0;
    double max = 0.0;
    double step = 1.0;
    double base = 0.0;
    double perUnit = 1.0;
    bool toggle = false;
    /// More is the slider's left
    bool invert = false;
    // What raising and lowering it does
    std::string more;
    std::string less;
    /// What it shows at each value of its grid, from `min` by `step`, as the web's sheet writes it. Empty: the
    /// value as a number
    std::vector<std::string> texts;
};

struct SetupGroup {
    std::string id;
    std::string label;
    /// For little space
    std::string shortLabel;
    /// Choices the garage shows above the rows: compound, aeroPackage, assists, liveTyres
    std::vector<std::string> extras;
    std::vector<SetupRow> rows;
};

/// The garage's own tables for a car: a mod has its base car's
struct GarageData {
    // Starting fuel (kg)
    double leastFuel = 22.0;
    double usualFuel = 22.0;
    double mostFuel = 22.0;
    double fuelPerLitre = 0.74;
    /// The steering ratio that `ChassisField::SteerRatioDelta` adds to
    double steeringRatio = 14.0;
    /// Degrees of a wing click
    double frontWingClick = 0.0;
    double rearWingClick = 0.0;
    /// A TC or ABS level saved before the web's levels were put on one scale, by the old level 0–12 (a saved setup
    /// without `tcScale` or `absScale`). Missing: kept as it is
    std::optional<std::array<int, 13>> oldTractionLevels;
    std::optional<std::array<int, 13>> oldAbsLevels;
    /// The car raced with traction control, and with ABS. One it didn't race with can't be turned on without
    /// the driving aids
    bool racedTraction = false;
    bool racedAbs = false;
    /// The tyre a car on one compound has, by its name. Empty: it has a choice of compounds
    std::string onlyTyre;
    /// No choice of aero package
    bool oneAeroPackage = true;
    /// Empty: the car has no setup sheet
    std::vector<SetupGroup> sheet;
};

/// The ranges a car's tyre setup is kept in
struct TyreSetupLimits {
    // psi
    std::array<double, 2> pressure{15.0, 48.0};
    // Degrees
    std::array<double, 2> frontCamber{-5.0, 0.0};
    std::array<double, 2> rearCamber{-5.0, 0.0};
    /// The temperature (°C) at which the sheet states the cold pressures. Missing: the tyres' own.
    std::optional<double> pressureTemperature = std::nullopt;
};

} // namespace lcd
