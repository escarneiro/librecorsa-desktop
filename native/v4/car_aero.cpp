#include "v4/car_state.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <cmath>
#include <limits>

/// The air on the car and its plank on the road (upstream's `vehicle/aero.rs`, as V4 drives it: the 4D map,
/// or a car's own ride-height map; V3's per-wing aero is left out)
namespace lcd::v4 {

namespace {

WheelRoadContact roadContact(const WheelState& w) {
    return WheelRoadContact{w.grounded, w.hardpointWorld.toArray(),
                            Vec3a{w.ground.normal.x, w.ground.normal.y, w.ground.normal.z}};
}

Vec3 vec3(const Vec3a& a) {
    return Vec3{a[0], a[1], a[2]};
}

void setNormal(GroundHit& hit, double nx, double ny, double nz) {
    hit.normal.x = nx;
    hit.normal.y = ny;
    hit.normal.z = nz;
}

} // namespace

OpenFlaps VehiclePhysics::openFlaps() const {
    switch (drsFlaps) {
    case DrsFlaps::FrontRear:
        return flapsLowGrip == true ? OpenFlaps::Front : OpenFlaps::FrontRear;
    case DrsFlaps::Rear:
        return OpenFlaps::Rear;
    }
    return OpenFlaps::FrontRear;
}

Vec3 VehiclePhysics::bodyPoint(double x, double y, double z) const {
    Vec3 p = Vec3{x, y, z}.rotated(quaternion);
    p.add(position);
    return p;
}

std::pair<double, Vec3a> VehiclePhysics::axleClearance(double y, double z, std::size_t l,
                                                       std::size_t r) const {
    const Vec3 p = bodyPoint(0.0, y, z);
    const auto& wl = wheels[l];
    const auto& wr = wheels[r];
    return axleRoadClearance(p.toArray(), roadContact(wl), roadContact(wr), groundYUnder(wl),
                             groundYUnder(wr));
}

std::pair<double, double> VehiclePhysics::roadRelativePitchRollRad() const {
    const auto nFront = axleClearance(floorOffsetY, cgToFrontM, 0, 1).second;
    const auto nRear = axleClearance(floorOffsetY, -cgToRearM, 2, 3).second;
    Vec3a n{nFront[0] + nRear[0], nFront[1] + nRear[1], nFront[2] + nRear[2]};
    const double len = jsHypot(n[0], n[1], n[2]);
    n = len > 1e-6 ? Vec3a{n[0] / len, n[1] / len, n[2] / len} : Vec3a{0.0, 1.0, 0.0};
    const double pitch = exact::asin(clampTs(-(ez.x * n[0] + ez.y * n[1] + ez.z * n[2]), -1.0, 1.0));
    return {pitch, roadRelativeRollRad(ex.toArray(), nFront, nRear)};
}

AeroWakeState VehiclePhysics::carWake() const {
    const AeroWakeState wake = aeroWake;
    const auto& ws = config.aero.wakeSensitivity;
    const double tow = wakeTowDragMult;
    AeroWakeState out = kCleanAirWakeState;
    if (tow == 1.0) {
        if (!ws) {
            return wake;
        }
        out.dragMultiplier = 1.0 - ws->damageDragMult * (1.0 - wake.dragMultiplier);
    } else {
        const double damage = damageDragMult;
        out.dragMultiplier = towDragMultiplier() * (ws ? 1.0 - ws->damageDragMult * (1.0 - damage) : damage);
    }
    out.frontDownforceMultiplier = ws ? 1.0 - ws->frontLiftWakeMult * (1.0 - wake.frontDownforceMultiplier)
                                      : wake.frontDownforceMultiplier;
    out.rearDownforceMultiplier = ws ? 1.0 - ws->diffuserDraftLiftMult * (1.0 - wake.rearDownforceMultiplier)
                                     : wake.rearDownforceMultiplier;
    return out;
}

CoolingAero VehiclePhysics::coolingAero() const {
    if (!config.aero.cooling) {
        return {};
    }
    const auto& c = *config.aero.cooling;
    const double f = coolingSteps.brakeDuctFront;
    const double r = coolingSteps.brakeDuctRear;
    const double rad = coolingSteps.radiator;
    return CoolingAero{f * c.brakeDuctFrontCdAPerStep + r * c.brakeDuctRearCdAPerStep +
                           rad * c.radiatorCdAPerStep,
                       f * c.brakeDuctFrontClAPerStep + 0.65 * rad * c.radiatorClAPerStep,
                       r * c.brakeDuctRearClAPerStep + 0.35 * rad * c.radiatorClAPerStep};
}

void VehiclePhysics::applyAeroSideForce(const Vec3& air) {
    const auto [sideN, f] = evaluateAeroSideForce(air.toArray(), angularVelocity.toArray(), ex.toArray(),
                                                  ey.toArray(), ez.toArray(), airDensity, aeroSideParams);
    if (sideN == 0.0) {
        return;
    }
    const Vec3 p = bodyPoint(0.0, aeroSideParams.posY, aeroSideParams.posZ);
    addForceAt(vec3(f), p);
}

void VehiclePhysics::addSideForce(double sideN, double z) {
    Vec3 f = ex;
    f.multiplyScalar(sideN);
    const Vec3 p = bodyPoint(0.0, aeroSideParams.posY, z);
    addForceAt(f, p);
}

std::pair<double, double> VehiclePhysics::addSidePastEdge(double yaw, double edgeSideN, double edgeDragN,
                                                          double dragN) {
    const double midZ = 0.5 * (cgToFrontM - cgToRearM);
    const SidePastEdge e = sidePastEdge(yaw, edgeSideN, edgeDragN, dragN, aeroSideParams.posZ, midZ);
    const double sideN = yaw > 0.0 ? -e.sideN : e.sideN;
    addSideForce(sideN, e.z);
    return {sideN, sideN * e.z};
}

Vec3 VehiclePhysics::airVelocity() const {
    Vec3 air = velocity;
    air.sub(windWorld);
    return air;
}

bool VehiclePhysics::applyMapSidePastEdge(const Vec3& air, double edgeDragShare) {
    const double vF = air.dot(ez);
    const double vSide = air.dot(ex);
    const double vSideLocal = vSide + angularVelocity.dot(ey) * aeroSideParams.posZ;
    const double vPlaneSq = vF * vF + vSideLocal * vSideLocal;
    const double yaw = airYawRad(vF, vSideLocal);
    if (vPlaneSq < 1.0 || !pastEdge(yaw)) {
        return false;
    }
    const double edgeSideN = 0.5 * airDensity * vPlaneSq * aeroSideParams.slopeArea * kSinEdge;
    const double speed = air.length();
    const double dragInPlaneN =
        speed > 1e-3 ? mapAeroDragN * (std::sqrt(vF * vF + vSide * vSide) / speed) : 0.0;
    addSidePastEdge(yaw, edgeSideN, dragInPlaneN * edgeDragShare, dragInPlaneN);
    return true;
}

void VehiclePhysics::applyMapAero(double h) {
    if (!config.aero.rhMap) {
        return;
    }
    const auto& map = *config.aero.rhMap;
    const double a = cgToFrontM;
    const double b = cgToRearM;
    const double l = wheelbaseM;
    const auto [rideF, nFront] = axleClearance(map.frontPickupY, a, 0, 1);
    const auto [rideR, nRear] = axleClearance(map.rearPickupY, -b, 2, 3);
    const double rakeDeg = exact::atan2(rideR - rideF, l) * kRad2Deg;
    const double pitchDelta = rakeDeg - staticRakeDeg;
    const AeroWakeState wake = carWake();
    const CoolingAero cool = coolingAero();
    const Vec3 air = airVelocity();
    const double vF = air.dot(ez);
    const double q = 0.5 * airDensity * vF * vF;
    const double rollDeg = roadRelativeRollRad(ex.toArray(), nFront, nRear) * kRad2Deg;
    const double yawDeg = airYawRad(vF, air.dot(ex)) * kRad2Deg;
    const MapLuts& ml = *mapLuts;
    const RhOut rh = evalRhMap(map, rideF, rideR);
    const double clMult = rh.cl * ml.rollCl.evaluate(rollDeg) * ml.yawCl.evaluate(yawDeg);
    const double cdMult = rh.cd * ml.rollCd.evaluate(rollDeg) * ml.yawCd.evaluate(yawDeg);
    const double balance =
        clampTs(rh.balance + ml.rollBalance.evaluate(rollDeg) + ml.yawBalance.evaluate(yawDeg), 0.0, 1.0);
    const auto& act = map.activeAero;
    const double open = drsBlend;
    const OpenFlaps flaps = openFlaps();
    const double dClAFront = flaps == OpenFlaps::Rear ? 0.0 : act.dClAFront;
    const double dClARear = flaps == OpenFlaps::Front ? 0.0 : act.dClARear;
    const double dFlaps = std::abs(act.dClAFront) + std::abs(act.dClARear);
    const double dCdA = flaps != OpenFlaps::FrontRear && dFlaps > 0.0
                            ? (act.dCdA * (std::abs(dClAFront) + std::abs(dClARear))) / dFlaps
                            : act.dCdA;
    const double clA = map.clA * clMult;
    double front = q * (clA * balance + dClAFront * open + cool.clAFront);
    double rear = q * (clA * (1.0 - balance) + dClARear * open + cool.clARear);
    double cdA = map.cdA * cdMult + dCdA * open + cool.cdA;
    // The port's own, not upstream's: the garage's wing clicks and aero package turn the wings of a car with
    // a map of ride heights too, as on physics V3 (upstream's trim only reaches a 4D map). Untrimmed, the
    // Rust's sum, bit for bit
    const std::array<double, 2> trim = v4Aero.trimDeg();
    for (const auto& wing : wings) {
        const auto& s = wing.spec;
        const double turn = s.name == WingName::FrontWing  ? trim[0]
                            : s.name == WingName::RearWing ? trim[1]
                                                           : 0.0;
        const double aoa = turn != 0.0 ? s.angleDeg + turn + pitchDelta : s.angleDeg + pitchDelta;
        const double fd = q * wing.aoaCl.evaluate(aoa) * s.area;
        const double share = clampTs((s.positionZ + b) / l, 0.0, 1.0);
        front += fd * share;
        rear += fd * (1.0 - share);
        cdA += wing.aoaCd.evaluate(aoa) * s.area;
    }
    const double edge = kYawMaxRad * kRad2Deg;
    double edgeDragShare = 1.0;
    if (std::abs(yawDeg) > edge && cdA > 1e-6) {
        const double more = ml.yawCd.evaluate(yawDeg) - ml.yawCd.evaluate(clampTs(yawDeg, -edge, edge));
        edgeDragShare = 1.0 - map.cdA * rh.cd * ml.rollCd.evaluate(rollDeg) * more / cdA;
    }
    front *= wake.frontDownforceMultiplier;
    rear *= wake.rearDownforceMultiplier;
    const double speed = air.length();
    const double drag = 0.5 * airDensity * speed * speed * cdA * wake.dragMultiplier;
    const double frontLag = aeroLag(h, map.frontDelayS);
    const double rearLag = aeroLag(h, map.rearDelayS);
    const double dragLag = aeroLag(h, map.dragDelayS);
    rideFront = rideF;
    rideRear = rideR;
    aeroYawDeg = std::abs(yawDeg);
    mapAeroFrontN += (front - mapAeroFrontN) * frontLag;
    mapAeroRearN += (rear - mapAeroRearN) * rearLag;
    mapAeroDragN += (drag - mapAeroDragN) * dragLag;
    for (std::size_t axle = 0; axle < 2; ++axle) {
        Vec3 f = ey;
        f.multiplyScalar(-(axle == 0 ? mapAeroFrontN : mapAeroRearN));
        const Vec3 p = bodyPoint(0.0, floorOffsetY, axle == 0 ? a : -b);
        addForceAt(f, p);
    }
    if (speed > 1e-3) {
        addDragAtCentre(air, mapAeroDragN / speed, std::nullopt);
    }
    if (!applyMapSidePastEdge(air, edgeDragShare)) {
        applyAeroSideForce(air);
    }
    aeroDownN = mapAeroFrontN + mapAeroRearN;
    aeroFrontN = mapAeroFrontN;
    aeroDragN = mapAeroDragN;
}

void VehiclePhysics::applyAeroV4(double h) {
    if (!v4Aero.map) {
        auto m = std::make_shared<AeroMap4D>(AeroMap4D::fromConfig(config));
        m->setTrimDeg(v4Aero.trimDeg());
        v4Aero.map = std::move(m);
    }
    const double frontTarget = config.aero.frontTargetHeight;
    const double rearTarget = config.aero.rearTargetHeight;
    const double a = cgToFrontM;
    const double b = cgToRearM;
    const double l = wheelbaseM;
    const auto [rideF, nFront] = axleClearance(floorOffsetY, a, 0, 1);
    const auto [rideR, nRear] = axleClearance(floorOffsetY, -b, 2, 3);
    const double roll = roadRelativeRollRad(ex.toArray(), nFront, nRear);
    const Vec3 air = airVelocity();
    const double vF = air.dot(ez);
    const double vSide = air.dot(ex);
    const double speed = air.length();
    const double yaw = airYawRad(vF, vSide);
    if (v4Aero.map->retargets(frontTarget, rearTarget)) {
        // `Arc::make_mut`: a map this car alone holds is changed in place, a shared one copied first
        if (v4Aero.map.use_count() == 1) {
            const_cast<AeroMap4D&>(*v4Aero.map).retarget(frontTarget, rearTarget);
        } else {
            auto copy = std::make_shared<AeroMap4D>(*v4Aero.map);
            copy->retarget(frontTarget, rearTarget);
            v4Aero.map = std::move(copy);
        }
    }
    const AeroSample4D s = v4Aero.map->sample(rideF, rideR, yaw, roll);
    const AeroWakeState wake = carWake();
    const CoolingAero cool = coolingAero();
    const double open = drsBlend;
    const OpenFlaps flaps = openFlaps();
    const double frontOpen = flaps == OpenFlaps::Rear ? 0.0 : open;
    const double rearOpen = flaps == OpenFlaps::Front ? 0.0 : open;
    const double clF = (s.clAFront + frontOpen * s.frontFlap[0] + rearOpen * s.rearFlap[0] + cool.clAFront) *
                       wake.frontDownforceMultiplier;
    const double clR = (s.clARear + frontOpen * s.frontFlap[1] + rearOpen * s.rearFlap[1] + cool.clARear) *
                       wake.rearDownforceMultiplier;
    const double cdExtra = frontOpen * s.frontFlap[2] + rearOpen * s.rearFlap[2] + cool.cdA;
    const double bodyY = config.aero.dragCentreY.value_or(0.0);
    const double cd = (s.cdA + cdExtra) * wake.dragMultiplier;
    const double cdY = (s.cdAY + cdExtra * bodyY) * wake.dragMultiplier;
    const double alpha = convectiveAeroLagAlpha(h, l, speed);
    auto& st = v4Aero;
    const double blend = st.lagStarted ? alpha : 1.0;
    const std::array<double, 4> targets{clF, clR, cd, cdY};
    std::array<double, 4> now{};
    for (std::size_t k = 0; k < 4; ++k) {
        st.lag[k] += (targets[k] - st.lag[k]) * blend;
        now[k] = wagnerAeroBlend(targets[k], st.lag[k]);
    }
    st.lagStarted = true;
    st.diffuserVelMs = st.rhRearValid && h > 0.0 ? (rideR - st.rhRearPrev) / h : 0.0;
    st.rhRearPrev = rideR;
    st.rhRearValid = true;
    st.floorStallFraction = s.floorStallFraction;
    Vec3 liftUp = ey;
    if (config.aero.liftNormalToAir == true && speed > 1.0) {
        liftUp.addScaledVector(air, -ey.dot(air) / (speed * speed));
        const double len = liftUp.length();
        if (len > 1e-6) {
            liftUp.multiplyScalar(1.0 / len);
        } else {
            liftUp = ey;
        }
    }
    const double q = 0.5 * airDensity * vF * vF;
    const double frontN = q * now[0];
    const double rearN = q * now[1];
    for (const auto& [fd, z] : {std::pair{frontN, a}, std::pair{rearN, -b}}) {
        Vec3 f = liftUp;
        f.multiplyScalar(-fd);
        const Vec3 p = bodyPoint(0.0, floorOffsetY, z);
        addForceAt(f, p);
    }
    const double dragN = 0.5 * airDensity * speed * speed * now[2];
    if (speed > 1e-3) {
        std::optional<double> centre;
        if (now[2] > 1e-6) {
            centre = now[3] / now[2];
        }
        addDragAtCentre(air, dragN / speed, centre);
    }
    const double vPlaneSq = vF * vF + vSide * vSide;
    const double qPlane = 0.5 * airDensity * vPlaneSq;
    double sideN = 0.0;
    double yawMomentNm = 0.0;
    if (pastEdge(yaw)) {
        const double dragInPlaneN = dragN * (std::sqrt(vPlaneSq) / speed);
        std::tie(sideN, yawMomentNm) =
            addSidePastEdge(yaw, qPlane * std::abs(s.cyASide), dragInPlaneN, dragInPlaneN);
    } else if (std::abs(vF) > 1.0) {
        sideN = qPlane * s.cyASide;
        yawMomentNm = qPlane * s.cmYawA;
        if (sideN != 0.0) {
            addSideForce(sideN, s.cmYawA / s.cyASide);
        }
    }
    v4Aero.sideN = sideN;
    v4Aero.yawMomentNm = yawMomentNm;
    rideFront = rideF;
    rideRear = rideR;
    aeroYawDeg = std::abs(yaw) * kRad2Deg;
    aeroDownN = frontN + rearN;
    aeroFrontN = frontN;
    aeroDragN = dragN;
}

std::optional<GroundHit> VehiclePhysics::plankRefHit(std::size_t r, double x, double z) const {
    const auto& rf = plankGroundRef;
    if (rf[r] == 0.0) {
        return std::nullopt;
    }
    const double ny = js::max(0.2, rf[r + 5]);
    GroundHit hit;
    hit.height = rf[r + 3] - (rf[r + 4] * (x - rf[r + 1]) + rf[r + 6] * (z - rf[r + 2])) / ny;
    setNormal(hit, rf[r + 4], rf[r + 5], rf[r + 6]);
    return hit;
}

void VehiclePhysics::storePlankRef(std::size_t r, bool found, double x, double z, const GroundHit& hit) {
    auto& rf = plankGroundRef;
    rf[r] = found ? 1.0 : 0.0;
    rf[r + 1] = x;
    rf[r + 2] = z;
    rf[r + 3] = hit.height;
    rf[r + 4] = hit.normal.x;
    rf[r + 5] = hit.normal.y;
    rf[r + 6] = hit.normal.z;
}

void VehiclePhysics::applyPlankContact(double h, bool firstOfStep, Ground& ground) {
    plankLog.spanS += h;
    if (config.aero.plankPhysics) {
        applyWearingPlank(h, firstOfStep, ground);
        return;
    }
    const auto& pl = config.aero.plank;
    const double y = pl ? pl->y : floorOffsetY;
    const bool lite = aiLitePhysics && kAiLiteLevers.plankProbeOncePerStep;
    GroundHit hit;
    for (std::size_t axle = 0; axle < 2; ++axle) {
        const double z = pl ? (axle == 0 ? pl->frontZ : pl->rearZ) : (axle == 0 ? cgToFrontM : -cgToRearM);
        const Vec3 p = bodyPoint(0.0, y, z);
        const std::size_t r = axle * 7;
        if (lite && !firstOfStep) {
            const auto ref = plankRefHit(r, p.x, p.z);
            if (!ref) {
                continue;
            }
            hit.height = ref->height;
            hit.normal = ref->normal;
        } else {
            const bool found = ground.at({p.x, p.z}, p.y + kPlankProbeUpM, hit);
            if (lite) {
                storePlankRef(r, found, p.x, p.z, hit);
            }
            if (!found) {
                continue;
            }
        }
        const double pen = hit.height - p.y;
        logPlankClearance(axle, -pen);
        if (pen <= 0.0) {
            continue;
        }
        const Vec3 n{hit.normal.x, hit.normal.y, hit.normal.z};
        Vec3 rr;
        rr.subVectors(p, position);
        Vec3 v;
        v.crossVectors(angularVelocity, rr).add(velocity);
        const double vn = v.dot(n);
        const double fn = js::max(0.0, kPlankRate * pen * n.y - kPlankDamp * vn);
        Vec3 f = n;
        f.multiplyScalar(fn);
        v.addScaledVector(n, -vn);
        const double vt = v.length();
        if (vt > 1e-3) {
            f.addScaledVector(v, (-kPlankFriction * fn * js::min(1.0, vt / 0.5)) / vt);
        }
        addForceAt(f, p);
        const double work = vt > 1e-3 ? kPlankFriction * fn * js::min(1.0, vt / 0.5) * vt * h : 0.0;
        logPlankContact(axle, fn, work, h);
    }
}

void VehiclePhysics::probePlankOutline(double dt, Ground& ground) {
    if (!config.aero.plankOutline) {
        return;
    }
    const auto& o = *config.aero.plankOutline;
    const std::size_t n = std::min(o.points.size(), kPlankOutlineMax);
    GroundHit hit;
    for (std::size_t k = 0; k < n; ++k) {
        const auto& pt = o.points[k];
        Vec3 p = Vec3{pt.x, o.y, pt.z}.rotated(quaternion);
        p.add(position);
        if (!ground.at({p.x, p.z}, p.y + kPlankProbeUpM, hit)) {
            continue;
        }
        if (hit.height > p.y + kPlankProbeUpM) {
            continue;
        }
        // Every ground the game drives on has the road's micro-texture (lc-track's `micro_texture`)
        const CircuitRoadProfile* profile = hit.surface == Surface::PitLane ? nullptr : roadProfile;
        const double textureM =
            roadTextureHeightM(p.x, p.z, kPlankOutlineTextureHalfLengthM, nullptr, profile, 1.0);
        const double clearM = p.y - (hit.height + textureM);
        auto& log = outlineLog;
        if (clearM < log.minClearM[k]) {
            log.minClearM[k] = clearM;
        }
        if (clearM <= 0.0) {
            log.contactS[k] += dt;
        }
    }
}

void VehiclePhysics::logPlankClearance(std::size_t k, double clearanceM) {
    auto& log = plankLog.minClearM;
    if (clearanceM < log[k]) {
        log[k] = clearanceM;
    }
}

void VehiclePhysics::logPlankContact(std::size_t k, double fn, double workJ, double h) {
    if (std::isnan(fn) || fn <= 0.0) {
        return;
    }
    auto& log = plankLog;
    if (fn > log.peakN[k]) {
        log.peakN[k] = fn;
    }
    log.workJ[k] += workJ;
    log.contactS[k] += h;
}

void VehiclePhysics::takePlankContact(PlankContactTelemetry& into, double rigUpM) {
    const auto& pl = config.aero.plank;
    const double y = (pl ? pl->y : floorOffsetY) + rigUpM;
    const double frontZ = pl ? pl->frontZ : cgToFrontM;
    const double rearZ = pl ? pl->rearZ : -cgToRearM;
    const bool corners = config.aero.plankPhysics.has_value();
    const std::size_t n = corners ? 4 : 2;
    for (std::size_t k = 0; k < n; ++k) {
        into.points[3 * k] = corners ? (k % 2 == 0 ? kPlankHalfWidthM : -kPlankHalfWidthM) : 0.0;
        into.points[3 * k + 1] = corners ? y + 0.001 * plankWearMm[k] : y;
        into.points[3 * k + 2] = (corners ? k < 2 : k == 0) ? frontZ : rearZ;
    }
    into.count = static_cast<double>(n);
    into.halfWidthM = kPlankHalfWidthM;
    auto& log = plankLog;
    for (std::size_t k = 0; k < 4; ++k) {
        into.peakN[k] = js::max(into.peakN[k], log.peakN[k]);
        into.workJ[k] += log.workJ[k];
        into.contactS[k] += log.contactS[k];
        into.minClearanceM[k] = js::min(into.minClearanceM[k], log.minClearM[k]);
        log.peakN[k] = 0.0;
        log.workJ[k] = 0.0;
        log.contactS[k] = 0.0;
        log.minClearM[k] = kPlankFarM;
    }
    into.spanS += log.spanS;
    log.spanS = 0.0;
    if (!config.aero.plankOutline) {
        return;
    }
    const auto& o = *config.aero.plankOutline;
    if (!into.outline) {
        into.outline = PlankOutlineTelemetry{};
    }
    auto& out = *into.outline;
    auto& ol = outlineLog;
    const std::size_t m = std::min(o.points.size(), kPlankOutlineMax);
    out.count = static_cast<double>(m);
    for (std::size_t k = 0; k < m; ++k) {
        const auto& pt = o.points[k];
        out.points[3 * k] = pt.x;
        out.points[3 * k + 1] = o.y + rigUpM;
        out.points[3 * k + 2] = pt.z;
        out.skid[k] = pt.skid ? 1.0 : 0.0;
    }
    for (std::size_t k = 0; k < kPlankOutlineMax; ++k) {
        out.minClearanceM[k] = js::min(out.minClearanceM[k], ol.minClearM[k]);
        out.contactS[k] += ol.contactS[k];
        ol.minClearM[k] = kPlankFarM;
        ol.contactS[k] = 0.0;
    }
}

void VehiclePhysics::applyWearingPlank(double h, bool firstOfStep, Ground& ground) {
    if (!config.aero.plankPhysics) {
        return;
    }
    const auto pp = *config.aero.plankPhysics;
    const auto& pl = config.aero.plank;
    const double y = pl ? pl->y : floorOffsetY;
    const double halfW = kPlankHalfWidthM;
    const double frontZ = pl ? pl->frontZ : cgToFrontM;
    const double rearZ = pl ? pl->rearZ : -cgToRearM;
    std::array<double, 4> xs{};
    std::array<double, 4> ys{};
    std::array<double, 4> zs{};
    double maxPy = -std::numeric_limits<double>::infinity();
    for (std::size_t k = 0; k < 4; ++k) {
        const double z = k < 2 ? frontZ : rearZ;
        const double wornM = 0.001 * plankWearMm[k];
        const Vec3 p = bodyPoint(k % 2 == 0 ? halfW : -halfW, y + wornM, z);
        xs[k] = p.x;
        ys[k] = p.y;
        zs[k] = p.z;
        if (p.y > maxPy) {
            maxPy = p.y;
        }
    }
    const bool lite = aiLitePhysics && kAiLiteLevers.plankProbeOncePerStep;
    std::array<GroundHit, 4> hits{};
    unsigned foundMask = 0;
    if (lite && !firstOfStep) {
        for (std::size_t k = 0; k < 4; ++k) {
            if (const auto ref = plankRefHit(k * 7, xs[k], zs[k])) {
                foundMask |= 1U << k;
                hits[k].height = ref->height;
                hits[k].normal = ref->normal;
            }
        }
    } else {
        if (ground.atOnce()) {
            const std::array<GroundPoint, 4> places{GroundPoint{xs[0], zs[0]}, GroundPoint{xs[1], zs[1]},
                                                    GroundPoint{xs[2], zs[2]}, GroundPoint{xs[3], zs[3]}};
            foundMask = ground.atEach(places, maxPy + kPlankProbeUpM, hits, 4);
        } else {
            for (std::size_t k = 0; k < 4; ++k) {
                if (ground.at({xs[k], zs[k]}, ys[k] + kPlankProbeUpM, hits[k])) {
                    foundMask |= 1U << k;
                }
            }
        }
        if (lite) {
            for (std::size_t k = 0; k < 4; ++k) {
                if (((foundMask >> k) & 1U) != 0) {
                    storePlankRef(k * 7, true, xs[k], zs[k], hits[k]);
                } else {
                    plankGroundRef[k * 7] = 0.0;
                }
            }
        }
    }
    const Vec3 pos = position;
    for (std::size_t k = 0; k < 4; ++k) {
        if (((foundMask >> k) & 1U) == 0) {
            continue;
        }
        const GroundHit hit = hits[k];
        const double py = ys[k];
        if (hit.height > py + kPlankProbeUpM) {
            continue;
        }
        const double pen = hit.height - py;
        logPlankClearance(k, -pen);
        if (pen <= 0.0) {
            continue;
        }
        const Vec3 p{xs[k], py, zs[k]};
        const Vec3 n{hit.normal.x, hit.normal.y, hit.normal.z};
        Vec3 rr;
        rr.subVectors(p, pos);
        Vec3 v;
        v.crossVectors(angularVelocity, rr).add(velocity);
        const double vn = v.dot(n);
        const double elastic =
            0.25 * (pp.kLinearNm * pen + (pp.kExpNm / pp.betaPerM) *
                                             (exact::exp(pp.betaPerM * js::min(pen, kPlankExpCapM)) - 1.0));
        const double fn = js::max(0.0, elastic * n.y - 0.25 * pp.dampNsPerM * vn);
        Vec3 f = n;
        f.multiplyScalar(fn);
        v.addScaledVector(n, -vn);
        const double vt = v.length();
        if (vt > 1e-3) {
            f.addScaledVector(v, (-pp.frictionMu * fn * js::min(1.0, vt / 0.5)) / vt);
            plankWearMm[k] = js::min(pp.initialWearMarginMm,
                                     plankWearMm[k] + pp.wearMmPerMj * pp.frictionMu * fn * vt * h * 1e-6);
        }
        addForceAt(f, p);
        const double work = vt > 1e-3 ? pp.frictionMu * fn * js::min(1.0, vt / 0.5) * vt * h : 0.0;
        logPlankContact(k, fn, work, h);
    }
}

} // namespace lcd::v4
