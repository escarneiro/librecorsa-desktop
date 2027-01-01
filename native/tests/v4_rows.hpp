#pragma once

// What the tests of physics V4 against upstream's Rust read of a car: its whole state as one row of numbers,
// in the order `native/tools/v4-reference` writes it, the row's running hash, and the world's flat ground
#include "sim/ground.hpp"
#include "v4/car_state.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace lcd::v4test {

inline constexpr std::size_t kBody = 67;
inline constexpr std::size_t kWheel = 154;
inline constexpr std::size_t kLayerNone = 65535;

inline void add(std::vector<double>& o, const v4::Vec3& v) {
    o.insert(o.end(), {v.x, v.y, v.z});
}
template <std::size_t N> inline void add(std::vector<double>& o, const std::array<double, N>& a) {
    o.insert(o.end(), a.begin(), a.end());
}
inline double b(bool x) {
    return x ? 1.0 : 0.0;
}

/// The whole state, in the order of the Rust tool's `row`
inline std::vector<double> rowOf(v4::VehiclePhysics& v, double pullMean) {
    std::array<double, 3> hit{};
    v.drainEvents([&](const v4::VehicleEvent& e) {
        if (e.kind == v4::VehicleEvent::Kind::WallImpact && e.speedMs > hit[0]) {
            hit = {e.speedMs, e.localX, e.localZ};
        }
    });
    std::vector<double> o;
    o.reserve(kBody + 4 * kWheel);
    add(o, v.position);
    o.insert(o.end(), {v.quaternion.x, v.quaternion.y, v.quaternion.z, v.quaternion.w});
    add(o, v.velocity);
    add(o, v.angularVelocity);
    o.insert(o.end(), {v.chassisTwistRad, v.chassisTwistVelRadS});
    o.insert(o.end(), {static_cast<double>(v.gear), v.engineOmega, v.icePlate, v.turboBoost});
    for (std::size_t i = 0; i < 4; ++i) {
        o.push_back(i < v.extraTurboBoosts.size() ? v.extraTurboBoosts[i] : 0.0);
    }
    o.insert(o.end(),
             {v.clutchEngagement, v.clutchSlipNorm, v.lsdLockTorque, v.shaftTwistMeanRad,
              v.shaftTwistHalfDiffRad, v.dynamicBrakeBias, v.iceMechanicalPowerW, v.driveshaftPowerW});
    o.insert(o.end(), {v.shiftTimer, v.limiterTimer, v.sinceUpshiftS, v.sinceDownshiftS,
                       static_cast<double>(v.pendingShift)});
    o.push_back(b(v.stall.stalled()));
    o.insert(o.end(), {v.rideFront, v.rideRear, v.aeroDownN, v.aeroFrontN, v.aeroDragN, v.aeroYawDeg});
    o.insert(o.end(), {v.telemetry.ffbTorqueNorm, pullMean});
    o.push_back(b(v.wallContactNow));
    o.push_back(v.wallContactPeakMs);
    o.push_back(b(v.wallContactStep));
    o.push_back(v.wallImpactStep);
    add(o, hit);
    o.insert(o.end(), {v.telemetry.lonG, v.telemetry.latG});
    add(o, v.force);
    add(o, v.torque);
    add(o, v.bodySpecificForce);
    o.insert(o.end(), {v.fuelKg, v.totalMassKg, v.maxSteerRad, v.airDensity});
    REQUIRE(o.size() == kBody);
    for (const v4::WheelState& w : v.wheels) {
        const std::size_t from = o.size();
        add(o, w.hardpoint);
        o.insert(o.end(), {w.staticHubDist, w.springPreload});
        add(o, w.hardpointWorld);
        add(o, w.hardpointVel);
        const GroundHit& g = w.ground;
        const SurfaceTraits& p = g.traits;
        o.insert(o.end(), {g.height, g.normal.x, g.normal.y, g.normal.z, static_cast<double>(g.surface),
                           g.grip, static_cast<double>(g.layer)});
        o.insert(o.end(), {p.grip, p.wetGrip, p.drag, p.bumpHeight, p.bumpLength, p.bumpRise, p.rumble});
        o.push_back(b(p.onTrack));
        o.push_back(p.highest);
        o.push_back(b(w.grounded));
        o.insert(o.end(), {w.contactY, w.hubY, w.hubVy, w.compression, w.compressionVel, w.suspensionForce,
                           w.bumpStopTravel});
        o.insert(o.end(),
                 {w.deflection, w.loadedRadius, w.rollingRadius, w.patchHalfLengthM, w.verticalRate, w.fz});
        const v4::KerbHitState& k = w.kerbHit;
        o.insert(o.end(), {k.loadFastN, k.loadMeanN, k.hitN, k.hitPowN2, k.hitRateHz, k.sinceHitS});
        o.push_back(b(k.armed));
        o.insert(o.end(), {k.sinceFeltS, k.feltRun});
        o.push_back(b(k.feltArmed));
        o.insert(o.end(), {w.fx, w.fy, w.mz, w.mzRack, w.mzTwist, w.mzTwistRack, w.twistRad, w.twistSteerRad,
                           w.mx, w.gyroSteerNm});
        o.insert(o.end(),
                 {w.omega, w.rotationRad, w.steerRad, w.toeRad, w.complianceRad, w.camberComplianceRad,
                  w.rearToeComplianceRad, w.casterTrailM, w.scrubRadiusM, w.camberLeftRad});
        o.insert(o.end(), {w.slipRatio, w.tanSlipAngle, w.slipAngleRad, w.slipOfPeak, w.peakSlipAngleRad,
                           w.peakBrakeSlipRatio, w.peakDriveSlipRatio, w.circleFraction});
        o.insert(o.end(), {w.corneringStiffness, w.muY, w.muX, w.gripState, w.thermalGrip, w.conditionGrip,
                           w.vx, w.vy, w.slipVelX});
        add(o, w.bandLoadShares);
        add(o, w.bandTempsC);
        add(o, w.bandFlashC);
        add(o, w.bandCoreTempsC);
        add(o, w.bandCarcassTempsC);
        o.insert(o.end(), {w.surfaceTempC, w.flashTempC, w.coreTempC, w.rimTempC, w.gasTempC});
        add(o, w.bandWear);
        o.push_back(w.wear);
        for (const float x : w.circumferentialWear) {
            o.push_back(static_cast<double>(x));
        }
        o.insert(o.end(), {w.flatSpotSeverity, w.grainLevel, w.blisterLevel, w.dirtyLevel});
        add(o, w.bandHeatHistoryKs);
        add(o, w.bandWearGrip);
        add(o, w.bandHeatGrip);
        o.insert(o.end(), {w.flatSpotRadiusDropM, w.coldPressurePsi, w.pressurePsi});
        const v4::BrakeDiscState& d = w.brakeDisc;
        o.insert(o.end(), {d.surfaceTempC, d.coreTempC, d.padGlazingFactor, d.muFactor, d.discThicknessMm,
                           d.initialThicknessMm});
        o.insert(o.end(), {w.brakePressure, w.brakeFrictionTorqueNm, w.brakeTorqueNm, w.driveTorqueNm});
        REQUIRE(o.size() - from == kWheel);
    }
    return o;
}

/// FNV-1a over the numbers' bits, the lowest byte first; NaNs as the canonical one
inline std::uint64_t fold(std::uint64_t hash, const std::vector<double>& numbers) {
    for (const double x : numbers) {
        const std::uint64_t bitsOf =
            std::isnan(x) ? 0x7ff8'0000'0000'0000ULL : std::bit_cast<std::uint64_t>(x);
        for (int k = 0; k < 8; ++k) {
            hash ^= (bitsOf >> (8 * k)) & 0xffU;
            hash *= 0x0000'0100'0000'01b3ULL;
        }
    }
    return hash;
}

inline std::string full(double x) {
    char s[32];
    std::snprintf(s, sizeof s, "%.17g", x);
    return s;
}

inline std::string hex(std::uint64_t h) {
    char s[17];
    std::snprintf(s, sizeof s, "%016llx", static_cast<unsigned long long>(h));
    return s;
}

/// Where a row first differs from the Rust's, as "body 12" or "wheel 2, 40"
inline std::string placeOf(std::size_t at) {
    if (at < kBody) {
        return "body " + std::to_string(at);
    }
    return "wheel " + std::to_string((at - kBody) / kWheel) + ", " + std::to_string((at - kBody) % kWheel);
}

/// The world's flat ground (lc-track's `FlatGroundQuery`): level road at 0, in no layer
class WorldFlat : public Ground {
public:
    bool at(GroundPoint /*place*/, double from, GroundHit& hit) override {
        if (0.0 > from) {
            return false;
        }
        hit.height = 0.0;
        hit.normal = {0.0, 1.0, 0.0};
        hit.surface = Surface::Road;
        hit.traits = kUsualSurfaces[Surface::Road];
        hit.grip = hit.traits.grip;
        hit.layer = kLayerNone;
        return true;
    }
    bool smooth() const override { return true; }
};

} // namespace lcd::v4test
