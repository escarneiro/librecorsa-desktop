#include "v4/world/obb.hpp"

#include "v4/rust.hpp"
#include "v4/world/ai_js.hpp"

#include <cmath>
#include <limits>

namespace lcd::v4 {

ObbCollisionResolution resolveCarToCarObbCollision(const RigidBodyCollisionCar& a,
                                                   const RigidBodyCollisionCar& b, double restitution,
                                                   double friction) {
    // Quick vertical and bounding-sphere rejection (a NaN is no contact)
    if (!(std::abs(a.y - b.y) <= 1.4))
        return {};
    const double aX = a.x + a.fwdX * a.centreAheadM;
    const double aZ = a.z + a.fwdZ * a.centreAheadM;
    const double dx = b.x + b.fwdX * b.centreAheadM - aX;
    const double dz = b.z + b.fwdZ * b.centreAheadM - aZ;
    const double maxRad = jsHypot(a.halfLengthM, a.halfWidthM) + jsHypot(b.halfLengthM, b.halfWidthM);
    if (!(dx * dx + dz * dz <= maxRad * maxRad))
        return {};

    // Forward = (fwdX, fwdZ), Left = (fwdZ, -fwdX)
    const double aFx = a.fwdX, aFz = a.fwdZ, aLx = a.fwdZ, aLz = -a.fwdX;
    const double bFx = b.fwdX, bFz = b.fwdZ, bLx = b.fwdZ, bLz = -b.fwdX;

    double minOverlap = std::numeric_limits<double>::infinity();
    double bestNx = 0.0;
    double bestNz = 0.0;
    for (int i = 0; i < 4; i++) {
        double ux = i == 0 ? aFx : i == 1 ? aLx : i == 2 ? bFx : bLx;
        double uz = i == 0 ? aFz : i == 1 ? aLz : i == 2 ? bFz : bLz;
        const double len = jsHypot(ux, uz);
        if (len < 1e-6)
            continue;
        ux /= len;
        uz /= len;
        const double projA =
            a.halfLengthM * std::abs(ux * aFx + uz * aFz) + a.halfWidthM * std::abs(ux * aLx + uz * aLz);
        const double projB =
            b.halfLengthM * std::abs(ux * bFx + uz * bFz) + b.halfWidthM * std::abs(ux * bLx + uz * bLz);
        const double centerDist = dx * ux + dz * uz;
        const double overlap = projA + projB - std::abs(centerDist);
        if (overlap <= 0.0)
            return {};
        if (overlap < minOverlap) {
            minOverlap = overlap;
            const double sign = centerDist >= 0.0 ? 1.0 : -1.0;
            bestNx = ux * sign;
            bestNz = uz * sign;
        }
    }

    // Contact point midway across the normal overlap and the tangent overlap
    const double contactDistA = a.halfLengthM * std::abs(bestNx * aFx + bestNz * aFz) +
                                a.halfWidthM * std::abs(bestNx * aLx + bestNz * aLz) - 0.5 * minOverlap;
    const double perpX = -bestNz;
    const double perpZ = bestNx;
    const double extAt = a.halfLengthM * std::abs(perpX * aFx + perpZ * aFz) +
                         a.halfWidthM * std::abs(perpX * aLx + perpZ * aLz);
    const double extBt = b.halfLengthM * std::abs(perpX * bFx + perpZ * bFz) +
                         b.halfWidthM * std::abs(perpX * bLx + perpZ * bLz);
    const double dtCenter = dx * perpX + dz * perpZ;
    const double tMin = js::max(-extAt, dtCenter - extBt);
    const double tMax = js::min(extAt, dtCenter + extBt);
    const double contactTangentA = 0.5 * (tMin + tMax);

    const double cx = aX + bestNx * contactDistA + perpX * contactTangentA;
    const double cz = aZ + bestNz * contactDistA + perpZ * contactTangentA;

    const double rAx = cx - a.x;
    const double rAz = cz - a.z;
    const double rBx = cx - b.x;
    const double rBz = cz - b.z;

    // ω × r with ω = (0, yawRate, 0)
    const double vpAx = a.vx + a.yawRateRadS * rAz;
    const double vpAz = a.vz - a.yawRateRadS * rAx;
    const double vpBx = b.vx + b.yawRateRadS * rBz;
    const double vpBz = b.vz - b.yawRateRadS * rBx;

    const double rvx = vpBx - vpAx;
    const double rvz = vpBz - vpAz;
    const double vn = rvx * bestNx + rvz * bestNz;

    const double sep = js::min(kObbMaxSeparationM, 0.5 * minOverlap + 0.012);
    ObbCollisionResolution out;
    out.collided = true;
    out.penetrationM = minOverlap;
    out.nx = bestNx;
    out.nz = bestNz;
    out.contactX = cx;
    out.contactZ = cz;
    out.posDeltaA = {-bestNx * sep, -bestNz * sep};
    out.posDeltaB = {bestNx * sep, bestNz * sep};
    // Already separating: the position push only
    if (vn >= 0.0)
        return out;

    // (r × n)_y = r_z n_x − r_x n_z
    const double rnA = rAz * bestNx - rAx * bestNz;
    const double rnB = rBz * bestNx - rBx * bestNz;
    const double invMassA = 1.0 / js::max(100.0, a.massKg);
    const double invMassB = 1.0 / js::max(100.0, b.massKg);
    const double invIa = 1.0 / js::max(100.0, a.yawInertiaKgM2);
    const double invIb = 1.0 / js::max(100.0, b.yawInertiaKgM2);

    const double invEffMassN = invMassA + invMassB + rnA * rnA * invIa + rnB * rnB * invIb;
    const double jn = (-(1.0 + restitution) * vn) / invEffMassN;

    // Tangential friction impulse
    double tx = rvx - vn * bestNx;
    double tz = rvz - vn * bestNz;
    const double vt = jsHypot(tx, tz);
    double jt = 0.0;
    if (vt > 1e-4) {
        tx /= vt;
        tz /= vt;
        const double rtA = rAz * tx - rAx * tz;
        const double rtB = rBz * tx - rBx * tz;
        const double invEffMassT = invMassA + invMassB + rtA * rtA * invIa + rtB * rtB * invIb;
        jt = js::max(-friction * jn, js::min(friction * jn, -vt / invEffMassT));
    }

    const double jx = jn * bestNx + jt * tx;
    const double jz = jn * bestNz + jt * tz;

    // (r × J)_y = r_z J_x − r_x J_z
    const double torqueYa = -(rAz * jx - rAx * jz);
    const double torqueYb = rBz * jx - rBx * jz;

    out.impactSpeedMs = -vn;
    out.velDeltaA = {-jx * invMassA, -jz * invMassA};
    out.velDeltaB = {jx * invMassB, jz * invMassB};
    out.yawDeltaA = torqueYa * invIa;
    out.yawDeltaB = torqueYb * invIb;
    return out;
}

double fieldContactYawCap(double impactMs) {
    return aiClamp(0.25 + 0.09 * impactMs, kContactMaxDyawRads, 2.5);
}

double fieldContactDvCap(double impactMs) {
    return js::max(kContactMaxDvMs, 2.0 + 1.3 * impactMs);
}

ObbCarState ObbCarState::of(const VehiclePhysics& v) {
    // V4 has the yaw inertia of the car as it is, its hubs and fuel at their places
    const double cg = v.config.chassis.cgHeight;
    const Quat& q = v.quaternion;
    const Vec3 up = Vec3(0.0, 1.0, 0.0).rotated(q);
    const Vec3 fwd = Vec3(0.0, 0.0, 1.0).rotated(q);
    const Vec3 left = Vec3(1.0, 0.0, 0.0).rotated(q);
    ObbCarState s;
    s.worldX = v.position.x + up.x * -cg;
    s.worldY = v.position.y + up.y * -cg;
    s.worldZ = v.position.z + up.z * -cg;
    s.qx = q.x;
    s.qy = q.y;
    s.qz = q.z;
    s.qw = q.w;
    s.vxMs = v.velocity.dot(fwd);
    s.vyMs = v.velocity.dot(left);
    s.yawRateRadS = -v.angularVelocity.dot(up);
    s.massKg = v.totalMassKg;
    s.yawInertiaKgM2 = (v.inertiaBody.y * v.totalMassKg) / v.totalMassKg;
    return s;
}

void fillObb(const ObbCarState& s, const ContactBox& b, RigidBodyCollisionCar& out) {
    // Model +z rotated by q, projected on the ground
    double fx = 2.0 * (s.qx * s.qz + s.qw * s.qy);
    double fz = 1.0 - 2.0 * (s.qx * s.qx + s.qy * s.qy);
    const double h = jsHypot(fx, fz);
    // `|| 1`: a zero or NaN length divides by 1
    const double fl = h == 0.0 || std::isnan(h) ? 1.0 : h;
    fx /= fl;
    fz /= fl;
    out.x = s.worldX;
    out.y = s.worldY;
    out.z = s.worldZ;
    out.fwdX = fx;
    out.fwdZ = fz;
    out.vx = s.vxMs * fx + s.vyMs * fz;
    out.vz = s.vxMs * fz - s.vyMs * fx;
    out.yawRateRadS = -s.yawRateRadS;
    out.halfLengthM = b.halfLengthM;
    out.halfWidthM = b.halfWidthM;
    out.centreAheadM = b.centreAheadM;
    out.massKg = s.massKg;
    out.yawInertiaKgM2 = s.yawInertiaKgM2;
}

ObbDeltas clampObbDeltas(std::array<double, 2> pos, std::array<double, 2> vel, double yaw, double maxDv,
                         double maxYaw) {
    const double pl = jsHypot(pos[0], pos[1]);
    const double ps = pl > kContactMaxPosM ? kContactMaxPosM / pl : 1.0;
    const double vl = jsHypot(vel[0], vel[1]);
    const double vs = vl > maxDv ? maxDv / vl : 1.0;
    const double y = aiClamp(yaw, -maxYaw, maxYaw);
    return {pos[0] * ps, pos[1] * ps, vel[0] * vs, vel[1] * vs, y};
}

ObbDeltas applyObbDeltas(VehiclePhysics& v, std::array<double, 2> pos, std::array<double, 2> vel, double yaw,
                         double maxDv, double maxYaw) {
    const ObbDeltas d = clampObbDeltas(pos, vel, yaw, maxDv, maxYaw);
    v.applyRigidBodyCollision(d.dx, d.dz, d.dvx, d.dvz, d.dyaw);
    return d;
}

std::pair<double, double> worldToCarLocal(double px, double pz, double cx, double cz, double fwdX,
                                          double fwdZ) {
    const double dx = px - cx;
    const double dz = pz - cz;
    return {dx * fwdZ - dz * fwdX, dx * fwdX + dz * fwdZ};
}

} // namespace lcd::v4
