#include "v4/aero_map.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/aero_frame.hpp"
#include "v4/car_v4.hpp"
#include "v4/helpers.hpp"
#include "v4/rust.hpp"

#include <cmath>
#include <numbers>

namespace lcd::v4 {

namespace {

constexpr double kRhMinM = -0.01;
constexpr double kRhAboveStaticM = 0.09;
constexpr double kRhMinTopM = 0.14;
constexpr double kStallSynthM = 0.012;
constexpr double kStallWidthM = 0.008;
constexpr double kStallKeep = 0.45;
constexpr std::size_t kOutClF = 0;
constexpr std::size_t kOutClR = 1;
constexpr std::size_t kOutCd = 2;
constexpr std::size_t kOutCdY = 3;
constexpr std::size_t kOutCy = 4;
constexpr std::size_t kOutCm = 5;
constexpr std::size_t kOutStall = 6;
constexpr std::size_t kOutFrontFlap = 7;
constexpr std::size_t kOutRearFlap = 10;

std::pair<double, bool> tablePeak(const LutPoints& points) {
    std::size_t best = 0;
    for (std::size_t i = 0; i < points.size(); ++i)
        if (points[i][1] > points[best][1])
            best = i;
    bool rises = false;
    if (best == 0)
        for (const auto& p : points)
            if (p[1] < points[0][1])
                rises = true;
    return {best < points.size() ? points[best][0] : 0.0, rises};
}

} // namespace

AeroAxis AeroAxis::of(double lo, double hi, std::size_t n) {
    return {lo, (hi - lo) / static_cast<double>(n - 1), n};
}

std::pair<std::size_t, double> AeroAxis::locate(double x) const {
    const double top = static_cast<double>(n - 1);
    const double t = js::min(top, js::max(0.0, finiteOr((x - lo) / step, 0.0)));
    const std::size_t i = std::min(static_cast<std::size_t>(t), n - 2);
    return {i, t - static_cast<double>(i)};
}

AeroMap4D AeroMap4D::fromConfig(const CarPhysicsConfig& cfg) {
    const AeroData& aero = cfg.aero;
    const ChassisData& ch = cfg.chassis;
    AeroMap4D map;
    map.wheelbaseM_ = ch.wheelbase;
    map.cgToRearM_ = ch.wheelbase * ch.frontWeightFraction;
    map.staticRakeDeg_ =
        exact::asin((aero.rearTargetHeight - aero.frontTargetHeight) / map.wheelbaseM_) * kRad2Deg;
    map.bodyDragY_ = aero.dragCentreY.value_or(0.0);
    for (const WingData& w : aero.wings) {
        const auto [peak, lowest] = tablePeak(w.lutGhClMult);
        const bool floor = w.name == WingName::VenturiFloor;
        Element e;
        e.name = w.name;
        e.heightRef = w.heightRef;
        e.area = w.area;
        e.positionZ = w.positionZ;
        e.angleDeg = w.angleDeg;
        e.dragY = w.dragY.value_or(map.bodyDragY_);
        e.aoaCl = Lut(w.lutAoaCl);
        e.aoaCd = Lut(w.lutAoaCd);
        e.ghCl = Lut(w.lutGhClMult);
        e.ghCd = Lut(w.lutGhCdMult);
        if (w.lutYawClMult)
            e.yawCl = Lut(*w.lutYawClMult);
        if (w.lutYawCdMult)
            e.yawCd = Lut(*w.lutYawCdMult);
        if (w.drs)
            e.drs = std::array<double, 2>{w.drs->clMult, w.drs->cdMult};
        e.rhStallM = floor && lowest ? kStallSynthM : peak;
        e.synthStall = floor && lowest;
        map.elements_.push_back(std::move(e));
    }
    const AeroSideForceParams side = resolveAeroSideForceParams(aero, ch);
    map.rhFront =
        AeroAxis::of(kRhMinM, js::max(kRhMinTopM, aero.frontTargetHeight + kRhAboveStaticM), kRhKnots);
    map.rhRear =
        AeroAxis::of(kRhMinM, js::max(kRhMinTopM, aero.rearTargetHeight + kRhAboveStaticM), kRhKnots);
    map.yaw = AeroAxis::of(-kYawMaxRad, kYawMaxRad, kYawKnots);
    map.roll = AeroAxis::of(-kRollMaxRad, kRollMaxRad, kRollKnots);
    map.nodes_.assign(kRhKnots * kRhKnots * kYawKnots * kRollKnots, Node{});
    map.targets_ = {aero.frontTargetHeight, aero.rearTargetHeight};
    map.bodyFrontClA_ = aero.frontLift;
    map.bodyRearClA_ = aero.rearLift;
    map.bodyCdA_ = aero.drag;
    map.sideSlopeArea_ = side.slopeArea;
    map.sidePosZ_ = side.posZ;
    map.resample();
    return map;
}

bool AeroMap4D::retargets(double frontTargetM, double rearTargetM) const {
    return frontTargetM != targets_[0] || rearTargetM != targets_[1];
}

bool AeroMap4D::retrims(const std::array<double, 2>& trimDeg) const {
    const std::array<double, 2> c{finiteOr(trimDeg[0], 0.0), finiteOr(trimDeg[1], 0.0)};
    return !(c[0] == trimDeg_[0] && c[1] == trimDeg_[1]);
}

void AeroMap4D::retarget(double frontTargetM, double rearTargetM) {
    if (frontTargetM == targets_[0] && rearTargetM == targets_[1])
        return;
    targets_ = {frontTargetM, rearTargetM};
    staticRakeDeg_ = exact::asin((rearTargetM - frontTargetM) / wheelbaseM_) * kRad2Deg;
    rhFront = AeroAxis::of(kRhMinM, js::max(kRhMinTopM, frontTargetM + kRhAboveStaticM), kRhKnots);
    rhRear = AeroAxis::of(kRhMinM, js::max(kRhMinTopM, rearTargetM + kRhAboveStaticM), kRhKnots);
    resample();
}

std::vector<std::pair<double, bool>> AeroMap4D::floorStallHeights() const {
    std::vector<std::pair<double, bool>> out;
    for (const Element& e : elements_)
        if (e.name == WingName::VenturiFloor)
            out.emplace_back(e.rhStallM, e.synthStall);
    return out;
}

void AeroMap4D::setTrimDeg(const std::array<double, 2>& trimDeg) {
    const std::array<double, 2> c{finiteOr(trimDeg[0], 0.0), finiteOr(trimDeg[1], 0.0)};
    if (c[0] == trimDeg_[0] && c[1] == trimDeg_[1])
        return;
    trimDeg_ = c;
    resample();
}

std::size_t AeroMap4D::index(std::size_t iy, std::size_t ir, std::size_t jf, std::size_t jr) {
    return ((jf * kRhKnots + jr) * kYawKnots + iy) * kRollKnots + ir;
}

void AeroMap4D::resample() {
    for (std::size_t jf = 0; jf < kRhKnots; ++jf)
        for (std::size_t jr = 0; jr < kRhKnots; ++jr)
            for (std::size_t iy = 0; iy < kYawKnots; ++iy)
                for (std::size_t ir = 0; ir < kRollKnots; ++ir) {
                    const AeroSample4D s =
                        evaluateExact(rhFront.at(jf), rhRear.at(jr), yaw.at(iy), roll.at(ir));
                    const std::array<double, kOut> vals{s.clAFront,
                                                        s.clARear,
                                                        s.cdA,
                                                        s.cdAY,
                                                        s.cyASide,
                                                        s.cmYawA,
                                                        s.floorStallFraction,
                                                        s.frontFlap[0],
                                                        s.frontFlap[1],
                                                        s.frontFlap[2],
                                                        s.rearFlap[0],
                                                        s.rearFlap[1],
                                                        s.rearFlap[2]};
                    Node& out = nodes_[index(iy, ir, jf, jr)];
                    for (std::size_t k = 0; k < kOut; ++k)
                        out[k] = static_cast<float>(vals[k]);
                }
}

AeroSample4D AeroMap4D::evaluateExact(double rhF, double rhR, double yawRad, double rollRad) const {
    const double l = wheelbaseM_;
    const double b = cgToRearM_;
    const double hMean = 0.5 * (rhF + rhR);
    const double rakeDeg = exact::atan2(rhR - rhF, l) * kRad2Deg;
    const double pitchDelta = rakeDeg - staticRakeDeg_;
    const double rollMult = evaluateRollAeroFactor(rollRad);
    const double yawDeg = std::fabs(yawRad) * kRad2Deg;
    AeroSample4D s;
    s.clAFront = bodyFrontClA_;
    s.clARear = bodyRearClA_;
    s.cdA = bodyCdA_;
    s.cdAY = bodyCdA_ * bodyDragY_;
    double floorKept = 0.0, floorFull = 0.0;
    for (const Element& e : elements_) {
        const double rh = e.heightRef == HeightRef::Front  ? rhF
                          : e.heightRef == HeightRef::Rear ? rhR
                                                           : hMean;
        const bool floor = e.name == WingName::VenturiFloor;
        const double click = e.name == WingName::FrontWing  ? trimDeg_[0]
                             : e.name == WingName::RearWing ? trimDeg_[1]
                                                            : 0.0;
        const double aoa = floor ? rakeDeg : e.angleDeg + click + pitchDelta;
        const double aoaCl = e.aoaCl.evaluate(aoa);
        double cl = aoaCl * e.ghCl.evaluate(rh);
        double cd = e.aoaCd.evaluate(aoa) * e.ghCd.evaluate(rh);
        if (floor) {
            cl *= rollMult;
            const double unstalled =
                e.synthStall || rh >= e.rhStallM ? cl : aoaCl * rollMult * e.ghCl.evaluate(e.rhStallM);
            if (e.synthStall)
                cl *=
                    kStallKeep + (1.0 - kStallKeep) * smoothstepAt(rh, e.rhStallM - kStallWidthM, e.rhStallM);
            floorFull += std::fabs(e.area * unstalled);
            floorKept += std::fabs(e.area * cl);
        }
        if (e.yawCl)
            cl *= e.yawCl->evaluate(yawDeg);
        if (e.yawCd)
            cd *= e.yawCd->evaluate(yawDeg);
        const double share = (e.positionZ + b) / l;
        const double clA = cl * e.area;
        const double cdA = cd * e.area;
        s.clAFront += clA * share;
        s.clARear += clA * (1.0 - share);
        s.cdA += cdA;
        s.cdAY += cdA * e.dragY;
        if (e.drs) {
            const double clMult = (*e.drs)[0], cdMult = (*e.drs)[1];
            const std::array<double, 3> d{clA * (clMult - 1.0) * share, clA * (clMult - 1.0) * (1.0 - share),
                                          cdA * (cdMult - 1.0)};
            auto& flap = e.name == WingName::FrontWing ? s.frontFlap : s.rearFlap;
            for (std::size_t k = 0; k < 3; ++k)
                flap[k] += d[k];
        }
    }
    s.floorStallFraction = floorFull > 0.0 ? js::min(1.0, js::max(0.0, 1.0 - floorKept / floorFull)) : 0.0;
    s.cyASide = -sideSlopeArea_ * exact::sin(yawRad);
    s.cmYawA = s.cyASide * sidePosZ_;
    return s;
}

AeroSample4D AeroMap4D::sample(double rhF, double rhR, double yawRad, double rollRad) const {
    const auto [jf, ff] = rhFront.locate(rhF);
    const auto [jr, fr] = rhRear.locate(rhR);
    const auto [iy, fy] = yaw.locate(yawRad);
    const auto [ir, fo] = roll.locate(rollRad);
    const std::array<double, 2> wf{1.0 - ff, ff};
    const std::array<double, 2> wr{1.0 - fr, fr};
    const std::array<double, 2> wy{1.0 - fy, fy};
    const std::array<double, 2> wo{1.0 - fo, fo};
    std::array<double, kOut> acc{};
    for (std::size_t c = 0; c < 16; ++c) {
        const std::size_t a = c >> 3 & 1, bb = c >> 2 & 1, cc = c >> 1 & 1, d = c & 1;
        const double w = wf[a] * wr[bb] * wy[cc] * wo[d];
        const Node& node = nodes_[index(iy + cc, ir + d, jf + a, jr + bb)];
        for (std::size_t k = 0; k < kOut; ++k)
            acc[k] += w * static_cast<double>(node[k]);
    }
    AeroSample4D s;
    s.clAFront = acc[kOutClF];
    s.clARear = acc[kOutClR];
    s.cdA = acc[kOutCd];
    s.cdAY = acc[kOutCdY];
    s.cyASide = acc[kOutCy];
    s.cmYawA = acc[kOutCm];
    s.floorStallFraction = acc[kOutStall];
    s.frontFlap = {acc[kOutFrontFlap], acc[kOutFrontFlap + 1], acc[kOutFrontFlap + 2]};
    s.rearFlap = {acc[kOutRearFlap], acc[kOutRearFlap + 1], acc[kOutRearFlap + 2]};
    return s;
}

} // namespace lcd::v4
