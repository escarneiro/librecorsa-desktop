#pragma once

#include "v4/slide.hpp"

#include <array>
#include <optional>
#include <utility>

/// Physics V4's belt (upstream's `v4/belt.rs`): the tread band as a rigid ring on the sidewall, six degrees
/// of freedom against the rim (x, y, z, roll, wind-up, yaw) each on its own spring and damper, the springs
/// set by the live inflation pressure, with the spinning ring's roll–yaw precession. Frame: the wheel
/// carrier's on the contact plane, x along the heading, y to its left, z along the road's normal. Every axis
/// is semi-implicit with implicit damping and a half-implicit spring; roll and yaw are one 2 × 2 system.
namespace lcd::v4 {

inline constexpr double kBeltMassShare = 0.7;
inline constexpr double kBeltDampingRatio = 0.08;
inline constexpr double kBeltFrequencyLeast = 51.5;
inline constexpr double kBeltFrequencyMost = 84.5;
inline constexpr double kBeltImplicit = 0.5;
inline constexpr double kCollapseShare = 0.4;
inline constexpr double kPressureScaleLeast = 0.20;
inline constexpr double kPressureScaleMost = 1.45;
inline constexpr std::array<double, 6> kPressureSensitivity{0.6, 0.9, 1.0, 0.8, 0.5, 0.8};

/// The base natural frequency (Hz) of a tyre whose sidewall is `aspect` of its tread's width tall
double baseFrequency(double aspect);
/// A spring's scaling with the pressure: `clamp((1 + c p_rel) · collapse, 0.20, 1.45)`
double pressureScale(double pressurePsi, double optimalPsi, double sensitivity);

struct BeltParams {
    double mass = 0.0;
    /// About the heading, the spin axis and the normal (kg m²)
    std::array<double, 3> inertia{};
    /// At the optimum pressure: x, y, z (N/m), roll, pitch, yaw (N m/rad)
    std::array<double, 6> k0{};
    std::array<double, 6> c{};
    double baseFrequency = 0.0;

    static BeltParams forTyre(double radius, double rimRadius, double width, std::optional<double> tyreMass,
                              TyreConstruction construction);
    std::array<double, 6> masses() const;
    std::array<double, 6> naturalFrequencies(double pressurePsi, double optimalPsi) const;
    /// `1/k_y + r_l²/k_roll` (m/N)
    double lateralCompliance(double loadedRadius) const;
    double lateralFrequency() const;
    /// The lateral and roll springs by `f`, their dampers by `√f`
    void scaleLateral(double f);
    std::array<double, 6> stiffness(double pressurePsi, double optimalPsi) const;
};

struct BeltLoads {
    std::array<double, 3> force{};
    /// Roll, wind-up, yaw (N m)
    std::array<double, 3> moment{};

    /// A patch force at `loadedRadius` under the belt's centre, with the patch's own moments
    static BeltLoads atPatch(double fx, double fy, double fz, double loadedRadius, double mx, double mz);
};

struct RimReaction {
    double fx = 0.0;
    double fy = 0.0;
    double fz = 0.0;
    double mx = 0.0;
    double my = 0.0;
    double mz = 0.0;
};

/// How the patch's grip follows the belt's own motion at the patch
struct PatchCoupling {
    /// N s/m
    double cLong = 0.0;
    double cLat = 0.0;
    /// The rolling radius and the loaded one (m)
    double rRoll = 0.0;
    double rLoaded = 0.0;
};

/// The belt's longitudinal step as a line in the rim's spin change over it
struct LongitudinalLink {
    double omega = 0.0;
    std::array<double, 2> vel{};
    std::array<double, 2> angVel{};
    std::array<double, 2> torque{};
};

struct Belt {
    std::array<double, 3> disp{};
    /// Roll, wind-up, yaw (rad)
    std::array<double, 3> rot{};
    std::array<double, 3> vel{};
    std::array<double, 3> angVel{};

    RimReaction rimReaction(const BeltParams& p, const std::array<double, 6>& k) const;
    /// The belt's velocity correction at the patch
    std::array<double, 2> patchVelocity(double rollingRadius, double loadedRadius) const;
    RimReaction step(const BeltParams& p, const std::array<double, 6>& k, const BeltLoads& loads,
                     double omega, double dt, const PatchCoupling& pc = {});
    /// The radial and lateral axes stepped, the longitudinal pair left as a line for the rim's own step
    std::pair<RimReaction, std::optional<LongitudinalLink>> stepRim(const BeltParams& p,
                                                                    const std::array<double, 6>& k,
                                                                    const BeltLoads& loads, double omega,
                                                                    double dt, const PatchCoupling& pc);
    LongitudinalLink longitudinalLink(const BeltParams& p, const std::array<double, 6>& k,
                                      const BeltLoads& loads, double omega, double dt,
                                      const PatchCoupling& pc) const;
    void finishLongitudinal(const LongitudinalLink& link, double omega, double dt);
    double energy(const BeltParams& p, const std::array<double, 6>& k) const;
};

} // namespace lcd::v4
