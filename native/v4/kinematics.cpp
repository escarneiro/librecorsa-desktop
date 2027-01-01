#include "v4/kinematics.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <cmath>
#include <numbers>
#include <utility>

namespace lcd::v4 {

namespace {

constexpr std::array<Vec3a, 6> kF1FrontHardpoints{{
    {0.68522, 0.223332, -0.0138},
    {0.64544, 0.157367, -0.3252},
    {0.6874, 0.021199, 0.0715},
    {0.64544, -0.017681, -0.3252},
    {0.12506, 0.17361, -0.0138},
    {0.0725, -0.025136, 0.0185},
}};
constexpr std::array<Vec3a, 6> kF1RearHardpoints{{
    {0.66332, 0.103062, 0.342009},
    {0.738479, 0.182562, 0.079167},
    {0.69821, 0.025027, 0.052143},
    {0.74228, -0.01693, -0.212241},
    {0.119245, 0.196534, 0.06647},
    {0.09259, 0.0129, 0.052143},
}};
constexpr std::array<Vec3a, 8> kGt3FrontHardpoints{{
    {0.440, 0.098, 0.197},
    {0.440, 0.072, -0.145},
    {0.487, -0.122, 0.215},
    {0.487, -0.155, -0.155},
    {0.128, 0.135, -0.025},
    {0.098, -0.128, 0.017},
    {0.447, -0.120, 0.160},
    {0.110, -0.112, 0.140},
}};
constexpr std::array<Vec3a, 8> kGt3RearHardpoints{{
    {0.440, 0.092, 0.251},
    {0.440, 0.092, -0.123},
    {0.520, -0.125, 0.160},
    {0.520, -0.112, -0.221},
    {0.128, 0.148, 0.052},
    {0.110, -0.112, -0.055},
    {0.505, -0.109, -0.250},
    {0.110, -0.100, -0.165},
}};

constexpr double kLutMinZ = -0.16;
constexpr double kLutMaxZ = 0.16;
constexpr std::size_t kLutIntervals = 128;
constexpr std::size_t kLutSamples = kLutIntervals + 1;
constexpr double kLutInvDz = static_cast<double>(kLutIntervals) / (kLutMaxZ - kLutMinZ);
constexpr std::size_t kLutStride = 39;
constexpr double kMaxArmAngleRad = 0.95;
constexpr double kTwoPi = 2.0 * std::numbers::pi;

double hypot3OrOne(double x, double y, double z) {
    const double h = jsHypot(x, y, z);
    return h == 0.0 || std::isnan(h) ? 1.0 : h;
}

double signOrOne(double x) {
    return x == 0.0 || std::isnan(x) || x > 0.0 ? 1.0 : -1.0;
}

Vec3a sub(const Vec3a& a, const Vec3a& b) {
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

std::pair<Vec3a, Vec3a> rotateAroundAxis(double vx, double vy, double vz, double kx, double ky, double kz,
                                         double angle) {
    const double c = exact::cos(angle);
    const double s = exact::sin(angle);
    const double dot = kx * vx + ky * vy + kz * vz;
    const double cx = ky * vz - kz * vy;
    const double cy = kz * vx - kx * vz;
    const double cz = kx * vy - ky * vx;
    const Vec3a out{vx * c + cx * s + kx * dot * (1.0 - c), vy * c + cy * s + ky * dot * (1.0 - c),
                    vz * c + cz * s + kz * dot * (1.0 - c)};
    const Vec3a d{-vx * s + cx * c + kx * dot * s, -vy * s + cy * c + ky * dot * s,
                  -vz * s + cz * c + kz * dot * s};
    return {out, d};
}

Vec3a rotateCosSin(double vx, double vy, double vz, double kx, double ky, double kz, double c, double s) {
    const double dot = kx * vx + ky * vy + kz * vz;
    return {vx * c + (ky * vz - kz * vy) * s + kx * dot * (1.0 - c),
            vy * c + (kz * vx - kx * vz) * s + ky * dot * (1.0 - c),
            vz * c + (kx * vy - ky * vx) * s + kz * dot * (1.0 - c)};
}

double fastWrapAngle(double a) {
    if (a > std::numbers::pi)
        return a - kTwoPi;
    if (a <= -std::numbers::pi)
        return a + kTwoPi;
    return a;
}

double tieRodPsi(const Vec3a& bc, const Vec3a& k1, const Vec3a& armA, double tieRodLenSq, double armSq) {
    const double bcX = bc[0], bcY = bc[1], bcZ = bc[2];
    const double k1x = k1[0], k1y = k1[1], k1z = k1[2];
    const double kArm = k1x * armA[0] + k1y * armA[1] + k1z * armA[2];
    const double kBc = k1x * bcX + k1y * bcY + k1z * bcZ;
    const double pCos = bcX * armA[0] + bcY * armA[1] + bcZ * armA[2] - kBc * kArm;
    const double qSin = bcX * (k1y * armA[2] - k1z * armA[1]) + bcY * (k1z * armA[0] - k1x * armA[2]) +
                        bcZ * (k1x * armA[1] - k1y * armA[0]);
    const double rhs = 0.5 * (tieRodLenSq - (bcX * bcX + bcY * bcY + bcZ * bcZ) - armSq) - kBc * kArm;
    const double pq = jsHypot(pCos, qSin);
    if (!(pq > 1e-9))
        return 0.0;
    // V8's atan2 to the bit (lc-sim's `js::atan2`), as the Rust keeps it here
    const double phase = js::atan2(qSin, pCos);
    const double spread = exact::acos(js::max(-1.0, js::min(1.0, rhs / pq)));
    const double psiA = fastWrapAngle(phase + spread);
    const double psiB = fastWrapAngle(phase - spread);
    return std::fabs(psiA) < std::fabs(psiB) ? psiA : psiB;
}

struct Knot {
    const DoubleWishboneHardpoints& hp;
    Vec3a k0;
    Vec3a arm0;
    double armSq;
    double tieRodLenSq;

    void write(double* o, const Vec3a& top, const Vec3a& bot, double kpiRad, double casterRad,
               const Vec3a& k1, const Vec3a& vB, const Vec3a& om0) const {
        const auto [k0x, k0y, k0z] = k0;
        const auto [k1x, k1y, k1z] = k1;
        double alX = k0y * k1z - k0z * k1y;
        double alY = k0z * k1x - k0x * k1z;
        double alZ = k0x * k1y - k0y * k1x;
        const double alSin = jsHypot(alX, alY, alZ);
        const double alCos = k0x * k1x + k0y * k1y + k0z * k1z;
        if (alSin > 1e-12) {
            alX /= alSin;
            alY /= alSin;
            alZ /= alSin;
        } else {
            alX = 1.0;
            alY = 0.0;
            alZ = 0.0;
        }
        const Vec3a armA = rotateCosSin(arm0[0], arm0[1], arm0[2], alX, alY, alZ, alCos, alSin);
        const Vec3a axisA = rotateCosSin(1.0, 0.0, 0.0, alX, alY, alZ, alCos, alSin);
        const Vec3a hubA = rotateCosSin(-hp.tyreBottom[0], -hp.tyreBottom[1], -hp.tyreBottom[2], alX, alY,
                                        alZ, alCos, alSin);
        const Vec3a& cs0 = hp.carSteer;
        const double psi0 = tieRodPsi(sub(bot, cs0), k1, armA, tieRodLenSq, armSq);
        const double psiCos0 = exact::cos(psi0);
        const double psiSin0 = exact::sin(psi0);
        const Vec3a armS = rotateCosSin(armA[0], armA[1], armA[2], k1x, k1y, k1z, psiCos0, psiSin0);
        const Vec3a spin = rotateCosSin(axisA[0], axisA[1], axisA[2], k1x, k1y, k1z, psiCos0, psiSin0);
        const Vec3a hub = rotateCosSin(hubA[0], hubA[1], hubA[2], k1x, k1y, k1z, psiCos0, psiSin0);
        const auto [botX, botY, botZ] = bot;
        const double wX0 = botX + hub[0];
        const double wY0 = botY + hub[1];
        const double wZ0 = botZ + hub[2];
        const auto [aX0, aY0, aZ0] = spin;
        const double uprightCamber0 = exact::asin(js::max(-1.0, js::min(1.0, aY0)));
        const double toeIn0 = exact::atan2(-aZ0, aX0);
        const double invGLen0 = 1.0 / std::sqrt(js::max(1e-9, 1.0 - aY0 * aY0));
        const double gUnitX0 = aY0 * aX0 * invGLen0;
        const double gUnitY0 = (aY0 * aY0 - 1.0) * invGLen0;
        const double gUnitZ0 = aY0 * aZ0 * invGLen0;
        const auto [rsX, rsY, rsZ] = armS;
        const auto [vBx, vBy, vBz] = vB;
        const auto [om0x, om0y, om0z] = om0;
        const double tcX = botX + rsX - cs0[0];
        const double tcY = botY + rsY - cs0[1];
        const double tcZ = botZ + rsZ - cs0[2];
        const double vsX = vBx + om0y * rsZ - om0z * rsY;
        const double vsY = vBy + om0z * rsX - om0x * rsZ;
        const double vsZ = vBz + om0x * rsY - om0y * rsX;
        const double turnDen =
            tcX * (k1y * rsZ - k1z * rsY) + tcY * (k1z * rsX - k1x * rsZ) + tcZ * (k1x * rsY - k1y * rsX);
        const double turnRate0 =
            std::fabs(turnDen) > 1e-9 ? -(tcX * vsX + tcY * vsY + tcZ * vsZ) / turnDen : 0.0;
        const double absDpsiDrack0 = std::fabs(turnDen) > 1e-9 ? std::fabs(tcX / turnDen) : 0.0;
        const double omX0 = om0x + turnRate0 * k1x;
        const double omY0 = om0y + turnRate0 * k1y;
        const double omZ0 = om0z + turnRate0 * k1z;
        const double vWx0 = vBx + omY0 * hub[2] - omZ0 * hub[1];
        const double vWy0 = vBy + omZ0 * hub[0] - omX0 * hub[2];
        const double vWz0 = vBz + omX0 * hub[1] - omY0 * hub[0];
        const double perHub0 = 1.0 / (std::fabs(vWy0) > 0.2 ? vWy0 : 1.0);
        const std::array<double, kLutStride> v{top[0],
                                               top[1],
                                               top[2],
                                               botX,
                                               botY,
                                               botZ,
                                               kpiRad,
                                               casterRad,
                                               k1x,
                                               k1y,
                                               k1z,
                                               armA[0],
                                               armA[1],
                                               armA[2],
                                               axisA[0],
                                               axisA[1],
                                               axisA[2],
                                               hubA[0],
                                               hubA[1],
                                               hubA[2],
                                               vBx,
                                               vBy,
                                               vBz,
                                               om0x,
                                               om0y,
                                               om0z,
                                               uprightCamber0,
                                               toeIn0,
                                               wX0,
                                               wY0,
                                               wZ0,
                                               gUnitX0,
                                               gUnitY0,
                                               gUnitZ0,
                                               vWx0 * perHub0,
                                               vWz0 * perHub0,
                                               (omY0 * gUnitZ0 - omZ0 * gUnitY0) * perHub0,
                                               (omX0 * gUnitY0 - omY0 * gUnitX0) * perHub0,
                                               absDpsiDrack0};
        for (std::size_t k = 0; k < kLutStride; ++k)
            o[k] = v[k];
    }
};

double knotZ(std::size_t i) {
    return kLutMinZ + (static_cast<double>(i) / static_cast<double>(kLutIntervals)) * (kLutMaxZ - kLutMinZ);
}

std::pair<Vec3a, Vec3a> lowerJoint(const Vec3a& rL0, const Vec3a& kl, double liftSign, double armLen,
                                   double z, double sinCap, double angCap, int iters) {
    double theta = liftSign * exact::asin(js::max(-sinCap, js::min(sinCap, z / armLen)));
    for (int it = 0; it < iters; ++it) {
        const auto [rot, d] = rotateAroundAxis(rL0[0], rL0[1], rL0[2], kl[0], kl[1], kl[2], theta);
        const double errY = rot[1] - rL0[1] - z;
        if (std::fabs(d[1]) < 1e-4)
            break;
        theta = js::max(-angCap, js::min(angCap, theta - errY / d[1]));
    }
    return rotateAroundAxis(rL0[0], rL0[1], rL0[2], kl[0], kl[1], kl[2], theta);
}

Vec3a bumpVelocity(const Vec3a& dRotL) {
    const double dBy = std::fabs(dRotL[1]) > 1e-6 ? dRotL[1] : 1e-6;
    return {dRotL[0] / dBy, dRotL[1] / dBy, dRotL[2] / dBy};
}

std::pair<Vec3a, Vec3a> hingeAxis(const Vec3a& front, const Vec3a& rear) {
    const Vec3a ax = sub(rear, front);
    const double len = hypot3OrOne(ax[0], ax[1], ax[2]);
    return {ax, {ax[0] / len, ax[1] / len, ax[2] / len}};
}

BumpLut buildWishboneBumpLut(const DoubleWishboneHardpoints& hp) {
    const auto [lAx, kl] = hingeAxis(hp.carBottomFront, hp.carBottomRear);
    const Vec3a rL0 = sub(hp.tyreBottom, hp.carBottomFront);
    const double liftL = kl[2] * rL0[0] - kl[0] * rL0[2];
    const double armLenL = js::max(0.2, std::fabs(liftL));
    const double liftLSign = signOrOne(liftL);
    const auto [uAx, ku] = hingeAxis(hp.carTopFront, hp.carTopRear);
    const Vec3a rU0 = sub(hp.tyreTop, hp.carTopFront);
    const double liftU = ku[2] * rU0[0] - ku[0] * rU0[2];
    const double armLenU = js::max(0.18, std::fabs(liftU));
    const double liftUSign = signOrOne(liftU);
    const auto [upDx0, upDy0, upDz0] = sub(hp.tyreTop, hp.tyreBottom);
    const double uprightLenSq = upDx0 * upDx0 + upDy0 * upDy0 + upDz0 * upDz0;
    double k0Len = std::sqrt(uprightLenSq);
    if (k0Len == 0.0 || std::isnan(k0Len))
        k0Len = 1.0;
    const Vec3a k0{upDx0 / k0Len, upDy0 / k0Len, upDz0 / k0Len};
    BumpLut lut;
    lut.kpi0 = exact::atan2(upDx0, upDy0);
    const Vec3a arm0 = sub(hp.tyreSteer, hp.tyreBottom);
    lut.armSq = arm0[0] * arm0[0] + arm0[1] * arm0[1] + arm0[2] * arm0[2];
    lut.tieRodLenSq = hp.tieRodLengthM * hp.tieRodLengthM;
    lut.uCarX = 0.5 * (hp.carTopFront[0] + hp.carTopRear[0]);
    lut.uCarY = 0.5 * (hp.carTopFront[1] + hp.carTopRear[1]);
    lut.lCarX = 0.5 * (hp.carBottomFront[0] + hp.carBottomRear[0]);
    lut.lCarY = 0.5 * (hp.carBottomFront[1] + hp.carBottomRear[1]);
    const double svSlopeU = uAx[1] / js::max(0.1, std::fabs(uAx[2]));
    const double svSlopeL = lAx[1] / js::max(0.1, std::fabs(lAx[2]));
    lut.svicPitchSlope = 0.5 * (std::fabs(svSlopeU) + std::fabs(svSlopeL));
    lut.invDy0Dz0 = upDz0 / js::max(0.05, upDy0);
    const Knot knot{hp, k0, arm0, lut.armSq, lut.tieRodLenSq};
    lut.data.assign(kLutSamples * kLutStride, 0.0);
    for (std::size_t i = 0; i < kLutSamples; ++i) {
        double* o = lut.data.data() + i * kLutStride;
        const double z = knotZ(i);
        const bool wide = std::fabs(z) > 0.08;
        const double sinCap = wide ? 0.85 : 0.45;
        const double angCap = wide ? kMaxArmAngleRad : 0.5;
        const int lowerIters = wide ? 5 : 3;
        const int upperIters = wide ? 5 : 4;
        const auto [rotL, dRotL] = lowerJoint(rL0, kl, liftLSign, armLenL, z, sinCap, angCap, lowerIters);
        const Vec3a bot{hp.carBottomFront[0] + rotL[0], hp.carBottomFront[1] + rotL[1],
                        hp.carBottomFront[2] + rotL[2]};
        double thetaU = liftUSign * exact::asin(js::max(-sinCap, js::min(sinCap, z / armLenU)));
        for (int it = 0; it < upperIters; ++it) {
            const auto [rotU, d] = rotateAroundAxis(rU0[0], rU0[1], rU0[2], ku[0], ku[1], ku[2], thetaU);
            const double tx = hp.carTopFront[0] + rotU[0] - bot[0];
            const double ty = hp.carTopFront[1] + rotU[1] - bot[1];
            const double tz = hp.carTopFront[2] + rotU[2] - bot[2];
            const double err = tx * tx + ty * ty + tz * tz - uprightLenSq;
            const double deriv = 2.0 * (tx * d[0] + ty * d[1] + tz * d[2]);
            if (std::fabs(deriv) < 1e-6)
                break;
            thetaU = js::max(-angCap, js::min(angCap, thetaU - err / deriv));
        }
        const auto [rotU, dRotU] = rotateAroundAxis(rU0[0], rU0[1], rU0[2], ku[0], ku[1], ku[2], thetaU);
        const Vec3a top{hp.carTopFront[0] + rotU[0], hp.carTopFront[1] + rotU[1],
                        hp.carTopFront[2] + rotU[2]};
        const auto [kx, ky, kz] = sub(top, bot);
        const double kpiRad = exact::atan2(kx, js::max(0.05, ky));
        const double casterRad = exact::atan2(-kz, js::max(0.05, ky));
        const double kSq = kx * kx + ky * ky + kz * kz;
        double kLen = std::sqrt(kSq);
        if (kLen == 0.0 || std::isnan(kLen))
            kLen = 1.0;
        const Vec3a k1{kx / kLen, ky / kLen, kz / kLen};
        const Vec3a vB = bumpVelocity(dRotL);
        const double dUe = kx * dRotU[0] + ky * dRotU[1] + kz * dRotU[2];
        const double thetaURate = std::fabs(dUe) > 1e-9 ? (kx * vB[0] + ky * vB[1] + kz * vB[2]) / dUe : 0.0;
        const double dvX = dRotU[0] * thetaURate - vB[0];
        const double dvY = dRotU[1] * thetaURate - vB[1];
        const double dvZ = dRotU[2] * thetaURate - vB[2];
        const Vec3a om0{(ky * dvZ - kz * dvY) / kSq, (kz * dvX - kx * dvZ) / kSq,
                        (kx * dvY - ky * dvX) / kSq};
        knot.write(o, top, bot, kpiRad, casterRad, k1, vB, om0);
    }
    return lut;
}

BumpLut buildStrutBumpLut(const DoubleWishboneHardpoints& hp) {
    const auto [lAx, kl] = hingeAxis(hp.carBottomFront, hp.carBottomRear);
    const Vec3a rL0 = sub(hp.tyreBottom, hp.carBottomFront);
    const double liftL = kl[2] * rL0[0] - kl[0] * rL0[2];
    const double armLenL = js::max(0.2, std::fabs(liftL));
    const double liftLSign = signOrOne(liftL);
    const Vec3a top = hp.tyreTop;
    const auto [stDx0, stDy0, stDz0] = sub(top, hp.tyreBottom);
    const double k0Len = hypot3OrOne(stDx0, stDy0, stDz0);
    const Vec3a k0{stDx0 / k0Len, stDy0 / k0Len, stDz0 / k0Len};
    BumpLut lut;
    lut.kpi0 = exact::atan2(stDx0, js::max(0.05, stDy0));
    const Vec3a arm0 = sub(hp.tyreSteer, hp.tyreBottom);
    lut.armSq = arm0[0] * arm0[0] + arm0[1] * arm0[1] + arm0[2] * arm0[2];
    lut.tieRodLenSq = hp.tieRodLengthM * hp.tieRodLengthM;
    lut.lCarX = 0.5 * (hp.carBottomFront[0] + hp.carBottomRear[0]);
    lut.lCarY = 0.5 * (hp.carBottomFront[1] + hp.carBottomRear[1]);
    lut.uCarX = top[0] + stDy0 / k0Len;
    lut.uCarY = top[1] - stDx0 / k0Len;
    const double svSlopeL = lAx[1] / js::max(0.1, std::fabs(lAx[2]));
    const double svSlopeStrut = std::fabs(stDz0) / js::max(0.1, stDy0);
    lut.svicPitchSlope = 0.5 * (std::fabs(svSlopeL) + svSlopeStrut);
    lut.invDy0Dz0 = stDz0 / js::max(0.05, stDy0);
    const Knot knot{hp, k0, arm0, lut.armSq, lut.tieRodLenSq};
    lut.data.assign(kLutSamples * kLutStride, 0.0);
    for (std::size_t i = 0; i < kLutSamples; ++i) {
        double* o = lut.data.data() + i * kLutStride;
        const double z = knotZ(i);
        const auto [rotL, dRotL] = lowerJoint(rL0, kl, liftLSign, armLenL, z, 0.85, kMaxArmAngleRad, 5);
        const Vec3a bot{hp.carBottomFront[0] + rotL[0], hp.carBottomFront[1] + rotL[1],
                        hp.carBottomFront[2] + rotL[2]};
        const auto [kx, ky, kz] = sub(top, bot);
        const double kpiRad = exact::atan2(kx, js::max(0.05, ky));
        const double casterRad = exact::atan2(-kz, js::max(0.05, ky));
        const double kSq = js::max(1e-4, kx * kx + ky * ky + kz * kz);
        const double kLen = std::sqrt(kSq);
        const Vec3a k1{kx / kLen, ky / kLen, kz / kLen};
        const Vec3a vB = bumpVelocity(dRotL);
        const auto [vBx, vBy, vBz] = vB;
        const Vec3a om0{(vBy * kz - vBz * ky) / kSq, (vBz * kx - vBx * kz) / kSq,
                        (vBx * ky - vBy * kx) / kSq};
        knot.write(o, top, bot, kpiRad, casterRad, k1, vB, om0);
    }
    return lut;
}

} // namespace

DoubleWishboneHardpoints buildDoubleWishboneHardpoints(std::optional<std::span<const Vec3a>> raw,
                                                       bool isFront, std::optional<Actuation> actuationIn,
                                                       const DoubleWishboneOptions& options) {
    const Actuation actuation = actuationIn.value_or(isFront ? Actuation::PullRod : Actuation::PushRod);
    const bool gt3 = options.geometry == KinematicsGeometry::Gt3;
    std::span<const Vec3a> hp;
    if (raw && raw->size() >= 6)
        hp = *raw;
    else if (gt3)
        hp = isFront ? std::span<const Vec3a>(kGt3FrontHardpoints)
                     : std::span<const Vec3a>(kGt3RearHardpoints);
    else
        hp = isFront ? std::span<const Vec3a>(kF1FrontHardpoints) : std::span<const Vec3a>(kF1RearHardpoints);
    const Vec3a carSteer = hp.size() >= 8 ? hp[6]
                           : isFront      ? Vec3a{0.666, 0.014, -0.082}
                                          : Vec3a{0.718, 0.008, -0.075};
    const Vec3a tyreSteer = hp.size() >= 8 ? hp[7]
                            : isFront      ? Vec3a{0.096, -0.009, -0.074}
                                           : Vec3a{0.104, 0.014, -0.072};
    DoubleWishboneHardpoints out;
    out.carTopFront = hp[0];
    out.carTopRear = hp[1];
    out.carBottomFront = hp[2];
    out.carBottomRear = hp[3];
    out.tyreTop = hp[4];
    out.tyreBottom = hp[5];
    out.carSteer = carSteer;
    out.tyreSteer = tyreSteer;
    out.tieRodLengthM =
        jsHypot(tyreSteer[0] - carSteer[0], tyreSteer[1] - carSteer[1], tyreSteer[2] - carSteer[2]);
    out.rackTravelPerSteerRad = 1.0;
    out.tieRodLeverageScale.reset();
    out.actuation = actuation;
    out.rockerProgressivityPerM =
        options.rockerProgressivityPerM.value_or(actuation == Actuation::PullRod ? 1.35 : 1.15);
    out.staticCasterTrailM = options.staticCasterTrailM.value_or(gt3 ? 0.025 : 0.012);
    out.isStrut = options.isStrut;
    out.lut =
        std::make_shared<const BumpLut>(out.isStrut ? buildStrutBumpLut(out) : buildWishboneBumpLut(out));
    const double nudgeM = 0.001;
    CornerKinematicsState s;
    solveCornerKinematics3d(out, 0.0, nudgeM, true, 0.33, s);
    const double nudged = s.wheelSteerRad;
    out.rackTravelPerSteerRad = std::fabs(nudged) > 1e-6 ? nudgeM / nudged : 0.0;
    out.tieRodLeverageScale = 1.0;
    solveCornerKinematics3d(out, 0.0, 0.0, true, 0.33, s);
    const double lev = s.tieRodLeverageNorm;
    out.tieRodLeverageScale = lev > 0.0 ? std::optional<double>(1.0 / lev) : std::nullopt;
    return out;
}

void solveCornerKinematics3d(const DoubleWishboneHardpoints& hp, double zBumpM, double nominalSteerRad,
                             bool isLeft, double loadedRadiusM, CornerKinematicsState& out) {
    const double z = js::max(kLutMinZ, js::min(kLutMaxZ, finiteOr(zBumpM, 0.0)));
    const double radius = js::max(0.1, finiteOr(loadedRadiusM, 0.33));
    const BumpLut& lut = *hp.lut;
    const double pos = (z - kLutMinZ) * kLutInvDz;
    auto idx = static_cast<std::size_t>(pos);
    if (idx >= kLutIntervals)
        idx = kLutIntervals - 1;
    const double t = pos - static_cast<double>(idx);
    const double* d0 = lut.data.data() + idx * kLutStride;
    const double* d1 = lut.data.data() + (idx + 1) * kLutStride;
    const auto at = [&](std::size_t k) { return d0[k] + (d1[k] - d0[k]) * t; };
    const double topX = at(0);
    const double topY = at(1);
    const double topZ = at(2);
    const double botX = at(3);
    const double botY = at(4);
    const double botZ = at(5);
    const double kpiRad = at(6);
    const double casterRad = at(7);
    const double kx = topX - botX;
    const double ky = topY - botY;
    const double kz = topZ - botZ;
    const double invKy = 1.0 / js::max(0.05, ky);
    const double sGroundNum = -hp.tyreBottom[1] - radius;
    const double sGround = sGroundNum * invKy;
    const double kpGroundX = botX + sGround * kx;
    const double scrubRadiusM = js::max(0.008, js::min(0.042, 0.022 + kpGroundX * 0.35));
    const double trailDelta = sGround * kz - sGroundNum * lut.invDy0Dz0;
    const double casterTrailM =
        js::max(0.002, hp.staticCasterTrailM + js::max(-0.015, js::min(0.015, trailDelta)));
    const double arcDiffX = (topX - hp.tyreTop[0]) - (botX - hp.tyreBottom[0]);
    const double bumpSteerToeInRad = js::max(-0.006, js::min(0.006, arcDiffX * 0.12 - z * z * 0.18));
    const double bumpSteerLeftRad = isLeft ? -bumpSteerToeInRad : bumpSteerToeInRad;
    double roadSteerRad = bumpSteerLeftRad;
    if (nominalSteerRad != 0.0) {
        const double ackermannCoeff = 0.14;
        const double sinNom = exact::sin(nominalSteerRad);
        const double signedAckermann = isLeft ? nominalSteerRad * (1.0 + ackermannCoeff * sinNom)
                                              : nominalSteerRad * (1.0 - ackermannCoeff * sinNom);
        roadSteerRad = signedAckermann + bumpSteerLeftRad;
    }
    const double wishboneCamberInwardRad = -(kpiRad - lut.kpi0);
    const double sinRoad = exact::sin(roadSteerRad);
    const double cosRoad = exact::cos(roadSteerRad);
    const double casterCamberSign = isLeft ? sinRoad : -sinRoad;
    const double steerCamberInwardRad = casterRad * casterCamberSign * 0.35 + kpiRad * (1.0 - cosRoad) * 0.5;
    const double dynamicCamberDeltaRad = wishboneCamberInwardRad + steerCamberInwardRad;
    const double slopeU = hp.isStrut ? -kx * invKy : (lut.uCarY - topY) / js::max(0.1, lut.uCarX - topX);
    const double slopeL = (lut.lCarY - botY) / js::max(0.1, lut.lCarX - botX);
    double icU = 1.6, icV = 0.05;
    if (std::fabs(slopeU - slopeL) > 1e-4) {
        icU = (botY - slopeL * botX - topY + slopeU * topX) / (slopeU - slopeL);
        icV = topY + slopeU * (icU - topX);
    }
    const double motionRatioNorm = js::max(0.85, js::min(1.28, 1.0 + hp.rockerProgressivityPerM * z));
    const double wX0 = at(28);
    const double wY0 = at(29);
    const double wZ0 = at(30);
    const double gUnitX0 = at(31);
    const double gUnitY0 = at(32);
    const double gUnitZ0 = at(33);
    const double cpX0 = wX0 + radius * gUnitX0;
    const double cpY0 = wY0 + radius * gUnitY0;
    const double cpZ0 = wZ0 + radius * gUnitZ0;
    const double sKp0 = (cpY0 - botY) * invKy;
    const double kingpinScrubM = botX + sKp0 * kx - cpX0;
    const double kingpinTrailM = botZ + sKp0 * kz - cpZ0;
    const double levScale = hp.tieRodLeverageScale.value_or(hp.rackTravelPerSteerRad);
    const bool unitScale = hp.tieRodLeverageScale == 1.0;
    const auto levNorm = [&](double raw) { return unitScale ? raw : js::min(1.65, js::max(0.55, raw)); };
    double uprightCamberRad = 0.0;
    double wheelSteerRad = 0.0;
    double tieRodLeverageNorm = 0.0;
    double contactInboardPerBump = 0.0;
    double contactForwardPerBump = 0.0;
    double hubInboardPerBump = 0.0;
    double hubForwardPerBump = 0.0;
    double steerHubDropM = 0.0;
    if (nominalSteerRad == 0.0) {
        uprightCamberRad = at(26);
        const double toeIn0 = at(27);
        wheelSteerRad = isLeft ? -toeIn0 : toeIn0;
        hubInboardPerBump = at(34);
        hubForwardPerBump = at(35);
        const double cpInboardPerR0 = at(36);
        const double cpForwardPerR0 = at(37);
        contactInboardPerBump = hubInboardPerBump + radius * cpInboardPerR0;
        contactForwardPerBump = hubForwardPerBump + radius * cpForwardPerR0;
        const double absDpsiDrack0 = at(38);
        const double raw = absDpsiDrack0 * levScale;
        tieRodLeverageNorm = absDpsiDrack0 > 0.0 && levScale > 0.0 ? levNorm(raw) : 1.0;
    } else {
        const Vec3a k1{at(8), at(9), at(10)};
        const auto [k1x, k1y, k1z] = k1;
        const Vec3a armA{at(11), at(12), at(13)};
        const Vec3a axisA{at(14), at(15), at(16)};
        const Vec3a hubA{at(17), at(18), at(19)};
        const double vBx = at(20);
        const double vBy = at(21);
        const double vBz = at(22);
        double omX = at(23);
        double omY = at(24);
        double omZ = at(25);
        const double rackM = nominalSteerRad * hp.rackTravelPerSteerRad;
        const double csX = hp.carSteer[0] + (isLeft ? -rackM : rackM);
        const double csY = hp.carSteer[1];
        const double csZ = hp.carSteer[2];
        const double psi =
            tieRodPsi({botX - csX, botY - csY, botZ - csZ}, k1, armA, lut.tieRodLenSq, lut.armSq);
        const double psiCos = exact::cos(psi);
        const double psiSin = exact::sin(psi);
        const Vec3a armS = rotateCosSin(armA[0], armA[1], armA[2], k1x, k1y, k1z, psiCos, psiSin);
        const Vec3a spin = rotateCosSin(axisA[0], axisA[1], axisA[2], k1x, k1y, k1z, psiCos, psiSin);
        const Vec3a hub = rotateCosSin(hubA[0], hubA[1], hubA[2], k1x, k1y, k1z, psiCos, psiSin);
        const double wY = botY + hub[1];
        steerHubDropM = wY0 - wY;
        const auto [aX, aY, aZ] = spin;
        uprightCamberRad = exact::asin(js::max(-1.0, js::min(1.0, aY)));
        const double toeInRad = exact::atan2(-aZ, aX);
        wheelSteerRad = isLeft ? -toeInRad : toeInRad;
        const double invGLen = 1.0 / std::sqrt(js::max(1e-9, 1.0 - aY * aY));
        const double rcX = radius * aY * aX * invGLen;
        const double rcY = radius * (aY * aY - 1.0) * invGLen;
        const double rcZ = radius * aY * aZ * invGLen;
        const auto [rsX, rsY, rsZ] = armS;
        const double tcX = botX + rsX - csX;
        const double tcY = botY + rsY - csY;
        const double tcZ = botZ + rsZ - csZ;
        const double vsX = vBx + omY * rsZ - omZ * rsY;
        const double vsY = vBy + omZ * rsX - omX * rsZ;
        const double vsZ = vBz + omX * rsY - omY * rsX;
        const double turnDen =
            tcX * (k1y * rsZ - k1z * rsY) + tcY * (k1z * rsX - k1x * rsZ) + tcZ * (k1x * rsY - k1y * rsX);
        const double turnRate =
            std::fabs(turnDen) > 1e-9 ? -(tcX * vsX + tcY * vsY + tcZ * vsZ) / turnDen : 0.0;
        const double dpsiDrack = std::fabs(turnDen) > 1e-9 ? (tcX * (isLeft ? -1.0 : 1.0)) / turnDen : 0.0;
        const double raw = std::fabs(dpsiDrack * levScale);
        tieRodLeverageNorm = dpsiDrack != 0.0 && levScale > 0.0 ? levNorm(raw) : 1.0;
        omX += turnRate * k1x;
        omY += turnRate * k1y;
        omZ += turnRate * k1z;
        const double vWx = vBx + omY * hub[2] - omZ * hub[1];
        const double vWy = vBy + omZ * hub[0] - omX * hub[2];
        const double vWz = vBz + omX * hub[1] - omY * hub[0];
        const double vCx = vWx + omY * rcZ - omZ * rcY;
        const double vCz = vWz + omX * rcY - omY * rcX;
        const double perHub = 1.0 / (std::fabs(vWy) > 0.2 ? vWy : 1.0);
        contactInboardPerBump = vCx * perHub;
        contactForwardPerBump = vCz * perHub;
        hubInboardPerBump = vWx * perHub;
        hubForwardPerBump = vWz * perHub;
    }
    out.tyreTop = {topX, topY, topZ};
    out.tyreBottom = {botX, botY, botZ};
    out.dynamicCamberDeltaRad = dynamicCamberDeltaRad;
    out.uprightCamberRad = uprightCamberRad;
    out.bumpSteerToeInRad = bumpSteerToeInRad;
    out.roadSteerRad = roadSteerRad;
    out.wheelSteerRad = wheelSteerRad;
    out.kpiRad = kpiRad;
    out.casterRad = casterRad;
    out.casterTrailM = casterTrailM;
    out.scrubRadiusM = scrubRadiusM;
    out.kingpinScrubM = kingpinScrubM;
    out.kingpinTrailM = kingpinTrailM;
    out.motionRatioNorm = motionRatioNorm;
    out.tieRodLeverageNorm = tieRodLeverageNorm;
    out.contactInboardPerBump = contactInboardPerBump;
    out.contactForwardPerBump = contactForwardPerBump;
    out.hubInboardPerBump = hubInboardPerBump;
    out.hubForwardPerBump = hubForwardPerBump;
    out.steerHubDropM = steerHubDropM;
    out.fvic = {icU, icV};
    out.svicPitchSlope = lut.svicPitchSlope;
}

void solveAxleKinematics3d(const DoubleWishboneHardpoints& hp, double zBumpLeftM, double zBumpRightM,
                           double nominalSteerRad, double trackWidthM, double loadedRadiusLeftM,
                           double loadedRadiusRightM, AxleKinematicsState& out) {
    solveCornerKinematics3d(hp, zBumpLeftM, nominalSteerRad, true, loadedRadiusLeftM, out.left);
    solveCornerKinematics3d(hp, zBumpRightM, nominalSteerRad, false, loadedRadiusRightM, out.right);
    const CornerKinematicsState& left = out.left;
    const CornerKinematicsState& right = out.right;
    const double halfTrack = 0.5 * trackWidthM;
    const double rMean = 0.5 * (loadedRadiusLeftM + loadedRadiusRightM);
    const double slopeL = (left.fvic[1] + loadedRadiusLeftM) / js::max(0.25, left.fvic[0]);
    const double slopeR = (right.fvic[1] + loadedRadiusRightM) / js::max(0.25, right.fvic[0]);
    const double denom = js::max(0.1, slopeL + slopeR);
    const double rawLatOffset = halfTrack * ((slopeR - slopeL) / denom);
    const double rawHeight = (2.0 * halfTrack * slopeL * slopeR) / denom;
    const double anti = 0.5 * (left.contactForwardPerBump + right.contactForwardPerBump);
    out.rollCentreLatOffsetM = js::max(-0.18, js::min(0.18, rawLatOffset));
    out.rollCentreHeightM = js::max(-0.02, js::min(rMean * 0.65, rawHeight));
    out.antiPitchFraction = anti;
}

} // namespace lcd::v4
