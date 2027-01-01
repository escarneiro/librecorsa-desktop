#pragma once

#include "v4/car_config.hpp"
#include "v4/physical_constants.hpp"

#include <array>

/// lc-sim's small tyre laws that the V4 car calls (upstream revision 10): `tyre_pressure.rs`,
/// `brush_tyre.rs`, `tyre_aux.rs`, `tyre_flash_thermal.rs`, each the TS's to the bit but for the exact
/// transcendental functions
namespace lcd::v4 {

// tyre_pressure.rs
constexpr double kAtmosphericPressurePsi = 14.6959;
double tyreGaugePressureAtTemperature(double psi, double fromC, double toC);
double tyreGaugePressureOfGas(double coldPsi, double fromTempC, double gasC, double stretchPerPsi);
double tyreColdPressureForGas(double hotPsi, double coldTempC, double gasC, double stretchPerPsi);

// brush_tyre.rs: the brush curve's peak, forces and relaxation (the V3 car's and the V4 one's tables)
struct BrushTyre {
    double tanPeak0 = 0.0;
    double tanPeakPerRefLoad = 0.0;
    double peakLoadRefN = 0.0;
    double peakPressureGain = 0.0;
    double longStiffnessMult = 0.0;
    double exponent = 0.0;
    double fullness = 0.0;
    double falloffLevel = 0.0;
    double falloffSpeed = 0.0;
    double speedSensitivity = 0.0;
    double relaxationLength = 0.0;

    double forcePeakShare() const { return (1.0 + fullness) / (1.0 + 3.0 * fullness); }
    bool operator==(const BrushTyre&) const = default;
};
struct BrushForces {
    double fx = 0.0;
    double fy = 0.0;
    double slipNorm = 0.0;
};
BrushTyre createBrushTyre(const TyresModelData& model, double tanPeakAngle, double fz0);
double brushPeakSlipTan(const BrushTyre& t, double fz, double grip, double pressureRatio);
double brushCurve(const BrushTyre& t, double slip, double peak);
double brushSlipStiffness(const BrushTyre& t, double peak);
void brushForces(const BrushTyre& t, double kappa, double tanAlpha, double peak, BrushForces& out);
double brushRelaxationLength(const BrushTyre& t, double fz, double slipNorm);
double brushSpeedGrip(const BrushTyre& t, double slideMs, double slipNorm);

// tyre_aux.rs
constexpr double kTyreCentrifugalRadiusK = 8.6e-6;
constexpr double kTyreCentrifugalMaxM = 0.0045;
constexpr double kDirtPickupGrassPerM = 0.009;
constexpr double kDirtPickupGravelPerM = 0.0135;
constexpr double kDirtPickupRunoffPerM = 0.003;
constexpr double kDirtCleanPerM = 1.0 / 350.0;
double wearGripMultiplier(double wear);
double tyreCentrifugalGrowthM(double omegaRadS);
double flatSpotVibrationNm(double severity, double wheelAngleRad, double omegaRadS, double fz, double fz0);
enum class DirtSurface { Grass, Gravel, Runoff, Clean };
DirtSurface dirtSurfaceOf(std::string_view name);
double pickupPerM(DirtSurface s);
double advanceTreadDirt(double level, DirtSurface surface, double rollSpeedMs, double dt, double marbleLevel);

// tyre_flash_thermal.rs
constexpr double kFlashHeatCapacityJK = 300.0;
double dryOverheatSensitivityForCompound(const TyresCompoundData& td);
/// Steps the bands' flash temperatures; gives their load-weighted mean
double stepBandFlashTemps(std::array<double, 3>& bandFlashC, const std::array<double, 3>& bandLoadShares,
                          double fricInW, double combinedSlip, double speedMs, double wetness,
                          double thermalSize, double dt);
double evaluateDryOverheatGrip(const std::array<double, 3>& bandTempsC,
                               const std::array<double, 3>& bandFlashC,
                               const std::array<double, 3>& bandCarcassTempsC,
                               const std::array<double, 3>& bandLoadShares, double hotWindowC,
                               double sensitivity);

} // namespace lcd::v4
