#pragma once

#include "v4/car_config.hpp"

#include <array>
#include <optional>
#include <span>
#include <vector>

/// The body's plan for contact (lc-sim's `body_outline.rs`) and the plank's contact telemetry
/// (`plank_contact.rs`), upstream revision 10
namespace lcd::v4 {

struct OutlinePoint {
    double x = 0.0;
    double z = 0.0;
};
struct ContactBox {
    double halfLengthM = 0.0;
    double halfWidthM = 0.0;
    double centreAheadM = 0.0;
    double reachM = 0.0;
};
using BodyPlan = std::span<const std::array<double, 2>>;
ContactBox defaultContactBox();
ContactBox contactBoxOfOutline(std::span<const OutlinePoint> points);
std::vector<std::size_t> convexHullIndices(std::span<const OutlinePoint> pts);
constexpr std::size_t kOutlineEdgeStride = 3;
void writeOutlineEdges(std::span<const double> corners, std::size_t k, std::span<double> out);
std::vector<OutlinePoint> bodyOutline(const CarPhysicsConfig& cfg, const TyresCompoundData& tyres,
                                      std::optional<BodyPlan> plan);
ContactBox contactBoxOfBody(std::span<const OutlinePoint> outline, std::optional<BodyPlan> plan);
std::optional<ContactBox> contactBoxOfConfig(const CarPhysicsConfig& cfg, std::optional<BodyPlan> plan);

constexpr double kPlankFarM = 1.0;
constexpr std::size_t kPlankOutlineMax = 10;
struct PlankOutlineTelemetry {
    double count = 0.0;
    std::array<double, 3 * kPlankOutlineMax> points{};
    std::array<double, kPlankOutlineMax> skid{};
    std::array<double, kPlankOutlineMax> minClearanceM{filled(kPlankFarM)};
    std::array<double, kPlankOutlineMax> contactS{};

private:
    static constexpr std::array<double, kPlankOutlineMax> filled(double v) {
        std::array<double, kPlankOutlineMax> a{};
        a.fill(v);
        return a;
    }
};
struct PlankContactTelemetry {
    double count = 0.0;
    std::array<double, 12> points{};
    double halfWidthM = 0.0;
    std::array<double, 4> peakN{};
    std::array<double, 4> workJ{};
    std::array<double, 4> contactS{};
    std::array<double, 4> minClearanceM{kPlankFarM, kPlankFarM, kPlankFarM, kPlankFarM};
    double spanS = 0.0;
    std::optional<PlankOutlineTelemetry> outline;
};
void mergePlankContact(PlankContactTelemetry& into, const PlankContactTelemetry& from);
void mergePlankOutline(PlankOutlineTelemetry& into, const PlankOutlineTelemetry& from);
void drainPlankContact(PlankContactTelemetry& w);
PlankContactTelemetry copyPlankContact(const PlankContactTelemetry& w);

} // namespace lcd::v4
