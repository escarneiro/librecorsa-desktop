#pragma once

#include "v4/car_config.hpp"

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <vector>

/// The double wishbone's and the strut's kinematics (lc-sim's `suspension_kinematics.rs`, upstream revision
/// 10): a table of 129 knots over ±160 mm of bump built once, read by `solveCornerKinematics3d`
namespace lcd::v4 {

using Vec3a = std::array<double, 3>;

enum class KinematicsGeometry { F1, Gt3 };
struct DoubleWishboneOptions {
    KinematicsGeometry geometry = KinematicsGeometry::F1;
    std::optional<double> staticCasterTrailM;
    std::optional<double> rockerProgressivityPerM;
    bool isStrut = false;
};

struct BumpLut {
    std::vector<double> data;
    double kpi0 = 0.0;
    double svicPitchSlope = 0.0;
    double uCarX = 0.0;
    double uCarY = 0.0;
    double lCarX = 0.0;
    double lCarY = 0.0;
    double invDy0Dz0 = 0.0;
    double armSq = 0.0;
    double tieRodLenSq = 0.0;
};

struct DoubleWishboneHardpoints {
    Vec3a carTopFront{};
    Vec3a carTopRear{};
    Vec3a carBottomFront{};
    Vec3a carBottomRear{};
    Vec3a tyreTop{};
    Vec3a tyreBottom{};
    Vec3a carSteer{};
    Vec3a tyreSteer{};
    double tieRodLengthM = 0.0;
    double rackTravelPerSteerRad = 1.0;
    std::optional<double> tieRodLeverageScale;
    Actuation actuation = Actuation::PullRod;
    double rockerProgressivityPerM = 0.0;
    double staticCasterTrailM = 0.0;
    bool isStrut = false;
    /// Shared between copies, as the Rust's `Arc`
    std::shared_ptr<const BumpLut> lut;
};

struct CornerKinematicsState {
    Vec3a tyreTop{};
    Vec3a tyreBottom{};
    double dynamicCamberDeltaRad = 0.0;
    double uprightCamberRad = 0.0;
    double bumpSteerToeInRad = 0.0;
    double roadSteerRad = 0.0;
    double wheelSteerRad = 0.0;
    double kpiRad = 0.0;
    double casterRad = 0.0;
    double casterTrailM = 0.0;
    double scrubRadiusM = 0.0;
    double kingpinScrubM = 0.0;
    double kingpinTrailM = 0.0;
    double motionRatioNorm = 1.0;
    double tieRodLeverageNorm = 1.0;
    double contactInboardPerBump = 0.0;
    double contactForwardPerBump = 0.0;
    double hubInboardPerBump = 0.0;
    double hubForwardPerBump = 0.0;
    double steerHubDropM = 0.0;
    std::array<double, 2> fvic{1.6, 0.05};
    double svicPitchSlope = 0.0;
};

struct AxleKinematicsState {
    CornerKinematicsState left;
    CornerKinematicsState right;
    double rollCentreHeightM = 0.0;
    double rollCentreLatOffsetM = 0.0;
    double antiPitchFraction = 0.0;
};

DoubleWishboneHardpoints buildDoubleWishboneHardpoints(std::optional<std::span<const Vec3a>> raw,
                                                       bool isFront, std::optional<Actuation> actuation,
                                                       const DoubleWishboneOptions& options);
void solveCornerKinematics3d(const DoubleWishboneHardpoints& hp, double zBumpM, double nominalSteerRad,
                             bool isLeft, double loadedRadiusM, CornerKinematicsState& out);
void solveAxleKinematics3d(const DoubleWishboneHardpoints& hp, double zBumpLeftM, double zBumpRightM,
                           double nominalSteerRad, double trackWidthM, double loadedRadiusLeftM,
                           double loadedRadiusRightM, AxleKinematicsState& out);

} // namespace lcd::v4
