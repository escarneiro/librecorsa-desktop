#include "v4/world/planner.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/car_config.hpp"
#include "v4/rust.hpp"
#include "v4/world/ai_js.hpp"

#include <cmath>
#include <numbers>
#include <stdexcept>

namespace lcd::v4 {

namespace {

constexpr double kOpenTopShare = 1.2;

/// `longShare`: grip left along the road while `aLatUsed` of `aLatMax` corners (the friction ellipse)
double longShare(double aLatUsed, double aLatMax) {
    const double r = js::min(1.0, std::fabs(aLatUsed) / js::max(1e-6, aLatMax));
    return std::sqrt(js::max(0.0, 1.0 - r * r));
}

double atShare(const std::array<double, WetShare::kPoints>& share, double v) {
    constexpr double kStepMs = 10.0;
    const double x = aiClamp(v / kStepMs, 0.0, static_cast<double>(WetShare::kPoints - 1));
    // `x as usize`: NaN is 0
    const std::size_t i =
        std::min(std::isnan(x) ? std::size_t{0} : static_cast<std::size_t>(x), WetShare::kPoints - 2);
    return share[i] + (share[i + 1] - share[i]) * (x - static_cast<double>(i));
}

struct PlanCtx {
    const AiTrack& t;
    const CarLimits& l;
    std::span<const double> kappa;
    std::span<const double> seg;
    const RoadGravity& g;

    double gEff(std::size_t i, double v) const { return g.into[i] + v * v * t.vcurv[i]; }
    double bankHelp(std::size_t i) const { return g.across[i]; }

    double cornerLimit(std::size_t i, double vMax) const {
        const double k = std::fabs(kappa[i]);
        if (k < 1e-5)
            return vMax;
        double lo = 1.0;
        double hi = vMax;
        for (int it = 0; it < 30; it++) {
            const double v = 0.5 * (lo + hi);
            if (v * v * k <= l.lateral(v, gEff(i, v)) + bankHelp(i))
                lo = v;
            else
                hi = v;
        }
        return lo;
    }

    void backward(std::vector<double>& v, std::size_t from, std::size_t to) const {
        const std::size_t n = v.size();
        for (std::size_t step = from; step < to; step++) {
            const std::size_t i = (2 * n - 1 - step) % n;
            const std::size_t j = (i + 1) % n;
            const double vj = v[j];
            const double aLatMax = l.lateral(vj, gEff(j, vj)) + bankHelp(j);
            const double aBrake =
                l.braking(vj, gEff(j, vj)) * longShare(vj * vj * kappa[j], aLatMax) + g.along[i];
            const double vMax = std::sqrt(vj * vj + 2.0 * js::max(0.5, aBrake) * seg[i]);
            if (vMax < v[i])
                v[i] = vMax;
        }
    }

    void forward(std::vector<double>& v, std::size_t from, std::size_t to) const {
        const std::size_t n = v.size();
        for (std::size_t step = from; step < to; step++) {
            const std::size_t i = step % n;
            const std::size_t j = (i + 1) % n;
            const double vi = v[i];
            const double aLatMax = l.lateral(vi, gEff(i, vi)) + bankHelp(i);
            const double aAcc = l.driveOut(vi, longShare(vi * vi * kappa[i], aLatMax)) - g.along[i];
            const double vMax = std::sqrt(js::max(0.0, vi * vi + 2.0 * aAcc * seg[i]));
            if (vMax < v[j])
                v[j] = js::max(vMax, 1.0);
        }
    }
};

double lapTime(const std::vector<double>& seg, const std::vector<double>& v) {
    const std::size_t n = seg.size();
    double lapS = 0.0;
    for (std::size_t i = 0; i < n; i++)
        lapS += seg[i] / js::max(1.0, 0.5 * (v[i] + v[(i + 1) % n]));
    return lapS;
}

double lockOf(double deg, double wheelbase) {
    return exact::tan(deg * (std::numbers::pi / 180.0)) / wheelbase;
}

} // namespace

double WetShare::lateral(double v) const {
    return atShare(lateralShare, v);
}

double WetShare::braking(double v) const {
    return atShare(brakingShare, v);
}

WetShare WetShare::ofIt(double share) const {
    WetShare out = *this;
    for (double& x : out.lateralShare)
        x *= share;
    for (double& x : out.brakingShare)
        x *= share;
    return out;
}

double interpTable(std::span<const double> xs, std::span<const double> ys, double x, bool extrapolateTail) {
    const std::size_t n = xs.size();
    if (x <= xs[0])
        return ys[0];
    if (x >= xs[n - 1]) {
        if (!extrapolateTail)
            return ys[n - 1];
        const double slope = (ys[n - 1] - ys[n - 2]) / (xs[n - 1] - xs[n - 2]);
        return ys[n - 1] + slope * (x - xs[n - 1]);
    }
    std::size_t i = 1;
    while (xs[i] < x)
        i++;
    const double t = (x - xs[i - 1]) / (xs[i] - xs[i - 1]);
    return ys[i - 1] + (ys[i] - ys[i - 1]) * t;
}

CarLimits::CarLimits(const GgvTable& t, double grip)
    : table(&t), gripScale(grip), lockKappa(lockOf(t.lockRoadDeg, t.wheelbaseM)), muLat_(t.latG[0]),
      muBrake_(t.brakeG[0]) {}

std::optional<CarLimits> CarLimits::forConfig(const CarPhysicsConfig& config, std::string_view modelId,
                                              double grip) {
    const GgvTable* t = ggvTableV3(modelId);
    if (t == nullptr)
        return std::nullopt;
    return CarLimits(*t, grip).withLockOf(config);
}

CarLimits CarLimits::withLockOf(const CarPhysicsConfig& config) const {
    CarLimits out = *this;
    const ChassisData& ch = config.chassis;
    if (ch.maxRoadWheelDeg > 0.0 && ch.wheelbase > 0.0)
        out.lockKappa = lockOf(ch.maxRoadWheelDeg, ch.wheelbase);
    return out;
}

CarLimits CarLimits::withFullPullOut(bool on) const {
    CarLimits out = *this;
    out.fullPullOut = on;
    return out;
}

CarLimits CarLimits::onWater(const WetShare& share) const {
    CarLimits out = *this;
    out.wet = share;
    return out;
}

CarLimits CarLimits::dry() const {
    CarLimits out = *this;
    out.wet.reset();
    return out;
}

double CarLimits::extraLoad(double gEff) const {
    const double d = gEff - kPlanG;
    return d > 0.0 ? d * table->compressionGain : d;
}

double CarLimits::lateral(double v, double gEff) const {
    const double dry = js::max(0.5, interpTable(table->speedsMs, table->latG, v, false) * kPlanG +
                                        muLat_ * extraLoad(gEff)) *
                       gripScale;
    return wet ? dry * wet->lateral(v) : dry;
}

double CarLimits::braking(double v, double gEff) const {
    const double dry = js::max(0.5, interpTable(table->speedsMs, table->brakeG, v, false) * kPlanG +
                                        muBrake_ * extraLoad(gEff)) *
                       gripScale;
    return wet ? dry * wet->braking(v) : dry;
}

double CarLimits::traction(double v) const {
    double base = js::max(0.0, interpTable(table->speedsMs, table->accelG, v, true) * kPlanG);
    if (wet)
        base = js::min(base, wet->braking(v) * dryTractionGrip(v));
    return gripScale < 1.0 ? base * aiPow(js::max(0.25, gripScale), 0.75) : base;
}

double CarLimits::dryTractionGrip(double v) const {
    const GgvTable& t = *table;
    const double brake = interpTable(t.speedsMs, t.brakeG, v, false);
    return js::max(t.accelG[0] * brake / js::max(0.1, t.brakeG[0]), 0.5 * brake) * kPlanG;
}

double CarLimits::driveOut(double v, double share) const {
    const double pull = traction(v);
    if (fullPullOut && !wet)
        return js::min(pull, dryTractionGrip(v) * gripScale * share);
    return pull * share;
}

double CarLimits::topSpeedMs() const {
    double v = table->speedsMs[0];
    while (v < 120.0 && traction(v) > 0.05)
        v += 0.5;
    return v;
}

double turnThrough(const AiTrack& t, std::size_t i, std::pair<double, double> a, std::pair<double, double> b,
                   std::pair<double, double> c) {
    return turnOn(t, i, a, b, c, jsHypot(b.first - a.first, b.second - a.second),
                  jsHypot(c.first - b.first, c.second - b.second));
}

double turnOn(const AiTrack& t, std::size_t i, std::pair<double, double> a, std::pair<double, double> b,
              std::pair<double, double> c, double d1, double d2) {
    const auto [ax, az] = a;
    const auto [bx, bz] = b;
    const auto [cx, cz] = c;
    const double cross = (bx - ax) * (cz - az) - (bz - az) * (cx - ax);
    const double d3 = jsHypot(cx - ax, cz - az);
    const double kk = (2.0 * std::fabs(cross)) / js::max(1e-6, d1 * d2 * d3);
    const double mx = 0.5 * (ax + cx);
    const double mz = 0.5 * (az + cz);
    const double side = (mx - bx) * t.rx[i] + (mz - bz) * t.rz[i];
    return side >= 0.0 ? kk : -kk;
}

PathGeometry pathGeometry(const AiTrack& t, std::span<const double> offsets) {
    const std::size_t n = t.n;
    std::vector<double> px(n), pz(n);
    for (std::size_t i = 0; i < n; i++) {
        px[i] = t.x[i] + t.rx[i] * offsets[i];
        pz[i] = t.z[i] + t.rz[i] * offsets[i];
    }
    PathGeometry g;
    g.seg.resize(n);
    for (std::size_t i = 0; i < n; i++) {
        const std::size_t j = (i + 1) % n;
        g.seg[i] = jsHypot(px[j] - px[i], pz[j] - pz[i]);
    }
    constexpr std::size_t k = 3;
    std::vector<double> raw(n);
    for (std::size_t i = 0; i < n; i++) {
        const std::size_t a = (i + n - k) % n;
        const std::size_t b = (i + k) % n;
        raw[i] = turnThrough(t, i, {px[a], pz[a]}, {px[i], pz[i]}, {px[b], pz[b]});
    }
    g.kappa.resize(n);
    for (std::size_t i = 0; i < n; i++)
        g.kappa[i] = (raw[(i + n - 1) % n] + raw[i] + raw[(i + 1) % n]) / 3.0;
    return g;
}

void RoadGravity::read(const AiTrack& t, std::span<const double> kappa, std::size_t from, std::size_t to) {
    for (std::size_t i = from; i < to; i++) {
        into.push_back(kPlanG * exact::cos(t.slope[i]) * exact::cos(t.bank[i]));
        along.push_back(kPlanG * exact::sin(t.slope[i]));
        across.push_back(kPlanG * exact::sin(t.bank[i]) * (kappa[i] < 0.0 ? -1.0 : 1.0));
    }
}

SpeedPlan planSpeeds(const AiTrack& t, const CarLimits& limits, PathGeometry geometry) {
    const std::size_t n = t.n;
    RoadGravity g;
    g.read(t, geometry.kappa, 0, n);
    const PlanCtx ctx{t, limits, geometry.kappa, geometry.seg, g};
    const double vTop = limits.topSpeedMs();
    std::vector<double> vLat(n);
    for (std::size_t i = 0; i < n; i++)
        vLat[i] = ctx.cornerLimit(i, vTop);
    std::vector<double> vLimit = vLat;
    ctx.backward(vLimit, 0, 2 * n);
    ctx.backward(vLimit, 0, 2 * n);
    const double vCeil = kOpenTopShare * vTop;
    std::vector<double> vOpen(n);
    for (std::size_t i = 0; i < n; i++)
        vOpen[i] = vLat[i] < vTop - 0.01 ? vLat[i] : ctx.cornerLimit(i, vCeil);
    ctx.backward(vOpen, 0, 2 * n);
    ctx.backward(vOpen, 0, 2 * n);
    std::vector<double> v = vLimit;
    for (int r = 0; r < 2; r++) {
        ctx.forward(v, 0, 2 * n);
        ctx.backward(v, 0, 2 * n);
    }
    SpeedPlan plan;
    plan.lapS = lapTime(geometry.seg, v);
    plan.v = std::move(v);
    plan.vLimit = std::move(vLimit);
    plan.vOpen = std::move(vOpen);
    plan.geometry = std::move(geometry);
    return plan;
}

std::vector<double> openSpeeds(const AiTrack& t, const CarLimits& limits, const PathGeometry& geometry) {
    RoadGravity g;
    g.read(t, geometry.kappa, 0, t.n);
    const PlanCtx ctx{t, limits, geometry.kappa, geometry.seg, g};
    const double vCeil = kOpenTopShare * limits.topSpeedMs();
    std::vector<double> v(t.n);
    for (std::size_t i = 0; i < t.n; i++)
        v[i] = ctx.cornerLimit(i, vCeil);
    ctx.backward(v, 0, 2 * t.n);
    ctx.backward(v, 0, 2 * t.n);
    return v;
}

DrivePlan::DrivePlan(const AiTrack& t, std::span<const double> offsets, CarLimits lim)
    : n(offsets.begin(), offsets.end()), limits(lim), lapS(0.0), ds(t.ds), lengthM(t.lengthM) {
    if (offsets.size() != t.n)
        throw std::invalid_argument("one offset per grid point");
    const std::size_t m = t.n;
    dnds.resize(m);
    for (std::size_t i = 0; i < m; i++)
        dnds[i] = (offsets[(i + 1) % m] - offsets[(i + m - 1) % m]) / (2.0 * t.ds);
    SpeedPlan plan = planSpeeds(t, limits, pathGeometry(t, offsets));
    v = std::move(plan.vLimit);
    vOpen = std::move(plan.vOpen);
    vExpected = std::move(plan.v);
    kappa = std::move(plan.geometry.kappa);
    lapS = plan.lapS;
}

DrivePlan::DrivePlan(std::vector<double> n_, std::vector<double> v_, std::vector<double> vOpen_,
                     std::vector<double> vExpected_, std::vector<double> kappa_, std::vector<double> dnds_,
                     CarLimits lim, double lapS_, double ds_, double lengthM_)
    : n(std::move(n_)), v(std::move(v_)), vOpen(std::move(vOpen_)), vExpected(std::move(vExpected_)),
      kappa(std::move(kappa_)), dnds(std::move(dnds_)), limits(lim), lapS(lapS_), ds(ds_), lengthM(lengthM_) {
}

PlanWork::PlanWork(std::shared_ptr<const DrivePlan> line, CarLimits limits)
    : line_(std::move(line)), limits_(limits), vTop_(limits.topSpeedMs()) {}

std::optional<DrivePlan> PlanWork::goOn(const AiTrack& t, std::size_t readings) {
    const std::size_t n = t.n;
    const DrivePlan& line = *line_;
    while (part_ < 11) {
        if (readings == 0)
            return std::nullopt;
        std::size_t len = 2 * n;
        std::size_t each = 2;
        if (part_ == 0) {
            len = n;
            each = 4;
        } else if (part_ == 1 || part_ == 4) {
            len = n;
            each = 30;
        }
        const std::size_t from = at_;
        const std::size_t to = std::min(len, at_ + std::max<std::size_t>(readings / each, 1));
        const std::size_t done = (to - from) * each;
        readings = readings > done ? readings - done : 0;
        at_ = to;
        if (part_ == 0) {
            for (std::size_t i = from; i < to; i++) {
                const std::size_t j = (i + 1) % n;
                const double ax = t.x[i] + t.rx[i] * line.n[i];
                const double az = t.z[i] + t.rz[i] * line.n[i];
                const double bx = t.x[j] + t.rx[j] * line.n[j];
                const double bz = t.z[j] + t.rz[j] * line.n[j];
                seg_.push_back(jsHypot(bx - ax, bz - az));
            }
            g_.read(t, line.kappa, from, to);
        } else {
            const PlanCtx ctx{t, limits_, line.kappa, seg_, g_};
            switch (part_) {
            case 1:
                for (std::size_t i = from; i < to; i++)
                    vLat_.push_back(ctx.cornerLimit(i, vTop_));
                break;
            case 2:
            case 3:
                ctx.backward(vLimit_, from, to);
                break;
            case 4:
                for (std::size_t i = from; i < to; i++)
                    vOpen_.push_back(vLat_[i] < vTop_ - 0.01 ? vLat_[i]
                                                             : ctx.cornerLimit(i, kOpenTopShare * vTop_));
                break;
            case 5:
            case 6:
                ctx.backward(vOpen_, from, to);
                break;
            case 7:
            case 9:
                ctx.forward(v_, from, to);
                break;
            default:
                ctx.backward(v_, from, to);
            }
        }
        if (at_ == len) {
            part_++;
            at_ = 0;
            if (part_ == 2)
                vLimit_ = vLat_;
            else if (part_ == 7)
                v_ = vLimit_;
        }
    }
    const double lapS = lapTime(seg_, v_);
    return DrivePlan(line.n, std::move(vLimit_), std::move(vOpen_), std::move(v_), line.kappa, line.dnds,
                     limits_, lapS, line.ds, line.lengthM);
}

} // namespace lcd::v4
