#include "v4/suspension.hpp"

#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <cmath>

namespace lcd::v4 {

namespace {

using lcm::Vec3;

constexpr double kPushrodArmShare = 0.15;
constexpr std::array<double, 2> kMrNormRange{0.85, 1.28};
constexpr std::array<double, 2> kLeverageRange{0.55, 1.65};

Vec3 v3(const Vec3a& a) {
    return {a[0], a[1], a[2]};
}

std::array<double, 2> thetaAt(const std::array<double, kRiseKnots>& riseM,
                              const std::array<double, kRiseKnots>& theta, double zIn) {
    const double z = js::max(riseM[0], js::min(riseM[kRiseKnots - 1], zIn));
    std::size_t a = 0, b = kRiseKnots - 1;
    while (b - a > 1) {
        const std::size_t m = (a + b) / 2;
        if (riseM[m] <= z)
            a = m;
        else
            b = m;
    }
    const double t = (z - riseM[a]) / (riseM[b] - riseM[a]);
    return {theta[a] + (theta[b] - theta[a]) * t, z};
}

} // namespace

WishboneHardpoints wishboneHardpoints(const DoubleWishboneHardpoints& hp) {
    const Vec3 lbj = v3(hp.tyreBottom);
    const Vec3 ubj = v3(hp.tyreTop);
    const Vec3 lowerMid = (v3(hp.carBottomFront) + v3(hp.carBottomRear)) * 0.5;
    const Vec3 springLower = lbj + (lowerMid - lbj) * kPushrodArmShare + Vec3{0.0, 0.02, 0.0};
    const Vec3 springUpper{lowerMid.x - 0.05, ubj.y + 0.10, springLower.z};
    WishboneHardpoints w;
    w.carTopFront = v3(hp.carTopFront);
    w.carTopRear = v3(hp.carTopRear);
    w.carBottomFront = v3(hp.carBottomFront);
    w.carBottomRear = v3(hp.carBottomRear);
    w.tyreTop = ubj;
    w.tyreBottom = lbj;
    w.carSteer = v3(hp.carSteer);
    w.tyreSteer = v3(hp.tyreSteer);
    w.springLower = springLower;
    w.springUpper = springUpper;
    return w;
}

std::optional<WishboneAxleV4> WishboneAxleV4::create(const DoubleWishboneHardpoints& hp, bool steered,
                                                     double rideM) {
    if (hp.isStrut)
        return std::nullopt;
    const WishboneHardpoints whp = wishboneHardpoints(hp);
    const auto dw = DoubleWishbone::create(whp);
    if (!dw)
        return std::nullopt;
    const auto lcaAxis = (whp.carBottomRear - whp.carBottomFront).tryNormalize();
    if (!lcaAxis)
        return std::nullopt;
    const double r = 0.33;
    WishboneAxleV4 out;
    out.dw_ = *dw;
    out.lcaAxis_ = *lcaAxis;
    for (std::size_t k = 0; k < kRiseKnots; ++k) {
        const double s = static_cast<double>(k) / static_cast<double>(kRiseKnots - 1);
        const auto t = dw->lcaAngleForLbjRise(-kLbjRiseRangeM + 2.0 * kLbjRiseRangeM * s);
        if (!t)
            return std::nullopt;
        const auto p = dw->solve(*t, 0.0, r);
        if (!p)
            return std::nullopt;
        if (k > 0 && p->wheelCenter.y <= out.riseM_[k - 1])
            return std::nullopt;
        out.riseM_[k] = p->wheelCenter.y;
        out.theta_[k] = *t;
    }
    const double theta0 = rideM == 0.0 ? 0.0 : thetaAt(out.riseM_, out.theta_, rideM)[0];
    const auto p0 = dw->solve(theta0, 0.0, r);
    if (!p0)
        return std::nullopt;
    double rackPerRad = 0.0;
    if (steered) {
        const auto pl = dw->solve(theta0, -0.001, r);
        if (!pl)
            return std::nullopt;
        const double steer = -(pl->toeInRad - p0->toeInRad);
        rackPerRad = std::fabs(steer) > 1e-6 ? 0.001 / steer : 0.0;
    }
    const Vec3 ctm = (whp.carTopFront + whp.carTopRear) * 0.5;
    const Vec3 cbm = (whp.carBottomFront + whp.carBottomRear) * 0.5;
    out.rideM_ = rideM;
    out.rackPerRad_ = rackPerRad;
    out.toePerRack0_ = p0->toePerRack;
    out.rockerPerM_ = hp.rockerProgressivityPerM;
    out.upperMid_ = {ctm.x, ctm.y};
    out.lowerMid_ = {cbm.x, cbm.y};
    return out;
}

std::array<double, 2> WishboneAxleV4::thetaForRise(double z) const {
    return thetaAt(riseM_, theta_, finiteOr(z, 0.0) + rideM_);
}

std::optional<WishboneAxleV4::BumpRates> WishboneAxleV4::bumpRates(const CornerPose& p, double rackM) const {
    const WishboneHardpoints& hp = dw_.hardpoints();
    const Vec3 dLbj = lcaAxis_.cross(p.lbj - hp.carBottomFront);
    const Vec3 kp = p.ubj - p.lbj;
    const auto dUbj = solve3({p.ubj - hp.carTopFront, p.ubj - hp.carTopRear, kp}, {0.0, 0.0, kp.dot(dLbj)});
    if (!dUbj)
        return std::nullopt;
    const Vec3 steerIn = hp.carSteer + lcm::kX * rackM;
    const Vec3 b = p.tro - p.lbj;
    const Vec3 tu = p.tro - p.ubj;
    const auto dTro = solve3({p.tro - steerIn, b, tu}, {0.0, b.dot(dLbj), tu.dot(*dUbj)});
    if (!dTro)
        return std::nullopt;
    const Vec3 w = omegaFromEdges(kp, *dUbj - dLbj, b, *dTro - dLbj);
    const Vec3 dWc = dLbj + w.cross(p.wheelCenter - p.lbj);
    const Vec3 dC = dWc + w.cross(p.contact - p.wheelCenter);
    return BumpRates{dWc, dC};
}

std::optional<CornerPose> WishboneAxleV4::solveCorner(double z, double rackM, bool isLeft,
                                                      double loadedRadiusM,
                                                      CornerKinematicsState& out) const {
    const auto [theta, zc] = thetaForRise(z);
    const double r = js::max(0.1, finiteOr(loadedRadiusM, 0.33));
    const auto pose = dw_.solve(theta, rackM, r);
    if (!pose)
        return std::nullopt;
    const auto rates = bumpRates(*pose, rackM);
    if (!rates)
        return std::nullopt;
    const Vec3 dWc = rates->dWc, dC = rates->dC;
    if (std::fabs(dWc.y) < 1e-3)
        return std::nullopt;
    const double per = 1.0 / dWc.y;
    const double steer = isLeft ? -pose->toeInRad : pose->toeInRad;
    out.tyreTop = {pose->ubj.x, pose->ubj.y, pose->ubj.z};
    out.tyreBottom = {pose->lbj.x, pose->lbj.y, pose->lbj.z};
    out.dynamicCamberDeltaRad = pose->camberRad;
    out.uprightCamberRad = pose->camberRad;
    out.bumpSteerToeInRad = rackM == 0.0 ? pose->toeInRad : 0.0;
    out.roadSteerRad = steer;
    out.wheelSteerRad = steer;
    out.kpiRad = pose->kpiRad;
    out.casterRad = pose->casterRad;
    out.casterTrailM = pose->trailM;
    out.scrubRadiusM = pose->scrubM;
    out.kingpinScrubM = pose->scrubM;
    out.kingpinTrailM = pose->trailM;
    out.motionRatioNorm =
        js::max(kMrNormRange[0], js::min(kMrNormRange[1], 1.0 + rockerPerM_ * (zc - rideM_)));
    out.tieRodLeverageNorm =
        rackPerRad_ != 0.0 && toePerRack0_ != 0.0
            ? js::max(kLeverageRange[0],
                      js::min(kLeverageRange[1], std::fabs(pose->toePerRack / toePerRack0_)))
            : 1.0;
    out.contactInboardPerBump = dC.x * per;
    out.contactForwardPerBump = dC.z * per;
    out.hubInboardPerBump = dWc.x * per;
    out.hubForwardPerBump = dWc.z * per;
    out.steerHubDropM = rackM == 0.0 ? 0.0 : zc - pose->wheelCenter.y;
    const double ux = pose->ubj.x, uy = pose->ubj.y, lx = pose->lbj.x, ly = pose->lbj.y;
    const double slopeU = (upperMid_[1] - uy) / js::max(0.1, upperMid_[0] - ux);
    const double slopeL = (lowerMid_[1] - ly) / js::max(0.1, lowerMid_[0] - lx);
    if (std::fabs(slopeU - slopeL) > 1e-4) {
        const double icu = (ly - slopeL * lx - uy + slopeU * ux) / (slopeU - slopeL);
        out.fvic = {icu, uy + slopeU * (icu - ux)};
    } else {
        out.fvic = {1.6, 0.05};
    }
    out.svicPitchSlope = 0.0;
    return pose;
}

std::size_t WishboneAxleV4::solveAxle(const std::array<double, 2>& z, double nominalSteerRad,
                                      double trackWidthM, const std::array<double, 2>& loadedRadiusM,
                                      AxleKinematicsState& out) const {
    const double rack = finiteOr(nominalSteerRad, 0.0) * rackPerRad_;
    std::size_t n = 0;
    if (solveCorner(z[0], -rack, true, loadedRadiusM[0], out.left))
        ++n;
    if (solveCorner(z[1], rack, false, loadedRadiusM[1], out.right))
        ++n;
    const CornerKinematicsState& left = out.left;
    const CornerKinematicsState& right = out.right;
    const double halfTrack = 0.5 * trackWidthM;
    const double rMean = 0.5 * (loadedRadiusM[0] + loadedRadiusM[1]);
    const double slopeL = (left.fvic[1] + loadedRadiusM[0]) / js::max(0.25, left.fvic[0]);
    const double slopeR = (right.fvic[1] + loadedRadiusM[1]) / js::max(0.25, right.fvic[0]);
    const double denom = js::max(0.1, slopeL + slopeR);
    out.rollCentreLatOffsetM = js::max(-0.18, js::min(0.18, halfTrack * ((slopeR - slopeL) / denom)));
    out.rollCentreHeightM =
        js::max(-0.02, js::min(rMean * 0.65, (2.0 * halfTrack * slopeL * slopeR) / denom));
    out.antiPitchFraction = 0.5 * (left.contactForwardPerBump + right.contactForwardPerBump);
    return n;
}

void joinSolidAxle(const std::array<double, 2>& z, double trackWidthM, AxleKinematicsState& out) {
    CornerKinematicsState& l = out.left;
    CornerKinematicsState& r = out.right;
    const double camber = 0.5 * (l.uprightCamberRad - r.uprightCamberRad);
    const double forward = 0.5 * (l.hubForwardPerBump + r.hubForwardPerBump);
    const double steer = -forward * (z[0] - z[1]) / js::max(0.5, trackWidthM);
    for (auto [k, side] : {std::pair<CornerKinematicsState*, double>{&l, 1.0}, {&r, -1.0}}) {
        k->dynamicCamberDeltaRad = side * camber;
        k->uprightCamberRad = side * camber;
        k->bumpSteerToeInRad = -side * steer;
        k->roadSteerRad = steer;
        k->wheelSteerRad = steer;
    }
}

std::array<double, 2> solidAxleAt(double springBase, const std::array<double, 2>& ends) {
    const double both = 0.5 * (ends[0] + ends[1]);
    const double tilt = 0.5 * springBase * (ends[0] - ends[1]);
    return {both + tilt, both - tilt};
}

double heaveInertanceKg(double baseKg, double pctIn) {
    const double pct = finiteOr(pctIn, 0.0);
    if (baseKg > 0.0)
        return baseKg * js::max(0.0, js::min(2.0, 1.0 + pct / 100.0));
    if (pct > 0.0)
        return kHeaveInerterRefKg * js::min(1.0, pct / 100.0);
    return 0.0;
}

double damperKneeScale(double pct) {
    return js::max(0.5, js::min(2.0, 1.0 + finiteOr(pct, 0.0) / 100.0));
}

Damper4Way cornerDamper(const DamperSettingsUnits& base, double knee, double reboundKnee, double mr,
                        double kneeScale) {
    const double m = js::max(0.05, mr);
    const double m2 = m * m;
    return {m2 * base.slowBump,    m2 * base.fastBump,    js::max(1e-4, knee * kneeScale / m),
            m2 * base.slowRebound, m2 * base.fastRebound, js::max(1e-4, reboundKnee * kneeScale / m)};
}

std::array<double, 2> stepHubAxle(const HubAxleStep& s, double h) {
    HeaveAxle axle;
    for (std::size_t i = 0; i < 2; ++i)
        axle.corners[i] = {s.hubKg[i], 0.0, 0.0, s.damper[i], s.packer[i]};
    axle.inertanceKg = js::max(0.0, s.inertanceKg);
    HeaveAxleState st{s.compression, s.compressionVel};
    axle.step(st, {{0.0, 0.0}, s.forceN}, h);
    return st.v;
}

TableAxleV4::TableAxleV4(const DoubleWishboneHardpoints& hpIn, double rideM) : hp_(hpIn), rideM_(rideM) {
    if (rideM != 0.0) {
        CornerKinematicsState s;
        hp_.rackTravelPerSteerRad = 1.0;
        hp_.tieRodLeverageScale = 1.0;
        solveCornerKinematics3d(hp_, rideM, 0.0, true, 0.33, s);
        const double toe = s.wheelSteerRad, lev = s.tieRodLeverageNorm;
        const double nudgeM = 0.001;
        solveCornerKinematics3d(hp_, rideM, nudgeM, true, 0.33, s);
        const double nudged = s.wheelSteerRad - toe;
        hp_.rackTravelPerSteerRad = std::fabs(nudged) > 1e-6 ? nudgeM / nudged : 0.0;
        hp_.tieRodLeverageScale = lev > 0.0 ? std::optional<double>(1.0 / lev) : std::nullopt;
    }
}

void TableAxleV4::solveAxle(const std::array<double, 2>& z, double nominalSteerRad, double trackWidthM,
                            const std::array<double, 2>& loadedRadiusM, AxleKinematicsState& out) const {
    solveAxleKinematics3d(hp_, z[0] + rideM_, z[1] + rideM_, nominalSteerRad, trackWidthM, loadedRadiusM[0],
                          loadedRadiusM[1], out);
    const auto mr = [&](double zz) {
        return js::max(kMrNormRange[0],
                       js::min(kMrNormRange[1], 1.0 + hp_.rockerProgressivityPerM * finiteOr(zz, 0.0)));
    };
    if (rideM_ != 0.0) {
        out.left.motionRatioNorm = mr(z[0]);
        out.right.motionRatioNorm = mr(z[1]);
    }
}

namespace {

std::variant<WishboneAxleV4, TableAxleV4> axleOf(const DoubleWishboneHardpoints& hp, bool steered,
                                                 double rideM) {
    if (auto w = WishboneAxleV4::create(hp, steered, rideM))
        return *w;
    return TableAxleV4(hp, rideM);
}

} // namespace

AxleV4::AxleV4(const DoubleWishboneHardpoints& hp, bool steered, double rideM)
    : a_(axleOf(hp, steered, rideM)) {}

void AxleV4::solveAxle(const std::array<double, 2>& z, double nominalSteerRad, double trackWidthM,
                       const std::array<double, 2>& loadedRadiusM, AxleKinematicsState& out) const {
    if (const auto* w = std::get_if<WishboneAxleV4>(&a_))
        w->solveAxle(z, nominalSteerRad, trackWidthM, loadedRadiusM, out);
    else
        std::get<TableAxleV4>(a_).solveAxle(z, nominalSteerRad, trackWidthM, loadedRadiusM, out);
}

} // namespace lcd::v4
