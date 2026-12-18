#include "sim/track.hpp"

#include "core/quaternion.hpp"
#include "sim/lap_ring.hpp"
#include "sim/speed_plan.hpp"

#include <algorithm>
#include <limits>
#include <utility>

// Ported from the web's src/lib/track-data.ts. The sums are in its order, as the last bits depend on it.
namespace lcd {

namespace {

/// From this many samples asked for, long circuits get more, to keep them this close
constexpr std::size_t kGameSamples = 1200;
constexpr double kMaxSpacing = 5.0;

/// A smooth curve (Catmull-Rom) through four values in a row, between the second and the third
struct Cubic {
    explicit Cubic(double t) {
        const double t2 = t * t;
        const double t3 = t2 * t;
        before = 0.5 * (-t3 + 2.0 * t2 - t);
        first = 0.5 * (3.0 * t3 - 5.0 * t2 + 2.0);
        second = 0.5 * (-3.0 * t3 + 4.0 * t2 + t);
        after = 0.5 * (t3 - t2);
    }
    double operator()(double a, double b, double c, double d) const {
        return before * a + first * b + second * c + after * d;
    }
    double before, first, second, after;
};

/// A heading on the level plane
struct Heading {
    Heading(const Vector3& from, const Vector3& to) : x(to.x - from.x), z(to.z - from.z) {
        const double size = std::sqrt(x * x + z * z);
        const double scale = 1.0 / (size == 0.0 ? 1.0 : size);
        x *= scale;
        z *= scale;
    }
    double x, z;
};

/// How sharply a line bends at `here`, from a point before and one after it: 1/m, + to the right
double bend(const Vector3& before, const Vector3& here, const Vector3& after) {
    const Heading in(before, here);
    const Heading out(here, after);
    const double cross = in.x * out.z - in.z * out.x;
    const double dot = clamp(in.x * out.x + in.z * out.z, -1.0, 1.0);
    const double angle = js::atan2(cross, dot);
    const double chord = js::max(1.0, js::hypot(after.x - before.x, after.z - before.z));
    return angle / (0.5 * chord);
}

bool inDrsZone(const std::vector<DrsZone>& zones, double t) {
    const double share = wrap(t, 1.0);
    return std::any_of(zones.begin(), zones.end(), [share](const DrsZone& zone) {
        if (zone.start <= zone.end)
            return share >= zone.start && share <= zone.end;
        return share >= zone.start || share <= zone.end;
    });
}

// The road's height across it. A column is one of `kProfileOffsets`, counted outwards from the centre on a
// side (-1 is left, +1 right).

constexpr int kCentre = static_cast<int>(kProfileOffsets.size()) / 2;
/// A column counts as road once the edge is past it, and comes in over this many metres as the road widens
constexpr double kColumnRamp = 0.5;

std::size_t column(int side, int m) {
    return static_cast<std::size_t>(kCentre + side * m);
}

double columnOffset(int side, int m) {
    return std::abs(kProfileOffsets[column(side, m)]);
}

double betweenColumns(const HeightProfile& heights, double lateral) {
    for (std::size_t k = 0; k + 1 < kProfileOffsets.size(); k++) {
        const double a = kProfileOffsets[k];
        const double b = kProfileOffsets[k + 1];
        if (lateral >= a && lateral <= b)
            return heights[k] + ((heights[k + 1] - heights[k]) * (lateral - a)) / (b - a);
    }
    return heights[kCentre];
}

/// The line through columns `a` and `b`, `x` metres out
double columnLine(const HeightProfile& heights, int side, int a, int b, double x) {
    const double height = heights[column(side, a)];
    const double offset = columnOffset(side, a);
    return height + ((heights[column(side, b)] - height) * (x - offset)) / (columnOffset(side, b) - offset);
}

/// The road itself. `last` is the outermost column that its edge is past.
double onRoad(const HeightProfile& heights, int side, int last, double halfWidth, double x) {
    if (last <= 1)
        return columnLine(heights, side, 0, 1, x);
    if (x <= columnOffset(side, last - 1))
        return betweenColumns(heights, side * x);
    const double w = js::min(1.0, (halfWidth - columnOffset(side, last)) / kColumnRamp);
    return (1.0 - w) * columnLine(heights, side, last - 2, last - 1, x) +
           w * columnLine(heights, side, last - 1, last, x);
}

/// Past the edge: from its height to column `m`'s, then on through the columns after it
double besideRoad(const HeightProfile& heights, int side, int m, double edge, double halfWidth,
                  double lateral) {
    const double x = std::abs(lateral);
    if (m > kCentre || x >= columnOffset(side, m))
        return betweenColumns(heights, lateral);
    return edge + ((heights[column(side, m)] - edge) * (x - halfWidth)) / (columnOffset(side, m) - halfWidth);
}

} // namespace

double roadHeight(const TrackSample& sample, double lateral) {
    const HeightProfile& heights = sample.heights;
    constexpr const auto& offsets = kProfileOffsets;
    constexpr std::size_t n = offsets.size();
    if (lateral <= offsets[0]) {
        const double slope = (heights[1] - heights[0]) / (offsets[1] - offsets[0]);
        return heights[0] + slope * (lateral - offsets[0]);
    }
    if (lateral >= offsets[n - 1]) {
        const double slope = (heights[n - 1] - heights[n - 2]) / (offsets[n - 1] - offsets[n - 2]);
        return heights[n - 1] + slope * (lateral - offsets[n - 1]);
    }

    const double halfWidth = sample.width / 2.0;
    const int side = lateral > 0.0 ? 1 : -1;
    int last = 0;
    while (last < kCentre && columnOffset(side, last + 1) < halfWidth)
        last++;
    if (std::abs(lateral) <= halfWidth)
        return onRoad(heights, side, last, halfWidth, std::abs(lateral));
    if (last >= kCentre)
        return betweenColumns(heights, lateral);
    // The columns past the edge hold the ground there, which may be a bank or a ditch, so the road keeps its
    // own slope out to its edge and only then eases to them
    const double edge = onRoad(heights, side, last, halfWidth, halfWidth);
    const double u = js::min(1.0, (columnOffset(side, last + 1) - halfWidth) / kColumnRamp);
    const double next = besideRoad(heights, side, last + 1, edge, halfWidth, lateral);
    if (u >= 1.0 || last + 2 > kCentre)
        return next;
    return u * next + (1.0 - u) * besideRoad(heights, side, last + 2, edge, halfWidth, lateral);
}

Track::Track(TrackData data, std::size_t samples) : data_(std::move(data)) {
    if (samples >= kGameSamples)
        samples = std::max(samples, static_cast<std::size_t>(std::ceil(data_.length / kMaxSpacing)));
    spacing_ = data_.length / static_cast<double>(samples);
    samples_.resize(samples);
    knots_.resize(samples);
    resample();
    smoothHeights();
    straightenStart();
    shape();
    planSpeeds();
    fitCurve();
}

/// Evenly spaced samples from the file's. The racing lines are still metres here.
void Track::resample() {
    const std::vector<TrackDataSample>& from = data_.samples;
    const std::size_t count = from.size();
    const bool hasRoadLine = std::any_of(
        from.begin(), from.end(), [](const TrackDataSample& r) { return r.racingLineRoad.has_value(); });
    std::size_t at = 0;
    for (std::size_t i = 0; i < samples_.size(); i++) {
        const double s = static_cast<double>(i) * spacing_;
        while (at + 1 < count && from[at + 1].s <= s)
            at++;
        const TrackDataSample& before = from[around(at, -1, count)];
        const TrackDataSample& a = from[at];
        const TrackDataSample& b = from[around(at, 1, count)];
        const TrackDataSample& after = from[around(at, 2, count)];
        const double end = at + 1 < count ? b.s : data_.length;
        const double t = clamp((s - a.s) / js::max(0.001, end - a.s), 0.0, 1.0);
        const Cubic cubic(t);
        const auto smooth = [&](auto&& value) {
            return cubic(value(before), value(a), value(b), value(after));
        };
        const auto straight = [&](auto&& value) { return mix(value(a), value(b), t); };
        using From = TrackDataSample;

        TrackSample& out = samples_[i];
        out.index = i;
        out.s = s;
        out.t = static_cast<double>(i) / static_cast<double>(samples_.size());
        out.position = {smooth([](const From& r) { return r.position.x; }),
                        smooth([](const From& r) { return r.position.y; }),
                        smooth([](const From& r) { return r.position.z; })};
        out.width = straight([](const From& r) { return r.width; });
        out.banking = straight([](const From& r) { return r.banking; });
        out.grip = straight([](const From& r) { return r.grip; });

        const bool profiles = before.heights && a.heights && b.heights && after.heights;
        for (std::size_t k = 0; k < kProfileOffsets.size(); k++)
            out.heights[k] =
                profiles ? cubic((*before.heights)[k], (*a.heights)[k], (*b.heights)[k], (*after.heights)[k])
                         : out.position.y - js::sin(out.banking) * kProfileOffsets[k];

        // Cars without a line of their own take the next faster cars'
        const auto gt3 = [](const From& r) { return r.racingLineGt3.value_or(r.racingLine); };
        out.racingLine = smooth([](const From& r) { return r.racingLine; });
        out.racingLineGt3 = smooth(gt3);
        if (hasRoadLine)
            out.racingLineRoad = smooth([&](const From& r) { return r.racingLineRoad.value_or(gt3(r)); });

        out.runoff = {straight([](const From& r) { return r.runoff.left; }),
                      straight([](const From& r) { return r.runoff.right; })};
        out.gravel = {straight([](const From& r) { return r.gravel.left; }),
                      straight([](const From& r) { return r.gravel.right; })};
        out.wall = {straight([](const From& r) { return r.wall.left; }),
                    straight([](const From& r) { return r.wall.right; })};
        out.kerb = (t < 0.5 ? a : b).kerb;

        const TrackDataSample& near = dataNear(s);
        out.sector = near.sector;
        out.turn = near.turn;
        out.drsZone = inDrsZone(data_.drsZones, out.t);
    }
}

/// Takes out the last millimetres of noise that the heights have from the road's triangles
void Track::smoothHeights() {
    const std::vector<TrackSample> from = samples_;
    const auto smooth = [](double a, double b, double c) { return 0.25 * a + 0.5 * b + 0.25 * c; };
    for (std::size_t i = 0; i < samples_.size(); i++) {
        const TrackSample& before = from[around(i, -1, from.size())];
        const TrackSample& after = from[around(i, 1, from.size())];
        samples_[i].position.y = smooth(before.position.y, from[i].position.y, after.position.y);
        for (std::size_t k = 0; k < kProfileOffsets.size(); k++)
            samples_[i].heights[k] = smooth(before.heights[k], from[i].heights[k], after.heights[k]);
    }
}

/// Puts the start straight (15 to 195 m) on an exact line, where it is one already but for noise, so that a
/// car accelerating along it isn't nudged sideways
void Track::straightenStart() {
    const auto first = static_cast<std::size_t>(js::round(15.0 / spacing_));
    const auto last = static_cast<std::size_t>(js::round(195.0 / spacing_));
    const Vector3 start = samples_[first].position;
    const Vector3 end = samples_[last].position;
    const double dirX = end.x - start.x;
    const double dirZ = end.z - start.z;
    const double size = js::hypot(dirX, dirZ);
    const double ux = dirX / (size == 0.0 ? 1.0 : size);
    const double uz = dirZ / (size == 0.0 ? 1.0 : size);
    double furthest = 0.0;
    for (std::size_t i = first; i <= last; i++) {
        const double dx = samples_[i].position.x - start.x;
        const double dz = samples_[i].position.z - start.z;
        furthest = js::max(furthest, std::abs(dx * uz - dz * ux));
    }
    if (!(furthest < 0.05))
        return;

    for (TrackSample& sample : samples_) {
        if (sample.s > 230.0)
            break;
        const double blend = sample.s < 15.0     ? smoothStep(sample.s, 0.0, 15.0)
                             : sample.s <= 195.0 ? 1.0
                                                 : 1.0 - smoothStep(sample.s, 195.0, 230.0);
        Vector3& at = sample.position;
        const double along = (at.x - start.x) * ux + (at.z - start.z) * uz;
        at.x = mix(at.x, start.x + along * ux, blend);
        at.z = mix(at.z, start.z + along * uz, blend);
    }
}

/// Directions, slopes and curvatures, from the neighbours' positions
void Track::shape() {
    const std::size_t n = samples_.size();
    const auto near = [&](std::size_t i, int by) -> const TrackSample& { return samples_[around(i, by, n)]; };
    for (std::size_t i = 0; i < n; i++) {
        TrackSample& sample = samples_[i];
        const Vector3& a = near(i, -2).position;
        const Vector3& b = near(i, 2).position;
        const double tx = b.x - a.x;
        const double tz = b.z - a.z;
        const double hypot = js::hypot(tx, tz);
        const double size = hypot == 0.0 ? 1.0 : hypot;
        const double off = sample.racingLine;
        sample.racingLinePosition = {sample.position.x + (-tz / size) * off,
                                     sample.position.y - js::tan(sample.banking) * off,
                                     sample.position.z + (tx / size) * off};
    }

    for (std::size_t i = 0; i < n; i++) {
        TrackSample& sample = samples_[i];
        const Vector3& here = sample.position;
        const Vector3& before = near(i, -2).position;
        const Vector3& after = near(i, 2).position;

        const Vector3 along = after - before;
        sample.slopeSin = clamp(along.y / js::max(0.01, lcd::length(along)), -0.28, 0.28);
        sample.tangent = normalized(along);
        const Vector3 right = normalized(Vector3{-sample.tangent.z, 0.0, sample.tangent.x});
        const Vector3 up = normalized(cross(right, sample.tangent));
        sample.normal = normalized(rotated(up, aroundAxis(sample.tangent, sample.banking)));
        sample.binormal = normalized(cross(sample.tangent, sample.normal));

        const double line =
            bend(near(i, -4).racingLinePosition, sample.racingLinePosition, near(i, 4).racingLinePosition);
        const double centre = bend(near(i, -4).position, here, near(i, 4).position);
        sample.curvature =
            std::abs(centre) > std::abs(line) ? 0.55 * centre + 0.45 * line : 0.35 * centre + 0.65 * line;

        const double slopeIn = (here.y - before.y) / js::max(0.5, distance(before, here));
        const double slopeOut = (after.y - here.y) / js::max(0.5, distance(here, after));
        sample.verticalCurvature = (slopeOut - slopeIn) / (2.0 * spacing_);
    }

    for (TrackSample& sample : samples_) {
        const double unit = sample.width * kLineWidthShare;
        sample.racingLine /= unit;
        sample.racingLineGt3 /= unit;
        if (sample.racingLineRoad)
            *sample.racingLineRoad /= unit;
    }
}

void Track::planSpeeds() {
    const SpeedPlan plan = lcd::planSpeeds(samples_, formula1Model(), RacingLine::F1);
    for (std::size_t i = 0; i < samples_.size(); i++) {
        samples_[i].plannedSpeed = plan.speed[i] * 3.6;
        samples_[i].brakingLimit = plan.brakingLimit[i] * 3.6;
        samples_[i].brakingZone = brakingZone(plan.speed, i);
    }
}

/// The curve through the samples on the level plane: cubic pieces whose slope and bend agree where they meet.
/// With anything rougher, a wheel would feel a small kick at each sample.
void Track::fitCurve() {
    const std::size_t n = samples_.size();
    struct Pull {
        double x, z;
    };
    std::vector<Pull> pulls(n);
    for (std::size_t i = 0; i < n; i++) {
        const Vector3& after = samples_[around(i, 1, n)].position;
        const Vector3& before = samples_[around(i, -1, n)].position;
        pulls[i] = {3.0 * (after.x - before.x), 3.0 * (after.z - before.z)};
        knots_[i] = {
            samples_[i].position.x, samples_[i].position.z, pulls[i].x / 6.0, pulls[i].z / 6.0, 0.0, 0.0};
    }
    // Slopes with before + 4 * here + after = pull at every knot, closed in on step by step (Gauss-Seidel)
    for (int pass = 0; pass < 60; pass++) {
        for (std::size_t i = 0; i < n; i++) {
            const Knot& before = knots_[around(i, -1, n)];
            const Knot& after = knots_[around(i, 1, n)];
            knots_[i].slopeX = (pulls[i].x - before.slopeX - after.slopeX) / 4.0;
            knots_[i].slopeZ = (pulls[i].z - before.slopeZ - after.slopeZ) / 4.0;
        }
    }
    for (Knot& knot : knots_) {
        const double hypot = js::hypot(knot.slopeX, knot.slopeZ);
        const double size = hypot == 0.0 ? 1.0 : hypot;
        knot.tangentX = knot.slopeX / size;
        knot.tangentZ = knot.slopeZ / size;
    }
}

Track::Between Track::between(double s) const {
    const std::size_t n = samples_.size();
    // A car whose state is broken may ask for a place that isn't a number
    const double wrapped = std::isfinite(s) ? wrap(s, data_.length) : 0.0;
    const double exact = (wrapped / data_.length) * static_cast<double>(n);
    const double whole = std::floor(exact);
    const std::size_t first = static_cast<std::size_t>(whole) % n;
    return {first, around(first, 1, n), exact - whole, wrapped};
}

double Track::curvatureAt(double s) const {
    const Between at = between(s);
    const double a = samples_[at.first].curvature;
    return a + (samples_[at.second].curvature - a) * at.alpha;
}

double Track::brakingLimitAt(double s) const {
    const Between at = between(s);
    const double a = samples_[at.first].brakingLimit;
    return a + (samples_[at.second].brakingLimit - a) * at.alpha;
}

TrackSample Track::sampleAt(double s) const {
    const Between at = between(s);
    const std::size_t n = samples_.size();
    const TrackSample& a = samples_[at.first];
    const TrackSample& b = samples_[at.second];
    const TrackSample& before = samples_[around(at.first, -1, n)];
    const TrackSample& after = samples_[around(at.second, 1, n)];
    const double t = at.alpha;
    const Cubic cubic(t);
    const auto straight = [t](double from, double to) { return from + (to - from) * t; };

    // What isn't blended is the first sample's
    TrackSample out = a;
    out.s = at.s;
    out.t = at.s / data_.length;
    for (std::size_t k = 0; k < out.heights.size(); k++)
        out.heights[k] = cubic(before.heights[k], a.heights[k], b.heights[k], after.heights[k]);
    const CurvePoint curve = curveAt(at.first, t);
    out.position = {curve.x, cubic(before.position.y, a.position.y, b.position.y, after.position.y), curve.z};
    out.racingLinePosition = lerp(a.racingLinePosition, b.racingLinePosition, t);
    out.tangent = normalized(lerp(a.tangent, b.tangent, t));
    out.normal = normalized(lerp(a.normal, b.normal, t));
    out.binormal = normalized(lerp(a.binormal, b.binormal, t));
    out.banking = straight(a.banking, b.banking);
    out.width = straight(a.width, b.width);
    out.curvature = straight(a.curvature, b.curvature);
    out.verticalCurvature = straight(a.verticalCurvature, b.verticalCurvature);
    out.slopeSin = straight(a.slopeSin, b.slopeSin);
    out.racingLine = straight(a.racingLine, b.racingLine);
    out.racingLineGt3 = straight(a.racingLineGt3, b.racingLineGt3);
    if (a.racingLineRoad && b.racingLineRoad)
        out.racingLineRoad = straight(*a.racingLineRoad, *b.racingLineRoad);
    out.plannedSpeed = straight(a.plannedSpeed, b.plannedSpeed);
    out.brakingLimit = straight(a.brakingLimit, b.brakingLimit);
    out.grip = straight(a.grip, b.grip);
    return out;
}

Track::CurvePoint Track::curveAt(std::size_t segment, double t) const {
    const Knot& a = knots_[segment];
    const Knot& b = knots_[around(segment, 1, knots_.size())];
    const double t2 = t * t;
    const double t3 = t2 * t;
    const auto blend = [&](double p0, double m0, double p1, double m1) {
        struct {
            double value, first, second;
        } out{};
        out.value = (2.0 * t3 - 3.0 * t2 + 1.0) * p0 + (t3 - 2.0 * t2 + t) * m0 +
                    (-2.0 * t3 + 3.0 * t2) * p1 + (t3 - t2) * m1;
        out.first = (6.0 * t2 - 6.0 * t) * p0 + (3.0 * t2 - 4.0 * t + 1.0) * m0 + (-6.0 * t2 + 6.0 * t) * p1 +
                    (3.0 * t2 - 2.0 * t) * m1;
        out.second =
            (12.0 * t - 6.0) * p0 + (6.0 * t - 4.0) * m0 + (-12.0 * t + 6.0) * p1 + (6.0 * t - 2.0) * m1;
        return out;
    };
    const auto x = blend(a.x, a.slopeX, b.x, b.slopeX);
    const auto z = blend(a.z, a.slopeZ, b.z, b.slopeZ);
    return {x.value, z.value, x.first, z.first, x.second, z.second};
}

/// Where the point is straight beside the curve of this segment. `t` is outside 0 to 1 when that is past its
/// ends.
Track::Location Track::solveSegment(double x, double z, std::size_t segment) const {
    const Knot& k0 = knots_[segment];
    const Knot& k1 = knots_[around(segment, 1, knots_.size())];
    // A first guess from the straight line between the samples, with the road's direction turning evenly: c +
    // bt + at^2
    const double dx = k1.x - k0.x;
    const double dz = k1.z - k0.z;
    const double rx = x - k0.x;
    const double rz = z - k0.z;
    const double ex = k1.tangentX - k0.tangentX;
    const double ez = k1.tangentZ - k0.tangentZ;
    const double c = rx * k0.tangentX + rz * k0.tangentZ;
    const double b = rx * ex + rz * ez - (dx * k0.tangentX + dz * k0.tangentZ);
    const double a = -(dx * ex + dz * ez);
    double t = std::abs(b) > 1e-9 ? -c / b : 0.0;
    for (int k = 0; k < 3; k++) {
        const double slope = b + 2.0 * a * t;
        if (std::abs(slope) < 1e-9)
            break;
        t -= (c + b * t + a * t * t) / slope;
    }
    // Then Newton's method on the curve itself
    CurvePoint at = curveAt(segment, t);
    for (int k = 0; k < 4; k++) {
        const double px = x - at.x;
        const double pz = z - at.z;
        const double f = px * at.dx + pz * at.dz;
        const double slope = -(at.dx * at.dx + at.dz * at.dz) + px * at.ddx + pz * at.ddz;
        if (std::abs(slope) < 1e-9)
            break;
        double step = f / slope;
        if (step < -0.5)
            step = -0.5;
        else if (step > 0.5)
            step = 0.5;
        t -= step;
        at = curveAt(segment, t);
        if (std::abs(step) < 1e-7)
            break;
    }
    const double hypot = js::hypot(at.dx, at.dz);
    const double lateral = ((x - at.x) * -at.dz + (z - at.z) * at.dx) / (hypot == 0.0 ? 1.0 : hypot);
    return {segment, t, 0.0, lateral};
}

Track::Location Track::locate(double x, double z, std::optional<double> hint) const {
    const std::size_t n = knots_.size();
    std::size_t nearest = 0;
    double nearestSquared = std::numeric_limits<double>::infinity();
    const auto consider = [&](std::size_t i) {
        const double dx = x - knots_[i].x;
        const double dz = z - knots_[i].z;
        const double squared = dx * dx + dz * dz;
        if (squared < nearestSquared) {
            nearestSquared = squared;
            nearest = i;
        }
    };
    if (hint && std::isfinite(*hint)) {
        const double share = wrap(*hint, data_.length) / data_.length;
        const std::size_t centre = static_cast<std::size_t>(std::floor(share * static_cast<double>(n))) % n;
        for (int by = -40; by <= 40; by++)
            consider(around(centre, by, n));
    }
    // Over 35 m away the hint was wrong
    if (nearestSquared > 1225.0) {
        nearestSquared = std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < n; i++)
            consider(i);
    }

    // It is beside a segment that touches the nearest sample, but for points far off the road in tight bends
    std::optional<Location> found;
    std::size_t closest = nearest;
    double closestMiss = std::numeric_limits<double>::infinity();
    for (const int by : {-1, 0, -2, 1}) {
        const Location tried = solveSegment(x, z, around(nearest, by, n));
        if (tried.t >= 0.0 && tried.t <= 1.0) {
            if (!found || std::abs(tried.lateral) < std::abs(found->lateral))
                found = tried;
        } else {
            const double miss = tried.t < 0.0 ? -tried.t : tried.t - 1.0;
            if (miss < closestMiss) {
                closestMiss = miss;
                closest = tried.segment;
            }
        }
        if (found && by == 0)
            break;
    }
    if (!found) {
        found = solveSegment(x, z, closest);
        found->t = std::isfinite(found->t) ? std::clamp(found->t, 0.0, 1.0) : 0.0;
    }
    found->s = wrap((static_cast<double>(found->segment) + found->t) * spacing_, data_.length);
    return *found;
}

Track::Projection Track::project(double x, double z, std::optional<double> hint) const {
    const Location at = locate(x, z, hint);
    Projection out;
    out.sample = sampleAt(at.s);
    out.s = at.s;
    // `binormal` tilts with the road, so it covers less than its length on the level
    const double level = js::hypot(out.sample.binormal.x, out.sample.binormal.z);
    out.lateral = at.lateral / (level == 0.0 ? 1.0 : std::max(level, 0.85));
    out.distanceSquared = at.lateral * at.lateral;
    return out;
}

const TrackDataSample& Track::dataNear(double s) const {
    const double n = static_cast<double>(data_.samples.size());
    const double spacing = data_.length / n;
    return data_.samples[static_cast<std::size_t>(wrap(js::round(s / spacing), n))];
}

std::string Track::placeName(const TrackSample& sample) const {
    // As in the web version, the last of several turns with one number
    const auto turn = std::find_if(data_.turns.rbegin(), data_.turns.rend(),
                                   [&](const Turn& t) { return t.number == sample.turn; });
    if (turn != data_.turns.rend())
        return turn->name;
    return sample.sector == 1 ? "Start / Finish Straight" : "Sector " + std::to_string(sample.sector);
}

const std::string& Track::zone(const TrackSample& sample) const {
    return dataNear(static_cast<double>(sample.index) * spacing_).zone;
}

} // namespace lcd
