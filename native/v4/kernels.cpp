#include "v4/kernels.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <cmath>
#include <numbers>

namespace lcd::v4 {

double relaxationFactor(double vReg, double dt, double sigma) {
    if (std::isnan(sigma) || sigma <= 0.0)
        return 0.0;
    const double v = vReg > 0.0 ? vReg : 0.0;
    return exact::exp(-v * dt / sigma);
}

void ContactSlipLag::step(const SlipTargets& targets, const std::array<RelaxationLengths, 4>& lengths,
                          double dt) {
    for (std::size_t c = 0; c < 4; ++c) {
        const double v = targets.vRegMs[c];
        const double fLong = relaxationFactor(v, dt, lengths[c].sigmaLongM);
        const double fLat = relaxationFactor(v, dt, lengths[c].sigmaLatM);
        slipLong[c] = relax(slipLong[c], targets.slipLongSs[c], fLong);
        slipLat[c] = relax(slipLat[c], targets.slipLatSs[c], fLat);
    }
}

double Damper4Way::force(double v) const {
    if (v >= 0.0) {
        if (v <= bumpKneeMs)
            return bumpSlow * v;
        return bumpSlow * bumpKneeMs + bumpFast * (v - bumpKneeMs);
    }
    const double s = -v;
    if (s <= reboundKneeMs)
        return -(reboundSlow * s);
    return -(reboundSlow * reboundKneeMs + reboundFast * (s - reboundKneeMs));
}

std::array<double, 2> solveSym2(double a, double o, double d, const std::array<double, 2>& r) {
    const double det = a * d - o * o;
    return {(d * r[0] - o * r[1]) / det, (a * r[1] - o * r[0]) / det};
}

std::array<std::array<double, 2>, 2> HeaveAxle::massMatrix() const {
    const double q = 0.25 * inertanceKg;
    return {{{corners[0].unsprungKg + q, q}, {q, corners[1].unsprungKg + q}}};
}

double HeaveAxle::massDet() const {
    const double ml = corners[0].unsprungKg, mr = corners[1].unsprungKg;
    return ml * mr + 0.25 * inertanceKg * (ml + mr);
}

void HeaveAxle::step(HeaveAxleState& st, const HeaveAxleInputs& inp, double dt) const {
    std::array<double, 2> f{}, c{};
    for (std::size_t i = 0; i < 2; ++i) {
        const InerterCornerParams& p = corners[i];
        const double x = st.x[i], v = st.v[i];
        const double pen = x - p.packer.gapM;
        const double kPack = pen > 0.0 ? p.packer.k * pen : 0.0;
        const double cPack = pen > 0.0 ? p.packer.c : 0.0;
        f[i] = p.tyreK * (inp.roadM[i] - x) - p.springK * x - kPack + inp.forceN[i];
        c[i] = p.damper.secant(v) + cPack;
    }
    const auto m = massMatrix();
    const std::array<double, 2> rhs{m[0][0] * st.v[0] + m[0][1] * st.v[1] + dt * f[0],
                                    m[1][0] * st.v[0] + m[1][1] * st.v[1] + dt * f[1]};
    const auto v1 = solveSym2(m[0][0] + dt * c[0], m[0][1], m[1][1] + dt * c[1], rhs);
    st.v = v1;
    st.x = {st.x[0] + dt * v1[0], st.x[1] + dt * v1[1]};
}

double HeaveAxle::energy(const HeaveAxleState& st, const std::array<double, 2>& roadM) const {
    const auto m = massMatrix();
    const auto& v = st.v;
    double e = 0.5 * (m[0][0] * v[0] * v[0] + 2.0 * m[0][1] * v[0] * v[1] + m[1][1] * v[1] * v[1]);
    for (std::size_t i = 0; i < 2; ++i) {
        const InerterCornerParams& p = corners[i];
        const double x = st.x[i];
        const double dt = x - roadM[i];
        const double pen = rmax(x - p.packer.gapM, 0.0);
        e += 0.5 * (p.tyreK * dt * dt + p.springK * x * x + p.packer.k * pen * pen);
    }
    return e;
}

double TorsionalParams::naturalFrequencyHz() const {
    const double w = std::sqrt(kNmPerRad * (1.0 / iEng + 1.0 / iGb));
    return w / (2.0 * std::numbers::pi);
}

double TorsionalParams::stiffnessForFrequency(double iEng, double iGb, double fHz) {
    const double w = 2.0 * std::numbers::pi * fHz;
    return w * w / (1.0 / iEng + 1.0 / iGb);
}

TorsionalStepper::TorsionalStepper(const TorsionalParams& p, double dt) : p_(p), dt_(dt) {
    s_ = 0.5 * dt * p.cNmsPerRad + 0.25 * dt * dt * p.kNmPerRad;
    const double det = p.iEng * p.iGb + s_ * (p.iEng + p.iGb);
    inv_ = {{{(p.iGb + s_) / det, s_ / det}, {s_ / det, (p.iEng + s_) / det}}};
}

void TorsionalStepper::step(TorsionalState& st, double tEng, double tGb) const {
    const double dt = dt_;
    const double rel = st.omegaEng - st.omegaGb;
    const double spring = dt * p_.kNmPerRad * st.twistRad;
    const double rE = p_.iEng * st.omegaEng - s_ * rel - spring + dt * tEng;
    const double rG = p_.iGb * st.omegaGb + s_ * rel + spring + dt * tGb;
    const double wE = inv_[0][0] * rE + inv_[0][1] * rG;
    const double wG = inv_[1][0] * rE + inv_[1][1] * rG;
    st.twistRad += 0.5 * dt * ((st.omegaEng + wE) - (st.omegaGb + wG));
    st.omegaEng = wE;
    st.omegaGb = wG;
}

double TorsionalStepper::energy(const TorsionalState& st) const {
    return 0.5 * p_.iEng * st.omegaEng * st.omegaEng + 0.5 * p_.iGb * st.omegaGb * st.omegaGb +
           0.5 * p_.kNmPerRad * st.twistRad * st.twistRad;
}

double TorsionalStepper::modeEnergy(const TorsionalState& st) const {
    const double ie = p_.iEng, ig = p_.iGb;
    const double rel = st.omegaEng - st.omegaGb;
    return 0.5 * (ie * ig / (ie + ig)) * rel * rel + 0.5 * p_.kNmPerRad * st.twistRad * st.twistRad;
}

namespace {

double cotDeg(double deg) {
    const double a = deg * (std::numbers::pi / 180.0);
    const double s = exact::sin(a);
    const double c = exact::cos(a);
    return s > 0.0 ? c / s : 0.0;
}

} // namespace

SalisburyDiff::SalisburyDiff(const SalisburyParams& p) : p_(p) {
    const double base = p.muEff * p.nFaces * p.rEffM / p.rRampM;
    gainPower_ = rmax(base * cotDeg(p.rampPowerDeg), 0.0);
    gainCoast_ = rmax(base * cotDeg(p.rampCoastDeg), 0.0);
    iRel_ = p.iLeft * p.iRight / (p.iLeft + p.iRight);
}

double SalisburyDiff::lockCapacity(double tIn, double tActiveClamp) const {
    const double gain = tIn >= 0.0 ? gainPower_ : gainCoast_;
    const double cap = p_.preloadNm + gain * std::fabs(tIn) + rmax(tActiveClamp, 0.0);
    return rmax(cap, 0.0);
}

DiffStep SalisburyDiff::step(DiffState& st, const DiffInputs& inp, double dt) const {
    const double half = 0.5 * inp.tIn;
    const double wL = st.omegaLeft + dt * (half + inp.tExtLeft) / p_.iLeft;
    const double wR = st.omegaRight + dt * (half + inp.tExtRight) / p_.iRight;
    const double cap = lockCapacity(inp.tIn, inp.tActiveClamp);
    if (cap <= 0.0) {
        st = {wL, wR};
        return {DiffMode::Open, 0.0, 0.0};
    }
    const double jLock = (wL - wR) * iRel_;
    const double jMax = cap * dt;
    if (std::fabs(jLock) <= jMax) {
        const double w = (p_.iLeft * wL + p_.iRight * wR) / (p_.iLeft + p_.iRight);
        st = {w, w};
        return {DiffMode::Locked, cap, jLock / dt};
    }
    const double j = jLock > 0.0 ? jMax : -jMax;
    st = {wL - j / p_.iLeft, wR + j / p_.iRight};
    return {DiffMode::Slipping, cap, j / dt};
}

namespace {

using lcm::Vec3;

bool onPosSide(const Vec3& p, const Vec3& c1, const Vec3& c2, const Vec3& c3) {
    return (p - c1).dot((c2 - c1).cross(c3 - c1)) >= 0.0;
}

Vec3 pick(const lcm::Sphere3Pair& pair, bool pos) {
    return pos ? pair.pos : pair.neg;
}

std::optional<std::array<Vec3, 3>> uprightFrame(const Vec3& lbj, const Vec3& ubj, const Vec3& tro) {
    const auto e1 = (ubj - lbj).tryNormalize();
    if (!e1)
        return std::nullopt;
    const Vec3 b = tro - lbj;
    const auto e2 = (b - *e1 * e1->dot(b)).tryNormalize();
    if (!e2)
        return std::nullopt;
    return std::array<Vec3, 3>{*e1, *e2, e1->cross(*e2)};
}

Vec3 toLocal(const std::array<Vec3, 3>& f, const Vec3& v) {
    return {f[0].dot(v), f[1].dot(v), f[2].dot(v)};
}

Vec3 toWorld(const std::array<Vec3, 3>& f, const Vec3& l) {
    return f[0] * l.x + f[1] * l.y + f[2] * l.z;
}

} // namespace

std::optional<lcm::Vec3> solve3(const std::array<Vec3, 3>& r, const std::array<double, 3>& rhs) {
    const Vec3 n0 = r[1].cross(r[2]);
    const Vec3 n1 = r[2].cross(r[0]);
    const Vec3 n2 = r[0].cross(r[1]);
    const double det = r[0].dot(n0);
    if (det == 0.0 || !std::isfinite(det))
        return std::nullopt;
    return (n0 * rhs[0] + n1 * rhs[1] + n2 * rhs[2]) / det;
}

lcm::Vec3 omegaFromEdges(const Vec3& a, const Vec3& va, const Vec3& b, const Vec3& vb) {
    const Vec3 wPerp = a.cross(va) / a.lengthSq();
    const Vec3 axb = a.cross(b);
    const double lambda = (vb - wPerp.cross(b)).dot(axb) / axb.lengthSq();
    return wPerp + a * lambda;
}

std::optional<DoubleWishbone> DoubleWishbone::create(const WishboneHardpoints& hp) {
    const auto lcaAxis = (hp.carBottomRear - hp.carBottomFront).tryNormalize();
    if (!lcaAxis)
        return std::nullopt;
    const Vec3 lbj = hp.tyreBottom, ubj = hp.tyreTop, tro = hp.tyreSteer;
    const auto frame = uprightFrame(lbj, ubj, tro);
    if (!frame)
        return std::nullopt;
    DoubleWishbone out;
    out.hp_ = hp;
    out.lcaAxis_ = *lcaAxis;
    out.lengths_ = {lbj.distance(hp.carBottomFront),
                    lbj.distance(hp.carBottomRear),
                    ubj.distance(hp.carTopFront),
                    ubj.distance(hp.carTopRear),
                    ubj.distance(lbj),
                    tro.distance(hp.carSteer),
                    tro.distance(lbj),
                    tro.distance(ubj)};
    const double sg = exact::sin(hp.staticCamberRad), cg = exact::cos(hp.staticCamberRad);
    const double st = exact::sin(hp.staticToeInRad), ct = exact::cos(hp.staticToeInRad);
    const Vec3 axle0{cg * ct, sg, -(cg * st)};
    const Vec3 v = lbj - hp.carBottomFront;
    const double kv = lcaAxis->dot(v);
    out.ubjPosSide_ = onPosSide(ubj, hp.carTopFront, hp.carTopRear, lbj);
    out.troPosSide_ = onPosSide(tro, hp.carSteer, lbj, ubj);
    out.wheelCenterLocal_ = toLocal(*frame, lcm::kZero - lbj);
    out.axleLocal_ = toLocal(*frame, axle0);
    out.lbjRiseA_ = v.y - lcaAxis->y * kv;
    out.lbjRiseB_ = lcaAxis->cross(v).y;
    return out;
}

std::optional<double> DoubleWishbone::lcaAngleForLbjRise(double riseM) const {
    const double a = lbjRiseA_, b = lbjRiseB_;
    const double r = exact::hypot(a, b);
    const double c = (a + riseM) / r;
    if (!(c >= -1.0 && c <= 1.0))
        return std::nullopt;
    const double phi = exact::atan2(b, a);
    const double d = exact::acos(c);
    const auto wrap = [](double t) {
        const double tau = 2.0 * std::numbers::pi;
        if (t > std::numbers::pi)
            return t - tau;
        if (t < -std::numbers::pi)
            return t + tau;
        return t;
    };
    const double t1 = wrap(phi - d), t2 = wrap(phi + d);
    return std::fabs(t1) <= std::fabs(t2) ? t1 : t2;
}

std::optional<CornerPose> DoubleWishbone::solve(double theta, double rackM, double loadedRadiusM) const {
    const WishboneHardpoints& hp = hp_;
    const Vec3 k = lcaAxis_;
    const double s = exact::sin(theta), c = exact::cos(theta);
    const Vec3 lbj = hp.carBottomFront + lcm::rodriguesRotateSc(hp.tyreBottom - hp.carBottomFront, k, s, c);
    const Vec3 springLower =
        hp.carBottomFront + lcm::rodriguesRotateSc(hp.springLower - hp.carBottomFront, k, s, c);
    const auto& l = lengths_;
    const auto ubjPair = lcm::sphere3Intersect(hp.carTopFront, l[2], hp.carTopRear, l[3], lbj, l[4]);
    if (!ubjPair)
        return std::nullopt;
    const Vec3 ubj = pick(*ubjPair, ubjPosSide_);
    const Vec3 steerIn = hp.carSteer + lcm::kX * rackM;
    const auto troPair = lcm::sphere3Intersect(steerIn, l[5], lbj, l[6], ubj, l[7]);
    if (!troPair)
        return std::nullopt;
    const Vec3 tro = pick(*troPair, troPosSide_);
    const auto frame = uprightFrame(lbj, ubj, tro);
    if (!frame)
        return std::nullopt;
    const Vec3 wheelCenter = lbj + toWorld(*frame, wheelCenterLocal_);
    const Vec3 axle = toWorld(*frame, axleLocal_);
    const auto down = (Vec3{0.0, -1.0, 0.0} + axle * axle.y).tryNormalize();
    if (!down)
        return std::nullopt;
    CornerPose p;
    p.contact = wheelCenter + *down * loadedRadiusM;
    p.camberRad = exact::atan2(axle.y, exact::hypot(axle.x, axle.z));
    p.toeInRad = exact::atan2(-axle.z, axle.x);
    const Vec3 kp = ubj - lbj;
    p.kpiRad = exact::atan2(kp.x, kp.y);
    p.casterRad = exact::atan2(-kp.z, kp.y);
    const double sGround = (p.contact.y - lbj.y) / kp.y;
    const Vec3 kpGround = lbj + kp * sGround;
    const auto inboard = Vec3{axle.x, 0.0, axle.z}.tryNormalize();
    if (!inboard)
        return std::nullopt;
    const Vec3 heading{-inboard->z, 0.0, inboard->x};
    const Vec3 offset = kpGround - p.contact;
    p.scrubM = offset.dot(*inboard);
    p.trailM = offset.dot(heading);
    const Vec3 dLbj = k.cross(lbj - hp.carBottomFront);
    const auto dUbj =
        solve3({ubj - hp.carTopFront, ubj - hp.carTopRear, ubj - lbj}, {0.0, 0.0, (ubj - lbj).dot(dLbj)});
    if (!dUbj)
        return std::nullopt;
    const auto dTro =
        solve3({tro - steerIn, tro - lbj, tro - ubj}, {0.0, (tro - lbj).dot(dLbj), (tro - ubj).dot(*dUbj)});
    if (!dTro)
        return std::nullopt;
    const Vec3 wBump = omegaFromEdges(kp, *dUbj - dLbj, tro - lbj, *dTro - dLbj);
    const Vec3 dWc = dLbj + wBump.cross(wheelCenter - lbj);
    const Vec3 spring = springLower - hp.springUpper;
    p.springLengthM = spring.length();
    const double dSpringLen = (spring / p.springLengthM).dot(k.cross(springLower - hp.carBottomFront));
    p.motionRatio = -dSpringLen / dWc.y;
    const auto dTroRack = solve3({tro - steerIn, tro - lbj, tro - ubj}, {(tro - steerIn).x, 0.0, 0.0});
    if (!dTroRack)
        return std::nullopt;
    const Vec3 b = tro - lbj;
    const Vec3 axb = kp.cross(b);
    p.rotationPerRack = kp * (dTroRack->dot(axb) / axb.lengthSq());
    p.contactPerRack = p.rotationPerRack.cross(p.contact - lbj);
    const Vec3 dAxle = p.rotationPerRack.cross(axle);
    p.toePerRack = (axle.z * dAxle.x - axle.x * dAxle.z) / (axle.x * axle.x + axle.z * axle.z);
    p.lbj = lbj;
    p.ubj = ubj;
    p.tro = tro;
    p.wheelCenter = wheelCenter;
    p.axle = axle;
    return p;
}

std::array<double, kWishboneConstraints> DoubleWishbone::residuals(const CornerPose& pose,
                                                                   double rackM) const {
    const WishboneHardpoints& hp = hp_;
    const auto& l = lengths_;
    const Vec3 steerIn = hp.carSteer + lcm::kX * rackM;
    return {pose.lbj.distance(hp.carBottomFront) - l[0], pose.lbj.distance(hp.carBottomRear) - l[1],
            pose.ubj.distance(hp.carTopFront) - l[2],    pose.ubj.distance(hp.carTopRear) - l[3],
            pose.ubj.distance(pose.lbj) - l[4],          pose.tro.distance(steerIn) - l[5],
            pose.tro.distance(pose.lbj) - l[6],          pose.tro.distance(pose.ubj) - l[7]};
}

} // namespace lcd::v4
