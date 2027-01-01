#pragma once

#include <array>

/// Physics V4's heat in one corner (upstream's `v4/thermal_v4.rs`), at 500 Hz: the tread's three surface and
/// three bulk bands over one carcass, the cavity's gas, the rim, the brake disc and its pad. Links between
/// nodes are exchanged in pairs by backward Euler, as are those to a reservoir (air, road, disc); the heat
/// sources go in explicitly. On top, the compound's curing (Arrhenius in the bulk) and blistering; graining
/// is the car's.
namespace lcd::v4 {

inline constexpr double kGasConstant = 8.314'462'618;
inline constexpr double kAirCoolingReference = 30.0;
inline constexpr double kNusseltExponent = 0.8;
inline constexpr double kAtmospherePsi = 14.6959;
inline constexpr double kBlisterBandSpread = 10.0;
inline constexpr std::array<double, 2> kBlisterCliff{0.35, 0.55};
inline constexpr double kBlisterCliffLoss = 0.2;
inline constexpr double kGrainGripLoss = 0.06;
/// V3's, between the bands (W/K), and the road's contact (W/K)
inline constexpr double kBandTreadConductance = 2.0;
inline constexpr double kBandCarcassConductance = 10.0;
inline constexpr double kRoadConductance = 30.0;

/// `smoothstep` of V3's vehicle helpers: 0 up to `low`, 1 from `high`
double smoothstep(double x, double low, double high);
/// The rolling heat's fall with the rubber's temperature over the grip window's centre (exact `exp`)
double rollingHeatLoss(double temperature, double reference);
/// Gauge pressure (psi) of a tyre set to `coldPsi` at `fromC` once its gas is at `gasC`, its cavity
/// stretching by `stretchPerPsi`
double gaugePressureOfGas(double coldPsi, double fromC, double gasC, double stretchPerPsi);

struct CureParams {
    double preExponential = 2.7e8;
    double activation = 80'000.0;
    double onset = 85.0;
    double onsetWidth = 10.0;
    double greenLoss = 0.015;
    double agedLoss = 0.05;
    std::array<double, 2> plateau{0.30, 0.65};
};

/// `dξ/dt` at a bulk temperature
double cureRate(double xi, double bulk, const CureParams& p);
double cureGrip(double xi, const CureParams& p);

struct TreadConditionParams {
    double blisterOnset = 0.0;
    double blisterRate = 0.0035;
    std::array<double, 2> blisterCliff = kBlisterCliff;
    double blisterCliffLoss = kBlisterCliffLoss;
};

double blisterCliffGrip(double blister, const TreadConditionParams& p);
/// Curing, the blister cliff and graining together
double treadConditionGrip(double xi, double grain, double blister, const CureParams& cure);

struct PadParams {
    double capacity = 450.0;
    double heatShare = 0.08;
    /// Released, clamped (W/K)
    std::array<double, 2> contact{0.5, 4.0};
    /// At rest and per m/s (W/K)
    std::array<double, 2> air{3.0, 0.15};

    /// An endurance car's steel brakes' pad, or any other's
    static PadParams forCompound(bool enduranceSteel);
};

struct TyreHeatParams {
    double cSurf = 0.0;
    double cBulk = 0.0;
    double cCarcass = 0.0;
    double gSurfBulk = 0.0;
    double gBulkCarcass = 0.0;
    double gBandSurf = 0.0;
    double gBandBulk = 0.0;
    double gCarcassGas = 0.0;
    double gRimGas = 0.0;
    double cGas = 0.0;
    double cRim = 0.0;
    double discRimEmissivity = 0.0;
    double discRimArea = 0.0;
    std::array<double, 2> discRimConvection{};
    std::array<double, 2> rimAir{};
    std::array<double, 3> surfAir{};
    std::array<double, 2> carcassAir{};
    double road = 0.0;
    double treadHeatShare = 0.0;
    double fricToBulk = 0.0;
    double rollToBulk = 0.0;
    double hysteresis = 0.0;
    double surfaceHysteresis = 0.0;
    double rollReference = 0.0;
    double pressureRollingGain = 0.0;
    double coldPsi = 0.0;
    double coldReference = 0.0;
    double stretchPerPsi = 0.0;
    double optimalPsi = 0.0;
    CureParams cure;
    TreadConditionParams tread;
    PadParams pad;
};

struct TyreHeatInput {
    /// Right, centre, left as the bands run (W)
    std::array<double, 3> stripPower{};
    std::array<double, 3> shares{};
    double fz = 0.0;
    double wheelSpeed = 0.0;
    double carSpeed = 0.0;
    double ambient = 0.0;
    double track = 0.0;
    double heatScale = 1.0;
    double roadExtra = 0.0;
    double carcassExtra = 0.0;
    double rimExtra = 0.0;
    double discSurface = 0.0;
    double discCore = 0.0;
    double brakePower = 0.0;
};

struct TyreHeat {
    std::array<double, 3> surf{};
    std::array<double, 3> bulk{};
    double carcass = 0.0;
    double gas = 0.0;
    double rim = 0.0;
    double disc = 0.0;
    double pad = 0.0;
    double xiCure = 0.0;
    double grain = 0.0;
    double blister = 0.0;
    double gasMassRatio = 1.0;
    double leakPerS = 0.0;
    double pressurePsi = 0.0;
    double padInterface = 0.0;

    /// Sealed, uncured, every node at `tyreC`, the brake at `discC`
    static TyreHeat at(double tyreC, double discC, double coldPsi);
    void puncture(double leakPerS);
    /// `Σ C·T` of the tyre's nodes (J)
    double tyreHeat(const TyreHeatParams& p) const;
    /// The gas's mass at which the gauge reads 0
    double deflatedGasRatio(const TyreHeatParams& p) const;
};

/// One band's air cooling at `v` (W/K)
double bandAirConductance(const TyreHeatParams& p, double v);
/// Advances `c` by `dt`; the gauge pressure (psi)
double stepTyreHeat(TyreHeat& c, const TyreHeatParams& p, const TyreHeatInput& in, double dt);

} // namespace lcd::v4
