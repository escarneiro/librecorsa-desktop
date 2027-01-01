#include "v4/car_state.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <cmath>
#include <limits>
#include <numbers>

/// The wheels on steps and the body against barriers (upstream's `vehicle/contact.rs`), and lc-track's
/// contact patch (`contact_patch.rs`)
namespace lcd::v4 {

namespace {

constexpr double kSunkRiseMs = 0.5;
constexpr double kSunkLoadShare = 1.5;
constexpr double kSunkTouchM = 0.05;
constexpr double kSunkPastRimM = 0.025;
constexpr double kWallRoadMinUp = 0.5;
constexpr double kJointToleranceM = 0.06;
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

constexpr double kContactTolM = 0.003;
constexpr double kOwnSlopeTol = 0.05;

double gentler(double a, double b) {
    if (a > 0.0 && b > 0.0) {
        return a < b ? a : b;
    }
    if (a < 0.0 && b < 0.0) {
        return a > b ? a : b;
    }
    return 0.0;
}

double pairSlope(double ra, double rb, bool inA, bool inB, double lift, double half, double s0, bool centreIn,
                 bool ownAgrees) {
    if (inA && inB) {
        return s0 + (ra - rb) / (2.0 * half);
    }
    if (inA) {
        return s0 + (ra - lift) / half;
    }
    if (inB) {
        return s0 + (lift - rb) / half;
    }
    return centreIn || ownAgrees ? s0 : 0.0;
}

double segAt(std::span<const float> seg, std::size_t i) {
    return static_cast<double>(seg[i]);
}

std::size_t segOffset(int id) {
    return static_cast<std::size_t>(id) * kWallSegmentStride;
}

} // namespace

bool queryContactPatch(Ground& ground, double x, double z, double probeY, double fwdX, double fwdZ,
                       double halfLength, double halfWidth, double tyreRadius, double maxSlope,
                       GroundHit& out) {
    if (ground.smooth() || !(halfLength > 0.0) || !(halfWidth > 0.0)) {
        return ground.at({x, z}, probeY, out);
    }
    const double leftX = fwdZ;
    const double leftZ = -fwdX;
    const std::array<GroundPoint, 5> places{GroundPoint{x, z},
                                            GroundPoint{x + fwdX * halfLength, z + fwdZ * halfLength},
                                            GroundPoint{x - fwdX * halfLength, z - fwdZ * halfLength},
                                            GroundPoint{x + leftX * halfWidth, z + leftZ * halfWidth},
                                            GroundPoint{x - leftX * halfWidth, z - leftZ * halfWidth}};
    // hits[0] stands for `out`, so it starts as `out` and is written back whatever the result
    std::array<GroundHit, 5> hits{out, GroundHit{}, GroundHit{}, GroundHit{}, GroundHit{}};
    unsigned found = 0;
    if (ground.atOnce()) {
        found = ground.atEach(places, probeY, hits, 1);
    } else {
        for (std::size_t i = 0; i < 5; ++i) {
            if (ground.at(places[i], probeY, hits[i])) {
                found |= 1U << i;
            }
        }
    }
    out = hits[0];
    if ((found & 1U) == 0) {
        return false;
    }
    const double hC = out.height;
    const double ownNx = out.normal.x;
    const double ownNy = out.normal.y;
    const double ownNz = out.normal.z;
    const double lead = (found & 2U) != 0 ? hits[1].height : kNaN;
    const double trail = (found & 4U) != 0 ? hits[2].height : kNaN;
    const double left = (found & 8U) != 0 ? hits[3].height : kNaN;
    const double right = (found & 16U) != 0 ? hits[4].height : kNaN;
    const double dLead = !std::isnan(lead) ? lead - hC : !std::isnan(trail) ? hC - trail : 0.0;
    const double dTrail = !std::isnan(trail) ? trail - hC : -dLead;
    const double dLeft = !std::isnan(left) ? left - hC : !std::isnan(right) ? hC - right : 0.0;
    const double dRight = !std::isnan(right) ? right - hC : -dLeft;
    const double sAlong0 = gentler(dLead / halfLength, -dTrail / halfLength);
    const double sAcross0 = gentler(dLeft / halfWidth, -dRight / halfWidth);
    const double l = js::min(halfLength, tyreRadius);
    const double cam = tyreRadius - std::sqrt(tyreRadius * tyreRadius - l * l);
    const double rLead = js::max(-cam, dLead - sAlong0 * halfLength);
    const double rTrail = js::max(-cam, dTrail + sAlong0 * halfLength);
    const double rLeft = js::max(-cam, dLeft - sAcross0 * halfWidth);
    const double rRight = js::max(-cam, dRight + sAcross0 * halfWidth);
    const double lift = js::max(js::max(js::max(0.0, 0.5 * (rLead + rTrail)), 0.5 * (rLeft + rRight)),
                                js::max(rLead, rTrail) - cam);
    out.height = hC + lift;
    const double touch = lift - kContactTolM;
    const bool centreIn = lift <= kContactTolM;
    const bool ownAlongAgrees =
        std::abs(ownNx * fwdX + ownNz * fwdZ + sAlong0 * ownNy) <= kOwnSlopeTol * ownNy;
    const bool ownAcrossAgrees =
        std::abs(ownNx * leftX + ownNz * leftZ + sAcross0 * ownNy) <= kOwnSlopeTol * ownNy;
    const double sAlong = pairSlope(rLead, rTrail, rLead >= touch, rTrail >= touch, lift, halfLength, sAlong0,
                                    centreIn, ownAlongAgrees);
    const double sAcross = pairSlope(rLeft, rRight, rLeft >= touch, rRight >= touch, lift, halfWidth,
                                     sAcross0, centreIn, ownAcrossAgrees);
    double gx = sAlong * fwdX + sAcross * leftX;
    double gz = sAlong * fwdZ + sAcross * leftZ;
    const double g = std::sqrt(gx * gx + gz * gz);
    if (g > maxSlope) {
        gx *= maxSlope / g;
        gz *= maxSlope / g;
    }
    const double inv = 1.0 / std::sqrt(1.0 + gx * gx + gz * gz);
    out.normal.x = -gx * inv;
    out.normal.y = inv;
    out.normal.z = -gz * inv;
    return true;
}

double wallCornerContact(const WallQuery& walls, std::span<const int> ids, double px, double py, double pz,
                         double fromX, double fromZ, double cgX, double cgZ, double ySlack, WallHit& out) {
    const auto seg = walls.segments();
    double firstEntry = kInf;
    double entryDepth = 0.0;
    double entryNx = 0.0;
    double entryNz = 0.0;
    double firstOnRay = kInf;
    double rayDepth = 0.0;
    double rayNx = 0.0;
    double rayNz = 0.0;
    bool rayBehind = false;
    for (const int id : ids) {
        const std::size_t o = segOffset(id);
        if (py < segAt(seg, o + 4) - ySlack || py > segAt(seg, o + 5) + ySlack) {
            continue;
        }
        const double ax = segAt(seg, o);
        const double az = segAt(seg, o + 1);
        const double dx = segAt(seg, o + 2) - ax;
        const double dz = segAt(seg, o + 3) - az;
        const double len2 = dx * dx + dz * dz;
        if (len2 < 1e-6) {
            continue;
        }
        double nx = -dz;
        double nz = dx;
        double sc = (cgX - ax) * nx + (cgZ - az) * nz;
        if (sc * sc < 1e-8 * len2) {
            continue;
        }
        if (sc < 0.0) {
            nx = -nx;
            nz = -nz;
            sc = -sc;
        }
        const double sp = (px - ax) * nx + (pz - az) * nz;
        if (sp >= 0.0) {
            continue;
        }
        const double sf = (fromX - ax) * nx + (fromZ - az) * nz;
        if (sf >= 0.0) {
            const double g = sf / (sf - sp);
            const double t =
                ((fromX + (px - fromX) * g - ax) * dx + (fromZ + (pz - fromZ) * g - az) * dz) / len2;
            if (t >= 0.0 && t <= 1.0) {
                if (g < firstEntry) {
                    const double inv = 1.0 / std::sqrt(len2);
                    firstEntry = g;
                    entryDepth = -sp * inv;
                    entryNx = nx * inv;
                    entryNz = nz * inv;
                }
                continue;
            }
        }
        const double f = sc / (sc - sp);
        const double t = ((cgX + (px - cgX) * f - ax) * dx + (cgZ + (pz - cgZ) * f - az) * dz) / len2;
        if (t < 0.0 || t > 1.0 || f >= firstOnRay) {
            continue;
        }
        const double inv = 1.0 / std::sqrt(len2);
        firstOnRay = f;
        const double tq = ((px - ax) * dx + (pz - az) * dz) / len2;
        rayBehind = tq >= 0.0 && tq <= 1.0;
        rayDepth = -sp * inv;
        rayNx = nx * inv;
        rayNz = nz * inv;
    }
    if (firstEntry != kInf) {
        out.depth = entryDepth;
        out.nx = entryNx;
        out.nz = entryNz;
    } else if (firstOnRay != kInf && rayBehind) {
        out.depth = rayDepth;
        out.nx = rayNx;
        out.nz = rayNz;
    } else {
        out.depth = 0.0;
    }
    return out.depth;
}

double wallEndInOutline(const WallQuery& walls, std::span<const int> ids, double cgX, double cgZ, double py,
                        std::span<const double> edges, std::size_t edgeCount, double radius, double ySlack,
                        WallEndHit& out) {
    const double smoothJointCos = exact::cos((30.0 * std::numbers::pi) / 180.0);
    const auto seg = walls.segments();
    const double r2 = radius * radius;
    out.depth = 0.0;
    for (const int id : ids) {
        const std::size_t o = segOffset(id);
        if (py < segAt(seg, o + 4) - ySlack || py > segAt(seg, o + 5) + ySlack) {
            continue;
        }
        for (std::size_t end = 0; end < 2; ++end) {
            const double ex = segAt(seg, o + 2 * end);
            const double ez = segAt(seg, o + 1 + 2 * end);
            const double rx = ex - cgX;
            const double rz = ez - cgZ;
            if (rx * rx + rz * rz > r2) {
                continue;
            }
            bool inside = true;
            double nearest = -kInf;
            std::size_t nearestEdge = 0;
            for (std::size_t i = 0; i < edgeCount; ++i) {
                const std::size_t e = i * kOutlineEdgeStride;
                const double d = rx * edges[e] + rz * edges[e + 1] - edges[e + 2];
                if (d >= 0.0) {
                    inside = false;
                    break;
                }
                if (d > nearest) {
                    nearest = d;
                    nearestEdge = i;
                }
            }
            if (!inside) {
                continue;
            }
            double depth = -nearest;
            double ux = -edges[nearestEdge * kOutlineEdgeStride];
            double uz = -edges[nearestEdge * kOutlineEdgeStride + 1];
            if (depth <= out.depth) {
                continue;
            }
            int faces = 0;
            bool smooth = true;
            double fx = 0.0;
            double fz = 0.0;
            double sx = 0.0;
            double sz = 0.0;
            double side = 0.0;
            double sideDist = -1.0;
            for (const int jd : ids) {
                if (!smooth) {
                    break;
                }
                const std::size_t oj = segOffset(jd);
                if (py < segAt(seg, oj + 4) - ySlack || py > segAt(seg, oj + 5) + ySlack) {
                    continue;
                }
                const double ax = segAt(seg, oj);
                const double az = segAt(seg, oj + 1);
                const double bx = segAt(seg, oj + 2);
                const double bz = segAt(seg, oj + 3);
                const double dx = bx - ax;
                const double dz = bz - az;
                const double len2 = dx * dx + dz * dz;
                if (len2 < 1e-6) {
                    continue;
                }
                const double t = js::min(1.0, js::max(0.0, ((ex - ax) * dx + (ez - az) * dz) / len2));
                const double gx = ax + t * dx - ex;
                const double gz = az + t * dz - ez;
                if (gx * gx + gz * gz > kJointToleranceM * kJointToleranceM) {
                    continue;
                }
                const double len = std::sqrt(len2);
                double tx = dx / len;
                double tz = dz / len;
                if (faces == 0) {
                    fx = tx;
                    fz = tz;
                } else if (std::abs(tx * fx + tz * fz) < smoothJointCos) {
                    smooth = false;
                } else if (tx * fx + tz * fz < 0.0) {
                    tx = -tx;
                    tz = -tz;
                }
                sx += tx;
                sz += tz;
                const double sc = (cgX - ax) * -tz + (cgZ - az) * tx;
                if (std::abs(sc) > sideDist) {
                    sideDist = std::abs(sc);
                    side = js::sign(sc);
                }
                faces += 1;
            }
            const double sl = jsHypot(sx, sz);
            if (faces >= 2 && smooth && sl > 1e-6 && side != 0.0) {
                const double wx = (-sz / sl) * side;
                const double wz = (sx / sl) * side;
                double s = kInf;
                for (std::size_t i = 0; i < edgeCount; ++i) {
                    const std::size_t e = i * kOutlineEdgeStride;
                    const double un = wx * edges[e] + wz * edges[e + 1];
                    if (un >= 0.0) {
                        continue;
                    }
                    s = js::min(s, (rx * edges[e] + rz * edges[e + 1] - edges[e + 2]) / un);
                }
                if (s <= 3.0 * depth + kJointToleranceM) {
                    depth = s;
                    ux = wx;
                    uz = wz;
                }
            }
            if (depth <= out.depth) {
                continue;
            }
            out.depth = depth;
            out.nx = ux;
            out.nz = uz;
            out.x = ex;
            out.z = ez;
        }
    }
    return out.depth;
}

double wallSweep(const WallQuery& walls, std::span<const int> ids, double ax, double az, double bx, double bz,
                 double py, double ySlack, WallHit& out) {
    const auto seg = walls.segments();
    const double rx = bx - ax;
    const double rz = bz - az;
    double best = -1.0;
    for (const int id : ids) {
        const std::size_t o = segOffset(id);
        if (py < segAt(seg, o + 4) - ySlack || py > segAt(seg, o + 5) + ySlack) {
            continue;
        }
        const double cx = segAt(seg, o);
        const double cz = segAt(seg, o + 1);
        const double sx = segAt(seg, o + 2) - cx;
        const double sz = segAt(seg, o + 3) - cz;
        const double den = rx * sz - rz * sx;
        if (std::abs(den) < 1e-12) {
            continue;
        }
        const double qx = cx - ax;
        const double qz = cz - az;
        const double u = (qx * sz - qz * sx) / den;
        const double v = (qx * rz - qz * rx) / den;
        if (u < 0.0 || u > 1.0 || v < 0.0 || v > 1.0 || (best >= 0.0 && u >= best)) {
            continue;
        }
        const double len = jsHypot(sx, sz);
        double nx = -sz / len;
        double nz = sx / len;
        if ((ax - cx) * nx + (az - cz) * nz < 0.0) {
            nx = -nx;
            nz = -nz;
        }
        best = u;
        out.nx = nx;
        out.nz = nz;
        out.depth = js::max(0.0, -((bx - cx) * nx + (bz - cz) * nz));
    }
    return best;
}

bool VehiclePhysics::queryContactPatchOf(std::size_t i, Ground& ground) {
    const auto& w = wheels[i];
    const auto& t = tyre(w.isFront ? 0 : 1);
    const auto& geo = w.isFront ? t.data.front : t.data.rear;
    const double r0 = geo.radius;
    const double width = geo.width;
    const double d = js::min(js::max(0.0, w.deflection), r0);
    const double halfLength = js::max(kContactPatchMinHalfLengthM, std::sqrt(d * (2.0 * r0 - d)));
    const double c = exact::cos(w.steerRad);
    const double s = exact::sin(w.steerRad);
    const double fx = ez.x * c + ex.x * s;
    const double fz = ez.z * c + ex.z * s;
    const double fl = std::sqrt(fx * fx + fz * fz);
    const Vec3 p = w.hardpointWorld;
    auto& wm = wheels[i];
    if (aiLitePhysics || fl < 1e-3) {
        return ground.at({p.x, p.z}, p.y + kGroundProbeUpM, wm.ground);
    }
    return queryContactPatch(ground, p.x, p.z, p.y + kGroundProbeUpM, fx / fl, fz / fl, halfLength,
                             kTreadHalfWidthShare * width, r0, kContactMaxSlope, wm.ground);
}

void VehiclePhysics::climbStep(std::size_t i, double h) {
    const double r0 = tyreRadiusOf(wheels[i]);
    const double was = wheels[i].contactY;
    {
        const auto& w = wheels[i];
        const bool under = std::isnan(was) && w.ground.height - (w.hubY - r0) > kSunkTouchM;
        if ((under || v4.sunk[i]) && raiseSunkGround(i, r0, h)) {
            return;
        }
    }
    auto& w = wheels[i];
    auto& g = w.ground;
    const double rise = g.height - w.contactY;
    if (std::isnan(rise) || rise <= 0.0 || w.hubY - r0 >= g.height) {
        w.contactY = g.height;
        return;
    }
    const double travel = jsHypot(w.hardpointVel.x, w.hardpointVel.z) * h;
    const double d = js::min(rise, r0);
    const double allowed =
        js::max(js::max(travel * 0.25, travel * std::sqrt(d / (2.0 * r0))), kStepClimbMinM);
    w.contactY = rise > allowed ? w.contactY + allowed : g.height;
    g.height = w.contactY;
    if (rise > allowed) {
        const double deepest = wheels[i].hubY - r0 + sunkMostM(i, r0);
        if (w.contactY > deepest) {
            v4.sunk[i] = true;
            w.contactY = js::min(deepest, was);
            w.ground.height = w.contactY;
        }
    }
}

double VehiclePhysics::sunkMostM(std::size_t i, double r0) const {
    const bool front = wheels[i].isFront;
    const auto& data = tyre(front ? 0 : 1).data;
    return r0 - (front ? data.front.rimRadius : data.rear.rimRadius) + kSunkPastRimM;
}

bool VehiclePhysics::raiseSunkGround(std::size_t i, double r0, double h) {
    const double most = sunkMostM(i, r0);
    const auto& w = wheels[i];
    const auto& g = w.ground;
    const Vec3 v = w.hardpointVel;
    const double groundH = g.height;
    const double bottom = w.hubY - r0;
    const double was = w.contactY - (g.normal.x * v.x + g.normal.z * v.z) * h / js::max(0.2, g.normal.y);
    const double aeroN = w.isFront ? aeroFrontN : aeroDownN - aeroFrontN;
    const double liftingN = kSunkLoadShare * (staticCornerLoad(w.isFront) + 0.5 * js::max(0.0, aeroN));
    const double soft = js::min(most, liftingN / js::max(1.0, tyreVerticalRate(w)));
    double held = 0.0;
    if (std::isnan(was)) {
        held = bottom + soft;
    } else {
        const double up = was < bottom + soft ? js::min(bottom + soft, was + kSunkRiseMs * h) : was;
        held = js::min(js::max(up, bottom), bottom + most);
    }
    v4.sunk[i] = groundH > held;
    if (v4.sunk[i]) {
        auto& wm = wheels[i];
        wm.contactY = held;
        wm.ground.height = held;
    }
    return v4.sunk[i];
}

void VehiclePhysics::applyWallContacts(const WallQuery* walls, Ground& ground) {
    const bool wasTouching = wallContactNow;
    wallContactNow = false;
    if (walls == nullptr) {
        return;
    }
    const Vec3 prev = wallPrevCg;
    const double radius = wallQueryRadius + jsHypot(position.x - prev.x, position.z - prev.z);
    const std::size_t n = walls->near(position.x, position.z, radius, wallIds);
    if (n == 0) {
        return;
    }
    const std::span<const int> ids(wallIds.data(), n);
    const std::optional<Vec3> road = wallRoadUp(ground);
    double impact = 0.0;
    double hitX = 0.0;
    double hitZ = 0.0;
    double budget = (kWallMaxPushMs * kFixedDt) / static_cast<double>(activeSubsteps());
    WallHit hit;
    const double px = position.x;
    const double pz = position.z;
    const double py0 = position.y;
    if (wallSweep(*walls, ids, prev.x, prev.z, px, pz, py0, kWallYSlackM, hit) >= 0.0) {
        wallContactNow = true;
        wallPush(hit.nx, hit.nz, hit.depth + kWallSkinM, road);
        impact = js::max(impact, wallImpulse(Vec3{0.0, 0.0, 0.0}, hit.nx, hit.nz, road));
    }
    for (std::size_t k = 0; k < wallProbePoints.size(); ++k) {
        const Vec3 probe = wallProbePoints[k];
        Vec3 r = probe;
        r.applyQuaternion(quaternion);
        Vec3 from = probe;
        from.applyQuaternion(wallPrevQuat).add(prev);
        const Vec3 p = position;
        const double depth = wallCornerContact(*walls, ids, p.x + r.x, p.y + r.y, p.z + r.z, from.x, from.z,
                                               p.x, p.z, kWallYSlackM, hit);
        if (depth <= 0.0) {
            continue;
        }
        wallContactNow = true;
        r.y = 0.0;
        const double hitMs = wallImpulse(r, hit.nx, hit.nz, road);
        if (hitMs > impact) {
            impact = hitMs;
            hitX = probe.x;
            hitZ = probe.z;
        }
        const double push = js::min(depth, budget);
        budget -= push;
        wallPush(hit.nx, hit.nz, push + kWallSkinM, road);
    }
    std::array<double, kWallOutlineMax * kOutlineEdgeStride> edges{};
    outlineEdges(quaternion, edges);
    const std::size_t edgeCount = wallOutline.size();
    Vec3 off{0.0, wallProbePoints[0].y, 0.0};
    off.applyQuaternion(quaternion);
    const double py = position.y + off.y;
    WallEndHit endHit;
    for (std::size_t pass = 0; pass < kWallEndPasses; ++pass) {
        const Vec3 p = position;
        const double depth = wallEndInOutline(*walls, ids, p.x, p.z, py, edges, edgeCount, wallOutlineRadius,
                                              kWallYSlackM, endHit);
        if (depth <= 0.0) {
            break;
        }
        wallContactNow = true;
        const Vec3 r{endHit.x - p.x, 0.0, endHit.z - p.z};
        const double hitMs = wallImpulse(r, endHit.nx, endHit.nz, road);
        if (hitMs > impact) {
            impact = hitMs;
            Vec3 b = r;
            b.applyQuaternion(quaternion.inverted());
            hitX = b.x;
            hitZ = b.z;
        }
        const double push = js::min(depth, budget);
        budget -= push;
        wallPush(endHit.nx, endHit.nz, push + kWallSkinM, road);
    }
    if (wallContactNow) {
        wallContactStep = true;
        if (!wasTouching) {
            wallContactPeakMs = 0.0;
        }
        const bool harder = impact >= wallContactPeakMs + kWallImpactHarderMs;
        wallContactPeakMs = js::max(wallContactPeakMs, impact);
        wallImpactStep = js::max(wallImpactStep, impact);
        if ((!wasTouching || harder) && impact >= kWallImpactEventMs) {
            VehicleEvent e;
            e.kind = VehicleEvent::Kind::WallImpact;
            e.speedMs = impact;
            e.localX = hitX;
            e.localZ = hitZ;
            emit(e);
        }
    }
}

void VehiclePhysics::outlineEdges(const Quat& q, std::span<double> out) const {
    std::array<double, kWallOutlineMax * 2> corners{};
    const std::size_t k = wallOutline.size();
    for (std::size_t i = 0; i < k; ++i) {
        Vec3 p = wallProbePoints[wallOutline[i]];
        p.applyQuaternion(q);
        corners[2 * i] = p.x;
        corners[2 * i + 1] = p.z;
    }
    writeOutlineEdges(corners, k, out);
}

std::optional<Vec3> VehiclePhysics::wallRoadUp(Ground& ground) const {
    Vec3 up;
    bool allGrounded = true;
    for (const auto& w : wheels) {
        allGrounded = allGrounded && w.grounded;
    }
    if (allGrounded) {
        const auto at = [this](std::size_t i) {
            const auto& w = wheels[i];
            return Vec3{w.hardpointWorld.x, w.ground.height, w.hardpointWorld.z};
        };
        Vec3 a;
        Vec3 b;
        a.subVectors(at(3), at(0));
        b.subVectors(at(2), at(1));
        up.crossVectors(a, b);
        if (up.y < 0.0) {
            up.multiplyScalar(-1.0);
        }
        up.normalize();
    } else {
        GroundHit hit;
        if (!ground.at({position.x, position.z}, position.y, hit)) {
            return std::nullopt;
        }
        up = Vec3{hit.normal.x, hit.normal.y, hit.normal.z};
    }
    if ((up.x != 0.0 || up.z != 0.0) && up.y > kWallRoadMinUp) {
        return up;
    }
    return std::nullopt;
}

void VehiclePhysics::wallPush(double nx, double nz, double dist, const std::optional<Vec3>& road) {
    position.x += nx * dist;
    position.z += nz * dist;
    if (road) {
        const Vec3& up = *road;
        const double rise = -(up.x * (nx * dist) + up.z * (nz * dist)) / up.y;
        position.y += rise;
        for (auto& w : wheels) {
            w.hubY += rise;
        }
    }
}

double VehiclePhysics::wallImpulse(Vec3 r, double nx, double nz, const std::optional<Vec3>& road) {
    Vec3 n{nx, 0.0, nz};
    if (road) {
        const Vec3& up = *road;
        n.addScaledVector(up, -n.dot(up)).normalize();
        r.y = -(up.x * r.x + up.z * r.z) / up.y;
    }
    Vec3 v;
    v.crossVectors(angularVelocity, r).add(velocity);
    const double vn = v.dot(n);
    if (vn >= 0.0) {
        return 0.0;
    }
    const Vec3 velocityWas = velocity;
    const Vec3 spinWas = angularVelocity;
    const double jn = (js::min(kWallRestitution * -vn, kWallMaxReboundMs) - vn) / inverseMassAlong(r, n);
    Vec3 j = n;
    j.multiplyScalar(jn);
    applyImpulseAt(j, r);
    v.crossVectors(angularVelocity, r).add(velocity);
    v.addScaledVector(n, -v.dot(n));
    if (road) {
        v.addScaledVector(*road, -v.dot(*road));
    } else {
        v.y = 0.0;
    }
    const double vt = v.length();
    if (vt > 1e-4) {
        v.divideScalar(vt);
        const double jt = js::min(vt / inverseMassAlong(r, v), kWallFriction * jn);
        Vec3 jj = v;
        jj.multiplyScalar(-jt);
        applyImpulseAt(jj, r);
    }
    if (road) {
        Vec3 dv;
        Vec3 dw;
        dv.subVectors(velocity, velocityWas);
        dw.subVectors(angularVelocity, spinWas);
        for (auto& w : wheels) {
            Vec3 at;
            Vec3 d;
            at.subVectors(w.hardpointWorld, position);
            d.crossVectors(dw, at).add(dv);
            w.hubVy += d.y;
        }
    }
    return -vn;
}

} // namespace lcd::v4
