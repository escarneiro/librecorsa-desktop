#pragma once

#include "v4/lc_math.hpp"

#include <array>
#include <optional>

/// lc-sim's V4 kernels (`kernels/`, upstream revision 10): slip relaxation, the heave axle with its inerter,
/// the engine-to-gearbox torsion, the Salisbury differential and the wishbone solved in 3D
namespace lcd::v4 {

// relaxation.rs
struct RelaxationLengths {
    double sigmaLongM = 0.0;
    double sigmaLatM = 0.0;
};
struct SlipTargets {
    std::array<double, 4> slipLongSs{};
    std::array<double, 4> slipLatSs{};
    std::array<double, 4> vRegMs{};
};
inline double relax(double prev, double steady, double factor) {
    return steady + (prev - steady) * factor;
}
double relaxationFactor(double vReg, double dt, double sigma);
struct ContactSlipLag {
    std::array<double, 4> slipLong{};
    std::array<double, 4> slipLat{};
    void step(const SlipTargets& targets, const std::array<RelaxationLengths, 4>& lengths, double dt);
    bool operator==(const ContactSlipLag&) const = default;
};

// inerter.rs
struct Damper4Way {
    double bumpSlow = 0.0;
    double bumpFast = 0.0;
    double bumpKneeMs = 0.0;
    double reboundSlow = 0.0;
    double reboundFast = 0.0;
    double reboundKneeMs = 0.0;
    double force(double v) const;
    double secant(double v) const { return v == 0.0 ? bumpSlow : force(v) / v; }
};
struct Packer {
    double gapM = 0.0;
    double k = 0.0;
    double c = 0.0;
};
struct InerterCornerParams {
    double unsprungKg = 0.0;
    double springK = 0.0;
    double tyreK = 0.0;
    Damper4Way damper;
    Packer packer;
};
struct HeaveAxleState {
    std::array<double, 2> x{};
    std::array<double, 2> v{};
};
struct HeaveAxleInputs {
    std::array<double, 2> roadM{};
    std::array<double, 2> forceN{};
};
std::array<double, 2> solveSym2(double a, double o, double d, const std::array<double, 2>& r);
struct HeaveAxle {
    std::array<InerterCornerParams, 2> corners{};
    double inertanceKg = 0.0;
    std::array<std::array<double, 2>, 2> massMatrix() const;
    double massDet() const;
    void step(HeaveAxleState& st, const HeaveAxleInputs& inp, double dt) const;
    double energy(const HeaveAxleState& st, const std::array<double, 2>& roadM) const;
};

// driveline.rs
struct TorsionalParams {
    double iEng = 0.0;
    double iGb = 0.0;
    double kNmPerRad = 0.0;
    double cNmsPerRad = 0.0;
    double naturalFrequencyHz() const;
    static double stiffnessForFrequency(double iEng, double iGb, double fHz);
};
struct TorsionalState {
    double omegaEng = 0.0;
    double omegaGb = 0.0;
    double twistRad = 0.0;
    bool operator==(const TorsionalState&) const = default;
};
class TorsionalStepper {
public:
    TorsionalStepper() = default;
    TorsionalStepper(const TorsionalParams& p, double dt);
    const TorsionalParams& params() const { return p_; }
    void step(TorsionalState& st, double tEng, double tGb) const;
    double energy(const TorsionalState& st) const;
    double modeEnergy(const TorsionalState& st) const;

private:
    TorsionalParams p_;
    double dt_ = 0.0;
    double s_ = 0.0;
    std::array<std::array<double, 2>, 2> inv_{};
};
struct SalisburyParams {
    double preloadNm = 0.0;
    double muEff = 0.0;
    double nFaces = 0.0;
    double rEffM = 0.0;
    double rRampM = 0.0;
    double rampPowerDeg = 0.0;
    double rampCoastDeg = 0.0;
    double iLeft = 0.0;
    double iRight = 0.0;
};
enum class DiffMode { Open, Slipping, Locked };
struct DiffState {
    double omegaLeft = 0.0;
    double omegaRight = 0.0;
    double deltaOmega() const { return omegaLeft - omegaRight; }
    bool operator==(const DiffState&) const = default;
};
struct DiffInputs {
    double tIn = 0.0;
    double tExtLeft = 0.0;
    double tExtRight = 0.0;
    double tActiveClamp = 0.0;
};
struct DiffStep {
    DiffMode mode = DiffMode::Open;
    double capacityNm = 0.0;
    double transferNm = 0.0;
};
class SalisburyDiff {
public:
    SalisburyDiff() = default;
    explicit SalisburyDiff(const SalisburyParams& p);
    const SalisburyParams& params() const { return p_; }
    double lockCapacity(double tIn, double tActiveClamp) const;
    DiffStep step(DiffState& st, const DiffInputs& inp, double dt) const;

private:
    SalisburyParams p_;
    double gainPower_ = 0.0;
    double gainCoast_ = 0.0;
    double iRel_ = 0.0;
};

// kinematics.rs: the wishbone solved in 3D from the arm's angle
struct WishboneHardpoints {
    lcm::Vec3 carTopFront;
    lcm::Vec3 carTopRear;
    lcm::Vec3 carBottomFront;
    lcm::Vec3 carBottomRear;
    lcm::Vec3 tyreTop;
    lcm::Vec3 tyreBottom;
    lcm::Vec3 carSteer;
    lcm::Vec3 tyreSteer;
    lcm::Vec3 springLower;
    lcm::Vec3 springUpper;
    double staticCamberRad = 0.0;
    double staticToeInRad = 0.0;
};
constexpr std::size_t kWishboneConstraints = 8;
struct CornerPose {
    lcm::Vec3 lbj;
    lcm::Vec3 ubj;
    lcm::Vec3 tro;
    lcm::Vec3 wheelCenter;
    lcm::Vec3 axle;
    lcm::Vec3 contact;
    double camberRad = 0.0;
    double toeInRad = 0.0;
    double kpiRad = 0.0;
    double casterRad = 0.0;
    double scrubM = 0.0;
    double trailM = 0.0;
    double springLengthM = 0.0;
    double motionRatio = 0.0;
    double toePerRack = 0.0;
    lcm::Vec3 contactPerRack;
    lcm::Vec3 rotationPerRack;
    double rackLoadN(const lcm::Vec3& force, const lcm::Vec3& moment) const {
        return force.dot(contactPerRack) + moment.dot(rotationPerRack);
    }
};
/// The three rows' solve by their cross products, and the upright's spin from two edges' speeds
std::optional<lcm::Vec3> solve3(const std::array<lcm::Vec3, 3>& r, const std::array<double, 3>& rhs);
lcm::Vec3 omegaFromEdges(const lcm::Vec3& a, const lcm::Vec3& va, const lcm::Vec3& b, const lcm::Vec3& vb);
class DoubleWishbone {
public:
    static std::optional<DoubleWishbone> create(const WishboneHardpoints& hp);
    const WishboneHardpoints& hardpoints() const { return hp_; }
    std::optional<double> lcaAngleForLbjRise(double riseM) const;
    std::optional<CornerPose> solve(double theta, double rackM, double loadedRadiusM) const;
    std::array<double, kWishboneConstraints> residuals(const CornerPose& pose, double rackM) const;

private:
    WishboneHardpoints hp_;
    lcm::Vec3 lcaAxis_;
    std::array<double, kWishboneConstraints> lengths_{};
    bool ubjPosSide_ = false;
    bool troPosSide_ = false;
    lcm::Vec3 wheelCenterLocal_;
    lcm::Vec3 axleLocal_;
    double lbjRiseA_ = 0.0;
    double lbjRiseB_ = 0.0;
};

} // namespace lcd::v4
