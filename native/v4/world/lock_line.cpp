#include "v4/world/lock_line.hpp"

#include "core/jsmath.hpp"
#include "v4/rust.hpp"
#include "v4/world/ai_js.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

namespace lcd::v4 {

namespace {

constexpr double kKnotM = 10.0;
constexpr double kReachM = 80.0;
constexpr double kEdgeM = 1.8;
constexpr double kLockUsed = 0.85;
constexpr double kDone = 0.01;
constexpr std::size_t kSweeps = 40;
constexpr double kTighter = 1.04;
constexpr std::size_t kTighterMost = 20;
constexpr std::array<double, 4> kStepsM{0.5, 0.25, 0.12, 0.06};
constexpr std::size_t kRounds = 12;
constexpr double kPastM = 80.0;
constexpr double kPastS = 20.0;
constexpr double kSlowMs = 15.0;
constexpr double kFastMs = 60.0;

using Point = std::pair<double, double>;

/// Rust's `f64::round` (halves away from 0) then `as usize`
std::size_t roundIndex(double x) {
    const double r = std::round(x);
    return r > 0.0 ? static_cast<std::size_t>(r) : 0;
}

std::size_t asIndex(double x) {
    return x > 0.0 ? static_cast<std::size_t>(x) : 0;
}

/// The uniform cubic B-spline's weight `u` knots from its middle
double weight(double u) {
    u = std::fabs(u);
    if (u < 1.0)
        return (4.0 - 6.0 * u * u + 3.0 * u * u * u) / 6.0;
    if (u < 2.0)
        return (2.0 - u) * (2.0 - u) * (2.0 - u) / 6.0;
    return 0.0;
}

std::vector<bool> roundAbout(const std::vector<std::size_t>& at, std::size_t n, std::size_t reach) {
    std::vector<bool> near(n, false);
    for (const std::size_t i : at)
        for (std::size_t d = 0; d <= 2 * reach; d++)
            near[(i + n + d - reach % n) % n] = true;
    return near;
}

std::vector<std::pair<std::size_t, std::size_t>> stretches(const std::vector<bool>& near) {
    const std::size_t n = near.size();
    if (std::find(near.begin(), near.end(), false) == near.end())
        return {{0, n}};
    std::vector<std::pair<std::size_t, std::size_t>> out;
    for (std::size_t i = 0; i < n; i++) {
        if (!near[i] || near[(i + n - 1) % n])
            continue;
        std::size_t len = 0;
        while (len < n && near[(i + len) % n])
            len++;
        out.emplace_back(i, len);
    }
    return out;
}

struct Pace {
    double lateral;
    double braking;
    double traction;
    double left(double vv, double k) const {
        const double r = js::min(1.0, vv * k / lateral);
        return std::sqrt(js::max(0.0, 1.0 - r * r));
    }
};

struct Bends;

struct Run {
    Run(std::size_t from_, std::size_t len_)
        : from(from_), len(len_), kappa(len_), ds(len_), corner(len_), out(len_), vv(len_), v(len_),
          atS(len_), price(len_) {}
    std::pair<std::size_t, std::size_t> among(std::size_t q, std::size_t count, std::size_t n) const {
        const std::size_t first = (q + n - from) % n;
        if (first + count > len)
            return {0, len - 1};
        return {first, first + count - 1};
    }
    double time(const Bends& b, std::pair<std::size_t, std::size_t> span, const std::vector<double>& asked,
                const Pace& pace);

    std::size_t from;
    std::size_t len;
    std::vector<double> kappa, ds, corner, out, vv, v, atS, price;
};

struct Bends {
    Bends(const AiTrack& t_, const std::vector<double>& line, std::size_t knots)
        : t(t_), n(line), moves(knots, 0.0), per(static_cast<double>(t_.n) / static_cast<double>(knots)),
          reach(asIndex(2.0 * per) + 1), at(t_.n, {0.0, 0.0}), chord(t_.n, 0.0), turn(t_.n, 0.0),
          kappa(t_.n, 0.0) {
        follow(0, t.n);
    }

    void follow(std::size_t q, std::size_t count) {
        const std::size_t m = t.n;
        const auto round = [m](std::size_t from, std::size_t c, auto&& f) {
            for (std::size_t d = 0; d < std::min(c, m); d++)
                f((from + d) % m);
        };
        round(q, count, [&](std::size_t i) { at[i] = place(i, n[i]); });
        round(q, count + 3, [&](std::size_t i) {
            const Point a = at[(i + m - 3) % m];
            const Point b = at[i];
            chord[i] = jsHypot(b.first - a.first, b.second - a.second);
        });
        round(q + m - 3, count + 6, [&](std::size_t i) {
            const std::size_t ahead = (i + 3) % m;
            turn[i] = turnOn(t, i, at[(i + m - 3) % m], at[i], at[ahead], chord[i], chord[ahead]);
        });
        round(q + m - 4, count + 8,
              [&](std::size_t i) { kappa[i] = (turn[(i + m - 1) % m] + turn[i] + turn[(i + 1) % m]) / 3.0; });
    }

    Point place(std::size_t q, double o) const { return {t.x[q] + t.rx[q] * o, t.z[q] + t.rz[q] * o}; }

    double kappaWith(std::size_t i, std::size_t k, double by) const {
        const std::size_t m = t.n;
        const std::size_t each = 2 * reach + 1;
        const std::size_t first = firstOf(k);
        std::array<Point, 9> p{};
        for (std::size_t d = 0; d < 9; d++) {
            const std::size_t q = (i + m + d - 4) % m;
            const std::size_t from = (q + m - first) % m;
            const double share = from < each ? shares[k * each + from] : 0.0;
            p[d] = place(q, n[q] + by * share);
        }
        const auto turnAt = [&](std::size_t d) {
            return turnThrough(t, (i + m + d - 4) % m, p[d - 3], p[d], p[d + 3]);
        };
        return (turnAt(3) + turnAt(4) + turnAt(5)) / 3.0;
    }

    double share(std::size_t k, std::size_t q) const {
        const auto all = static_cast<double>(moves.size());
        const double d = static_cast<double>(q) / per - static_cast<double>(k);
        return weight(d > 0.5 * all ? d - all : d < -0.5 * all ? d + all : d);
    }

    void weigh(const std::vector<bool>& free) {
        const std::size_t m = t.n;
        const std::size_t each = 2 * reach + 1;
        shares.assign(free.size() * each, 0.0);
        for (std::size_t k = 0; k < free.size(); k++) {
            if (!free[k])
                continue;
            const std::size_t first = firstOf(k);
            for (std::size_t d = 0; d < each; d++)
                shares[k * each + d] = share(k, (first + d) % m);
        }
    }

    std::size_t firstOf(std::size_t k) const {
        return (asIndex(static_cast<double>(k) * per) + t.n - reach) % t.n;
    }

    void put(std::size_t k, double to) {
        const double by = to - moves[k];
        moves[k] = to;
        const std::size_t m = t.n;
        const std::size_t each = 2 * reach + 1;
        const std::size_t first = firstOf(k);
        for (std::size_t d = 0; d < each; d++)
            n[(first + d) % m] += by * shares[k * each + d];
    }

    std::pair<std::size_t, std::size_t> movedBy(std::size_t a, std::size_t b) const {
        const std::size_t m = t.n;
        const std::size_t first = firstOf(a);
        return {first, std::min((firstOf(b) + m - first) % m + 2 * reach + 1, m)};
    }

    void hold(const std::vector<bool>& near, const std::vector<bool>& free,
              const std::vector<std::pair<double, double>>& room, std::vector<double>& asked) {
        const std::size_t m = t.n;
        const std::size_t knots = moves.size();
        std::vector<std::size_t> mine;
        for (std::size_t i = 0; i < m; i++)
            if (near[i])
                mine.push_back(i);
        for (std::size_t r = 0; r <= kTighterMost; r++) {
            std::vector<std::size_t> over;
            for (std::size_t sweep = 0; sweep < kSweeps; sweep++) {
                over.clear();
                for (const std::size_t i : mine) {
                    const double k0 = kappa[i];
                    const double past = std::fabs(k0) - asked[i];
                    if (past <= 0.0)
                        continue;
                    if (past > kDone * asked[i])
                        over.push_back(i);
                    const std::size_t first = asIndex(static_cast<double>(i) / per) + knots - 2;
                    std::array<double, 6> turnBy{};
                    for (std::size_t d = 0; d < 6; d++) {
                        const std::size_t k = (first + d) % knots;
                        if (free[k])
                            turnBy[d] = (kappaWith(i, k, 0.01) - k0) / 0.01;
                    }
                    double all = 0.0;
                    for (const double g : turnBy)
                        all += g * g;
                    if (all < 1e-12)
                        continue;
                    const double step = (k0 > 0.0 ? -past : past) / all;
                    bool moved = false;
                    for (std::size_t d = 0; d < 6; d++) {
                        const std::size_t k = (first + d) % knots;
                        const double to = aiClamp(moves[k] + step * turnBy[d], room[k].first, room[k].second);
                        if (to != moves[k]) {
                            put(k, to);
                            moved = true;
                        }
                    }
                    if (moved) {
                        const auto [q, count] = movedBy(first % knots, (first + 5) % knots);
                        follow(q, count);
                    }
                }
                if (over.empty())
                    return;
            }
            const std::vector<bool> tighter = roundAbout(over, m, roundIndex(kReachM / t.ds));
            for (std::size_t i = 0; i < m; i++)
                if (tighter[i])
                    asked[i] *= kTighter;
        }
    }

    void quicken(std::size_t from, std::size_t len, const std::vector<bool>& free,
                 const std::vector<std::pair<double, double>>& room, const std::vector<double>& asked,
                 const Pace& pace) {
        const std::size_t m = t.n;
        const std::size_t knots = moves.size();
        const std::size_t first = asIndex(std::ceil(static_cast<double>(from) / per));
        std::vector<std::size_t> mine;
        for (std::size_t d = 0; d < knots; d++) {
            const std::size_t k = (first + d) % knots;
            if (!free[k])
                break;
            mine.push_back(k);
        }
        double most = 0.0;
        for (const std::size_t k : mine)
            most = js::max(most, std::fabs(moves[k]));
        const std::size_t past = roundIndex(kPastM / t.ds);
        Run run((from + m - past % m) % m, std::min(len + 2 * past, m));
        double best = run.time(*this, {0, run.len - 1}, asked, pace);
        std::pair<std::size_t, std::size_t> back{std::numeric_limits<std::size_t>::max(), 0};
        for (const double step : kStepsM) {
            for (std::size_t r = 0; r < kRounds; r++) {
                const double was = best;
                for (std::size_t i = 0; i < mine.size(); i++) {
                    for (std::size_t wide = 0; wide < 3; wide++) {
                        for (const double by : {step, -step}) {
                            const std::size_t lo = i >= wide ? i - wide : 0;
                            const std::size_t hi = std::min(i + wide + 1, mine.size());
                            std::array<double, 5> before{};
                            for (std::size_t j = lo; j < hi; j++) {
                                const std::size_t k = mine[j];
                                before[j - lo] = moves[k];
                                const double dist = static_cast<double>(j > i ? j - i : i - j);
                                const double to =
                                    moves[k] + by * (1.0 - dist / static_cast<double>(wide + 1));
                                put(k, aiClamp(to, js::max(room[k].first, -most),
                                               js::min(room[k].second, most)));
                            }
                            const std::size_t a = std::min(lo, back.first);
                            const std::size_t b = std::max(hi - 1, back.second);
                            const auto [q, count] = movedBy(mine[a], mine[b]);
                            follow(q, count);
                            const double now = run.time(
                                *this, run.among((q + m - 4) % m, std::min(count + 8, m), m), asked, pace);
                            back = {std::numeric_limits<std::size_t>::max(), 0};
                            if (now < best - 1e-5) {
                                best = now;
                            } else {
                                back = {lo, hi - 1};
                                for (std::size_t j = lo; j < hi; j++)
                                    put(mine[j], before[j - lo]);
                            }
                        }
                    }
                }
                if (was - best < 1e-3)
                    break;
            }
        }
        if (back.first <= back.second) {
            const auto [q, count] = movedBy(mine[back.first], mine[back.second]);
            follow(q, count);
        }
    }

    const AiTrack& t;
    std::vector<double> n;
    std::vector<double> moves;
    double per;
    std::size_t reach;
    std::vector<double> shares;
    std::vector<Point> at;
    std::vector<double> chord;
    std::vector<double> turn;
    std::vector<double> kappa;
};

double Run::time(const Bends& b, std::pair<std::size_t, std::size_t> span, const std::vector<double>& asked,
                 const Pace& pace) {
    const auto [lo, hi] = span;
    const std::size_t m = b.t.n;
    for (std::size_t d = lo; d <= hi; d++) {
        const std::size_t q = (from + d) % m;
        const double k = std::fabs(b.kappa[q]);
        const Point next = b.at[(q + 1) % m];
        kappa[d] = k;
        ds[d] = jsHypot(next.first - b.at[q].first, next.second - b.at[q].second);
        corner[d] = js::min(kFastMs * kFastMs, pace.lateral / js::max(k, 1e-5));
        const double over = js::max(0.0, k / asked[q] - 1.0);
        price[d] = kPastS * over * over;
    }
    std::size_t last = hi;
    for (std::size_t d = lo; d < len; d++) {
        const double x =
            d == 0 ? corner[0]
                   : js::min(corner[d], out[d - 1] + 2.0 * pace.traction *
                                                         pace.left(out[d - 1], kappa[d - 1]) * ds[d - 1]);
        if (d > hi && std::bit_cast<std::uint64_t>(x) == std::bit_cast<std::uint64_t>(out[d]))
            break;
        out[d] = x;
        last = d;
    }
    std::size_t first = lo;
    for (std::size_t d = last + 1; d-- > 0;) {
        const double x = d + 1 == len
                             ? out[d]
                             : js::min(out[d], vv[d + 1] + 2.0 * pace.braking *
                                                               pace.left(vv[d + 1], kappa[d + 1]) * ds[d]);
        if (d < lo && std::bit_cast<std::uint64_t>(x) == std::bit_cast<std::uint64_t>(vv[d]))
            break;
        vv[d] = x;
        v[d] = std::sqrt(x);
        first = d;
    }
    for (std::size_t d = std::max<std::size_t>(first, 1); d < len; d++)
        atS[d] = atS[d - 1] + 2.0 * ds[d - 1] / (v[d - 1] + v[d]);
    double all = atS[len - 1];
    for (const double p : price)
        all += p;
    return all;
}

/// `eased`: a box of ±`reach` points round the loop
std::vector<double> eased(const std::vector<double>& x, std::size_t reach) {
    const std::size_t n = x.size();
    const auto count = static_cast<double>(2 * reach + 1);
    std::vector<double> out(n);
    for (std::size_t i = 0; i < n; i++) {
        double sum = 0.0;
        for (std::size_t j = 0; j <= 2 * reach; j++)
            sum += x[(i + n - reach % n + j) % n];
        out[i] = sum / count;
    }
    return out;
}

constexpr double kBesideStepM = 1.5;
constexpr std::size_t kBesidePaths = 4;
constexpr double kBesideEaseM = 10.0;

} // namespace

std::optional<LockLine> lineWithin(const AiTrack& t, const std::vector<double>& line,
                                   const CarLimits& limits) {
    const std::size_t n = t.n;
    const double lock = limits.lockKappa;
    const std::size_t knots = roundIndex(t.lengthM / kKnotM);
    if (n < 8 || knots < 8 || line.size() != n || lock <= 0.0)
        return std::nullopt;
    Bends b(t, line, knots);
    std::vector<std::size_t> tight;
    for (std::size_t i = 0; i < n; i++)
        if (std::fabs(b.kappa[i]) > lock)
            tight.push_back(i);
    if (tight.empty())
        return std::nullopt;
    const std::vector<bool> near = roundAbout(tight, n, roundIndex(kReachM / t.ds));
    std::vector<double> asked(n);
    for (std::size_t i = 0; i < n; i++)
        asked[i] = near[i] ? kLockUsed * lock : js::max(kLockUsed * lock, std::fabs(b.kappa[i]));
    const auto knot = [&](std::size_t k) { return roundIndex(static_cast<double>(k) * b.per) % n; };
    std::vector<bool> free(knots);
    for (std::size_t k = 0; k < knots; k++)
        free[k] = near[knot(k)];
    const std::size_t half = asIndex(std::ceil(0.5 * b.per));
    std::vector<std::pair<double, double>> room(knots);
    for (std::size_t k = 0; k < knots; k++) {
        double lo = -std::numeric_limits<double>::infinity();
        double hi = std::numeric_limits<double>::infinity();
        for (std::size_t d = 0; d <= 2 * half; d++) {
            const std::size_t q = (knot(k) + n + d - half) % n;
            const double w = 0.5 * t.width[q] - kEdgeM;
            lo = js::max(lo, js::min(0.0, t.cutL[q] - w - line[q]));
            hi = js::min(hi, js::max(0.0, w - t.cutR[q] - line[q]));
        }
        room[k] = {lo, hi};
    }
    b.weigh(free);
    b.hold(near, free, room, asked);
    const Pace pace{limits.lateral(kSlowMs, kPlanG), limits.braking(kSlowMs, kPlanG),
                    limits.traction(kSlowMs)};
    for (const auto& [from, len] : stretches(near))
        b.quicken(from, len, free, room, asked, pace);
    b.hold(near, free, room, asked);
    double tightest = 0.0;
    for (std::size_t i = 0; i < n; i++)
        if (near[i])
            tightest = js::max(tightest, std::fabs(b.kappa[i]));
    const double lockKappa = tightest > (1.0 + kDone) * kLockUsed * lock ? tightest / kLockUsed : lock;
    return LockLine{std::move(b.n), lockKappa};
}

BesideSpeeds::BesideSpeeds(const AiTrack& t, const DrivePlan& plan,
                           const std::function<std::pair<double, double>(double)>& road)
    : ds_(t.ds) {
    std::vector<std::pair<double, double>> edges(t.n);
    for (std::size_t i = 0; i < t.n; i++) {
        const auto [lo, hi] = road(static_cast<double>(i) * t.ds);
        edges[i] = {js::min(plan.n[i], lo) - plan.n[i], js::max(plan.n[i], hi) - plan.n[i]};
    }
    const std::size_t ease = asIndex(js::max(1.0, js::round(0.5 * kBesideEaseM / t.ds)));
    const auto side = [&](double to) {
        std::vector<std::vector<double>> paths;
        for (std::size_t k = 1; k <= kBesidePaths; k++) {
            const double out = to * kBesideStepM * static_cast<double>(k);
            std::vector<double> off(t.n);
            for (std::size_t i = 0; i < t.n; i++)
                off[i] = aiClamp(out, edges[i].first, edges[i].second);
            off = eased(eased(off, ease), ease);
            std::vector<double> path(t.n);
            for (std::size_t i = 0; i < t.n; i++)
                path[i] = plan.n[i] + off[i];
            const std::vector<double> v = openSpeeds(t, plan.limits, pathGeometry(t, path));
            std::vector<double> share(t.n);
            for (std::size_t i = 0; i < t.n; i++)
                share[i] = js::min(1.0, v[i] / js::max(1.0, plan.vOpen[i]));
            paths.push_back(std::move(share));
        }
        return paths;
    };
    share_ = {side(-1.0), side(1.0)};
}

double BesideSpeeds::at(double s, double offM) const {
    if (offM == 0.0)
        return 1.0;
    const auto& paths = share_[offM > 0.0 ? 1 : 0];
    const double out = js::min(std::fabs(offM) / kBesideStepM, static_cast<double>(kBesidePaths));
    const double k = js::min(std::floor(out), static_cast<double>(kBesidePaths - 1));
    const auto ki = asIndex(k);
    const double near = k == 0.0 ? 1.0 : sampleGrid(paths[ki - 1], s, ds_);
    return near + (sampleGrid(paths[ki], s, ds_) - near) * (out - k);
}

} // namespace lcd::v4
