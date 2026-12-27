#include "sim/pit_lane.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace lcd {

namespace {

/// The lane counts from this far past the road edge (m)
constexpr double kOffRoad = 2.0;
/// Shorter than this off the road is no pit lane (m)
constexpr double kShortestLane = 100.0;
/// The lane is resampled to this spacing before it is measured (m)
constexpr double kStep = 2.0;
/// A lane rejoins the road where it is no more than this past its edge, up to this far past where it first met it (m)
constexpr double kExitMergePast = 0.5;
constexpr double kExitAlongMax = 120.0;
/// The stretch of lane past where it leaves the road that says which side a car turns off to (m)
constexpr double kEntrySide = 60.0;
/// The speed limit's zone starts this far into the lane and ends this far before its end (m), without data
constexpr double kLimitInset = 15.0;
constexpr double kLimitKmhDefault = 60.0;
/// Boxes laid out along the lane when the data has none: spacing and offset to the garage side (m)
constexpr double kBoxSpacing = 9.0;
constexpr double kBoxOffset = 3.2;
/// Lap metres per lane metre the projection may run at and still be the lane's lap position
constexpr double kMinRate = 0.2;
constexpr double kMaxRate = 3.0;
/// Clear lane kept between the zone's ends and the first and last boxes (m)
constexpr double kBoxMargin = 30.0;
/// A car in the lane stays in it out to this far past its furthest box (m)
constexpr double kStayPastBox = 6.0;
/// A car off the road counts as in the lane this far either side of where it leaves and rejoins the road (m)
constexpr double kEndSlack = 25.0;
/// A car joins the lane this far past the road's edge (m, its centre), and leaves it this far inside
constexpr double kJoinOffRoad = 0.5;
constexpr double kStayOffRoad = -1.0;
/// On the exit road, past the limit's end, it stays in the lane this near its line (m), on the road too
constexpr double kExitRoadKeep = 3.0;
/// A car joins the lane in its first metres past where it leaves the road, or on to the limit's start
constexpr double kEntryRegion = 90.0;
/// It is along the lap up to this far past the leave point then (m), or this far past the limit's start
constexpr double kEntryAfter = 150.0;
constexpr double kEntryPastLine = 60.0;

/// The last point at or before `m` along the lane
std::size_t indexAt(const std::vector<double>& cum, double m) {
    std::size_t lo = 0;
    std::size_t hi = cum.size() - 1;
    if (m <= cum[0])
        return 0;
    if (m >= cum[hi])
        return hi;
    while (hi - lo > 1) {
        const std::size_t mid = (lo + hi) >> 1;
        if (cum[mid] <= m)
            lo = mid;
        else
            hi = mid;
    }
    return lo;
}

double wrapPos(double s, double length) {
    return length > 0 ? std::fmod(std::fmod(s, length) + length, length) : s;
}

double wrapHalf(double d, double length) {
    const double w = wrapPos(d, length);
    return w > length / 2 ? w - length : w;
}

struct LanePlace {
    double laneM = 0.0;
    double offset = 0.0;
    double distance = 0.0;
};

/// The nearest point of the lane's polyline between points `lo` and `hi`
LanePlace projectPolyline(const PitLane& lane, double x, double z, std::size_t lo, std::size_t hi) {
    double best = std::numeric_limits<double>::infinity();
    LanePlace out;
    for (std::size_t i = lo; i < std::min(hi, lane.px.size() - 1); i++) {
        const double ax = lane.px[i];
        const double az = lane.pz[i];
        const double abx = lane.px[i + 1] - ax;
        const double abz = lane.pz[i + 1] - az;
        const double l2 = abx * abx + abz * abz;
        if (l2 < 1e-9)
            continue;
        const double u = js::max(0.0, js::min(1.0, ((x - ax) * abx + (z - az) * abz) / l2));
        const double dx = x - (ax + abx * u);
        const double dz = z - (az + abz * u);
        const double d2 = dx * dx + dz * dz;
        if (d2 < best) {
            best = d2;
            const double l = std::sqrt(l2);
            out.laneM = lane.cum[i] + u * l;
            // Right of the lane's way (tx, tz) is (-tz, tx)
            out.offset = (dx * -abz + dz * abx) / l;
        }
    }
    out.distance = std::sqrt(best);
    return out;
}

/// Boxes along the limit's zone, off to the garage side, when the data has none
std::vector<PitBox> layOutBoxes(const PitLane& lane, double from, double to, int side, std::optional<double> pitBoxes) {
    const double a = from + kBoxMargin;
    const double b = to - kBoxMargin;
    const double span = js::max(0.0, b - a);
    const double want = js::max(10.0, js::min(40.0, js::round(pitBoxes.value_or(20.0))));
    const double count = js::max(1.0, js::min(want, std::floor(span / kBoxSpacing) + 1));
    const double step = count > 1 ? span / (count - 1) : 0.0;
    const double first = count > 1 ? a : (a + b) / 2;
    std::vector<PitBox> out;
    const std::size_t n = lane.px.size();
    for (double k = 0; k < count; k++) {
        const double m = first + step * k;
        const std::size_t i = std::min(n - 2, indexAt(lane.cum, m));
        const std::size_t j = i + 1;
        double length = lane.cum[j] - lane.cum[i];
        if (!(length != 0.0))
            length = 1.0;
        const double t = (m - lane.cum[i]) / length;
        const double tx = (lane.px[j] - lane.px[i]) / length;
        const double tz = (lane.pz[j] - lane.pz[i]) / length;
        // The garages lie away from the track, right of the lane being (-tz, tx)
        const double off = kBoxOffset * side;
        out.push_back({static_cast<std::size_t>(k), lane.px[i] + (lane.px[j] - lane.px[i]) * t + -tz * off,
                       lane.py[i] + (lane.py[j] - lane.py[i]) * t, lane.pz[i] + (lane.pz[j] - lane.pz[i]) * t + tx * off,
                       js::atan2(tx, tz), m, off});
    }
    return out;
}

} // namespace

std::optional<PitLane> PitLane::build(const PitLaneData& data, const Track& track, std::optional<double> pitBoxes) {
    if (data.none || track.data().pointToPoint)
        return std::nullopt;
    const std::vector<std::vector<double>>& raw = data.centreline;
    if (raw.size() < 6)
        return std::nullopt;
    const double lapLength = track.length();
    // Resampled to `kStep`, so the test for being off the road and the projections are even along the lane
    PitLane lane;
    lane.px.push_back(raw[0][0]);
    lane.py.push_back(raw[0][1]);
    lane.pz.push_back(raw[0][2]);
    for (std::size_t i = 1; i < raw.size(); i++) {
        const std::vector<double>& a = raw[i - 1];
        const std::vector<double>& b = raw[i];
        const double d = js::hypot(b[0] - a[0], b[2] - a[2]);
        if (d < 1e-6)
            continue;
        const double k = js::max(1.0, std::ceil(d / kStep));
        for (double j = 1; j <= k; j++) {
            const double t = j / k;
            lane.px.push_back(a[0] + (b[0] - a[0]) * t);
            lane.py.push_back(a[1] + (b[1] - a[1]) * t);
            lane.pz.push_back(a[2] + (b[2] - a[2]) * t);
        }
    }
    const std::size_t n = lane.px.size();
    if (n < 6)
        return std::nullopt;
    lane.cum.assign(n, 0.0);
    for (std::size_t i = 1; i < n; i++)
        lane.cum[i] = lane.cum[i - 1] + js::hypot(lane.px[i] - lane.px[i - 1], lane.pz[i] - lane.pz[i - 1]);
    const std::vector<double>& cum = lane.cum;
    // Each point against the lap: its place, and how far past the road's edge it is
    std::vector<double> projS(n);
    std::vector<double> past(n);
    std::vector<double> lat(n);
    std::optional<double> hint = data.entryS;
    for (std::size_t i = 0; i < n; i++) {
        const Track::Projection p = track.project(lane.px[i], lane.pz[i], hint);
        projS[i] = p.s;
        lat[i] = p.lateral;
        past[i] = std::abs(p.lateral) - p.sample.width / 2;
        hint = p.s;
    }
    double leaveM = 0.0;
    double rejoinM = 0.0;
    if (data.version == 2.0 && data.leaveM && data.rejoinM) {
        leaveM = js::max(0.0, *data.leaveM);
        rejoinM = js::min(cum[n - 1], *data.rejoinM);
    } else {
        // The longest run of points past the edge
        std::optional<std::size_t> bestA;
        std::size_t bestB = 0;
        std::optional<std::size_t> a;
        for (std::size_t i = 0; i <= n; i++) {
            const bool off = i < n && past[i] > kOffRoad;
            if (off && !a)
                a = i;
            if (!off && a) {
                if (!bestA || cum[i - 1] - cum[*a] > cum[bestB] - cum[*bestA]) {
                    bestA = *a;
                    bestB = i - 1;
                }
                a.reset();
            }
        }
        if (!bestA)
            return std::nullopt;
        leaveM = cum[*bestA];
        rejoinM = cum[bestB];
    }
    // A lane that runs on beside the road's edge past where it first meets it rejoins where it is on the road
    {
        const std::size_t from = indexAt(cum, rejoinM);
        const std::size_t most = indexAt(cum, js::min(cum[n - 1], rejoinM + kExitAlongMax));
        const double sideThere = js::sign(lat[from]);
        std::size_t i = from;
        while (i < most && past[i + 1] > kExitMergePast && js::sign(lat[i + 1]) == sideThere)
            i++;
        if (i > from)
            rejoinM = cum[i];
    }
    if (rejoinM - leaveM < kShortestLane)
        return std::nullopt;
    // It goes the way the lap does: it rejoins further round than it leaves, by less than half a lap
    const std::size_t iLeave = indexAt(cum, leaveM);
    const std::size_t iRejoin = indexAt(cum, rejoinM);
    const double ahead = wrapPos(projS[iRejoin] - projS[iLeave], lapLength);
    if (ahead <= 0 || ahead > lapLength * 0.5)
        return std::nullopt;
    // Lap position along the lane: the projections, unwrapped from the leave point and never going back
    std::vector<double>& lapS = lane.lapS_;
    lapS.assign(n, 0.0);
    double prev = projS[iLeave];
    for (std::size_t i = iLeave; i < n; i++) {
        double s = projS[i];
        while (s < prev - lapLength * 0.5)
            s += lapLength;
        while (s > prev + lapLength * 0.5)
            s -= lapLength;
        if (s < prev)
            s = prev;
        lapS[i] = s;
        prev = s;
    }
    prev = projS[iLeave];
    for (std::size_t i = iLeave; i-- > 0;) {
        double s = projS[i];
        while (s < prev - lapLength * 0.5)
            s += lapLength;
        while (s > prev + lapLength * 0.5)
            s -= lapLength;
        if (s > prev)
            s = prev;
        lapS[i] = s;
        prev = s;
    }
    // Where the projection stalls or leaps, the lap position runs evenly between the good points either side
    std::vector<bool> good(n, false);
    for (std::size_t i = iLeave; i <= iRejoin; i++) {
        const std::size_t j = std::min(n - 1, i + 1);
        const double dl = cum[j] - cum[i];
        const double ds = lapS[j] - lapS[i];
        const bool own = std::abs(wrapHalf(projS[i] - lapS[i], lapLength)) < 0.5;
        good[i] = own && (j == i || (ds >= kMinRate * dl && ds <= kMaxRate * dl));
    }
    good[iLeave] = true;
    good[iRejoin] = true;
    std::size_t last = iLeave;
    for (std::size_t i = iLeave + 1; i <= iRejoin; i++) {
        if (!good[i])
            continue;
        if (i - last > 1)
            for (std::size_t k = last + 1; k < i; k++) {
                const double t = (cum[k] - cum[last]) / js::max(1e-6, cum[i] - cum[last]);
                lapS[k] = lapS[last] + (lapS[i] - lapS[last]) * t;
            }
        last = i;
    }
    // The side it lies: where most of its points off the road are
    double sideSum = 0.0;
    for (std::size_t i = iLeave; i <= iRejoin; i++)
        sideSum += js::sign(lat[i]);
    lane.side = sideSum >= 0 ? 1 : -1;
    // The side a car turns off to: where its first stretch lies, the points further off the road counting more
    double entrySum = 0.0;
    for (std::size_t i = iLeave; i <= iRejoin && cum[i] - leaveM <= kEntrySide; i++)
        entrySum += js::sign(lat[i]) * js::max(0.0, past[i]);
    lane.entrySide = entrySum > 0 ? 1 : entrySum < 0 ? -1 : lane.side;
    const bool second = data.version == 2.0;
    lane.limitStartM = second && data.limitStartM ? js::max(leaveM, *data.limitStartM) : leaveM + kLimitInset;
    lane.limitEndM = second && data.limitEndM ? js::min(rejoinM, *data.limitEndM) : rejoinM - kLimitInset;
    lane.limitKmh = data.limitKmh && *data.limitKmh >= 30 && *data.limitKmh <= 120 ? *data.limitKmh : kLimitKmhDefault;
    lane.length = cum[n - 1];
    lane.leaveM = leaveM;
    lane.rejoinM = rejoinM;
    if (data.listsBoxes) {
        for (const std::vector<double>& b : data.boxes) {
            const LanePlace at = projectPolyline(lane, b[0], b[2], 0, n - 1);
            if (at.laneM < lane.limitStartM || at.laneM > lane.limitEndM)
                continue;
            lane.boxes.push_back({0, b[0], b[1], b[2], b[3], at.laneM, at.offset});
        }
        std::ranges::stable_sort(lane.boxes, {}, &PitBox::laneM);
    }
    if (lane.boxes.size() < 4)
        lane.boxes = layOutBoxes(lane, lane.limitStartM, lane.limitEndM, lane.side, pitBoxes);
    for (std::size_t i = 0; i < lane.boxes.size(); i++)
        lane.boxes[i].index = i;
    lane.realBoxes = data.listsBoxes && lane.boxes.size() >= 4;
    lane.trackLength_ = lapLength;
    double furthest = 0.0;
    for (const PitBox& box : lane.boxes)
        furthest = js::max(furthest, std::abs(box.offset));
    lane.corridor = js::max(5.0, furthest + 2.5);
    lane.stayCorridor = js::max(lane.corridor, furthest + kStayPastBox);
    lane.leaveTrackS = lane.trackSAt(leaveM);
    lane.rejoinTrackS = lane.trackSAt(rejoinM);
    lane.joinEndM_ = js::min(rejoinM, js::max(leaveM + kEntryRegion, lane.limitStartM));
    const double toLine = lane.joinEndM_ > leaveM + kEntryRegion
                              ? wrapPos(lane.trackSAt(lane.joinEndM_) - lane.leaveTrackS, lapLength)
                              : 0.0;
    lane.entryAfter_ = js::max(kEntryAfter, toLine + kEntryPastLine);
    return lane;
}

std::optional<WallFilter> pitLaneWallFilter(const PitLane& lane) {
    // Clear half-widths (m): round the entry and exit mouths, along the whole lane, round each box's centre
    constexpr double kMouthClear = 2.5;
    constexpr double kCorridorClear = 2.0;
    constexpr double kBoxClear = 1.6;
    // Before the leave point and after the rejoin point, and into the lane from them, the mouths (m)
    constexpr double kMouthOutside = 35.0;
    constexpr double kMouthSpan = 45.0;
    const std::size_t n = lane.px.size();
    if (n < 2)
        return std::nullopt;
    const double startM = js::max(0.0, lane.leaveM - kMouthOutside);
    const double endM = js::min(lane.cum[n - 1], lane.rejoinM + kMouthOutside);
    struct Point {
        double x, z, m;
    };
    std::vector<Point> points;
    double minX = std::numeric_limits<double>::infinity();
    double minZ = minX;
    double maxX = -minX;
    double maxZ = -minX;
    for (std::size_t i = 0; i < n; i++) {
        const double m = lane.cum[i];
        if (m < startM - 2 || m > endM + 2)
            continue;
        const double x = lane.px[i];
        const double z = lane.pz[i];
        points.push_back({x, z, m});
        if (x < minX)
            minX = x;
        if (x > maxX)
            maxX = x;
        if (z < minZ)
            minZ = z;
        if (z > maxZ)
            maxZ = z;
    }
    if (points.size() < 2)
        return std::nullopt;
    // Each box's place, and the lane's beside it
    std::vector<std::array<double, 4>> boxes;
    for (const PitBox& box : lane.boxes) {
        const PitLanePoint at = lane.pointAt(box.laneM);
        boxes.push_back({box.x, box.z, at.x, at.z});
        if (box.x < minX)
            minX = box.x;
        if (box.x > maxX)
            maxX = box.x;
        if (box.z < minZ)
            minZ = box.z;
        if (box.z > maxZ)
            maxZ = box.z;
    }
    const double pad = js::max(kMouthClear, kBoxClear) + 1;
    minX -= pad;
    maxX += pad;
    minZ -= pad;
    maxZ += pad;
    const auto cross = [](double ux, double uz, double vx, double vz) { return ux * vz - uz * vx; };
    const auto crosses = [cross](double ax, double az, double bx, double bz, double cx, double cz, double dx,
                                 double dz) {
        const double rx = bx - ax;
        const double rz = bz - az;
        const double sx = dx - cx;
        const double sz = dz - cz;
        const double den = cross(rx, rz, sx, sz);
        if (std::abs(den) < 1e-9)
            return false;
        const double qx = cx - ax;
        const double qz = cz - az;
        const double t = cross(qx, qz, sx, sz) / den;
        const double u = cross(qx, qz, rx, rz) / den;
        return t >= 0 && t <= 1 && u >= 0 && u <= 1;
    };
    const auto distanceSquared = [](double qx, double qz, double ax, double az, double bx, double bz) {
        const double dx = bx - ax;
        const double dz = bz - az;
        const double l2 = dx * dx + dz * dz;
        const double t = l2 > 0 ? js::max(0.0, js::min(1.0, ((qx - ax) * dx + (qz - az) * dz) / l2)) : 0.0;
        const double ex = ax + t * dx - qx;
        const double ez = az + t * dz - qz;
        return ex * ex + ez * ez;
    };
    const double leaveM = lane.leaveM;
    const double rejoinM = lane.rejoinM;
    return [=](double ax, double az, double bx, double bz) {
        if (js::max(ax, bx) < minX || js::min(ax, bx) > maxX || js::max(az, bz) < minZ || js::min(az, bz) > maxZ)
            return false;
        for (std::size_t i = 0; i < points.size(); i++) {
            const double m = points[i].m;
            const bool inMouth = (m >= startM && m <= leaveM + kMouthSpan) || (m >= rejoinM - kMouthSpan && m <= endM);
            const double limit = inMouth ? kMouthClear * kMouthClear : kCorridorClear * kCorridorClear;
            if (distanceSquared(points[i].x, points[i].z, ax, az, bx, bz) < limit)
                return true;
            if (i + 1 < points.size() &&
                crosses(points[i].x, points[i].z, points[i + 1].x, points[i + 1].z, ax, az, bx, bz))
                return true;
        }
        for (const auto& [qx, qz, lx, lz] : boxes) {
            if (distanceSquared(qx, qz, ax, az, bx, bz) < kBoxClear * kBoxClear)
                return true;
            if (crosses(lx, lz, qx, qz, ax, az, bx, bz))
                return true;
        }
        return false;
    };
}

double PitLane::trackSAt(double laneM) const {
    const std::size_t i = indexAt(cum, laneM);
    const std::size_t j = std::min(px.size() - 1, i + 1);
    const double span = cum[j] - cum[i];
    const double t = span > 1e-6 ? (laneM - cum[i]) / span : 0.0;
    const double s = lapS_[i] + (lapS_[j] - lapS_[i]) * js::max(0.0, js::min(1.0, t));
    return wrapPos(s, trackLength_);
}

PitLane::Nearest PitLane::nearest(double x, double z, double mostM) const {
    const LanePlace at = projectPolyline(*this, x, z, 0, std::min(px.size() - 1, indexAt(cum, mostM) + 1));
    return {at.laneM, at.offset};
}

double PitLane::entryS(double before) const {
    return wrapPos(leaveTrackS - before, trackLength_);
}

PitLanePoint PitLane::pointAt(double laneM) const {
    const double m = js::max(0.0, js::min(length, laneM));
    const std::size_t i = std::min(px.size() - 2, indexAt(cum, m));
    const std::size_t j = i + 1;
    const double span = cum[j] - cum[i];
    const double t = span > 1e-6 ? (m - cum[i]) / span : 0.0;
    PitLanePoint out{px[i] + (px[j] - px[i]) * t, py[i] + (py[j] - py[i]) * t, pz[i] + (pz[j] - pz[i]) * t, 0.0, 0.0};
    const double dx = px[j] - px[i];
    const double dz = pz[j] - pz[i];
    double d = js::hypot(dx, dz);
    if (!(d != 0.0))
        d = 1.0;
    out.tx = dx / d;
    out.tz = dz / d;
    return out;
}

PitSpot PitLane::spotAt(double laneM, double offset) const {
    return {laneM, offset, trackSAt(laneM), laneM >= limitStartM && laneM <= limitEndM};
}

std::optional<PitSpot> PitLane::locate(double x, double z, double offRoad, bool staying) const {
    const bool onRoad = offRoad < (staying ? kStayOffRoad : kJoinOffRoad);
    if (onRoad && !staying)
        return std::nullopt;
    const std::size_t lo = indexAt(cum, js::max(0.0, leaveM - kEndSlack - 60.0));
    const std::size_t hi = indexAt(cum, js::min(length, rejoinM + kEndSlack + 60.0)) + 1;
    const LanePlace at = projectPolyline(*this, x, z, lo, std::min(px.size() - 1, hi));
    // The exit road may run along the road's edge for long, on it in places, before it merges
    if (onRoad && !(at.laneM > limitEndM && at.laneM <= rejoinM && std::abs(at.offset) <= kExitRoadKeep))
        return std::nullopt;
    const double within = staying ? stayCorridor : corridor;
    if (std::abs(at.offset) > within || at.distance > within)
        return std::nullopt;
    if (at.laneM < leaveM - kEndSlack || at.laneM > rejoinM + kEndSlack)
        return std::nullopt;
    return spotAt(at.laneM, at.offset);
}

bool PitLane::besideLap(double s, double margin) const {
    const double span = wrapPos(rejoinTrackS - leaveTrackS, trackLength_);
    return wrapPos(s - leaveTrackS + margin, trackLength_) <= span + 2 * margin;
}

double PitLane::toEntry(double s) const {
    return wrapHalf(leaveTrackS - s, trackLength_);
}

bool PitLane::nearEntry(double s) const {
    return wrapPos(s - leaveTrackS + 60.0, trackLength_) <= 60.0 + entryAfter_;
}

bool PitLane::turnsIn(const PitSpot& at, double offRoad, double s) const {
    if (at.laneM > joinEndM_ || !nearEntry(s))
        return false;
    // Further down the entry road only once it is nearer the lane's line than the road's edge
    return at.laneM <= leaveM + kEntryRegion || std::abs(at.offset) < offRoad;
}

bool PitLane::onEntryRoad(double x, double z, double s, double lateral) const {
    if (!(side > 0 ? lateral > 0.0 : lateral < 0.0))
        return false;
    const double endM = js::min(joinEndM_, (leaveM + rejoinM) / 2);
    const LanePlace at = projectPolyline(*this, x, z, 0, std::min(px.size() - 1, indexAt(cum, endM) + 1));
    if (at.distance > corridor || at.laneM > endM)
        return false;
    const double from = trackSAt(0.0);
    return wrapPos(s - from + 20.0, trackLength_) <= wrapPos(trackSAt(endM) - from, trackLength_) + 40.0;
}

const std::optional<PitSpot>& PitLaneTracker::update(double x, double z, double offRoad, double s, bool anywhere) {
    const std::optional<PitSpot> at = lane_->locate(x, z, offRoad, spot_.has_value());
    if (spot_ || (at && (anywhere || lane_->turnsIn(*at, offRoad, s))))
        spot_ = at;
    return spot_;
}

} // namespace lcd
