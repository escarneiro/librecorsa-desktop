#include "sim/tyre_wear.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lcd {

namespace {

constexpr double kTurn = 2.0 * std::numbers::pi;

/// A cliff starts after this loss of grip, with at least as much still to come, where the grip falls this
/// many times as fast as before
constexpr double kCliffLoss = 0.03;
constexpr double kCliffRate = 3.0;
constexpr double kWithoutCliff = 0.7;
/// With this much of its best grip lost, a tyre is worn out with or without a cliff
constexpr double kMostLoss = 0.2;

/// Of a fully dirty tread, per metre
double dirtPerMetre(Surface surface) {
    switch (surface) {
    case Surface::Grass:
        return 0.009;
    case Surface::Gravel:
        return 0.0135;
    case Surface::Runoff:
        return 0.003;
    default:
        return 0.0;
    }
}

/// Where the grip starts to fall off a cliff
double cliffOf(const CurvePoints& points) {
    CurvePoint best;
    for (std::size_t i = 0; i + 1 < points.size(); i++) {
        const CurvePoint here = points[i];
        const CurvePoint next = points[i + 1];
        if (here.y >= best.y) {
            best = here;
            continue;
        }
        const double lost = 1.0 - here.y / best.y;
        const double left = (here.y - points.back().y) / best.y;
        const double rate = (here.y - next.y) / best.y / (next.x - here.x);
        if (lost >= kCliffLoss && left >= kCliffLoss && rate >= (kCliffRate * lost) / (here.x - best.x))
            return here.x;
    }
    return kWithoutCliff;
}

/// Where it has first fallen by `loss` from the best before; 1 if never
double wornBy(const CurvePoints& points, double loss) {
    double best = 0.0;
    for (std::size_t i = 0; i < points.size(); i++) {
        const CurvePoint here = points[i];
        const double least = best * (1.0 - loss);
        if (i > 0 && here.y < least) {
            const CurvePoint before = points[i - 1];
            return before.x + ((before.y - least) / js::max(1e-9, before.y - here.y)) * (here.x - before.x);
        }
        best = js::max(best, here.y);
    }
    return 1.0;
}

/// Metres of radius per wear beyond the least worn part's, and the most of it
constexpr double kLossPerWear = 0.05;
constexpr double kLargestLoss = 0.0028;

/// The wear at a place round the tread counted in parts, between the middles of two
double wearAt(std::span<const float> wear, double place) {
    const double parts = static_cast<double>(wear.size());
    const double wrapped = std::fmod(std::fmod(place, parts) + parts, parts);
    if (std::isnan(wrapped))
        return wrapped;
    const auto before = static_cast<std::size_t>(std::floor(wrapped));
    const double from = static_cast<double>(wear[before]);
    const double to = static_cast<double>(wear[(before + 1) % wear.size()]);
    return from + (to - from) * (wrapped - std::floor(wrapped));
}

} // namespace

double wornGrip(double wear) {
    const double worn = js::min(1.0, js::max(0.0, wear));
    return 1.0 - 0.06 * worn - 0.5 * js::pow(js::max(0.0, worn - 0.5), 2.0);
}

double wearCliff(const CurvePoints* curve) {
    CurvePoints points;
    if (curve != nullptr && curve->size() > 1) {
        const double end = curve->back().x;
        for (const CurvePoint& p : *curve)
            points.push_back({p.x / end, p.y / 100.0});
    } else {
        for (int i = 0; i <= 100; i++)
            points.push_back({i / 100.0, wornGrip(i / 100.0)});
    }
    return js::min(cliffOf(points), wornBy(points, kMostLoss));
}

double treadDirt(double dirt, Surface surface, double speed, double step, double marbles) {
    const double v = std::abs(speed);
    const double before = std::isfinite(dirt) ? dirt : 0.0;
    const double metres = v * step;
    const double perMetre = dirtPerMetre(surface);
    if (perMetre > 0.0)
        return js::min(1.0, before + perMetre * metres);
    // Loose rubber keeps some on
    const double settled = 0.6 * clamp(std::isfinite(marbles) ? marbles : 0.0, 0.0, 1.0);
    if (before < settled)
        return js::min(settled, before + (0.02 + (v / 35.0) * 0.25) * settled * step);
    return js::max(settled, before - (1.0 / 350.0) * metres);
}

RadiusLoss radiusLoss(const FlatSpot& spot, double radius, double patchHalfLength) {
    if (spot.severity <= kLeastFlatSpot || spot.wear.empty())
        return {};
    const auto [least, most] = std::ranges::minmax(spot.wear);
    const double leastWear = static_cast<double>(least);
    if (static_cast<double>(most) - leastWear <= 1e-6)
        return {};

    const double parts = static_cast<double>(spot.wear.size());
    const double turned = std::fmod(std::fmod(spot.rotation / kTurn, 1.0) + 1.0, 1.0);
    const double place = turned * parts - 0.5;
    // A longer patch bridges a short flat spot more
    const double partLength = (kTurn * js::max(0.2, radius)) / parts;
    const double reach =
        js::max(0.18, js::min(0.75, (patchHalfLength > 0.01 ? patchHalfLength : 0.06) / partLength));
    const auto over = [&](double at) { return js::max(0.0, wearAt(spot.wear, at) - leastWear); };
    const double middle = over(place);
    const double before = over(place - reach);
    const double after = over(place + reach);

    const double loss = (0.5 * middle + 0.25 * (before + after)) * kLossPerWear;
    if (!(loss < kLargestLoss))
        return {.size = kLargestLoss, .rate = 0.0};
    const double perPart = (after - before) / (2.0 * reach);
    return {.size = loss, .rate = perPart * kLossPerWear * (parts / kTurn) * spot.spin};
}

double flatSpotShake(const FlatSpot& spot, double load) {
    if (spot.severity <= kLeastFlatSpot || spot.wear.empty())
        return 0.0;
    const auto flattest = std::ranges::max_element(spot.wear) - spot.wear.begin();
    const double at = ((static_cast<double>(flattest) + 0.5) / static_cast<double>(spot.wear.size())) * 2.0 *
                      std::numbers::pi;
    const double speed = std::abs(spot.spin) * 0.36;
    const double strength = speed <= 2.0 || load <= 1.0
                                ? 0.0
                                : spot.severity * (load / 3500.0) * js::min(1.0, speed / 35.0) * 16.0;
    return strength * js::cos(spot.rotation - at);
}

} // namespace lcd
