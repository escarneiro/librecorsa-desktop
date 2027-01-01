#include "v4/car_state.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <cmath>
#include <limits>

/// The body on the road (upstream's `vehicle/body_ground.rs`): a car on its roof or side leans on twelve
/// points of its box; upright, its nose, sills and tail give as their parts do, and a plank sunk below the
/// wheels' road is held
namespace lcd::v4 {

namespace {
constexpr double kHeightPerCg = 1.0 / 0.30;
constexpr std::array<double, 2> kHeightM{0.9, 1.4};
constexpr double kWaistShare = 0.5;
constexpr double kRoofHalfWidthShare = 0.6;
constexpr double kRoofHalfLengthShare = 0.25;
constexpr double kSlopM = 0.005;
constexpr double kPushOutPerS = 10.0;
constexpr double kPushOutMs = 0.5;
constexpr double kProbeUpM = 1.0;
constexpr std::size_t kIterations = 8;
constexpr PartGive kSill{2500.0 / 0.005, 0.005};
constexpr double kUndersideDamp = 5'000.0;
constexpr double kUndersideFriction = kPlankFriction;
constexpr double kUndersideProbeUpM = 0.5;
constexpr double kUndersideLiteNearM = 0.03;
constexpr double kInf = std::numeric_limits<double>::infinity();

Vec3 normalOf(const GroundHit& hit) {
    return Vec3{hit.normal.x, hit.normal.y, hit.normal.z};
}
} // namespace

std::array<Vec3, kBodyPoints> VehiclePhysics::v4BodyCorners() const {
    double halfW = 0.0;
    double front = 0.0;
    double rear = 0.0;
    for (const auto& p : wallProbePoints) {
        halfW = js::max(halfW, std::abs(p.x));
        front = js::max(front, p.z);
        rear = js::min(rear, p.z);
    }
    const double cg = config.chassis.cgHeight;
    const double roof = js::max(kHeightM[0], js::min(kHeightM[1], cg * kHeightPerCg)) - cg;
    const double floor = floorOffsetY;
    const double mid = 0.5 * (front + rear);
    const double halfL = 0.5 * (front - rear);
    std::array<Vec3, kBodyPoints> out{};
    for (std::size_t k = 0; k < kBodyPoints; ++k) {
        const double side = k % 2 == 0 ? 1.0 : -1.0;
        const double end = k % 4 < 2 ? 1.0 : -1.0;
        switch (k / 4) {
        case 0:
            out[k] = Vec3{side * halfW, floor, mid + end * halfL};
            break;
        case 1:
            out[k] = Vec3{side * halfW, floor + kWaistShare * (roof - floor), mid + end * halfL};
            break;
        default:
            out[k] = Vec3{side * halfW * kRoofHalfWidthShare, roof, mid + end * halfL * kRoofHalfLengthShare};
            break;
        }
    }
    return out;
}

std::pair<Vec3, Vec3> VehiclePhysics::v4Impulse(const Vec3& r, const Vec3& j) const {
    const Vec3 dv{j.x / totalMassKg, j.y / sprungMassKg, j.z / totalMassKg};
    Vec3 dw;
    dw.crossVectors(r, j);
    dw.applyQuaternion(quaternion.inverted());
    const Vec3 i = inertiaBody;
    dw.set(dw.x / i.x, dw.y / i.y, dw.z / i.z).applyQuaternion(quaternion);
    return {dv, dw};
}

double VehiclePhysics::v4MassAlong(const Vec3& r, const Vec3& d, double soft) const {
    const auto [dv, dw] = v4Impulse(r, d);
    Vec3 at;
    at.crossVectors(dw, r).add(dv);
    return 1.0 / (at.dot(d) + soft);
}

void VehiclePhysics::v4Push(const Vec3& r, const Vec3& j) {
    const auto [dv, dw] = v4Impulse(r, j);
    velocity.add(dv);
    angularVelocity.add(dw);
}

void VehiclePhysics::v4BodyOnRoad(double h, Ground& ground) {
    if (ey.y >= kBodyLeanUp) {
        v4UndersideOnRoad(h, ground);
        v4SunkPlank(h, ground);
        return;
    }
    std::array<BodyTouch, kBodyPoints> touches{};
    std::size_t n = 0;
    GroundHit hit;
    for (const Vec3& corner : v4BodyCorners()) {
        const Vec3 r = corner.rotated(quaternion);
        const Vec3 p{position.x + r.x, position.y + r.y, position.z + r.z};
        if (!ground.at({p.x, p.z}, p.y + kProbeUpM, hit)) {
            continue;
        }
        const double depth = (hit.height - p.y) * hit.normal.y;
        if (depth > 0.0) {
            BodyTouch t;
            t.r = r;
            t.n = normalOf(hit);
            t.outMs = js::min(kPushOutMs, kPushOutPerS * js::max(0.0, depth - kSlopM));
            t.most = kInf;
            t.friction = kBodyFriction;
            touches[n] = t;
            n += 1;
        }
    }
    v4HoldTouches(std::span<BodyTouch>(touches.data(), n));
}

void VehiclePhysics::v4UndersideOnRoad(double h, Ground& ground) {
    if (!v4Underside) {
        return;
    }
    const V4Underside u = *v4Underside;
    const std::array<double, 2> axleZ{cgToFrontM, -cgToRearM};
    std::array<BodyTouch, 16> touches{};
    std::size_t n = 0;
    GroundHit hit;
    struct Part {
        std::array<double, 3> at;
        std::size_t axle;
        PartGive give;
    };
    const std::array<Part, 4> parts{Part{u.nose, 0, u.noseGive}, Part{u.sillFront, 0, kSill},
                                    Part{u.sillRear, 1, kSill}, Part{u.tail, 1, kSplitter}};
    for (const Part& part : parts) {
        const auto [x, y, z] = part.at;
        const PartGive give = part.give;
        for (std::size_t side = 0; side < 2; ++side) {
            const double sign = side == 0 ? 1.0 : -1.0;
            const Vec3 r = Vec3{sign * x, floorOffsetY + y, axleZ[part.axle] + z}.rotated(quaternion);
            const Vec3 p{position.x + r.x, position.y + r.y, position.z + r.z};
            if (aiLitePhysics && v4OverWheelsRoad(p, 2 * part.axle + side) > kUndersideLiteNearM) {
                continue;
            }
            if (!ground.at({p.x, p.z}, p.y + kUndersideProbeUpM, hit)) {
                continue;
            }
            const double depth = (hit.height - p.y) * hit.normal.y;
            if (depth <= 0.0) {
                continue;
            }
            BodyTouch held;
            held.r = r;
            held.n = normalOf(hit);
            held.friction = kUndersideFriction;
            const double resist = kUndersideDamp + h * give.rate;
            BodyTouch t = held;
            t.outMs = give.rate * depth / resist;
            t.soft = 1.0 / (h * resist);
            t.most = h * give.rate * give.springsM;
            touches[n] = t;
            n += 1;
            if (depth > give.springsM) {
                BodyTouch hard = held;
                hard.most = h * give.rate * (depth - give.springsM);
                touches[n] = hard;
                n += 1;
            }
        }
    }
    v4HoldTouches(std::span<BodyTouch>(touches.data(), n));
}

double VehiclePhysics::v4OverWheelsRoad(const Vec3& p, std::size_t i) const {
    const auto& w = wheels[i];
    if (!w.grounded) {
        return -kInf;
    }
    const auto& g = w.ground;
    return p.y - g.height +
           (g.normal.x * (p.x - w.hardpointWorld.x) + g.normal.z * (p.z - w.hardpointWorld.z)) / g.normal.y;
}

void VehiclePhysics::v4SunkPlank(double h, Ground& ground) {
    const auto& pl = config.aero.plank;
    const double y = pl ? pl->y : floorOffsetY;
    const std::array<double, 2> ends{pl ? pl->frontZ : cgToFrontM, pl ? pl->rearZ : -cgToRearM};
    const bool exp = config.aero.plankPhysics.has_value();
    const double halfW = exp ? kPlankHalfWidthM : 0.0;
    const std::size_t sides = exp ? 2 : 1;
    std::array<BodyTouch, 4> touches{};
    std::size_t n = 0;
    GroundHit hit;
    for (std::size_t axle = 0; axle < 2; ++axle) {
        const double z = ends[axle];
        for (std::size_t s = 0; s < sides; ++s) {
            const double sign = s == 0 ? 1.0 : -1.0;
            const Vec3 r = Vec3{sign * halfW, y, z}.rotated(quaternion);
            const Vec3 p{position.x + r.x, position.y + r.y, position.z + r.z};
            if (js::min(v4OverWheelsRoad(p, 2 * axle), v4OverWheelsRoad(p, 2 * axle + 1)) > 0.0 ||
                !ground.at({p.x, p.z}, p.y + kUndersideProbeUpM, hit)) {
                continue;
            }
            const double depth = hit.height - p.y;
            if (depth <= kPlankProbeUpM) {
                continue;
            }
            const Vec3 normal = normalOf(hit);
            Vec3 v;
            v.crossVectors(angularVelocity, r).add(velocity);
            BodyTouch t;
            t.r = r;
            t.n = normal;
            t.outMs = js::min(kPushOutMs, kPushOutPerS * depth);
            t.most = h * js::max(0.0, kPlankRate * depth * hit.normal.y - kPlankDamp * v.dot(normal));
            t.friction = kPlankFriction;
            touches[n] = t;
            n += 1;
        }
    }
    v4HoldTouches(std::span<BodyTouch>(touches.data(), n));
}

void VehiclePhysics::v4HoldTouches(std::span<BodyTouch> touches) {
    for (std::size_t it = 0; it < kIterations; ++it) {
        for (auto& t : touches) {
            const Vec3 r = t.r;
            const Vec3 normal = t.n;
            Vec3 v;
            v.crossVectors(angularVelocity, r).add(velocity);
            const double more =
                (t.outMs - v.dot(normal) - t.soft * t.normal) * v4MassAlong(r, normal, t.soft);
            const double total = js::min(t.most, js::max(0.0, t.normal + more));
            Vec3 j = normal;
            j.multiplyScalar(total - t.normal);
            t.normal = total;
            v4Push(r, j);
            v.crossVectors(angularVelocity, r).add(velocity);
            v.addScaledVector(normal, -v.dot(normal));
            const double slide = exact::sqrt(v.lengthSq());
            if (slide > 1e-6) {
                Vec3 dir = v;
                dir.multiplyScalar(1.0 / slide);
                Vec3 want = t.slide;
                want.addScaledVector(dir, -slide * v4MassAlong(r, dir, 0.0));
                const double size = exact::sqrt(want.lengthSq());
                const double most = t.friction * t.normal;
                if (size > most) {
                    want.multiplyScalar(most / size);
                }
                Vec3 jj;
                jj.subVectors(want, t.slide);
                t.slide = want;
                v4Push(r, jj);
            }
        }
    }
}

} // namespace lcd::v4
