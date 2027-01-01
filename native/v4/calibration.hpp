#pragma once

// V4's own values for some cars (upstream's `lc-ai/src/v4_calibration.rs` and `v4_underside.rs`), measured
// against real race stints where the car's shared data would be wrong for V4. A car is known by its id: a
// built-in car's model id, or a registered car's `carId`; a car with none, or one not listed, gets nothing.
// What each value is and where it comes from is in the Rust's own long notes, not repeated here.
//
// Left out: `AppliedCalibration` (only the Rust's coverage readout) and the fuel flows (the world's, 14.8)
#include "v4/belt.hpp"
#include "v4/car_config.hpp"
#include "v4/car_state.hpp"

#include <array>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace lcd::v4::calibration {

/// The physics model car `carId` runs (the BMW M4 GT3 is driven on the AMG's): every lookup goes through it
std::string_view physicsModel(std::string_view carId);

struct GripScale {
    double lateral = 1.0;
    double longitudinal = 1.0;
};

struct SlickPeak {
    double angleDeg = 0.0;
    double longStiffness = 0.0;
};

struct LoadCurve {
    double kneeN = 0.0;
    double exponent = 0.0;
};

struct TyreSize {
    double width = 0.0;
    double radius = 0.0;
    double rimRadius = 0.0;
    /// From its sidewall's marking: width (mm), aspect (%), rim (in)
    static TyreSize marked(double widthMm, double aspect, double rimIn);
};

struct RotatingInertia {
    double wheelFront = 0.0;
    double wheelRear = 0.0;
    std::optional<double> engine;
};

struct AeroKit {
    double clA = 0.0;
    double cdA = 0.0;
    double frontShare = 0.0;
};

struct GearRatios {
    std::vector<double> ratios;
    double finalDrive = 0.0;
    std::optional<double> reverse;
};

struct SolidRearAxle {
    std::optional<std::array<std::array<double, 3>, 8>> arms;
    double springBase = 0.0;
};

std::vector<std::pair<PhysicsTyreCompound, CureParams>> cureLaws(std::string_view carId);
std::optional<double> gtTyre(std::string_view carId);
std::optional<GripScale> gtTyreScale(std::string_view carId, PhysicsTyreCompound compound,
                                     std::array<double, 2> mu);
std::optional<std::array<SlickPeak, 2>> slickPeaks(std::string_view carId);
std::optional<std::array<double, 2>> gtCamberGrip(std::string_view carId);
std::optional<double> steerComplianceDegPerKn(std::string_view carId);
std::optional<std::array<double, 2>> coldPressurePsi(std::string_view carId);
std::optional<double> aeroYawGain(std::string_view carId);
std::optional<GripScale> gripScale(std::string_view carId);
std::optional<LoadCurve> tyreLoadCurve(std::string_view carId);
std::optional<double> brakeTorqueNm(std::string_view carId);
std::optional<DiscMaterial> brakeDiscMaterial(std::string_view carId);
std::optional<double> brakeDiscStartTempC(std::string_view carId);
std::optional<double> brakeFrontShare(std::string_view carId);
/// The friction along the tyre by load, front and rear: another car's, a class analogue's
std::optional<std::array<const LutPoints*, 2>> tyreDxCurve(std::string_view carId);
std::optional<std::array<double, 2>> relaxationLengthY(std::string_view carId);
std::optional<double> chassisMassKg(std::string_view carId);
std::optional<std::array<double, 2>> trackWidthsM(std::string_view carId);
std::optional<double> wheelbaseM(std::string_view carId);
std::optional<std::array<double, 2>> unsprungMassKg(std::string_view carId);
std::optional<std::array<double, 3>> bodyBoxM(std::string_view carId);
std::optional<std::array<double, 3>> wholeCarInertiaKgM2(std::string_view carId);
std::optional<DirtyAirV4> dirtyAir(std::string_view carId);
bool inertersBanned(std::string_view carId);
std::optional<std::array<double, 2>> diffShare(std::string_view carId);
std::optional<std::array<double, 2>> diffCoastPreload(std::string_view carId);
std::optional<double> engineSizeL(std::string_view carId);
std::optional<double> upshiftClutchNm(std::string_view carId);
std::optional<std::array<double, 2>> upshiftClutchS(std::string_view carId);
std::optional<double> upshiftRampS(std::string_view carId);
std::optional<double> fuelTankAheadM(std::string_view carId);
MassFigures massFigures(std::string_view carId);
std::optional<double> dragScale(std::string_view carId);
std::optional<double> liftScale(std::string_view carId);
std::optional<double> powerScale(std::string_view carId);
std::optional<LutPoints> torqueAnchors(std::string_view carId);
std::optional<BrakeDiscGeometry> discGeometry(std::string_view carId);
std::optional<GearRatios> gearRatios(std::string_view carId);
std::optional<double> coastScale(std::string_view carId);
std::optional<double> redlineRpm(std::string_view carId);
std::optional<double> upshiftRpm(std::string_view carId);
std::optional<LutPoints> throttleMap(std::string_view carId);
bool crankTorqueData(std::string_view carId);
std::optional<std::array<TyreSize, 2>> tyreSize(std::string_view carId);
std::optional<RotatingInertia> rotatingInertia(std::string_view carId);
std::optional<std::array<double, 2>> tyreMassKg(std::string_view carId);
TyreConstruction tyreConstruction(std::string_view carId);
std::optional<AeroKit> aeroKit(std::string_view carId);
std::optional<double> aiPlanShare(std::string_view carId);
std::optional<std::array<double, 2>> staticToeDeg(std::string_view carId);
std::optional<std::array<double, 2>> rideOffsetM(std::string_view carId);
std::optional<std::array<std::array<double, 3>, 8>> frontHardpoints(std::string_view carId);
std::optional<std::array<double, 2>> camberTrimDeg(std::string_view carId);
std::optional<std::array<std::array<double, 3>, 8>> rearHardpoints(std::string_view carId);
std::optional<SolidRearAxle> solidRearAxle(std::string_view carId);
bool tsParity(std::string_view carId);
/// Where its splitter, sills and tail meet the road: by the car's own id, not its physics model's
std::optional<V4Underside> underside(std::string_view carId);

/// Onto a car's data before the garage and the car are built on it
void applyTrackWidths(std::string_view carId, CarPhysicsConfig& config);
void applyWheelbase(std::string_view carId, CarPhysicsConfig& config);
void applyHardpoints(std::string_view carId, CarPhysicsConfig& config);
void applyMass(std::string_view carId, CarPhysicsConfig& config);
void applyGripAndBrakes(std::string_view carId, CarPhysicsConfig& config);

} // namespace lcd::v4::calibration
