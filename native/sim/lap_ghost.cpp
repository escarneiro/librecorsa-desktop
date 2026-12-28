#include "sim/lap_ghost.hpp"

#include "core/jsmath.hpp"
#include "sim/track.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace lcd {

namespace {

// Nearer than this to the player's car the ghost is gone, and so much farther off it is whole (m)
constexpr double kHidden = 4.0;
constexpr double kFades = 8.0;

/// Places round the lap at which it is laid on the circuit's line
constexpr std::size_t kFitPoints = 96;
/// A lap that doesn't say which version it is of is moved when more than this share of it is so far from the
/// middle of the road (m)
constexpr double kOffRoadShare = 0.25;
constexpr double kOffRoad = 15.0;
/// About how many of its samples are looked at for that
constexpr std::size_t kLookedAt = 64;
/// As long as the circuit, give or take this share
constexpr double kSameLength = 0.01;
// Too little to be worth moving
constexpr double kLeastTurn = 0.2 * std::numbers::pi / 180.0;
constexpr double kLeastScale = 0.002;
constexpr double kLeastWay = 0.5;

/// Each sample's time is judged by those so long before and after it (s)
constexpr double kRetimeAround = 0.5;
/// Farther off than this it isn't the time that is wrong (s)
constexpr double kMostRetimed = 0.06;
/// Slower than this it can't be told (m/s)
constexpr double kLeastRetimeSpeed = 5.0;
/// Between two samples at least (s)
constexpr double kLeastStep = 1e-6;
/// A lap may begin so long before its first sample (s)
constexpr double kBeforeFirst = 0.25;

/// Of a lap's numbers: `b` is `f` of the way from `a`
Quaternion mixed(const Quaternion& a, Quaternion b, double f) {
    if (a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0.0)
        b = {-b.x, -b.y, -b.z, -b.w};
    const double x = a.x + (b.x - a.x) * f;
    const double y = a.y + (b.y - a.y) * f;
    const double z = a.z + (b.z - a.z) * f;
    const double w = a.w + (b.w - a.w) * f;
    const double length = js::hypot(x, y, z, w);
    if (!(length > 1e-12))
        return a;
    return {x / length, y / length, z / length, w / length};
}

Quaternion turnOf(const std::vector<double>& data, std::size_t row) {
    const double* at = &data[row * kLapStride];
    return {at[kLapQx], at[kLapQy], at[kLapQz], at[kLapQw]};
}

void setTurn(std::vector<double>& data, std::size_t row, const Quaternion& q) {
    double* at = &data[row * kLapStride];
    at[kLapQx] = q.x;
    at[kLapQy] = q.y;
    at[kLapQz] = q.z;
    at[kLapQw] = q.w;
}

/// Where the lap was at each of `kFitPoints` shares of its length
std::vector<FitPoint> pathOf(const LapRecording& lap, double length) {
    std::vector<FitPoint> out;
    const std::size_t n = lap.samples();
    std::size_t j = 0;
    for (std::size_t k = 0; k < kFitPoints; k++) {
        const double target = static_cast<double>(k) / double{kFitPoints} * length;
        while (j + 1 < n && lap.at(j + 1, kLapPlace) < target)
            j++;
        const std::size_t next = std::min(j + 1, n - 1);
        const double span = lap.at(next, kLapPlace) - lap.at(j, kLapPlace);
        const double f = span > 0.0 ? clamp((target - lap.at(j, kLapPlace)) / span, 0.0, 1.0) : 0.0;
        const auto between = [&](LapField field) {
            return lap.at(j, field) + (lap.at(next, field) - lap.at(j, field)) * f;
        };
        out.push_back({between(kLapX), between(kLapZ)});
    }
    return out;
}

bool nearlyNothing(const GroundTransform& t) {
    return std::abs(t.turn) < kLeastTurn && std::abs(t.scale - 1.0) < kLeastScale &&
           js::hypot(t.to.x - t.from.x, t.to.z - t.from.z) < kLeastWay;
}

} // namespace

double ghostFade(double metres) {
    const double x = clamp((metres - kHidden) / kFades, 0.0, 1.0);
    return x * x * (3.0 - 2.0 * x);
}

FitPoint GroundTransform::operator()(const FitPoint& p) const {
    const double c = js::cos(turn);
    const double s = js::sin(turn);
    const double x = (p.x - from.x) * scale;
    const double z = (p.z - from.z) * scale;
    return {to.x + c * x - s * z, to.z + s * x + c * z};
}

GroundTransform fitGround(std::span<const FitPoint> a, std::span<const FitPoint> b) {
    const std::size_t n = std::min(a.size(), b.size());
    GroundTransform out;
    for (std::size_t i = 0; i < n; i++) {
        out.from.x += a[i].x;
        out.from.z += a[i].z;
        out.to.x += b[i].x;
        out.to.z += b[i].z;
    }
    const auto count = static_cast<double>(n);
    out.from = {out.from.x / count, out.from.z / count};
    out.to = {out.to.x / count, out.to.z / count};
    double along = 0.0;
    double across = 0.0;
    double sizeA = 0.0;
    double sizeB = 0.0;
    for (std::size_t i = 0; i < n; i++) {
        const double x1 = a[i].x - out.from.x;
        const double z1 = a[i].z - out.from.z;
        const double x2 = b[i].x - out.to.x;
        const double z2 = b[i].z - out.to.z;
        along += x1 * x2 + z1 * z2;
        across += x1 * z2 - z1 * x2;
        sizeA += x1 * x1 + z1 * z1;
        sizeB += x2 * x2 + z2 * z2;
    }
    out.turn = js::atan2(across, along);
    out.scale = sizeA > 0.0 ? std::sqrt(sizeB / sizeA) : 1.0;
    return out;
}

double offRoadShare(const LapRecording& lap, const Track& track) {
    const std::size_t n = lap.samples();
    if (n == 0)
        return 0.0;
    const std::size_t step = std::max<std::size_t>(1, n / kLookedAt);
    double off = 0.0;
    double seen = 0.0;
    for (std::size_t i = 0; i < n; i += step) {
        const Track::Projection at = track.project(lap.at(i, kLapX), lap.at(i, kLapZ), lap.at(i, kLapPlace));
        if (std::abs(at.lateral) > kOffRoad)
            off++;
        seen++;
    }
    return off / seen;
}

AlignedLap alignedTo(LapRecording lap, const Track& track) {
    std::string key = trackGeometryKey(track);
    const std::size_t n = lap.samples();
    if (lap.geometry == key || (lap.geometry.empty() && offRoadShare(lap, track) < kOffRoadShare) ||
        n < kFitPoints / 2)
        return {std::move(lap), false};
    const double length = track.length();
    // A lap that doesn't say how long its circuit was ends a few metres before the line
    const double last = lap.at(n - 1, kLapPlace);
    const double old =
        lap.trackLength.value_or(std::abs(last - length) < kSameLength * length ? length : last);
    std::vector<FitPoint> line;
    for (std::size_t k = 0; k < kFitPoints; k++) {
        const Vector3 at =
            track.sampleAt(static_cast<double>(k) / double{kFitPoints} * length).racingLinePosition;
        line.push_back({at.x, at.z});
    }
    const GroundTransform move = fitGround(pathOf(lap, old), line);
    lap.geometry = std::move(key);
    lap.trackLength = length;
    if (nearlyNothing(move))
        return {std::move(lap), false};
    // The fit turns x towards z, and a turn about the upright axis z towards x
    const Quaternion turn = aroundAxis({0.0, 1.0, 0.0}, -move.turn);
    const double stretched = old > 0.0 ? length / old : 1.0;
    for (std::size_t i = 0; i < n; i++) {
        double* row = &lap.data[i * kLapStride];
        const FitPoint at = move({row[kLapX], row[kLapZ]});
        row[kLapPlace] *= stretched;
        row[kLapX] = at.x;
        row[kLapZ] = at.z;
        setTurn(lap.data, i, turn * turnOf(lap.data, i));
    }
    return {std::move(lap), true};
}

std::vector<double> steadied(const LapRecording& lap) {
    std::vector<double> out = lap.data;
    const std::size_t n = lap.samples();
    if (n < 3)
        return out;
    // How far the car came by its places, less how far by its speeds
    std::vector<double> strays(n, 0.0);
    double byPlaces = 0.0;
    double bySpeeds = 0.0;
    for (std::size_t i = 1; i < n; i++) {
        const auto change = [&](LapField field) { return lap.at(i, field) - lap.at(i - 1, field); };
        byPlaces += js::hypot(change(kLapX), change(kLapY), change(kLapZ));
        bySpeeds += (lap.at(i - 1, kLapSpeed) + lap.at(i, kLapSpeed)) / 2.0 / 3.6 * change(kLapTime);
        strays[i] = byPlaces - bySpeeds;
    }
    // When each pose was. The middle of those around it takes out what the two drift apart
    const auto around = static_cast<std::size_t>(js::max(1.0, js::round(kRetimeAround * lap.sampleHz)));
    std::vector<double> when(n);
    std::vector<double> window;
    for (std::size_t i = 0; i < n; i++) {
        when[i] = lap.at(i, kLapTime);
        const double speed = lap.at(i, kLapSpeed) / 3.6;
        if (!(speed >= kLeastRetimeSpeed))
            continue;
        const std::size_t span = std::min({around, i, n - 1 - i});
        window.assign(strays.begin() + static_cast<std::ptrdiff_t>(i - span),
                      strays.begin() + static_cast<std::ptrdiff_t>(i + span + 1));
        const auto middle = window.begin() + static_cast<std::ptrdiff_t>(window.size() / 2);
        std::ranges::nth_element(window, middle);
        const double ahead = (strays[i] - *middle) / speed;
        if (std::abs(ahead) <= kMostRetimed)
            when[i] += ahead;
    }
    for (std::size_t i = 1; i < n; i++)
        if (!(when[i] > when[i - 1]))
            when[i] = when[i - 1] + kLeastStep;
    std::size_t j = 0;
    for (std::size_t i = 0; i < n; i++) {
        const double time = lap.at(i, kLapTime);
        while (j + 2 < n && when[j + 1] < time)
            j++;
        const double f = js::min(1.0, js::max(0.0, (time - when[j]) / (when[j + 1] - when[j])));
        for (const LapField field : {kLapX, kLapY, kLapZ})
            out[i * kLapStride + field] = lap.at(j, field) + (lap.at(j + 1, field) - lap.at(j, field)) * f;
        setTurn(out, i, mixed(turnOf(lap.data, j), turnOf(lap.data, j + 1), f));
    }
    return out;
}

GhostPlayer::GhostPlayer(LapRecording lap) : lap_(std::move(lap)), played_(steadied(lap_)) {}

GhostPlayer::Moment GhostPlayer::sample(std::size_t i) const {
    const double* at = &played_[i * kLapStride];
    return {at[kLapTime],       at[kLapPlace], {at[kLapX], at[kLapY], at[kLapZ]},
            turnOf(played_, i), at[kLapSpeed], at[kLapThrottle],
            at[kLapBrake],      at[kLapSteer], at[kLapGear]};
}

std::optional<GhostPlayer::Moment> GhostPlayer::at(double seconds) const {
    const std::size_t n = lap_.samples();
    if (n < 2 || std::isnan(seconds))
        return std::nullopt;
    const double time = js::min(js::max(seconds, 0.0), lap_.time / 1000.0);
    const auto timeAt = [&](std::size_t i) { return played_[i * kLapStride + kLapTime]; };
    if (time < timeAt(0) - kBeforeFirst)
        return std::nullopt;
    if (time <= timeAt(0))
        return sample(0);
    if (time >= timeAt(n - 1))
        return sample(n - 1);
    std::size_t low = 0;
    std::size_t high = n - 1;
    while (high - low > 1) {
        const std::size_t middle = (low + high) / 2;
        (timeAt(middle) <= time ? low : high) = middle;
    }
    const Moment a = sample(low);
    const Moment b = sample(high);
    const double span = b.time - a.time;
    const double f = span > 0.0 ? (time - a.time) / span : 0.0;
    const auto mix = [f](double x, double y) { return x + (y - x) * f; };
    return Moment{
        mix(a.time, b.time),
        mix(a.s, b.s),
        {mix(a.position.x, b.position.x), mix(a.position.y, b.position.y), mix(a.position.z, b.position.z)},
        mixed(a.orientation, b.orientation, f),
        mix(a.kmh, b.kmh),
        mix(a.throttle, b.throttle),
        mix(a.brake, b.brake),
        mix(a.steering, b.steering),
        a.gear};
}

} // namespace lcd
