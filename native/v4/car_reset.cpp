#include "v4/car_state.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <cmath>
#include <limits>

/// The car placed and settled on the ground (upstream's `vehicle/reset.rs`)
namespace lcd::v4 {

namespace {
constexpr std::size_t kSettlePinnedSteps = 300;
constexpr std::size_t kSettleBrakedSteps = 600;
constexpr double kPlacementGraceS = 1.0;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
} // namespace

void VehiclePhysics::reset(double x, double z, double yawRad, double speed, bool keepTyres, Ground& ground,
                           const WallQuery* walls) {
    const double cgHeight = config.chassis.cgHeight;
    const double probeY = 1e4;
    GroundHit hit;
    const double groundY = ground.at({x, z}, probeY, hit) ? hit.height : 0.0;
    const double pitch = exact::asin(staticPitchSin());
    const auto [gradeRad, bankRad] = roadAttitude(x, z, yawRad, groundY, hit, ground);
    quaternion.setFromEuler(pitch - gradeRad, yawRad, bankRad, EulerOrder::Yxz);
    position.set(x, groundY + cgHeight + rideHeightOffsetM, z);
    clearDynamicState();
    velocity.set(0.0, 0.0, 0.0);
    angularVelocity.set(0.0, 0.0, 0.0);
    prevVelocity.set(0.0, 0.0, 0.0);
    timeAccumulator = 0.0;
    gear = 1;
    shiftTimer = 0.0;
    pendingShift = 0;
    patternLockS = 0.0;
    manualShift.clear();
    sinceUpshiftS = std::numeric_limits<double>::infinity();
    sinceDownshiftS = std::numeric_limits<double>::infinity();
    limiterTimer = 0.0;
    if (ers2026) {
        ers2026->reset();
    }
    lapFromLine = false;
    standingStartLockout = speed <= 0.1 && config.ers.standingStartLockoutKmh.value_or(0.0) > 0.0;
    mguHPowerW = 0.0;
    engineOmega = config.engine.idleRpm * kRpm2Rads;
    turboBoostBar = 1.0;
    turboBoost = 0.0;
    std::fill(extraTurboBoosts.begin(), extraTurboBoosts.end(), 0.0);
    electricOnly = false;
    pitEvFired = false;
    engineGraceS = kPlacementGraceS;
    pitEvSteadyS = 0.0;
    pitEvPrevKmh = speed * 3.6;
    drsOpen = false;
    drsBlend = 0.0;
    drsRequested = false;
    drsQueue.reset();
    std::fill(drsArmedZones.begin(), drsArmedZones.end(), false);
    lastDrsZone.reset();
    trackProgress = kNaN;
    ersRunUpFillArmed = false;
    wallContactNow = false;
    mapAeroFrontN = 0.0;
    mapAeroRearN = 0.0;
    mapAeroDragN = 0.0;
    resetWingAeroLagState(wingAeroLag);
    wallPrevCg = position;
    wallPrevQuat = quaternion;
    if (!keepTyres || !tyreStateSane()) {
        setTyreBlanketState();
    }
    updateBasis();
    for (std::size_t i = 0; i < 4; ++i) {
        Vec3 p = wheels[i].hardpoint;
        p.applyQuaternion(quaternion).add(position);
        const double gy = ground.at({p.x, p.z}, p.y + kGroundProbeUpM, wheels[i].ground)
                              ? wheels[i].ground.height
                              : groundY;
        const bool isFront = wheels[i].isFront;
        const double r0 = tyreRadiusOf(wheels[i]);
        const double fz0 = staticCornerLoad(isFront);
        const double rate = tyreVerticalRate(wheels[i]);
        auto& w = wheels[i];
        const double ny = js::max(0.3, w.ground.normal.y);
        w.hubY = gy + (r0 - fz0 / rate) / ny;
        w.hubVy = 0.0;
        w.contactY = gy;
        w.slipRatio = 0.0;
        w.tanSlipAngle = 0.0;
        w.omega = 0.0;
        w.complianceRad = 0.0;
        w.camberComplianceRad = 0.0;
        w.rearToeComplianceRad = 0.0;
        w.twistRad = 0.0;
        w.twistSteerRad = kNaN;
    }
    const Vec3 up = ey;
    const double resetUpY = js::max(0.3, up.y);
    double dy = 0.0;
    for (const auto& w : wheels) {
        Vec3 p = w.hardpoint;
        p.applyQuaternion(quaternion).add(position);
        const std::array<double, 3> g{w.ground.normal.x, w.ground.normal.y, w.ground.normal.z};
        const double strutScale = roadNormalStrutScale(true, g, {up.x, up.y, up.z}, resetUpY);
        dy += w.hubY + w.staticHubDist / strutScale - p.y;
    }
    position.y += dy / 4.0;
    const bool savedAiLite = aiLitePhysics;
    aiLitePhysics = false;
    probeElapsedS = 0.0;
    const std::size_t substeps = kSubsteps;
    const double h = kFixedDt / static_cast<double>(substeps);
    const bool rolling = speed > 0.0;
    VehicleInputs hold;
    hold.brake = rolling ? 0.0 : 1.0;
    if (rolling) {
        gear = gearForSpeed(speed);
    }
    pinnedForSettle = true;
    for (std::size_t k = 0; k < kSettlePinnedSteps * substeps; ++k) {
        updateBasis();
        velocity.x = speed * ez.x;
        velocity.z = speed * ez.z;
        for (auto& w : wheels) {
            const double v = k == 0 ? speed : js::max(0.0, w.vx);
            w.omega = v / js::max(kMinRollingRadiusM, orJs(w.rollingRadius, 0.35));
        }
        if (rolling) {
            engineOmega = drivenOmega() * totalRatio();
        }
        substep(h, hold, true, h, true, ground, walls, nullptr);
        position.x = x;
        position.z = z;
        angularVelocity.y = 0.0;
    }
    pinnedForSettle = false;
    if (!rolling) {
        for (std::size_t k = 0; k < kSettleBrakedSteps * substeps; ++k) {
            substep(h, hold, true, h, true, ground, walls, nullptr);
        }
    }
    aiLitePhysics = savedAiLite;
    if (rolling) {
        updateBasis();
        const double hx = ez.x;
        const double hz = ez.z;
        const double hl = orJs(jsHypot(hx, hz), 1.0);
        const auto& wh = wheels;
        const double slope =
            (0.5 * (wh[0].contactY + wh[1].contactY) - 0.5 * (wh[2].contactY + wh[3].contactY)) / wheelbaseM;
        const double n = jsHypot(1.0, slope);
        velocity.set((speed * hx) / hl / n, (speed * slope) / n, (speed * hz) / hl / n);
        angularVelocity.set(0.0, 0.0, 0.0);
        const double vy = velocity.y;
        for (auto& w : wheels) {
            w.omega = speed / js::max(kMinRollingRadiusM, orJs(w.rollingRadius, 0.35));
            w.hubVy = vy;
            w.slipRatio = 0.0;
            w.tanSlipAngle = 0.0;
        }
        const double rpmNow = rpm();
        const double wgScale = clampTs(turboWastegateScale, 0.4, 1.0);
        turboBoost = config.engine.turbo ? js::min(config.engine.turbo->maxBoost * wgScale,
                                                   turboSteadyBoost(*config.engine.turbo, rpmNow))
                                         : 0.0;
        if (config.engine.extraTurbos) {
            const auto& extra = *config.engine.extraTurbos;
            for (std::size_t i = 0; i < extra.size(); ++i) {
                extraTurboBoosts[i] =
                    js::min(extra[i].maxBoost * wgScale, turboSteadyBoost(extra[i], rpmNow));
            }
        }
    } else {
        velocity.set(0.0, 0.0, 0.0);
        angularVelocity.set(0.0, 0.0, 0.0);
    }
    prevVelocity = velocity;
    rearKinKey.fill(kNaN);
    ffbSubframeLen = 0;
    ffbStepSum = 0.0;
    ffbStepSamples = 0;
    lastCmdSteerRad = kNaN;
    cmdSteerRateRadS = 0.0;
    updateOutputs(0.0);
}

std::pair<double, double> VehiclePhysics::roadAttitude(double x, double z, double yawRad, double groundY,
                                                       GroundHit& hit, Ground& ground) const {
    const double fx = exact::sin(yawRad);
    const double fz = exact::cos(yawRad);
    const double a = cgToFrontM;
    const double b = cgToRearM;
    const double tf = 0.5 * config.chassis.trackWidthFront;
    const double tr = 0.5 * config.chassis.trackWidthRear;
    const auto at = [&](double along, double left) {
        const double px = x + fx * along + fz * left;
        const double pz = z + fz * along - fx * left;
        return ground.at({px, pz}, groundY + kRoadAttitudeProbeUpM, hit) ? hit.height : groundY;
    };
    const double fl = at(a, tf);
    const double fr = at(a, -tf);
    const double rl = at(-b, tr);
    const double rr = at(-b, -tr);
    const double gradeRad = exact::atan2(0.5 * (fl + fr) - 0.5 * (rl + rr), a + b);
    const double bankRad = exact::atan2(0.5 * (fl + rl) - 0.5 * (fr + rr), tf + tr);
    const double lim = kRoadAttitudeMaxRad;
    return {clampTs(gradeRad, -lim, lim), clampTs(bankRad, -lim, lim)};
}

} // namespace lcd::v4
