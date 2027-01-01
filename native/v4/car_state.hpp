#pragma once

#include "sim/ground.hpp"
#include "v4/aero_frame.hpp"
#include "v4/aero_map.hpp"
#include "v4/belt.hpp"
#include "v4/body_outline.hpp"
#include "v4/brakes.hpp"
#include "v4/car_config.hpp"
#include "v4/car_laws.hpp"
#include "v4/car_v4.hpp"
#include "v4/drive_laws.hpp"
#include "v4/driveline.hpp"
#include "v4/ers2026.hpp"
#include "v4/flat_spot.hpp"
#include "v4/helpers.hpp"
#include "v4/kernels.hpp"
#include "v4/kinematics.hpp"
#include "v4/lut.hpp"
#include "v4/math3d.hpp"
#include "v4/road_texture.hpp"
#include "v4/suspension.hpp"
#include "v4/tyre_heat.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

/// Physics V4's car (upstream's `lc-sim/src/vehicle/`): its state (`state.rs`) and, in the `car_*.cpp`
/// beside it, its steps. The model is V4 alone: the Rust's branches for V3 are left out.
namespace lcd::v4 {

using lcd::GroundHit;
using lcd::Surface;

inline constexpr std::size_t kEventCapacity = 16;
inline constexpr double kFixedDt = 0.002;
inline constexpr std::size_t kSubsteps = 4;

/// What the driver asks for (the Rust's `Option`s are the TS's `undefined`)
struct VehicleInputs {
    double throttle = 0.0;
    double brake = 0.0;
    std::optional<double> ignitionCut;
    std::optional<std::array<double, 4>> brakeWheelScale;
    double steer = 0.0;
    std::optional<double> clutch;
    std::optional<double> handbrake;
    std::optional<bool> shiftUp;
    std::optional<bool> shiftDown;
    std::optional<bool> neutral;
    std::optional<std::int8_t> selectGear;
    std::optional<bool> drs;
};

struct VehicleEvent {
    enum class Kind {
        ChangedDrsOpen,
        ChangedPerformanceMode,
        Gear,
        DrsDetection,
        StraightModeAhead,
        WallImpact
    };
    Kind kind = Kind::Gear;
    bool open = false;
    PerformanceModeName mode = PerformanceModeName::Rac;
    int gear = 0;
    std::size_t zone = 0;
    bool eligible = false;
    double speedMs = 0.0;
    double localX = 0.0;
    double localZ = 0.0;
};

struct DrsZone {
    std::string id;
    double detection = 0.0;
    double start = 0.0;
    double end = 0.0;
};

struct VehiclePhysicsOptions {
    CarPhysicsConfig config;
    std::optional<PhysicsTyreCompound> compound;
    std::optional<PerformanceModeName> performanceMode;
    std::optional<double> airDensity;
    std::optional<double> ambientC;
    std::optional<double> trackTempC;
    std::vector<DrsZone> drsZones;
    std::vector<LapWindow> straightZones;
    std::optional<double> lapLengthM;
    std::optional<std::vector<std::array<double, 2>>> bodyPlan;
};

/// lc-track's `TrackEvolutionSample`
struct TrackEvolutionSample {
    double gripMultiplier = 1.0;
    double marbleLevel = 0.0;
    double rubberLevel = 0.65;
    double trackTempC = 41.0;
    double trackSurfaceTempC = 41.0;
    double grooveWetPenalty = 0.0;
    std::array<double, 4> wheelGripMultiplier{1.0, 1.0, 1.0, 1.0};
    std::array<double, 4> wheelMarbleLevel{};
};

/// A corner's suspension, tyre and brake state
struct WheelState {
    const char* name = "";
    bool isFront = false;
    bool isLeft = false;
    Vec3 hardpoint;
    Vec3 hardpointWorld;
    Vec3 hardpointVel;
    GroundHit ground;
    bool grounded = false;
    double groundRefX = 0.0;
    double groundRefY = 0.0;
    double groundRefZ = 0.0;
    double contactY = 0.0;
    double hubY = 0.0;
    double hubVy = 0.0;
    double staticHubDist = 0.0;
    double springPreload = 0.0;
    double compression = 0.0;
    double compressionVel = 0.0;
    double suspensionForce = 0.0;
    double bumpStopTravel = 0.0;
    double deflection = 0.0;
    double loadedRadius = 0.0;
    double rollingRadius = 0.0;
    double patchHalfLengthM = 0.0;
    double verticalRate = 0.0;
    double fz = 0.0;
    KerbHitState kerbHit;
    double fx = 0.0;
    double fy = 0.0;
    double mz = 0.0;
    double mzRack = 0.0;
    double mzTwist = 0.0;
    double mzTwistRack = 0.0;
    double gyroSteerNm = 0.0;
    double twistRad = 0.0;
    double twistSteerRad = 0.0;
    double mx = 0.0;
    double omega = 0.0;
    double rotationRad = 0.0;
    double steerRad = 0.0;
    double toeRad = 0.0;
    double complianceRad = 0.0;
    double camberComplianceRad = 0.0;
    double rearToeComplianceRad = 0.0;
    double casterTrailM = 0.0;
    double scrubRadiusM = 0.0;
    double slipRatio = 0.0;
    double tanSlipAngle = 0.0;
    double slipAngleRad = 0.0;
    double peakSlipAngleRad = 0.0;
    double peakBrakeSlipRatio = 0.0;
    double peakDriveSlipRatio = 0.0;
    double nominalPeakBrakeSlip = 0.0;
    double nominalPeakDriveSlip = 0.0;
    double gripState = 0.0;
    double corneringStiffness = 0.0;
    double combinedSlip = 0.0;
    double slipOfPeak = 0.0;
    double circleFraction = 0.0;
    double pneumaticTrailM = 0.0;
    double slidingFraction = 0.0;
    double hydroplaneRatio = 0.0;
    double waterFlux = 0.0;
    double camberLeftRad = 0.0;
    double muY = 0.0;
    double muX = 0.0;
    double thermalGrip = 0.0;
    double conditionGrip = 0.0;
    double vx = 0.0;
    double vy = 0.0;
    double slipVelX = 0.0;
    double surfaceTempC = 0.0;
    double flashTempC = 0.0;
    double coreTempC = 0.0;
    std::array<double, 3> bandTempsC{};
    std::array<double, 3> bandFlashC{};
    std::array<double, 3> bandCarcassTempsC{};
    std::array<double, 3> bandCoreTempsC{};
    std::array<double, 3> bandLoadShares{};
    double rimTempC = 0.0;
    double gasTempC = 0.0;
    std::array<float, 16> circumferentialTempsC{};
    std::array<float, 16> circumferentialWear{};
    double wear = 0.0;
    std::array<double, 3> bandWear{};
    std::array<double, 3> bandWearGrip{};
    std::array<double, 3> bandHeatHistoryKs{};
    std::array<double, 3> bandHeatGrip{};
    double flatSpotSeverity = 0.0;
    double flatSpotRadiusDropM = 0.0;
    double grainLevel = 0.0;
    double blisterLevel = 0.0;
    double dirtyLevel = 0.0;
    BrakeDiscState brakeDisc;
    double coldPressurePsi = 0.0;
    double pressurePsi = 0.0;
    double brakePressure = 0.0;
    double brakeFrictionTorqueNm = 0.0;
    double brakeTorqueNm = 0.0;
    double driveTorqueNm = 0.0;
};

struct VehicleTelemetry {
    double speedKmh = 0.0;
    double rpm = 0.0;
    int gear = 1;
    double throttle = 0.0;
    double brake = 0.0;
    double steer = 0.0;
    double clutchEngagement = 0.0;
    double clutchSlip = 0.0;
    bool engineStalled = false;
    bool electricOnly = false;
    double lonG = 0.0;
    double latG = 0.0;
    double vertG = 0.0;
    std::array<double, 4> wheelSpeed{};
    std::array<double, 4> wheelSr{};
    std::array<double, 4> slipAngle{};
    std::array<double, 4> bumpstopUpTravel{};
    std::array<double, 4> tyreLoadN{};
    std::array<double, 4> circleFraction{};
    std::array<Surface, 4> surface{Surface::Road, Surface::Road, Surface::Road, Surface::Road};
    std::array<double, 4> surfaceGrip{1.0, 1.0, 1.0, 1.0};
    std::array<double, 4> camberDeg{};
    std::array<double, 4> tyreSurfaceTempC{};
    std::array<double, 4> tyreCoreTempC{};
    std::array<double, 4> tyrePressurePsi{};
    double aeroHeight = 0.0;
    double aeroHeightFront = 0.0;
    double aeroHeightRear = 0.0;
    double aeroBalance = 0.0;
    double downforceN = 0.0;
    double dragN = 0.0;
    double ersCharge = 1.0;
    double ersCurrentCharge = 0.0;
    double ersMaxCharge = 0.0;
    double ersMaxDeploy = 0.0;
    double mgukPower = 0.0;
    bool ersCharging = false;
    double lapDeployJ = 0.0;
    double lapHarvestJ = 0.0;
    PerformanceModeName performanceMode = PerformanceModeName::Rac;
    double drs = 0.0;
    bool drsOpen = false;
    bool drsZone = false;
    bool drsAvailable = false;
    bool drsQueued = false;
    bool wallContact = false;
    double wallImpactMs = 0.0;
    double lsdLockingTorque = 0.0;
    double brakeBias = 0.0;
    double ffbTorqueNorm = 0.0;
    PhysicsTyreCompound compound = PhysicsTyreCompound::F1SuperSoft;
};

struct AxleRuntime {
    AxleSuspensionData spec;
    DamperControllerData dampers;
    bool heaveActive = false;
    double heaveFreeM = 0.0;
    double unsprungMass = 0.0;
    double wheelInertia = 0.0;
};

struct WingRuntime {
    WingData spec;
    Lut aoaCl;
    Lut aoaCd;
    Lut ghCl;
    Lut ghCd;
    std::optional<Lut> yawCl;
    std::optional<Lut> yawCd;
};

struct VehicleLuts {
    Lut power;
    Lut coast;
    Lut throttle;
    Lut mgukDeploy;
    Lut mgukHarvest;
    std::array<Lut, 5> deployVsSpeed;
    std::array<std::optional<ManagementLuts>, 5> management;
    Lut deployVsGear;
    std::optional<Lut> torqueByGear;
    std::optional<Lut> awdCentreByGear;
    std::optional<Lut> eAxle;
    std::optional<Lut> mguHHarvest;
    std::optional<Lut> powerCap;
    std::optional<Lut> powerCapVsSpeed;
};

struct MapLuts {
    Lut rollCl;
    Lut rollCd;
    Lut rollBalance;
    Lut yawCl;
    Lut yawCd;
    Lut yawBalance;
};

struct DeliveryLuts {
    std::vector<Lut> crank;
    std::vector<Lut> axle;
};

struct PlankLog {
    std::array<double, 4> peakN{};
    std::array<double, 4> workJ{};
    std::array<double, 4> contactS{};
    std::array<double, 4> minClearM{};
    double spanS = 0.0;
};

struct OutlineLog {
    std::array<double, kPlankOutlineMax> minClearM{};
    std::array<double, kPlankOutlineMax> contactS{};
};

struct FlapStretchCache {
    bool gated = false;
    std::vector<LapWindow> list;
    std::vector<double> noticeAt;
};

struct DrsQueue {
    LapWindow window;
    bool reached = false;
    double waitedS = 0.0;
};

struct PrevInputs {
    bool shiftUp = false;
    bool shiftDown = false;
    bool neutral = false;
    std::int8_t selectGear = 0;
    bool drs = false;
};

enum class DrsFlaps { FrontRear, Rear };
enum class DiffPhase { Entry, Mid, Exit };

struct PerAxle {
    double front = 0.0;
    double rear = 0.0;
};

struct CoolingSteps {
    double brakeDuctFront = 0.0;
    double brakeDuctRear = 0.0;
    double radiator = 0.0;
};

std::size_t modeIndex(PerformanceModeName m);

/// The Salisbury differential of the last inputs, made again only when they change
class SalisburyCache {
public:
    SalisburyDiff get(const DrivelineV4Params& params, const std::array<double, 6>& inputs);

private:
    std::array<std::uint64_t, 7> key_{};
    std::optional<SalisburyDiff> diff_;
};

struct V4DriveState {
    std::optional<DrivelineV4Params> params;
    DrivelineV4State state;
    std::array<double, 2> rampDeltaDeg{};
    SalisburyCache diffCache;
    bool revMatch = false;
    bool upshiftSlips = false;
    EngineSpin engineSpin;
};

/// The belt's tie to the relaxation length, kept while its inputs stay the same
struct BeltTieMemo {
    std::array<std::uint64_t, 4> key{};
    std::optional<std::array<double, 3>> tie;
};

/// The V4 tyre's own state on a car, for the four corners (FL, FR, RL, RR)
struct V4TyreState {
    ContactSlipLag slipLag;
    std::array<Belt, 4> belts{};
    std::array<std::array<double, 3>, 4> stripDz{};
    std::array<double, 4> kerbFraction{};
    std::array<double, 4> edgeLeftM{};
    std::array<double, 4> hubAcc{};
    std::array<std::array<double, 3>, 4> stripEnergyJ{};
    std::array<double, 4> stripTimeS{};
    std::array<BeltTieMemo, 4> beltTies{};
    std::array<double, 4> beltSpinInertia{};
    std::optional<std::array<double, 2>> wheelSpin;
    std::array<bool, 4> sunk{};
    std::array<double, 4> patchMz{};
};

struct V4HeatState {
    std::array<TyreHeat, 4> corners{TyreHeat::at(20.0, 20.0, 0.0), TyreHeat::at(20.0, 20.0, 0.0),
                                    TyreHeat::at(20.0, 20.0, 0.0), TyreHeat::at(20.0, 20.0, 0.0)};
    std::array<FlatSpot, 4> flat{};
};

/// How a part under the car gives way on the ground
/// A point of the body held off the road for one substep (body_ground.rs's `Touch`)
struct BodyTouch {
    Vec3 r;
    Vec3 n;
    double outMs = 0.0;
    double soft = 0.0;
    double most = 0.0;
    double friction = 0.0;
    double normal = 0.0;
    Vec3 slide;
};
constexpr std::size_t kBodyPoints = 12;
constexpr double kBodyLeanUp = 0.7;
constexpr double kWheelLeanUp = 0.2;
constexpr double kBodyFriction = 0.5;

struct PartGive {
    double rate = 0.0;
    double springsM = 0.0;
};
inline constexpr PartGive kSplitter{0.5 * 8000.0 / 0.015, 0.015};
inline constexpr PartGive kFrontWing{1000.0 / 0.010, 0.010};

/// A car's underside beyond its plank: nose, sills and tail (body frame, m)
struct V4Underside {
    std::array<double, 3> nose{};
    std::array<double, 3> sillFront{};
    std::array<double, 3> sillRear{};
    std::array<double, 3> tail{};
    PartGive noseGive;
};

enum class EngineFailure { OverRev, Overheat };
struct EngineHealth {
    double overrevDose = 0.0;
    double overheatDoseKs = 0.0;
    double powerLoss = 0.0;
    std::optional<EngineFailure> failed;

    double powerShare() const;
    double health() const;
};

/// The barriers a car may hit (upstream's `WallQuery`): segments of six floats each
constexpr std::size_t kWallSegmentStride = 6;
constexpr std::size_t kWallOutlineMax = 64;
struct WallHit {
    double depth = 0.0;
    double nx = 0.0;
    double nz = 0.0;
};
struct WallEndHit {
    double depth = 0.0;
    double nx = 0.0;
    double nz = 0.0;
    double x = 0.0;
    double z = 0.0;
};

class WallQuery {
public:
    virtual ~WallQuery() = default;
    virtual std::span<const float> segments() const = 0;
    virtual std::size_t near(double x, double z, double radius, std::span<int> out) const = 0;
    virtual bool stateless() const { return false; }
};

/// What a step reads of the world round the car
struct VehicleEnv {
    Ground* ground = nullptr;
    const WallQuery* walls = nullptr;
    std::function<double(double, double)> locateProgress;
    std::function<bool(std::size_t)> drsEligibleAtDetection;
    std::function<bool()> flapsBarred;
    std::function<double(double)> ersBrakeAheadAt;

    static VehicleEnv onGround(Ground& g) {
        VehicleEnv e;
        e.ground = &g;
        return e;
    }
};

enum class OpenFlaps { FrontRear, Rear, Front };
/// The cooling openings' drag and lift (m²)
struct CoolingAero {
    double cdA = 0.0;
    double clAFront = 0.0;
    double clARear = 0.0;
};

struct BeltRelaxationReport {
    double dataM = 0.0;
    double tsM = 0.0;
    double treadM = 0.0;
    double v4UntiedM = 0.0;
    double v4M = 0.0;
    double scale = 0.0;
    std::array<double, 2> lateralHz{};
    double fzN = 0.0;
    double corneringStiffness = 0.0;
};

/// lc-track's `query_contact_patch`: the ground as a tyre's patch feels it
bool queryContactPatch(Ground& ground, double x, double z, double probeY, double fwdX, double fwdZ,
                       double halfLength, double halfWidth, double tyreRadius, double maxSlope,
                       GroundHit& out);
double wallCornerContact(const WallQuery& walls, std::span<const int> ids, double px, double py, double pz,
                         double fromX, double fromZ, double cgX, double cgZ, double ySlack, WallHit& out);
double wallEndInOutline(const WallQuery& walls, std::span<const int> ids, double cgX, double cgZ, double py,
                        std::span<const double> edges, std::size_t edgeCount, double radius, double ySlack,
                        WallEndHit& out);
double wallSweep(const WallQuery& walls, std::span<const int> ids, double ax, double az, double bx, double bz,
                 double py, double ySlack, WallHit& out);

/// `a` unless it is 0 or NaN (the JS `a || b` on numbers)
double orJs(double a, double b);
/// The compound in `slot`, the soft's for a slot the car leaves empty (`compoundForSlot`)
PhysicsTyreCompound compoundForSlot(const CarPhysicsConfig& config, CompoundSlot slot);
/// The dry slot a car starts on when V4 drives it (`v4StartCompoundSlot`): the medium on a car whose medium
/// is a GT3 or prototype compound other than its softest, else its softest
CompoundSlot v4StartSlot(const CarPhysicsConfig& config);
/// thermal_v4's `ThermalV4Params::from_runtime`: a corner's heat laws from its tyre's runtime
TyreHeatParams tyreHeatParamsOf(const TyreRuntime& rt, double coldPsi, BrakeCompoundKind compound);

class VehiclePhysics {
public:
    explicit VehiclePhysics(VehiclePhysicsOptions options);

    // ---- state.rs
    void setAiLodTier(std::uint8_t tier);
    void setAiPlayerGap(double gapM);
    std::size_t activeSubsteps() const;
    void emit(const VehicleEvent& e);
    template <class F> void drainEvents(F&& f) {
        for (std::size_t i = 0; i < eventCount; ++i) {
            if (events[i]) {
                const VehicleEvent e = *events[i];
                events[i].reset();
                f(e);
            }
        }
        eventCount = 0;
    }
    const TyreRuntime& tyre(std::size_t axle) const { return tyreByCompound[tyreIndex].second[axle]; }
    double tyreRadiusOf(const WheelState& w) const;
    double groundYUnder(const WheelState& w) const;
    double tyreBottomY(const WheelState& w) const;
    std::size_t tyreRuntimes(PhysicsTyreCompound compound);
    double tyreStartTempC(const TyresCompoundData& t) const;
    void setTyreBlanketState();
    void fitNewTyreSet(PhysicsTyreCompound compound);
    void punctureTyre(std::size_t wheel, double leakPerS);
    void refreshTyrePressures();
    void setCompound(PhysicsTyreCompound compound);
    std::pair<double, std::array<double, 2>> tyreOptimum(std::size_t axle) const;
    double tyreWearToCliff() const;
    void treadEdgesXz(std::size_t i, std::array<double, 4>& out) const;
    double fuelMassKg() const { return fuelKg; }
    void setFuelMass(double kg);
    void setV4MassFigures(const MassFigures& figures);
    double staticCornerLoad(bool front) const;
    double staticPitchSin() const;
    void refreshStaticGeometry() { computeStaticGeometry(); }
    void computeStaticGeometry();
    double tyreVerticalRate(const WheelState& w) const;
    void setFrontCasterDeltaDeg(double deltaDeg);
    void setTrackWidthDeltaM(double frontDeltaM, double rearDeltaM);
    void setV4DirtyAir(std::optional<DirtyAirV4> dirtyAir);
    void banV4Inerters() { v4InertersBanned = true; }
    void setV4SuspensionSetup(std::array<double, 2> heaveInerterPct, std::array<double, 2> damperKneePct);
    void setV4Cure(PhysicsTyreCompound compound, std::optional<CureParams> cure);
    void setV4TyreMassKg(std::optional<std::array<double, 2>> massKg) { v4TyreMassKg = massKg; }
    void setV4TyreConstruction(TyreConstruction construction) { v4TyreConstruction = construction; }
    void setV4RideOffsetM(std::array<double, 2> offsetM);
    void setV4CamberTrimDeg(std::array<double, 2> trimDeg) { v4CamberTrimDeg = trimDeg; }
    void setV4SolidRearAxle(std::optional<double> springBase);
    void setV4Underside(std::optional<V4Underside> underside) { v4Underside = underside; }
    void setV4DrivelineSetup(double diffRampPowerDeg, double diffRampCoastDeg);
    void setV4DiffShare(double ramps, double preload);
    void setV4WingClicks(double frontClicks, double rearClicks);
    void setV4WingClickDeg(std::array<double, 2> clickDeg);
    void setV4AeroPackageDeg(std::array<double, 2> packageDeg);
    void setV4Wake(const WakeSampleV4& wake) { v4Wake = wake; }
    double floorStallFraction() const { return v4Aero.floorStallFraction; }
    double diffuserVelMs() const { return v4Aero.diffuserVelMs; }
    double thetaFlexRad() const { return chassisTwistRad; }
    double thetaFlexVelRads() const { return chassisTwistVelRadS; }
    void setChassisTorsionScale(double scale);
    void setAeroWakeState(std::optional<AeroWakeState> wake, std::optional<double> towDragMult,
                          double damageDragMult);
    double towDragMultiplier() const;
    double towBrakeLossMs2() const;
    void setTrackEvolutionSample(const TrackEvolutionSample* sample);
    double wheelWaterDepthMm(std::size_t i) const;
    double wheelWetness(std::size_t i) const;
    double takeFfbAverage();
    void readKerbHits(std::array<double, 4>& hits, std::array<double, 2>& hz) const;
    std::size_t takeFfbSubframeSamples(std::array<double, kFfbSubframeMax>& out);
    void setPerformanceMode(PerformanceModeName mode);
    void setElectricDriveMode(double index);
    void resetLapEnergy(bool atLine);
    void endLapAtPitEntry() { resetLapEnergy(false); }
    void armStandingStart();
    bool ersClipping() const;
    bool ersCanBoost() const;
    double brakeBias() const;
    void setBrakeBias(double val);
    double rpm() const;
    double speedMs() const { return velocity.length(); }
    void applyRigidBodyCollision(double posDeltaX, double posDeltaZ, double velDeltaX, double velDeltaZ,
                                 double yawRateDeltaRadS);
    double unsteppedS() const { return timeAccumulator; }
    void clearDynamicState();
    bool tyreStateSane() const;
    bool stateIsSane() const;
    void updateBasis();
    void addForceAt(const Vec3& f, const Vec3& point);
    void addDragAtCentre(const Vec3& air, double perMs, std::optional<double> centreY);
    double wheelGyroSteerNm(const WheelState& w, const Vec3& fw) const;
    double axleTwistRad(bool front) const;
    void addHubInertiaMoments(double h, bool twisting);
    void addMassMomentsV4(double h, bool twisting);
    double rollMomentOf(const Vec3& f, const Vec3& point) const;
    void stepChassisTwist(double h);
    Vec3 applyInverseInertia(const Vec3& v) const;
    double inverseMassAlong(const Vec3& r, const Vec3& d) const;
    void applyImpulseAt(const Vec3& j, const Vec3& r);

    // ---- step.rs
    void step(double dtSeconds, const VehicleInputs& inputs, const VehicleEnv& env);
    void outerStep(const VehicleInputs& inp, const VehicleEnv& env);
    void updateOutputs(double dt);
    void setUniformTyreTemps(double tempC);

    // ---- engine_health.rs
    double powerMult() const;
    double overrevLimitRpm() const;
    void stepEngineHealth(double dt);

    // ---- reset.rs
    void reset(double x, double z, double headingRad, double speedMs, bool keepDynamic, Ground& ground,
               const WallQuery* walls);

    // ---- the rest of the files declare theirs below as they come
#include "v4/car_methods.inc"

    // ---- the state (the Rust's fields, in its order)
    V4TyreState v4;
    V4HeatState v4Heat;
    V4SuspensionState v4Susp;
    V4AeroState v4Aero;
    V4DriveState v4Drive;
    WakeSampleV4 v4Wake;
    bool aiLitePhysics = false;
    std::uint8_t aiLodTier = 1;
    bool aiFarDetail = false;
    const CircuitRoadProfile* roadProfile = nullptr;
    std::uint32_t aiStepTick = 0;
    double probeElapsedS = 0.0;
    CarPhysicsConfig config;
    double totalMassKg = 0.0;
    double sprungMassKg = 0.0;
    double cgToFrontM = 0.0;
    double cgToRearM = 0.0;
    double wheelbaseM = 0.0;
    std::array<std::size_t, 2> drivenWheels{};
    std::optional<std::array<std::size_t, 2>> coupledWheels;
    std::vector<std::size_t> allDrivenWheels;
    std::vector<std::array<std::size_t, 2>> drivenPairs;
    double centreCouplingTorqueNm = 0.0;
    double coupledLockTorqueNm = 0.0;
    std::array<std::size_t, 2> eAxleWheels{};
    double eAxleTorqueNm = 0.0;
    double eAxleVectoring = 0.0;
    double eAxleLeftShare = 0.5;
    double eAxleBatteryJ = 0.0;
    double eAxleCharge = 1.0;
    std::size_t electricDriveMode = 0;
    std::vector<DeliveryLuts> deliveryLuts;
    std::array<double, 16> crankDeliveryFilter{};
    std::array<double, 16> axleDeliveryFilter{};
    double maxSteerRad = 0.0;
    PerAxle staticToeRad;
    double engineBrakingScale = 1.0;
    double turboWastegateScale = 1.0;
    PerAxle brakeDuctScale{1.0, 1.0};
    CoolingSteps coolingSteps;
    double iceMechanicalPowerW = 0.0;
    double driveshaftPowerW = 0.0;
    double stepIcePowerSumW = 0.0;
    double lastIceDriveNm = 0.0;
    double lastMotorDriveNm = 0.0;
    double stepShaftPowerSumW = 0.0;
    std::uint32_t stepPowerSamples = 0;
    std::optional<double> motorDeployKw;
    std::optional<double> regenKw;
    double coolantTempC = 90.0;
    bool coolantModel = false;
    double peakEnginePowerW = 0.0;
    std::array<double, 4> plankWearMm{};
    double steerComplianceRadPerN = 0.0;
    std::array<AxleComplianceCoefficients, 2> axleCompliance{};
    double ffbMechanicalTrailM = 0.0;
    double ffbReferenceNm = 0.0;
    std::optional<PowerSteeringData> powerSteering;
    double ffbSum = 0.0;
    std::uint32_t ffbSamples = 0;
    std::array<double, kFfbSubframeMax> ffbSubframeSamples{};
    std::size_t ffbSubframeLen = 0;
    double ffbStepSum = 0.0;
    std::uint32_t ffbStepSamples = 0;
    double lastCmdSteerRad = 0.0;
    double cmdSteerRateRadS = 0.0;
    Vec3 position;
    Quat quaternion = Quat::identity();
    Vec3 velocity;
    Vec3 angularVelocity;
    Vec3 modelPosition;
    std::array<WheelState, 4> wheels{};
    VehicleTelemetry telemetry;
    int gear = 1;
    double engineOmega = 0.0;
    bool autoShift = true;
    bool aiKickdown = false;
    bool autoClutch = true;
    double ersEnergyJ = 0.0;
    double lapDeployJ = 0.0;
    double lapHarvestJ = 0.0;
    double lapMguHHarvestJ = 0.0;
    double lapDirectDeployJ = 0.0;
    double mguHPowerW = 0.0;
    bool standingStartLockout = false;
    std::array<double, kErsLapBins> lapBrakeHarvestJ{};
    std::array<double, kErsLapBins> lastLapBrakeHarvestJ{};
    bool lastLapBrakeKnown = false;
    bool lapFromLine = false;
    std::optional<Ers2026Control> ers2026;
    double ersOmegaStep = 0.0;
    double powerCapOmegaStep = 0.0;
    double mguShareFiltered = 1.0;
    PerformanceModeName performanceMode = PerformanceModeName::Rac;
    double ebbUser = 0.0;
    PhysicsTyreCompound compound = PhysicsTyreCompound::F1SuperSoft;
    double turboBoostBar = 1.0;
    double turboBoost = 0.0;
    std::vector<double> extraTurboBoosts;
    bool turbocharged = false;
    BrakeCompoundKind brakeCompound = BrakeCompoundKind::CarbonCeramic;
    BrakeHydraulicParams brakeHydraulics;
    double brakeStartTempC = 0.0;
    double brakeRearDuctShare = 1.0;
    double brakeDuctShare = 1.0;
    std::array<IronDisc, 2> v4IronDiscs{};
    double dynamicBrakeBias = 0.56;
    double liveBrakeMigrationAmount = 0.0;
    double diffEntryLevel = 0.0;
    double diffMidLevel = 0.0;
    double diffExitLevel = 0.0;
    double diffEntryDefault = 0.0;
    double diffExitDefault = 0.0;
    DiffPhase diffActivePhase = DiffPhase::Mid;
    double engineMap = 1.0;
    bool electricOnly = false;
    bool pitEvFired = false;
    double pitEvSteadyS = 0.0;
    double pitEvPrevKmh = 0.0;
    double airDensity = 0.0;
    double ambientC = 0.0;
    double trackTempC = 0.0;
    double baseTrackTempC = 0.0;
    bool drsOpen = false;
    double drsBlend = 0.0;
    /// The port's own: how far the flaps are open, decided outside (the program's own flap rules, which know
    /// the circuit's zones), in place of `updateDrs`'s. Upstream never sets it
    std::optional<double> flapsFromOutside;
    DrsFlaps drsFlaps = DrsFlaps::FrontRear;
    std::optional<bool> flapsLowGrip;
    bool drsGatedByDetection = true;
    bool drsFitted = true;
    double extraRechargeJ = 0.0;
    bool ersOvertake = false;
    bool electricDriveButton = false;
    bool electricDrivePitLimited = false;
    bool ersBoost = false;
    double ersOvertakeShare = 1.0;
    std::optional<F1EnergyCircuit> ersCircuit;
    EnergySession ersSession = EnergySession::Practice;
    bool ersLowGrip = false;
    std::optional<double> ersRunUpFromM;
    bool ersRunUpFillArmed = false;
    bool ersSafetyCar = false;
    bool ersOutLap = false;
    double trackProgress = 0.0;
    AeroWakeState aeroWake;
    double wakeTowDragMult = 1.0;
    double damageDragMult = 1.0;
    std::array<double, 4> damageGrip{1.0, 1.0, 1.0, 1.0};
    std::array<double, 4> damageToeRad{};
    double damagePowerMult = 1.0;
    double radiatorBlock = 0.0;
    bool engineWear = false;
    double engineGraceS = 0.0;
    EngineHealth engineHealth;
    TrackEvolutionSample trackEvolution;
    std::array<double, 4> wheelEvoGrip{1.0, 1.0, 1.0, 1.0};
    std::array<double, 4> wheelMarbleLevel{};
    double waterMm = 0.0;
    std::array<double, 4> wheelWaterMm{};
    double wetness = 0.0;
    Vec3 windWorld;
    SimRealismFlags realism;
    bool inRace = false;
    std::array<AxleRuntime, 2> axles{};
    DoubleWishboneHardpoints frontSuspHardpoints;
    DoubleWishboneHardpoints frontSuspHardpointsBase;
    DoubleWishboneOptions frontKinOptions;
    double baseTrackWidthFrontM = 0.0;
    double baseTrackWidthRearM = 0.0;
    DoubleWishboneHardpoints rearSuspHardpoints;
    AxleKinematicsState frontKin;
    AxleKinematicsState rearKin;
    std::array<double, 4> rearKinKey{};
    std::array<double, 28> plankGroundRef{};
    PlankLog plankLog;
    OutlineLog outlineLog;
    std::vector<WingRuntime> wings;
    std::vector<std::pair<PhysicsTyreCompound, std::array<TyreRuntime, 2>>> tyreByCompound;
    std::vector<std::pair<PhysicsTyreCompound, CureParams>> v4CureByCompound;
    std::optional<std::array<double, 2>> v4TyreMassKg;
    TyreConstruction v4TyreConstruction = TyreConstruction::RadialSlick;
    std::array<double, 2> v4RideOffsetM{};
    std::array<double, 2> v4CamberTrimDeg{};
    std::optional<double> v4SolidRearAxle;
    std::optional<V4Underside> v4Underside;
    std::optional<DirtyAirV4> v4DirtyAir;
    bool v4InertersBanned = false;
    std::optional<double> v4UpshiftClutchNm;
    std::optional<std::array<double, 2>> v4UpshiftClutchS;
    double v4UpshiftRampS = 0.0;
    std::optional<double> v4EngineSizeL;
    std::array<double, 2> v4DiffShare{1.0, 1.0};
    MassFigures v4MassFigures;
    MassV4 v4Mass;
    std::size_t tyreIndex = 0;
    Vec3 inertiaBody;
    Vec3 dryInertiaBody;
    double fuelKg = 0.0;
    double floorOffsetY = 0.0;
    double staticRakeDeg = 0.0;
    VehicleLuts luts;
    std::optional<MapLuts> mapLuts;
    std::vector<DrsZone> drsZones;
    std::vector<LapWindow> straightZones;
    double lapLengthM = 0.0;
    std::optional<FlapStretchCache> flapStretchCache;
    std::optional<DrsQueue> drsQueue;
    std::array<std::optional<VehicleEvent>, kEventCapacity> events{};
    std::size_t eventCount = 0;
    std::array<int, 256> wallIds{};
    std::vector<Vec3> wallProbePoints;
    double wallQueryRadius = 0.0;
    std::vector<std::size_t> wallOutline;
    double wallOutlineRadius = 0.0;
    Vec3 wallPrevCg;
    Quat wallPrevQuat = Quat::identity();
    std::vector<bool> drsArmedZones;
    std::optional<std::size_t> lastDrsZone;
    bool wallContactNow = false;
    bool pinnedForSettle = false;
    std::optional<double> kinLift;
    GroundHit kinHit;
    bool wallContactStep = false;
    double wallImpactStep = 0.0;
    double wallContactPeakMs = 0.0;
    double timeAccumulator = 0.0;
    double lastStepTimeS = 0.0;
    PrevInputs prevInputs;
    bool drsRequested = false;
    double shiftTimer = 0.0;
    std::int8_t pendingShift = 0;
    double patternLockS = 0.0;
    ManualShiftOverride manualShift;
    AutoShiftSchedule autoShiftSchedule;
    AutoShiftInput autoShiftIn;
    double sinceUpshiftS = 0.0;
    double sinceDownshiftS = 0.0;
    double limiterTimer = 0.0;
    double clutchEngagement = 1.0;
    double clutchSlipNorm = 0.0;
    StallController stall;
    double icePlate = 0.0;
    double iceArbPlate = 0.0;
    double lsdLockTorque = 0.0;
    double shaftTwistMeanRad = 0.0;
    double shaftTwistHalfDiffRad = 0.0;
    double chassisTwistRad = 0.0;
    bool coldGarageStart = false;
    std::optional<bool> tyreBlankets;
    double chassisTwistVelRadS = 0.0;
    bool frontSteerJacking = false;
    double torsionK = 0.0;
    double torsionC = 0.0;
    double baseTorsionK = 0.0;
    double baseTorsionC = 0.0;
    double torsionFrontShare = 0.0;
    double torsionMaxRad = 0.0;
    double rollTorqueFront = 0.0;
    Vec3 hubPrevAngVel;
    bool hubPrevAngVelSet = false;
    double rollTorqueRear = 0.0;
    double mgukTorque = 0.0;
    double aeroFrontN = 0.0;
    double aeroDownN = 0.0;
    double aeroDragN = 0.0;
    double aeroYawDeg = 0.0;
    double rideFront = 0.0;
    double rideRear = 0.0;
    double mapAeroFrontN = 0.0;
    double mapAeroRearN = 0.0;
    double mapAeroDragN = 0.0;
    WingAeroLagState wingAeroLag;
    AeroSideForceParams aeroSideParams;
    bool dragAtElements = false;
    Vec3 prevVelocity;
    Vec3 bodySpecificForce;
    Vec3 force;
    Vec3 torque;
    VehicleInputs lastInputs;
    double rideHeightOffsetM = 0.0;
    Vec3 ex;
    Vec3 ey;
    Vec3 ez;

private:
    void refreshV4Mass();
    void retrimV4Wings();
    void stepTurbo(double dt);
};

} // namespace lcd::v4
