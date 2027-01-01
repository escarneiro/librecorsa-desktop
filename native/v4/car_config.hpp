#pragma once

// Made by native/tools/v4-config-gen.py from upstream's lc-sim/src/config (revision 10): do not edit by hand

#include <nlohmann/json_fwd.hpp>

#include <array>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// A car's physics as physics V4 reads it (upstream's `CarPhysicsConfig`, the TS's), field for field: an
/// optional field is a `std::optional`, a string union an enum, `LutPoints` a list of `[x, y]`. Member names
/// are the Rust's in camelCase.
namespace lcd::v4 {

using LutPoints = std::vector<std::array<double, 2>>;

enum class DrivenAxle { Front, Rear };
/// The name the TS uses
std::string_view nameOf(DrivenAxle v);
enum class PhysicsTyreCompound {
    F1SuperSoft,
    F1Soft,
    F1Medium,
    F1Hard,
    F1Intermediate,
    F1Wet,
    Gt3Soft,
    Gt3Medium,
    Gt3Hard,
    Gt3Intermediate,
    Gt3Wet,
    ProtoSoft,
    ProtoMedium,
    ProtoHard,
    ProtoIntermediate,
    ProtoWet,
    RoadStreet,
    KartSlick
};
/// The name the TS uses
std::string_view nameOf(PhysicsTyreCompound v);
enum class CompoundSlot { Supersoft, Soft, Medium, Hard, Intermediate, Wet };
/// The name the TS uses
std::string_view nameOf(CompoundSlot v);
enum class DiscMaterial { CarbonCeramic, EnduranceCarbon, EnduranceSteel };
/// The name the TS uses
std::string_view nameOf(DiscMaterial v);
enum class SuspensionType {
    DoubleWishbone,
    DoubleWishboneCoilover,
    Strut,
    Axle,
    Multilink,
    MultilinkNew,
    StrutMultilink
};
/// The name the TS uses
std::string_view nameOf(SuspensionType v);
enum class Actuation { PullRod, PushRod };
/// The name the TS uses
std::string_view nameOf(Actuation v);
enum class ErsRegulations { Rules2026, Rules2025 };
/// The name the TS uses
std::string_view nameOf(ErsRegulations v);
enum class ErsRunUp { Idle, Fill };
/// The name the TS uses
std::string_view nameOf(ErsRunUp v);
enum class PerformanceModeName { Psh, Rac, Bal, Lic, Chr };
/// The name the TS uses
std::string_view nameOf(PerformanceModeName v);
enum class GearPattern { Motorcycle };
/// The name the TS uses
std::string_view nameOf(GearPattern v);
enum class DifferentialType { LsdRamp };
/// The name the TS uses
std::string_view nameOf(DifferentialType v);
enum class DeliveryInput {
    Throttle,
    Brake,
    Gear,
    SpeedKmh,
    Rpm,
    SlipRatioMax,
    SlipRatioAvg,
    LatG,
    Steer,
    Oversteer,
    FrontSlipAngleMax,
    FrontSlipAngleAvg,
    RearSlipAngleMax,
    RearSlipAngleAvg,
    RearSpeedRatio,
    None
};
/// The name the TS uses
std::string_view nameOf(DeliveryInput v);
enum class DeliveryCombine { Add, Mult };
/// The name the TS uses
std::string_view nameOf(DeliveryCombine v);
enum class WingName { FrontWing, VenturiFloor, RearWing };
/// The name the TS uses
std::string_view nameOf(WingName v);
enum class HeightRef { Front, Rear, Mean };
/// The name the TS uses
std::string_view nameOf(HeightRef v);
enum class TyreCurve { Magic, Brush };
/// The name the TS uses
std::string_view nameOf(TyreCurve v);
enum class TyreShortName { Ss, S, M, H, I, W };
/// The name the TS uses
std::string_view nameOf(TyreShortName v);

struct CompoundSlots {
    PhysicsTyreCompound soft{};
    PhysicsTyreCompound medium{};
    PhysicsTyreCompound hard{};
    PhysicsTyreCompound intermediate{};
    PhysicsTyreCompound wet{};
    std::optional<PhysicsTyreCompound> supersoft;
};

struct GearSet {
    std::string label;
    std::vector<double> ratios;
    double reverse{};
    double finalDrive{};
};

struct AeroCoolingCouplingData {
    double brakeDuctFrontCdAPerStep{};
    double brakeDuctFrontClAPerStep{};
    double brakeDuctRearCdAPerStep{};
    double brakeDuctRearClAPerStep{};
    double radiatorCdAPerStep{};
    double radiatorClAPerStep{};
};

struct ActiveAero {
    double dClAFront{};
    double dClARear{};
    double dCdA{};
};

struct AeroRideHeightMap {
    double clA{};
    double cdA{};
    double frontPickupY{};
    double rearPickupY{};
    std::vector<double> rearRh;
    std::vector<double> frontRh;
    std::vector<std::vector<double>> cl;
    std::vector<std::vector<double>> cd;
    std::vector<std::vector<double>> balance;
    LutPoints rollCl;
    LutPoints rollCd;
    LutPoints rollBalance;
    LutPoints yawCl;
    LutPoints yawCd;
    LutPoints yawBalance;
    double frontDelayS{};
    double rearDelayS{};
    double dragDelayS{};
    ActiveAero activeAero;
};

struct AeroWakeCarSensitivity {
    double damageDragMult{};
    double frontLiftWakeMult{};
    double diffuserDraftLiftMult{};
};

struct ExponentialPlankData {
    double kLinearNm{};
    double kExpNm{};
    double betaPerM{};
    double dampNsPerM{};
    double frictionMu{};
    double initialWearMarginMm{};
    double wearMmPerMj{};
};

struct Plank {
    double y{};
    double frontZ{};
    double rearZ{};
};

struct PlankOutlinePoint {
    double x{};
    double z{};
    bool skid{};
};

struct PlankOutlineData {
    double y{};
    std::vector<PlankOutlinePoint> points;
};

struct WingDrs {
    double clMult{};
    double cdMult{};
};

struct WingData {
    WingName name{};
    double area{};
    double positionZ{};
    double angleDeg{};
    HeightRef heightRef{};
    LutPoints lutAoaCl;
    LutPoints lutAoaCd;
    LutPoints lutGhClMult;
    LutPoints lutGhCdMult;
    std::optional<WingDrs> drs;
    std::optional<LutPoints> lutYawClMult;
    std::optional<LutPoints> lutYawCdMult;
    std::optional<double> dragY;
};

struct AeroData {
    double frontLift{};
    double rearLift{};
    double drag{};
    std::optional<double> dragCentreY;
    std::vector<WingData> wings;
    std::optional<bool> liftNormalToAir;
    double frontTargetHeight{};
    double rearTargetHeight{};
    double floorOffsetY{};
    std::optional<Plank> plank;
    std::optional<ExponentialPlankData> plankPhysics;
    std::optional<PlankOutlineData> plankOutline;
    std::optional<AeroCoolingCouplingData> cooling;
    std::optional<AeroWakeCarSensitivity> wakeSensitivity;
    std::optional<double> towDragMult;
    double drsTransitionS{};
    double drsCloseThrottle{};
    double airDensity{};
    std::optional<AeroRideHeightMap> rhMap;
    std::optional<double> sideForceSlopeArea;
    std::optional<double> sideForcePosZ;
};

struct AwdCentre {
    double rampNmPerRadS{};
    double maxTorqueNm{};
    std::optional<LutPoints> maxTorqueByGear;
    std::optional<double> overrunTorqueNm;
};

struct DifferentialSettingsUnits {
    double power{};
    double coast{};
    double preload{};
    double frictionFaces{};
    double powerRampDeg{};
    double coastRampDeg{};
};

struct AwdData {
    AwdCentre centre;
    DifferentialSettingsUnits secondaryDiff;
};

struct BrakeDiscSize {
    double diameterMm{};
    double thicknessMm{};
    bool vented{};
    std::optional<double> duct;
};

struct BrakeDiscGeometry {
    BrakeDiscSize front;
    BrakeDiscSize rear;
};

struct BrakeMigration {
    double amount{};
    double rampStart{};
    std::optional<double> exponent;
};

struct DiscThickness {
    double front{};
    double rear{};
};

struct BrakesData {
    double maxTorqueNm{};
    std::optional<bool> brakeByWire;
    double frontBias{};
    std::optional<double> handbrakeTorqueNm;
    double ebbStep{};
    std::optional<DiscMaterial> discMaterial;
    std::optional<LutPoints> padMuCurve;
    std::optional<double> discStartTempC;
    std::optional<double> garageDiscTempC;
    std::optional<DiscThickness> discThicknessMm;
    std::optional<double> rearDuctShare;
    std::optional<double> ductShare;
    std::optional<BrakeDiscGeometry> discGeometry;
    std::optional<BrakeMigration> migration;
};

struct ChassisInertia {
    double pitch{};
    double roll{};
    double yaw{};
};

struct ChassisTorsionData {
    double torsionalStiffnessNmPerDeg{};
    double torsionalDampingNmsPerDeg{};
    std::optional<double> frontRollInertiaShare;
    std::optional<double> maxTwistDeg;
};

struct FuelTank {
    double y{};
    double z{};
};

struct PowerSteeringData {
    double steeringRatio{};
    double deadbandNm{};
    double rampNm{};
    double maxRatio{};
    std::optional<std::array<double, 2>> speedFadeMs;
};

struct ChassisData {
    double totalMassKg{};
    double frontWeightFraction{};
    double wheelbase{};
    double trackWidthFront{};
    double trackWidthRear{};
    double cgHeight{};
    ChassisInertia inertia;
    double unsprungMassFront{};
    double unsprungMassRear{};
    std::optional<FuelTank> fuelTank;
    double wheelInertiaFront{};
    double wheelInertiaRear{};
    double maxRoadWheelDeg{};
    std::optional<double> ffbMechanicalTrailM;
    std::optional<double> ffbReferenceNm;
    std::optional<double> steerComplianceDegPerKn;
    std::optional<PowerSteeringData> powerSteering;
    std::optional<std::vector<std::array<double, 2>>> bodyPlan;
    std::optional<ChassisTorsionData> chassisTorsion;
    std::optional<bool> unsprungInertiaAtHubs;
};

struct ClutchData {
    double maxTorqueNm{};
    double biteRpm{};
    double lockRpm{};
    std::optional<double> launchRpm;
    std::optional<bool> antiStall;
};

struct BrakeLockStage {
    double torqueNm{};
    double deadZone{};
    double fullSpin{};
};

struct BrakeLock {
    BrakeLockStage power;
    BrakeLockStage coast;
};

struct Halfshaft {
    double stiffnessNmPerRad{};
    double dampingNmsPerRad{};
};

struct DifferentialData {
    DifferentialType kind{};
    DifferentialSettingsUnits settings;
    std::optional<Halfshaft> halfshaft;
    std::optional<BrakeLock> brakeLock;
    std::optional<double> coastBraking;
    std::optional<bool> threePhase;
    std::optional<double> diffEntryLevel;
    std::optional<double> diffMidLevel;
    std::optional<double> diffExitLevel;
    std::optional<double> hiSpdSwitchKmh;
};

struct EAxleBattery {
    double dischargeS{};
    std::optional<double> engineChargeW;
};

struct EAxleData {
    LutPoints torqueLut;
    std::optional<EAxleBattery> battery;
    std::optional<double> vectoring;
};

struct ElectricDriveAccounting {
    double crankDischargeS{};
    std::optional<double> axleDischargeS;
    double chargePerJ{};
    std::optional<double> recovery;
    std::optional<double> brakeRearCorrectionNm;
    std::optional<double> heatChargePerS;
    std::optional<bool> buttonOverride;
    std::optional<bool> brakeChargeOnly;
    std::optional<bool> aiButton;
};

struct DeliveryStage {
    DeliveryInput input{};
    DeliveryCombine combine{};
    LutPoints lut;
    double min{};
    double max{};
    std::optional<double> filterS;
};

struct ElectricDriveMode {
    std::string name;
    std::optional<std::vector<DeliveryStage>> crank;
    std::optional<std::vector<DeliveryStage>> axle;
    std::optional<double> engineChargeW;
    std::optional<double> holdCharge;
};

struct ElectricDriveData {
    std::vector<ElectricDriveMode> modes;
    double defaultMode{};
    std::optional<double> deployPerLapJ;
    std::optional<bool> electricOnly;
    std::optional<double> regenMaxG;
    std::optional<ElectricDriveAccounting> accounting;
};

struct EnduranceHybridDialsData {
    std::vector<double> deployStepsKw;
    double defaultDeployIndex{};
    std::vector<double> regenStepsKw;
    double defaultRegenIndex{};
    double minDeploySpeedKmh{};
    std::optional<double> socTarget;
};

struct OutputPowerCap {
    LutPoints curve;
    std::optional<LutPoints> vsSpeedKmh;
};

struct TorqueResponse {
    double rise{};
    double fall{};
};

struct AntiLag {
    double boost{};
    double belowPlate{};
    double minRpm{};
};

struct TurboData {
    double maxBoost{};
    double referenceRpm{};
    double gamma{};
    double spoolUpS{};
    double spoolRefRpm{};
    double spoolDownS{};
    double displayMaxBoostBar{};
    std::optional<bool> throttleInBoostLaw;
    std::optional<LutPoints> gasCurve;
    std::optional<AntiLag> antiLag;
};

struct EngineData {
    LutPoints powerCurve;
    LutPoints coastCurve;
    LutPoints throttleResponseCurve;
    std::optional<TorqueResponse> torqueResponseS;
    std::optional<bool> wetPedalMap;
    std::optional<TurboData> turbo;
    std::optional<std::vector<TurboData>> extraTurbos;
    std::optional<OutputPowerCap> outputPowerCap;
    std::optional<double> ramAirGainPerKpa;
    std::optional<LutPoints> torqueByGear;
    double idleRpm{};
    double inertia{};
    double limiterCutS{};
    std::optional<double> airDensitySensitivity;
};

struct LiftHarvestEveryGear {
    double maxAxleTorqueNm{};
};

struct MguDemandFilter {
    double maxHz{};
    double belowKmh{};
};

struct MguHData {
    double maxHarvestW{};
    LutPoints harvestCurve;
    double motorMaxW{};
    double spoolUpS{};
    double liftFloorBoostFraction{};
};

struct PitLaneElectric {
    double cruiseKmh{};
    double cruiseS{};
    double maxKmh{};
    double minSoc{};
};

struct ErsData {
    LutPoints torqueLut;
    LutPoints coastLut;
    double ersMaxDeploy{};
    double maxHarvestW{};
    double ersMaxCharge{};
    double deployPerLapJ{};
    double harvestPerLapJ{};
    double deployEfficiency{};
    double harvestEfficiency{};
    double liftThrottle{};
    double topGearLiftHarvestW{};
    std::optional<LiftHarvestEveryGear> liftHarvestEveryGear;
    std::optional<LutPoints> deployVsGear;
    std::optional<ErsRegulations> regulations;
    std::optional<ErsRunUp> runUp;
    std::optional<MguHData> mguH;
    std::optional<double> standingStartLockoutKmh;
    std::optional<MguDemandFilter> mguDemandFilter;
    std::optional<PitLaneElectric> pitLaneElectric;
};

struct DownshiftBlip {
    double level{};
    double riseS{};
};

struct Downshift {
    double neutralS{};
    double clutchReleaseS{};
    double clutchHomeS{};
    std::optional<DownshiftBlip> blip;
    std::optional<double> overRevRpm;
};

struct GearShiftPoints {
    double redlineRpm{};
    double upshiftRpm{};
    double downshiftRpm{};
    std::optional<double> brakeDownshiftRpm;
    std::optional<bool> spinUpshift;
};

struct UpshiftClutch {
    double releaseS{};
    double homeS{};
};

struct GearBoxData {
    std::vector<double> ratios;
    double reverse{};
    double finalDrive{};
    double shiftTimeS{};
    std::optional<double> downshiftTimeS;
    double shiftTorqueFraction{};
    std::optional<double> upshiftCutS;
    std::optional<double> upshiftNeutralS;
    std::optional<UpshiftClutch> upshiftClutch;
    std::optional<bool> upshiftCutLift;
    std::optional<Downshift> downshift;
    std::optional<GearPattern> pattern;
    double efficiency{};
    GearShiftPoints gears;
};

struct EnergyManagementData {
    LutPoints deployAboveSPerMj;
    LutPoints superclipBelowSPerMj;
};

struct PerformanceModeData {
    PerformanceModeName performanceModeName{};
    double deployFraction{};
    LutPoints deployVsSpeed;
    double socFloor{};
    double brakeHarvestScale{};
    double liftHarvestScale{};
    double topGearClipHarvestW{};
    double partThrottleHarvestW{};
    std::optional<EnergyManagementData> energyManagement;
    double coastTorqueScale{};
    double ebbOffset{};
};

struct PerformanceModes {
    PerformanceModeData psh;
    PerformanceModeData rac;
    PerformanceModeData bal;
    PerformanceModeData lic;
    PerformanceModeData chr;
    const PerformanceModeData& get(PerformanceModeName m) const {
        switch (m) {
        case PerformanceModeName::Psh:
            return psh;
        case PerformanceModeName::Rac:
            return rac;
        case PerformanceModeName::Bal:
            return bal;
        case PerformanceModeName::Lic:
            return lic;
        case PerformanceModeName::Chr:
            return chr;
        }
        return rac;
    }
};

struct HardStop {
    double range{};
    double rate{};
};

struct BumpStopSettingsUnits {
    double range{};
    double rate{};
    double progression{};
    std::optional<HardStop> hardStop;
    std::optional<double> packerGap;
    std::optional<double> damper;
    std::optional<double> risingDamper;
    std::optional<double> reboundElasticShare;
    std::optional<double> reboundDamperShare;
};

struct HeaveSpringData {
    double rate{};
    double gap{};
    double packerGap{};
    double packerRate{};
    std::optional<double> progressiveRate;
};

struct SuspensionSettingUnits {
    double wheelRate{};
    double helperRate{};
    double helperRange{};
    std::optional<double> progressiveRate;
};

struct AxleSuspensionData {
    SuspensionType kind{};
    Actuation actuation{};
    double staticCamber{};
    double camberGainKinematic{};
    SuspensionSettingUnits springs;
    HeaveSpringData heave;
    BumpStopSettingsUnits bumpStop;
    double droopTravel{};
    double rollCentreHeight{};
    double arb{};
    std::optional<bool> allowNoArb;
    std::optional<double> rockerProgressivityPerM;
    std::optional<bool> steerJacking;
    std::optional<std::vector<std::array<double, 3>>> hardpoints;
    std::optional<double> camberComplianceDegPerKn;
    std::optional<double> latToeComplianceDegPerKn;
    std::optional<double> longToeComplianceDegPerKn;
};

struct DamperSettingsUnits {
    double slowBump{};
    double fastBump{};
    double slowRebound{};
    double fastRebound{};
};

struct DamperControllerData {
    DamperSettingsUnits base;
    DamperSettingsUnits heave;
    DamperSettingsUnits roll;
    DamperSettingsUnits pitch;
    double fastThresholdMs{};
    std::optional<double> fastReboundThresholdMs;
    std::optional<double> heaveFastThresholdMs;
    std::optional<double> heaveFastReboundThresholdMs;
};

struct DampersController {
    DamperControllerData front;
    DamperControllerData rear;
};

struct SuspensionsData {
    AxleSuspensionData front;
    AxleSuspensionData rear;
    DampersController dampersController;
};

struct TyreWear {
    LutPoints curve;
    std::optional<bool> loadScaled;
    std::optional<double> loadRefN;
};

struct TyresCamberDataPartial {
    std::optional<double> camberGain;
    std::optional<double> contactCamberC1;
    std::optional<double> contactCamberC2;
    std::optional<double> dcamber0;
    std::optional<double> dcamber1;
    std::optional<LutPoints> dcamberLut;
    std::optional<double> dcamber0X;
    std::optional<double> dcamber1X;
};

struct TyresModelDataPartial {
    std::optional<double> dy0;
    std::optional<double> dx0;
    std::optional<double> lsExpY;
    std::optional<double> lsExpX;
    std::optional<double> fz0;
    std::optional<double> frictionLimitAngle;
    std::optional<double> pKy2;
    std::optional<double> slipRatioLimit;
    std::optional<bool> newCombined;
    std::optional<double> fxShiftSa;
    std::optional<double> fxScaleSa;
    std::optional<double> fyShiftSr;
    std::optional<double> fyScaleSr;
    std::optional<bool> useSlipFalloff;
    std::optional<double> falloffLevel;
    std::optional<double> falloffSlope;
    std::optional<double> relaxationLengthX;
    std::optional<double> relaxationLengthY;
    std::optional<double> rollingResistance;
    std::optional<double> rollingResistanceSpeedSq;
    std::optional<double> rollingResistanceSlipGain;
    std::optional<double> rollingResistanceSlipMax;
    std::optional<double> verticalDamping;
    std::optional<double> trailShare;
    std::optional<LutPoints> dyCurve;
    std::optional<LutPoints> dxCurve;
    std::optional<TyreCurve> curve;
    std::optional<double> curveFullness;
    std::optional<double> peakSlipLoadGain;
    std::optional<double> peakSlipLoadRefN;
    std::optional<double> peakSlipPressureGain;
    std::optional<double> combinedExponent;
    std::optional<double> longStiffnessMult;
    std::optional<double> speedSensitivity;
    std::optional<double> brakeDxMod;
};

struct TyresPressureDataPartial {
    std::optional<double> optimalPsi;
    std::optional<double> setPsi;
    std::optional<LutPoints> pressureSpringCurve;
    std::optional<double> pressureRollingGain;
    std::optional<double> pressureGripSensitivity;
    std::optional<double> pressureGripLossPerPsi;
    std::optional<double> coldRefC;
    std::optional<double> blanketC;
};

struct PressureHeat {
    double slipGain{};
    double crownGain{};
};

struct RimGasCavityThermalDataPartial {
    std::optional<double> rimHeatCapacityJk;
    std::optional<double> rimBrakeOverlapAreaM2;
    std::optional<double> discToRimEmissivity;
    std::optional<std::array<double, 2>> discToRimConvectionWk;
    std::optional<std::array<double, 2>> rimToAmbientConvectionWk;
    std::optional<double> rimToGasConductanceWk;
    std::optional<double> carcassToGasConductanceWk;
    std::optional<double> gasHeatCapacityJk;
    std::optional<double> carcassVolumeStretchPerPsi;
};

struct TreadData {
    double grainGain{};
    double grainGamma{};
    double blisterGain{};
    double blisterGamma{};
    std::optional<bool> wearOffWithSlip;
};

struct TyresThermalPatchDataPartial {
    std::optional<LutPoints> thermalPerformanceCurve;
    std::optional<LutPoints> v4ThermalPerformanceCurve;
    std::optional<std::array<double, 2>> optimalTempC;
    std::optional<double> surfaceHeatCapacity;
    std::optional<double> coreHeatCapacity;
    std::optional<double> slipHeatShare;
    std::optional<double> hysteresis;
    std::optional<double> surfaceToCore;
    std::optional<std::vector<double>> surfaceCooling;
    std::optional<std::array<double, 2>> coreCooling;
    std::optional<bool> slipHeatAtPeak;
    std::optional<double> surfaceHysteresis;
    std::optional<double> roadConductance;
    std::optional<double> stripCamberShift;
    std::optional<double> thermalVerticalK;
    std::optional<double> thermalVerticalRefC;
    std::optional<TreadData> tread;
    std::optional<PressureHeat> pressureHeat;
    std::optional<double> subsurfaceHeatCapacity;
    std::optional<double> surfaceToSubsurfaceTransfer;
    std::optional<double> subsurfaceToCoreTransfer;
    std::optional<double> frictionHeatToSubsurface;
    std::optional<double> rollingHeatToSubsurface;
    std::optional<double> dryOverheatSensitivity;
    std::optional<RimGasCavityThermalDataPartial> rimGas;
    std::optional<double> heatHistoryLoss;
};

struct RearOverride {
    std::optional<TyresModelDataPartial> modelData;
    std::optional<TyresCamberDataPartial> camberData;
    std::optional<TyresPressureDataPartial> pressureData;
    std::optional<TyresThermalPatchDataPartial> thermalData;
    std::optional<TyreWear> wear;
};

struct TyreGeometry {
    double width{};
    double radius{};
    double rimRadius{};
    double verticalRateScale{};
    std::optional<double> radiusGrowthPerRadS;
};

struct TyresCamberData {
    double camberGain{};
    double contactCamberC1{};
    double contactCamberC2{};
    double dcamber0{};
    double dcamber1{};
    std::optional<LutPoints> dcamberLut;
    double dcamber0X{};
    double dcamber1X{};
};

struct TyresModelData {
    double dy0{};
    double dx0{};
    double lsExpY{};
    double lsExpX{};
    double fz0{};
    std::optional<double> frictionLimitAngle;
    double pKy2{};
    double slipRatioLimit{};
    bool newCombined{};
    double fxShiftSa{};
    double fxScaleSa{};
    double fyShiftSr{};
    double fyScaleSr{};
    bool useSlipFalloff{};
    double falloffLevel{};
    double falloffSlope{};
    double relaxationLengthX{};
    double relaxationLengthY{};
    double rollingResistance{};
    std::optional<double> rollingResistanceSpeedSq;
    std::optional<double> rollingResistanceSlipGain;
    std::optional<double> rollingResistanceSlipMax;
    double verticalDamping{};
    std::optional<double> trailShare;
    std::optional<LutPoints> dyCurve;
    std::optional<LutPoints> dxCurve;
    std::optional<TyreCurve> curve;
    std::optional<double> curveFullness;
    std::optional<double> peakSlipLoadGain;
    std::optional<double> peakSlipLoadRefN;
    std::optional<double> peakSlipPressureGain;
    std::optional<double> combinedExponent;
    std::optional<double> longStiffnessMult;
    std::optional<double> speedSensitivity;
    std::optional<double> brakeDxMod;
};

struct TyresPressureData {
    double optimalPsi{};
    std::optional<double> setPsi;
    LutPoints pressureSpringCurve;
    std::optional<double> pressureRollingGain;
    double pressureGripSensitivity{};
    std::optional<double> pressureGripLossPerPsi;
    double coldRefC{};
    std::optional<double> blanketC;
};

struct TyresThermalPatchData {
    LutPoints thermalPerformanceCurve;
    std::optional<LutPoints> v4ThermalPerformanceCurve;
    std::array<double, 2> optimalTempC;
    double surfaceHeatCapacity{};
    double coreHeatCapacity{};
    double slipHeatShare{};
    double hysteresis{};
    double surfaceToCore{};
    std::vector<double> surfaceCooling;
    std::array<double, 2> coreCooling;
    std::optional<bool> slipHeatAtPeak;
    std::optional<double> surfaceHysteresis;
    std::optional<double> roadConductance;
    std::optional<double> stripCamberShift;
    double thermalVerticalK{};
    double thermalVerticalRefC{};
    std::optional<TreadData> tread;
    std::optional<PressureHeat> pressureHeat;
    std::optional<double> subsurfaceHeatCapacity;
    std::optional<double> surfaceToSubsurfaceTransfer;
    std::optional<double> subsurfaceToCoreTransfer;
    std::optional<double> frictionHeatToSubsurface;
    std::optional<double> rollingHeatToSubsurface;
    std::optional<double> dryOverheatSensitivity;
    std::optional<RimGasCavityThermalDataPartial> rimGas;
    std::optional<double> heatHistoryLoss;
};

struct WetTyreTraits {
    double dryGrip{};
    double wetGrip{};
    double clearMm{};
    std::optional<double> treadDepthMm;
    double tempShiftC{};
    double dryWearScale{};
    double dryHeatScale{};
    double wetWearScale{};
};

struct TyresCompoundData {
    std::string name;
    TyreShortName shortName{};
    PhysicsTyreCompound tyreCompound{};
    std::optional<WetTyreTraits> wetTraits;
    std::optional<TyreWear> wear;
    std::optional<double> flatSpotSoftness;
    TyreGeometry front;
    TyreGeometry rear;
    TyresModelData modelData;
    TyresThermalPatchData thermalData;
    TyresPressureData pressureData;
    TyresCamberData camberData;
    std::optional<RearOverride> rearOverride;
};

struct CarPhysicsConfig {
    std::string screenName;
    std::optional<DrivenAxle> drivenAxle;
    std::optional<AwdData> awd;
    std::optional<EAxleData> eAxle;
    std::optional<ElectricDriveData> electricDrive;
    ChassisData chassis;
    EngineData engine;
    ErsData ers;
    PerformanceModes performanceModes;
    GearBoxData gearbox;
    ClutchData clutch;
    DifferentialData differential;
    BrakesData brakes;
    SuspensionsData suspensions;
    AeroData aero;
    std::map<PhysicsTyreCompound, TyresCompoundData> tyreCompounds;
    CompoundSlots compoundSlots;
    std::optional<CompoundSlot> qualifyingSlot;
    std::optional<EnduranceHybridDialsData> hybridDials;
    std::optional<std::vector<GearSet>> gearSets;
};

/// `{ ...base, ...over }`: the fields `over` gives, over `base`'s
TyresCamberData merged(const TyresCamberData& base, const TyresCamberDataPartial* over);
/// `{ ...base, ...over }`: the fields `over` gives, over `base`'s
TyresModelData merged(const TyresModelData& base, const TyresModelDataPartial* over);
/// `{ ...base, ...over }`: the fields `over` gives, over `base`'s
TyresPressureData merged(const TyresPressureData& base, const TyresPressureDataPartial* over);
/// `{ ...base, ...over }`: the fields `over` gives, over `base`'s
TyresThermalPatchData merged(const TyresThermalPatchData& base, const TyresThermalPatchDataPartial* over);

/// A config from its JSON (a registration envelope's `config`); throws on a wrong type or name
CarPhysicsConfig readCarConfig(const nlohmann::json& j);

} // namespace lcd::v4
