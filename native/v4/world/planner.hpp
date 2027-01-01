#pragma once

// What a V4 computer car can do and the speeds it plans with along its line (lc-ai's `planner.rs`, the web's
// `ggv.ts`, `speed-plan.ts` and `drive-plan.ts`): its limits against speed and the road's effective vertical
// gravity, the quasi-steady cornering, braking and traction passes, and the plan its driver tracks.
#include "v4/world/ai_track.hpp"
#include "v4/world/ggv_tables.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace lcd::v4 {

struct CarPhysicsConfig;

/// The planner's `G`
inline constexpr double kPlanG = 9.81;

/// What water on the road leaves of a table's grip, at 0, 10, ... 100 m/s (lc-ai's `WetShare`; made in
/// wet_plan)
struct WetShare {
    static constexpr std::size_t kPoints = 11;
    std::array<double, kPoints> lateralShare{};
    std::array<double, kPoints> brakingShare{};

    double lateral(double v) const;
    double braking(double v) const;
    /// This share times `share`
    WetShare ofIt(double share) const;
    bool operator==(const WetShare&) const = default;
};

/// `interp`: piecewise linear in `xs`, held at the ends (or carried on past the last on its last slope)
double interpTable(std::span<const double> xs, std::span<const double> ys, double x, bool extrapolateTail);

/// `CarLimits`: a car's limits against speed (m/s) and effective vertical gravity (m/s²), in m/s²
struct CarLimits {
    CarLimits(const GgvTable& table, double gripScale);
    /// The limits of `config` driving as model `modelId`, none for a car without a table of its own
    static std::optional<CarLimits> forConfig(const CarPhysicsConfig& config, std::string_view modelId,
                                              double gripScale);
    /// These limits with the full lock of `config`'s own road-wheel lock and wheelbase, where it gives them
    CarLimits withLockOf(const CarPhysicsConfig& config) const;
    CarLimits withFullPullOut(bool on) const;
    CarLimits onWater(const WetShare& share) const;
    /// On a dry road: what the pedals are measured against
    CarLimits dry() const;

    /// The tightest curvature a line may ask of the car
    double maxKappa() const { return lockKappa * 0.85; }
    double lateral(double v, double gEff) const;
    double braking(double v, double gEff) const;
    /// Forward acceleration at full throttle on level ground; 0 at top speed
    double traction(double v) const;
    /// At full throttle with `share` of the tyres' grip left along the road
    double driveOut(double v, double share) const;
    /// Where traction falls to 0 on level ground
    double topSpeedMs() const;

    const GgvTable* table;
    /// Share of the measured limits planned on (the driver's margin)
    double gripScale;
    /// Full-lock path curvature (1/m)
    double lockKappa;
    std::optional<WetShare> wet;
    bool fullPullOut = false;

private:
    double extraLoad(double gEff) const;
    double dryTractionGrip(double v) const;
    double muLat_;
    double muBrake_;
};

/// `PathGeometry`: a line's own curvature (1/m, + right) and each grid step's length along it (m)
struct PathGeometry {
    std::vector<double> kappa;
    std::vector<double> seg;
};

/// The curvature of the circle through a, b, c (1/m, + right), b at grid point `i`
double turnThrough(const AiTrack& t, std::size_t i, std::pair<double, double> a, std::pair<double, double> b,
                   std::pair<double, double> c);
/// `turnThrough` with the distances a to b (`d1`) and b to c (`d2`) known
double turnOn(const AiTrack& t, std::size_t i, std::pair<double, double> a, std::pair<double, double> b,
              std::pair<double, double> c, double d1, double d2);
/// `pathGeometry` (span 3): Menger curvature of (i-3, i, i+3), signed by the turn's side, lightly smoothed
PathGeometry pathGeometry(const AiTrack& t, std::span<const double> offsets);

struct SpeedPlan {
    /// Planned speed per grid point, traction included (m/s)
    std::vector<double> v;
    /// The cornering and braking limits only
    std::vector<double> vLimit;
    /// `vLimit` with no top speed in it
    std::vector<double> vOpen;
    double lapS = 0.0;
    PathGeometry geometry;
};

/// `planSpeeds`: the cornering limit per point, braking passes, then two rounds of traction and braking
SpeedPlan planSpeeds(const AiTrack& t, const CarLimits& limits, PathGeometry geometry);
/// What the corners and braking zones of `geometry` leave: `SpeedPlan::vOpen` alone
std::vector<double> openSpeeds(const AiTrack& t, const CarLimits& limits, const PathGeometry& geometry);

/// `AiDrivePlan`: what a computer car is asked to drive, per grid point
struct DrivePlan {
    /// `makeDrivePlan`: the line `offsets` (one a grid point) and its speeds on `limits`
    DrivePlan(const AiTrack& t, std::span<const double> offsets, CarLimits limits);
    DrivePlan(std::vector<double> n, std::vector<double> v, std::vector<double> vOpen,
              std::vector<double> vExpected, std::vector<double> kappa, std::vector<double> dnds,
              CarLimits limits, double lapS, double ds, double lengthM);

    /// Lateral offset (m, + right)
    std::vector<double> n;
    /// The speed the car may carry (m/s)
    std::vector<double> v;
    std::vector<double> vOpen;
    std::vector<double> vExpected;
    /// Path curvature (1/m, + right) and dn/ds
    std::vector<double> kappa;
    std::vector<double> dnds;
    CarLimits limits;
    double lapS;
    double ds;
    double lengthM;
};

/// Road gravity per point, into the road, along it (+ uphill) and across it (+ banked into the turn), m/s²
struct RoadGravity {
    std::vector<double> into;
    std::vector<double> along;
    std::vector<double> across;
    void read(const AiTrack& t, std::span<const double> kappa, std::size_t from, std::size_t to);
};

/// `DrivePlan` for the line of a plan made already, on other limits, a little at a time: the same to the bit
class PlanWork {
public:
    PlanWork(std::shared_ptr<const DrivePlan> line, CarLimits limits);
    /// Goes on for about `readings` of the car's limits; the plan, once done
    std::optional<DrivePlan> goOn(const AiTrack& t, std::size_t readings);
    const std::shared_ptr<const DrivePlan>& line() const { return line_; }

private:
    std::shared_ptr<const DrivePlan> line_;
    CarLimits limits_;
    double vTop_;
    std::vector<double> seg_;
    RoadGravity g_;
    std::vector<double> vLat_, vLimit_, vOpen_, v_;
    int part_ = 0;
    std::size_t at_ = 0;
};

} // namespace lcd::v4
