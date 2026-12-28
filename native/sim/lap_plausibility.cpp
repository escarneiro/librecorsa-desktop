#include "sim/lap_plausibility.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_recording.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace lcd {

namespace {

struct MostGain {
    std::string_view vehicle;
    /// g
    double most;
};
constexpr MostGain kMostGain[] = {
    {"lc26", 1.9},
    {"lc25", 1.9},
    {"f12026-car", 1.9},
    {"f1-2007", 1.9},
    {"cat04", 1.4},
    {"lc-lmdh", 1.9},
    {"amg-gt3", 1.1},
    {"lc-gt3", 1.1},
    {"bmw-m6-gt3", 1.2},
    {"mx5-gt4", 0.9},
    {"aston-vantage-gte", 1.0},
    {"porsche-911-rsr", 1.15},
    {"ferrari-488-gte", 1.4},
    {"nissan-gtr-gt1", 1.1},
    {"mtr-496r", 1.3},
    {"zonda-c12r", 1.4},
    {"ligier-jsp4", 1.2},
    {"audi-r8-hit", 1.5},
    {"oreca-07", 1.2},
    {"vanwall-680", 1.4},
    {"nissan-r33-jgtc", 1.2},
    {"nissan-r32-jtcc", 1.0},
    {"bmw-m1-procar", 1.2},
    {"porsche-934-rsr", 1.0},
    {"copa-montana", 0.9},
    {"chaparral-2d", 0.9},
    {"chaparral-2d-67", 1.1},
    {"liana", 0.6},
    {"vw-scirocco-gtx", 0.7},
    {"ka100", 0.6},
};

double stepLength(std::span<const double> data, std::size_t i) {
    const double* now = &data[i * kLapStride];
    const double* before = now - kLapStride;
    return js::hypot(now[kLapX] - before[kLapX], now[kLapY] - before[kLapY], now[kLapZ] - before[kLapZ]);
}

/// The third best gain of `v` (m/s) over `window` seconds, from stretches three seconds apart (g)
double rankedGain(const std::vector<double>& t, const std::vector<double>& v, double window) {
    constexpr std::size_t kRank = 3;
    constexpr double kApart = 3.0;
    struct Gain {
        double g;
        double t;
    };
    const std::size_t n = t.size();
    std::vector<Gain> gains;
    std::size_t j = 0;
    for (std::size_t i = 0; i < n; i++) {
        while (j < n - 1 && t[j] - t[i] < window)
            j++;
        const double dt = t[j] - t[i];
        if (dt < window)
            break;
        gains.push_back({(v[j] - v[i]) / dt / 9.81, t[i]});
    }
    std::ranges::stable_sort(gains, [](const Gain& a, const Gain& b) { return a.g > b.g; });
    std::vector<double> picked;
    for (const Gain& gain : gains) {
        if (std::ranges::all_of(picked, [&](double p) { return std::abs(gain.t - p) >= kApart; }))
            picked.push_back(gain.t);
        if (picked.size() == kRank)
            return gain.g;
    }
    return 0.0;
}

} // namespace

double sustainedGain(std::span<const double> data) {
    const std::size_t n = data.size() / kLapStride;
    if (n < 2)
        return 0.0;
    std::vector<double> t(n);
    std::vector<double> raw(n);
    std::vector<double> path(n);
    for (std::size_t i = 0; i < n; i++) {
        t[i] = data[i * kLapStride + kLapTime];
        raw[i] = data[i * kLapStride + kLapSpeed] / 3.6;
        if (i > 0)
            path[i] = path[i - 1] + stepLength(data, i);
    }
    // The recorded speed, each the median of the five about it
    std::vector<double> speed(n);
    for (std::size_t i = 0; i < n; i++) {
        std::vector<double> near(raw.begin() + static_cast<std::ptrdiff_t>(i < 2 ? 0 : i - 2),
                                 raw.begin() + static_cast<std::ptrdiff_t>(std::min(n, i + 3)));
        std::ranges::sort(near);
        const std::size_t m = near.size() / 2;
        speed[i] = near.size() % 2 == 1 ? near[m] : (near[m - 1] + near[m]) / 2.0;
    }
    // And from the places, over 0.8 s about each
    constexpr double kReach = 0.8 / 2.0;
    std::vector<double> driven(n);
    std::size_t low = 0;
    std::size_t high = 0;
    for (std::size_t i = 0; i < n; i++) {
        while (low < i && t[i] - t[low] > kReach)
            low++;
        while (high < n - 1 && t[high] - t[i] < kReach)
            high++;
        const double dt = t[high] - t[low];
        driven[i] = dt > 0.0 ? (path[high] - path[low]) / dt : 0.0;
    }
    return js::max(rankedGain(t, speed, 1.0), rankedGain(t, driven, 1.5));
}

std::string_view lapProblem(std::span<const double> data, const LapCheck& check) {
    // m, and km/h
    constexpr double kGap = 150.0;
    constexpr double kOpenStart = 80.0;
    constexpr double kFastest = 375.0;
    const std::size_t n = data.size() / kLapStride;
    if (n < 2)
        return "Recording has too few samples";
    const std::span<const double> last = data.subspan((n - 1) * kLapStride, kLapStride);
    const double gap =
        js::hypot(last[kLapX] - data[kLapX], last[kLapY] - data[kLapY], last[kLapZ] - data[kLapZ]);
    if (!check.open && gap > kGap)
        return "The lap does not end where it started";
    if (check.open && data[kLapSpeed] > kOpenStart)
        return "A point-to-point run must begin from a standing start";

    double path = 0.0;
    double bySpeed = 0.0;
    double furthest = 0.0;
    for (std::size_t i = 0; i < n; i++) {
        const double* now = &data[i * kLapStride];
        furthest = js::max(furthest, now[kLapPlace]);
        if (i == 0)
            continue;
        const double* before = now - kLapStride;
        path += stepLength(data, i);
        bySpeed += ((now[kLapSpeed] + before[kLapSpeed]) / 2.0 / 3.6) * (now[kLapTime] - before[kLapTime]);
    }
    if (std::abs(path - bySpeed) > 0.03 * path + 50.0)
        return "Recorded speeds do not match the distance driven";
    // The line driven isn't as long as the circuit's middle
    if (std::abs(path - furthest) > 0.06 * path + 100.0)
        return "Distance driven does not match the lap length";
    const double seconds = last[kLapTime] - data[kLapTime];
    if (seconds <= 0.0 || (path / seconds) * 3.6 > kFastest)
        return "The lap is faster than any car can drive it";
    const auto* most = std::ranges::find(kMostGain, check.vehicle, &MostGain::vehicle);
    if (most != std::end(kMostGain) && sustainedGain(data) > most->most)
        return "The car gains speed faster than it can";
    return {};
}

} // namespace lcd
