#include "v4/brush.hpp"

#include "core/jsmath.hpp"
#include "v4/rust.hpp"

namespace lcd::v4 {

namespace {
constexpr double kMinRollingShare = 1e-3;
constexpr double kMaxSlip = 5.0;
constexpr double kStripCentroidLeverShare = 0.18;
constexpr double kMinStripShare = 0.02;

double combinedTheta(double tx, double ty, double exponent) {
    if (exponent == 2.0)
        return exact::sqrt(tx * tx + ty * ty);
    return jsPow(jsPow(std::fabs(tx), exponent) + jsPow(std::fabs(ty), exponent), 1.0 / exponent);
}

double brushTrailShare(double u) {
    if (u <= 0.0)
        return 1.0;
    if (u >= 1.0)
        return 0.0;
    const double free = 1.0 - u;
    return (free * free * free) / (free + (u * u) / 3.0);
}

double rackTrailShare(double u) {
    const double linear = js::max(0.0, 1.0 - u);
    return linear * linear + u * brushTrailShare(u);
}
} // namespace

double smoothSign(double x, double eps) {
    return x / exact::sqrt(x * x + eps * eps);
}

double forceShare(double theta) {
    return theta >= 1.0 ? 1.0 : theta * (3.0 - 3.0 * theta + theta * theta);
}

double pneumaticTrail(double a, double theta) {
    if (theta >= 1.0)
        return 0.0;
    const double free = 1.0 - theta;
    return (a / 3.0) * free * free * free / (free + theta * theta / 3.0);
}

double rackPneumaticTrail(double a, double theta) {
    if (!std::isfinite(theta) || theta >= 1.0)
        return 0.0;
    return (a / 3.0) * rackTrailShare(js::max(0.0, theta));
}

double rackOutputTheta(double theta) {
    if (theta > 0.5 && theta < 1.0) {
        const double x = theta < 0.75 ? 4.0 * (theta - 0.5) : 4.0 * (theta - 0.75);
        return theta - 0.64 * x * x * (1.0 - x) * (1.0 - x);
    }
    return theta;
}

std::array<double, 3> stripLoads(double fz, const std::array<double, 3>& shares,
                                 const std::array<double, 3>& stripDz, double stripRate) {
    std::array<double, 3> l{};
    double sum = 0.0;
    for (std::size_t s = 0; s < 3; ++s) {
        const double dz = std::isfinite(stripDz[s]) ? stripDz[s] : 0.0;
        l[s] = rmax(shares[s] * fz + stripRate * dz, kMinStripShare * fz);
        sum += l[s];
    }
    if (sum > 0.0)
        for (double& v : l)
            v *= fz / sum;
    return l;
}

std::pair<double, double> storedSlip(const BrushParams& p, double exponent, double kappa, double tanAlpha,
                                     double slideMs, double freeMs) {
    const double open = rmax(2.0 * slideMs / freeMs - 1.0, 0.0);
    if (open >= 1.0)
        return {kappa, tanAlpha};
    const double rolling = rmax(1.0 + kappa, kMinRollingShare);
    const double sx = kappa / rolling;
    const double sy = tanAlpha / rolling;
    const double tanPeak = rmax(p.tanPeak, 1e-4);
    const double theta =
        combinedTheta(sx * rmax(p.longStiffnessMult, 1e-3) / tanPeak, sy / tanPeak, exponent);
    const double most = 1.0 / (1.0 - open);
    if (std::isnan(theta) || theta <= most)
        return {kappa, tanAlpha};
    const double q = most / theta;
    const double k = q * sx / (1.0 - q * sx);
    return {k, q * sy * (1.0 + k)};
}

std::pair<double, double> holdSlips(double kappa, double tanAlpha) {
    const double over = js::max(std::fabs(kappa), std::fabs(tanAlpha)) / kMaxSlip;
    if (over > 1.0)
        return {kappa / over, tanAlpha / over};
    return {kappa, tanAlpha};
}

void brush(const BrushParams& p, const BrushCurve* curve, const BrushInput& in, BrushOutput& out) {
    out = BrushOutput{};
    const double fz = in.fz;
    if (std::isnan(fz) || fz <= 0.0)
        return;
    const double tanPeak = rmax(p.tanPeak, 1e-4);
    const double peakX = tanPeak / rmax(p.longStiffnessMult, 1e-3);
    const double exponent = curve ? curve->exponent : 2.0;
    const double fullness = curve ? curve->fullness : 0.0;
    out.corneringStiffness = 3.0 * (1.0 + fullness) * in.muY * fz / tanPeak;
    out.longStiffness = 3.0 * (1.0 + fullness) * in.muX * fz / peakX;
    const double rolling = rmax(1.0 + in.kappa, kMinRollingShare);
    const double sx = in.kappa / rolling;
    const double sy = (in.tanAlpha - in.tanAlphaCamber) / rolling;
    const double vSlide = exact::sqrt(in.vsx * in.vsx + in.vsy * in.vsy);
    const std::array<double, 3> loads = stripLoads(fz, in.shares, in.stripDz, p.stripRate);
    const double tx = sx / peakX;
    const double ty = sy / tanPeak;
    const double theta = combinedTheta(tx, ty, exponent);
    const double slip = exact::sqrt(sx * sx + sy * sy);
    const double dirX = slip > 1e-12 ? sx / slip : 0.0;
    const double dirY = slip > 1e-12 ? sy / slip : 0.0;
    double vPeak = vSlide;
    if (theta > 1.0) {
        const double sxP = sx / theta;
        const double syP = sy / theta;
        const double rollingP = 1.0 / rmax(1.0 - sxP, kMinRollingShare);
        const double kappaP = sxP * rollingP;
        const double tanAlphaP = syP * rollingP + in.tanAlphaCamber;
        const double shareNow = exact::sqrt((in.kappa * in.kappa + in.tanAlpha * in.tanAlpha) /
                                            (1.0 + in.tanAlpha * in.tanAlpha));
        const double sharePeak =
            exact::sqrt((kappaP * kappaP + tanAlphaP * tanAlphaP) / (1.0 + tanAlphaP * tanAlphaP));
        vPeak = shareNow > 1e-12 ? vSlide * js::min(1.0, sharePeak / shareNow) : vSlide;
    }
    const Slide slide = p.slide.turning(in.surfaceMs, vSlide).toward(dirY * dirY);
    const double muScale =
        slide.share(vSlide, theta) / (1.0 + (curve ? curve->speedSensitivity : 0.0) * vPeak);
    out.slidingGrip = muScale;
    const double a = p.halfLength;
    double mz = 0.0;
    double trailW = 0.0;
    double trailSum = 0.0;
    for (std::size_t s = 0; s < 3; ++s) {
        const double fzS = loads[s];
        double gx = dirX;
        double gy = dirY;
        double trail = 0.0;
        if (theta < 1.0) {
            const double free = 1.0 - theta;
            const double adhesion = (1.0 + fullness) * 3.0 * free * free;
            const double sliding = theta * theta * (3.0 - 2.0 * theta);
            gx = adhesion * tx + sliding * dirX;
            gy = adhesion * ty + sliding * dirY;
            trail = pneumaticTrail(a, theta);
        }
        const double fxS = in.muX * muScale * fzS * gx;
        const double fyS = -in.muY * muScale * fzS * gy;
        out.stripFz[s] = fzS;
        out.stripFx[s] = fxS;
        out.stripFy[s] = fyS;
        out.stripPower[s] = std::fabs(fxS * in.vsx) + std::fabs(fyS * in.vsy);
        out.fx += fxS;
        out.fy += fyS;
        mz -= fyS * trail;
        trailW += std::fabs(fyS);
        trailSum += std::fabs(fyS) * trail;
        out.slidingFraction += fzS / fz * rmin(theta, 1.0);
        out.slipNorm += fzS / fz * theta;
    }
    out.mzAlign = mz;
    out.pneumaticTrail = trailW > 1e-9 * fz ? trailSum / trailW : a / 3.0;
    out.mxOverturn = in.inward * (loads[0] - loads[2]) * (p.width / 3.0) * kStripCentroidLeverShare;
}

} // namespace lcd::v4
