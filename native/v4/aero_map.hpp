#pragma once

#include "v4/car_config.hpp"
#include "v4/lut.hpp"

#include <array>
#include <memory>
#include <optional>
#include <vector>

/// V4's air (lc-sim's `v4/aero_v4.rs`, upstream revision 10): the car's wings and floor sampled once into a
/// map over both ride heights, yaw and roll (21 × 21 × 7 × 5 nodes of float32), read by interpolation in 4D
namespace lcd::v4 {

constexpr std::size_t kRhKnots = 21;
constexpr std::size_t kYawKnots = 7;
constexpr std::size_t kRollKnots = 5;
constexpr double kRollMaxRad = 0.12;
constexpr std::array<double, 2> kWingClickDeg{0.5, 1.0};

struct AeroSample4D {
    double clAFront = 0.0;
    double clARear = 0.0;
    double cdA = 0.0;
    double cdAY = 0.0;
    double cyASide = 0.0;
    double cmYawA = 0.0;
    double floorStallFraction = 0.0;
    std::array<double, 3> frontFlap{};
    std::array<double, 3> rearFlap{};
};

struct AeroAxis {
    double lo = 0.0;
    double step = 0.0;
    std::size_t n = 0;
    static AeroAxis of(double lo, double hi, std::size_t n);
    double at(std::size_t i) const { return lo + step * static_cast<double>(i); }
    std::pair<std::size_t, double> locate(double x) const;
};

class AeroMap4D {
public:
    static constexpr std::size_t kOut = 13;
    using Node = std::array<float, kOut>;

    static AeroMap4D fromConfig(const CarPhysicsConfig& cfg);
    bool retargets(double frontTargetM, double rearTargetM) const;
    bool retrims(const std::array<double, 2>& trimDeg) const;
    void retarget(double frontTargetM, double rearTargetM);
    std::array<double, 2> trimDeg() const { return trimDeg_; }
    /// Each venturi floor's stall height and whether it was made up
    std::vector<std::pair<double, bool>> floorStallHeights() const;
    void setTrimDeg(const std::array<double, 2>& trimDeg);
    AeroSample4D evaluateExact(double rhF, double rhR, double yawRad, double rollRad) const;
    AeroSample4D sample(double rhF, double rhR, double yawRad, double rollRad) const;

    AeroAxis rhFront;
    AeroAxis rhRear;
    AeroAxis yaw;
    AeroAxis roll;

private:
    struct Element {
        WingName name{};
        HeightRef heightRef{};
        double area = 0.0;
        double positionZ = 0.0;
        double angleDeg = 0.0;
        double dragY = 0.0;
        Lut aoaCl;
        Lut aoaCd;
        Lut ghCl;
        Lut ghCd;
        std::optional<Lut> yawCl;
        std::optional<Lut> yawCd;
        std::optional<std::array<double, 2>> drs;
        double rhStallM = 0.0;
        bool synthStall = false;
    };
    static std::size_t index(std::size_t iy, std::size_t ir, std::size_t jf, std::size_t jr);
    void resample();

    std::vector<Node> nodes_;
    std::vector<Element> elements_;
    std::array<double, 2> trimDeg_{};
    std::array<double, 2> targets_{};
    double wheelbaseM_ = 0.0;
    double cgToRearM_ = 0.0;
    double staticRakeDeg_ = 0.0;
    double bodyFrontClA_ = 0.0;
    double bodyRearClA_ = 0.0;
    double bodyCdA_ = 0.0;
    double bodyDragY_ = 0.0;
    double sideSlopeArea_ = 0.0;
    double sidePosZ_ = 0.0;
};

struct V4AeroState {
    /// Shared between copies of the car, as the Rust's `Arc`
    std::shared_ptr<const AeroMap4D> map;
    std::array<double, 2> clicks{};
    std::optional<std::array<double, 2>> clickDeg;
    std::array<double, 2> packageDeg{};
    std::array<double, 4> lag{};
    bool lagStarted = false;
    double rhRearPrev = 0.0;
    bool rhRearValid = false;
    double floorStallFraction = 0.0;
    double diffuserVelMs = 0.0;
    double sideN = 0.0;
    double yawMomentNm = 0.0;

    std::array<double, 2> trimDeg() const {
        const auto click = clickDeg.value_or(kWingClickDeg);
        return {packageDeg[0] + clicks[0] * click[0], packageDeg[1] + clicks[1] * click[1]};
    }
    void clearDynamic() {
        lag = {};
        lagStarted = false;
        rhRearValid = false;
        floorStallFraction = 0.0;
        diffuserVelMs = 0.0;
        sideN = 0.0;
        yawMomentNm = 0.0;
    }
};

} // namespace lcd::v4
