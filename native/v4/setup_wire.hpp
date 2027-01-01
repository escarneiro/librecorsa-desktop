#pragma once

// A car's garage setup as the web sends it (upstream's `setup_wire.rs`, the TS's `setup-wire.ts`): the 61
// changes of `ChassisSetup`, each held to its range and step as the TS rounds them, and the `LCS4` wire of
// 260 bytes they travel in
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace lcd::v4 {

inline constexpr std::uint32_t kSetupWireMagic = 0x3453'434c;
inline constexpr std::uint16_t kSetupWireVersion = 1;
inline constexpr std::size_t kSetupWireHeaderBytes = 16;
inline constexpr std::size_t kSetupWireFieldCount = 61;
inline constexpr std::size_t kSetupWireBytes = kSetupWireHeaderBytes + kSetupWireFieldCount * 4;
/// An anti-roll bar's change that takes it off altogether
inline constexpr double kArbDetachedPct = -100.0;

/// What a setup's changes are from the car's own: percentages, millimetres, degrees and clicks, 0 the car as
/// it comes
struct ChassisSetup {
    double frontWingClicks = 0.0;
    double rearWingClicks = 0.0;
    double rideHeightFrontMm = 0.0;
    double rideHeightRearMm = 0.0;
    double springFrontPct = 0.0;
    double springRearPct = 0.0;
    double arbFrontPct = 0.0;
    double arbRearPct = 0.0;
    double bumpFrontPct = 0.0;
    double bumpRearPct = 0.0;
    double fastBumpFrontPct = 0.0;
    double fastBumpRearPct = 0.0;
    double reboundFrontPct = 0.0;
    double reboundRearPct = 0.0;
    double fastReboundFrontPct = 0.0;
    double fastReboundRearPct = 0.0;
    double toeFrontDeg = 0.0;
    double toeRearDeg = 0.0;
    double brakePowerPct = 0.0;
    double engineBrakingPct = 0.0;
    double steerRatioDelta = 0.0;
    double bumpStopRateFrontPct = 0.0;
    double bumpStopRateRearPct = 0.0;
    double bumpStopRangeFrontMm = 0.0;
    double bumpStopRangeRearMm = 0.0;
    double diffPreloadNm = 0.0;
    double brakeDuctFront = 0.0;
    double brakeDuctRear = 0.0;
    double fuelDeltaKg = 0.0;
    double heaveSpringFrontPct = 0.0;
    double heaveSpringRearPct = 0.0;
    double heavePackerFrontMm = 0.0;
    double heavePackerRearMm = 0.0;
    double cornerPackerFrontMm = 0.0;
    double cornerPackerRearMm = 0.0;
    double heaveBumpFrontPct = 0.0;
    double heaveBumpRearPct = 0.0;
    double heaveFastBumpFrontPct = 0.0;
    double heaveFastBumpRearPct = 0.0;
    double heaveReboundFrontPct = 0.0;
    double heaveReboundRearPct = 0.0;
    double heaveFastReboundFrontPct = 0.0;
    double heaveFastReboundRearPct = 0.0;
    double radiatorTapeSteps = 0.0;
    double gearRatioSet = 0.0;
    double tyreBlankets = 0.0;
    double casterFrontDeg = 0.0;
    double diffPowerPct = 0.0;
    double diffCoastPct = 0.0;
    double finalDrivePct = 0.0;
    double turboBoostPct = 0.0;
    double awdCentreLockPct = 0.0;
    double chassisTorsionPct = 0.0;
    double trackWidthFrontMm = 0.0;
    double trackWidthRearMm = 0.0;
    double heaveInerterFrontPct = 0.0;
    double heaveInerterRearPct = 0.0;
    double damperKneeFrontPct = 0.0;
    double damperKneeRearPct = 0.0;
    double diffRampPowerDeg = 0.0;
    double diffRampCoastDeg = 0.0;

    std::array<double, kSetupWireFieldCount> toArray() const;
    static ChassisSetup fromArray(const std::array<double, kSetupWireFieldCount>& v);
    friend bool operator==(const ChassisSetup&, const ChassisSetup&) = default;
};

struct SetupRange {
    double min = 0.0;
    double max = 0.0;
    double step = 0.0;
};

/// The fields' names on the wire, in its order
extern const std::array<const char*, kSetupWireFieldCount> kSetupWireFields;
extern const std::array<SetupRange, kSetupWireFieldCount> kChassisLimits;
/// FNV-1a over the names joined by commas: another order is another wire
std::uint32_t setupWireFieldsHash();

/// JS's `Math.round`: halves up
double jsRound(double y);
/// `Number(x.toFixed(3))`: ties away from 0 on the number's exact value, not its product's rounding
double jsToFixed3(double x);
/// Field `index` held to its range and step and rounded to 3 decimals as the TS's `toFixed(3)`; not finite, 0
double clampField(std::size_t index, double v);
ChassisSetup clampChassisSetup(const ChassisSetup& setup);

/// The setup, clamped, as its wire; false when `out` is short
bool encodeChassisSetupWire(const ChassisSetup& setup, std::span<std::uint8_t> out);
/// A wire's setup, clamped; an error's words in `error` and nothing when it isn't one
std::optional<ChassisSetup> decodeChassisSetupWire(std::span<const std::uint8_t> bytes,
                                                   std::string* error = nullptr);

} // namespace lcd::v4
