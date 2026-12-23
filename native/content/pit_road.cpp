#include "content/pit_road.hpp"

#include "content/circuit_ground.hpp"
#include "content/circuit_walls.hpp"
#include "content/stored_number.hpp"
#include "content/three_tree.hpp"
#include "core/jsmath.hpp"
#include "core/matrix.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <string>
#include <unordered_set>

namespace lcd {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInfinity = std::numeric_limits<double>::infinity();

bool isNaN(double v) { return v != v; }

// ---- The pit lane's ground (`buildPitLaneGround`)

/// Pit ground past a box's centre, on the box side, and either side of the lane away from the boxes (m)
constexpr double kApronPastBox = 4.0;
constexpr double kSideReach = 5.7;
/// Full width this far past the first and last box, then narrowing over the ramp (m)
constexpr double kApronHold = 6;
constexpr double kApronRamp = 15;
/// Widest lateral spacing of the probe columns (m)
constexpr double kBridgeColumn = 1.5;
/// Ground more than this far under the lane is missing (m)
constexpr double kVoidDrop = 4.0;
/// The search for a drop-off past the pit ground's edge: how far, its step, the narrowest void (m)
constexpr double kEdgeSearch = 12;
constexpr double kEdgeStep = 0.25;
constexpr double kEdgeMinVoid = 1.0;
constexpr double kEdgeProbeUp = 6.0;
/// A drop-off this near the lap's road edge is the circuit's (m)
constexpr double kEdgeRoadClear = 2.0;
/// Edge walls: under the ground, over a car, and each slice's piece along the lane (m)
constexpr double kEdgeWallDown = 0.5;
constexpr double kEdgeWallUp = 1.6;
constexpr double kEdgeWallHalf = 0.6;
/// The lane's direction at a point from this far before it to this far after it (m)
constexpr double kFrameSpan = 5;

/// How far the pit ground reaches each side of the lane at `m` along it (`pitReach`)
std::function<double(double)> pitReach(const std::vector<PitBox>& boxes, int sideSign, double base = kSideReach) {
    struct Own {
        double m, off;
    };
    std::vector<Own> own;
    for (const PitBox& b : boxes)
        if (std::isfinite(b.laneM) && std::isfinite(b.offset) && js::sign(b.offset) == sideSign)
            own.push_back({b.laneM, std::abs(b.offset)});
    std::ranges::stable_sort(own, {}, &Own::m);
    if (own.empty())
        return [base](double) { return base; };
    return [own = std::move(own), base](double m) {
        const Own& first = own.front();
        const Own& last = own.back();
        double off = 0.0;
        if (m <= first.m)
            off = first.off;
        else if (m >= last.m)
            off = last.off;
        else {
            std::size_t i = 0;
            while (i + 1 < own.size() - 1 && own[i + 1].m <= m)
                i++;
            const Own& a = own[i];
            const Own& b = own[i + 1];
            const double t = b.m > a.m ? (m - a.m) / (b.m - a.m) : 0;
            off = a.off + (b.off - a.off) * t;
        }
        const double full = js::max(base, off + kApronPastBox);
        const double outside = js::max(0.0, (m < first.m ? first.m - m : m > last.m ? m - last.m : 0) - kApronHold);
        const double t = js::max(0.0, js::min(1.0, 1 - outside / kApronRamp));
        return base + (full - base) * t;
    };
}

/// The lane's centreline every `step` from `start` to `end`: positions, heights, right normals (`laneFrame`)
struct LaneFrame {
    std::size_t count = 0;
    std::vector<double> ms, cx, cy, cz, rx, rz;
};

LaneFrame laneFrame(const PitLane& lane, double startM, double endM, double stepM) {
    const std::vector<double>& cum = lane.cum;
    const std::size_t n = lane.px.size();
    const double total = cum[n - 1];
    const double count = std::floor((endM - startM) / stepM) + 1;
    const auto at = [&](double m) -> std::array<double, 3> {
        std::size_t lo = 0;
        std::size_t hi = n - 1;
        while (hi - lo > 1) {
            const std::size_t mid = (lo + hi) >> 1;
            if (cum[mid] <= m)
                lo = mid;
            else
                hi = mid;
        }
        const double span = cum[hi] - cum[lo];
        const double t = span > 1e-6 ? js::max(0.0, js::min(1.0, (m - cum[lo]) / span)) : 0;
        return {lane.px[lo] + (lane.px[hi] - lane.px[lo]) * t, lane.py[lo] + (lane.py[hi] - lane.py[lo]) * t,
                lane.pz[lo] + (lane.pz[hi] - lane.pz[lo]) * t};
    };
    LaneFrame f;
    f.count = count > 0 ? static_cast<std::size_t>(count) : 0;
    for (auto* v : {&f.ms, &f.cx, &f.cy, &f.cz, &f.rx, &f.rz})
        v->assign(f.count, 0.0);
    for (std::size_t k = 0; k < f.count; k++) {
        const double m = js::min(endM, startM + static_cast<double>(k) * stepM);
        f.ms[k] = m;
        const auto c = at(m);
        f.cx[k] = c[0];
        f.cy[k] = c[1];
        f.cz[k] = c[2];
        const auto a = at(js::max(0.0, m - kFrameSpan));
        const auto b = at(js::min(total, m + kFrameSpan));
        const double dx = b[0] - a[0];
        const double dz = b[2] - a[2];
        double d = js::hypot(dx, dz);
        if (!(d != 0.0))
            d = 1.0;
        f.rx[k] = -dz / d;
        f.rz[k] = dx / d;
    }
    return f;
}

std::vector<Vector3> asFloats(const std::vector<double>& p) {
    std::vector<Vector3> out;
    out.reserve(p.size() / 3);
    for (std::size_t i = 0; i + 2 < p.size(); i += 3)
        out.push_back({static_cast<float>(p[i]), static_cast<float>(p[i + 1]), static_cast<float>(p[i + 2])});
    return out;
}

/// `ground.query` and the hit's source
struct Probe {
    MeshGround& ground;
    GroundHit hit;
    bool at(double x, double z, double from) { return ground.at({x, z}, from, hit); }
    const std::string& source() const { return ground.layerName(hit.layer); }
};

struct LaneGround {
    std::optional<GroundLayer> bridge;
    std::vector<Vector3> edges;
};

LaneGround pitLaneGround(MeshGround& ground, const PitLane& lane, const Track& track, MeshGround* pitRoad) {
    LaneGround none;
    if (lane.px.size() < 2)
        return none;
    const double totalLen = lane.cum[lane.px.size() - 1];
    const double startM = js::max(0.0, lane.leaveM - 25);
    const double endM = js::min(totalLen, lane.rejoinM + 25);
    constexpr double stepM = 0.5;
    const double slices = std::floor((endM - startM) / stepM) + 1;
    if (slices < 2)
        return none;
    const LaneFrame f = laneFrame(lane, startM, endM, stepM);
    const std::size_t mCount = f.count;
    std::vector<double> reachL(mCount), reachR(mCount);
    const auto reachLeft = pitReach(lane.boxes, -1);
    const auto reachRight = pitReach(lane.boxes, 1);
    double maxL = 0;
    double maxR = 0;
    for (std::size_t k = 0; k < mCount; k++) {
        reachL[k] = reachLeft(f.ms[k]);
        reachR[k] = reachRight(f.ms[k]);
        if (reachL[k] > maxL)
            maxL = reachL[k];
        if (reachR[k] > maxR)
            maxR = reachR[k];
    }
    const double nLd = js::max(1.0, std::ceil(maxL / kBridgeColumn));
    const double nRd = js::max(1.0, std::ceil(maxR / kBridgeColumn));
    const auto nL = static_cast<std::size_t>(nLd);
    const std::size_t cols = nL + 1 + static_cast<std::size_t>(nRd);
    const std::size_t centerCol = nL;
    const auto offAt = [&](std::size_t k, std::size_t j) {
        return j < nL ? (-reachL[k] * (nLd - static_cast<double>(j))) / nLd
                      : (reachR[k] * (static_cast<double>(j) - nLd)) / nRd;
    };

    Probe probe{ground, {}};
    // Pass 1: the ground under the centre
    std::vector<double> centerY(mCount, 0.0);
    std::vector<bool> centerMiss(mCount, false);
    for (std::size_t k = 0; k < mCount; k++) {
        if (probe.at(f.cx[k], f.cz[k], f.cy[k] + 4.0))
            centerY[k] = probe.hit.height;
        else
            centerMiss[k] = true;
    }
    for (std::size_t k = 0; k < mCount; k++) {
        if (!centerMiss[k])
            continue;
        std::ptrdiff_t prev = static_cast<std::ptrdiff_t>(k) - 1;
        while (prev >= 0 && centerMiss[static_cast<std::size_t>(prev)])
            prev--;
        std::size_t next = k + 1;
        while (next < mCount && centerMiss[next])
            next++;
        if (prev >= 0 && next < mCount) {
            const auto p = static_cast<std::size_t>(prev);
            const double u = (f.ms[k] - f.ms[p]) / js::max(1e-6, f.ms[next] - f.ms[p]);
            centerY[k] = centerY[p] + (centerY[next] - centerY[p]) * u;
        } else if (prev >= 0) {
            const auto p = static_cast<std::size_t>(prev);
            centerY[k] = centerY[p] + (f.cy[k] - f.cy[p]);
        } else if (next < mCount) {
            centerY[k] = centerY[next] + (f.cy[k] - f.cy[next]);
        } else {
            centerY[k] = f.cy[k];
        }
    }

    // Pass 2: the ground across every slice; only holes count
    std::vector<double> gridH(mCount * cols, 0.0);
    std::vector<bool> gridMiss(mCount * cols, false);
    std::size_t holeCount = 0;
    for (std::size_t k = 0; k < mCount; k++) {
        const double refY = centerY[k];
        for (std::size_t j = 0; j < cols; j++) {
            const std::size_t idx = k * cols + j;
            const double off = offAt(k, j);
            const double wx = f.cx[k] + f.rx[k] * off;
            const double wz = f.cz[k] + f.rz[k] * off;
            if (probe.at(wx, wz, refY + 2.5) && probe.hit.height >= refY - kVoidDrop) {
                gridH[idx] = probe.hit.height;
            } else {
                gridMiss[idx] = true;
                holeCount++;
            }
        }
    }

    // Pass 3: holes filled walking inward to the centre, blended toward the ground outside
    for (std::size_t k = 0; k < mCount; k++) {
        const std::size_t c = k * cols + centerCol;
        if (gridMiss[c])
            gridH[c] = centerY[k];
    }
    const auto isCleanSource = [&](std::size_t k, std::ptrdiff_t col) {
        const std::size_t i = k * cols + static_cast<std::size_t>(col);
        return static_cast<std::size_t>(col) == centerCol || (!gridMiss[i] && std::abs(gridH[i] - centerY[k]) <= 0.4);
    };
    const auto colsI = static_cast<std::ptrdiff_t>(cols);
    for (std::size_t k = 0; k < mCount; k++) {
        const bool centerGrounded = !gridMiss[k * cols + centerCol];
        for (std::size_t j = 0; j < cols; j++) {
            if (j == centerCol)
                continue;
            const std::size_t idx = k * cols + j;
            if (!gridMiss[idx])
                continue;
            const std::ptrdiff_t step = j > centerCol ? -1 : 1;
            std::ptrdiff_t inward = static_cast<std::ptrdiff_t>(j) + step;
            while (inward != static_cast<std::ptrdiff_t>(centerCol) && !isCleanSource(k, inward))
                inward += step;
            const double yIn = gridH[k * cols + static_cast<std::size_t>(inward)];
            std::ptrdiff_t outward = static_cast<std::ptrdiff_t>(j) - step;
            while (centerGrounded && outward >= 0 && outward < colsI && !isCleanSource(k, outward))
                outward -= step;
            if (centerGrounded && outward >= 0 && outward < colsI) {
                const double yOut = gridH[k * cols + static_cast<std::size_t>(outward)];
                if (std::abs(yOut - yIn) <= 0.25) {
                    const double oj = offAt(k, j);
                    const double oi = offAt(k, static_cast<std::size_t>(inward));
                    const double oo = offAt(k, static_cast<std::size_t>(outward));
                    const double u = std::abs(oj - oi) / js::max(1e-6, std::abs(oo - oi));
                    gridH[idx] = yIn + (yOut - yIn) * js::max(0.0, js::min(1.0, u));
                } else {
                    gridH[idx] = yIn;
                }
            } else {
                gridH[idx] = yIn;
            }
        }
    }

    // Pass 4: up-facing triangles where one of their own corners is missing, unless the pit road is under them
    std::vector<double> bridgePos;
    GroundHit roadHit;
    const auto roadOver = [&](double x, double z, double y) {
        return pitRoad && pitRoad->at({x, z}, y + 1, roadHit) && roadHit.height >= y - 1;
    };
    if (holeCount > 0) {
        for (std::size_t k = 0; k + 1 < mCount; k++) {
            for (std::size_t j = 0; j + 1 < cols; j++) {
                const std::size_t i00 = k * cols + j;
                const std::size_t i01 = i00 + 1;
                const std::size_t i10 = (k + 1) * cols + j;
                const std::size_t i11 = i10 + 1;
                if (!gridMiss[i00] && !gridMiss[i01] && !gridMiss[i10] && !gridMiss[i11])
                    continue;
                const double a0 = offAt(k, j);
                const double a1 = offAt(k, j + 1);
                const double b0 = offAt(k + 1, j);
                const double b1 = offAt(k + 1, j + 1);
                const double aLx = f.cx[k] + f.rx[k] * a0;
                const double aLz = f.cz[k] + f.rz[k] * a0;
                const double aRx = f.cx[k] + f.rx[k] * a1;
                const double aRz = f.cz[k] + f.rz[k] * a1;
                const double bLx = f.cx[k + 1] + f.rx[k + 1] * b0;
                const double bLz = f.cz[k + 1] + f.rz[k + 1] * b0;
                const double bRx = f.cx[k + 1] + f.rx[k + 1] * b1;
                const double bRz = f.cz[k + 1] + f.rz[k + 1] * b1;
                const double y00 = gridH[i00] - (gridMiss[i00] ? 0 : 0.02);
                const double y01 = gridH[i01] - (gridMiss[i01] ? 0 : 0.02);
                const double y10 = gridH[i10] - (gridMiss[i10] ? 0 : 0.02);
                const double y11 = gridH[i11] - (gridMiss[i11] ? 0 : 0.02);
                if ((gridMiss[i00] || gridMiss[i11] || gridMiss[i10]) &&
                    !roadOver((aLx + bRx + bLx) / 3, (aLz + bRz + bLz) / 3, (y00 + y11 + y10) / 3))
                    bridgePos.insert(bridgePos.end(), {aLx, y00, aLz, bRx, y11, bRz, bLx, y10, bLz});
                if ((gridMiss[i00] || gridMiss[i01] || gridMiss[i11]) &&
                    !roadOver((aLx + aRx + bRx) / 3, (aLz + aRz + bRz) / 3, (y00 + y01 + y11) / 3))
                    bridgePos.insert(bridgePos.end(), {aLx, y00, aLz, aRx, y01, aRz, bRx, y11, bRz});
            }
        }
    }

    // Pass 5: the edges, out from each side's outer column to the first drop-off
    std::array<std::vector<double>, 2> wallOff{std::vector<double>(mCount, kNaN), std::vector<double>(mCount, kNaN)};
    std::array<std::vector<double>, 2> wallY{std::vector<double>(mCount, 0.0), std::vector<double>(mCount, 0.0)};
    std::optional<double> hintS;
    const auto nearRoad = [&](double x, double z) {
        const Track::Projection p = track.project(x, z, hintS);
        hintS = p.s;
        return std::abs(p.lateral) - p.sample.width / 2 < kEdgeRoadClear;
    };
    std::size_t edgeCount = 0;
    std::vector<double> seams;
    for (std::size_t k = 0; k < mCount; k++) {
        for (int side = 0; side < 2; side++) {
            const double sign = side == 0 ? -1 : 1;
            const double reach = side == 0 ? reachL[k] : reachR[k];
            const std::size_t outerCol = side == 0 ? 0 : cols - 1;
            const double refY = js::min(centerY[k], gridH[k * cols + outerCol]);
            double lastO = reach;
            double lastY = gridH[k * cols + outerCol];
            double voidFrom = kNaN;
            bool found = false;
            for (double o = reach + kEdgeStep; o <= reach + kEdgeSearch + 1e-6; o += kEdgeStep) {
                const double x = f.cx[k] + f.rx[k] * o * sign;
                const double z = f.cz[k] + f.rz[k] * o * sign;
                bool grounded = probe.at(x, z, refY + kEdgeProbeUp) && probe.hit.height >= refY - kVoidDrop;
                if (!grounded && pitRoad)
                    grounded = pitRoad->at({x, z}, refY + kEdgeProbeUp, probe.hit) && probe.hit.height >= refY - kVoidDrop;
                if (grounded) {
                    if (!isNaN(voidFrom))
                        seams.insert(seams.end(), {static_cast<double>(k), sign * lastO, lastY, sign * o, probe.hit.height});
                    voidFrom = kNaN;
                    lastO = o;
                    lastY = probe.hit.height;
                    continue;
                }
                if (isNaN(voidFrom))
                    voidFrom = o;
                if (o - voidFrom >= kEdgeMinVoid - 1e-6) {
                    found = true;
                    break;
                }
            }
            if (!found)
                continue;
            const double wx = f.cx[k] + f.rx[k] * lastO * sign;
            const double wz = f.cz[k] + f.rz[k] * lastO * sign;
            if (nearRoad(wx, wz))
                continue;
            wallOff[static_cast<std::size_t>(side)][k] = lastO * sign;
            wallY[static_cast<std::size_t>(side)][k] = lastY;
            edgeCount++;
        }
    }
    // Each seam: a strip across it, half a slice's piece either way along the lane, 2 cm under both sides
    for (std::size_t i = 0; i < seams.size(); i += 5) {
        const auto k = static_cast<std::size_t>(seams[i]);
        const double o0 = seams[i + 1];
        const double y0 = seams[i + 2] - 0.02;
        const double o1 = seams[i + 3];
        const double y1 = seams[i + 4] - 0.02;
        const double tx = f.rz[k];
        const double tz = -f.rx[k];
        const double h = kEdgeWallHalf;
        const double ax = f.cx[k] + f.rx[k] * o0;
        const double az = f.cz[k] + f.rz[k] * o0;
        const double bx = f.cx[k] + f.rx[k] * o1;
        const double bz = f.cz[k] + f.rz[k] * o1;
        const std::array<double, 12> quad{ax - tx * h, y0, az - tz * h, bx - tx * h, y1, bz - tz * h,
                                          bx + tx * h, y1, bz + tz * h, ax + tx * h, y0, az + tz * h};
        const bool up = (quad[3] - quad[0]) * (quad[8] - quad[2]) - (quad[5] - quad[2]) * (quad[6] - quad[0]) < 0;
        const std::array<std::size_t, 4> p = up ? std::array<std::size_t, 4>{0, 1, 2, 3} : std::array<std::size_t, 4>{0, 3, 2, 1};
        for (const std::size_t j : {p[0], p[1], p[2], p[0], p[2], p[3]})
            bridgePos.insert(bridgePos.end(), {quad[j * 3], quad[j * 3 + 1], quad[j * 3 + 2]});
    }
    LaneGround out;
    if (!bridgePos.empty()) {
        GroundLayer bridge;
        bridge.name = "Track_Surface_Pitlane_Bridge";
        bridge.corners = asFloats(bridgePos);
        bridge.surface = Surface::PitLane;
        bridge.fallback = true;
        out.bridge = std::move(bridge);
    }
    if (edgeCount > 0) {
        std::vector<double> pos;
        const auto quad = [&](double ax, double az, double ay, double bx, double bz, double by) {
            const double lo = js::min(ay, by) - kEdgeWallDown;
            const double hi = js::max(ay, by) + kEdgeWallUp;
            pos.insert(pos.end(), {ax, lo, az, bx, lo, bz, bx, hi, bz});
            pos.insert(pos.end(), {ax, lo, az, bx, hi, bz, ax, hi, az});
        };
        for (std::size_t side = 0; side < 2; side++) {
            const std::vector<double>& offs = wallOff[side];
            const std::vector<double>& ys = wallY[side];
            for (std::size_t k = 0; k < mCount; k++) {
                const double o = offs[k];
                if (isNaN(o))
                    continue;
                const double x = f.cx[k] + f.rx[k] * o;
                const double z = f.cz[k] + f.rz[k] * o;
                const double tx = f.rz[k];
                const double tz = -f.rx[k];
                quad(x - tx * kEdgeWallHalf, z - tz * kEdgeWallHalf, ys[k], x + tx * kEdgeWallHalf,
                     z + tz * kEdgeWallHalf, ys[k]);
                if (k + 1 < mCount && !isNaN(offs[k + 1]) && std::abs(offs[k + 1] - o) > 0.5)
                    quad(x, z, ys[k], f.cx[k + 1] + f.rx[k + 1] * offs[k + 1], f.cz[k + 1] + f.rz[k + 1] * offs[k + 1],
                         ys[k + 1]);
            }
        }
        out.edges = asFloats(pos);
    }
    return out;
}

// ---- The pit road as drawn (`buildPitRoad`)

constexpr double kRoadSide = 3.0;
constexpr double kRoadEdge = 14.0;
constexpr double kRoadColumn = 0.5;
constexpr double kRoadRow = 1.0;
constexpr double kLapClear = 0.3;
constexpr double kLapReach = 3.0;
constexpr int kSmoothRows = 6;
constexpr double kSmoothSigmaRows = 3;
constexpr int kSmoothCols = 3;
constexpr double kSmoothSigmaCols = 1.5;
constexpr double kSmoothStep = 0.08;
constexpr double kSmoothGrade = 0.12;
constexpr double kAnchorMax = 0.25;
constexpr double kAnchorBlend = 5.0;
constexpr double kAnchorSigma = 1.0;
constexpr double kRoadBelow = 0.8;
constexpr double kRoadAbove = 0.6;
constexpr double kRoadStep = 0.15;
constexpr double kRoadUnder = 0.15;
constexpr double kSlopeStep = 0.1;
constexpr double kSlopeMax = 0.5;
constexpr double kSeam = 4;
constexpr double kSeamRise = 0.05;
constexpr double kSeamRiseMax = 0.25;
constexpr std::size_t kSeamRows = 3;
constexpr double kCellSpan = 0.3;
constexpr double kLift = 0.003;
constexpr double kDrawnCell = 2;

/// A mesh object's triangle corners in the world, as Three.js reads them (`fromBufferAttribute`, `applyMatrix4`)
Vector3 cornerOf(const ThreeTree& tree, const Model& model, std::size_t object, std::uint32_t index) {
    const ThreeObject& o = tree.objects[object];
    const MeshPart& part = model.meshes[*o.mesh].parts[o.part];
    const auto& p = part.vertices[index].position;
    const auto value = [&](std::size_t c) { return storedValue(p[c], part.positionType, part.positionNormalized); };
    return transformed({value(0), value(1), value(2)}, o.world);
}

/// A mesh object's box in the world (`computeBoundingBox`, `Box3.applyMatrix4`)
struct Bounds {
    Vector3 low, high;
};

Bounds boundsOf(const ThreeTree& tree, const Model& model, std::size_t object) {
    const ThreeObject& o = tree.objects[object];
    const MeshPart& part = model.meshes[*o.mesh].parts[o.part];
    Vector3 low{kInfinity, kInfinity, kInfinity};
    Vector3 high{-kInfinity, -kInfinity, -kInfinity};
    for (const Vertex& v : part.vertices) {
        const double x = storedValue(v.position[0], part.positionType, part.positionNormalized);
        const double y = storedValue(v.position[1], part.positionType, part.positionNormalized);
        const double z = storedValue(v.position[2], part.positionType, part.positionNormalized);
        low = {js::min(low.x, x), js::min(low.y, y), js::min(low.z, z)};
        high = {js::max(high.x, x), js::max(high.y, y), js::max(high.z, z)};
    }
    if (part.vertices.empty())
        return {low, high};
    Bounds out{{kInfinity, kInfinity, kInfinity}, {-kInfinity, -kInfinity, -kInfinity}};
    for (int corner = 0; corner < 8; corner++) {
        const Vector3 p =
            transformed({corner & 4 ? high.x : low.x, corner & 2 ? high.y : low.y, corner & 1 ? high.z : low.z}, o.world);
        out.low = {js::min(out.low.x, p.x), js::min(out.low.y, p.y), js::min(out.low.z, p.z)};
        out.high = {js::max(out.high.x, p.x), js::max(out.high.y, p.y), js::max(out.high.z, p.z)};
    }
    return out;
}

/// Each object named `Track_Model`, and each mesh object under it in order: those under two such are met twice
void eachDrawnMesh(const ThreeTree& tree, const std::function<void(std::size_t)>& visit) {
    std::vector<std::size_t> models;
    tree.traverse([&](std::size_t o) {
        if (tree.objects[o].name == "Track_Model")
            models.push_back(o);
    });
    for (const std::size_t m : models)
        tree.traverse(m, [&](std::size_t o) {
            if (tree.objects[o].mesh)
                visit(o);
        });
}

/// The drawn model's up-facing faces near the pit lane, as a lookup of the highest within a window (`drawnPitFaces`)
class DrawnFaces {
public:
    DrawnFaces(const Model& model, const ThreeTree& tree, const std::function<bool(double, double)>& near, double x0,
               double x1, double z0, double z1)
        : x0_(x0), z0_(z0), nx_(js::max(1.0, std::ceil((x1 - x0) / kDrawnCell))),
          nz_(js::max(1.0, std::ceil((z1 - z0) / kDrawnCell))) {
        const auto tagged = [&](std::size_t o, const char* key) {
            for (std::optional<std::size_t> n = o; n && *n != 0; n = tree.objects[*n].parent)
                if (jsTruthy(tree.objects[*n].userData, key))
                    return true;
            return false;
        };
        eachDrawnMesh(tree, [&](std::size_t o) {
            const ThreeObject& object = tree.objects[o];
            if (tagged(o, "decal") || tagged(o, "groove") || tagged(o, "hidden"))
                return;
            const MeshPart& part = model.meshes[*object.mesh].parts[object.part];
            if (part.material && model.materials[*part.material].alphaMode == AlphaMode::Blend)
                return;
            if (const auto mode = object.userData.find("alphaMode"); mode != object.userData.end() && *mode == "BLEND")
                return;
            const Bounds box = boundsOf(tree, model, o);
            if (box.high.x < x0 || box.low.x > x1 || box.high.z < z0 || box.low.z > z1)
                return;
            for (std::size_t i = 0; i + 2 < part.indices.size(); i += 3) {
                const Vector3 a = cornerOf(tree, model, o, part.indices[i]);
                const Vector3 b = cornerOf(tree, model, o, part.indices[i + 1]);
                const Vector3 c = cornerOf(tree, model, o, part.indices[i + 2]);
                const double minX = js::min(js::min(a.x, b.x), c.x);
                const double maxX = js::max(js::max(a.x, b.x), c.x);
                const double minZ = js::min(js::min(a.z, b.z), c.z);
                const double maxZ = js::max(js::max(a.z, b.z), c.z);
                if (maxX < x0 || minX > x1 || maxZ < z0 || minZ > z1)
                    continue;
                if (!near((a.x + b.x + c.x) / 3, (a.z + b.z + c.z) / 3) && !near(a.x, a.z) && !near(b.x, b.z) &&
                    !near(c.x, c.z))
                    continue;
                const double e1x = b.x - a.x;
                const double e1y = b.y - a.y;
                const double e1z = b.z - a.z;
                const double e2x = c.x - a.x;
                const double e2y = c.y - a.y;
                const double e2z = c.z - a.z;
                const double ny = e1z * e2x - e1x * e2z;
                const double len = js::hypot(e1y * e2z - e1z * e2y, ny, e1x * e2y - e1y * e2x);
                if (!(len > 1e-8) || std::abs(ny) < 0.8 * len)
                    continue;
                const auto t = static_cast<std::uint32_t>(tris_.size() / 9);
                for (const Vector3& v : {a, b, c})
                    for (const double value : {v.x, v.y, v.z})
                        tris_.push_back(static_cast<float>(value));
                const double cx0 = js::max(0.0, std::floor((minX - x0) / kDrawnCell));
                const double cx1 = js::min(nx_ - 1, std::floor((maxX - x0) / kDrawnCell));
                const double cz0 = js::max(0.0, std::floor((minZ - z0) / kDrawnCell));
                const double cz1 = js::min(nz_ - 1, std::floor((maxZ - z0) / kDrawnCell));
                for (double zz = cz0; zz <= cz1; zz++)
                    for (double xx = cx0; xx <= cx1; xx++)
                        cells_[zz * nx_ + xx].push_back(t);
            }
        });
    }

    bool empty() const { return tris_.empty(); }

    double operator()(double x, double z, double lo, double hi, double cap = kInfinity) const {
        const double cx = std::floor((x - x0_) / kDrawnCell);
        const double cz = std::floor((z - z0_) / kDrawnCell);
        if (cx < 0 || cz < 0 || cx >= nx_ || cz >= nz_)
            return kNaN;
        const auto list = cells_.find(cz * nx_ + cx);
        if (list == cells_.end())
            return kNaN;
        double best = kNaN;
        double capped = kNaN;
        for (const std::uint32_t t : list->second) {
            const float* T = &tris_[std::size_t{t} * 9];
            const double ax = T[0];
            const double az = T[2];
            const double bx = T[3];
            const double bz = T[5];
            const double qx = T[6];
            const double qz = T[8];
            const double d = (bz - qz) * (ax - qx) + (qx - bx) * (az - qz);
            if (std::abs(d) < 1e-12)
                continue;
            const double l1 = ((bz - qz) * (x - qx) + (qx - bx) * (z - qz)) / d;
            const double l2 = ((qz - az) * (x - qx) + (ax - qx) * (z - qz)) / d;
            const double l3 = 1 - l1 - l2;
            if (l1 < -1e-6 || l2 < -1e-6 || l3 < -1e-6)
                continue;
            const double y = l1 * T[1] + l2 * T[4] + l3 * T[7];
            if (y >= lo && y <= hi && !(y <= best))
                best = y;
            if (y >= lo && y <= hi && y <= cap && !(y <= capped))
                capped = y;
        }
        return capped == capped ? capped : best;
    }

private:
    double x0_, z0_, nx_, nz_;
    std::map<double, std::vector<std::uint32_t>> cells_;
    std::vector<float> tris_;
};

/// Each line's values replaced by the weighted line through it and its neighbours to the first gap or step (`fitLines`)
void fitLines(const std::vector<double>& src, std::vector<double>& out, std::size_t count, std::size_t stride,
              std::size_t lines, std::size_t lineStride, int radius, double sigma) {
    std::vector<double> w(static_cast<std::size_t>(radius) + 1);
    for (int d = 0; d <= radius; d++)
        w[static_cast<std::size_t>(d)] = js::exp(-(static_cast<double>(d) * d) / (2 * sigma * sigma));
    const auto countI = static_cast<std::ptrdiff_t>(count);
    for (std::size_t l = 0; l < lines; l++) {
        const std::size_t base = l * lineStride;
        for (std::size_t i = 0; i < count; i++) {
            const double c = src[base + i * stride];
            if (isNaN(c)) {
                out[base + i * stride] = kNaN;
                continue;
            }
            double s0 = 1;
            double s1 = 0;
            double s2 = 0;
            double sy = c;
            double sty = 0;
            for (int dir = -1; dir <= 1; dir += 2) {
                double prev = c;
                double rise = kNaN;
                for (int d = 1; d <= radius; d++) {
                    const std::ptrdiff_t j = static_cast<std::ptrdiff_t>(i) + dir * d;
                    if (j < 0 || j >= countI)
                        break;
                    const double v = src[base + static_cast<std::size_t>(j) * stride];
                    if (isNaN(v))
                        break;
                    if (!isNaN(rise) ? std::abs(v - prev - rise) > kSmoothStep : std::abs(v - prev) > kSmoothStep + kSmoothGrade)
                        break;
                    rise = v - prev;
                    const double t = dir * d;
                    const double wd = w[static_cast<std::size_t>(d)];
                    s0 += wd;
                    s1 += wd * t;
                    s2 += wd * t * t;
                    sy += wd * v;
                    sty += wd * t * v;
                    prev = v;
                }
            }
            const double det = s0 * s2 - s1 * s1;
            out[base + i * stride] = det > 1e-9 ? (s2 * sy - s1 * sty) / det : sy / s0;
        }
    }
}

std::vector<double> smoothPitRoad(const std::vector<double>& H, std::size_t rows, std::size_t cols) {
    std::vector<double> along(H.size());
    fitLines(H, along, rows, cols, cols, 1, kSmoothRows, kSmoothSigmaRows);
    std::vector<double> out(H.size());
    fitLines(along, out, cols, 1, rows, cols, kSmoothCols, kSmoothSigmaCols);
    return out;
}

enum Gap : std::uint8_t { GapLaid = 0, GapEnd = 1, GapLap = 2, GapKind = 3, GapOut = 4 };

/// The pit road's edges meet the ground they hand over to, faded into it (`anchorPitRoad`)
void anchorPitRoad(std::vector<double>& Y, const std::vector<std::uint8_t>& gap, const std::vector<double>& groundY,
                   std::size_t rows, std::size_t cols) {
    const auto rowsI = static_cast<std::ptrdiff_t>(rows);
    const auto colsI = static_cast<std::ptrdiff_t>(cols);
    const auto handsOver = [&](std::ptrdiff_t k, std::ptrdiff_t j) {
        if (k < 0 || k >= rowsI || j < 0 || j >= colsI)
            return true;
        const std::uint8_t g = gap[static_cast<std::size_t>(k * colsI + j)];
        return g != GapLaid && g != GapEnd;
    };
    std::vector<double> corr(rows * cols, kNaN);
    std::size_t anchors = 0;
    for (std::ptrdiff_t k = 0; k < rowsI; k++)
        for (std::ptrdiff_t j = 0; j < colsI; j++) {
            const auto idx = static_cast<std::size_t>(k * colsI + j);
            if (gap[idx] != GapLaid || !std::isfinite(Y[idx]) || !std::isfinite(groundY[idx]))
                continue;
            if (!handsOver(k - 1, j) && !handsOver(k + 1, j) && !handsOver(k, j - 1) && !handsOver(k, j + 1))
                continue;
            const double c = groundY[idx] - Y[idx];
            if (std::abs(c) > kAnchorMax)
                continue;
            corr[idx] = c;
            anchors++;
        }
    if (!anchors)
        return;
    const auto rk = static_cast<std::ptrdiff_t>(std::ceil(kAnchorBlend / kRoadRow));
    const auto rj = static_cast<std::ptrdiff_t>(std::ceil(kAnchorBlend / kRoadColumn));
    const double inv2s2 = 1 / (2 * kAnchorSigma * kAnchorSigma);
    const double blend2 = kAnchorBlend * kAnchorBlend;
    const std::ptrdiff_t span = 2 * rj + 1;
    std::vector<double> offD2(static_cast<std::size_t>((2 * rk + 1) * span));
    std::vector<double> offW(offD2.size());
    for (std::ptrdiff_t dk = -rk; dk <= rk; dk++)
        for (std::ptrdiff_t dj = -rj; dj <= rj; dj++) {
            const double d2 = js::pow(static_cast<double>(dk) * kRoadRow, 2) + js::pow(static_cast<double>(dj) * kRoadColumn, 2);
            const auto at = static_cast<std::size_t>((dk + rk) * span + dj + rj);
            offD2[at] = d2 > blend2 ? kNaN : d2;
            offW[at] = js::exp(-d2 * inv2s2);
        }
    std::vector<bool> anchorRow(rows, false);
    for (std::size_t k = 0; k < rows; k++)
        for (std::size_t j = 0; j < cols && !anchorRow[k]; j++)
            if (corr[k * cols + j] == corr[k * cols + j])
                anchorRow[k] = true;
    std::vector<double> add(rows * cols, 0.0);
    for (std::ptrdiff_t k = 0; k < rowsI; k++) {
        bool any = false;
        for (std::ptrdiff_t kk = std::max<std::ptrdiff_t>(0, k - rk); kk <= std::min(rowsI - 1, k + rk) && !any; kk++)
            any = anchorRow[static_cast<std::size_t>(kk)];
        if (!any)
            continue;
        for (std::ptrdiff_t j = 0; j < colsI; j++) {
            const auto idx = static_cast<std::size_t>(k * colsI + j);
            if (!std::isfinite(Y[idx]))
                continue;
            double sw = 0;
            double swc = 0;
            double dmin2 = kInfinity;
            for (std::ptrdiff_t kk = std::max<std::ptrdiff_t>(0, k - rk); kk <= std::min(rowsI - 1, k + rk); kk++) {
                if (!anchorRow[static_cast<std::size_t>(kk)])
                    continue;
                const std::ptrdiff_t ob = (kk - k + rk) * span + rj - j;
                for (std::ptrdiff_t jj = std::max<std::ptrdiff_t>(0, j - rj); jj <= std::min(colsI - 1, j + rj); jj++) {
                    const double c = corr[static_cast<std::size_t>(kk * colsI + jj)];
                    if (isNaN(c))
                        continue;
                    const double d2 = offD2[static_cast<std::size_t>(ob + jj)];
                    if (isNaN(d2))
                        continue;
                    const double w = offW[static_cast<std::size_t>(ob + jj)];
                    sw += w;
                    swc += w * c;
                    if (d2 < dmin2)
                        dmin2 = d2;
                }
            }
            if (!(sw > 0))
                continue;
            const double u = js::min(1.0, std::sqrt(dmin2) / kAnchorBlend);
            add[idx] = (swc / sw) * (1 - u * u * (3 - 2 * u));
        }
    }
    for (std::size_t i = 0; i < Y.size(); i++)
        if (add[i] != 0)
            Y[i] += add[i];
}

std::vector<GroundLayer> pitRoadLayers(const Model& model, const ThreeTree& tree, MeshGround& ground,
                                       const PitLane& lane, const Track& track, const Walls& walls) {
    if (lane.px.size() < 2)
        return {};
    const double totalLen = lane.cum[lane.px.size() - 1];
    const double startM = js::max(0.0, lane.leaveM - 25);
    const double endM = js::min(totalLen, lane.rejoinM + 25);
    if (std::floor((endM - startM) / kRoadRow) + 1 < 2)
        return {};
    const auto reachLeft = pitReach(lane.boxes, -1, kRoadEdge);
    const auto reachRight = pitReach(lane.boxes, 1, kRoadEdge);
    const auto coreLeft = pitReach(lane.boxes, -1, kRoadSide);
    const auto coreRight = pitReach(lane.boxes, 1, kRoadSide);
    const LaneFrame f = laneFrame(lane, startM, endM, kRoadRow);
    const std::size_t rows = f.count;
    std::vector<double> reachL(rows), reachR(rows), coreL(rows), coreR(rows);
    double maxReach = 0;
    double x0 = kInfinity;
    double x1 = -kInfinity;
    double z0 = kInfinity;
    double z1 = -kInfinity;
    for (std::size_t k = 0; k < rows; k++) {
        const double m = f.ms[k];
        reachL[k] = reachLeft(m);
        reachR[k] = reachRight(m);
        coreL[k] = coreLeft(m);
        coreR[k] = coreRight(m);
        const double r = js::max(reachL[k], reachR[k]);
        if (r > maxReach)
            maxReach = r;
        x0 = js::min(x0, f.cx[k] - r);
        x1 = js::max(x1, f.cx[k] + r);
        z0 = js::min(z0, f.cz[k] - r);
        z1 = js::max(z1, f.cz[k] + r);
    }
    // Near the lane: a coarse mask within its widest reach of a centreline point
    constexpr double kMask = 8;
    const double mnx = js::max(1.0, std::ceil((x1 - x0) / kMask) + 1);
    const double mnz = js::max(1.0, std::ceil((z1 - z0) / kMask) + 1);
    std::vector<std::uint8_t> mask(static_cast<std::size_t>(mnx * mnz), 0);
    const double pad = std::ceil((maxReach + 1) / kMask);
    for (std::size_t k = 0; k < rows; k += 2) {
        const double ix = std::floor((f.cx[k] - x0) / kMask);
        const double iz = std::floor((f.cz[k] - z0) / kMask);
        for (double dz = -pad; dz <= pad; dz++)
            for (double dx = -pad; dx <= pad; dx++) {
                const double xx = ix + dx;
                const double zz = iz + dz;
                if (xx >= 0 && zz >= 0 && xx < mnx && zz < mnz)
                    mask[static_cast<std::size_t>(zz * mnx + xx)] = 1;
            }
    }
    const auto near = [&](double x, double z) {
        const double ix = std::floor((x - x0) / kMask);
        const double iz = std::floor((z - z0) / kMask);
        return ix >= 0 && iz >= 0 && ix < mnx && iz < mnz && mask[static_cast<std::size_t>(iz * mnx + ix)] == 1;
    };
    const DrawnFaces faces(model, tree, near, x0 - 1, x1 + 1, z0 - 1, z1 + 1);
    const DrawnFaces* drawn = faces.empty() ? nullptr : &faces;

    std::optional<double> hintS;
    std::array<const WallFace*, 512> nearBuf{};
    const auto cross = [](double ux, double uz, double vx, double vz) { return ux * vz - uz * vx; };
    const auto walledOff = [&](double x, double z, double edgeX, double edgeZ) {
        const double r = js::hypot(edgeX - x, edgeZ - z) / 2 + 0.5;
        const std::size_t n = walls.near({(x + edgeX) / 2, (z + edgeZ) / 2}, r, nearBuf);
        const double rx = edgeX - x;
        const double rz = edgeZ - z;
        for (std::size_t k = 0; k < n; k++) {
            const WallFace& s = *nearBuf[k];
            const double sx = static_cast<double>(s.bx) - s.ax;
            const double sz = static_cast<double>(s.bz) - s.az;
            const double den = cross(rx, rz, sx, sz);
            if (std::abs(den) <= 1e-9)
                continue;
            const double qx = s.ax - x;
            const double qz = s.az - z;
            const double t = cross(qx, qz, sx, sz) / den;
            const double u = cross(qx, qz, rx, rz) / den;
            if (t >= 0 && t <= 1 && u >= 0 && u <= 1)
                return true;
        }
        return false;
    };
    enum Lap { LapClear = 0, LapMargin = 1, LapRoad = 2 };
    double lapPast = kInfinity;
    const auto lapZone = [&](double x, double z) {
        lapPast = kInfinity;
        const Track::Projection p = track.project(x, z, hintS);
        hintS = p.s;
        const double half = p.sample.width / 2;
        const double past = std::abs(p.lateral) - half;
        lapPast = past;
        if (past < kLapClear)
            return LapRoad;
        if (past >= kLapReach)
            return LapClear;
        const Vector3& b = p.sample.binormal;
        double bl = js::hypot(b.x, b.z);
        if (!(bl != 0.0))
            bl = 1.0;
        double sgn = js::sign(p.lateral);
        if (!(sgn != 0.0) || isNaN(sgn))
            sgn = 1;
        return walledOff(x, z, p.sample.position.x + (b.x / bl) * sgn * half, p.sample.position.z + (b.z / bl) * sgn * half)
                   ? LapClear
                   : LapMargin;
    };
    double mostL = -kInfinity;
    double mostR = -kInfinity;
    for (std::size_t k = 0; k < rows; k++) {
        mostL = isNaN(mostL) || isNaN(reachL[k]) ? kNaN : js::max(mostL, reachL[k]);
        mostR = isNaN(mostR) || isNaN(reachR[k]) ? kNaN : js::max(mostR, reachR[k]);
    }
    const double nLd = std::ceil(mostL / kRoadColumn);
    const double nRd = std::ceil(mostR / kRoadColumn);
    const auto nL = static_cast<std::size_t>(nLd);
    const auto nR = static_cast<std::size_t>(nRd);
    const std::size_t cols = nL + 1 + nR;
    std::vector<double> H(rows * cols, kNaN);
    enum Kind : std::uint8_t { KindPit = 0, KindVerge = 1, KindMargin = 2, KindMarginGrass = 3 };
    std::vector<std::uint8_t> kind(rows * cols, KindPit);
    const auto inMargin = [&](std::size_t i) { return kind[i] == KindMargin || kind[i] == KindMarginGrass; };
    std::vector<double> groundY(rows * cols, kNaN);
    std::vector<double> pastAt(rows * cols, kInfinity);
    std::vector<std::uint8_t> gap(rows * cols, GapEnd);
    Probe probe{ground, {}};
    std::size_t laid = 0;
    const auto drawnAt = [&](double x, double z, double lo, double hi, double cap = kInfinity) {
        return drawn ? (*drawn)(x, z, lo, hi, cap) : kNaN;
    };
    // The centre's drawn height down the lane, carried over a seam a few rows long
    std::vector<double> centreD(rows, kNaN);
    for (std::size_t k = 0; k < rows; k++) {
        const double g = probe.at(f.cx[k], f.cz[k], f.cy[k] + 2.5) && probe.hit.height >= f.cy[k] - kVoidDrop
                             ? probe.hit.height
                             : f.cy[k];
        centreD[k] = drawnAt(f.cx[k], f.cz[k], js::min(g, f.cy[k]) - kRoadBelow, js::max(g, f.cy[k]) + kRoadAbove);
    }
    for (std::size_t k = 1; k < rows; k++) {
        if (!isNaN(centreD[k]) || isNaN(centreD[k - 1]))
            continue;
        std::size_t e = k;
        while (e < rows && isNaN(centreD[e]) && e - k < kSeamRows)
            e++;
        if (e >= rows || isNaN(centreD[e]))
            continue;
        for (std::size_t j = k; j < e; j++)
            centreD[j] = centreD[k - 1] + ((centreD[e] - centreD[k - 1]) * static_cast<double>(j - k + 1)) /
                                              static_cast<double>(e - k + 1);
    }
    const auto drawnSlope = [&](double ax, double az, double ah, double bx, double bz, double bh) {
        if (!drawn || std::abs(bh - ah) > kSlopeMax)
            return false;
        double last = ah;
        for (int q = 1; q <= 4; q++) {
            const double t = q / 4.0;
            const double want = ah + (bh - ah) * t;
            const double h = q == 4 ? bh : drawnAt(ax + (bx - ax) * t, az + (bz - az) * t, want - 0.25, want + 0.25);
            if (isNaN(h) || std::abs(h - last) > kSlopeStep)
                return false;
            last = h;
        }
        return true;
    };
    for (std::size_t k = 0; k < rows; k++) {
        for (int side = -1; side <= 1; side += 2) {
            const double reach = side < 0 ? reachL[k] : reachR[k];
            const double core = side < 0 ? coreL[k] : coreR[k];
            const std::size_t colsOut = side < 0 ? nL : nR;
            double prevH = kNaN;
            bool ended = false;
            for (std::size_t i = side < 0 ? 0 : 1; i <= colsOut; i++) {
                const double di = static_cast<double>(i);
                const std::size_t col = side < 0 ? nL - i : nL + i;
                const std::size_t idx = k * cols + col;
                if (di * kRoadColumn > reach + 1e-6) {
                    gap[idx] = GapOut;
                    continue;
                }
                if (ended)
                    continue;
                if (i == 1 && side > 0)
                    prevH = H[k * cols + nL];
                const double off = side * di * kRoadColumn;
                const double x = f.cx[k] + f.rx[k] * off;
                const double z = f.cz[k] + f.rz[k] * off;
                Lap zone = lapZone(x, z);
                const double refY = std::isfinite(prevH) ? prevH : f.cy[k];
                const bool grounded =
                    probe.at(x, z, js::max(refY, f.cy[k]) + 2.5) && probe.hit.height >= refY - kVoidDrop;
                if (zone == LapRoad) {
                    if (grounded || lapPast < 0) {
                        gap[idx] = GapLap;
                        prevH = kNaN;
                        continue;
                    }
                    zone = LapMargin;
                }
                const Surface surface = probe.hit.surface;
                const bool kept = grounded && (surface == Surface::Kerb || surface == Surface::Sausage ||
                                               surface == Surface::Gravel ||
                                               probe.source().find("_Drawn_From_") != std::string::npos);
                if (kept || (zone == LapMargin && grounded &&
                             !(surface == Surface::Runoff || surface == Surface::PitLane || surface == Surface::Grass))) {
                    if (grounded)
                        gap[idx] = GapKind;
                    prevH = kNaN;
                    continue;
                }
                const double g = grounded ? probe.hit.height : f.cy[k];
                double d = drawnAt(x, z, js::min(g, f.cy[k]) - kRoadBelow, js::max(g, f.cy[k]) + kRoadAbove, refY + kRoadUnder);
                if (isNaN(d) && i == 0)
                    d = centreD[k];
                if (isNaN(d) && std::isfinite(prevH)) {
                    for (double j = 1; j * kRoadColumn <= kSeam && (di + j) * kRoadColumn <= reach + 1e-6; j++) {
                        const double o2 = side * (di + j) * kRoadColumn;
                        const double x2 = f.cx[k] + f.rx[k] * o2;
                        const double z2 = f.cz[k] + f.rz[k] * o2;
                        const double reachH = js::min(kSeamRiseMax, kSeamRise * (j + 1));
                        const double d2 = drawnAt(x2, z2, prevH - reachH, prevH + reachH);
                        if (!isNaN(d2)) {
                            d = prevH + (d2 - prevH) / (j + 1);
                            break;
                        }
                    }
                }
                if (!grounded && isNaN(d)) {
                    prevH = kNaN;
                    continue;
                }
                const double h = !isNaN(d) ? d : g;
                const double groundH = grounded ? probe.hit.height : kNaN;
                const Kind pointKind = zone == LapMargin
                                           ? (grounded && probe.hit.surface == Surface::Grass ? KindMarginGrass : KindMargin)
                                           : (grounded && probe.hit.surface == Surface::Grass && di * kRoadColumn > core + 1e-6
                                                  ? KindVerge
                                                  : KindPit);
                if (std::isfinite(prevH) && std::abs(h - prevH) > kRoadStep) {
                    const double back = side * (di - 1) * kRoadColumn;
                    if (!drawnSlope(f.cx[k] + f.rx[k] * back, f.cz[k] + f.rz[k] * back, prevH, x, z, h)) {
                        const double mid = side * (di - 0.5) * kRoadColumn;
                        const double dm = drawnAt(f.cx[k] + f.rx[k] * mid, f.cz[k] + f.rz[k] * mid, prevH - 0.05, prevH + 0.05);
                        if (!isNaN(dm)) {
                            H[idx] = dm;
                            kind[idx] = kind[side < 0 ? idx + 1 : idx - 1];
                            gap[idx] = GapLaid;
                            laid++;
                        }
                        ended = true;
                        continue;
                    }
                }
                H[idx] = h;
                kind[idx] = pointKind;
                groundY[idx] = groundH;
                pastAt[idx] = lapPast;
                gap[idx] = GapLaid;
                prevH = h;
                laid++;
            }
        }
    }
    if (!laid)
        return {};
    const std::vector<double> Y0raw = smoothPitRoad(H, rows, cols);
    std::vector<double> Y0 = Y0raw;
    anchorPitRoad(Y0, gap, groundY, rows, cols);
    std::vector<double> Y = smoothPitRoad(Y0, rows, cols);
    for (std::size_t i = 0; i < Y.size(); i++) {
        if (!inMargin(i) || !std::isfinite(Y[i]) || !std::isfinite(groundY[i]))
            continue;
        if (std::abs(groundY[i] - Y[i]) > kAnchorMax)
            continue;
        const double u = js::max(0.0, js::min(1.0, (pastAt[i] - kLapClear) / (kLapReach - kLapClear)));
        Y[i] = groundY[i] + (Y[i] - groundY[i]) * u * u * (3 - 2 * u);
    }
    std::array<std::vector<double>, 4> out;  // pit road, verge, margin, margin grass
    const auto offAt = [&](std::size_t j) { return (static_cast<double>(j) - nLd) * kRoadColumn; };
    for (std::size_t k = 0; k + 1 < rows; k++) {
        for (std::size_t j = 0; j + 1 < cols; j++) {
            const std::size_t i00 = k * cols + j;
            const std::size_t i01 = i00 + 1;
            const std::size_t i10 = i00 + cols;
            const std::size_t i11 = i10 + 1;
            const double y00 = Y[i00];
            const double y01 = Y[i01];
            const double y10 = Y[i10];
            const double y11 = Y[i11];
            const bool f00 = std::isfinite(y00);
            const bool f01 = std::isfinite(y01);
            const bool f10 = std::isfinite(y10);
            const bool f11 = std::isfinite(y11);
            const int laidCorners = int{f00} + int{f01} + int{f10} + int{f11};
            if (laidCorners < 3)
                continue;
            if (f00 && f10 && std::abs(y10 - y00) > kCellSpan)
                continue;
            if (f01 && f11 && std::abs(y11 - y01) > kCellSpan)
                continue;
            if (f00 && f01 && std::abs(y01 - y00) > kSlopeMax)
                continue;
            if (f10 && f11 && std::abs(y11 - y10) > kSlopeMax)
                continue;
            const double a0 = offAt(j);
            const double a1 = offAt(j + 1);
            const double aLx = f.cx[k] + f.rx[k] * a0;
            const double aLz = f.cz[k] + f.rz[k] * a0;
            const double aRx = f.cx[k] + f.rx[k] * a1;
            const double aRz = f.cz[k] + f.rz[k] * a1;
            const double bLx = f.cx[k + 1] + f.rx[k + 1] * a0;
            const double bLz = f.cz[k + 1] + f.rz[k + 1] * a0;
            const double bRx = f.cx[k + 1] + f.rx[k + 1] * a1;
            const double bRz = f.cz[k + 1] + f.rz[k + 1] * a1;
            const double l = kLift;
            const std::size_t inner = j + 1 <= nL ? j + 1 : j;
            const int marginCorners = int{f00 && inMargin(i00)} + int{f01 && inMargin(i01)} + int{f10 && inMargin(i10)} +
                                      int{f11 && inMargin(i11)};
            const int grassCorners = int{f00 && kind[i00] == KindMarginGrass} + int{f01 && kind[i01] == KindMarginGrass} +
                                     int{f10 && kind[i10] == KindMarginGrass} + int{f11 && kind[i11] == KindMarginGrass};
            std::vector<double>& to =
                marginCorners >= 2 ? (grassCorners * 2 > marginCorners ? out[3] : out[2])
                                   : (kind[k * cols + inner] == KindVerge && kind[(k + 1) * cols + inner] == KindVerge ? out[1]
                                                                                                                       : out[0]);
            if (laidCorners == 4) {
                to.insert(to.end(), {aLx, y00 + l, aLz, bRx, y11 + l, bRz, bLx, y10 + l, bLz});
                to.insert(to.end(), {aLx, y00 + l, aLz, aRx, y01 + l, aRz, bRx, y11 + l, bRz});
            } else if (!f00) {
                to.insert(to.end(), {aRx, y01 + l, aRz, bRx, y11 + l, bRz, bLx, y10 + l, bLz});
            } else if (!f01) {
                to.insert(to.end(), {aLx, y00 + l, aLz, bRx, y11 + l, bRz, bLx, y10 + l, bLz});
            } else if (!f10) {
                to.insert(to.end(), {aLx, y00 + l, aLz, aRx, y01 + l, aRz, bRx, y11 + l, bRz});
            } else {
                to.insert(to.end(), {aLx, y00 + l, aLz, aRx, y01 + l, aRz, bLx, y10 + l, bLz});
            }
        }
    }
    std::vector<GroundLayer> layers;
    const std::array<std::pair<const char*, Surface>, 4> named{
        std::pair{"Track_Surface_Pitlane_Road", Surface::PitLane}, std::pair{"Track_Surface_Pitlane_Verge", Surface::Grass},
        std::pair{"Track_Surface_Pitlane_Margin", Surface::Runoff}, std::pair{"Track_Surface_Pitlane_Margin", Surface::Grass}};
    for (std::size_t i = 0; i < out.size(); i++) {
        if (out[i].empty())
            continue;
        GroundLayer layer;
        layer.name = named[i].first;
        layer.corners = asFloats(out[i]);
        layer.surface = named[i].second;
        layer.overrides = true;
        layers.push_back(std::move(layer));
    }
    return layers;
}

// ---- The walls no one sees from the pit road (`invisiblePitWalls`)

constexpr std::array<double, 2> kWallSide{0.6, 1.5};
constexpr double kWallLevel = 0.15;
constexpr double kWallDrawn = 0.3;

std::set<std::array<double, 4>> invisiblePitWalls(const Model& model, const ThreeTree& tree, const Walls& own,
                                                  MeshGround& roadGround, const PitLane& lane) {
    GroundHit hit;
    GroundHit other;
    const auto onRoad = [&](const GroundHit& h) {
        const std::string& source = roadGround.layerName(h.layer);
        return source == "Track_Surface_Pitlane_Road" || source == "Track_Surface_Pitlane_Verge";
    };
    const double total = lane.cum[lane.px.size() - 1];
    const LaneFrame frame = laneFrame(lane, js::max(0.0, lane.leaveM - 25), js::min(total, lane.rejoinM + 25), 2);
    std::vector<const WallFace*> buf(4096);
    std::unordered_set<const WallFace*> seen;
    std::vector<const WallFace*> cand;
    std::vector<double> candY;
    for (std::size_t k = 0; k < frame.count; k++) {
        const std::size_t n = own.near({frame.cx[k], frame.cz[k]}, kRoadEdge + 6, buf);
        for (std::size_t q = 0; q < n; q++) {
            const WallFace* s = buf[q];
            if (!seen.insert(s).second)
                continue;
            const double ax = s->ax;
            const double az = s->az;
            const double bx = s->bx;
            const double bz = s->bz;
            const double len = js::hypot(bx - ax, bz - az);
            if (!(len > 1e-3))
                continue;
            const double nx = -(bz - az) / len;
            const double nz = (bx - ax) / len;
            int standing = 0;
            double y = 0;
            for (const double t : {0.15, 0.5, 0.85}) {
                const double mx = ax + (bx - ax) * t;
                const double mz = az + (bz - az) * t;
                const double top = s->high;
                bool both = true;
                for (const double d : kWallSide) {
                    both = roadGround.at({mx + nx * d, mz + nz * d}, top, hit) &&
                           roadGround.at({mx - nx * d, mz - nz * d}, top, other) && onRoad(hit) && onRoad(other) &&
                           std::abs(hit.height - other.height) <= kWallLevel;
                    if (!both)
                        break;
                }
                if (!both)
                    continue;
                if (s->low > hit.height + 0.2 || s->high < hit.height + 1)
                    continue;
                standing++;
                y = hit.height;
            }
            if (standing < 2)
                continue;
            cand.push_back(s);
            candY.push_back(y);
        }
    }
    if (cand.empty())
        return {};
    std::vector<bool> drawnNear(cand.size(), false);
    double x0 = kInfinity;
    double x1 = -kInfinity;
    double z0 = kInfinity;
    double z1 = -kInfinity;
    for (const WallFace* s : cand) {
        x0 = js::min(x0, js::min(s->ax, s->bx));
        x1 = js::max(x1, js::max(s->ax, s->bx));
        z0 = js::min(z0, js::min(s->az, s->bz));
        z1 = js::max(z1, js::max(s->az, s->bz));
    }
    x0 -= 1;
    x1 += 1;
    z0 -= 1;
    z1 += 1;
    const double r2 = kWallDrawn * kWallDrawn;
    // Every mesh under each `Track_Model` (all of them: hidden, decals and see-through ones too)
    eachDrawnMesh(tree, [&](std::size_t o) {
        const Bounds box = boundsOf(tree, model, o);
        if (box.high.x < x0 || box.low.x > x1 || box.high.z < z0 || box.low.z > z1)
            return;
        bool reaches = false;
        for (std::size_t k = 0; k < cand.size() && !reaches; k++) {
            const WallFace& s = *cand[k];
            reaches = box.high.x >= js::min(s.ax, s.bx) - kWallDrawn && box.low.x <= js::max(s.ax, s.bx) + kWallDrawn &&
                      box.high.z >= js::min(s.az, s.bz) - kWallDrawn && box.low.z <= js::max(s.az, s.bz) + kWallDrawn;
        }
        if (!reaches)
            return;
        const ThreeObject& object = tree.objects[o];
        const MeshPart& part = model.meshes[*object.mesh].parts[object.part];
        for (std::size_t t = 0; t + 2 < part.indices.size(); t += 3) {
            const Vector3 a = cornerOf(tree, model, o, part.indices[t]);
            const Vector3 b = cornerOf(tree, model, o, part.indices[t + 1]);
            const Vector3 c = cornerOf(tree, model, o, part.indices[t + 2]);
            const double px = (a.x + b.x + c.x) / 3;
            const double pz = (a.z + b.z + c.z) / 3;
            if (px < x0 || px > x1 || pz < z0 || pz > z1)
                continue;
            const double ny = (b.z - a.z) * (c.x - a.x) - (b.x - a.x) * (c.z - a.z);
            const double len = js::hypot((b.y - a.y) * (c.z - a.z) - (b.z - a.z) * (c.y - a.y), ny,
                                         (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x));
            if (!(len > 1e-9) || std::abs(ny) > 0.7 * len)
                continue;
            const double py = (a.y + b.y + c.y) / 3;
            for (std::size_t k = 0; k < cand.size(); k++) {
                if (drawnNear[k])
                    continue;
                if (py < candY[k] + 0.15 || py > candY[k] + 2.5)
                    continue;
                const WallFace& s = *cand[k];
                const double ax = s.ax;
                const double az = s.az;
                const double dx = static_cast<double>(s.bx) - ax;
                const double dz = static_cast<double>(s.bz) - az;
                const double l2 = dx * dx + dz * dz;
                const double u = l2 > 0 ? js::max(0.0, js::min(1.0, ((px - ax) * dx + (pz - az) * dz) / l2)) : 0;
                if (js::pow(ax + u * dx - px, 2) + js::pow(az + u * dz - pz, 2) <= r2)
                    drawnNear[k] = true;
            }
        }
    });
    std::set<std::array<double, 4>> drop;
    for (std::size_t k = 0; k < cand.size(); k++) {
        if (drawnNear[k])
            continue;
        const WallFace& s = *cand[k];
        drop.insert({js::round(s.ax * 50.0) + 0.0, js::round(s.az * 50.0) + 0.0, js::round(s.bx * 50.0) + 0.0,
                     js::round(s.bz * 50.0) + 0.0});
    }
    return drop;
}

} // namespace

PitRoad pitRoadOf(const Model& model, const Track& track, const PitLane& lane, MeshGround& ground, const Walls& own) {
    const ThreeTree tree = threeTree(model, "CircuitTrack");
    PitRoad out;
    out.road = pitRoadLayers(model, tree, ground, lane, track, own);
    std::optional<MeshGround> roadGround;
    if (!out.road.empty())
        roadGround.emplace(out.road, track.data().surfaces, false);
    LaneGround laneGround = pitLaneGround(ground, lane, track, roadGround ? &*roadGround : nullptr);
    out.bridge = std::move(laneGround.bridge);
    out.edges = std::move(laneGround.edges);
    if (roadGround)
        out.unseen = invisiblePitWalls(model, tree, own, *roadGround, lane);
    return out;
}

CircuitColliders circuitColliders(const Model& model, const Track& track) {
    const TrackData& data = track.data();
    const bool conform = data.mesh && data.mesh->conformSurfaces;
    const std::vector<std::string> none;
    const std::vector<std::string>& barriers = data.mesh ? data.mesh->barrierMeshes : none;
    CircuitColliders out;
    std::optional<std::vector<GroundLayer>> layers = modelGroundLayers(model, conform, data.mesh && data.mesh->scanRunoff);
    if (layers)
        out.ground = std::make_shared<MeshGround>(*layers, data.surfaces, conform);
    std::optional<PitLane> lane;
    if (data.pitLane)
        lane = PitLane::build(*data.pitLane, track, data.pitBoxes);
    const std::optional<WallFilter> laneFilter = lane ? pitLaneWallFilter(*lane) : std::nullopt;
    const RoadFacing facing = [&track](double x, double z, double nx, double nz) { return facesRoad(track, x, z, nx, nz); };
    std::vector<WallTriangle> triangles = wallTriangles(model, barriers);
    const auto build = [&](const WallFilter& leftOut) {
        return std::make_shared<const Walls>(triangles, facing, leftOut);
    };
    const WallFilter laneOnly = laneFilter ? *laneFilter : WallFilter();
    if (!out.ground || !lane) {
        out.walls = build(laneOnly);
        return out;
    }
    const std::shared_ptr<const Walls> own = build(laneOnly);
    PitRoad road = pitRoadOf(model, track, *lane, *out.ground, *own);
    if (road.edges.empty() && road.unseen.empty()) {
        out.walls = own;
    } else {
        // The edges after the model's own walls, as the web adds them to the root; the unseen left out with the lane's
        for (std::size_t i = 0; i + 2 < road.edges.size(); i += 3)
            triangles.push_back({road.edges[i], road.edges[i + 1], road.edges[i + 2], false});
        WallFilter leftOut = laneOnly;
        if (!road.unseen.empty() && laneFilter)
            leftOut = [lanePart = *laneFilter, unseen = road.unseen](double ax, double az, double bx, double bz) {
                return lanePart(ax, az, bx, bz) ||
                       unseen.contains({js::round(ax * 50.0) + 0.0, js::round(az * 50.0) + 0.0, js::round(bx * 50.0) + 0.0,
                                        js::round(bz * 50.0) + 0.0});
            };
        out.walls = build(leftOut);
    }
    if (road.bridge || !road.road.empty()) {
        if (road.bridge)
            layers->push_back(std::move(*road.bridge));
        for (GroundLayer& layer : road.road)
            layers->push_back(std::move(layer));
        out.ground = std::make_shared<MeshGround>(*layers, data.surfaces, conform);
    }
    return out;
}

} // namespace lcd
