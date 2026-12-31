#include "sim/circuit_stage.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace lcd {

namespace {

constexpr std::size_t kPoints = 360;
/// Hills are drawn so much higher than they are, or they wouldn't show from up there
constexpr double kHeights = 2.5;
/// rad/s
constexpr double kTurns = 0.06;

/// Of the circuit, along one axis
struct Span {
    double low = std::numeric_limits<double>::infinity();
    double high = -std::numeric_limits<double>::infinity();

    void take(double value) {
        low = js::min(low, value);
        high = js::max(high, value);
    }
    double middle() const { return (low + high) / 2.0; }
    double size() const { return high - low; }
};

} // namespace

std::optional<CircuitStage> circuitStage(const Track& track) {
    const std::vector<TrackSample>& samples = track.samples();
    const double lap = track.length();
    if (samples.size() < 8 || !(lap > 0.0))
        return std::nullopt;
    const std::size_t step = std::max<std::size_t>(1, samples.size() / kPoints);
    CircuitStage out;
    Span x;
    Span y;
    Span z;
    for (std::size_t i = 0; i < samples.size(); i += step) {
        const TrackSample& it = samples[i];
        x.take(it.position.x);
        y.take(it.position.y);
        z.take(it.position.z);
        out.points.push_back({it.position, it.s, js::min(1.0, js::max(0.0, it.s / lap)), it.sector});
    }
    if (!std::isfinite(x.size()) || !std::isfinite(y.size()) || !std::isfinite(z.size()))
        return std::nullopt;
    for (CircuitStage::Point& it : out.points)
        it.at = {it.at.x - x.middle(), (it.at.y - y.middle()) * kHeights, it.at.z - z.middle()};
    out.radius = js::max(50.0, js::hypot(x.size(), z.size()) / 2.0);
    out.rise = y.size();
    out.closed = !track.data().pointToPoint;
    for (const Turn& turn : track.data().turns) {
        if (!std::isfinite(turn.s) || turn.number <= 0)
            continue;
        const double s = std::fmod(std::fmod(turn.s, lap) + lap, lap);
        const auto nearest = std::ranges::min_element(
            out.points, {}, [&](const CircuitStage::Point& it) { return std::abs(it.s - s); });
        out.turns.push_back({turn.number, static_cast<std::size_t>(nearest - out.points.begin())});
    }
    return out;
}

std::vector<CircuitStage::Sector> CircuitStage::sectors() const {
    std::vector<Sector> out;
    for (const int sector : {1, 2, 3}) {
        const auto is = [&](const Point& it) { return it.sector == sector; };
        const auto first = std::ranges::find_if(points, is);
        if (first == points.end())
            continue;
        const auto start = static_cast<std::size_t>(first - points.begin());
        const auto last =
            points.size() - 1 -
            static_cast<std::size_t>(std::find_if(points.rbegin(), points.rend(), is) - points.rbegin());
        out.push_back({sector, start, (start + last) / 2});
    }
    return out;
}

double CircuitStage::yaw(double time) const {
    const Vector3& a = points.front().at;
    const Vector3& b = points[std::min<std::size_t>(points.size() - 1, 3)].at;
    return -js::atan2(b.x - a.x, b.z - a.z) + std::numbers::pi / 2.0 + time * kTurns;
}

StagePoint projected(const CircuitStage& stage, const StageView& view, const Vector3& at) {
    const double cosY = js::cos(view.yaw);
    const double sinY = js::sin(view.yaw);
    const double rx = at.x * cosY - at.z * sinY;
    const double rz = at.x * sinY + at.z * cosY;
    const double cosP = js::cos(view.pitch);
    const double sinP = js::sin(view.pitch);
    const double up = at.y * cosP + rz * sinP;
    const double away = -at.y * sinP + rz * cosP;
    const double distance = stage.radius * 3.2;
    const double depth = distance + away;
    const double focal = (js::min(view.width, view.height) * view.fill * distance) / (2.0 * stage.radius);
    return {view.middleX + (focal * rx) / js::max(1.0, depth),
            view.middleY - (focal * up) / js::max(1.0, depth), depth};
}

double wallLight(const Vector3& a, const Vector3& b, double yaw) {
    const double dx = b.x - a.x;
    const double dz = b.z - a.z;
    const double length = js::hypot(dx, dz);
    if (length < 1e-4)
        return 0.5;
    const double cosY = js::cos(yaw);
    const double sinY = js::sin(yaw);
    const double rx = (dx * cosY - dz * sinY) / length;
    const double rz = (dx * sinY + dz * cosY) / length;
    const double facing = std::abs(-rz * -0.48 + rx * -0.88);
    return 0.15 + 0.85 * js::min(1.0, js::max(0.0, facing));
}

} // namespace lcd
