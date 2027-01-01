#include "v4/car_state.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/brush.hpp"
#include "v4/enveloping.hpp"
#include "v4/rust.hpp"
#include "v4/tyre_water.hpp"

#include <bit>
#include <cmath>
#include <numbers>

/// One substep of the car (upstream's `vehicle/substep.rs`), its V4 paths only: the loader takes brush tyres
/// alone, so the older tyre and hub paths never run here
namespace lcd::v4 {

namespace {
constexpr double kV4MinRelaxSpeedMs = 1.0;
constexpr double kV4MinRelaxationM = 0.05;
constexpr double kV4ForceSignEps = 0.01;
constexpr double kV4BeltMaxUnsprungShare = 0.4;
constexpr double kV4RimMinSpinShare = 0.1;
constexpr double kV4BeltRelaxMinShare = 0.25;
constexpr double kV4BeltRelaxScaleMin = 0.25;
constexpr double kV4BeltLatFreqMaxHz = 250.0;
constexpr double kV4TreadDampStepMax = 0.65;
constexpr double kEdgeMinM = 0.001;
constexpr double kEdgeSlope = 0.04;
constexpr double kMinKingpinLeverM = 0.005;

struct BeltRelaxationTie {
    double corneringStiffness = 0.0;
    double beltSigmaM = 0.0;
    double loadedRadiusM = 0.0;
};

std::optional<BeltRelaxationTie> beltRelaxationTie(const TyreRuntime& tyre, const BrushTyre& bt, double fzRef,
                                                   double radius, double verticalRate) {
    if (!(fzRef > 0.0 && verticalRate > 0.0 && radius > 0.0 && bt.relaxationLength > 0.0 &&
          std::isfinite(bt.relaxationLength))) {
        return std::nullopt;
    }
    const double deflection = fzRef / verticalRate;
    const double tread = js::max(patchHalfLengthM(radius, deflection), kV4MinRelaxationM);
    const double target = brushRelaxationLength(bt, fzRef, 0.0);
    const double beltSigmaM = js::max(target - tread, kV4BeltRelaxMinShare * target);
    const double tanPeak = brushPeakSlipTan(bt, fzRef, 1.0, 1.0);
    const double corneringStiffness =
        brushSlipStiffness(bt, tanPeak) * tyrePeakMu(tyre, fzRef, TyreAxis::Y) * fzRef;
    const double loadedRadiusM = radius - js::min(deflection, 0.5 * radius);
    const bool ok = corneringStiffness > 0.0 && std::isfinite(corneringStiffness) && beltSigmaM > 0.0 &&
                    std::isfinite(beltSigmaM);
    if (!ok) {
        return std::nullopt;
    }
    return BeltRelaxationTie{corneringStiffness, beltSigmaM, loadedRadiusM};
}

std::pair<BeltParams, std::array<double, 6>>
beltOf(double radius, double rimRadius, double width, std::optional<double> tyreKg,
       TyreConstruction construction, double unsprungKg, double wheelInertia, double psi, double optimalPsi,
       double verticalRate, double verticalDamping, std::optional<BeltRelaxationTie> tie) {
    BeltParams p = BeltParams::forTyre(radius, rimRadius, width, tyreKg, construction);
    const double cap = kV4BeltMaxUnsprungShare * unsprungKg;
    const double spinCap = (1.0 - kV4RimMinSpinShare) * wheelInertia;
    const double f = js::min(p.mass > cap ? cap / p.mass : 1.0,
                             wheelInertia > 0.0 && p.inertia[1] > spinCap ? spinCap / p.inertia[1] : 1.0);
    if (f < 1.0) {
        p.mass *= f;
        for (double& v : p.inertia) {
            v *= f;
        }
        for (double& v : p.k0) {
            v *= f;
        }
        for (double& v : p.c) {
            v *= f;
        }
    }
    if (tie) {
        const double g = tie->corneringStiffness * p.lateralCompliance(tie->loadedRadiusM) / tie->beltSigmaM;
        const double ratio = kV4BeltLatFreqMaxHz / p.lateralFrequency();
        const double s = js::min(js::max(g, kV4BeltRelaxScaleMin), ratio * ratio);
        if (std::isfinite(s)) {
            p.scaleLateral(s);
        }
    }
    const std::array<double, 6> k = p.stiffness(psi, optimalPsi);
    if (verticalRate > 0.0) {
        p.c[2] = js::max(p.c[2], verticalDamping * k[2] / verticalRate);
    }
    return {p, k};
}

double complianceRad(double radPerN, double fy, double mz, double mechTrailM, double halfLengthM) {
    const double lever = mechTrailM + halfLengthM / 3.0;
    if (lever < kMinKingpinLeverM) {
        return -radPerN * fy;
    }
    return -radPerN * (fy * mechTrailM - mz) / lever;
}

Vec3 normalOf(const GroundHit& g) {
    return Vec3{g.normal.x, g.normal.y, g.normal.z};
}

WetTraits waterTraitsOf(const WetTyreTraits& t) {
    return WetTraits{t.wetGrip, t.clearMm, t.treadDepthMm};
}

std::uint64_t bitsOf(double x) {
    return std::bit_cast<std::uint64_t>(x);
}
} // namespace

double orJs(double a, double b) {
    return a != 0.0 && !std::isnan(a) ? a : b;
}

PhysicsTyreCompound compoundForSlot(const CarPhysicsConfig& config, CompoundSlot slot) {
    const CompoundSlots& s = config.compoundSlots;
    switch (slot) {
    case CompoundSlot::Supersoft:
        return s.supersoft.value_or(s.soft);
    case CompoundSlot::Soft:
        return s.soft;
    case CompoundSlot::Medium:
        return s.medium;
    case CompoundSlot::Hard:
        return s.hard;
    case CompoundSlot::Intermediate:
        return s.intermediate;
    case CompoundSlot::Wet:
        return s.wet;
    }
    return s.soft;
}

CompoundSlot v4StartSlot(const CarPhysicsConfig& config) {
    using C = PhysicsTyreCompound;
    const CompoundSlots& s = config.compoundSlots;
    const CompoundSlot softest = s.supersoft ? CompoundSlot::Supersoft : CompoundSlot::Soft;
    const C m = s.medium;
    const bool gtOrProto = m == C::Gt3Soft || m == C::Gt3Medium || m == C::Gt3Hard ||
                           m == C::Gt3Intermediate || m == C::Gt3Wet || m == C::ProtoSoft ||
                           m == C::ProtoMedium || m == C::ProtoHard || m == C::ProtoIntermediate ||
                           m == C::ProtoWet;
    return gtOrProto && s.medium != compoundForSlot(config, softest) ? CompoundSlot::Medium : softest;
}

void VehiclePhysics::substep(double h, const VehicleInputs& inp, bool queryGround, double probeDt,
                             bool firstOfStep, Ground& ground, const WallQuery* walls,
                             const std::function<double(double)>& ersBrakeAheadAt) {
    updateBasis();
    force = Vec3{0.0, 0.0, 0.0};
    torque = Vec3{0.0, 0.0, 0.0};
    const double upY = js::max(0.3, ey.y);
    const bool twisting = torsionK > 0.0;
    std::array<double, 4> strutScales{1.0, 1.0, 1.0, 1.0};
    for (std::size_t i = 0; i < 4; ++i) {
        const double phi = twisting ? axleTwistRad(wheels[i].isFront) : 0.0;
        WheelState& w = wheels[i];
        Vec3 hw = w.hardpoint;
        if (twisting) {
            hw.x -= phi * w.hardpoint.y;
            hw.y += phi * w.hardpoint.x;
        }
        hw.applyQuaternion(quaternion).add(position);
        w.hardpointWorld = hw;
        Vec3 r;
        r.subVectors(hw, position);
        Vec3 hv;
        hv.crossVectors(angularVelocity, r).add(velocity);
        if (twisting) {
            const double rate =
                (w.isFront ? 1.0 - torsionFrontShare : -torsionFrontShare) * chassisTwistVelRadS;
            Vec3 t{-rate * w.hardpoint.y, rate * w.hardpoint.x, 0.0};
            t.applyQuaternion(quaternion);
            hv.add(t);
        }
        w.hardpointVel = hv;
    }
    for (std::size_t i = 0; i < 4; ++i) {
        if (queryGround) {
            bool grounded = v4Envelope(i, ground);
            if (grounded) {
                const GroundHit& g = wheels[i].ground;
                grounded = ey.x * g.normal.x + ey.y * g.normal.y + ey.z * g.normal.z >= kWheelLeanUp;
            }
            wheels[i].grounded = grounded;
            if (grounded) {
                climbStep(i, probeDt);
                WheelState& w = wheels[i];
                w.groundRefX = w.hardpointWorld.x;
                w.groundRefY = w.ground.height;
                w.groundRefZ = w.hardpointWorld.z;
            } else {
                wheels[i].contactY = std::numeric_limits<double>::quiet_NaN();
            }
        } else if (wheels[i].grounded) {
            WheelState& w = wheels[i];
            GroundHit& g = w.ground;
            const double ny = js::max(0.2, g.normal.y);
            const double planeY = w.groundRefY - (g.normal.x * (w.hardpointWorld.x - w.groundRefX) +
                                                  g.normal.z * (w.hardpointWorld.z - w.groundRefZ)) /
                                                     ny;
            g.height = planeY;
            w.contactY = planeY;
        }
        const double dropL = frontKin.left.steerHubDropM;
        const double dropR = frontKin.right.steerHubDropM;
        WheelState& w = wheels[i];
        const Vec3a gn{w.ground.normal.x, w.ground.normal.y, w.ground.normal.z};
        const double strutScale = roadNormalStrutScale(w.grounded, gn, ey.toArray(), upY);
        strutScales[i] = strutScale;
        w.compression = w.staticHubDist - (w.hardpointWorld.y - w.hubY) * strutScale;
        if (frontSteerJacking && w.isFront) {
            w.compression += w.isLeft ? dropL : dropR;
        }
        w.compressionVel = (w.hubVy - w.hardpointVel.y) * strutScale;
    }
    const bool kinReused = aiLitePhysics && !firstOfStep && kAiLiteLevers.kinematicsOncePerStep;
    if (!v4Susp.params) {
        buildV4Suspension();
    }
    if (!kinReused) {
        const double fr = tyre(0).data.front.radius;
        const double rr = tyre(1).data.rear.radius;
        const double l0 = orJs(wheels[0].loadedRadius, fr);
        const double l1 = orJs(wheels[1].loadedRadius, fr);
        const double l2 = orJs(wheels[2].loadedRadius, rr);
        const double l3 = orJs(wheels[3].loadedRadius, rr);
        const std::array<AxleV4, 2>& axlesV4 = v4Susp.params->axles;
        axlesV4[0].solveAxle({wheels[0].compression, wheels[1].compression}, -inp.steer * maxSteerRad,
                             config.chassis.trackWidthFront, {l0, l1}, frontKin);
        const double zL = wheels[2].compression;
        const double zR = wheels[3].compression;
        const std::array<double, 4> key = rearKinKey;
        const bool cached =
            aiLitePhysics && kAiLiteLevers.rearKinematicsCache && std::abs(zL - key[0]) <= kRearKinCacheM &&
            std::abs(zR - key[1]) <= kRearKinCacheM && std::abs(l2 - key[2]) <= kRearKinCacheM &&
            std::abs(l3 - key[3]) <= kRearKinCacheM;
        if (!cached) {
            axlesV4[1].solveAxle({zL, zR}, 0.0, config.chassis.trackWidthRear, {l2, l3}, rearKin);
            if (v4SolidRearAxle) {
                joinSolidAxle({zL, zR}, config.chassis.trackWidthRear, rearKin);
            }
            rearKinKey = {zL, zR, l2, l3};
        }
    }
    const double vPitch = 0.5 * (0.5 * (wheels[0].compressionVel + wheels[1].compressionVel) -
                                 0.5 * (wheels[2].compressionVel + wheels[3].compressionVel));
    for (std::size_t ai = 0; ai < 2; ++ai) {
        const AxleRuntime& axle = axles[ai];
        const AxleSuspensionData& s = axle.spec;
        const DamperControllerData& d = axle.dampers;
        const double knee = d.fastThresholdMs;
        const double reboundKnee = d.fastReboundThresholdMs.value_or(knee);
        const AxleKinematicsState& kinAxle = ai == 0 ? frontKin : rearKin;
        const BumpStopSettingsUnits& bs = s.bumpStop;
        const double freeTravel = js::max(0.002, bs.range - bs.packerGap.value_or(0.0));
        const std::optional<double> solid = ai == 1 ? v4SolidRearAxle : std::nullopt;
        std::optional<std::array<std::array<double, 2>, 2>> atSprings;
        if (solid) {
            const WheelState& l = wheels[2];
            const WheelState& r = wheels[3];
            atSprings = std::array<std::array<double, 2>, 2>{
                solidAxleAt(*solid, {l.compression, r.compression}),
                solidAxleAt(*solid, {l.compressionVel, r.compressionVel})};
        }
        for (std::size_t side = 0; side < 2; ++side) {
            WheelState& w = wheels[ai * 2 + side];
            const double z = atSprings ? (*atSprings)[0][side] : w.compression;
            const double zv = atSprings ? (*atSprings)[1][side] : w.compressionVel;
            const double mr = side == 0 ? kinAxle.left.motionRatioNorm : kinAxle.right.motionRatioNorm;
            double f = mr * mr * springForce(w.springPreload + z, s.springs);
            const double intoRubber = z - freeTravel;
            if (intoRubber > 0.0) {
                f += bs.rate * intoRubber + bs.progression * intoRubber * intoRubber;
            }
            if (bs.hardStop && z > bs.hardStop->range) {
                f += bs.hardStop->rate * (z - bs.hardStop->range);
            }
            const double pastDroop = -s.droopTravel - z;
            if (pastDroop > 0.0) {
                f -= kDroopStopRate * pastDroop + kDroopStopDamp * js::max(0.0, -zv);
            }
            w.suspensionForce = f;
            w.bumpStopTravel = freeTravel - z;
        }
        if (solid) {
            const std::array<double, 2> atWheels =
                solidAxleAt(*solid, {wheels[2].suspensionForce, wheels[3].suspensionForce});
            wheels[2].suspensionForce = atWheels[0];
            wheels[3].suspensionForce = atWheels[1];
        }
        const double lc = wheels[ai * 2].compression;
        const double rc = wheels[ai * 2 + 1].compression;
        const double lv = wheels[ai * 2].compressionVel;
        const double rv = wheels[ai * 2 + 1].compressionVel;
        const double arb = s.arb * (lc - rc);
        const double roll = damperForce(d.roll, 0.5 * (lv - rv), knee, knee);
        double both = 0.0;
        if (axle.heaveActive) {
            const double heave = 0.5 * (lc + rc);
            const double hv = 0.5 * (lv + rv);
            const double hx = js::max(0.0, heave - axle.heaveFreeM);
            const double heaveKnee = d.heaveFastThresholdMs.value_or(knee);
            const double heaveRebound = d.heaveFastReboundThresholdMs
                                            ? *d.heaveFastReboundThresholdMs
                                            : d.heaveFastThresholdMs.value_or(reboundKnee);
            const double fh = (s.heave.rate + s.heave.progressiveRate.value_or(0.0) * hx) * hx +
                              s.heave.packerRate * js::max(0.0, heave - s.heave.packerGap) +
                              damperForce(d.heave, hv, heaveKnee, heaveRebound);
            both = 0.5 * fh;
        }
        const double fp = damperForce(d.pitch, ai == 0 ? vPitch : -vPitch, knee, knee);
        WheelState& l = wheels[ai * 2];
        l.suspensionForce += arb + roll;
        if (axle.heaveActive) {
            l.suspensionForce += both;
        }
        l.suspensionForce += 0.5 * fp;
        WheelState& r = wheels[ai * 2 + 1];
        r.suspensionForce -= arb + roll;
        if (axle.heaveActive) {
            r.suspensionForce += both;
        }
        r.suspensionForce += 0.5 * fp;
    }
    std::array<double, 4> tyreTorque{};
    std::array<std::optional<LongitudinalLink>, 4> beltLinks{};
    std::array<double, 4> rimDamping{};
    std::array<std::array<double, 3>, 4> hubLoads{};
    std::array<double, 4> acrossJack{};
    double ffbMz = 0.0;
    const bool roadTexture = !(aiLitePhysics && kAiLiteLevers.skipRoadTexture);
    const Vec3 bx = ex;
    const Vec3 by = ey;
    const Vec3 bz = ez;
    const std::optional<Vec3> roadNormal = v4RoadNormal();
    for (std::size_t i = 0; i < 4; ++i) {
        WheelState w = wheels[i];
        const std::size_t axI = w.isFront ? 0 : 1;
        const CornerKinematicsState kin = w.isFront ? (w.isLeft ? frontKin.left : frontKin.right)
                                                    : (w.isLeft ? rearKin.left : rearKin.right);
        const double unsprungMass = axles[axI].unsprungMass;
        const double wheelInertia = axles[axI].wheelInertia;
        const double staticCamber = axles[axI].spec.staticCamber + v4CamberTrimDeg[axI];
        const double staticLoad = staticCornerLoad(w.isFront);
        const double wWaterMm = wheelWaterDepthMm(i);
        const double wWetness = wheelWetness(i);
        const double verticalRate = tyreVerticalRate(w);
        const double twistPhi = twisting ? axleTwistRad(w.isFront) : 0.0;
        const TyreRuntime& ty = tyreByCompound[tyreIndex].second[axI];
        const TyreGeometry& geo = w.isFront ? ty.data.front : ty.data.rear;
        const double geoWidth = geo.width;
        const TyresModelData& model = ty.data.modelData;
        const GroundHit g = w.ground;
        const BrushTyre& bt = *ty.brush;
        const double r0 = geo.radius + geo.radiusGrowthPerRadS.value_or(0.0) *
                                           js::min(std::abs(w.omega), kMaxGrowthSpinRads);
        const double dR = geo.radiusGrowthPerRadS ? 0.0 : tyreCentrifugalGrowthM(w.omega);
        const FlatSpotSample fs = v4Heat.flat[i].sample(w.rotationRad, w.omega, r0, w.patchHalfLengthM);
        const bool flat = fs.radiusDrop > 0.0;
        const double flatDropM = flat ? fs.radiusDrop : 0.0;
        w.flatSpotRadiusDropM = flatDropM;
        const double rEff = r0 - flatDropM;
        w.verticalRate = verticalRate;
        const std::array<std::uint64_t, 4> memoKey{static_cast<std::uint64_t>(tyreIndex), bitsOf(staticLoad),
                                                   bitsOf(geo.radius), bitsOf(verticalRate)};
        BeltTieMemo& memo = v4.beltTies[i];
        if (memo.key != memoKey) {
            const std::optional<BeltRelaxationTie> t =
                beltRelaxationTie(ty, bt, staticLoad, geo.radius, verticalRate);
            memo.key = memoKey;
            memo.tie = t ? std::optional<std::array<double, 3>>(
                               {t->corneringStiffness, t->beltSigmaM, t->loadedRadiusM})
                         : std::nullopt;
        }
        std::optional<BeltRelaxationTie> tie;
        if (memo.tie) {
            tie = BeltRelaxationTie{(*memo.tie)[0], (*memo.tie)[1], (*memo.tie)[2]};
        }
        const auto [bp, bk] =
            beltOf(geo.radius, geo.rimRadius, geoWidth,
                   v4TyreMassKg ? std::optional<double>((*v4TyreMassKg)[axI]) : std::nullopt,
                   v4TyreConstruction, unsprungMass, wheelInertia, w.pressurePsi,
                   ty.data.pressureData.optimalPsi, verticalRate, model.verticalDamping, tie);
        v4.beltSpinInertia[i] = bp.inertia[1];
        const double rackSteer = w.isFront ? -inp.steer * maxSteerRad : 0.0;
        w.toeRad = (w.isLeft ? -1.0 : 1.0) * (kin.wheelSteerRad - rackSteer) + damageToeRad[i];
        w.casterTrailM = kin.kingpinTrailM;
        w.scrubRadiusM = kin.kingpinScrubM;
        double fz = 0.0;
        double delta = 0.0;
        if (w.grounded) {
            const CircuitRoadProfile* profile = g.surface == Surface::PitLane ? nullptr : roadProfile;
            const double seamScale = aiFarDetail ? 0.5 : 1.0;
            RoadTextureSlope slope;
            const double roadDz = roadTexture
                                      ? roadTextureHeightM(w.hardpointWorld.x, w.hardpointWorld.z,
                                                           w.patchHalfLengthM, &slope, profile, seamScale)
                                      : 0.0;
            const double roadVy =
                roadTexture ? slope.dhdx * w.hardpointVel.x + slope.dhdz * w.hardpointVel.z : 0.0;
            delta = rEff - (w.hubY - g.height - roadDz) * g.normal.y;
            const double vRelN = w.hardpointVel.x * g.normal.x + (w.hubVy - roadVy) * g.normal.y +
                                 w.hardpointVel.z * g.normal.z + (flat ? fs.radiusDropRate : 0.0);
            const Belt& b = v4.belts[i];
            const double kZ = bk[2];
            const double kT = w.verticalRate * kZ / js::max(kZ - w.verticalRate, 0.2 * kZ);
            const double cT = w.verticalRate > 0.0 ? js::min(model.verticalDamping * kT / w.verticalRate,
                                                             kV4TreadDampStepMax * bp.mass / h)
                                                   : 0.0;
            const double tread = delta - b.disp[2];
            if (tread > 0.0) {
                fz = js::max(0.0, kT * tread - cT * (vRelN + b.vel[2]));
            }
        }
        w.fz = fz;
        stepKerbHit(w.kerbHit, fz, w.grounded, staticLoad, h);
        w.deflection = js::max(0.0, delta);
        w.loadedRadius = rEff - w.deflection + dR * 0.25;
        w.rollingRadius = js::max(kMinRollingRadiusM, rEff - w.deflection / 3.0);
        const double staticToe = w.isFront ? staticToeRad.front : staticToeRad.rear;
        w.steerRad = kin.wheelSteerRad + (w.isLeft ? -1.0 : 1.0) * (staticToe + damageToeRad[i]);
        if (w.isFront && steerComplianceRadPerN > 0.0) {
            const double target = complianceRad(steerComplianceRadPerN, w.fy, v4.patchMz[i], w.casterTrailM,
                                                w.patchHalfLengthM);
            w.complianceRad += (target - w.complianceRad) * js::min(1.0, h / kSteerComplianceTauS);
            w.steerRad += w.complianceRad;
        }
        const AxleComplianceCoefficients& axleComp = axleCompliance[axI];
        if (axleComp.active) {
            WheelComplianceState cs{w.camberComplianceRad, w.rearToeComplianceRad};
            stepWheelCompliance(cs, axleComp, w.isLeft, w.fx, w.fy, h);
            w.camberComplianceRad = cs.camberComplianceRad;
            w.rearToeComplianceRad = cs.rearToeComplianceRad;
            if (!w.isFront) {
                w.steerRad += w.rearToeComplianceRad;
            }
        }
        const Vec3 n = normalOf(g);
        Vec3 fw = bz;
        fw.multiplyScalar(exact::cos(w.steerRad)).addScaledVector(bx, exact::sin(w.steerRad));
        fw.addScaledVector(n, -fw.dot(n)).normalize();
        Vec3 lw;
        lw.crossVectors(n, fw);
        Vec3 p{w.hardpointWorld.x, w.grounded ? g.height : w.hubY - r0, w.hardpointWorld.z};
        if (roadNormal) {
            Vec3 dd;
            dd.subVectors(w.hardpointWorld, p);
            const double off = dd.dot(*roadNormal);
            dd.addScaledVector(*roadNormal, -off);
            p.add(dd);
        }
        Vec3 r;
        r.subVectors(p, position);
        Vec3 v;
        v.crossVectors(angularVelocity, r).add(velocity);
        const double vx = v.dot(fw);
        const double vy = v.dot(lw);
        const double absVx = std::abs(vx);
        w.vx = vx;
        w.vy = vy;
        const double leanBody = exact::asin(clampTs(by.dot(lw), -1.0, 1.0)) - twistPhi;
        w.camberLeftRad = (w.isLeft ? 1.0 : -1.0) * (staticCamber * kDeg2Rad + kin.uprightCamberRad) +
                          leanBody + w.camberComplianceRad;
        const double rim = w.omega * w.rollingRadius;
        const double vsx = rim - vx;
        w.slipVelX = vsx;
        const std::array<double, 2> pv = v4.belts[i].patchVelocity(w.rollingRadius, w.loadedRadius);
        const double vsxP = vsx - pv[0];
        const double vyP = vy + pv[1];
        double slipGain = 0.0;
        {
            ContactSlipLag& lag = v4.slipLag;
            if (fz > 0.0 && absVx >= kV4MinRelaxSpeedMs) {
                const double vReg = absVx;
                const double sigma = js::max(patchHalfLengthM(r0, w.deflection), kV4MinRelaxationM);
                const double f = relaxationFactor(vReg, h, sigma);
                slipGain = (1.0 - f) / vReg;
                const auto [lon, lat] = holdSlips(vsxP / vReg, vyP / vReg);
                lag.slipLong[i] = relax(lag.slipLong[i], lon, f);
                lag.slipLat[i] = relax(lag.slipLat[i], lat, f);
            } else if (fz > 0.0) {
                const double sigma = js::max(patchHalfLengthM(r0, w.deflection), kV4MinRelaxationM);
                const double f = relaxationFactor(absVx, h, sigma);
                const double x = absVx * h / sigma;
                slipGain = x < 1e-4 ? (h / sigma) * (1.0 - 0.5 * x + x * x / 6.0) : (1.0 - f) / absVx;
                const auto [lon, lat] =
                    holdSlips(lag.slipLong[i] * f + slipGain * vsxP, lag.slipLat[i] * f + slipGain * vyP);
                lag.slipLong[i] = lon;
                lag.slipLat[i] = lat;
            } else {
                const double airDecay = exact::exp(-h / kAirSlipDecayTauS);
                lag.slipLong[i] *= airDecay;
                lag.slipLat[i] *= airDecay;
            }
            w.slipRatio = lag.slipLong[i];
            w.tanSlipAngle = lag.slipLat[i];
        }
        w.slipAngleRad = exact::atan(w.tanSlipAngle);
        double fx = 0.0;
        double fy = 0.0;
        std::optional<WaterOutput> wv4;
        double outputMz = 0.0;
        std::array<double, 2> stiffness{};
        double patchPowerW = 0.0;
        const double cmdSteerRad = w.isFront ? -inp.steer * maxSteerRad : 0.0;
        if (fz > 0.0) {
            const TyresCompoundData& td = ty.data;
            const TyresCamberData& cam = td.camberData;
            const double inward = w.isLeft ? -1.0 : 1.0;
            std::array<double, 3> sh = w.bandLoadShares;
            computeBandLoadShares(sh, inward * w.camberLeftRad, w.pressurePsi, td.pressureData.optimalPsi,
                                  td.thermalData.pressureHeat ? td.thermalData.pressureHeat->crownGain : 0.0,
                                  tyreCentrifugalGrowthM(w.omega),
                                  td.thermalData.stripCamberShift.value_or(kStripCamberShift),
                                  (inward * w.fy) / js::max(500.0, fz));
            w.bandLoadShares = sh;
            const double k = kGripTempSurfaceShare;
            const double g0 =
                ty.thermal.evaluate(w.bandCarcassTempsC[0] + k * (w.bandTempsC[0] - w.bandCarcassTempsC[0]));
            const double g1 =
                ty.thermal.evaluate(w.bandCarcassTempsC[1] + k * (w.bandTempsC[1] - w.bandCarcassTempsC[1]));
            const double g2 =
                ty.thermal.evaluate(w.bandCarcassTempsC[2] + k * (w.bandTempsC[2] - w.bandCarcassTempsC[2]));
            const double thermalRaw = sh[0] * g0 + sh[1] * g1 + sh[2] * g2;
            const double thermal = realismThermalGrip(thermalRaw * 1.0, realism);
            const double pressureGrip = tyrePressureGrip(td.pressureData, w.pressurePsi);
            w.thermalGrip = thermal;
            const double treadGrip = 1.0;
            const std::array<double, 3>& wg = w.bandWearGrip;
            const std::array<double, 3>& hg = w.bandHeatGrip;
            const double lifeGrip = sh[0] * wg[0] * hg[0] + sh[1] * wg[1] * hg[1] + sh[2] * wg[2] * hg[2];
            const double degradation =
                lifeGrip * treadGrip * (1.0 - 0.18 * w.dirtyLevel) * (1.0 - 0.05 * w.flatSpotSeverity);
            w.conditionGrip = thermal * pressureGrip * degradation;
            const double severity = realism.wetSeverity;
            const WetTyreTraits& traits = td.wetTraits ? *td.wetTraits : kSlickTraits;
            if (wWaterMm > 0.0) {
                WaterInput wi;
                wi.fz = fz;
                wi.shares = sh;
                wi.halfLength = patchHalfLengthM(r0, w.deflection);
                wi.width = geoWidth;
                wi.pressurePsi = w.pressurePsi;
                wi.waterMm = wWaterMm;
                wi.speed = absVx;
                wi.wear = w.wear;
                wi.severity = severity;
                wv4 = tyreWater(waterTraitsOf(traits), wi);
            }
            const double wet =
                wWaterMm > 0.0 ? wv4->filmGrip * surfaceWetMultiplier(g.traits.wetGrip, wWetness, severity)
                               : 1.0;
            const double wlfMult = wWetness > 0.0 ? evaluateWlfGripMultiplier(traits, w.surfaceTempC,
                                                                              jsHypot(vsx, vy), fz, wWetness)
                                                  : 1.0;
            double base = thermal * wlfMult * pressureGrip * degradation * g.grip * wheelEvoGrip[i] * wet *
                          damageGrip[i];
            {
                const TyreHeat& c = v4Heat.corners[i];
                base *= treadConditionGrip(c.xiCure, w.grainLevel, w.blisterLevel, ty.v4Cure);
            }
            const double tanCamber =
                exact::sin(w.camberLeftRad) * cam.camberGain * js::min(1.0, absVx / kCamberThrustFullMs);
            const double forceSign = -smoothSign(w.tanSlipAngle - tanCamber, kV4ForceSignEps);
            const double gInto = w.camberLeftRad * forceSign;
            const double camberGrip =
                ty.camberLut ? clampTs(ty.camberLut->evaluate(-gInto * kRad2Deg), 0.6, 1.1)
                             : clampTs(1.0 + cam.dcamber0 * gInto + cam.dcamber1 * gInto * gInto, 0.7, 1.1);
            const double gAbs = std::abs(w.camberLeftRad);
            const double camberGripX =
                clampTs(1.0 + cam.dcamber0X * gAbs + cam.dcamber1X * gAbs * gAbs, 0.7, 1.1);
            const double dY = tyrePeakMu(ty, fz, TyreAxis::Y);
            const double dX = tyrePeakMu(ty, fz, TyreAxis::X);
            const double strip = stripLoadGrip(sh, g0, g1, g2, thermalRaw);
            const double brakeMod = w.slipRatio < 0.0 ? 1.0 + ty.brakeDxMod : 1.0;
            const double muY = dY * base * camberGrip * strip;
            const double muX = dX * brakeMod * base * camberGripX * strip;
            const double tanPeak =
                brushPeakSlipTan(bt, fz, base, w.pressurePsi / td.pressureData.optimalPsi) *
                (1.0 + w.grainLevel);
            const std::array<double, 3> dz = v4.stripDz[i];
            const double gripLoad = wv4 ? wv4->gripLoadShare : 1.0;
            const std::array<double, 3> gripShares = wv4 ? wv4->gripShares : sh;
            const double lengthScale = wv4 ? wv4->halfLengthScale : 1.0;
            const double halfLength = patchHalfLengthM(r0, w.deflection) * lengthScale;
            BrushParams bpar;
            bpar.tanPeak = tanPeak;
            bpar.longStiffnessMult = bt.longStiffnessMult;
            bpar.halfLength = halfLength;
            bpar.width = geoWidth;
            bpar.slide = ty.v4Slide.built(v4TyreConstruction).at(wWetness);
            bpar.stripRate = w.verticalRate / 3.0;
            if (absVx < kV4MinRelaxSpeedMs) {
                const auto [ks, ts] = storedSlip(bpar, bt.exponent, w.slipRatio, w.tanSlipAngle,
                                                 jsHypot(vsx, vy), kV4MinRelaxSpeedMs);
                v4.slipLag.slipLong[i] = ks;
                v4.slipLag.slipLat[i] = ts;
                w.slipRatio = ks;
                w.tanSlipAngle = ts;
                w.slipAngleRad = exact::atan(ts);
            }
            BrushInput bi;
            bi.fz = fz * gripLoad;
            bi.muX = muX;
            bi.muY = muY;
            bi.kappa = w.slipRatio;
            bi.tanAlpha = w.tanSlipAngle;
            bi.tanAlphaCamber = tanCamber;
            bi.inward = inward;
            bi.shares = gripShares;
            bi.stripDz = w.isLeft ? dz : std::array<double, 3>{dz[2], dz[1], dz[0]};
            bi.vsx = vsxP;
            bi.vsy = vyP;
            bi.surfaceMs = rim;
            const BrushCurve curve{bt.exponent, bt.fullness, bt.speedSensitivity};
            BrushOutput o;
            brush(bpar, &curve, bi, o);
            for (std::size_t st = 0; st < 3; ++st) {
                v4.stripEnergyJ[i][st] += o.stripPower[st] * h;
                patchPowerW += o.stripPower[st];
            }
            fx = o.fx;
            fy = o.fy;
            const double s = o.slipNorm;
            const double cfa = o.corneringStiffness;
            const double cfk = o.longStiffness;
            stiffness = {o.longStiffness, o.corneringStiffness};
            w.corneringStiffness = cfa;
            w.muY = muY;
            w.muX = muX;
            w.gripState = base;
            const double peakShare = bt.forcePeakShare();
            const double tanAim = tanPeak * peakShare;
            w.peakSlipAngleRad = exact::atan(tanAim);
            w.peakBrakeSlipRatio = brushPeakBrakeSlipRatio(tanAim, bt.longStiffnessMult);
            w.peakDriveSlipRatio = brushPeakDriveSlipRatio(tanAim, bt.longStiffnessMult);
            w.combinedSlip = s;
            w.slipOfPeak = s / peakShare;
            const double maxX = muX * fz;
            const double maxY = muY * fz;
            const double invMaxX = maxX > 0.0 ? 1.0 / maxX : 0.0;
            const double invMaxY = maxY > 0.0 ? 1.0 / maxY : 0.0;
            const double slipUse = jsHypot(fx * invMaxX, fy * invMaxY);
            const double fade = js::max(0.0, 1.0 - absVx / kLowSpeedFadeMs);
            double use = slipUse;
            if (fade > 0.0) {
                fx += fade * kLowSpeedDamping * muX * fz * vsx;
                fy -= fade * kLowSpeedDamping * muY * fz * vy;
                const double most = s > 1.0 && o.slidingGrip > 0.0 ? o.slidingGrip : 1.0;
                const double limit = js::max(most, slipUse);
                use = jsHypot(fx * invMaxX, fy * invMaxY);
                if (use > limit) {
                    fx *= limit / use;
                    fy *= limit / use;
                }
            }
            w.circleFraction = js::min(use, 1.0);
            w.patchHalfLengthM = contactHalfLengthM(r0, w.deflection);
            v4.patchMz[i] = o.mzAlign;
            w.mz = o.mzAlign;
            w.mzRack = -o.fy * rackPneumaticTrail(halfLength, o.slipNorm);
            if (w.isFront) {
                const double theta = rackOutputTheta(o.slipNorm);
                outputMz = theta == o.slipNorm ? w.mzRack : -o.fy * rackPneumaticTrail(halfLength, theta);
            }
            w.mx = o.mxOverturn;
            w.pneumaticTrailM = o.pneumaticTrail;
            w.slidingFraction = o.slidingFraction;
            const double patchB = kPatchHalfWidthShare * geoWidth;
            const double kTwist = patchTwistStiffness(cfa, cfk, model.relaxationLengthY,
                                                      model.relaxationLengthX, w.patchHalfLengthM, patchB);
            const double maxTwist =
                kTwist > 0.0
                    ? (0.5 * (muX + muY) * fz * spinFrictionArmM(w.patchHalfLengthM, patchB)) / kTwist
                    : 0.0;
            const double ownSteerDelta =
                std::isfinite(w.twistSteerRad) ? w.steerRad - cmdSteerRad - w.twistSteerRad : 0.0;
            const double psiRate =
                (w.isFront ? cmdSteerRateRadS : 0.0) + ownSteerDelta / h + angularVelocity.dot(n);
            w.twistRad = stepPatchTwist(w.twistRad, psiRate * h, absVx * h, w.patchHalfLengthM, maxTwist);
            const double twistRate = psiRate - (absVx / js::max(1e-3, w.patchHalfLengthM)) * w.twistRad;
            const double mTwistMax = kTwist * maxTwist;
            w.mzTwist =
                -clampTs(kTwist * (w.twistRad + kPatchTwistDampingS * twistRate), -mTwistMax, mTwistMax);
            w.mzTwistRack = fade > 0.0
                                ? -clampTs(kTwist * (w.twistRad + fade * kPatchTwistDampingS * twistRate),
                                           -mTwistMax, mTwistMax)
                                : -clampTs(kTwist * w.twistRad, -mTwistMax, mTwistMax);
        } else {
            w.combinedSlip = 0.0;
            w.slipOfPeak = 0.0;
            w.circleFraction = 0.0;
            w.patchHalfLengthM = 0.0;
            w.corneringStiffness = 0.0;
            w.mz = 0.0;
            w.mzRack = 0.0;
            w.mzTwist = 0.0;
            w.mzTwistRack = 0.0;
            w.twistRad = 0.0;
            w.mx = 0.0;
            w.pneumaticTrailM = 0.0;
            w.slidingFraction = 0.0;
            v4.patchMz[i] = 0.0;
        }
        w.twistSteerRad = w.steerRad - cmdSteerRad;
        double fzHub = fz;
        {
            const double rl = w.loadedRadius;
            const double fzFrame = -bp.mass * (v4.hubAcc[i] + kG) * g.normal.y;
            BeltLoads loads;
            loads.force = {fx, fy, fz + fzFrame};
            loads.moment = {rl * fy + w.mx, -w.rollingRadius * fx, w.mz};
            Belt& b = v4.belts[i];
            PatchCoupling pc;
            pc.cLong = stiffness[0] * slipGain;
            pc.cLat = stiffness[1] * slipGain;
            pc.rRoll = w.rollingRadius;
            pc.rLoaded = rl;
            const auto [rr, link] = b.stepRim(bp, bk, loads, w.omega, h, pc);
            tyreTorque[i] = rr.my;
            if (link) {
                rimDamping[i] = js::max(0.0, -link->torque[1]);
            }
            beltLinks[i] = link;
            fx = rr.fx;
            fy = rr.fy;
            fzHub = rr.fz;
            w.mz = rr.mz;
            w.mx = rr.mx - rl * rr.fy + fz * (b.disp[1] + rl * b.rot[0]);
        }
        w.hydroplaneRatio = wv4 ? wv4->hydroplaneRatio : 0.0;
        w.waterFlux = wv4 ? wv4->waterFlux : 0.0;
        const double hydroDrag = vx > 0.5 && wv4 ? wv4->drag : 0.0;
        fx -= hydroDrag;
        w.fx = fx;
        w.fy = fy;
        if (w.isFront) {
            KingpinGeometry kpGeo;
            kpGeo.kpiRad = kin.kpiRad;
            kpGeo.casterRad = kin.casterRad;
            kpGeo.scrubRadiusM = kin.kingpinScrubM;
            kpGeo.casterTrailM = kin.kingpinTrailM;
            const double inboard = w.isLeft ? -1.0 : 1.0;
            const TyreLoads loads{fx, fy, fz, outputMz + w.mzTwistRack, w.mx};
            const double tyreKingpinNm =
                kingpinMomentNm(bx.toArray(), by.toArray(), bz.toArray(), n.toArray(), fw.toArray(),
                                lw.toArray(), inboard, w.steerRad, w.loadedRadius, kpGeo, loads);
            w.gyroSteerNm = wheelGyroSteerNm(w, fw);
            double kerbStrikeNm = 0.0;
            if (w.kerbHit.hitN != 0.0) {
                const TyreLoads kl{-kKerbStrikeFxPerN * w.kerbHit.hitN, 0.0, 0.0, 0.0, 0.0};
                kerbStrikeNm =
                    kingpinMomentNm(bx.toArray(), by.toArray(), bz.toArray(), n.toArray(), fw.toArray(),
                                    lw.toArray(), inboard, w.steerRad, w.loadedRadius, kpGeo, kl);
            }
            const double flatShakeNm = 0.0;
            ffbMz += (tyreKingpinNm + flatShakeNm + w.gyroSteerNm + kerbStrikeNm) * kin.tieRodLeverageNorm;
        }
        double dragX = 0.0;
        double dragY = 0.0;
        const double patchSpeed = jsHypot(vx, vy);
        const double dragN = surfaceDragN(g.traits.drag, fz, patchSpeed);
        if (dragN > 0.0) {
            dragX = (-dragN * vx) / patchSpeed;
            dragY = (-dragN * vy) / patchSpeed;
        }
        Vec3 f = fw;
        f.multiplyScalar(fx + dragX).addScaledVector(lw, fy + dragY);
        addForceAt(f, p);
        const double mzBody = w.mz + w.mzTwist;
        if (mzBody != 0.0) {
            torque.addScaledVector(n, mzBody);
        }
        if (w.mx != 0.0) {
            torque.addScaledVector(fw, w.mx);
        }
        if (twisting) {
            const double tz = rollMomentOf(f, p) + mzBody * n.dot(bz) + w.mx * fw.dot(bz);
            if (w.isFront) {
                rollTorqueFront += tz;
            } else {
                rollTorqueRear += tz;
            }
        }
        const double inX = w.isLeft ? -1.0 : 1.0;
        const double fIn = inX * (f.dot(bx) + fzHub * n.dot(bx));
        const double fFwd = f.dot(bz) + fzHub * n.dot(bz);
        const double tDrive = std::abs(w.driveTorqueNm);
        const double fDrive =
            tDrive > 0.0 ? (tDrive / (tDrive + w.brakeTorqueNm)) * (fx + hydroDrag) * fw.dot(bz) : 0.0;
        const double sfIn = inX * bodySpecificForce.dot(bx);
        const double sfFwd = bodySpecificForce.dot(bz);
        const double jack = fIn * kin.contactInboardPerBump + (fFwd - fDrive) * kin.contactForwardPerBump +
                            fDrive * kin.hubForwardPerBump -
                            unsprungMass * (sfIn * kin.hubInboardPerBump + sfFwd * kin.hubForwardPerBump);
        const double link = w.suspensionForce - jack;
        const double hubMass = unsprungMass - bp.mass;
        v4.stripTimeS[i] += h;
        v4Heat.flat[i].abrade(w.rotationRad, w.omega, r0, vx, w.slipRatio, patchPowerW, w.patchHalfLengthM,
                              realism.tyreWearScale, h);
        hubLoads[i] = {fzHub, link, hubMass};
        if (v4SolidRearAxle && !w.isFront) {
            acrossJack[i] = fIn * kin.contactInboardPerBump - unsprungMass * sfIn * kin.hubInboardPerBump;
        }
        wheels[i] = w;
    }
    if (v4SolidRearAxle) {
        const double lift = 0.5 * (acrossJack[2] + acrossJack[3]);
        hubLoads[2][1] += lift;
        hubLoads[3][1] += lift;
    }
    v4StepHubs(h, twisting, hubLoads, strutScales);
    addMassMomentsV4(h, twisting);
    if (twisting) {
        stepChassisTwist(h);
    }
    const double driverNm =
        driverRackTorqueNm(ffbMz, velocity.dot(ez), powerSteering ? &*powerSteering : nullptr);
    const double u = driverNm / ffbReferenceNm;
    if (std::abs(u) > 0.70) {
        const double dd = std::abs(u) - 0.70;
        telemetry.ffbTorqueNorm = std::copysign(1.0, u) * (0.70 + 0.30 * dd / (0.30 + dd));
    } else {
        telemetry.ffbTorqueNorm = clampTs(u, -1.0, 1.0);
    }
    ffbSum += telemetry.ffbTorqueNorm;
    ffbSamples += 1;
    ffbStepSum += telemetry.ffbTorqueNorm;
    ffbStepSamples += 1;
    solveDrivetrain(h, inp, tyreTorque, rimDamping, ersBrakeAheadAt);
    for (std::size_t i = 0; i < 4; ++i) {
        if (beltLinks[i]) {
            v4.belts[i].finishLongitudinal(*beltLinks[i], wheels[i].omega, h);
        }
    }
    if (config.aero.rhMap) {
        applyMapAero(h);
    } else {
        applyAeroV4(h);
    }
    applyPlankContact(h, firstOfStep, ground);
    bodySpecificForce = Vec3{force.x / totalMassKg, force.y / sprungMassKg, force.z / totalMassKg};
    force.y -= sprungMassKg * kG;
    velocity.x += (force.x / totalMassKg) * h;
    velocity.z += (force.z / totalMassKg) * h;
    velocity.y += (force.y / sprungMassKg) * h;
    wallPrevCg = position;
    wallPrevQuat = quaternion;
    const Vec3 vel = velocity;
    position.addScaledVector(vel, h);
    Quat qd = quaternion;
    qd.invert();
    Vec3 wb = angularVelocity;
    wb.applyQuaternion(qd);
    Vec3 tb = torque;
    tb.applyQuaternion(qd);
    const Vec3 inertia = inertiaBody;
    double hx = 0.0;
    double hz = 0.0;
    for (const WheelState& w : wheels) {
        const double spin = axles[w.isFront ? 0 : 1].wheelInertia * w.omega;
        hx += spin * exact::cos(w.steerRad);
        hz -= spin * exact::sin(w.steerRad);
    }
    if (v4.wheelSpin) {
        tb.x -= (hx - (*v4.wheelSpin)[0]) / h;
        tb.z -= (hz - (*v4.wheelSpin)[1]) / h;
    }
    v4.wheelSpin = pinnedForSettle ? std::nullopt : std::optional<std::array<double, 2>>({hx, hz});
    const double lx = inertia.x * wb.x + hx;
    const double ly = inertia.y * wb.y;
    const double lz = inertia.z * wb.z + hz;
    const double gx = wb.y * lz - wb.z * ly;
    const double gy = wb.z * lx - wb.x * lz;
    const double gz = wb.x * ly - wb.y * lx;
    wb.x += ((tb.x - gx) / inertia.x) * h;
    wb.y += ((tb.y - gy) / inertia.y) * h;
    wb.z += ((tb.z - gz) / inertia.z) * h;
    wb.applyQuaternion(quaternion);
    angularVelocity = wb;
    const double ox = angularVelocity.x * 0.5 * h;
    const double oy = angularVelocity.y * 0.5 * h;
    const double oz = angularVelocity.z * 0.5 * h;
    const Quat q = quaternion;
    Quat dq{ox, oy, oz, 0.0};
    dq.multiply(q);
    quaternion.set(q.x + dq.x, q.y + dq.y, q.z + dq.z, q.w + dq.w).normalize();
    for (WheelState& w : wheels) {
        w.rotationRad = std::fmod(w.rotationRad + w.omega * h, 2.0 * std::numbers::pi);
    }
    if (!pinnedForSettle) {
        v4BodyOnRoad(h, ground);
        applyWallContacts(walls, ground);
    }
}

void VehiclePhysics::buildV4Suspension() {
    const auto base = [this](std::size_t ai) {
        const AxleRuntime& a = axles[ai];
        return a.heaveActive && a.spec.heave.rate > 0.0 ? kHeaveInerterBaseKg[ai] : 0.0;
    };
    v4Susp.params = V4SuspensionParams{{AxleV4(frontSuspHardpoints, true, v4RideOffsetM[0]),
                                        AxleV4(rearSuspHardpoints, false, v4RideOffsetM[1])},
                                       {base(0), base(1)}};
}

std::optional<Vec3> VehiclePhysics::v4RoadNormal() const {
    const auto at = [this](std::size_t i) {
        const WheelState& w = wheels[i];
        return Vec3{w.hardpointWorld.x, w.grounded ? w.ground.height : w.hubY - tyreRadiusOf(w),
                    w.hardpointWorld.z};
    };
    Vec3 a;
    Vec3 b;
    Vec3 n;
    a.subVectors(at(1), at(2));
    b.subVectors(at(0), at(3));
    n.crossVectors(a, b);
    if ((n.x == 0.0 && n.z == 0.0) || n.y <= 0.3 * n.length()) {
        return std::nullopt;
    }
    n.normalize();
    return n;
}

void VehiclePhysics::v4StepHubs(double h, bool twisting, const std::array<std::array<double, 3>, 4>& loads,
                                const std::array<double, 4>& strutScales) {
    const double eyY = js::max(0.3, ey.y);
    std::array<double, 4> aHp{};
    {
        V4SuspensionDynamics& dy = v4Susp.dynamics;
        for (std::size_t i = 0; i < 4; ++i) {
            const double vy = wheels[i].hardpointVel.y;
            if (dy.hardpointVelValid) {
                aHp[i] = clampTs((vy - dy.hardpointVelYPrev[i]) / h, -kBodyAccLimitMs2, kBodyAccLimitMs2);
            }
            dy.hardpointVelYPrev[i] = vy;
        }
        dy.hardpointVelValid = true;
        dy.hardpointAccY = aHp;
    }
    const V4SuspensionSetup setup = v4Susp.setup;
    const std::array<double, 2> base =
        v4Susp.params ? v4Susp.params->heaveInerterBaseKg : std::array<double, 2>{0.0, 0.0};
    const BumpRubberDefaults rubber = kBumpRubberDefaults;
    for (std::size_t ai = 0; ai < 2; ++ai) {
        const AxleRuntime& axle = axles[ai];
        const DamperControllerData& d = axle.dampers;
        const double knee = d.fastThresholdMs;
        const double reboundKnee = d.fastReboundThresholdMs.value_or(knee);
        const double kneeScale = damperKneeScale(setup.damperKneePct[ai]);
        const double b = v4InertersBanned ? 0.0 : heaveInertanceKg(base[ai], setup.heaveInerterPct[ai]);
        const BumpStopSettingsUnits& bs = axle.spec.bumpStop;
        const double freeTravel = js::max(0.002, bs.range - bs.packerGap.value_or(0.0));
        const AxleKinematicsState& kin = ai == 0 ? frontKin : rearKin;
        const Damper4Way idle{0.0, 0.0, 1.0, 0.0, 0.0, 1.0};
        HubAxleStep step;
        step.hubKg = {1.0, 1.0};
        step.damper = {idle, idle};
        step.packer = {Packer{1.0, 0.0, 0.0}, Packer{1.0, 0.0, 0.0}};
        step.inertanceKg = b;
        const double aAxle = aHp[2 * ai] + aHp[2 * ai + 1];
        const std::optional<double> solid = ai == 1 ? v4SolidRearAxle : std::nullopt;
        std::optional<std::array<double, 2>> zSprings;
        if (solid) {
            zSprings = solidAxleAt(*solid, {wheels[2].compression, wheels[3].compression});
        }
        for (std::size_t side = 0; side < 2; ++side) {
            const WheelState& w = wheels[2 * ai + side];
            const auto [fzHub, link, m] = loads[2 * ai + side];
            const double mr = side == 0 ? kin.left.motionRatioNorm : kin.right.motionRatioNorm;
            const double into = (zSprings ? (*zSprings)[side] : w.compression) - freeTravel;
            step.hubKg[side] = m;
            step.compression[side] = w.compression;
            step.compressionVel[side] = w.compressionVel;
            step.forceN[side] = fzHub * w.ground.normal.y - link * eyY - m * kG + 0.25 * b * aAxle;
            step.damper[side] = cornerDamper(d.base, knee, reboundKnee, mr, kneeScale);
            double c = 0.0;
            if (into > 0.0) {
                const double cc =
                    bs.damper.value_or(rubber.damper) + bs.risingDamper.value_or(rubber.risingDamper) * into;
                const double push = (bs.rate + bs.progression * into) * into;
                c = w.compressionVel < 0.0 ? js::min(cc, push / -w.compressionVel) : cc;
            }
            step.packer[side] = Packer{freeTravel, 0.0, c};
        }
        if (solid) {
            const std::array<double, 2> v = step.compressionVel;
            const std::array<double, 2> vs = solidAxleAt(*solid, v);
            const std::array<double, 2> own =
                solidAxleAt(*solid, {step.damper[0].force(vs[0]), step.damper[1].force(vs[1])});
            for (std::size_t side = 0; side < 2; ++side) {
                step.forceN[side] += step.damper[side].force(v[side]) - own[side];
            }
        }
        const std::array<double, 2> v1 = stepHubAxle(step, h);
        double relAcc = 0.0;
        for (std::size_t side = 0; side < 2; ++side) {
            const std::size_t i = 2 * ai + side;
            const auto [fzHub, link, m] = loads[i];
            const double dv = (v1[side] - step.compressionVel[side]) / js::max(0.2, strutScales[i]);
            const double acc = dv / h;
            relAcc += 0.5 * (acc - aHp[i]);
            v4.hubAcc[i] = acc;
            WheelState& w = wheels[i];
            w.hubVy += dv;
            w.hubY += w.hubVy * h;
            const GroundHit g = w.ground;
            const double linkY = fzHub * g.normal.y - m * (acc + kG);
            w.suspensionForce += linkY / eyY - link;
            const Vec3 f2{fzHub * g.normal.x, linkY, fzHub * g.normal.z};
            const Vec3 hw = w.hardpointWorld;
            addForceAt(f2, hw);
            if (twisting) {
                const double tz = rollMomentOf(f2, hw);
                if (ai == 0) {
                    rollTorqueFront += tz;
                } else {
                    rollTorqueRear += tz;
                }
            }
        }
        V4SuspensionDynamics& dy = v4Susp.dynamics;
        dy.inertanceKg[ai] = b;
        dy.inerterForceN[ai] = -0.5 * b * relAcc;
    }
}

bool VehiclePhysics::v4Envelope(std::size_t i, Ground& ground) {
    const Vec3 p = wheels[i].hardpointWorld;
    const double probeY = p.y + kGroundProbeUpM;
    v4.stripDz[i] = {0.0, 0.0, 0.0};
    v4.kerbFraction[i] = 0.0;
    if (aiLitePhysics && !aiEdgeNear(i, ground, probeY)) {
        return wheels[i].grounded;
    }
    const WheelState& w = wheels[i];
    const TyreRuntime& ty = tyre(w.isFront ? 0 : 1);
    const TyreGeometry& geo = w.isFront ? ty.data.front : ty.data.rear;
    const EnvelopingPatch patch = EnvelopingPatch::forTyre(geo.radius, w.deflection, geo.width);
    const double c = exact::cos(w.steerRad);
    const double s = exact::sin(w.steerRad);
    const double fx = ez.x * c + ex.x * s;
    const double fz = ez.z * c + ex.z * s;
    const double fl = std::sqrt(fx * fx + fz * fz);
    if (fl < 1e-3) {
        return ground.at({p.x, p.z}, probeY, wheels[i].ground);
    }
    EnvelopedContact env;
    if (!patch.envelope(ground, p.x, p.z, probeY, fx / fl, fz / fl, env)) {
        return false;
    }
    wheels[i].ground = env.hit;
    v4.stripDz[i] = env.stripDz;
    v4.kerbFraction[i] = env.kerbFraction;
    return true;
}

bool VehiclePhysics::aiEdgeNear(std::size_t i, Ground& ground, double probeY) {
    WheelState& w = wheels[i];
    const Vec3 p = w.hardpointWorld;
    const double dx = p.x - w.groundRefX;
    const double dz = p.z - w.groundRefZ;
    const double expected =
        w.groundRefY - (w.ground.normal.x * dx + w.ground.normal.z * dz) / js::max(0.2, w.ground.normal.y);
    const double travel = std::sqrt(dx * dx + dz * dz);
    const bool wasDown = w.grounded;
    w.grounded = ground.at({p.x, p.z}, probeY, w.ground);
    if (!w.grounded) {
        return false;
    }
    double& left = v4.edgeLeftM[i];
    left = wasDown && std::abs(w.ground.height - expected) > js::max(kEdgeMinM, kEdgeSlope * travel)
               ? 2.0 * kPatchHalfLengthMaxM
               : js::max(0.0, left - travel);
    return left > 0.0;
}

} // namespace lcd::v4
