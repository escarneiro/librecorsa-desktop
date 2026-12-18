#include "core/jsmath.hpp"
#include "sim/car_outline.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace lcd {

namespace {

// How hard a barrier throws a car back: the share of its speed, and the most (m/s)
constexpr double kBounce = 0.2;
constexpr double kMostBounce = 5.0;
constexpr double kWallFriction = 0.5;
/// How often the ends of barriers inside the car are looked for
constexpr int kEndRounds = 2;
/// The car is put this far from a barrier (m), and no faster than this (m/s)
constexpr double kGap = 0.001;
constexpr double kFastestPush = 100.0;
/// A barrier reaches this much higher and lower than it is (m)
constexpr double kSlack = 0.3;
/// Over the car's floor, where barriers are felt (m)
constexpr double kOverFloor = 0.2;
// m/s: an impact, and how much harder another has to be while still touching
constexpr double kImpact = 2.0;
constexpr double kHarder = 4.0;

constexpr std::size_t kMostNear = 256;
constexpr std::size_t kMostCorners = 32;

} // namespace

void Vehicle::makeOutline(const Compound& compound) {
    const std::vector<GroundPoint> corners = carOutline(car_, compound);
    outline_.clear();
    outlineRadius_ = 0.0;
    for (const GroundPoint& corner : corners) {
        outline_.push_back({corner.x, car_.aero.floorHeight + kOverFloor, corner.z});
        outlineRadius_ = js::max(outlineRadius_, js::hypot(corner.x, corner.z));
    }
    outlineOrder_ = convexHull(corners);
    if (outlineOrder_.size() > kMostCorners)
        throw std::runtime_error("The car's outline has too many corners");
}

Vector3 Vehicle::turnedBy(const Vector3& impulse) const {
    const Vector3 own = rotated(impulse, inverted(state_.orientation));
    return rotated({own.x / inertia_.x, own.y / inertia_.y, own.z / inertia_.z}, state_.orientation);
}

/// How readily a point of the car gives way (1/kg)
double Vehicle::easeAlong(const Vector3& arm, const Vector3& direction) const {
    return 1.0 / mass_ + dot(direction, cross(turnedBy(cross(arm, direction)), arm));
}

/// @param arm from the car's centre
void Vehicle::knock(const Vector3& impulse, const Vector3& arm) {
    state_.velocity += impulse * (1.0 / mass_);
    state_.turning += turnedBy(cross(arm, impulse));
}

/// Returns how fast the point at `arm` went into the wall
double Vehicle::hitWall(const Vector3& arm, GroundPoint normal) {
    const Vector3 out{normal.x, 0.0, normal.z};
    const double leaving = dot(cross(state_.turning, arm) + state_.velocity, out);
    if (leaving >= 0.0)
        return 0.0;
    const double push = (js::min(kBounce * -leaving, kMostBounce) - leaving) / easeAlong(arm, out);
    knock(out * push, arm);
    // Scraping along it
    Vector3 along = cross(state_.turning, arm) + state_.velocity;
    along += out * -dot(along, out);
    along.y = 0.0;
    const double speed = length(along);
    if (speed > 1e-4) {
        along = along / speed;
        knock(along * -js::min(speed / easeAlong(arm, along), kWallFriction * push), arm);
    }
    return -leaving;
}

/// @param before where the car was before this part of the step
void Vehicle::touchWalls(double time, const Vector3& before, const Quaternion& turnedBefore) {
    WallContact& contact = state_.walls;
    const bool touchedBefore = contact.now;
    contact.now = false;
    if (!walls_)
        return;
    Vector3& place = state_.position;
    std::array<const WallFace*, kMostNear> found{};
    const std::size_t count = walls_->near(
        {place.x, place.z}, outlineRadius_ + 0.5 + js::hypot(place.x - before.x, place.z - before.z), found);
    if (count == 0)
        return;
    const NearWalls near{found.data(), count};

    double hardest = 0.0;
    GroundPoint where{};
    double left = kFastestPush * time;
    const auto moveOut = [&](double by, GroundPoint normal) {
        place.x += normal.x * (by + kGap);
        place.z += normal.z * (by + kGap);
    };
    if (const auto crossing =
            firstCrossing(near, {before.x, before.z}, {place.x, place.z}, place.y, kSlack)) {
        contact.now = true;
        moveOut(crossing->hit.depth, crossing->hit.normal);
        hardest = js::max(hardest, hitWall({}, crossing->hit.normal));
    }
    for (const Vector3& corner : outline_) {
        Vector3 arm = rotated(corner, state_.orientation);
        const Vector3 from = rotated(corner, turnedBefore) + before;
        const WallHit hit = cornerContact(
            near, {.corner = place + arm, .before = {from.x, from.z}, .carCentre = {place.x, place.z}},
            kSlack);
        if (hit.depth <= 0.0)
            continue;
        contact.now = true;
        arm.y = 0.0;
        const double speed = hitWall(arm, hit.normal);
        if (speed > hardest) {
            hardest = speed;
            where = {corner.x, corner.z};
        }
        const double push = js::min(hit.depth, left);
        left -= push;
        moveOut(push, hit.normal);
    }

    // A barrier's end between two corners
    std::array<GroundPoint, kMostCorners> corners{};
    std::array<OutlineEdge, kMostCorners> edges{};
    const std::size_t size = outlineOrder_.size();
    for (std::size_t i = 0; i < size; i++) {
        const Vector3 corner = rotated(outline_[outlineOrder_[i]], state_.orientation);
        corners[i] = {corner.x, corner.z};
    }
    outlineEdges({corners.data(), size}, {edges.data(), size});
    const double height = place.y + rotated({0.0, outline_[0].y, 0.0}, state_.orientation).y;
    for (int round = 0; round < kEndRounds; round++) {
        const WallEndHit hit = endInOutline(near,
                                            {.centre = {place.x, place.z},
                                             .height = height,
                                             .edges = {edges.data(), size},
                                             .radius = outlineRadius_},
                                            kSlack);
        if (hit.depth <= 0.0)
            break;
        contact.now = true;
        const Vector3 arm{hit.place.x - place.x, 0.0, hit.place.z - place.z};
        const double speed = hitWall(arm, hit.normal);
        if (speed > hardest) {
            hardest = speed;
            const Vector3 own = rotated(arm, inverted(state_.orientation));
            where = {own.x, own.z};
        }
        const double push = js::min(hit.depth, left);
        left -= push;
        moveOut(push, hit.normal);
    }

    if (!contact.now)
        return;
    contact.inStep = true;
    if (!touchedBefore)
        contact.hardest = 0.0;
    const bool harder = hardest >= contact.hardest + kHarder;
    contact.hardest = js::max(contact.hardest, hardest);
    contact.hardestInStep = js::max(contact.hardestInStep, hardest);
    if ((!touchedBefore || harder) && hardest >= kImpact && onWallImpact)
        onWallImpact({.speed = hardest, .place = where});
}

} // namespace lcd
