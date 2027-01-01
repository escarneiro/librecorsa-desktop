#pragma once

#include "v4/car_config.hpp"
#include "v4/kernels.hpp"
#include "v4/kinematics.hpp"

#include <array>
#include <optional>
#include <variant>

/// V4's suspension (lc-sim's `v4/suspension_v4.rs`, upstream revision 10): each axle's wishbone solved in 3D
/// from the car's hardpoints (or the bump table where it can't be), the heave inerter and the four-way
/// dampers
namespace lcd::v4 {

constexpr std::size_t kRiseKnots = 129;
constexpr double kLbjRiseRangeM = 0.13;
constexpr std::array<double, 2> kHeaveInerterBaseKg{30.0, 35.0};
constexpr double kHeaveInerterRefKg = 20.0;
constexpr double kMonocoqueTorsionNmPerDeg = 30000.0;
constexpr double kSpaceframeTorsionNmPerDeg = 22000.0;
constexpr double kTorsionDampingPerStiffnessS = 1.0 / 110.0;
constexpr double kBodyAccLimitMs2 = 200.0;

WishboneHardpoints wishboneHardpoints(const DoubleWishboneHardpoints& hp);

class WishboneAxleV4 {
public:
    static std::optional<WishboneAxleV4> create(const DoubleWishboneHardpoints& hp, bool steered,
                                                double rideM);
    const DoubleWishbone& wishbone() const { return dw_; }
    double rackPerRad() const { return rackPerRad_; }
    std::array<double, 2> riseRangeM() const { return {riseM_[0] - rideM_, riseM_[kRiseKnots - 1] - rideM_}; }
    std::array<double, 2> thetaForRise(double z) const;
    std::optional<CornerPose> solveCorner(double z, double rackM, bool isLeft, double loadedRadiusM,
                                          CornerKinematicsState& out) const;
    std::size_t solveAxle(const std::array<double, 2>& z, double nominalSteerRad, double trackWidthM,
                          const std::array<double, 2>& loadedRadiusM, AxleKinematicsState& out) const;

private:
    struct BumpRates {
        lcm::Vec3 dWc;
        lcm::Vec3 dC;
    };
    std::optional<BumpRates> bumpRates(const CornerPose& p, double rackM) const;

    DoubleWishbone dw_;
    lcm::Vec3 lcaAxis_;
    std::array<double, kRiseKnots> riseM_{};
    std::array<double, kRiseKnots> theta_{};
    double rideM_ = 0.0;
    double rackPerRad_ = 0.0;
    double toePerRack0_ = 0.0;
    double rockerPerM_ = 0.0;
    std::array<double, 2> upperMid_{};
    std::array<double, 2> lowerMid_{};
};

void joinSolidAxle(const std::array<double, 2>& z, double trackWidthM, AxleKinematicsState& out);
std::array<double, 2> solidAxleAt(double springBase, const std::array<double, 2>& ends);
double heaveInertanceKg(double baseKg, double pct);
double damperKneeScale(double pct);
Damper4Way cornerDamper(const DamperSettingsUnits& base, double knee, double reboundKnee, double mr,
                        double kneeScale);
constexpr double defaultTorsionNmPerDeg(bool hasHeaveSpring) {
    return hasHeaveSpring ? kMonocoqueTorsionNmPerDeg : kSpaceframeTorsionNmPerDeg;
}

struct HubAxleStep {
    std::array<double, 2> hubKg{};
    std::array<double, 2> compression{};
    std::array<double, 2> compressionVel{};
    std::array<double, 2> forceN{};
    std::array<Damper4Way, 2> damper{};
    std::array<Packer, 2> packer{};
    double inertanceKg = 0.0;
};
std::array<double, 2> stepHubAxle(const HubAxleStep& s, double h);

struct V4SuspensionSetup {
    std::array<double, 2> heaveInerterPct{};
    std::array<double, 2> damperKneePct{};
    bool operator==(const V4SuspensionSetup&) const = default;
};
struct V4SuspensionDynamics {
    std::array<double, 4> hardpointVelYPrev{};
    bool hardpointVelValid = false;
    std::array<double, 4> hardpointAccY{};
    std::array<double, 2> inertanceKg{};
    std::array<double, 2> inerterForceN{};
    bool operator==(const V4SuspensionDynamics&) const = default;
};

class TableAxleV4 {
public:
    TableAxleV4(const DoubleWishboneHardpoints& hp, double rideM);
    void solveAxle(const std::array<double, 2>& z, double nominalSteerRad, double trackWidthM,
                   const std::array<double, 2>& loadedRadiusM, AxleKinematicsState& out) const;

private:
    DoubleWishboneHardpoints hp_;
    double rideM_ = 0.0;
};

class AxleV4 {
public:
    AxleV4(const DoubleWishboneHardpoints& hp, bool steered, double rideM);
    const WishboneAxleV4* wishbone() const { return std::get_if<WishboneAxleV4>(&a_); }
    void solveAxle(const std::array<double, 2>& z, double nominalSteerRad, double trackWidthM,
                   const std::array<double, 2>& loadedRadiusM, AxleKinematicsState& out) const;

private:
    std::variant<WishboneAxleV4, TableAxleV4> a_;
};

struct V4SuspensionParams {
    std::array<AxleV4, 2> axles;
    std::array<double, 2> heaveInerterBaseKg{};
};
struct V4SuspensionState {
    std::optional<V4SuspensionParams> params;
    V4SuspensionSetup setup;
    V4SuspensionDynamics dynamics;
};

} // namespace lcd::v4
