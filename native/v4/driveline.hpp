#pragma once

#include "v4/kernels.hpp"

#include <array>
#include <optional>

/// V4's driveline (lc-sim's `v4/driveline_v4.rs`, upstream revision 10): engine, gearbox, the differential's
/// two flanges and the half-shafts as springs, solved together with the clutch and the brakes by sequential
/// impulses
namespace lcd::v4 {

constexpr double kPumpingPa = 1.0e5;
constexpr double kPumpingShare = 0.22;
constexpr double kUpshiftRampS = 0.08;
constexpr std::size_t kV4DrivelineIterations = 16;
double openThrottleDragNm(double closedNm, std::optional<double> sizeL);
double torsionFrequencyHz(double totalMassKg);
double effectiveRampDeg(double coeff, double rampDeg);

struct DrivelineV4Params {
    TorsionalParams torsion;
    double iFlange = 0.0;
    double kHalf = 0.0;
    double cHalf = 0.0;

    static DrivelineV4Params forCar(double engineInertia, double totalMassKg, double drivenWheelInertia,
                                    std::optional<std::array<double, 2>> halfshaft);
    SalisburyDiff salisbury(double preloadNm, double power, double coast, double faces, double rampPowerDeg,
                            double rampCoastDeg) const;
};

struct DrivelineV4State {
    double omegaGb = 0.0;
    std::array<double, 2> omegaFlange{};
    double twistEg = 0.0;
    std::array<double, 2> twistHalf{};
    double omegaEngEnd = 0.0;
    std::array<double, 2> omegaWheelEnd{};
    bool valid = false;
    DiffMode mode = DiffMode::Open;
    double capacityNm = 0.0;
    double diffTransferNm = 0.0;
    double clutchTorqueNm = 0.0;
    double shaftTorqueNm = 0.0;
    std::array<double, 2> halfTorqueNm{};
    bool operator==(const DrivelineV4State&) const = default;
};

struct DrivelineV4Input {
    double h = 0.0;
    double omegaEng = 0.0;
    double tEng = 0.0;
    double ratio = 0.0;
    double clutchCapNm = 0.0;
    std::array<std::size_t, 2> driven{};
    std::array<double, 4> wheelOmega{};
    std::array<double, 4> wheelFree{};
    std::array<double, 4> wheelInertia{};
    std::array<double, 4> brakeNm{};
    double tActiveClamp = 0.0;
};

struct DrivelineV4Output {
    double omegaEng = 0.0;
    std::array<double, 4> wheelOmega{};
    std::array<double, 2> driveTorqueNm{};
};

TorsionalState cnPairStep(const TorsionalParams& p, const TorsionalState& st, double tEng, double tGb,
                          double h);
DrivelineV4Output solveDrivelineV4(const DrivelineV4Params& p, DrivelineV4State& st,
                                   const DrivelineV4Input& inp, const SalisburyDiff& diff);

} // namespace lcd::v4
